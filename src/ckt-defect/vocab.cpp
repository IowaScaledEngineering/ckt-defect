/*************************************************************************
Title:    Defect Detector Vocabulary
Authors:  Michael Petersen <railfan@drgw.net>
File:     vocab.cpp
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


/***************  WARNING  ***************/
/* This file is auto generated           */
/* Edit vocab/vocab-template.cpp instead */
/***************  WARNING  ***************/


#include <algorithm>
#include <cstring>
#include <Arduino.h>
#include "ff.h"
#include "esp_task_wdt.h"
#include "vocab.h"
#include "display-lcd.h"

static std::vector<Sound *> vocab;

void vocabDelete(void)
{
	for(uint32_t i=0; i<vocab.size(); i++)
	{
		delete vocab[i];
	}
	vocab.clear();
	SdSound::setFatFs(nullptr);
}

size_t vocabGetSize(void)
{
	return vocab.size();
}

std::string vocabGetName(uint32_t index)
{
	return std::string(vocabGetNameCStr(index));
}

const char* vocabGetNameCStr(uint32_t index)
{
	if(index < vocabGetSize())
	{
		return vocab[index]->getName().c_str();
	}
	return "";
}

Sound* vocabGetWord(const std::string& word)
{
	auto it = std::find_if(vocab.begin(), vocab.end(),
		[&word](const Sound* obj)
		{
			return obj->getName() == word;
		}
	);

	if (it != vocab.end())
	{
		return *it;
	}
	else
	{
		return NULL;
	}
}

Sound* vocabGetWord(const uint32_t index)
{
	if(index < vocabGetSize())
	{
		return vocab[index];
	}
	else
	{
		return NULL;
	}
}

void vocabFindAvailable(std::vector<std::string>& vocabsAvailable)
{
	vocabsAvailable.clear();

	FF_DIR *dir = (FF_DIR *)malloc(sizeof(FF_DIR));
	FILINFO *fno = (FILINFO *)malloc(sizeof(FILINFO));

	if (!dir || !fno)
	{
		if (dir) free(dir);
		if (fno) free(fno);
		return;
	}

	FRESULT res = f_opendir(dir, "0:vocab");
	if (res != FR_OK)
	{
		res = f_opendir(dir, "vocab");
	}

	if (res != FR_OK)
	{
		free(dir);
		free(fno);
		return;
	}

	for (;;)
	{
		esp_task_wdt_reset();

		if (f_readdir(dir, fno) != FR_OK || fno->fname[0] == 0)
		{
			break;
		}

		if (fno->fattrib & AM_DIR)
		{
			if (strcmp(fno->fname, ".") != 0 && strcmp(fno->fname, "..") != 0)
			{
				vocabsAvailable.push_back(fno->fname);
			}
		}
	}

	f_closedir(dir);
	free(dir);
	free(fno);
}

// Helper function to walk RIFF/WAVE sub-chunks starting at offset 12
static bool fatFsFindChunk(FIL *wavFile, const char* chunkId, uint32_t *outChunkSize)
{
	uint8_t header[8];
	UINT bytesRead;
	FSIZE_t fileSize = f_size(wavFile);
	FSIZE_t pos = 12; // First sub-chunk starts immediately after 12-byte RIFF/WAVE header

	while (fileSize >= 8 && pos <= fileSize - 8)
	{
		esp_task_wdt_reset();

		if (f_lseek(wavFile, pos) != FR_OK)
		{
			return false;
		}

		if (f_read(wavFile, header, sizeof(header), &bytesRead) != FR_OK || bytesRead != sizeof(header))
		{
			return false;
		}

		uint32_t chunkSize =
			static_cast<uint32_t>(header[4]) |
			(static_cast<uint32_t>(header[5]) << 8) |
			(static_cast<uint32_t>(header[6]) << 16) |
			(static_cast<uint32_t>(header[7]) << 24);

		if (memcmp(header, chunkId, 4) == 0)
		{
			if (outChunkSize)
			{
				*outChunkSize = chunkSize;
			}
			return true; // File pointer is positioned at byte 0 of chunk payload
		}

		// Skip chunk payload plus RIFF word-alignment pad byte if chunkSize is odd
		uint64_t nextPos = static_cast<uint64_t>(pos) + 8ULL + static_cast<uint64_t>(chunkSize) + (chunkSize & 1U);
		if (nextPos > fileSize)
		{
			return false;
		}
		pos = static_cast<FSIZE_t>(nextPos);
	}
	return false;
}

bool validateWavFile(FIL *wavFile, const char* fileName, struct WavData *wavData)
{
	size_t fileNameLength = strlen(fileName);
	if(fileNameLength < 5)
		return false;

	const char *extension = &fileName[fileNameLength - 4];
	if(strcasecmp(extension, ".wav"))
	{
		return false;
	}

	UINT bytesRead;
	uint8_t riffHeader[12];
	if (f_lseek(wavFile, 0) != FR_OK ||
	    f_read(wavFile, riffHeader, sizeof(riffHeader), &bytesRead) != FR_OK ||
	    bytesRead != sizeof(riffHeader) ||
	    memcmp(riffHeader, "RIFF", 4) != 0 ||
	    memcmp(riffHeader + 8, "WAVE", 4) != 0)
	{
		Serial.print("! Not a valid WAV file: ");
		Serial.println(fileName);
		return false;
	}

	uint32_t fmtSize = 0;
	if(!fatFsFindChunk(wavFile, "fmt ", &fmtSize) || fmtSize < 16)
	{
		Serial.print("! No fmt section: ");
		Serial.println(fileName);
		return false;
	}

	uint8_t fmtBuf[16];
	if (f_read(wavFile, fmtBuf, sizeof(fmtBuf), &bytesRead) != FR_OK || bytesRead != sizeof(fmtBuf))
	{
		Serial.print("! Truncated fmt section: ");
		Serial.println(fileName);
		return false;
	}

	uint16_t audioFormat = static_cast<uint16_t>(fmtBuf[0]) | (static_cast<uint16_t>(fmtBuf[1]) << 8);
	if(1 != audioFormat)
	{
		Serial.print("! Not PCM: ");
		Serial.println(fileName);
		return false;
	}

	uint16_t channels = static_cast<uint16_t>(fmtBuf[2]) | (static_cast<uint16_t>(fmtBuf[3]) << 8);
	if(1 != channels)
	{
		Serial.print("! Not mono: ");
		Serial.println(fileName);
		return false;
	}

	uint32_t sampleRate =
		static_cast<uint32_t>(fmtBuf[4]) |
		(static_cast<uint32_t>(fmtBuf[5]) << 8) |
		(static_cast<uint32_t>(fmtBuf[6]) << 16) |
		(static_cast<uint32_t>(fmtBuf[7]) << 24);
	wavData->sampleRate = sampleRate;

	if(16000 != sampleRate)
	{
		Serial.print("! Incorrect sample rate: ");
		Serial.println(fileName);
		return false;
	}

	uint16_t bitsPerSample = static_cast<uint16_t>(fmtBuf[14]) | (static_cast<uint16_t>(fmtBuf[15]) << 8);
	if(16 != bitsPerSample)
	{
		Serial.print("! Not 16-bit: ");
		Serial.println(fileName);
		return false;
	}

	uint32_t wavDataSize = 0;
	if(!fatFsFindChunk(wavFile, "data", &wavDataSize))
	{
		Serial.print("! No data section: ");
		Serial.println(fileName);
		return false;
	}

	FSIZE_t dataStart = f_tell(wavFile);
	FSIZE_t fileSize = f_size(wavFile);
	if (dataStart >= fileSize)
	{
		Serial.print("! Empty data section: ");
		Serial.println(fileName);
		return false;
	}
	FSIZE_t remaining = fileSize - dataStart;
	if (wavDataSize > remaining)
	{
		wavDataSize = static_cast<uint32_t>(remaining);
	}
	// Align to whole 16-bit PCM samples and reject empty payloads
	wavDataSize &= ~1U;
	if (wavDataSize == 0)
	{
		Serial.print("! Empty data section: ");
		Serial.println(fileName);
		return false;
	}
	wavData->wavDataSize = wavDataSize;
	wavData->dataStartPosition = dataStart;

	return true;
}

bool loadExternalVocab(DisplayLcd *lcd, const std::string& vocabSelected, const std::vector<std::string>& words)
{
	if (lcd)
	{
		lcd->clear();
	}

	if (vocabSelected.empty())
	{
		Serial.println("No external vocabulary selected; using internal vocabulary.");
		if (lcd)
		{
			lcd->gotoxy(0, 2);
			lcd->print("Using Internal Vocab");
		}
		return false;
	}

	uint32_t totalStartTime = millis();
	std::string vocabDirName = "0:vocab/" + vocabSelected;
	Serial.print("Attempting to load external vocabulary from: ");
	Serial.println(vocabDirName.c_str());

	FF_DIR *dir = (FF_DIR *)malloc(sizeof(FF_DIR));
	FIL *wavFile = (FIL *)malloc(sizeof(FIL));

	if (!dir || !wavFile)
	{
		Serial.println("! Failed to allocate FatFs buffer memory");
		if (dir) free(dir);
		if (wavFile) free(wavFile);
		if (lcd)
		{
			lcd->gotoxy(0, 2);
			lcd->print("Using Internal Vocab");
		}
		return false;
	}

	FRESULT res = f_opendir(dir, vocabDirName.c_str());
	if (res != FR_OK)
	{
		vocabDirName = "vocab/" + vocabSelected;
		res = f_opendir(dir, vocabDirName.c_str());
	}

	if (res != FR_OK)
	{
		Serial.print("! Failed to open vocabulary directory: ");
		Serial.print(vocabDirName.c_str());
		Serial.printf(" (FatFs error code: %d)\n", res);
		free(dir);
		free(wavFile);
		if (lcd)
		{
			lcd->gotoxy(0, 2);
			lcd->print("Using Internal Vocab");
		}
		return false;
	}
	// Cache the mounted FATFS* handle once for fast cluster-seek playback without f_getfree()
	SdSound::setFatFs(dir->obj.fs);
	f_closedir(dir);
	free(dir);

	uint32_t loadedCount = 0;
	uint32_t openTime = 0;
	uint32_t validateTime = 0;
	uint32_t pushTime = 0;

	int totalWords = (int)words.size();
	int width = std::to_string(totalWords).length();
	
	for (const auto& word : words)
	{
		esp_task_wdt_reset();

		std::string fileName = word + ".wav";
		std::string fullPath = vocabDirName + "/" + fileName;

		uint32_t t1 = micros();
		FRESULT fopen_res = f_open(wavFile, fullPath.c_str(), FA_READ);
		openTime += (micros() - t1);

		bool justLoaded = false;
		
		if (fopen_res == FR_OK)
		{
			WavData wavData;
			uint32_t t2 = micros();
			bool isValid = validateWavFile(wavFile, fileName.c_str(), &wavData);
			validateTime += (micros() - t2);

			if (isValid)
			{
				DWORD startCluster = wavFile->obj.sclust;

				Serial.print("+ Adding external WAV: ");
				Serial.println(fullPath.c_str());

				uint32_t t3 = micros();
				vocab.push_back(new SdSound(fullPath, wavData.wavDataSize, wavData.dataStartPosition, wavData.sampleRate, startCluster));
				pushTime += (micros() - t3);
				loadedCount++;
				justLoaded = true;
			}
			f_close(wavFile);
		}

		if (lcd)
		{
			char szBuf[32];
			snprintf(szBuf, sizeof(szBuf), "Loading WAV %*u/%u", width, (unsigned int)(loadedCount), (unsigned int)totalWords);
			lcd->gotoxy(0, 0);
			lcd->print(szBuf);
			lcd->gotoxy(0, 1);
			if (justLoaded)
			{
				lcd->print(centerString(word, 20));
			}
		}
	}

	free(wavFile);

	if (lcd)
	{
		lcd->gotoxy(0, 1);
		lcd->print(std::string(20, ' '));
		lcd->gotoxy(0, 2);
		if (loadedCount > 0)
		{
			std::string usingStr = "Using " + vocabSelected;
			lcd->print(usingStr.substr(0, 20));
		}
		else
		{
			lcd->print("Using Internal Vocab");
		}
	}

	uint32_t totalDuration = millis() - totalStartTime;
	Serial.println("--- Profiling Results for loadExternalVocab ---");
	Serial.printf("Total Time: %lu ms\n", totalDuration);
	Serial.printf("File Open Time: %lu us (%lu ms)\n", openTime, openTime / 1000);
	Serial.printf("Validation Time: %lu us (%lu ms)\n", validateTime, validateTime / 1000);
	Serial.printf("Vector Push Time: %lu us (%lu ms)\n", pushTime, pushTime / 1000);
	Serial.print("External vocabulary load finished. Total valid words loaded: ");
	Serial.println(loadedCount);

	return (loadedCount > 0);
}

#include "vocab/include/0.h"
#include "vocab/include/1.h"
#include "vocab/include/2.h"
#include "vocab/include/3.h"
#include "vocab/include/4.h"
#include "vocab/include/5.h"
#include "vocab/include/6.h"
#include "vocab/include/7.h"
#include "vocab/include/8.h"
#include "vocab/include/9.h"
#include "vocab/include/a.h"
#include "vocab/include/alarm.h"
#include "vocab/include/alarms.h"
#include "vocab/include/axle.h"
#include "vocab/include/axles.h"
#include "vocab/include/blocked.h"
#include "vocab/include/defect.h"
#include "vocab/include/defects.h"
#include "vocab/include/degrees.h"
#include "vocab/include/detected.h"
#include "vocab/include/detector.h"
#include "vocab/include/dragging.h"
#include "vocab/include/east.h"
#include "vocab/include/eastbound.h"
#include "vocab/include/eighth.h"
#include "vocab/include/equipment.h"
#include "vocab/include/excessive.h"
#include "vocab/include/failure.h"
#include "vocab/include/fifth.h"
#include "vocab/include/first.h"
#include "vocab/include/fourth.h"
#include "vocab/include/have.h"
#include "vocab/include/high.h"
#include "vocab/include/hot.h"
#include "vocab/include/impact.h"
#include "vocab/include/integrity.h"
#include "vocab/include/journal.h"
#include "vocab/include/left.h"
#include "vocab/include/length.h"
#include "vocab/include/load.h"
#include "vocab/include/main.h"
#include "vocab/include/milepost.h"
#include "vocab/include/minus.h"
#include "vocab/include/near.h"
#include "vocab/include/ninth.h"
#include "vocab/include/no.h"
#include "vocab/include/north.h"
#include "vocab/include/northbound.h"
#include "vocab/include/out.h"
#include "vocab/include/point.h"
#include "vocab/include/rail.h"
#include "vocab/include/repeat.h"
#include "vocab/include/right.h"
#include "vocab/include/second.h"
#include "vocab/include/seventh.h"
#include "vocab/include/sixth.h"
#include "vocab/include/slow.h"
#include "vocab/include/south.h"
#include "vocab/include/southbound.h"
#include "vocab/include/speed.h"
#include "vocab/include/temperature.h"
#include "vocab/include/third.h"
#include "vocab/include/total.h"
#include "vocab/include/track.h"
#include "vocab/include/train.h"
#include "vocab/include/west.h"
#include "vocab/include/westbound.h"
#include "vocab/include/wheel.h"
#include "vocab/include/wide.h"
#include "vocab/include/you.h"

void loadInternalVocab(void)
{
	vocab.push_back(new MemSound("0", vocab_0, vocab_0_len, 16000));
	vocab.push_back(new MemSound("1", vocab_1, vocab_1_len, 16000));
	vocab.push_back(new MemSound("2", vocab_2, vocab_2_len, 16000));
	vocab.push_back(new MemSound("3", vocab_3, vocab_3_len, 16000));
	vocab.push_back(new MemSound("4", vocab_4, vocab_4_len, 16000));
	vocab.push_back(new MemSound("5", vocab_5, vocab_5_len, 16000));
	vocab.push_back(new MemSound("6", vocab_6, vocab_6_len, 16000));
	vocab.push_back(new MemSound("7", vocab_7, vocab_7_len, 16000));
	vocab.push_back(new MemSound("8", vocab_8, vocab_8_len, 16000));
	vocab.push_back(new MemSound("9", vocab_9, vocab_9_len, 16000));
	vocab.push_back(new MemSound("a", vocab_a, vocab_a_len, 16000));
	vocab.push_back(new MemSound("alarm", vocab_alarm, vocab_alarm_len, 16000));
	vocab.push_back(new MemSound("alarms", vocab_alarms, vocab_alarms_len, 16000));
	vocab.push_back(new MemSound("axle", vocab_axle, vocab_axle_len, 16000));
	vocab.push_back(new MemSound("axles", vocab_axles, vocab_axles_len, 16000));
	vocab.push_back(new MemSound("blocked", vocab_blocked, vocab_blocked_len, 16000));
	vocab.push_back(new MemSound("defect", vocab_defect, vocab_defect_len, 16000));
	vocab.push_back(new MemSound("defects", vocab_defects, vocab_defects_len, 16000));
	vocab.push_back(new MemSound("degrees", vocab_degrees, vocab_degrees_len, 16000));
	vocab.push_back(new MemSound("detected", vocab_detected, vocab_detected_len, 16000));
	vocab.push_back(new MemSound("detector", vocab_detector, vocab_detector_len, 16000));
	vocab.push_back(new MemSound("dragging", vocab_dragging, vocab_dragging_len, 16000));
	vocab.push_back(new MemSound("east", vocab_east, vocab_east_len, 16000));
	vocab.push_back(new MemSound("eastbound", vocab_eastbound, vocab_eastbound_len, 16000));
	vocab.push_back(new MemSound("eighth", vocab_eighth, vocab_eighth_len, 16000));
	vocab.push_back(new MemSound("equipment", vocab_equipment, vocab_equipment_len, 16000));
	vocab.push_back(new MemSound("excessive", vocab_excessive, vocab_excessive_len, 16000));
	vocab.push_back(new MemSound("failure", vocab_failure, vocab_failure_len, 16000));
	vocab.push_back(new MemSound("fifth", vocab_fifth, vocab_fifth_len, 16000));
	vocab.push_back(new MemSound("first", vocab_first, vocab_first_len, 16000));
	vocab.push_back(new MemSound("fourth", vocab_fourth, vocab_fourth_len, 16000));
	vocab.push_back(new MemSound("have", vocab_have, vocab_have_len, 16000));
	vocab.push_back(new MemSound("high", vocab_high, vocab_high_len, 16000));
	vocab.push_back(new MemSound("hot", vocab_hot, vocab_hot_len, 16000));
	vocab.push_back(new MemSound("impact", vocab_impact, vocab_impact_len, 16000));
	vocab.push_back(new MemSound("integrity", vocab_integrity, vocab_integrity_len, 16000));
	vocab.push_back(new MemSound("journal", vocab_journal, vocab_journal_len, 16000));
	vocab.push_back(new MemSound("left", vocab_left, vocab_left_len, 16000));
	vocab.push_back(new MemSound("length", vocab_length, vocab_length_len, 16000));
	vocab.push_back(new MemSound("load", vocab_load, vocab_load_len, 16000));
	vocab.push_back(new MemSound("main", vocab_main, vocab_main_len, 16000));
	vocab.push_back(new MemSound("milepost", vocab_milepost, vocab_milepost_len, 16000));
	vocab.push_back(new MemSound("minus", vocab_minus, vocab_minus_len, 16000));
	vocab.push_back(new MemSound("near", vocab_near, vocab_near_len, 16000));
	vocab.push_back(new MemSound("ninth", vocab_ninth, vocab_ninth_len, 16000));
	vocab.push_back(new MemSound("no", vocab_no, vocab_no_len, 16000));
	vocab.push_back(new MemSound("north", vocab_north, vocab_north_len, 16000));
	vocab.push_back(new MemSound("northbound", vocab_northbound, vocab_northbound_len, 16000));
	vocab.push_back(new MemSound("out", vocab_out, vocab_out_len, 16000));
	vocab.push_back(new MemSound("point", vocab_point, vocab_point_len, 16000));
	vocab.push_back(new MemSound("rail", vocab_rail, vocab_rail_len, 16000));
	vocab.push_back(new MemSound("repeat", vocab_repeat, vocab_repeat_len, 16000));
	vocab.push_back(new MemSound("right", vocab_right, vocab_right_len, 16000));
	vocab.push_back(new MemSound("second", vocab_second, vocab_second_len, 16000));
	vocab.push_back(new MemSound("seventh", vocab_seventh, vocab_seventh_len, 16000));
	vocab.push_back(new MemSound("sixth", vocab_sixth, vocab_sixth_len, 16000));
	vocab.push_back(new MemSound("slow", vocab_slow, vocab_slow_len, 16000));
	vocab.push_back(new MemSound("south", vocab_south, vocab_south_len, 16000));
	vocab.push_back(new MemSound("southbound", vocab_southbound, vocab_southbound_len, 16000));
	vocab.push_back(new MemSound("speed", vocab_speed, vocab_speed_len, 16000));
	vocab.push_back(new MemSound("temperature", vocab_temperature, vocab_temperature_len, 16000));
	vocab.push_back(new MemSound("third", vocab_third, vocab_third_len, 16000));
	vocab.push_back(new MemSound("total", vocab_total, vocab_total_len, 16000));
	vocab.push_back(new MemSound("track", vocab_track, vocab_track_len, 16000));
	vocab.push_back(new MemSound("train", vocab_train, vocab_train_len, 16000));
	vocab.push_back(new MemSound("west", vocab_west, vocab_west_len, 16000));
	vocab.push_back(new MemSound("westbound", vocab_westbound, vocab_westbound_len, 16000));
	vocab.push_back(new MemSound("wheel", vocab_wheel, vocab_wheel_len, 16000));
	vocab.push_back(new MemSound("wide", vocab_wide, vocab_wide_len, 16000));
	vocab.push_back(new MemSound("you", vocab_you, vocab_you_len, 16000));
}
