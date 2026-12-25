/*************************************************************************
Title:    Defect Detector Configuration
Authors:  Michael Petersen <railfan@drgw.net>
File:     configuration.h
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

#include "common.h"

#define CONFIG_SCHEMA_VERSION         1

// ============================================================================
// CONFIGURATION PARAMETER LIMITS (Bounds for UI dials & packing verification)
// ============================================================================
#define ENTRANCE_AXLES_MIN            0
#define ENTRANCE_AXLES_MAX            10

#define MIN_AXLES_MIN                 0
#define MIN_AXLES_MAX                 100

#define MIN_SPEED_MIN                 0
#define MIN_SPEED_MAX                 50

#define SPEED_SCALE_MIN               0
#define SPEED_SCALE_MAX               9999  // deciscale (0.0 to 999.9)

#define DETECTOR_TIMEOUT_MIN          2
#define DETECTOR_TIMEOUT_MAX          30

#define SUMMARY_DISP_TIME_MIN         2
#define SUMMARY_DISP_TIME_MAX         60

#define MSG_REPEAT_TIMEOUT_MIN        2
#define MSG_REPEAT_TIMEOUT_MAX        60

#define TEMPERATURE_MIN               -99
#define TEMPERATURE_MAX               150

#define MAX_DEFECTS_MIN               1
#define MAX_DEFECTS_MAX               9

#define PTT_DELAY_MIN                 0
#define PTT_DELAY_MAX                 3000  // milliseconds (stored as 0..30 deciseconds)
#define PTT_DELAY_STEP_MS             100

#define MIN_AXLE_TIME_MIN             0
#define MIN_AXLE_TIME_MAX             25000 // microseconds (stored as 0..250 in 100us units)
#define MIN_AXLE_TIME_STEP_US         100

#define MILEPOST_MIN                  0
#define MILEPOST_MAX                  99999 // decimiles (0.0 to 9999.9)

// ============================================================================
// CONFIG CODEC ANNOTATIONS & PACKING SPECIFICATION (Proposal C)
// ============================================================================
// Trailing inline comments on struct members define bitstream serialization
// into the compact alphanumeric code displayed on the LCD.
//
// Supported Annotations:
//   • bool                 : Implicit 1-bit allocation (no annotation needed).
//   • @bits: <1..32>       : Dense bit-packing for bounded unsigned integers.
//                            Enforces: static_assert(FIELD_MAX < (1 << BITS)).
//   • @type: varint        : LEB128 variable-length integer (7 payload bits/byte).
//                            Best for open-ended or wide dynamic range (defect rates).
//   • @offset: <N>         : Linear bias offset added before packing (e.g. for signed).
//   • @string: <N>         : String identifier / flag packed in N bits (0 = empty).
//
// Decision Matrix: When to use Varint vs. Fixed Bits (@bits: N):
//   +-------------------------------+----------------------------------------+
//   | Variable Characteristic       | Recommended Encoding & Rationale       |
//   +-------------------------------+----------------------------------------+
//   | Boolean flag                  | Implicit 1 bit (saves 7 bits vs varint)|
//   | UI Dial / Enum (MAX <= 255)   | @bits: N (Dense packing, saves bits)   |
//   | Defect trigger rates (0-1M+)  | @type: varint (1 byte if small or 0,   |
//   |                               |                scales up transparently)|
//   | String selection / filename   | @string: N (Packs presence/ID in N b)  |
//   +-------------------------------+----------------------------------------+
//
// Rule of Thumb:
//   Is the variable a bool?
//    ├── YES ──> No annotation (implicit 1 bit)
//    └── NO  ──> Does it have a fixed UI limit (e.g. MAX <= 255)?
//                 ├── YES ──> Use `@bits: N` where N = ceil(log2(MAX + 1))
//                 └── NO  ──> Use `@type: varint` (open-ended 0 to millions)
//
// BITSTREAM FOOTPRINT:
//   MenuConfigCode paginates codes across 60-character (3x20) LCD screens
//   automatically; keep encodings compact so typical configs stay on 1-2 pages.
//   NOTE: Avoid brace initializers ('{}') inside struct DetectorConfiguration
//   because gen_codec.py parses the struct body up to the closing '};'.
// ============================================================================
struct DetectorConfiguration {
	// Audio & Display
	uint8_t                  volumeStep = 0;                      // @bits: 5
	uint8_t                  noiseStep = 0;                       // @bits: 4
	uint8_t                  pttDelay = 0;                        // @bits: 5 (Units = deciseconds)
	uint8_t                  popcornStep = 0;                     // @bits: 4
	uint8_t                  lcdBrightness = 0;                   // @bits: 8

	// Milepost & Tracks
	bool                     milepostEnable = false;              // Enable for built-in messages
	bool                     milepostDisplay = false;             // Enable for homescreen display
	uint32_t                 milepost = 0;                        // @bits: 17 (Units = decimiles)
	bool                     trackNameEnable = false;             // Enable for built-in messages
	uint8_t                  trackNameId[NUM_TRACKS];             // @bits: 3
	std::string              trackName[NUM_TRACKS];               // Volatile value, not stored in NVM

	// Direction & Rail
	bool                     directionEnable = false;             // Enable for built-in messages
	uint8_t                  direction1NameId = 0;                // @bits: 3
	uint8_t                  direction2NameId = 0;                // @bits: 3
	std::string              direction1Name;                      // Volatile value, not stored in NVM
	std::string              direction2Name;                      // Volatile value, not stored in NVM
	bool                     triggerDirection1Only = false;
	bool                     triggerDirection2Only = false;
	bool                     railNameEnable = false;              // Enable for built-in messages
	uint8_t                  railNameId = 0;                      // @bits: 2
	std::string              railName;                            // Volatile value, not stored in NVM

	// Axles	
	bool                     axleEnable = false;                  // Enable for built-in messages
	uint16_t                 entranceAxles = 0;                   // @bits: 4
	uint16_t                 minAxles = 0;                        // @bits: 7
	
	// Speed
	bool                     speedEnable = false;                 // Enable for built-in messages
	bool                     speedUnitsMph = false;               // True = mph, False = kph
	bool                     speedTypeEnter = false;              // True = entrance speed, False = exit speed
	uint8_t                  minSpeed = 0;                        // @bits: 6
	uint16_t                 speedScale = 0;                      // @bits: 14 (Units = deciscale)
	bool                     tooSlowInExitMsg = false;            // True = in exit message, False = standalone message

	// Length
	bool                     lengthEnable = false;                // Enable for built-in messages

	// Other
	uint8_t                  detectorTimeout = 0;                 // @bits: 5 (Units = seconds)
	uint8_t                  summaryDisplayTime = 0;              // @bits: 6 (Units = seconds)
	uint8_t                  msgRepeatTimeout = 0;                // @bits: 6 (Units = seconds)

	// Temperature
	bool                     temperatureEnable = false;           // Enable for built-in messages
	bool                     temperatureDisplay = false;          // Enable for homescreen display
	bool                     temperatureReal = false;
	bool                     temperatureUnitsF = false;
	float                    minTemperatureC = 0.0f;              // @bits: 8, @offset: 100
	float                    maxTemperatureC = 0.0f;              // @bits: 8, @offset: 100

	// Built-In Defects
	bool                     defectHotJournalEnable = false;
	uint32_t                 defectHotJournalAxleRate = 0;        // @type: varint
	bool                     defectHotWheelEnable = false;
	uint32_t                 defectHotWheelAxleRate = 0;          // @type: varint
	bool                     defectHighImpactWheelEnable = false;
	uint32_t                 defectHighImpactWheelAxleRate = 0;   // @type: varint
	bool                     defectDraggingEquipmentEnable = false;
	uint32_t                 defectDraggingEquipmentAxleRate = 0; // @type: varint
	bool                     defectHighLoadEnable = false;
	uint32_t                 defectHighLoadAxleRate = 0;          // @type: varint
	bool                     defectWideLoadEnable = false;
	uint32_t                 defectWideLoadAxleRate = 0;          // @type: varint

	// Random Integrity Error
	bool                     defectIntegrityEnable = false;
	uint32_t                 defectIntegrityTrainRate = 0;        // @type: varint

	// Messages
	bool                     entranceMessageEnable = false;
	bool                     alertMessageEnable = false;

	// Exit Config
	bool                     talkOnDefectOnly = false;
	uint8_t                  ordinalTypeId = 0;                   // @bits: 3
	uint8_t                  maxDefects = 0;                      // @bits: 4

	// Operation Mode
	bool                     infrastructureMode = false;
	
	// Vocab
	bool                     externalVocabPresent = false;        // Volatile value, not stored in NVM
	std::string              vocabSelected;                       // @string: 8
	std::vector<std::string> vocabsAvailable;                     // Loaded at runtime, not stored in NVM

	// Config Tracking
	bool                     externalConfigPresent = false;       // Volatile value, not stored in NVM
	bool                     externalMessagesPresent = false;     // Volatile value, not stored in NVM
	bool                     externalTrackNamePresent[NUM_TRACKS];// Volatile value, not stored in NVM
	bool                     externalDirection1NamePresent = false; // Volatile value, not stored in NVM
	bool                     externalDirection2NamePresent = false; // Volatile value, not stored in NVM
	bool                     externalRailNamePresent = false;     // Volatile value, not stored in NVM
	bool                     externalVocabSelectedPresent = false; // Volatile value, not stored in NVM
	bool                     externalIntegrityTrainRatePresent = false; // Volatile value, not stored in NVM
	bool                     externalIntegrityEnablePresent = false; // Volatile value, not stored in NVM
	bool                     externalMaxDefectsPresent = false;   // Volatile value, not stored in NVM
	
	// Misc Stuff
	uint8_t                  minAxleTime = 0;                     // @bits: 8 (100us increments)
};

void loadConfiguration(DetectorConfiguration* cfg);
void saveConfiguration(DetectorConfiguration* cfg);
void printConfiguration(DetectorConfiguration* cfg);
void resetConfiguration(void);

void updateTrackNames(DetectorConfiguration* cfg);
void updateDirectionNames(DetectorConfiguration* cfg);
void updateRailNames(DetectorConfiguration* cfg);

int16_t getMinTemperature(DetectorConfiguration* cfg);
int16_t getMaxTemperature(DetectorConfiguration* cfg);
void setMinTemperature(DetectorConfiguration* cfg, int16_t temperature);
void setMaxTemperature(DetectorConfiguration* cfg, int16_t temperature);