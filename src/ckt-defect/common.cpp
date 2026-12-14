/*************************************************************************
Title:    Common Definitions and Functions
Authors:  Michael Petersen <railfan@drgw.net>
File:     common.cpp
License:  GNU General Public License v3

LICENSE:
    Copyright (C) 2026 Michael Petersen & Nathan Holmes

    This program is free software; you can redistribute it and/or modify
    it under the terms of the GNU General Public License as published by
    the Free Software Foundation; either version 2 of the License, or
    any later version.

    This program is distributed in the hope that it will be useful,
    but WITHOUT ANY WARRANTY; without even the implied warranty of
    MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
    GNU General Public License for more details.

*************************************************************************/

#include <Arduino.h>
#include <string>
#include <algorithm> // Required for std::transform
#include <cctype>    // Required for std::tolower
#include <nvs.h>
#include <nvs_flash.h>
#include "bootloader_random.h"

#include "common.h"

const std::vector<std::string> trackNames = {
	"Track 1",
	"Track 2",
	"Main 1",
	"Main 2",
	"North Track",
	"South Track",
	"East Track",
	"West Track",
};

const std::vector<std::string> directionNames = {
	"Eastbound",
	"Westbound",
	"Northbound",
	"Southbound",
	"East",
	"West",
	"North",
	"South",
};

const std::vector<std::string> railNames = {
	"Left/Right",
	"East/West",
	"North/South",
};

const std::vector<std::string> ordinalTypes = {   // Corresponds with oridinal string
	"None",
	"1st",
	"1st Alarm",
	"1st Defect",
	"Alarm 1",
	"Defect 1",
};

const std::vector<std::string> ordinalStrings = {   // Corresponds with oridinal type
	"",
	"#ord",
	"#ord alarm",
	"#ord defect",
	"alarm #count",
	"defect #count",
};



void printMemoryUsage(void)
{
	Serial.printf(
		"\n[SYS]: free stack(min): %lu bytes | free heap(min): %lu bytes | used heap(cur): %lu bytes\n\n",
		(unsigned long)(uxTaskGetStackHighWaterMark(NULL) * sizeof(StackType_t)),
		(unsigned long)ESP.getMinFreeHeap(),
		(unsigned long)(ESP.getHeapSize() - ESP.getFreeHeap())
	);
}

void printNVSStats(void)
{
	nvs_stats_t nvs_stats;
	
	// Get stats for the default "nvs" partition
	esp_err_t err = nvs_get_stats(NULL, &nvs_stats);
	
	if (err == ESP_OK)
	{
		Serial.println("--- NVS Preferences Stats ---");
		Serial.print("Used Entries: ");
		Serial.println(nvs_stats.used_entries);
		Serial.print("Free Entries: ");
		Serial.println(nvs_stats.free_entries);
		Serial.print("Total Entries: ");
		Serial.println(nvs_stats.total_entries);
		Serial.print('\n');
	}
	else
	{
		Serial.println("Failed to get NVS stats");
	}
}

void toLowercase(std::string& str)
{
	std::transform(str.begin(), str.end(), str.begin(),
		[](unsigned char c){ return std::tolower(c); }
	);
}

std::string centerString(const std::string& text, int width)
{
	if (width <= 0 || text.length() >= static_cast<size_t>(width))
	{
		return text; // Return original text if width is invalid or text is already wider than the frame
	}

	size_t total_padding = static_cast<size_t>(width) - text.length();
	size_t left_padding = total_padding / 2;
	size_t right_padding = total_padding - left_padding;

	// Construct the centered string: [left spaces] + [text] + [right spaces]
	return std::string(left_padding, ' ') + text + std::string(right_padding, ' ');
}

std::string intToString(int32_t intVal, uint32_t integerDigits, uint32_t fractionalDigits)
{
	// Track if the original value was negative
	bool isNegative = (intVal < 0);
	
	// Convert to absolute value in unsigned arithmetic (safe for INT32_MIN)
	uint32_t absVal = isNegative ? (0u - static_cast<uint32_t>(intVal)) : static_cast<uint32_t>(intVal);

	// Convert the raw absolute integer to its base string representation
	std::string numStr = std::to_string(absVal);
	std::string formatted;

	// Handle leading zero if fractionalDigits is greater than or equal to the total digits
	if (fractionalDigits >= numStr.length()) {
		size_t leadingZeros = fractionalDigits - numStr.length() + 1; // +1 for the single leading '0' before '.'
		formatted.append(leadingZeros, '0');
		formatted.insert(1, 1, '.'); // Insert decimal after the first '0'
		formatted.append(numStr);
	} 
	// Normal case: Precision fits inside the number length
	else {
		formatted = numStr;
		if (fractionalDigits > 0) {
			// Insert '.' 'fractionalDigits' places from the end
			formatted.insert(formatted.length() - fractionalDigits, 1, '.');
		}
	}

	// Prepend the negative sign if applicable before evaluating integer width
	if (isNegative) {
		formatted.insert(0, 1, '-');
	}

	// Calculate the length of the integer portion currently in the string (including the sign)
	size_t currentIntLength = formatted.find('.');
	if (currentIntLength == std::string::npos) {
		currentIntLength = formatted.length();
	}

	// Pad with spaces to satisfy the integerDigits layout requirement
	if (currentIntLength < integerDigits) {
		formatted.insert(0, integerDigits - currentIntLength, ' ');
	}

	return formatted;
}


std::string getOrdinalWord(const uint8_t& num)
{
	if (1 == num) return "first";
	if (2 == num) return "second";
	if (3 == num) return "third";
	if (4 == num) return "fourth";
	if (5 == num) return "fifth";
	if (6 == num) return "sixth";
	if (7 == num) return "seventh";
	if (8 == num) return "eighth";
	if (9 == num) return "ninth";
	else return "";
}


void initHardwareRandom(void)
{
	// Keep the SAR ADC hardware entropy source connected continuously (WiFi/BT/ADC are unused)
	bootloader_random_enable();
}

uint32_t getHardwareRandom(void)
{
	return esp_random();
}

uint32_t rollDice(void)
{
	uint32_t dice = getHardwareRandom() % (PROBABILITY_MAX);
	// Serial.print("Dice: ");
	// Serial.println(dice);
	return dice;
}

// Guarded to exclude FreeRTOS/ESP-IDF/Display calls from native host unit tests (e.g. test_messages)
#if defined(ESP_PLATFORM) || defined(ARDUINO)
#include "driver/gpio.h"
#include "esp_task_wdt.h"
#include "io.h"
#include "audio.h"
#include "parser.h"
#include "src/menu/display.h"

void restartWithDelay(uint32_t delay_ms, Display* disp)
{
	// Cleanly shut down audio, parser, amplifier, and PTT/AUX relay before restarting
	gpio_set_level(I2S_SD, 0);
	audioMute();
	parserTerminate();
	audioStopPlaying();
	audioTerminate();
	disableAuxRelay();

	// Display reset message and clear screen if display reference is valid
	if (disp)
	{
		disp->clear();
		disp->gotoxy(0, 2);
		disp->print(centerString("Restarting...", 20).c_str());
	}

	// Chunked delay so loopTask feeds the TWDT even for delays >= TWDT_TIMEOUT_MS
	uint32_t elapsed = 0;
	while (elapsed < delay_ms)
	{
		esp_task_wdt_reset();
		uint32_t step = ((delay_ms - elapsed) < 50) ? (delay_ms - elapsed) : 50;
		vTaskDelay(pdMS_TO_TICKS(step));
		elapsed += step;
	}
	esp_task_wdt_reset();

	// Trigger system restart
	esp_restart();
}
#endif

