#include "menu-custom.h"
#include "common.h"
#include "temperature.h"
#include "parser.h"
#include "audio.h"
#include "vocab.h"
#include "config-codec.h"
#include "io.h"
#include <cmath>
#include <format>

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
	unsigned long latestTime = 0;

	for (int i = 0; i < NUM_TRACKS; i++)
	{
		if (!data[i].lastSpokenMsg.empty())
		{
			if (bestIdx == -1 || data[i].lastSpokenMsgTime > latestTime)
			{
				bestIdx = i;
				latestTime = data[i].lastSpokenMsgTime;
			}
		}
	}
	return bestIdx;
}

void MenuHome::renderHomeUI(const std::string& statusText)
{
	TemperatureManager* tempMgr = TemperatureManager::getInstance();
	std::string tmpString1;
	std::string tmpString2;

	// 1. Milepost
	disp->gotoxy(0, 0);
	if (cfg.milepostDisplay)
	{
		tmpString1 = "Milepost ";
		tmpString1 += intToString(cfg.milepost, 4, 1);
		tmpString2 = centerString(tmpString1, 20);
		disp->print(tmpString2.c_str());
	}
	else
	{
		disp->print("                    ");
	}

	// 2. Status Text
	disp->gotoxy(0, 1);
	tmpString2 = centerString(statusText, 20);
	disp->print(tmpString2.c_str());

	// 3. Temperature
	disp->gotoxy(0, 2);
	if (cfg.temperatureDisplay && tempMgr)
	{
		tmpString1 = intToString(static_cast<int32_t>(std::lround(tempMgr->getTemperature())), 3, 0);
		tmpString1 += 0xDF;
		tmpString1 += cfg.temperatureUnitsF ? 'F' : 'C';
		tmpString2 = centerString(tmpString1, 20);
		disp->print(tmpString2.c_str());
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

	std::string tmpString;
	size_t startPos = 0;
	uint8_t lineCount = 0;

	// We process up to 3 lines max to avoid spilling onto row 3 (which holds the "MENU" prompt)
	while (startPos < message.length() && lineCount < 3)
	{
		size_t nextNewline = message.find('\n', startPos);
		std::string currentLine;
		
		if (nextNewline == std::string::npos)
		{
			currentLine = message.substr(startPos);
			startPos = message.length(); // Break loop next cycle
		}
		else
		{
			currentLine = message.substr(startPos, nextNewline - startPos);
			startPos = nextNewline + 1;
		}

		// Format individual line: center and truncate to width of 20
		tmpString = centerString(currentLine, 20);
		tmpString.resize(20);

		// Print directly to the designated cursor row
		disp->gotoxy(0, lineCount);
		disp->print(tmpString.c_str());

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
	std::string tmpString;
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

			dispString = getDisplayMessage();
			if(!dispString.empty())
			{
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

			dispString = getDisplayMessage();
			if(!dispString.empty())
			{
				state = MenuHomeState::MESSAGE;
			}
			else if(!active)
			{
				if (parserQueueEmpty() && audioQueueEmpty())
				{
					backlightState = false;
					backlightDelayStartTime = millis();
					delayBacklightOff = true;
					state = MenuHomeState::STANDBY;
				}
			}

			break;

		case MenuHomeState::MESSAGE:
			if(!dispString.empty())
			{
				renderMessage(dispString);
				lastDisplayedMessage = dispString;
			}
			else
			{
				renderMessage(lastDisplayedMessage);
				if (parserQueueEmpty() && audioQueueEmpty())
				{
					waitStartTime = millis();
					state = MenuHomeState::WAIT;
				}
			}
			dispString = getDisplayMessage();  // Fetch for next time around

			break;

		case MenuHomeState::WAIT:
		{
			dispString = getDisplayMessage();
			if(!dispString.empty())
			{
				state = MenuHomeState::MESSAGE;
				break;
			}

			renderMessage(lastDisplayedMessage);

			if( (millis() - waitStartTime) >= (cfg.summaryDisplayTime * 1000) )
			{
				backlightState = false;
				backlightDelayStartTime = millis();
				delayBacklightOff = true;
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
						if(delayBacklightOff)
							backlightState = false;
						else
							backlightState = !backlightState;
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
						savedBacklightState = backlightState;
						delayBacklightOff = false;
						muteState = true;
						audioMute();
						disp->backlightOn();
					}
					else
					{
						muteState = false;
						audioUnmute();
						backlightState = savedBacklightState;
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
						}
						else
						{
							delete obj;
						}

						waitStartTime = millis(); // Reset wait timer on repeat press
						data[trackIdx].lastSpokenMsgTime = millis(); // Reset repeat timeout timer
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

	disp->gotoxy(1, 1);
	disp->print("[");

	for(uint32_t i = 0; i < fullBlocks; i++)
	{
		disp->print((char)0x05);
	}
	if(partialBlockWidth > 0)
	{
		disp->print((char)partialBlockWidth);
	}
	for(uint32_t i = 0; i < emptyBlocks; i++)
	{
		disp->print(' ');
	}
	disp->print("]");

	// --- Custom Value Text Formatting (Line 2) ---
	std::string textStr;
	if (percentage > 100)
	{
		textStr = std::format("! {}% !", percentage);
	}
	else
	{
		textStr = std::format("{}%", percentage);
	}
	
	int padLeft = (20 - (int)textStr.length()) / 2;
	disp->gotoxy(0, 2);
	disp->print(std::string(padLeft, ' ') + textStr + std::string(20 - padLeft - textStr.length(), ' '));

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
	std::string vocabStr = cfg.externalVocabPresent ? cfg.vocabSelected : "Internal";
	if (vocabStr.length() < 20) {
		vocabStr.append(20 - vocabStr.length(), ' ');
	}
	disp->gotoxy(0, 1);
	disp->print(vocabStr.c_str());

	// Line 2 (Row 2): Words: N/M
	size_t n = vocabGetSize();
	std::string loadedStr = "Words: " + std::to_string(n) + "/" + std::to_string(requiredWordCount);
	
	if (loadedStr.length() < 20) {
		loadedStr.append(20 - loadedStr.length(), ' ');
	}
	disp->gotoxy(0, 2);
	disp->print(loadedStr.c_str());
	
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
	disp->gotoxy(0, 1);
	if (vocabGetSize() > 0)
	{
		std::string name = vocabGetName(currentIndex);
		disp->print(centerString(name, 20).c_str());
	}
	else
	{
		disp->print(centerString("< EMPTY >", 20).c_str());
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
	std::string countStr = std::to_string(5 - pressCount);
	disp->print(countStr.c_str());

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
			disp->print(currentVal == optIdx ? "[*] " : "[ ] ");
			disp->gotoxy(4, i + 1);

			// Get option name or default to "Internal"
			std::string optionText = options[optIdx].empty() ? "Internal" : options[optIdx];
			optionText = optionText.substr(0, 16);

			disp->print(optionText);
			
			// Pad remaining characters on the line with spaces
			int remaining = 16 - static_cast<int>(optionText.length());
			if (remaining > 0)
			{
				disp->print(std::string(remaining, ' '));
			}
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
					if (currentVal < options.size() - 1)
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
	std::string stackStr = std::format("STACK: {}", (unsigned long)(uxTaskGetStackHighWaterMark(NULL) * sizeof(StackType_t)));
	if (stackStr.length() < 20) {
		stackStr.append(20 - stackStr.length(), ' ');
	}
	disp->gotoxy(0, 1);
	disp->print(stackStr.c_str());

	// Line 2 (Row 2): Internal SRAM heap minimum ever free & currently used (bytes)
	std::string heapStr = std::format("HEAP: {} ({})",
		(unsigned long)ESP.getMinFreeHeap(),
		(unsigned long)(ESP.getHeapSize() - ESP.getFreeHeap()));
	if (heapStr.length() < 20) {
		heapStr.append(20 - heapStr.length(), ' ');
	}
	disp->gotoxy(0, 2);
	disp->print(heapStr.c_str());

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
	std::string verStr = "Ver: " + std::string(VERSION_STRING);
	if (verStr.length() < 20) {
		verStr.append(20 - verStr.length(), ' ');
	}
	disp->gotoxy(0, 1);
	disp->print(verStr.c_str());

	// Line 2 (Row 2): Git Rev: GIT_REV
	std::string gitStr = "Git Rev: " + std::string(GIT_REV);
	if (gitStr.length() < 20) {
		gitStr.append(20 - gitStr.length(), ' ');
	}
	disp->gotoxy(0, 2);
	disp->print(gitStr.c_str());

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
		std::string line;
		size_t start = pageOffset + row * 20;
		if (start < configCode.length())
		{
			line = configCode.substr(start, 20);
		}
		if (line.length() < 20)
		{
			line.append(20 - line.length(), ' ');
		}
		disp->gotoxy(0, row);
		disp->print(line.c_str());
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
	std::string s1 = sm[0].getStateName(sm[0].getCurrentState());
	if (s1.length() > 20) {
		s1 = s1.substr(0, 20);
	} else if (s1.length() < 20) {
		s1.append(20 - s1.length(), ' ');
	}
	disp->gotoxy(0, 1);
	disp->print(s1.c_str());

	// Line 2 (Row 2): Track 2 State
	std::string s2 = sm[1].getStateName(sm[1].getCurrentState());
	if (s2.length() > 20) {
		s2 = s2.substr(0, 20);
	} else if (s2.length() < 20) {
		s2.append(20 - s2.length(), ' ');
	}
	disp->gotoxy(0, 2);
	disp->print(s2.c_str());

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
