#include "menu-custom.h"
#include "common.h"
#include "temperature.h"
#include "parser.h"
#include "audio.h"
#include "vocab.h"
#include "config-codec.h"
#include "io.h"
#include "axle.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>

void MenuHome::onEnter()
{
	Menu::onEnter(); // Call the base implementation to clear display, clear button repeat states, etc.
	backlightDelayStartTime = millis();
	if(disp->getBacklight())
	{
		// Backlight already on
		delayBacklightOff = true;
	}

	byte bulb[8] = {
	  0b01110,
	  0b10001,
	  0b10001,
	  0b01010,
	  0b01110,
	  0b01110,
	  0b00100,
	  0b00000,
	};
	
	disp->createCustomChar(0, bulb);

	byte speaker[8] = {
	  0b00001,
	  0b00011,
	  0b11101,
	  0b11001,
	  0b11101,
	  0b00011,
	  0b00001,
	  0b00000
	};

	disp->createCustomChar(1, speaker);

/*
	byte upArrow[8] = {
	  0b00100,
	  0b01110,
	  0b10101,
	  0b00100,
	  0b00100,
	  0b00100,
	  0b00100,
	  0b00000
	};

	disp->createCustomChar(2, upArrow);

	byte downArrow[8] = {
	  0b00100,
	  0b00100,
	  0b00100,
	  0b00100,
	  0b10101,
	  0b01110,
	  0b00100,
	  0b00000
	};

	disp->createCustomChar(3, downArrow);
*/
}

int MenuHome::getLastSpokenTrack() const
{
	int bestIdx = -1;
	unsigned long bestAge = 0;
	const unsigned long now = millis();

	for (int i = 0; i < NUM_TRACKS; i++)
	{
		if (!data[i].lastSpokenMsg.empty())
		{
			unsigned long age = now - data[i].lastSpokenMsgTime;
			if (bestIdx == -1 || age < bestAge)
			{
				bestIdx = i;
				bestAge = age;
			}
		}
	}
	return bestIdx;
}

void MenuHome::renderHomeUI(const char* statusText)
{
	TemperatureManager* tempMgr = TemperatureManager::getInstance();
	char tmpBuf[24];
	char rowBuf[21];

	// 1. Milepost
	disp->gotoxy(0, 0);
	if (cfg.milepostDisplay)
	{
		snprintf(tmpBuf, sizeof(tmpBuf), "Milepost %4lu.%lu",
			static_cast<unsigned long>(cfg.milepost / 10),
			static_cast<unsigned long>(cfg.milepost % 10));
		formatCentered20(rowBuf, tmpBuf);
		disp->print(rowBuf);
	}
	else
	{
		disp->print("                    ");
	}

	// 2. Status Text
	disp->gotoxy(0, 1);
	formatCentered20(rowBuf, statusText);
	disp->print(rowBuf);

	// 3. Temperature
	disp->gotoxy(0, 2);
	if (cfg.temperatureDisplay && tempMgr)
	{
		long tempRounded = std::lround(tempMgr->getTemperature());
		snprintf(tmpBuf, sizeof(tmpBuf), "%3ld%c%c",
			tempRounded,
			static_cast<char>(0xDF),
			cfg.temperatureUnitsF ? 'F' : 'C');
		formatCentered20(rowBuf, tmpBuf);
		disp->print(rowBuf);
	}
	else
	{
		disp->print("                    ");
	}
}

void MenuHome::renderMessage(const std::string& message)
{
	if(message.empty())
		return;

	char rowBuf[21];
	size_t startPos = 0;
	uint8_t lineCount = 0;

	// We process up to 3 lines max to avoid spilling onto row 3 (which holds the "MENU" prompt)
	while (startPos < message.length() && lineCount < 3)
	{
		size_t nextNewline = message.find('\n', startPos);
		size_t lineLen = 0;

		if (nextNewline == std::string::npos)
		{
			lineLen = message.length() - startPos;
		}
		else
		{
			lineLen = nextNewline - startPos;
		}

		// Format individual line: center and truncate to width of 20
		formatCentered20Len(rowBuf, message.data() + startPos, lineLen);

		// Print directly to the designated cursor row
		disp->gotoxy(0, lineCount);
		disp->print(rowBuf);

		startPos = (nextNewline == std::string::npos) ? message.length() : (nextNewline + 1);
		lineCount++;
	}

	// Clear out any remaining rows (up to row 2) if the message was short
	// so that residual data from an older screen state isn't left behind
	while (lineCount < 3)
	{
		disp->gotoxy(0, lineCount);
		disp->print("                    "); // 20 spaces
		lineCount++;
	}
}

MenuEvent MenuHome::update()
{
	bool active = data[0].active || data[1].active;

	if(backlightState || muteState)
	{
		disp->backlightOn();
	}
	else
	{
		if(!delayBacklightOff || (millis() - backlightDelayStartTime > 3000))
		{
			disp->backlightOff();
			backlightState = false;
			delayBacklightOff = false;
		}
	}

	switch(state)
	{
		case MenuHomeState::STANDBY:
			renderHomeUI("STANDBY");

			if(copyDisplayMessage(dispString))
			{
				lastDisplayedMessage = dispString;
				backlightState = true;
				delayBacklightOff = false;
				disp->backlightOn();
				state = MenuHomeState::MESSAGE;
			}
			else if(active)
			{
				state = MenuHomeState::ACTIVE;
			}

			break;

		case MenuHomeState::ACTIVE:
			backlightState = true;
			renderHomeUI("ACTIVE");

			if(copyDisplayMessage(dispString))
			{
				lastDisplayedMessage = dispString;
				state = MenuHomeState::MESSAGE;
			}
			else if(!active)
			{
				if (parserQueueEmpty() && audioQueueEmpty() && !audioIsPlaying())
				{
					backlightState = false;
					backlightDelayStartTime = millis();
					delayBacklightOff = true;
					state = MenuHomeState::STANDBY;
				}
			}

			break;

		case MenuHomeState::MESSAGE:
			if(copyDisplayMessage(dispString))
			{
				renderMessage(dispString);
				lastDisplayedMessage = dispString;
			}
			else
			{
				renderMessage(lastDisplayedMessage);
				if (parserQueueEmpty() && audioQueueEmpty() && !audioIsPlaying())
				{
					waitStartTime = millis();
					state = MenuHomeState::WAIT;
				}
			}

			break;

		case MenuHomeState::WAIT:
		{
			if(copyDisplayMessage(dispString))
			{
				lastDisplayedMessage = dispString;
				backlightState = true;
				delayBacklightOff = false;
				disp->backlightOn();
				state = MenuHomeState::MESSAGE;
				break;
			}

			renderMessage(lastDisplayedMessage);

			if( (millis() - waitStartTime) >= (cfg.summaryDisplayTime * 1000) )
			{
				backlightState = false;
				backlightDelayStartTime = millis();
				delayBacklightOff = disp->getBacklight();
				int trackIdx = getLastSpokenTrack();
				if (trackIdx >= 0)
				{
					data[trackIdx].lastSpokenMsgTime = millis(); // Set repeat timeout timestamp upon entering STANDBY or ACTIVE
				}
				if (active)
				{
					state = MenuHomeState::ACTIVE;
				}
				else
				{
					state = MenuHomeState::STANDBY;
				}
			}

			break;
		}
		
		default:
			// In case we get lost...
			state = MenuHomeState::STANDBY;
			break;
		
	}

	// Draw light button
	disp->gotoxy(0, 3);
	if (state != MenuHomeState::ACTIVE && !muteState)
	{
		disp->print((char)0);  // bulb icon
		disp->print(disp->getBacklight() ? "OFF" : "ON ");
	}
	else
	{
		disp->print("    ");
	}

	// Draw mute button
	disp->gotoxy(6, 3);
	disp->print((char)1);  // speaker icon
	disp->print(muteState ? "ON " : "OFF");  // up arrow (unmute) / down arrow (mute)

	// Draw repeat button prompt
	disp->gotoxy(11, 3);
	int trackIdx = getLastSpokenTrack();
	bool repeatValid = (trackIdx >= 0 && !data[trackIdx].lastSpokenMsg.empty());
	if (state != MenuHomeState::WAIT && repeatValid)
	{
		if (cfg.msgRepeatTimeout > 0 && (millis() - data[trackIdx].lastSpokenMsgTime) >= (cfg.msgRepeatTimeout * 1000U))
		{
			repeatValid = false;
		}
	}

	if (repeatValid && !audioIsPlaying() && audioQueueEmpty() && parserQueueEmpty())
	{
		disp->print("RPT ");
	}
	else
	{
		disp->print("    ");
	}

	// Draw menu button
	disp->gotoxy(16,3);
	disp->print("MENU");

	DisplayEvent ev;
	if(getMenuInputEvent(&ev))
	{
		if(ev.type == DisplayEventType::KEY_PRESS)
		{
			switch(ev.keyNum)
			{
				case 1: // Toggle Backlight (STANDBY, MESSAGE, WAIT)
					if(state != MenuHomeState::ACTIVE && !muteState)
					{
						backlightState = !disp->getBacklight();
						delayBacklightOff = false;  // Force immediate change
						if (backlightState)
							disp->backlightOn();
						else
							disp->backlightOff();
					}
					break;

				case 2: // Toggle Audio Mute (all states)
					if(!muteState)
					{
						delayBacklightOff = false;
						muteState = true;
						audioMute();
						disp->backlightOn();
					}
					else
					{
						muteState = false;
						audioUnmute();
						if(!backlightState)
						{
							delayBacklightOff = false;
							disp->backlightOff();
						}
						else
						{
							disp->backlightOn();
						}
					}
					break;

				case 3: // Repeat Message
				{
					int trackIdx = getLastSpokenTrack();
					bool repeatValid = (trackIdx >= 0 && !data[trackIdx].lastSpokenMsg.empty());

					// Apply timeout check when NOT in WAIT mode (WAIT does not time out until summaryDisplayTime)
					if (state != MenuHomeState::WAIT && repeatValid)
					{
						if (cfg.msgRepeatTimeout > 0 && (millis() - data[trackIdx].lastSpokenMsgTime) >= (cfg.msgRepeatTimeout * 1000U))
						{
							repeatValid = false;
						}
					}

					if (repeatValid && !audioIsPlaying() && audioQueueEmpty() && parserQueueEmpty())
					{
						ParserObject* obj = new ParserObject();
						obj->msg = data[trackIdx].lastSpokenMsg;
						obj->displayMsg = data[trackIdx].lastDisplayMsg;
						if (parserQueuePush(obj, 0))
						{
							if (!data[trackIdx].lastDisplayMsg.empty())
							{
								lastDisplayedMessage = data[trackIdx].lastDisplayMsg;
							}
							state = MenuHomeState::MESSAGE;

							backlightState = true;
							delayBacklightOff = false;
							disp->backlightOn();

							unsigned long now = millis();
							waitStartTime = now; // Reset wait timer on repeat press
							data[trackIdx].lastSpokenMsgTime = now; // Reset repeat timeout timer
						}
						else
						{
							delete obj;
						}
					}
					break;
				}

				case 4: // Menu
					return MenuEvent::FORWARD;
			}
		}
		else if(ev.type == DisplayEventType::KEY_RELEASE)
		{
			handleButtonRelease(ev.keyNum);
		}
	}
	return MenuEvent::NOOP;
}


void MenuVolume::onEnter()
{
	Menu::onEnter(); // Call the base implementation to clear display, clear button repeat states, etc.
	originalVal = getValue();

	// Calculate maximum raw units allowed based on dynamic settings
	uint32_t effectiveMaxPercent = allowOver ? maxPercent : 100U;
	uint32_t maxRaw = effectiveMaxPercent / stepSize;

	// Clamp the raw input value to valid range
	uint32_t rawVal = std::clamp<uint32_t>(getValue(), 0U, maxRaw);
	
	// Convert raw units to percentage
	currentVal = (int32_t)(rawVal * stepSize);

	// Initialize custom block pieces (5x8 pixels)
	uint8_t bar1[8] = {0b10000, 0b10000, 0b10000, 0b10000, 0b10000, 0b10000, 0b10000, 0b00000};
	uint8_t bar2[8] = {0b11000, 0b11000, 0b11000, 0b11000, 0b11000, 0b11000, 0b11000, 0b00000};
	uint8_t bar3[8] = {0b11100, 0b11100, 0b11100, 0b11100, 0b11100, 0b11100, 0b11100, 0b00000};
	uint8_t bar4[8] = {0b11110, 0b11110, 0b11110, 0b11110, 0b11110, 0b11110, 0b11110, 0b00000};
	uint8_t bar5[8] = {0b11111, 0b11111, 0b11111, 0b11111, 0b11111, 0b11111, 0b11111, 0b00000};

	disp->createCustomChar(1, bar1);
	disp->createCustomChar(2, bar2);
	disp->createCustomChar(3, bar3);
	disp->createCustomChar(4, bar4);
	disp->createCustomChar(5, bar5);
}

MenuEvent MenuVolume::update()
{
	disp->backlightOn();
	disp->gotoxy(0, 0);
	disp->print(menuName);

	disp->gotoxy(1, 3);
	disp->print("--");
	disp->gotoxy(6, 3);
	disp->print("++");
	disp->gotoxy(16, 3);
	disp->print("BACK");

	// Double check boundaries based on configuration
	uint32_t limitPercent = allowOver ? maxPercent : 100U;
	uint32_t percentage = std::clamp<int32_t>(currentVal, 0, limitPercent);

	// --- Visual Bar Render Math (Line 1) ---
	// Visual rendering caps out cleanly at 100%
	uint32_t visualPercentage = std::min<uint32_t>(percentage, 100U);
	
	// 15 slots * 5 columns per slot = 75 discrete steps total
	uint32_t totalSteps = (visualPercentage * 75) / 100;
	uint32_t fullBlocks = totalSteps / 5;
	uint32_t partialBlockWidth = totalSteps % 5;
	uint32_t emptyBlocks = 15 - fullBlocks - (partialBlockWidth > 0 ? 1 : 0);

	char barBuf[18];
	size_t barPos = 0;
	barBuf[barPos++] = '[';
	for(uint32_t i = 0; i < fullBlocks; i++)
	{
		barBuf[barPos++] = static_cast<char>(0x05);
	}
	if(partialBlockWidth > 0)
	{
		barBuf[barPos++] = static_cast<char>(partialBlockWidth);
	}
	for(uint32_t i = 0; i < emptyBlocks; i++)
	{
		barBuf[barPos++] = ' ';
	}
	barBuf[barPos++] = ']';
	barBuf[barPos] = '\0';

	disp->gotoxy(1, 1);
	disp->print(barBuf);

	// --- Custom Value Text Formatting (Line 2) ---
	char textBuf[21];
	char rowBuf[21];
	if (percentage > 100)
	{
		snprintf(textBuf, sizeof(textBuf), "! %lu%% !", static_cast<unsigned long>(percentage));
	}
	else
	{
		snprintf(textBuf, sizeof(textBuf), "%lu%%", static_cast<unsigned long>(percentage));
	}

	formatCentered20(rowBuf, textBuf);
	disp->gotoxy(0, 2);
	disp->print(rowBuf);

	DisplayEvent ev;
	if(getMenuInputEvent(&ev))
	{
		if(ev.type == DisplayEventType::KEY_PRESS)
		{
			switch(ev.keyNum)
			{
				case 1: // Decrement by stepSize
					currentVal -= stepSize;
					if(currentVal < 0)
						currentVal = 0;
					handleButtonPress(1);
					setValue((uint32_t)(currentVal / stepSize));
					break;

				case 2: // Increment by stepSize
					currentVal += stepSize;
					if(currentVal > (int32_t)limitPercent)
						currentVal = limitPercent;
					handleButtonPress(2);
					setValue((uint32_t)(currentVal / stepSize));
					break;

				case 4: // Back Action (Applies save changes & triggers callback)
					applyChange((uint32_t)(percentage / stepSize));
					return MenuEvent::BACK;
			}
		}
		else if(ev.type == DisplayEventType::KEY_RELEASE)
		{
			handleButtonRelease(ev.keyNum);
		}
	}
	return MenuEvent::NOOP;
}

void MenuVocabStatus::onEnter()
{
	Menu::onEnter();
	requiredWordCount = getUniqueWords(trackMessages, cfg).size();
}

MenuEvent MenuVocabStatus::update()
{
	disp->backlightOn();

	// Line 0 (Row 0): Menu Name
	disp->gotoxy(0, 0);
	disp->print(menuName);

	// Line 1 (Row 1): Vocab currently in use
	char rowBuf[21];
	formatRow20(rowBuf, cfg.externalVocabPresent ? cfg.vocabSelected.c_str() : "Internal");
	disp->gotoxy(0, 1);
	disp->print(rowBuf);

	// Line 2 (Row 2): Words: N/M
	size_t n = vocabGetSize();
	char tmpBuf[32];
	snprintf(tmpBuf, sizeof(tmpBuf), "Words: %u/%u", static_cast<unsigned>(n), static_cast<unsigned>(requiredWordCount));
	formatRow20(rowBuf, tmpBuf);
	disp->gotoxy(0, 2);
	disp->print(rowBuf);
	
	// Line 3 (Row 3): BACK button
	disp->gotoxy(16, 3);
	disp->print("BACK");

	DisplayEvent ev;
	if (getMenuInputEvent(&ev))
	{
		if (ev.type == DisplayEventType::KEY_PRESS)
		{
			switch (ev.keyNum)
			{
				case 4: // BACK
					return MenuEvent::BACK;
			}
		}
		else if (ev.type == DisplayEventType::KEY_RELEASE)
		{
			handleButtonRelease(ev.keyNum);
		}
	}

	return MenuEvent::NOOP;
}

void MenuVocabTest::onEnter()
{
	Menu::onEnter(); // Clear display and reset button states
	currentIndex = 0; // Reset vector position when entering
}

MenuEvent MenuVocabTest::update()
{
	disp->backlightOn();

	// Line 0 (Row 0): Menu Name
	disp->gotoxy(0, 0);
	disp->print(menuName);

	// Line 1 (Row 1): Current Sound Name
	char rowBuf[21];
	disp->gotoxy(0, 1);
	if (vocabGetSize() > 0)
	{
		formatCentered20(rowBuf, vocabGetNameCStr(currentIndex));
		disp->print(rowBuf);
	}
	else
	{
		formatCentered20(rowBuf, "< EMPTY >");
		disp->print(rowBuf);
	}

	// Line 3 (Row 3): Button Labels
	disp->gotoxy(0, 3);
	disp->print("PREV");
	disp->gotoxy(5, 3);
	disp->print("NEXT");
	disp->gotoxy(11, 3);
	disp->print("PLAY");
	disp->gotoxy(16, 3);
	disp->print("BACK");

	DisplayEvent ev;
	if (getMenuInputEvent(&ev))
	{
		if (ev.type == DisplayEventType::KEY_PRESS)
		{
			switch (ev.keyNum)
			{
				case 1: // Button 1: Previous item (wrap around)
					handleButtonPress(1);
					if (vocabGetSize() > 0)
					{
						if (currentIndex == 0)
							currentIndex = vocabGetSize() - 1;
						else
							currentIndex--;
					}
					break;

				case 2: // Button 2: Next item (wrap around)
					handleButtonPress(2);
					if (vocabGetSize() > 0)
					{
						currentIndex = (currentIndex + 1) % vocabGetSize();
					}
					break;

				case 3: // Button 3: PLAY current sound (no auto-repeat)
					if (vocabGetSize() > 0)
					{
						WavSound wavSound;
						wavSound.wav = vocabGetWord(currentIndex);
						wavSound.seamlessPlay = false;
						audioQueuePush(&wavSound, 0);
					}
					break;

				case 4: // Button 4: BACK
					return MenuEvent::BACK;
			}
		}
		else if (ev.type == DisplayEventType::KEY_RELEASE)
		{
			handleButtonRelease(ev.keyNum);
		}
	}

	return MenuEvent::NOOP;
}

void MenuReset::onEnter()
{
	Menu::onEnter(); // Clear display and reset button states
	pressCount = 0;
}

MenuEvent MenuReset::update()
{
	disp->backlightOn();

	// Line 0 (Row 0): Menu Name
	disp->gotoxy(0, 0);
	disp->print(menuName);

	// Line 1 (Row 1): Instruction prompt centered
	disp->gotoxy(0, 1);
	disp->print("Press left button 5");
	disp->gotoxy(0, 2);
	disp->print("times to reset");

	// Line 3 (Row 3): Count indicator on leftmost button and BACK
	disp->gotoxy(2, 3);
	disp->print(static_cast<char>('0' + (5 - pressCount)));

	disp->gotoxy(16, 3);
	disp->print("BACK");

	DisplayEvent ev;
	if (getMenuInputEvent(&ev))
	{
		if (ev.type == DisplayEventType::KEY_PRESS)
		{
			switch (ev.keyNum)
			{
				case 1: // Leftmost Button (require 5 distinct presses, no auto-repeat)
					pressCount++;
					if (pressCount >= 5)
					{
						resetConfiguration();
						loadConfiguration(&cfg);
						saveConfiguration(&cfg);
						restartWithDelay(2000, disp);
					}
					break;

				case 4: // Button 4: BACK
					return MenuEvent::BACK;
			}
		}
		else if (ev.type == DisplayEventType::KEY_RELEASE)
		{
			handleButtonRelease(ev.keyNum);
		}
	}

	return MenuEvent::NOOP;
}

void MenuVocabSelect::onEnter()
{
	Menu::onEnter();

	// Build options list starting with Internal ("")
	options.clear();
	options.push_back(""); // Internal
	options.insert(options.end(), cfg.vocabsAvailable.begin(), cfg.vocabsAvailable.end());

	// Find initial index matching vocabSelected
	currentVal = 0;
	for (size_t i = 0; i < options.size(); i++)
	{
		if (options[i] == cfg.vocabSelected)
		{
			currentVal = static_cast<uint32_t>(i);
			break;
		}
	}
	originalVal = currentVal;
	topIndex = 0;
}

MenuEvent MenuVocabSelect::update()
{
	disp->backlightOn();
	disp->gotoxy(0, 0);
	disp->print(menuName);

	disp->gotoxy(1, 3);
	disp->print("UP");
	disp->gotoxy(6, 3);
	disp->print("DOWN");
	disp->gotoxy(11, 3);
	disp->print("SAVE");
	disp->gotoxy(16, 3);
	disp->print("CNCL");

	// Scroll management for 2 visible rows
	if (currentVal < topIndex)
	{
		topIndex = currentVal;
	}
	else if (currentVal >= topIndex + 2)
	{
		topIndex = currentVal - 1;
	}

	if (options.size() <= 2)
	{
		topIndex = 0;
	}
	else if (topIndex > options.size() - 2)
	{
		topIndex = static_cast<uint32_t>(options.size() - 2);
	}

	// Render choices across lines 1 and 2
	for (uint32_t i = 0; i < 2; i++)
	{
		uint32_t optIdx = topIndex + i;
		disp->gotoxy(0, i + 1);

		if (optIdx < options.size())
		{
			const char* optionText = options[optIdx].empty() ? "Internal" : options[optIdx].c_str();
			char rowBuf[21];
			snprintf(rowBuf, sizeof(rowBuf), "%s%-16.16s",
				(currentVal == optIdx) ? "[*] " : "[ ] ",
				optionText);
			disp->print(rowBuf);
		}
		else
		{
			disp->print("                    ");
		}
	}
	
	DisplayEvent ev;
	if (getMenuInputEvent(&ev))
	{
		if (ev.type == DisplayEventType::KEY_PRESS)
		{
			switch (ev.keyNum)
			{
				case 1: // UP
					if (currentVal > 0)
						currentVal--;
					handleButtonPress(1);
					break;

				case 2: // DOWN
					if (!options.empty() && currentVal + 1 < options.size())
						currentVal++;
					handleButtonPress(2);
					break;

				case 3: // SAVE
					cfg.vocabSelected = options[currentVal];
					saveConfiguration(&cfg);
					restartWithDelay(2000, disp);
					break;

				case 4: // CNCL
					return MenuEvent::BACK;
			}
		}
		else if (ev.type == DisplayEventType::KEY_RELEASE)
		{
			handleButtonRelease(ev.keyNum);
		}
	}

	return MenuEvent::NOOP;
}

// Displays runtime memory diagnostics (all values in bytes):
//   Line 1 - STACK: <minFree>
//            Minimum free stack ever remaining (high-water mark) on loopTask since boot.
//   Line 2 - HEAP: <minFree> (<used>)
//            <minFree>: Minimum free internal SRAM heap ever recorded since boot.
//            (<used>):  Internal SRAM heap currently allocated (total - free).
MenuEvent MenuMemoryStatus::update()
{
	disp->backlightOn();

	// Line 0 (Row 0): Menu Name
	disp->gotoxy(0, 0);
	disp->print(menuName);

	// Line 1 (Row 1): Minimum free stack ever remaining on loopTask (bytes)
	char tmpBuf[32];
	char rowBuf[21];
	snprintf(tmpBuf, sizeof(tmpBuf), "STACK: %lu",
		static_cast<unsigned long>(uxTaskGetStackHighWaterMark(NULL) * sizeof(StackType_t)));
	formatRow20(rowBuf, tmpBuf);
	disp->gotoxy(0, 1);
	disp->print(rowBuf);

	// Line 2 (Row 2): Internal SRAM heap minimum ever free & currently used (bytes)
	snprintf(tmpBuf, sizeof(tmpBuf), "HEAP:%lu (%lu)",
		static_cast<unsigned long>(ESP.getMinFreeHeap()),
		static_cast<unsigned long>(ESP.getHeapSize() - ESP.getFreeHeap()));
	formatRow20(rowBuf, tmpBuf);
	disp->gotoxy(0, 2);
	disp->print(rowBuf);

	// Line 3 (Row 3): BACK button
	disp->gotoxy(16, 3);
	disp->print("BACK");

	DisplayEvent ev;
	if (getMenuInputEvent(&ev))
	{
		if (ev.type == DisplayEventType::KEY_PRESS)
		{
			switch (ev.keyNum)
			{
				case 4: // BACK
					return MenuEvent::BACK;
			}
		}
		else if (ev.type == DisplayEventType::KEY_RELEASE)
		{
			handleButtonRelease(ev.keyNum);
		}
	}

	return MenuEvent::NOOP;
}

#ifndef VERSION_STRING
#define VERSION_STRING "unknown"
#endif

#ifndef GIT_REV
#define GIT_REV "unknown"
#endif

MenuEvent MenuVersion::update()
{
	disp->backlightOn();

	// Line 0 (Row 0): Menu Name
	disp->gotoxy(0, 0);
	disp->print(menuName);

	// Line 1 (Row 1): Ver: VERSION_STRING
	char tmpBuf[32];
	char rowBuf[21];
	snprintf(tmpBuf, sizeof(tmpBuf), "Ver: %s", VERSION_STRING);
	formatRow20(rowBuf, tmpBuf);
	disp->gotoxy(0, 1);
	disp->print(rowBuf);

	// Line 2 (Row 2): Git Rev: GIT_REV
	snprintf(tmpBuf, sizeof(tmpBuf), "Git Rev: %s", GIT_REV);
	formatRow20(rowBuf, tmpBuf);
	disp->gotoxy(0, 2);
	disp->print(rowBuf);

	// Line 3 (Row 3): BACK button
	disp->gotoxy(16, 3);
	disp->print("BACK");

	DisplayEvent ev;
	if (getMenuInputEvent(&ev))
	{
		if (ev.type == DisplayEventType::KEY_PRESS)
		{
			switch (ev.keyNum)
			{
				case 4: // BACK
					return MenuEvent::BACK;
			}
		}
		else if (ev.type == DisplayEventType::KEY_RELEASE)
		{
			handleButtonRelease(ev.keyNum);
		}
	}

	return MenuEvent::NOOP;
}

void MenuConfigCode::onEnter()
{
	Menu::onEnter();
	configCode = getConfigurationString(&cfg);
	currentPage = 0;
	Serial.printf("Config Code (%u chars): %s\n", static_cast<unsigned>(configCode.length()), configCode.c_str());
}

MenuEvent MenuConfigCode::update()
{
	disp->backlightOn();

	const size_t charsPerPage = 60; // 3 rows x 20 columns
	const size_t totalPages = (configCode.length() > 0) ? ((configCode.length() + charsPerPage - 1) / charsPerPage) : 1;
	if (currentPage >= totalPages)
	{
		currentPage = totalPages - 1;
	}

	const size_t pageOffset = currentPage * charsPerPage;

	// Render current page across rows 0, 1, 2 (60 characters per page)
	for (size_t row = 0; row < 3; row++)
	{
		char line[21];
		std::memset(line, ' ', 20);
		line[20] = '\0';
		size_t start = pageOffset + row * 20;
		if (start < configCode.length())
		{
			size_t copyLen = configCode.length() - start;
			if (copyLen > 20)
				copyLen = 20;
			std::memcpy(line, configCode.data() + start, copyLen);
		}
		disp->gotoxy(0, row);
		disp->print(line);
	}

	// Row 3: Navigation buttons (PREV / NEXT + page indicator when multi-page) and BACK
	char footer[21];
	if (totalPages > 1)
	{
		const char* prevLabel = (currentPage > 0) ? "PREV" : "    ";
		const char* nextLabel = (currentPage + 1 < totalPages) ? "NEXT" : "    ";
		char pageBuf[24];
		snprintf(pageBuf, sizeof(pageBuf), "%u/%u", static_cast<unsigned>(currentPage + 1), static_cast<unsigned>(totalPages));
		snprintf(footer, sizeof(footer), "%.4s %.4s %-5.5s BACK", prevLabel, nextLabel, pageBuf);
	}
	else
	{
		snprintf(footer, sizeof(footer), "                BACK");
	}
	disp->gotoxy(0, 3);
	disp->print(footer);

	DisplayEvent ev;
	if (getMenuInputEvent(&ev))
	{
		if (ev.type == DisplayEventType::KEY_PRESS)
		{
			switch (ev.keyNum)
			{
				case 1: // PREV page
					if (currentPage > 0)
					{
						currentPage--;
					}
					break;
				case 2: // NEXT page
					if (currentPage + 1 < totalPages)
					{
						currentPage++;
					}
					break;
				case 4: // BACK
					return MenuEvent::BACK;
			}
		}
		else if (ev.type == DisplayEventType::KEY_RELEASE)
		{
			handleButtonRelease(ev.keyNum);
		}
	}

	return MenuEvent::NOOP;
}

MenuEvent MenuDetectorState::update()
{
	disp->backlightOn();

	// Line 0 (Row 0): Menu Name
	disp->gotoxy(0, 0);
	disp->print(menuName);

	// Line 1 (Row 1): Track 1 State
	char rowBuf[21];
	formatRow20(rowBuf, sm[0].getStateName(sm[0].getCurrentState()));
	disp->gotoxy(0, 1);
	disp->print(rowBuf);

	// Line 2 (Row 2): Track 2 State
	formatRow20(rowBuf, sm[1].getStateName(sm[1].getCurrentState()));
	disp->gotoxy(0, 2);
	disp->print(rowBuf);

	// Line 3 (Row 3): Clear columns 0-15 and display BACK at column 16 (Button 4 position)
	disp->gotoxy(0, 3);
	disp->print("                BACK");

	DisplayEvent ev;
	if (getMenuInputEvent(&ev))
	{
		if (ev.type == DisplayEventType::KEY_PRESS)
		{
			switch (ev.keyNum)
			{
				case 4: // BACK
					return MenuEvent::BACK;
			}
		}
		else if (ev.type == DisplayEventType::KEY_RELEASE)
		{
			handleButtonRelease(ev.keyNum);
		}
	}

	return MenuEvent::NOOP;
}

static const uint8_t SoftkeyInactive[8] =
{
	0b00000000,
	0b00001110,
	0b00010001,
	0b00010001,
	0b00010001,
	0b00001110,
	0b00000000,
	0b00000000
};

static const uint8_t SoftkeyActive[8] =
{
	0b00000000,
	0b00001110,
	0b00011111,
	0b00011111,
	0b00011111,
	0b00001110,
	0b00000000,
	0b00000000
};

void MenuIoStatus::onEnter()
{
	Menu::onEnter();
	disp->createCustomChar(1, SoftkeyInactive);
	disp->createCustomChar(2, SoftkeyActive);
}

MenuEvent MenuIoStatus::update()
{
	disp->backlightOn();

	// Line 0 (Row 0): Menu Name
	disp->gotoxy(0, 0);
	disp->print(menuName);

	// Line 1 (Row 1): Track A: A1:○ A2:○ TR:○ EN:●●
	char charA1   = gpio_get_level(AXLE_A1) ? '\x02' : '\x01';
	char charA2   = gpio_get_level(AXLE_A2) ? '\x02' : '\x01';
	char charTrkA = gpio_get_level(TRKA)    ? '\x02' : '\x01';
	char charEnA1 = gpio_get_level(AXLE_A1_EN) ? '\x02' : '\x01';
	char charEnA2 = gpio_get_level(AXLE_A2_EN) ? '\x02' : '\x01';

	char line1[21];
	snprintf(line1, sizeof(line1), "A1:%c A2:%c TR:%c EN:%c%c",
		charA1, charA2, charTrkA, charEnA1, charEnA2);
	disp->gotoxy(0, 1);
	disp->print(line1);

	// Line 2 (Row 2): Track B: B1:○ B2:○ TR:○ EN:●●
	char charB1   = gpio_get_level(AXLE_B1) ? '\x02' : '\x01';
	char charB2   = gpio_get_level(AXLE_B2) ? '\x02' : '\x01';
	char charTrkB = gpio_get_level(TRKB)    ? '\x02' : '\x01';
	char charEnB1 = gpio_get_level(AXLE_B1_EN) ? '\x02' : '\x01';
	char charEnB2 = gpio_get_level(AXLE_B2_EN) ? '\x02' : '\x01';

	char line2[21];
	snprintf(line2, sizeof(line2), "B1:%c B2:%c TR:%c EN:%c%c",
		charB1, charB2, charTrkB, charEnB1, charEnB2);
	disp->gotoxy(0, 2);
	disp->print(line2);

	// Line 3 (Row 3): Aux Output & Back button: AUX:○           BACK
	char charAux = gpio_get_level(AUX) ? '\x02' : '\x01';

	char line3[21];
	snprintf(line3, sizeof(line3), "AUX:%c           BACK", charAux);
	disp->gotoxy(0, 3);
	disp->print(line3);

	DisplayEvent ev;
	if (getMenuInputEvent(&ev))
	{
		if (ev.type == DisplayEventType::KEY_PRESS)
		{
			switch (ev.keyNum)
			{
				case 4: // BACK
					return MenuEvent::BACK;
			}
		}
		else if (ev.type == DisplayEventType::KEY_RELEASE)
		{
			handleButtonRelease(ev.keyNum);
		}
	}

	return MenuEvent::NOOP;
}

void MenuAxleCount::onEnter()
{
	Menu::onEnter();
	disp->createCustomChar(1, SoftkeyInactive);
	disp->createCustomChar(2, SoftkeyActive);
}

MenuEvent MenuAxleCount::update()
{
	disp->backlightOn();

	// Line 0 (Row 0): Menu Name
	disp->gotoxy(0, 0);
	disp->print(menuName);

	// Line 1 (Row 1): Track A: A1:○ A2:○    AX:   0
	char charA1 = gpio_get_level(AXLE_A1) ? '\x02' : '\x01';
	char charA2 = gpio_get_level(AXLE_A2) ? '\x02' : '\x01';
	uint32_t countA = std::min<uint32_t>(axleGetCount(0), 9999U);

	char line1[21];
	snprintf(line1, sizeof(line1), "A1:%c A2:%c    AX:%4lu",
		charA1, charA2, static_cast<unsigned long>(countA));
	disp->gotoxy(0, 1);
	disp->print(line1);

	// Line 2 (Row 2): Track B: B1:○ B2:○    AX:   0
	char charB1 = gpio_get_level(AXLE_B1) ? '\x02' : '\x01';
	char charB2 = gpio_get_level(AXLE_B2) ? '\x02' : '\x01';
	uint32_t countB = std::min<uint32_t>(axleGetCount(1), 9999U);

	char line2[21];
	snprintf(line2, sizeof(line2), "B1:%c B2:%c    AX:%4lu",
		charB1, charB2, static_cast<unsigned long>(countB));
	disp->gotoxy(0, 2);
	disp->print(line2);

	// Line 3 (Row 3): BACK button only
	disp->gotoxy(0, 3);
	disp->print("                BACK");

	DisplayEvent ev;
	if (getMenuInputEvent(&ev))
	{
		if (ev.type == DisplayEventType::KEY_PRESS)
		{
			switch (ev.keyNum)
			{
				case 4: // BACK
					return MenuEvent::BACK;
			}
		}
		else if (ev.type == DisplayEventType::KEY_RELEASE)
		{
			handleButtonRelease(ev.keyNum);
		}
	}

	return MenuEvent::NOOP;
}
