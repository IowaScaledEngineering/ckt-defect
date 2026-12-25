/*************************************************************************
Title:    Axle Counter Functions
Authors:  Michael Petersen <railfan@drgw.net>
File:     axle.cpp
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
#include <esp_timer.h>

#include "common.h"
#include "io.h"
#include "axle.h"

static volatile uint32_t axleCount[NUM_TRACKS];
static volatile uint32_t exitAxleCount[NUM_TRACKS];
static volatile unsigned long firstAxleTime[NUM_TRACKS];
static volatile unsigned long currentAxleTime[NUM_TRACKS];
static volatile unsigned long lastExitAxleTime[NUM_TRACKS];
static volatile unsigned long entranceDeltaMicros[NUM_TRACKS];
static volatile unsigned long exitDeltaMicros[NUM_TRACKS];
static volatile uint8_t direction[NUM_TRACKS];  // 1 = 1->2, 2 = 2->1, 0 (or anything else) = unknown
static volatile uint32_t minAxleTimeMicroseconds = 5000;

enum class AxleIsrState
{
	IDLE,
	SPEED_1,
	COUNT_1,
	SPEED_2,
	COUNT_2,
};

static volatile AxleIsrState axleIsrState[NUM_TRACKS] = { AxleIsrState::IDLE, AxleIsrState::IDLE };
static portMUX_TYPE axleMux = portMUX_INITIALIZER_UNLOCKED;

/*
   ISR Notes:

   Capture time first thing to avoid jitter from the state machine.

   Exit time can give weird intermediate results, if the truck wheelbase is
      shorter than the sensor distance.  But, in the end, it will always
      give the delta of the last wheel (assuming no backup moves, in which
      case it's screwed up anyway).
   
   The state machines will always end up stuck in either the COUNT_1 or
      COUNT_2 states.  axleReset() should be called to clean up once
      timeout is detected in the main loop and the information is read.

   arg encodes (track << 1) | sensorIdx (0 = sensor 1, 1 = sensor 2) directly
      in a pointer-sized integer so this IRAM_ATTR handler never reads Flash.
*/

static constexpr uintptr_t encodeAxleIsrArg(uint32_t track, uint32_t sensorIdx)
{
	return (static_cast<uintptr_t>(track) << 1) | static_cast<uintptr_t>(sensorIdx & 1u);
}

static void IRAM_ATTR axleIsrHandler(void *arg)
{
	// esp_timer_get_time() returns microseconds since boot and is guaranteed IRAM_ATTR in ESP-IDF
	const unsigned long time = static_cast<unsigned long>(esp_timer_get_time());
	const uintptr_t id = reinterpret_cast<uintptr_t>(arg);
	const uint32_t track = static_cast<uint32_t>(id >> 1);
	if (track >= NUM_TRACKS)
		return;

	const bool isSensor1 = ((id & 1u) == 0u);
	const AxleIsrState mySpeed    = isSensor1 ? AxleIsrState::SPEED_1 : AxleIsrState::SPEED_2;
	const AxleIsrState myCount    = isSensor1 ? AxleIsrState::COUNT_1 : AxleIsrState::COUNT_2;
	const AxleIsrState otherSpeed = isSensor1 ? AxleIsrState::SPEED_2 : AxleIsrState::SPEED_1;
	const AxleIsrState otherCount = isSensor1 ? AxleIsrState::COUNT_2 : AxleIsrState::COUNT_1;

	portENTER_CRITICAL_ISR(&axleMux);
	const AxleIsrState state = axleIsrState[track];
	if (state == AxleIsrState::IDLE)
	{
		axleCount[track] = axleCount[track] + 1;
		firstAxleTime[track] = time;
		currentAxleTime[track] = time;
		direction[track] = isSensor1 ? 1 : 2;
		axleIsrState[track] = mySpeed;
	}
	else if (state == mySpeed || state == myCount)
	{
		if ((time - currentAxleTime[track]) > minAxleTimeMicroseconds)
		{
			axleCount[track] = axleCount[track] + 1;
			currentAxleTime[track] = time;
		}
	}
	else if (state == otherSpeed)
	{
		unsigned long entranceDelta = time - firstAxleTime[track];
		unsigned long exitDelta = time - currentAxleTime[track];
		// Clamp a 0-us simultaneous edge to 1 us so speedMeasured is not locked out
		entranceDeltaMicros[track] = (entranceDelta > 0) ? entranceDelta : 1;
		exitDeltaMicros[track] = (exitDelta > 0) ? exitDelta : 1;
		exitAxleCount[track] = 1;
		lastExitAxleTime[track] = time;
		axleIsrState[track] = otherCount;
	}
	else if (state == otherCount)
	{
		// Guard against exit-sensor bounce and stray timeout glitches once all entered axles have exited
		if (exitAxleCount[track] < axleCount[track] &&
		    (time - lastExitAxleTime[track]) > minAxleTimeMicroseconds)
		{
			unsigned long exitDelta = time - currentAxleTime[track];
			exitDeltaMicros[track] = (exitDelta > 0) ? exitDelta : 1;
			exitAxleCount[track] = exitAxleCount[track] + 1;
			lastExitAxleTime[track] = time;
		}
	}
	else
	{
		axleIsrState[track] = AxleIsrState::IDLE;
	}
	portEXIT_CRITICAL_ISR(&axleMux);
}

void axleInit()
{
	for (uint32_t i = 0; i < NUM_TRACKS; i++)
	{
		axleReset(i);
	}

	gpio_install_isr_service(0);
	gpio_isr_handler_add(AXLE_A1, axleIsrHandler, reinterpret_cast<void*>(encodeAxleIsrArg(0, 0)));
	gpio_isr_handler_add(AXLE_A2, axleIsrHandler, reinterpret_cast<void*>(encodeAxleIsrArg(0, 1)));
	gpio_isr_handler_add(AXLE_B1, axleIsrHandler, reinterpret_cast<void*>(encodeAxleIsrArg(1, 0)));
	gpio_isr_handler_add(AXLE_B2, axleIsrHandler, reinterpret_cast<void*>(encodeAxleIsrArg(1, 1)));
}

void axleSetMinAxleTime(uint32_t timeMicroseconds)
{
	minAxleTimeMicroseconds = timeMicroseconds;
}

uint32_t axleGetCount(uint32_t track)
{
	if (track >= NUM_TRACKS)
		return 0;
	return axleCount[track];
}

// micros() returns an unsigned long
// On ESP32, unsigned long = uint32_t so these returns will be atomic
unsigned long axleGetEntranceDeltaMicros(uint32_t track)
{
	if (track >= NUM_TRACKS)
		return 0;
	return entranceDeltaMicros[track];
}

unsigned long axleGetExitDeltaMicros(uint32_t track)
{
	if (track >= NUM_TRACKS)
		return 0;
	return exitDeltaMicros[track];
}

unsigned long axleGetFirstAxleTime(uint32_t track)
{
	if (track >= NUM_TRACKS)
		return 0;
	return firstAxleTime[track];
}

unsigned long axleGetLatestAxleTime(uint32_t track)
{
	if (track >= NUM_TRACKS)
		return 0;
	return currentAxleTime[track];
}

uint8_t axleGetDirection(uint32_t track)
{
	if (track >= NUM_TRACKS)
		return 0;
	return direction[track];
}

void axleReset(uint32_t track)
{
	if (track >= NUM_TRACKS)
		return;

	portENTER_CRITICAL(&axleMux);
	axleCount[track] = 0;
	exitAxleCount[track] = 0;
	firstAxleTime[track] = 0;
	currentAxleTime[track] = 0;
	lastExitAxleTime[track] = 0;
	entranceDeltaMicros[track] = 0;
	exitDeltaMicros[track] = 0;
	direction[track] = 0;
	axleIsrState[track] = AxleIsrState::IDLE;
	portEXIT_CRITICAL(&axleMux);
}

void axleTerminate(void)
{
	gpio_isr_handler_remove(AXLE_A1);
	gpio_isr_handler_remove(AXLE_A2);
	gpio_isr_handler_remove(AXLE_B1);
	gpio_isr_handler_remove(AXLE_B2);
	gpio_uninstall_isr_service();
}
