/*************************************************************************
Title:    Defect Detector Live Data
Authors:  Michael Petersen <railfan@drgw.net>
File:     data.h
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

#include <cstdint>
#include <vector>
#include <string>

struct DataBundle {
	std::vector<std::string> defects;
	uint8_t rail = 0;
	uint16_t axleCount = 0;
	uint16_t totalAxles = 0;
	uint16_t speed = 0;
	bool speedMeasured = false;
	float speedFloatEnter = 0;
	float speedFloatExit = 0;
	uint32_t length = 0;
	float lengthFloat = 0;
	uint8_t direction = 0;

	// Saved pre-transformed spoken message and display message for RPT playback
	std::string lastSpokenMsg;
	unsigned long lastSpokenMsgTime = 0;
	std::string lastDisplayMsg;
	bool tooSlow = false;

	//  Inter-state machine communication
	bool irDetect = false;
	bool axleDetect = false;
	bool newAxle = false;

	//  Loaded by main loop, consumed by state machine(s)
	uint16_t axleCountLive = 0;
	uint32_t axleTime = 0;
	bool irInput = false;
	bool axleInput1 = false;
	bool axleInput2 = false;

	bool active = false;
};