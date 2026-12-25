/*************************************************************************
Title:    Sound Functions
Authors:  Michael Petersen <railfan@drgw.net>
File:     sound.cpp
License:  GNU General Public License v3

LICENSE:
    Copyright (C) 2026 Michael Petersen

    This program is free software; you can redistribute it and/or modify
    it under the terms of the GNU General Public License as published by
    the Free Software Foundation; either version 3 of the License, or
    any later version.

    This program is distributed in the hope that it will be useful,
    but WITHOUT ANY WARRANTY; without even the implied warranty of
    MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
    GNU General Public License for more details.

*************************************************************************/

#include <cstring>
#include "io.h"
#include "sound.h"

static const int16_t sineWave[8] = {0, 12539, 23170, 30273, 32767, 30273, 23170, 12539};

Sound::~Sound()
{
}

void Sound::open(void)
{
}

int16_t Sound::getNextSample(void)
{
	return 0;
}

void Sound::close(void)
{
}

size_t Sound::available(void)
{
	if(dataSize > byteCount)
		return(dataSize - byteCount);
	else
		return 0;
}

uint32_t Sound::getSampleRate(void)
{
	return sampleRate;
}

const std::string& Sound::getName(void) const
{
	return soundName;
}



// Shared single-consumer FatFs handle and DMA-capable internal-RAM read buffer.
// audioPump only ever plays one SdSound at a time, avoiding ~6.2 KB per vocab word.
static FIL sharedWavFile;
alignas(4) static uint8_t sharedFileBuffer[FILE_BUFFER_SIZE];
static FATFS* sharedFs = nullptr;
static SdSound* activeSdSound = nullptr;

void SdSound::setFatFs(FATFS* fs)
{
	sharedFs = fs;
}

SdSound::SdSound(const std::string& fname, size_t numBytes, size_t offset, uint32_t sr, DWORD cluster)
{
	fileName = fname;
	
	// Extract just the basename for soundName (strip only the final .wav extension)
	soundName = fname;
	size_t lastSlash = soundName.find_last_of("/\\");
	if (lastSlash != std::string::npos)
	{
		soundName = soundName.substr(lastSlash + 1);
	}
	size_t dotPos = soundName.find_last_of('.');
	if (dotPos != std::string::npos)
	{
		soundName.erase(dotPos);
	}

	dataOffset = offset;
	dataSize = numBytes & ~static_cast<size_t>(1);
	sampleRate = sr;
	startCluster = cluster;
	byteCount = 0;
	fileBufferLength = 0;
	fileBufferPosition = 0;
}

SdSound::~SdSound()
{
	close();
}

void SdSound::open(void)
{
	if (activeSdSound != nullptr)
	{
		activeSdSound->close();
	}

	bool opened = false;

	if (startCluster != 0 && sharedFs != nullptr)
	{
		// Populate sharedWavFile directly from cached FATFS* without directory traversal or f_getfree()
		memset(&sharedWavFile, 0, sizeof(FIL));
		sharedWavFile.obj.fs = sharedFs;
		sharedWavFile.obj.id = sharedFs->id;
		sharedWavFile.obj.sclust = startCluster;
		sharedWavFile.obj.objsize = dataSize + dataOffset;
		sharedWavFile.flag = FA_READ;

		// Fast-seek straight to the PCM payload offset
		opened = (f_lseek(&sharedWavFile, dataOffset) == FR_OK);
	}

	if (!opened)
	{
		// Fallback for files without a cached FATFS*/start cluster (or if direct seek failed)
		if (sharedWavFile.obj.fs != NULL)
		{
			f_close(&sharedWavFile);
		}
		if (f_open(&sharedWavFile, fileName.c_str(), FA_READ) == FR_OK)
		{
			if (sharedFs == nullptr && sharedWavFile.obj.fs != NULL)
			{
				sharedFs = sharedWavFile.obj.fs;
			}
			opened = (f_lseek(&sharedWavFile, dataOffset) == FR_OK);
		}
	}

	if (!opened && sharedWavFile.obj.fs != NULL)
	{
		f_close(&sharedWavFile);
	}

	activeSdSound = opened ? this : nullptr;
	byteCount = opened ? 0 : dataSize;
	fileBufferLength = 0;
	fileBufferPosition = 0;
}

size_t SdSound::fileBufferAvailable(void)
{
	if(fileBufferLength > fileBufferPosition)
		return(fileBufferLength - fileBufferPosition);
	else
		return 0;
}

int16_t SdSound::getNextSample(void)
{
	if (activeSdSound != this)
	{
		byteCount = dataSize;
		return 0;
	}

	size_t buffered = fileBufferAvailable();
	size_t unreadInFile = (available() > buffered) ? (available() - buffered) : 0;

	if ((buffered < 2) && (unreadInFile > 0))
	{
		// Preserve any trailing odd byte so 16-bit PCM stays aligned across reads
		if (buffered == 1)
		{
			sharedFileBuffer[0] = sharedFileBuffer[fileBufferPosition];
		}
		fileBufferPosition = 0;

		size_t space = FILE_BUFFER_SIZE - buffered;
		size_t bytesToRead = (unreadInFile < space) ? unreadInFile : space;
		UINT bytesRead = 0;

setTestPoint(TP5);
		FRESULT readRes = f_read(&sharedWavFile, sharedFileBuffer + buffered, bytesToRead, &bytesRead);
clrTestPoint(TP5);
		if (readRes == FR_OK && bytesRead > 0)
		{
			fileBufferLength = buffered + bytesRead;
		}
		else
		{
			// Read error or premature EOF: mark stream finished to avoid hanging audioPump
			fileBufferLength = 0;
			byteCount = dataSize;
			return 0;
		}
	}

	if (fileBufferAvailable() >= 2)
	{
		// We have at least 2 bytes in the local buffer
		int16_t sample = 0;
		std::memcpy(&sample, sharedFileBuffer + fileBufferPosition, sizeof(sample));
		fileBufferPosition += 2;
		byteCount += 2;
		return sample;
	}
	else
	{
		// No complete 16-bit sample remains
		byteCount = dataSize;
		return 0;
	}
}

void SdSound::close(void)
{
	if (activeSdSound == this)
	{
		f_close(&sharedWavFile);
		activeSdSound = nullptr;
	}
}






MemSound::MemSound(const std::string& name, const uint8_t *sound, size_t numBytes, uint32_t sr)
{
	soundName = name;
	dataPtr = sound;
	dataSize = (sound != nullptr) ? (numBytes & ~static_cast<size_t>(1)) : 0;
	sampleRate = sr;
	byteCount = 0;
}
MemSound::~MemSound()
{
	// No need to free dataPtr since it points to const data
}
void MemSound::open(void)
{
//	Serial.print("OpenMem: ");
//	Serial.println(soundName.c_str());
	byteCount = 0;
}
int16_t MemSound::getNextSample(void)
{
	if(dataPtr != nullptr && available() >= 2)
	{
		int16_t sample = 0;
		std::memcpy(&sample, dataPtr + byteCount, sizeof(sample));
		byteCount += 2;
		return sample;
	}
	else
	{
		byteCount = dataSize;
		return 0;
	}
}
void MemSound::close(void)
{
	return;
}






ToneSound::ToneSound(size_t samples, uint32_t sr, uint8_t a)
{
	soundName = "tone";
	dataSize = samples * 2;
	sampleRate = sr;
	byteCount = 0;
	invert = false;
	attenuation = (a > 15) ? 15 : a;
}
ToneSound::~ToneSound()
{
	// Do nothing
}
void ToneSound::open(void)
{
	byteCount = 0;
	invert = false;
}
int16_t ToneSound::getNextSample(void)
{
	if(available() >= 2)
	{
		// Shift non-negative lookup value before applying sign (avoids negative right-shift)
		int32_t mag = static_cast<int32_t>(sineWave[(byteCount / 2) % 8]) >> attenuation;
		int16_t sample = static_cast<int16_t>(invert ? -mag : mag);
		if(7 == ((byteCount/2) % 8))
			invert = !invert;
		byteCount += 2;
		return sample;
	}
	else
	{
		byteCount = dataSize;
		return 0;
	}
}
void ToneSound::close(void)
{
	// Ownership is managed explicitly via WavSound::owned
}






SilenceSound::SilenceSound(size_t samples, uint32_t sr)
{
	soundName = "silence";
	dataSize = samples * 2;
	sampleRate = sr;
	byteCount = 0;
}
SilenceSound::~SilenceSound()
{
	// Do nothing
}
void SilenceSound::open(void)
{
	byteCount = 0;
}
int16_t SilenceSound::getNextSample(void)
{
	if(available() >= 2)
	{
		byteCount += 2;
	}
	return 0;
}
void SilenceSound::close(void)
{
	// Ownership is managed explicitly via WavSound::owned
}
