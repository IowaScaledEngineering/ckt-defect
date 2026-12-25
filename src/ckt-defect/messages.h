/*************************************************************************
Title:    Defect Message Functions
Authors:  Michael Petersen <railfan@drgw.net>
File:     messages.h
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

#pragma once

#include <vector>
#include <string>

#include "configuration.h"
#include "data.h"

struct DefectMessage {
	std::string alertMsg;    // Played instantly when defect detected (e.g. words, silence, or tone)
	std::string displayMsg;  // Displayed on screen when defect detected (20 chars x 3 lines max)
	std::string detailMsg;   // Played in exit message after defect(s) detected 
	uint32_t axleRate;       // Number of axles on average for this defect
};

struct MessageBundle {
	std::string entranceMsg;                       // Triggered when train first detected
	std::vector<DefectMessage> defects;
	std::string exitCleanMsg;                      // Plays after train passes and no defect detected
	std::string exitCleanDisplayMsg;               // 
	std::string exitDefectMsg;                     // Plays after train passes and defect(s) detected
	std::string exitDefectDisplayMsg;              // 
	std::string integrityMsg;                      // Simulates a detector failure
	std::string integrityDisplayMsg;               // 
	uint32_t integrityTrainRate;                   // Number of trains on average for this defect
	std::string minAxleMsg;                        // If not enough axles are counted before timeout (default = integrity)
	std::string minAxleDisplayMsg;                 // 
	std::string tooSlowMsg;                        // If speed enabled, plays when speed is below programmed threshold
	std::string tooSlowDisplayMsg;                 // 
	std::string detectorBlockedMsg;                // If axle stops in front of detector for longer than timeout
	std::string detectorBlockedDisplayMsg;         // 
	std::string excessAlarmsMsg;
};

void printMessages(MessageBundle* msgs);
void insertNumber(std::string& str, int32_t num, uint32_t integerDigits, uint32_t fractionalDigits, bool breakDigits);
void transformMessage(const std::string& inputMessage, std::string& outputMessage, const DetectorConfiguration& cfg, const DataBundle& data, uint8_t trackNum, bool breakDigits, const MessageBundle* msgs = nullptr, int depth = 0, bool inTooSlow = false);
void updateMessages(MessageBundle& trackMessages, const DetectorConfiguration& cfg);
void setDefaultMessages(MessageBundle& trackMessages, const DetectorConfiguration& cfg);
std::vector<std::string> getUniqueWords(const MessageBundle& msgs, const DetectorConfiguration& cfg);
std::vector<std::string> getUniqueWords(const MessageBundle& msgs);

