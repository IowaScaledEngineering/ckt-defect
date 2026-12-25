/*************************************************************************
Title:    Message Parser
Authors:  Michael Petersen <railfan@drgw.net>
File:     parser.cpp
License:  GNU General Public License v3

LICENSE:
    Copyright (C) 2026 Michael Petersen & Nathan Holmes

    This program is free software; you can redistribute it and/or modify
    it under the terms of the GNU General Public License as published by
    the Free Software Foundation; either version 3 of the License, or
    any later version.

    This program is distributed in the hope that it will be useful,
    but WITHOUT ANY WARRANTY; without even the implied warranty of
    MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
    GNU General Public License for more details.

*************************************************************************/

#include <Arduino.h>
#include <algorithm>
#include <atomic>
#include <cstdlib>
#include <string_view>
#include "esp_task_wdt.h"

#include "common.h"
#include "io.h"
#include "sound.h"
#include "audio.h"
#include "vocab.h"
#include "sfx.h"
#include "parser.h"

static QueueHandle_t parserQueue = NULL;

typedef enum
{
	PARSER_IDLE,
	PARSER_PARSE,
	PARSER_WAIT,
} ParserState;

static ParserState parserState = PARSER_IDLE;

static std::atomic<bool> killParser{false};

static TaskHandle_t parseTaskHandle = NULL;

static SemaphoreHandle_t displayMutex = NULL;
static std::string displayMessage;

bool parserQueueEmpty(void)
{
	if(NULL == parserQueue)
		return true;
	if(0 == uxQueueMessagesWaiting(parserQueue))
		return true;
	else
		return false;
}

bool parserQueuePush(ParserObject* obj, TickType_t ticksToWait)
{
	if(parserQueue == NULL || obj == nullptr)
		return false;
	return xQueueSend(parserQueue, &obj, ticksToWait) == pdTRUE;
}

static BaseType_t parserQueuePop(ParserObject** obj)
{
	if(parserQueue == NULL || obj == nullptr)
		return pdFALSE;
	return xQueueReceive(parserQueue, obj, portMAX_DELAY);
}


static void parseTask(void *args)
{
	uint32_t count = 1;
	parserState = PARSER_IDLE;
	WavSound wavSound = { nullptr, true, false };

	ParserObject* obj = nullptr;

	while(1)
	{
		switch(parserState)
		{
			case PARSER_IDLE:
				if (xSemaphoreTake(displayMutex, portMAX_DELAY) == pdTRUE)
				{
					if (!displayMessage.empty())
					{
						displayMessage.clear();
					}
					xSemaphoreGive(displayMutex);
				}
				if (audioQueueEmpty() && !audioIsPlaying())
				{
					// Block until a message arrives in parserQueue (50 ms timeout to check killParser)
					ParserObject* peekObj = nullptr;
					if (xQueuePeek(parserQueue, &peekObj, pdMS_TO_TICKS(50)) == pdTRUE)
					{
						if (audioQueueEmpty() && !audioIsPlaying())
						{
							parserState = PARSER_PARSE;
						}
					}
				}
				else
				{
					// Audio is playing outside parser (e.g. Vocab Test); wait briefly
					vTaskDelay(10 / portTICK_PERIOD_MS);
				}
				break;

			case PARSER_PARSE:
				count = 1;
				if(parserQueuePop(&obj) && obj != nullptr)  // Should only get here when there is something in the queue, so portMAX_DELAY is fine
				{
//					Serial.print("Parsing: ");
//					Serial.println(obj->msg.c_str());

					if (xSemaphoreTake(displayMutex, portMAX_DELAY) == pdTRUE)
					{
						displayMessage = obj->displayMsg;
						xSemaphoreGive(displayMutex);
					}
					
					std::string_view msg_view(obj->msg);
					size_t start = 0;
					size_t end = 0;

					while((start = msg_view.find_first_not_of(" \t\r\n", end)) != std::string_view::npos)
					{
						end = msg_view.find_first_of(" \t\r\n", start);
						std::string_view token = msg_view.substr(start, end - start);
//						Serial.print('[');
//						Serial.print(std::string(token).c_str());
//						Serial.println(']');

						// Transform special case tokens
						std::string_view lookup_token = token;
						if("." == token)
						{
							// Handle '.' as 'point'
							lookup_token = "point";
						}
						else if("-" == token)
						{
							// Handle '-' as 'minus'
							lookup_token = "minus";
						}

						wavSound.wav = nullptr;
						wavSound.owned = false;

						if(lookup_token == "#tone" || lookup_token.starts_with("#tone="))
						{
							// 1kHz tone: #tone=M,N
							// M = length in decisecs [optional]
							// N = attenuation factor = 1 / (2^N) [optional]
							size_t pos = lookup_token.find('=');
							uint32_t decisecs = 10;   // default: 1 sec
							uint32_t attenuation = 1; // default: 1/2
							if(pos != std::string_view::npos)
							{
								std::string_view params = lookup_token.substr(pos + 1);
								std::string_view str_decisecs = "";
								std::string_view str_attenuation = "";
								pos = params.find(',');
								if(pos != std::string_view::npos)
								{
									str_decisecs = params.substr(0, pos);
									str_attenuation = params.substr(pos + 1);
								}
								else
								{
									// No comma, so extract the entire params as decisecs
									str_decisecs = params;
								}

								// Convert decisecs (clamp to 0..100 -> 0..10s; reject trailing non-digits)
								if(!str_decisecs.empty())
								{
									std::string tmpStr(str_decisecs);
									char* endptr = nullptr;
									long val = std::strtol(tmpStr.c_str(), &endptr, 10);
									if(endptr != tmpStr.c_str() && *endptr == '\0' && val >= 0)
									{
										decisecs = std::min<uint32_t>(static_cast<uint32_t>(val), 100U);
									}
								}

								// Convert attenuation (clamp to 0..15 to prevent shift UB; reject trailing non-digits)
								if(!str_attenuation.empty())
								{
									std::string tmpStr(str_attenuation);
									char* endptr = nullptr;
									long val = std::strtol(tmpStr.c_str(), &endptr, 10);
									if(endptr != tmpStr.c_str() && *endptr == '\0' && val >= 0)
									{
										attenuation = std::min<uint32_t>(static_cast<uint32_t>(val), 15U);
									}
								}
							}
							if(decisecs > 0)
							{
								wavSound.wav = new ToneSound(1600 * decisecs, 16000, attenuation);
								wavSound.owned = true;
							}
						}
						else if(lookup_token == "#pause" || lookup_token.starts_with("#pause="))
						{
							// Silence: #pause=M
							// M = length in decisecs [optional]
							size_t pos = lookup_token.find('=');
							uint32_t decisecs = 5;   // default: 0.5 sec
							if(pos != std::string_view::npos)
							{
								std::string_view str_decisecs = lookup_token.substr(pos + 1);

								// Convert decisecs (clamp to 0..100 -> 0..10s; reject trailing non-digits)
								if(!str_decisecs.empty())
								{
									std::string tmpStr(str_decisecs);
									char* endptr = nullptr;
									long val = std::strtol(tmpStr.c_str(), &endptr, 10);
									if(endptr != tmpStr.c_str() && *endptr == '\0' && val >= 0)
									{
										decisecs = std::min<uint32_t>(static_cast<uint32_t>(val), 100U);
									}
								}
							}
							if(decisecs > 0)
							{
								wavSound.wav = new SilenceSound(1600 * decisecs, 16000);
								wavSound.owned = true;
							}
						}
						else if(lookup_token == "#count")
						{
							wavSound.wav = vocabGetWord(std::to_string(count));
							count++;
						}
						else if(lookup_token == "#ord")
						{
							if(count <= 255)
							{
								wavSound.wav = vocabGetWord(getOrdinalWord(static_cast<uint8_t>(count)));
							}
							else
							{
								wavSound.wav = sfxGetSound("horn");
							}
							count++;
						}
						else if(NULL != (wavSound.wav = vocabGetWord(std::string(lookup_token))))
						{
							// Found in vocabulary
						}
						else
						{
							wavSound.wav = sfxGetSound("horn");
						}

						if(wavSound.wav != nullptr)
						{
							bool pushed = false;
setTestPoint(TP1);
							// Block until audioPump pops the previous word (50 ms timeout to check killParser)
							while(!killParser.load(std::memory_order_acquire) && audioIsReady())
							{
								if(audioQueuePush(&wavSound, pdMS_TO_TICKS(50)))
								{
									pushed = true;
									break;
								}
							}
clrTestPoint(TP1);
							if(!pushed && wavSound.owned)
							{
								delete wavSound.wav;
							}
						}

						if(killParser.load(std::memory_order_acquire))
						{
							break;  // Escape this while loop
						}
					}
					delete obj;
				}
				parserState = PARSER_WAIT;
				break;

			case PARSER_WAIT:
				if(audioQueueEmpty() && !audioIsPlaying())
				{
					// Audio is completely done playing (including final word, DMA flush, and PTT drop)
					if(!parserQueueEmpty())
					{
						parserState = PARSER_PARSE;
					}
					else
					{
						parserState = PARSER_IDLE;
					}
				}
				break;

			default:
				parserState = PARSER_IDLE;
				break;
		}

		if(killParser.load(std::memory_order_acquire))
		{
			killParser.store(false, std::memory_order_release);
			break;  // Escape the while loop
		}

		if(PARSER_WAIT == parserState)
		{
			vTaskDelay(10 / portTICK_PERIOD_MS);  // Yield while waiting for final word and DMA flush to finish
		}
		
	}
	vTaskDelete(NULL);
}


void parserInit(void)
{
	killParser.store(false, std::memory_order_release);
	displayMutex = xSemaphoreCreateMutex();
	if(NULL == displayMutex)
	{
		Serial.println("! parserInit: failed to create displayMutex");
		return;
	}
	parserQueue = xQueueCreate(10, sizeof(ParserObject*));
	if(NULL == parserQueue)
	{
		Serial.println("! parserInit: failed to create parserQueue");
		vSemaphoreDelete(displayMutex);
		displayMutex = NULL;
		return;
	}
	if(pdPASS != xTaskCreate(parseTask, "parseTask", 8192, NULL, PARSER_TASK_PRIORITY, &parseTaskHandle))
	{
		Serial.println("! parserInit: failed to create parseTask");
		parseTaskHandle = NULL;
		vQueueDelete(parserQueue);
		parserQueue = NULL;
		vSemaphoreDelete(displayMutex);
		displayMutex = NULL;
	}
}

void parserTerminate(void)
{
	if(NULL != parseTaskHandle)
	{
		killParser.store(true, std::memory_order_release);
		while(killParser.load(std::memory_order_acquire))
		{
			esp_task_wdt_reset();
			vTaskDelay(pdMS_TO_TICKS(10));
		}
		parseTaskHandle = NULL;
	}
	if(NULL != parserQueue)
	{
		ParserObject* obj = nullptr;
		while(xQueueReceive(parserQueue, &obj, 0) == pdTRUE)
		{
			delete obj;
		}
		vQueueDelete(parserQueue);  // Delete the queue
		parserQueue = NULL;
	}
	displayMessage.clear();
	if(NULL != displayMutex)
	{
		vSemaphoreDelete(displayMutex);
		displayMutex = NULL;
	}
}

std::string getDisplayMessage(void)
{
	std::string safeCopy;
	copyDisplayMessage(safeCopy);
	return safeCopy;
}

bool copyDisplayMessage(std::string& out)
{
	if (displayMutex != NULL && xSemaphoreTake(displayMutex, portMAX_DELAY) == pdTRUE)
	{
		out.assign(displayMessage);
		xSemaphoreGive(displayMutex);
	}
	else
	{
		out.clear();
	}
	return !out.empty();
}