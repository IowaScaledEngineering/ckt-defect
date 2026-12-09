/*************************************************************************
Title:    I2S Audio Functions
Authors:  Michael Petersen <railfan@drgw.net>
File:     audio.cpp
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
#include <SPI.h>
#include <atomic>
#include <stdlib.h>
#include "driver/i2s_std.h"
#include "driver/gpio.h"
#include "esp_task_wdt.h"

#include "common.h"
#include "io.h"
#include "sound.h"
#include "audio.h"

// Frames per I2S DMA buffer
#define I2S_NFRAMES   240
// Number of I2S DMA buffers
#define I2S_NBUFFERS    6

static i2s_chan_handle_t i2s_tx_handle = NULL;
static std::atomic<bool> i2sEnabled{false};

static void releaseWavSound(WavSound& ws)
{
	if(nullptr != ws.wav)
	{
		ws.wav->close();
		if(ws.owned)
		{
			delete ws.wav;
		}
		ws.wav = nullptr;
		ws.owned = false;
	}
}

static void audioDisableOutput(void)
{
	gpio_set_level(I2S_SD, 0);  // Disable amplifier
	if(i2sEnabled.load(std::memory_order_acquire) && NULL != i2s_tx_handle)
	{
		i2s_channel_disable(i2s_tx_handle);
		i2sEnabled.store(false, std::memory_order_release);
	}
}

static void audioEnableOutput(void)
{
	if(!i2sEnabled.load(std::memory_order_acquire) && NULL != i2s_tx_handle)
	{
		if(ESP_OK == i2s_channel_enable(i2s_tx_handle))
		{
			i2sEnabled.store(true, std::memory_order_release);
		}
	}
	if(i2sEnabled.load(std::memory_order_acquire))
	{
		gpio_set_level(I2S_SD, 1);  // Enable amplifier
	}
}

static QueueHandle_t wavSoundQueue = NULL;

typedef enum
{
	PLAYER_IDLE,
	PLAYER_PTT_DELAY,
	PLAYER_INIT,
	PLAYER_RECONFIGURE,
	PLAYER_PLAY,
	PLAYER_FLUSH,
	PLAYER_FLUSHING,
	PLAYER_RESET,
} PlayerState;

static std::atomic<PlayerState> playerState{PLAYER_IDLE};
static std::atomic<bool> stopPlayer{false};
static std::atomic<bool> killPlayer{false};

static std::atomic<bool> unmute{false};
static std::atomic<uint8_t> audioVolumeStep{VOL_STEP_NOM};
static std::atomic<uint16_t> audioVolume{0};
static std::atomic<uint8_t> audioVolumeUpCoef{1};
static std::atomic<uint8_t> audioVolumeDownCoef{1};
static const uint16_t volumeLevels[] = {
		0,      // 0
		100,
		200,
		300,
		400,
		500,
		600,
		700,
		800,
		900,
		1000,   // 10
		1900,
		2800,
		3700,
		4600,
		5500,
		6400,
		7300,
		8200,
		9100,
		10000,  // 20
		11000,
		12000,
		13000,
		14000,
		15000,
		16000,
		17000,
		18000,
		19000,
		20000,  // 30
};

// --- Programmable Noise Levels & Step Control ---
static std::atomic<uint8_t> audioNoiseStep{0};
static std::atomic<uint8_t> audioPopcornStep{0};
static const uint16_t noiseLevels[] = {
		0,      // 0
		40,
		80,
		270,
		640,
		1250,
		2160,
		3430,
		5120,
		7290,
		10000    // 10
};

// --- 4th Order High-Pass Filter (375 Hz @ 16 kHz) ---
struct Biquad {
	float b0, b1, b2, a1, a2;
	float x1 = 0.0f, x2 = 0.0f;
	float y1 = 0.0f, y2 = 0.0f;

	float process(float input) {
		float output = b0 * input + b1 * x1 + b2 * x2 - a1 * y1 - a2 * y2;
		x2 = x1;
		x1 = input;
		y2 = y1;
		y1 = output;
		return output;
	}
};

struct HighPass4thOrder {
	// Coefficients calculated for 4th-order High-Pass Butterworth (Fc=375Hz, Fs=16000Hz)
	Biquad stage1 = { 0.832960f, -1.665920f, 0.832960f, -1.570583f, 0.761259f };
	Biquad stage2 = { 0.895584f, -1.791168f, 0.895584f, -1.688663f, 0.893674f };

	float process(float input) {
		return stage2.process(stage1.process(input));
	}
};

static HighPass4thOrder noiseFilter;

using AudioCallback = void (*)(void);
static std::atomic<uint32_t> audioPttDelayMillis{0};
static std::atomic<AudioCallback> pttEnable{nullptr};
static std::atomic<AudioCallback> pttDisable{nullptr};

static uint32_t dmaBufferSize;

static TaskHandle_t audioPumpHandle = NULL;


void audioStopPlaying(void)
{
	stopPlayer.store(true, std::memory_order_release);
}


bool audioIsPlaying(void)
{
	return (PLAYER_IDLE != playerState.load(std::memory_order_acquire));
}


void audioSetVolumeStep(uint8_t newVolumeStep)
{
	if (newVolumeStep < (sizeof(volumeLevels) / sizeof(volumeLevels[0])))
	{
		audioVolumeStep.store(newVolumeStep, std::memory_order_relaxed);
	}
}


uint8_t audioGetVolumeStep(void)
{
	return audioVolumeStep.load(std::memory_order_relaxed);
}


void audioSetNoiseStep(uint8_t newNoiseStep)
{
	if (newNoiseStep < (sizeof(noiseLevels) / sizeof(noiseLevels[0])))
	{
		audioNoiseStep.store(newNoiseStep, std::memory_order_relaxed);
	}
}


uint8_t audioGetNoiseStep(void)
{
	return audioNoiseStep.load(std::memory_order_relaxed);
}


void audioSetPopcornStep(uint8_t newPopcornStep)
{
	if (newPopcornStep < (sizeof(noiseLevels) / sizeof(noiseLevels[0])))
	{
		audioPopcornStep.store(newPopcornStep, std::memory_order_relaxed);
	}
}


uint8_t audioGetPopcornStep(void)
{
	return audioPopcornStep.load(std::memory_order_relaxed);
}


void audioSetVolumeUpCoef(uint8_t value)
{
	audioVolumeUpCoef.store((value == 0) ? 1 : value, std::memory_order_relaxed);
}


uint8_t audioGetVolumeUpCoef(void)
{
	return audioVolumeUpCoef.load(std::memory_order_relaxed);
}


void audioSetVolumeDownCoef(uint8_t value)
{
	audioVolumeDownCoef.store((value == 0) ? 1 : value, std::memory_order_relaxed);
}


uint8_t audioGetVolumeDownCoef(void)
{
	return audioVolumeDownCoef.load(std::memory_order_relaxed);
}


void audioMute(void)
{
	unmute.store(false, std::memory_order_relaxed);
}


void audioUnmute(void)
{
	unmute.store(true, std::memory_order_relaxed);
	if (i2sEnabled.load(std::memory_order_acquire))
	{
		gpio_set_level(I2S_SD, 1);
	}
}


void audioSetPttDelay(uint32_t milliseconds)
{
	audioPttDelayMillis.store(milliseconds, std::memory_order_relaxed);
}

uint32_t audioGetPttDelay(void)
{
	return audioPttDelayMillis.load(std::memory_order_relaxed);
}

void audioSetPttEnableCallback(void (*callback)(void))
{
	pttEnable.store(callback, std::memory_order_release);
}

void audioSetPttDisableCallback(void (*callback)(void))
{
	pttDisable.store(callback, std::memory_order_release);
}



bool audioIsMuted(void)
{
	return (!unmute.load(std::memory_order_relaxed) && (0 == audioVolume.load(std::memory_order_relaxed)));
}


bool audioQueueEmpty(void)
{
	if(NULL == wavSoundQueue)
		return true;
	if(0 == uxQueueMessagesWaiting(wavSoundQueue))
		return true;
	else
		return false;
}


bool audioQueuePush(WavSound* wavSound, TickType_t ticksToWait)
{
	if(NULL == wavSoundQueue || nullptr == wavSound)
		return false;
	return (xQueueSend(wavSoundQueue, wavSound, ticksToWait) == pdTRUE);
}


BaseType_t audioQueuePop(WavSound* wavSound)
{
	if(NULL == wavSoundQueue || nullptr == wavSound)
		return pdFALSE;
	return xQueueReceive(wavSoundQueue, wavSound, portMAX_DELAY);
}


void audioProcessVolume(void)
{
	uint16_t deltaVolume;
	uint16_t curVolume = audioVolume.load(std::memory_order_relaxed);
	uint8_t step = audioVolumeStep.load(std::memory_order_relaxed);
	uint8_t upCoef = audioVolumeUpCoef.load(std::memory_order_relaxed);
	uint8_t downCoef = audioVolumeDownCoef.load(std::memory_order_relaxed);
	if (upCoef == 0) upCoef = 1;
	if (downCoef == 0) downCoef = 1;
	uint16_t volumeTarget = unmute.load(std::memory_order_relaxed) ? volumeLevels[step] : 0;

	if(curVolume < volumeTarget)
	{
		deltaVolume = (volumeTarget - curVolume);
		if((deltaVolume > 0) && (deltaVolume < upCoef))
			deltaVolume = upCoef;  // Make sure it goes all the way to min or max
		curVolume += deltaVolume / upCoef;
		audioVolume.store(curVolume, std::memory_order_relaxed);
	}
	else if(curVolume > volumeTarget)
	{
		deltaVolume = (curVolume - volumeTarget);
		if((deltaVolume > 0) && (deltaVolume < downCoef))
			deltaVolume = downCoef;  // Make sure it goes all the way to min or max
		curVolume -= deltaVolume / downCoef;
		audioVolume.store(curVolume, std::memory_order_relaxed);
	}
}


static void audioPump(void *args)
{
	int16_t sampleValue;
	size_t bytesWritten;
	i2s_std_clk_config_t clk_cfg;
	uint32_t outputValue;
	WavSound wavSound;
	uint32_t oldSampleRate = 0;
	uint32_t flushCount = 0;
	unsigned long timeoutStartTime = 0;
	unsigned long pttStartTime = 0;

	playerState.store(PLAYER_RESET, std::memory_order_release);

	while(1)
	{
		switch(playerState.load(std::memory_order_relaxed))
		{
			case PLAYER_IDLE:
			{
				// Block until a sound arrives in wavSoundQueue (50 ms timeout to check killPlayer)
				WavSound peekSound;
				if(xQueuePeek(wavSoundQueue, &peekSound, pdMS_TO_TICKS(50)) == pdTRUE)
				{
					// Queue not empty
					pttStartTime = millis();
					AudioCallback enableCb = pttEnable.load(std::memory_order_acquire);
					if(nullptr != enableCb)
					{
						enableCb();
					}
					playerState.store(PLAYER_PTT_DELAY, std::memory_order_release);
				}
				break;
			}

			case PLAYER_PTT_DELAY:
				if(stopPlayer.load(std::memory_order_acquire))
				{
					stopPlayer.store(false, std::memory_order_release);
					WavSound discarded;
					while(xQueueReceive(wavSoundQueue, &discarded, 0) == pdTRUE)
					{
						releaseWavSound(discarded);
					}
					playerState.store(PLAYER_RESET, std::memory_order_release);
				}
				else if((millis() - pttStartTime) >= audioPttDelayMillis.load(std::memory_order_relaxed))
				{
					playerState.store(PLAYER_INIT, std::memory_order_release);
				}
				else
				{
					vTaskDelay(10 / portTICK_PERIOD_MS);
				}
				break;

			case PLAYER_INIT:
				if(stopPlayer.load(std::memory_order_acquire))
				{
					stopPlayer.store(false, std::memory_order_release);
					WavSound discarded;
					while(xQueueReceive(wavSoundQueue, &discarded, 0) == pdTRUE)
					{
						releaseWavSound(discarded);
					}
					playerState.store((oldSampleRate != 0) ? PLAYER_FLUSH : PLAYER_RESET, std::memory_order_release);
				}
				else if(audioQueuePop(&wavSound))  // Should only get here when there is something in the queue, so portMAX_DELAY is fine
				{
					if(nullptr == wavSound.wav)
					{
						playerState.store((!audioQueueEmpty() && wavSound.seamlessPlay)
							? PLAYER_INIT
							: ((oldSampleRate != 0) ? PLAYER_FLUSH : PLAYER_RESET), std::memory_order_release);
						break;
					}
setTestPoint(TP3);
					wavSound.wav->open();         // Open the sound
clrTestPoint(TP3);
					uint32_t sampleRate = wavSound.wav->getSampleRate();
					if(0 == sampleRate)
					{
						releaseWavSound(wavSound);
						playerState.store((!audioQueueEmpty() && wavSound.seamlessPlay)
							? PLAYER_INIT
							: ((oldSampleRate != 0) ? PLAYER_FLUSH : PLAYER_RESET), std::memory_order_release);
					}
					else if(sampleRate == oldSampleRate && i2sEnabled.load(std::memory_order_acquire))
					{
						playerState.store(PLAYER_PLAY, std::memory_order_release);
					}
					else
					{
						playerState.store(PLAYER_RECONFIGURE, std::memory_order_release);
					}
				}
				break;

			case PLAYER_RECONFIGURE:
				clk_cfg = I2S_STD_CLK_DEFAULT_CONFIG(wavSound.wav->getSampleRate());
				audioDisableOutput();
				i2s_channel_reconfig_std_clock(i2s_tx_handle, &clk_cfg);  // Reset sample rate
				audioEnableOutput();
				oldSampleRate = wavSound.wav->getSampleRate();
				playerState.store(PLAYER_PLAY, std::memory_order_release);
				break;

			case PLAYER_PLAY:
				if(stopPlayer.load(std::memory_order_acquire))
				{
					stopPlayer.store(false, std::memory_order_release);
					releaseWavSound(wavSound);
					playerState.store(PLAYER_FLUSH, std::memory_order_release);
				}
				else if(wavSound.wav->available() >= 2)
				{
					// Sound not done, more samples available
setTestPoint(TP4);
					timeoutStartTime = millis();
					sampleValue = wavSound.wav->getNextSample();
					if((millis() - timeoutStartTime) > 150)
					{
						// Getting the next sample took longer than 150ms (5760 bytes @ 44.1kHz = 130ms) so something is wrong (mostly likely the card was removed)
						// Delay task for 1s to allow main loop to clean up
clrTestPoint(TP4);
						vTaskDelay(1000 / portTICK_PERIOD_MS);
setTestPoint(TP4);
					}

					// --- Noise Generation & Pre-Volume Mix ---
					int32_t mixedValue = sampleValue;
					uint8_t noiseStep = audioNoiseStep.load(std::memory_order_relaxed);
					uint8_t popcornStep = audioPopcornStep.load(std::memory_order_relaxed);
					if((noiseStep > 0) || (popcornStep > 0))
					{
						// Raw white noise scaled by audioNoiseStep level
						float rawNoise = (float)((rand() % 65536) - 32768) * 0.2f;
						float scaledWhiteNoise = rawNoise * (noiseLevels[noiseStep] / (float)volumeLevels[VOL_STEP_NOM]);

						// RTS (Random Telegraph Signal) Noise Generation scaled by audioPopcornStep level
						static float rtsState = 1.0f;

						// Target ~20 pops/transitions per second adaptive to active sample rate
						uint32_t currentFs = (wavSound.wav && wavSound.wav->getSampleRate()) ? wavSound.wav->getSampleRate() : 16000;
						float pTransition = 20.0f / (float)currentFs;

						if (((float)rand() / (float)RAND_MAX) < pTransition)
						{
							rtsState = -rtsState; // Discrete state toggle (+1.0 / -1.0)
						}

						float scaledRtsNoise = (rtsState * 32768.0f) * (noiseLevels[popcornStep] / (float)volumeLevels[VOL_STEP_NOM]);

						// Add scaled noise sources together and pass through High-Pass Filter
						float filteredNoise = noiseFilter.process(scaledWhiteNoise + scaledRtsNoise);

						mixedValue += (int32_t)filteredNoise;
					}

					// Apply main audio volume calculation on the mixed sample (64-bit to prevent signed overflow)
					uint16_t curVolume = audioVolume.load(std::memory_order_relaxed);
					int64_t adjustedValue = (static_cast<int64_t>(mixedValue) * curVolume) / volumeLevels[VOL_STEP_NOM];
					if(adjustedValue > 32767)
						sampleValue = 32767;
					else if(adjustedValue < -32768)
						sampleValue = -32768;
					else
						sampleValue = (int16_t)adjustedValue;

					// Combine into 32 bit word (left & right)
					outputValue = (sampleValue<<16) | (sampleValue & 0xffff);
clrTestPoint(TP4);
setTestPoint(TP0);
					i2s_channel_write(i2s_tx_handle, &outputValue, 4, &bytesWritten, portMAX_DELAY);
clrTestPoint(TP0);
				}
				else
				{
					// Sound done, no samples available
					releaseWavSound(wavSound);
					if(!audioQueueEmpty() && wavSound.seamlessPlay)
					{
						// Queue not empty and seamless playing, so grab next
						playerState.store(PLAYER_INIT, std::memory_order_release);
					}
					else
					{
						// Otherwise, flush
						playerState.store(PLAYER_FLUSH, std::memory_order_release);
					}
				}
				break;

			case PLAYER_FLUSH:
				flushCount = 0;
				#pragma GCC diagnostic push
				#pragma GCC diagnostic ignored "-Wimplicit-fallthrough"
				playerState.store(PLAYER_FLUSHING, std::memory_order_release);
				// Intentional fall through so we attempt one flush
			case PLAYER_FLUSHING:
				#pragma GCC diagnostic pop
				outputValue = 0;
				while(i2sEnabled.load(std::memory_order_acquire) && flushCount < dmaBufferSize)
				{
					i2s_channel_write(i2s_tx_handle, &outputValue, sizeof(outputValue), &bytesWritten, portMAX_DELAY);
					flushCount += sizeof(outputValue);
				}
				playerState.store(PLAYER_RESET, std::memory_order_release);
				break;
			
			case PLAYER_RESET:
			{
				AudioCallback disableCb = pttDisable.load(std::memory_order_acquire);
				if(nullptr != disableCb)
				{
					disableCb();
				}
				audioDisableOutput();
				oldSampleRate = 0;
				stopPlayer.store(false, std::memory_order_release);
				playerState.store(PLAYER_IDLE, std::memory_order_release);
				break;
			}
			
			default:
				playerState.store(PLAYER_RESET, std::memory_order_release);
				break;
		}

		if(killPlayer.load(std::memory_order_acquire))
		{
			releaseWavSound(wavSound);
			AudioCallback disableCb = pttDisable.load(std::memory_order_acquire);
			if(nullptr != disableCb)
			{
				disableCb();
			}
			audioDisableOutput();
			playerState.store(PLAYER_IDLE, std::memory_order_release);
			killPlayer.store(false, std::memory_order_release);
			break;  // Escape the while loop
		}
		
	}
	vTaskDelete(NULL);
}


void audioInit(void)
{
	gpio_config_t io_conf = {};

	io_conf.intr_type = GPIO_INTR_DISABLE;
	io_conf.mode = GPIO_MODE_OUTPUT;
	io_conf.pin_bit_mask = (1ULL << I2S_SD);
	io_conf.pull_down_en = GPIO_PULLDOWN_DISABLE;
	io_conf.pull_up_en = GPIO_PULLUP_DISABLE;
	gpio_config(&io_conf); // Apply configuration

	gpio_set_level(I2S_SD, 0);	// Disable amplifier

	wavSoundQueue = xQueueCreate(1, sizeof(WavSound));

	// Default dma_frame_num = 240, dma_desc_num = 6 (i2s_common.h)
	//    Total DMA size = 240 * 6 * 2 * 16 / 8 = 5760 bytes
	i2s_chan_config_t chan_cfg = I2S_CHANNEL_DEFAULT_CONFIG(I2S_NUM_AUTO, I2S_ROLE_MASTER);
	chan_cfg.dma_frame_num = I2S_NFRAMES;
	chan_cfg.dma_desc_num = I2S_NBUFFERS;
	Serial.print("dma_frame_num: ");
	Serial.println(chan_cfg.dma_frame_num);
	Serial.print("dma_desc_num: ");
	Serial.println(chan_cfg.dma_desc_num);
	i2s_new_channel(&chan_cfg, &i2s_tx_handle, NULL);

	i2s_std_config_t std_cfg = {
		.clk_cfg = I2S_STD_CLK_DEFAULT_CONFIG(16000),
		.slot_cfg = I2S_STD_PHILIPS_SLOT_DEFAULT_CONFIG(I2S_DATA_BIT_WIDTH_16BIT, I2S_SLOT_MODE_STEREO),
		.gpio_cfg = {
			.mclk = I2S_GPIO_UNUSED,
			.bclk = I2S_BCLK,
			.ws = I2S_LRCLK,
			.dout = I2S_DOUT,
			.din = I2S_GPIO_UNUSED,
			.invert_flags = {
				.mclk_inv = false,
				.bclk_inv = false,
				.ws_inv = false,
			},
		},
	};

	i2s_channel_init_std_mode(i2s_tx_handle, &std_cfg);
	i2sEnabled.store(false, std::memory_order_release);

	i2s_chan_info_t chan_info;
	i2s_channel_get_info(i2s_tx_handle, &chan_info);
	dmaBufferSize = chan_info.total_dma_buf_size;
	Serial.print("DMA buffer size: ");
	Serial.println(dmaBufferSize);

	stopPlayer.store(false, std::memory_order_release);
	killPlayer.store(false, std::memory_order_release);
	xTaskCreate(audioPump, "audioPump", 8192, NULL, AUDIO_TASK_PRIORITY, &audioPumpHandle);
}


void audioTerminate(void)
{
	gpio_set_level(I2S_SD, 0);	// Disable amplifier
	if(NULL != audioPumpHandle)
	{
		killPlayer.store(true, std::memory_order_release);
		while(killPlayer.load(std::memory_order_acquire))
		{
			esp_task_wdt_reset();
			vTaskDelay(pdMS_TO_TICKS(10));  // Wait for the task to terminate
		}
		audioPumpHandle = NULL;
	}
	AudioCallback disableCb = pttDisable.load(std::memory_order_acquire);
	if(nullptr != disableCb)
	{
		disableCb();
	}
	if(NULL != wavSoundQueue)
	{
		WavSound queuedSound;
		while(xQueueReceive(wavSoundQueue, &queuedSound, 0) == pdTRUE)
		{
			releaseWavSound(queuedSound);
		}
		vQueueDelete(wavSoundQueue);  // Delete the queue
		wavSoundQueue = NULL;
	}
	if(NULL != i2s_tx_handle)
	{
		audioDisableOutput();
		i2s_del_channel(i2s_tx_handle);
		i2s_tx_handle = NULL;
	}
}
