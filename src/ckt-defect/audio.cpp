/*************************************************************************
Title:    I2S Audio Functions
Authors:  Michael Petersen <railfan@drgw.net>
File:     audio.cpp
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
#define I2S_NFRAMES      240
// Number of I2S DMA buffers
#define I2S_NBUFFERS       6
// Frames written per batched i2s_channel_write() call (half a DMA buffer = 7.5 ms @ 16 kHz)
#define I2S_BATCH_FRAMES 120

static uint32_t txBatch[I2S_BATCH_FRAMES];
static const uint32_t zeroBatch[I2S_BATCH_FRAMES] = {};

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

static bool audioEnableOutput(void)
{
	if(!i2sEnabled.load(std::memory_order_acquire) && NULL != i2s_tx_handle)
	{
		esp_err_t err = i2s_channel_enable(i2s_tx_handle);
		if(ESP_OK == err)
		{
			i2sEnabled.store(true, std::memory_order_release);
		}
		else
		{
			Serial.printf("! i2s_channel_enable failed: %d (%s)\n", (int)err, esp_err_to_name(err));
			return false;
		}
	}
	if(i2sEnabled.load(std::memory_order_acquire))
	{
		gpio_set_level(I2S_SD, 1);  // Enable amplifier
		return true;
	}
	return false;
}

static QueueHandle_t wavSoundQueue = NULL;

static void drainAudioQueue(void)
{
	if(NULL == wavSoundQueue)
		return;
	WavSound discarded;
	while(xQueueReceive(wavSoundQueue, &discarded, 0) == pdTRUE)
	{
		releaseWavSound(discarded);
	}
}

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
static std::atomic<bool> audioReady{false};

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

// --- Fixed-Point Q24 4th Order High-Pass Filter (375 Hz @ 16 kHz) ---
// Coefficients are scaled by 2^24; filter state is maintained in Q8 (sample * 256)
// for sub-LSB accuracy with zero soft-float instructions on ESP32-S2.
struct BiquadQ24 {
	int32_t b0, b1, b2, a1, a2;
	int32_t x1 = 0, x2 = 0;
	int32_t y1 = 0, y2 = 0;

	int32_t processQ8(int32_t inputQ8) {
		int64_t acc = static_cast<int64_t>(b0) * inputQ8
		            + static_cast<int64_t>(b1) * x1
		            + static_cast<int64_t>(b2) * x2
		            - static_cast<int64_t>(a1) * y1
		            - static_cast<int64_t>(a2) * y2;
		int32_t outputQ8 = static_cast<int32_t>(acc >> 24);
		x2 = x1;
		x1 = inputQ8;
		y2 = y1;
		y1 = outputQ8;
		return outputQ8;
	}

	void reset(void) {
		x1 = x2 = y1 = y2 = 0;
	}
};

struct HighPass4thOrder {
	// Q24 coefficients for 4th-order High-Pass Butterworth (Fc=375Hz, Fs=16000Hz)
	// Stage 1: b0=0.832960, b1=-1.665920, b2=0.832960, a1=-1.570583, a2=0.761259
	// Stage 2: b0=0.895584, b1=-1.791168, b2=0.895584, a1=-1.688663, a2=0.893674
	BiquadQ24 stage1 = { 13974750, -27949500, 13974750, -26350009, 12771808 };
	BiquadQ24 stage2 = { 15025406, -30050812, 15025406, -28331064, 14993361 };

	int32_t processQ8(int32_t inputQ8) {
		return stage2.processQ8(stage1.processQ8(inputQ8));
	}

	void reset(void) {
		stage1.reset();
		stage2.reset();
	}
};

static HighPass4thOrder noiseFilter;

// Fast lock-free xorshift32 PRNG for audioPump noise generation (replaces mutex-locked rand())
static uint32_t noiseRngState = 0x9E3779B9u;
static inline uint32_t nextNoiseRand(void)
{
	uint32_t x = noiseRngState;
	x ^= x << 13;
	x ^= x >> 17;
	x ^= x << 5;
	noiseRngState = x;
	return x;
}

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


bool audioIsReady(void)
{
	return audioReady.load(std::memory_order_acquire);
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


static BaseType_t audioQueuePop(WavSound* wavSound)
{
	if(NULL == wavSoundQueue || nullptr == wavSound)
		return pdFALSE;
	return xQueueReceive(wavSoundQueue, wavSound, portMAX_DELAY);
}

static bool hasNextSeamlessSound(bool seamlessPlay)
{
	if(!seamlessPlay || NULL == wavSoundQueue)
		return false;
	if(stopPlayer.load(std::memory_order_acquire) || killPlayer.load(std::memory_order_acquire))
		return false;
	if(!audioQueueEmpty())
		return true;
	// Brief peek gives prio-4 parseTask a turn to push the next word before flushing/dropping PTT
	WavSound peekSound;
	return (xQueuePeek(wavSoundQueue, &peekSound, pdMS_TO_TICKS(10)) == pdTRUE);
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
	size_t bytesWritten;
	i2s_std_clk_config_t clk_cfg;
	WavSound wavSound;
	uint32_t oldSampleRate = 0;
	uint32_t flushCount = 0;
	unsigned long timeoutStartTime = 0;
	unsigned long pttStartTime = 0;
	bool rtsPositive = true;

	playerState.store(PLAYER_RESET, std::memory_order_release);

	while(1)
	{
		switch(playerState.load(std::memory_order_relaxed))
		{
			case PLAYER_IDLE:
			{
				if(stopPlayer.load(std::memory_order_acquire))
				{
					stopPlayer.store(false, std::memory_order_release);
					drainAudioQueue();
					break;
				}
				// Block until a sound arrives in wavSoundQueue (50 ms timeout to check killPlayer/stopPlayer)
				WavSound peekSound;
				if(xQueuePeek(wavSoundQueue, &peekSound, pdMS_TO_TICKS(50)) == pdTRUE)
				{
					if(stopPlayer.load(std::memory_order_acquire))
					{
						stopPlayer.store(false, std::memory_order_release);
						drainAudioQueue();
						break;
					}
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
					drainAudioQueue();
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
					drainAudioQueue();
					playerState.store((oldSampleRate != 0) ? PLAYER_FLUSH : PLAYER_RESET, std::memory_order_release);
				}
				else if(audioQueuePop(&wavSound))  // Should only get here when there is something in the queue, so portMAX_DELAY is fine
				{
					if(nullptr == wavSound.wav)
					{
						playerState.store(hasNextSeamlessSound(wavSound.seamlessPlay)
							? PLAYER_INIT
							: ((oldSampleRate != 0) ? PLAYER_FLUSH : PLAYER_RESET), std::memory_order_release);
						break;
					}
setTestPoint(TP3);
					wavSound.wav->open();         // Open the sound
clrTestPoint(TP3);
					uint32_t sampleRate = wavSound.wav->getSampleRate();
					if(0 == sampleRate || wavSound.wav->available() < 2)
					{
						releaseWavSound(wavSound);
						playerState.store(hasNextSeamlessSound(wavSound.seamlessPlay)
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
			{
				if(stopPlayer.load(std::memory_order_acquire))
				{
					stopPlayer.store(false, std::memory_order_release);
					releaseWavSound(wavSound);
					drainAudioQueue();
					playerState.store(PLAYER_RESET, std::memory_order_release);
					break;
				}
				uint32_t targetRate = wavSound.wav->getSampleRate();
				clk_cfg = I2S_STD_CLK_DEFAULT_CONFIG(targetRate);
				audioDisableOutput();
				esp_err_t reconfigErr = i2s_channel_reconfig_std_clock(i2s_tx_handle, &clk_cfg);
				if(ESP_OK != reconfigErr || !audioEnableOutput())
				{
					Serial.printf("! I2S reconfigure/enable failed: %d (%s)\n", (int)reconfigErr, esp_err_to_name(reconfigErr));
					releaseWavSound(wavSound);
					drainAudioQueue();
					playerState.store(PLAYER_RESET, std::memory_order_release);
					break;
				}
				oldSampleRate = targetRate;
				playerState.store(PLAYER_PLAY, std::memory_order_release);
				break;
			}

			case PLAYER_PLAY:
				if(stopPlayer.load(std::memory_order_acquire))
				{
					stopPlayer.store(false, std::memory_order_release);
					releaseWavSound(wavSound);
					drainAudioQueue();
					playerState.store(PLAYER_FLUSH, std::memory_order_release);
				}
				else if(wavSound.wav->available() >= 2)
				{
					// Fill up to I2S_BATCH_FRAMES stereo frames using fixed-point DSP, then write once
setTestPoint(TP4);
					const uint8_t noiseStep = audioNoiseStep.load(std::memory_order_relaxed);
					const uint8_t popcornStep = audioPopcornStep.load(std::memory_order_relaxed);
					const bool noiseActive = (noiseStep > 0) || (popcornStep > 0);
					const int32_t whiteGainQ15 = (noiseStep > 0)
						? static_cast<int32_t>((static_cast<int64_t>(noiseLevels[noiseStep]) * 32768LL + 25000LL) / 50000LL)
						: 0;
					const int32_t rtsAmpQ8 = (popcornStep > 0)
						? static_cast<int32_t>((static_cast<int64_t>(noiseLevels[popcornStep]) * 32768LL * 256LL + 5000LL) / 10000LL)
						: 0;
					uint32_t currentFs = wavSound.wav->getSampleRate();
					if (currentFs <= 20)
						currentFs = 16000;
					const uint32_t rtsThreshold = (popcornStep > 0)
						? static_cast<uint32_t>((20ULL << 32) / currentFs)
						: 0;
					const uint16_t curVolume = audioVolume.load(std::memory_order_relaxed);
					const int32_t volQ15 = static_cast<int32_t>(
						(static_cast<int64_t>(curVolume) * 32768LL + 5000LL) / volumeLevels[VOL_STEP_NOM]);

					timeoutStartTime = millis();
					size_t batchFrames = 0;
					while(batchFrames < I2S_BATCH_FRAMES && wavSound.wav->available() >= 2)
					{
						int32_t mixedValue = wavSound.wav->getNextSample();

						if(noiseActive)
						{
							int32_t scaledWhiteQ8 = 0;
							if(whiteGainQ15 > 0)
							{
								int32_t rawWhite = static_cast<int32_t>(nextNoiseRand() & 0xFFFFu) - 32768;
								scaledWhiteQ8 = (rawWhite * whiteGainQ15) >> 7;
							}

							int32_t scaledRtsQ8 = 0;
							if(rtsAmpQ8 > 0)
							{
								if(nextNoiseRand() < rtsThreshold)
								{
									rtsPositive = !rtsPositive;
								}
								scaledRtsQ8 = rtsPositive ? rtsAmpQ8 : -rtsAmpQ8;
							}

							mixedValue += (noiseFilter.processQ8(scaledWhiteQ8 + scaledRtsQ8) >> 8);
						}

						// Apply main audio volume scaling in fixed-point Q15 (64-bit intermediate, no division)
						int64_t adjustedValue = (static_cast<int64_t>(mixedValue) * volQ15) >> 15;
						int16_t outSample;
						if(adjustedValue > 32767)
							outSample = 32767;
						else if(adjustedValue < -32768)
							outSample = -32768;
						else
							outSample = static_cast<int16_t>(adjustedValue);

						uint16_t uSample = static_cast<uint16_t>(outSample);
						txBatch[batchFrames++] = (static_cast<uint32_t>(uSample) << 16) | uSample;
					}
clrTestPoint(TP4);

					if((millis() - timeoutStartTime) > 150)
					{
						// Filling a batch took longer than 150ms (5760 bytes @ 44.1kHz = 130ms) so something is wrong (mostly likely the card was removed)
						// Delay task for 1s to allow main loop to clean up
						vTaskDelay(1000 / portTICK_PERIOD_MS);
					}

					if(batchFrames > 0)
					{
setTestPoint(TP0);
						esp_err_t writeErr = i2s_channel_write(i2s_tx_handle, txBatch, batchFrames * sizeof(uint32_t), &bytesWritten, portMAX_DELAY);
clrTestPoint(TP0);
						if(ESP_OK != writeErr)
						{
							Serial.printf("! i2s_channel_write failed: %d (%s)\n", (int)writeErr, esp_err_to_name(writeErr));
							releaseWavSound(wavSound);
							drainAudioQueue();
							playerState.store(PLAYER_RESET, std::memory_order_release);
						}
					}
				}
				else
				{
					// Sound done, no samples available
					releaseWavSound(wavSound);
					if(hasNextSeamlessSound(wavSound.seamlessPlay))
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
				while(i2sEnabled.load(std::memory_order_acquire) &&
				      !killPlayer.load(std::memory_order_acquire) &&
				      flushCount < dmaBufferSize)
				{
					size_t remaining = dmaBufferSize - flushCount;
					size_t chunkBytes = (remaining < sizeof(zeroBatch)) ? remaining : sizeof(zeroBatch);
					if(ESP_OK != i2s_channel_write(i2s_tx_handle, zeroBatch, chunkBytes, &bytesWritten, portMAX_DELAY))
					{
						break;
					}
					flushCount += chunkBytes;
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
				noiseFilter.reset();
				oldSampleRate = 0;
				if(stopPlayer.exchange(false, std::memory_order_acq_rel))
				{
					drainAudioQueue();
				}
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
	audioReady.store(false, std::memory_order_release);
	gpio_config_t io_conf = {};

	io_conf.intr_type = GPIO_INTR_DISABLE;
	io_conf.mode = GPIO_MODE_OUTPUT;
	io_conf.pin_bit_mask = (1ULL << I2S_SD);
	io_conf.pull_down_en = GPIO_PULLDOWN_DISABLE;
	io_conf.pull_up_en = GPIO_PULLUP_DISABLE;
	gpio_config(&io_conf); // Apply configuration

	gpio_set_level(I2S_SD, 0);	// Disable amplifier
	noiseFilter.reset();

	wavSoundQueue = xQueueCreate(4, sizeof(WavSound));
	if(NULL == wavSoundQueue)
	{
		Serial.println("! audioInit: failed to create wavSoundQueue");
		return;
	}

	// Default dma_frame_num = 240, dma_desc_num = 6 (i2s_common.h)
	//    Total DMA size = 240 * 6 * 2 * 16 / 8 = 5760 bytes
	i2s_chan_config_t chan_cfg = I2S_CHANNEL_DEFAULT_CONFIG(I2S_NUM_AUTO, I2S_ROLE_MASTER);
	chan_cfg.dma_frame_num = I2S_NFRAMES;
	chan_cfg.dma_desc_num = I2S_NBUFFERS;
	chan_cfg.auto_clear = true;  // Output silence instead of repeating last DMA buffer on underrun (e.g. SD card removal)
	Serial.print("dma_frame_num: ");
	Serial.println(chan_cfg.dma_frame_num);
	Serial.print("dma_desc_num: ");
	Serial.println(chan_cfg.dma_desc_num);
	esp_err_t err = i2s_new_channel(&chan_cfg, &i2s_tx_handle, NULL);
	if(ESP_OK != err || NULL == i2s_tx_handle)
	{
		Serial.printf("! audioInit: i2s_new_channel failed: %d (%s)\n", (int)err, esp_err_to_name(err));
		vQueueDelete(wavSoundQueue);
		wavSoundQueue = NULL;
		return;
	}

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

	err = i2s_channel_init_std_mode(i2s_tx_handle, &std_cfg);
	if(ESP_OK != err)
	{
		Serial.printf("! audioInit: i2s_channel_init_std_mode failed: %d (%s)\n", (int)err, esp_err_to_name(err));
		i2s_del_channel(i2s_tx_handle);
		i2s_tx_handle = NULL;
		vQueueDelete(wavSoundQueue);
		wavSoundQueue = NULL;
		return;
	}
	i2sEnabled.store(false, std::memory_order_release);

	i2s_chan_info_t chan_info = {};
	if(ESP_OK == i2s_channel_get_info(i2s_tx_handle, &chan_info) && chan_info.total_dma_buf_size > 0)
	{
		dmaBufferSize = chan_info.total_dma_buf_size;
	}
	else
	{
		dmaBufferSize = I2S_NFRAMES * I2S_NBUFFERS * sizeof(uint32_t);
	}
	Serial.print("DMA buffer size: ");
	Serial.println(dmaBufferSize);

	stopPlayer.store(false, std::memory_order_release);
	killPlayer.store(false, std::memory_order_release);
	if(pdPASS != xTaskCreate(audioPump, "audioPump", 8192, NULL, AUDIO_TASK_PRIORITY, &audioPumpHandle))
	{
		Serial.println("! audioInit: failed to create audioPump task");
		audioPumpHandle = NULL;
		i2s_del_channel(i2s_tx_handle);
		i2s_tx_handle = NULL;
		vQueueDelete(wavSoundQueue);
		wavSoundQueue = NULL;
	}
	else
	{
		audioReady.store(true, std::memory_order_release);
	}
}


void audioTerminate(void)
{
	audioReady.store(false, std::memory_order_release);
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
		drainAudioQueue();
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
