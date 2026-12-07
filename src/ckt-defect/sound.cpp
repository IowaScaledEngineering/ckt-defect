/*************************************************************************
Title:    Sound Functions
Authors:  Michael Petersen <railfan@drgw.net>
File:     sound.cpp
License:  GNU General Public License v3

LICENSE:
    Copyright (C) 2026 Michael Petersen

    This program is free software; you can redistribute it and/or modify
    it under the terms of the GNU General Public License as published by
    the Free Software Foundation; either version 2 of the License, or
    any later version.

    This program is distributed in the hope that it will be useful,
    but WITHOUT ANY WARRANTY; without even the implied warranty of
    MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
    GNU General Public License for more details.

*************************************************************************/

#include <cstring>
#include "sound.h"

int16_t sineWave[8] = {0, 12539, 23170, 30273, 32767, 30273, 23170, 12539};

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



SdSound::SdSound(const std::string& fname, size_t numBytes, size_t offset, uint16_t sr, DWORD cluster)
{
	fileName = fname;
	
	// Extract just the basename for soundName
	soundName = fname;
	size_t lastSlash = soundName.find_last_of("/\\");
	if (lastSlash != std::string::npos)
	{
		soundName = soundName.substr(lastSlash + 1);
	}
	size_t dotPos = soundName.find('.');
	if (dotPos != std::string::npos)
	{
		soundName.erase(dotPos);
	}

	dataOffset = offset;
	dataSize = numBytes & ~static_cast<size_t>(1);
	sampleRate = sr;
	startCluster = cluster;
	memset(&wavFile, 0, sizeof(FIL));
}

SdSound::~SdSound()
{
}

void SdSound::open(void)
{
	bool opened = false;

	if (startCluster != 0)
	{
		FATFS *fs = NULL;
		DWORD fre_clust;

		// Get the FATFS handle for volume "0:" directly from FatFs
		if (f_getfree("0:", &fre_clust, &fs) == FR_OK && fs != NULL)
		{
			// Populate wavFile directly without directory traversal
			memset(&wavFile, 0, sizeof(FIL));
			wavFile.obj.fs = fs;
			wavFile.obj.id = fs->id;
			wavFile.obj.sclust = startCluster;
			wavFile.obj.objsize = dataSize + dataOffset;
			wavFile.flag = FA_READ;

			// Fast-seek straight to the PCM payload offset
			opened = (f_lseek(&wavFile, dataOffset) == FR_OK);
		}
		else
		{
			// Fallback if filesystem handle query fails
			if (f_open(&wavFile, fileName.c_str(), FA_READ) == FR_OK)
			{
				opened = (f_lseek(&wavFile, dataOffset) == FR_OK);
			}
		}
	}
	else
	{
		// Fallback for files without a cached start cluster
		if (f_open(&wavFile, fileName.c_str(), FA_READ) == FR_OK)
		{
			opened = (f_lseek(&wavFile, dataOffset) == FR_OK);
		}
	}

	if (!opened && wavFile.obj.fs != NULL)
	{
		f_close(&wavFile);
	}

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
	size_t buffered = fileBufferAvailable();
	size_t unreadInFile = (available() > buffered) ? (available() - buffered) : 0;

	if ((buffered < 2) && (unreadInFile > 0))
	{
		// Preserve any trailing odd byte so 16-bit PCM stays aligned across reads
		if (buffered == 1)
		{
			fileBuffer[0] = fileBuffer[fileBufferPosition];
		}
		fileBufferPosition = 0;

		size_t space = FILE_BUFFER_SIZE - buffered;
		size_t bytesToRead = (unreadInFile < space) ? unreadInFile : space;
		UINT bytesRead = 0;

		if (f_read(&wavFile, fileBuffer + buffered, bytesToRead, &bytesRead) == FR_OK && bytesRead > 0)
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
		sampleValue = *((int16_t *)(fileBuffer + fileBufferPosition));
		fileBufferPosition += 2;
		byteCount += 2;
		return sampleValue;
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
	f_close(&wavFile);
}






MemSound::MemSound(const std::string& name, const uint8_t *sound, size_t numBytes, uint16_t sr)
{
	soundName = name;
	dataPtr = sound;
	dataSize = numBytes & ~static_cast<size_t>(1);
	sampleRate = sr;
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
	if(available() >= 2)
	{
		sampleValue = *((int16_t *)(dataPtr+byteCount));
		byteCount += 2;
		return sampleValue;
	}
	else
	{
		return 0;
	}
}
void MemSound::close(void)
{
	return;
}






ToneSound::ToneSound(size_t samples, uint16_t sr, uint8_t a)
{
	soundName = "tone";
	dataSize = samples * 2;
	sampleRate = sr;
	attenuation = a;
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
		sampleValue = ((invert ? -1 : 1) * sineWave[(byteCount/2) % 8]) >> attenuation;
		if(7 == ((byteCount/2) % 8))
			invert = !invert;
		byteCount += 2;
		return sampleValue;
	}
	else
	{
		return 0;
	}
}
void ToneSound::close(void)
{
	delete this;  // Danger, danger, danger!
	return;
}






SilenceSound::SilenceSound(size_t samples, uint16_t sr)
{
	soundName = "tone";
	dataSize = samples * 2;
	sampleRate = sr;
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
	delete this;  // Danger, danger, danger!
	return;
}
