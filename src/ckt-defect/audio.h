/*************************************************************************
Title:    I2S Audio Functions
Authors:  Michael Petersen <railfan@drgw.net>
File:     audio.h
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

#pragma once

#include "sound.h"

struct WavSound {
	Sound *wav = nullptr;
	bool seamlessPlay = false;
	bool owned = false;  // true if consumer owns wav and must delete it after close()
};

void audioStopPlaying(void);
bool audioIsPlaying(void);

void audioSetVolumeStep(uint8_t);
uint8_t audioGetVolumeStep(void);
void audioSetVolumeUpCoef(uint8_t);
uint8_t audioGetVolumeUpCoef(void);
void audioSetVolumeDownCoef(uint8_t);
uint8_t audioGetVolumeDownCoef(void);

// --- Noise Control Functions ---
void audioSetNoiseStep(uint8_t newNoiseStep);
uint8_t audioGetNoiseStep(void);
void audioSetPopcornStep(uint8_t newPopcornStep);
uint8_t audioGetPopcornStep(void);

void audioSetPttDelay(uint32_t milliseconds);
uint32_t audioGetPttDelay(void);
void audioSetPttEnableCallback(void (*callback)(void));
void audioSetPttDisableCallback(void (*callback)(void));

void audioMute(void);
void audioUnmute(void);
bool audioIsMuted(void);

bool audioQueueEmpty(void);
bool audioQueuePush(WavSound* wavSound, TickType_t ticksToWait = portMAX_DELAY);
BaseType_t audioQueuePop(WavSound* wavSound);

void audioProcessVolume(void);

void audioInit(void);
void audioTerminate(void);
