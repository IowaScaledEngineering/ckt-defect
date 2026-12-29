/*************************************************************************
Title:    Defect Detector
Authors:  Michael Petersen <railfan@drgw.net>
File:     ckt-defect.c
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
#include <SPI.h>
#include "ff.h"
#include <vector>
#include <algorithm>
#include <string>
#include <sstream>
#include <iomanip>
#include <cmath>
#include "driver/i2s_std.h"
#include "driver/gpio.h"
#include "esp_task_wdt.h"
#include "driver/sdspi_host.h"
#include "esp_vfs_fat.h"
#include "sdmmc_cmd.h"

#include "common.h"
#include "configuration.h"
#include "io.h"
#include "sound.h"
#include "audio.h"
#include "messages.h"
#include "parser.h"
#include "vocab.h"
#include "sfx.h"
#include "axle.h"
#include "display-lcd.h"
#include "src/menu/menu.h"
#include "src/menu/menu-mgr.h"
#include "menu-factory.h"
#include "state-machine.h"
#include "temperature.h"
#include "config-file.h"


// 3 sec watchdog 
#define TWDT_TIMEOUT_MS    3000

static esp_err_t twdtInitResult = ESP_OK;

#ifdef WRAP_TINYUSB_STRING_DESC
extern "C" uint8_t __real_tinyusb_add_string_descriptor(const char *str);
extern "C" uint8_t __wrap_tinyusb_add_string_descriptor(const char *str)
{
	if((NULL != str) && (0 == strcmp(str, "TinyUSB CDC")))
	{
		return __real_tinyusb_add_string_descriptor(USB_PRODUCT);
	}
	return __real_tinyusb_add_string_descriptor(str);
}
#endif

hw_timer_t * timer = NULL;
volatile bool timerTick = false;

void IRAM_ATTR tickTimer(void)
{
	timerTick = true;
}


void setup()
{
	Serial.begin();

	initHardwareRandom();
	ioInit();

	Wire.begin(SDA, SCL);
	// Optional: reduce I2C drive strength from default GPIO_DRIVE_CAP_2 (~20 mA)
	// to GPIO_DRIVE_CAP_0 (~5 mA) to slow falling edges and reduce SDA/SCL crosstalk.
	//gpio_set_drive_capability(SDA, GPIO_DRIVE_CAP_0);
	//gpio_set_drive_capability(SCL, GPIO_DRIVE_CAP_0);

	esp_task_wdt_config_t twdt_config = {
		.timeout_ms = TWDT_TIMEOUT_MS,
		.idle_core_mask = (1 << CONFIG_FREERTOS_NUMBER_OF_CORES) - 1,    // Bitmask of all cores
		.trigger_panic = false,
	};
	twdtInitResult = esp_task_wdt_init(&twdt_config);
	if (twdtInitResult == ESP_ERR_INVALID_STATE)
	{
		twdtInitResult = esp_task_wdt_reconfigure(&twdt_config);
	}
	esp_task_wdt_add(NULL); //add current thread to WDT watch
	esp_task_wdt_reset();

	timer = timerBegin(1000000);                  // 1MHz = 1us
	timerAttachInterrupt(timer, &tickTimer);
	timerAlarm(timer, 10000, true, 0);            // 1us * 10000 = 10ms, autoreload, unlimited reloads
}


void handleSdCardChange(DisplayLcd* lcd, const char* message)
{
	Serial.printf("%s - Initiating countdown to reboot\n", message);

	gpio_set_level(I2S_SD, 0);
	audioMute();
	parserTerminate();
	audioStopPlaying();
	audioTerminate();
	disableAuxRelay();

	if (lcd)
	{
		lcd->clear();
		lcd->backlightOn();
		lcd->gotoxy(0, 1);
		lcd->print(centerString(message, 20).c_str());
		lcd->gotoxy(14, 3);
		lcd->print("REBOOT");
	}

	unsigned long startTime = millis();
	int lastDisplayedSec = -1;

	while (true)
	{
		esp_task_wdt_reset();

		unsigned long elapsed = millis() - startTime;
		int remainingSec = (elapsed >= 10000) ? 0 : (10 - (int)(elapsed / 1000));

		if (remainingSec != lastDisplayedSec)
		{
			lastDisplayedSec = remainingSec;
			if (lcd)
			{
				std::string line = "  Rebooting in " + std::to_string(remainingSec);
				if (line.length() < 20)
				{
					line.append(20 - line.length(), ' ');
				}
				lcd->gotoxy(0, 2);
				lcd->print(line.c_str());
			}
		}

		if (elapsed >= 10000)
		{
			vTaskDelay(pdMS_TO_TICKS(500));
			restartWithDelay(500, lcd);
		}

		if (lcd)
		{
			lcd->readKeys();
			DisplayEvent ev;
			if (lcd->getEvent(&ev) && ev.type == DisplayEventType::KEY_PRESS)
			{
				if (ev.keyNum == 4) // Button 4: REBOOT
				{
					restartWithDelay(500, lcd);
				}
			}
		}

		vTaskDelay(pdMS_TO_TICKS(20));
	}
}

inline void handleSdCardRemoved(DisplayLcd* lcd)
{
	handleSdCardChange(lcd, "SD Card Removed");
}

inline void handleSdCardInserted(DisplayLcd* lcd)
{
	handleSdCardChange(lcd, "SD Card Inserted");
}


static void showSplashScreen(DisplayLcd* lcd)
{
	lcd->clear();
	lcd->backlightOn();
	const uint8_t copyright[8] = {
		0b01110,
		0b11011,
		0b10101,
		0b10111,
		0b10101,
		0b11011,
		0b01110,
		0b00000
	};
	lcd->createCustomChar(0, copyright);

	lcd->gotoxy(3, 0);
	lcd->print("Talking Defect");
	lcd->gotoxy(2, 1);
	lcd->print("Detector ");
	lcd->print(VERSION_STRING);
	lcd->gotoxy(2, 2);
	lcd->print("Iowa Scaled Engr");
	lcd->gotoxy(2, 3);
	lcd->print("www.iascaled.com");
}

static sdmmc_card_t *sdCard = NULL;

static bool mountSdCard(void)
{
	// Direct FatFs Mount via ESP-IDF VFS SDSPI Driver (registers and mounts FatFs drive "0:")
	sdmmc_host_t host = SDSPI_HOST_DEFAULT();
	host.slot = SPI2_HOST;

	// Ensure pins are correctly defined and reset
	gpio_reset_pin((gpio_num_t)SDMOSI);
	gpio_reset_pin((gpio_num_t)SDMISO);
	gpio_reset_pin((gpio_num_t)SDCLK);
	gpio_reset_pin((gpio_num_t)SDCS);

	spi_bus_config_t bus_cfg = {};
	bus_cfg.mosi_io_num = (gpio_num_t)SDMOSI;
	bus_cfg.miso_io_num = (gpio_num_t)SDMISO;
	bus_cfg.sclk_io_num = (gpio_num_t)SDCLK;
	bus_cfg.quadwp_io_num = -1;
	bus_cfg.quadhd_io_num = -1;
	bus_cfg.max_transfer_sz = 0; // Let driver calculate default max transfer size

	// Initialize SPI bus using SPI_DMA_CH_AUTO
	esp_err_t bus_err = spi_bus_initialize(SPI2_HOST, &bus_cfg, SPI_DMA_CH_AUTO);
	if (bus_err != ESP_OK && bus_err != ESP_ERR_INVALID_STATE)
	{
		Serial.printf("SPI Bus Init Failed: %s (0x%X)\n", esp_err_to_name(bus_err), bus_err);
		return false;
	}

	sdspi_device_config_t slot_config = SDSPI_DEVICE_CONFIG_DEFAULT();
	slot_config.gpio_cs = (gpio_num_t)SDCS;
	slot_config.host_id = SPI2_HOST;

	esp_vfs_fat_mount_config_t mount_config = {};
	mount_config.format_if_mount_failed = false;
	mount_config.max_files = 5;
	mount_config.allocation_unit_size = 16 * 1024;

	esp_err_t mount_err = esp_vfs_fat_sdspi_mount("/sdcard", &host, &slot_config, &mount_config, &sdCard);
	if (mount_err == ESP_OK)
	{
		Serial.println("SD Card mounted successfully for FatFs\n");
		return true;
	}

	sdCard = NULL;
	Serial.printf("SD Card mount failed: %s (0x%X)\n", esp_err_to_name(mount_err), mount_err);
	return false;
}

static void initVocab(DisplayLcd* lcd, DetectorConfiguration& cfg, const MessageBundle& trackMessages, bool sdCardPresent)
{
	Serial.print('\n');
	Serial.println("ISE Defect Detector");
	Serial.print("Version: ");
	Serial.println(VERSION_STRING);
	Serial.print("Git Rev: ");
	Serial.println(GIT_REV);

	printMemoryUsage();
	printNVSStats();

	// Get unique words required
	std::vector<std::string> words = getUniqueWords(trackMessages, cfg);

	Serial.println("--- Unique Words Found ---");
	for (const auto& word : words)
	{
		Serial.println(word.c_str());
	}
	Serial.println("--------------------------\n");

	// Check for external vocab
	if (sdCardPresent)
	{
		// Needed regardless for selection menu
		vocabFindAvailable(cfg.vocabsAvailable);

		Serial.println("------ Vocabs Found ------");
		for (const auto& v : cfg.vocabsAvailable)
		{
			Serial.println(v.c_str());
		}
		Serial.println("--------------------------");

		cfg.externalVocabPresent = loadExternalVocab(lcd, cfg.vocabSelected, words);

		unsigned long startMillis = millis();
		while (millis() - startMillis < 2000)
		{
			esp_task_wdt_reset();
			vTaskDelay(pdMS_TO_TICKS(50));
		}
	}

	Serial.print("Vocab Selected: ");
	Serial.println(cfg.vocabSelected.c_str());
	Serial.print("External Vocab: ");
	Serial.println(cfg.externalVocabPresent);
	Serial.print('\n');

	// If no SD vocab, load the internal ones
	if (!cfg.externalVocabPresent)
	{
		loadInternalVocab();
	}
}

static float computeClampedSpeed(const DetectorConfiguration& cfg, unsigned long deltaMicros)
{
	if (deltaMicros == 0)
	{
		return 0.0f;
	}
	double rawSpeed = (cfg.speedScale / 10.0) * speedCoef(cfg.speedUnitsMph) / static_cast<double>(deltaMicros);
	if (!std::isfinite(rawSpeed) || rawSpeed < 0.0)
	{
		return 0.0f;
	}
	if (rawSpeed > static_cast<double>(SPEED_MAX))
	{
		return static_cast<float>(SPEED_MAX);
	}
	return static_cast<float>(rawSpeed);
}

static void processAxleTimeout(uint32_t trackIdx, const DetectorConfiguration& cfg, DataBundle& trackData)
{
	// Calculate exit speed
	unsigned long exitDelta = axleGetExitDeltaMicros(trackIdx);
	if (exitDelta > 0)
	{
		trackData.speedFloatExit = computeClampedSpeed(cfg, exitDelta);
		if (!cfg.speedTypeEnter)
		{
			// Overwrite speed with exit speed
			trackData.speed = static_cast<uint16_t>(trackData.speedFloatExit + 0.5f);
			trackData.speedMeasured = true;
		}
	}
	else
	{
		trackData.speedFloatExit = 0.0f;
	}

	// Calculate train length using average of entrance and exit speed
	// Fall back to entrance speed if exit speed wasn't measured
	double avgSpeed = 0.0;
	if (trackData.speedFloatEnter > 0.0f && trackData.speedFloatExit > 0.0f)
	{
		avgSpeed = (trackData.speedFloatEnter + trackData.speedFloatExit) * 0.5;
	}
	else if (trackData.speedFloatEnter > 0.0f)
	{
		avgSpeed = trackData.speedFloatEnter;
	}
	else if (trackData.speedFloatExit > 0.0f)
	{
		avgSpeed = trackData.speedFloatExit;
	}

	unsigned long durationMicros = axleGetLatestAxleTime(trackIdx) - axleGetFirstAxleTime(trackIdx);
	trackData.lengthFloat = static_cast<float>(avgSpeed * lengthCoef(cfg.speedUnitsMph) * static_cast<double>(durationMicros));
	trackData.length = static_cast<uint32_t>(trackData.lengthFloat + 0.5f);

	// Print some data if leaving timeout state (-> reset)
	Serial.print("Track ");
	Serial.println((char)('A' + trackIdx));
	Serial.print("Total Axles: ");
	Serial.println(trackData.totalAxles);
	Serial.print("Speed: ");
	Serial.print(trackData.speed);
	Serial.print(" (");
	Serial.print(trackData.speedFloatEnter);
	Serial.print(" --> ");
	Serial.print(trackData.speedFloatExit);
	Serial.println(")");
	Serial.print("Length: ");
	Serial.print(trackData.length);
	Serial.print(" (");
	Serial.print(trackData.lengthFloat);
	Serial.println(")");
	Serial.print("Duration: ");
	Serial.print(durationMicros / 1000000.0, 3);
	Serial.print(" s (");
	Serial.print(durationMicros);
	Serial.println(" us)");
}

static void processTrackStateMachines(
	const DetectorConfiguration& cfg,
	DataBundle data[NUM_TRACKS],
	std::array<IrStateMachine, 2>& irStateMachines,
	std::array<AxleStateMachine, 2>& axleStateMachines,
	std::array<DetectorStateMachine, 2>& detectorStateMachines)
{
	// Update the axle counts
	for (uint32_t i = 0; i < NUM_TRACKS; i++)
	{
		data[i].axleCountLive = axleGetCount(i);
		data[i].axleTime = axleGetLatestAxleTime(i);
	}

	// Update State Machines
	for (uint32_t i = 0; i < NUM_TRACKS; i++)
	{
		irStateMachines[i].update();
		axleStateMachines[i].update();

		if (AxleState::RESET == axleStateMachines[i].getCurrentState())
		{
			axleReset(i);
		}
		else
		{
			if ((axleGetDirection(i) > 0) && (0 == data[i].direction))
			{
				// Save direction
				data[i].direction = axleGetDirection(i);
			}

			unsigned long entranceDelta = axleGetEntranceDeltaMicros(i);
			if ((entranceDelta > 0) && !data[i].speedMeasured)
			{
				// Calculate entrance speed
				data[i].speedFloatEnter = computeClampedSpeed(cfg, entranceDelta);
				data[i].speed = static_cast<uint16_t>(data[i].speedFloatEnter + 0.5f);
				data[i].speedMeasured = true;
			}

			if (AxleState::TIMEOUT == axleStateMachines[i].getCurrentState())
			{
				processAxleTimeout(i, cfg, data[i]);
			}
		}

		// Finally, update the main detector state machine
		detectorStateMachines[i].update();

		data[i].active = (DetectorState::IDLE != detectorStateMachines[i].getCurrentState());
	}
}

static void processSerialCommands(DetectorConfiguration& cfg, DisplayLcd* lcd)
{
	if (Serial.available() <= 0)
		return;

	uint8_t serialChar = Serial.read();
	switch (serialChar)
	{
		case '+':
			if (cfg.volumeStep < VOL_STEP_MAX)
			{
				cfg.volumeStep++;
				audioSetVolumeStep(cfg.volumeStep);
				saveConfiguration(&cfg);
			}
			break;
		case '-':
			if (cfg.volumeStep > 0)
			{
				cfg.volumeStep--;
				audioSetVolumeStep(cfg.volumeStep);
				saveConfiguration(&cfg);
			}
			break;
		case '~':
			Serial.println("Clearing preferences and restarting...");
			resetConfiguration();
			loadConfiguration(&cfg);
			saveConfiguration(&cfg);
			restartWithDelay(2000, lcd);
			break;
	}
}

static void processSdCardDetect(DisplayLcd* lcd, bool& sdCardInserted, unsigned long& sdDetectTime)
{
	if (sdCardInserted)
	{
		if (1 == gpio_get_level(SDDET))
		{
			// Card removed
			if ((millis() - sdDetectTime) > 500)  // Need 500ms of continuous removal
			{
				Serial.println("SD Card Removed");
				sdCardInserted = false;
				handleSdCardRemoved(lcd);
			}
		}
		else
		{
			sdDetectTime = millis();
		}
	}
	else
	{
		if (0 == gpio_get_level(SDDET))
		{
			// Card inserted
			if ((millis() - sdDetectTime) > 500)  // Need 500ms of continuous insertion
			{
				Serial.println("SD Card Inserted");
				sdCardInserted = true;
				handleSdCardInserted(lcd);
			}
		}
		else
		{
			sdDetectTime = millis();
		}
	}
}


void loop()
{
	static DetectorConfiguration cfg;
	static MessageBundle trackMessages;
	static DataBundle data[NUM_TRACKS];
	
	DisplayLcd *lcd = new DisplayLcd();
	bool displayPresent = true;  // Start assuming it's there so we don't take the refresh delay initially
	bool oldDisplayPresent = true;
	bool lcdRefresh = false;

	cfg.externalConfigPresent = false;
	cfg.externalVocabPresent = false;

	static TemperatureManager temperatureMgr(&cfg);
	unsigned long temperatureUpdateTime = millis();

	bool sdCardInserted = (gpio_get_level(SDDET) == 0);
	unsigned long sdDetectTime = millis();

	static std::array<IrStateMachine, 2> irStateMachines = {
		IrStateMachine(&cfg, &data[0]),
		IrStateMachine(&cfg, &data[1])
	};

	static std::array<AxleStateMachine, 2> axleStateMachines = {
		AxleStateMachine(&cfg, &data[0]),
		AxleStateMachine(&cfg, &data[1])
	};

	static std::array<DetectorStateMachine, 2> detectorStateMachines = {
		DetectorStateMachine(&cfg, &data[0], &trackMessages, 0),
		DetectorStateMachine(&cfg, &data[1], &trackMessages, 1)
	};

	uint32_t centisecs = 0;
	bool decisecsTick = true; // Trigger initially
	uint32_t decisecs = 0;
	bool secondsTick = true;  // Trigger initially

	esp_task_wdt_reset();

	// Read NVM configuration
	loadConfiguration(&cfg);
	axleSetMinAxleTime(cfg.minAxleTime * 100);
	// Preload the name strings based on loaded configuration.  Might be overwritten below by SD card.
	updateTrackNames(&cfg);
	updateDirectionNames(&cfg);
	updateRailNames(&cfg);

	audioSetVolumeStep(cfg.volumeStep);
	audioSetNoiseStep(cfg.noiseStep);
	audioSetPopcornStep(cfg.popcornStep);
	lcd->setBrightness(cfg.lcdBrightness);
	audioSetVolumeUpCoef(10);
	audioSetVolumeDownCoef(8);
	audioSetPttDelay(100 * cfg.pttDelay);
	audioSetPttEnableCallback(enableAuxRelay);
	audioSetPttDisableCallback(disableAuxRelay);

	// Load sound effects early so config errors can play the alert horn
	loadSfx();

	showSplashScreen(lcd);

	sdCardInserted = (gpio_get_level(SDDET) == 0);
	sdDetectTime = millis();
	bool sdCardPresent = sdCardInserted ? mountSdCard() : false;

	// Read external config file if SD card is present
	if (sdCardPresent)
	{
		loadExternalConfigFile("config.txt", cfg, trackMessages, lcd);
		esp_task_wdt_reset();
	}

	// Update messages (sets default if no config file present or no messages specified, otherwise skips)
	updateMessages(trackMessages, cfg);

	// Create menus (initialized with visibility reflecting config.txt overrides)
	auto menus = createAppMenu(cfg, lcd, data, trackMessages, detectorStateMachines);

	Menu::setDisplay(lcd);
	Menu::setTimingCallback(millis); 
	Menu::setInitialHoldDelay(1000);
	Menu::setHoldDelay(400);
	Menu::setLongHoldDelay(3000);
	Menu::setFastDelay(100);

	MenuManager menuManager(menus);

	// Wait for serial to initialize
	while(millis() < 3000)
	{
		esp_task_wdt_reset();
		vTaskDelay(pdMS_TO_TICKS(50));
	}

	if (twdtInitResult != ESP_OK)
	{
		Serial.printf("! TWDT init/reconfigure failed: %d (%s)\n",
			(int)twdtInitResult, esp_err_to_name(twdtInitResult));
	}

	if (sdCardInserted && !sdCardPresent)
	{
		Serial.println("! SD Card inserted but failed to mount; falling back to internal vocab.");
		if (lcd)
		{
			lcd->clear();
			lcd->gotoxy(0, 1);
			lcd->print(centerString("Invalid SD Card", 20).c_str());
			lcd->gotoxy(0, 2);
			lcd->print(centerString("Using Internal Vocab", 20).c_str());
			unsigned long startMillis = millis();
			while (millis() - startMillis < 2000)
			{
				esp_task_wdt_reset();
				vTaskDelay(pdMS_TO_TICKS(50));
			}
		}
	}

	initVocab(lcd, cfg, trackMessages, sdCardPresent);

	// Initialize temperature after config is loaded, but before menu starts running
	temperatureMgr.begin();

	menuManager.begin();
	menuManager.process();  // Call once here to get things going

	// Print configuration values
	Serial.println("Messages:");
	Serial.println("---------");
	printMessages(&trackMessages);
	Serial.print('\n');
	Serial.println("Configuration:");
	Serial.println("--------------");
	printConfiguration(&cfg);
	Serial.print('\n');

	esp_task_wdt_reset();

	audioInit();
	parserInit();
	axleInit();

	audioUnmute();

	printMemoryUsage();

	if (sdCardInserted && gpio_get_level(SDDET) != 0)
	{
		sdCardInserted = false;
		handleSdCardRemoved(lcd);
	}
	else if (!sdCardInserted && gpio_get_level(SDDET) == 0)
	{
		sdCardInserted = true;
		handleSdCardInserted(lcd);
	}

	// Refresh SD debounce timer right before entering the main loop
	sdDetectTime = millis();

	while(1)
	{
		esp_task_wdt_reset();

		// Do things on 10ms interval
		if(timerTick)
		{
setTestPoint(TP2);
			timerTick = false;
			audioProcessVolume();
			displayPresent = lcd->readKeys();

			menuManager.process();
clrTestPoint(TP2);
			if(++centisecs >= 10)
			{
				centisecs -= 10;
				decisecsTick = true;
			}
		}
		
		// Do things on a 100ms interval
		if(decisecsTick)
		{
			decisecsTick = false;
			ioProcessInputs();

			data[0].irInput = getIrA();
			data[0].axleInput1 = getAxleA1();
			data[0].axleInput2 = getAxleA2();

			data[1].irInput = getIrB();
			data[1].axleInput1 = getAxleB1();
			data[1].axleInput2 = getAxleB2();

			// Refresh display if needed
			if(lcdRefresh)
			{
				Serial.println("*** Refreshing display ***");
				lcd->refresh();
				lcdRefresh = false;
			}
			else if(displayPresent && !oldDisplayPresent)
			{
				lcdRefresh = true;  // Refresh next time through to give things time to settle
			}
			oldDisplayPresent = displayPresent;

			if(++decisecs >= 10)
			{
				decisecs -= 10;
				secondsTick = true;
			}
		}

		// Do things on a 1s interval
		if(secondsTick)
		{
			secondsTick = false;
//			printMemoryUsage();
		}

		// Update temperature every 10 sec
		if( (millis()-temperatureUpdateTime) >= 10000 )
		{
			temperatureUpdateTime = millis();
			temperatureMgr.update();
		}
		
		processTrackStateMachines(cfg, data, irStateMachines, axleStateMachines, detectorStateMachines);
		processSerialCommands(cfg, lcd);
		processSdCardDetect(lcd, sdCardInserted, sdDetectTime);

		vTaskDelay(1);
	}
}
