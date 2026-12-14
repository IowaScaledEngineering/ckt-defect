#include "menu.h"
#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace {
uint32_t parseThumbwheelValue(const std::string& digits)
{
	if (digits.empty()) return 0;
	char* endptr = nullptr;
	unsigned long long parsed = std::strtoull(digits.c_str(), &endptr, 10);
	if (endptr == digits.c_str()) return 0;
	return (parsed > UINT32_MAX) ? UINT32_MAX : static_cast<uint32_t>(parsed);
}
} // namespace

void Menu::formatRow20(char (&buf)[21], const char* text)
{
	size_t len = text ? std::strlen(text) : 0;
	if (len > 20)
		len = 20;
	std::memset(buf, ' ', 20);
	if (len > 0)
		std::memcpy(buf, text, len);
	buf[20] = '\0';
}

void Menu::formatCentered20Len(char (&buf)[21], const char* text, size_t len)
{
	if (!text)
		len = 0;
	if (len > 20)
		len = 20;
	size_t leftPad = (20 - len) / 2;
	std::memset(buf, ' ', 20);
	if (len > 0)
		std::memcpy(buf + leftPad, text, len);
	buf[20] = '\0';
}

void Menu::formatCentered20(char (&buf)[21], const char* text)
{
	formatCentered20Len(buf, text, text ? std::strlen(text) : 0);
}

// --- Centralized Base Class Input Helper Mechanisms ---

bool Menu::getMenuInputEvent(DisplayEvent *ev)
{
	bool gotEvent = disp->getEvent(ev);

	// Reset the absolute hold timer if no button is being pressed/held
	if (lastButtonNum == 0)
	{
		absoluteHoldStartTime = 0;
	}

	// Handle button-hold timing evaluation if no fresh event occurred
	if(!gotEvent && getMillis != nullptr && lastButtonNum != 0)
	{
		// If this is the very start of a press sequence, capture the initial time
		if (absoluteHoldStartTime == 0)
		{
			absoluteHoldStartTime = getMillis();
		}

		uint32_t currentDelay = initialHoldDelayMs;
		
		if (isHolding)
		{
			// Measure total hold time from the absolute start of the press sequence
			if ((getMillis() - absoluteHoldStartTime) >= longHoldDelayMs)
			{
				currentDelay = fastDelayMs;
			}
			else
			{
				currentDelay = holdDelayMs;
			}
		}

		if((getMillis() - lastButtonPressTime) >= currentDelay)
		{
			ev->type = DisplayEventType::KEY_PRESS;
			ev->keyNum = lastButtonNum;
			gotEvent = true;
			isHolding = true;
			lastButtonPressTime = getMillis(); // Reset interval for subsequent continuous repeats
		}
	}
	return gotEvent;
}

void Menu::handleButtonPress(int keyNum)
{
	if(getMillis != nullptr) 
	{ 
		uint32_t now = getMillis();
		if (lastButtonNum != keyNum)
		{
			isHolding = false;
			absoluteHoldStartTime = now;
		}
		lastButtonNum = keyNum; 
		lastButtonPressTime = now; 
	}
}

void Menu::handleButtonRelease(int keyNum)
{
	if(keyNum == lastButtonNum)
	{
		lastButtonNum = 0;
		isHolding = false;
		absoluteHoldStartTime = 0;
	}
}

void Menu::setSaveCallback(std::function<void()> onSave)
{
	saveCallback = std::move(onSave);
}

uint32_t Menu::getValue()
{
	if(getFunc32) return getFunc32();
	if(getFuncBool) return getFuncBool() ? 1 : 0;
	if(valPtrBool) return *valPtrBool ? 1 : 0;
	return 0;
}

void Menu::setValue(uint32_t value)
{
	if(setFunc32) setFunc32(value);
	else if(setFuncBool) setFuncBool(value != 0);
	else if(valPtrBool) *valPtrBool = (value != 0);
}

void Menu::applyChange(uint32_t value)
{
	lastButtonNum = 0;
	isHolding = false;
	setValue(value);
	if(saveCallback)
	{
		saveCallback();
	}
}

void Menu::cancel()
{
	lastButtonNum = 0;
	isHolding = false;
	if(realTime)
	{
		setValue(originalVal);
	}
}

// --- Menu UI Subclass Implementations ---

MenuEvent MenuListSelector::update()
{
	// Count visible children without heap allocation
	uint32_t totalVisible = 0;
	for(const auto &child : children)
	{
		if(child->isVisible())
		{
			totalVisible++;
		}
	}

	if(totalVisible == 0)
		return MenuEvent::BACK;

	// Clamp selector if the number of visible items changed
	if(selector >= totalVisible)
	{
		selector = totalVisible - 1;
	}

	disp->backlightOn();
	disp->gotoxy(1, 3);
	disp->print("UP");
	disp->gotoxy(5, 3);
	disp->print("DOWN");
	disp->gotoxy(11, 3);
	disp->print("SLCT");
	disp->gotoxy(16, 3);
	disp->print("BACK");

	// Calculate scrolling window to keep selector in the middle (row 1)
	int32_t firstMenu;

	if(totalVisible <= 3)
	{
		firstMenu = 0;
	}
	else
	{
		// Attempt to put the selector at row index 1 (the middle)
		firstMenu = (int32_t)selector - 1;
		if(firstMenu < 0)
			firstMenu = 0;
		else if(firstMenu > (int32_t)totalVisible - 3)
			firstMenu = (int32_t)totalVisible - 3; // Pin window to the bottom if we reach the end
	}

	auto findVisibleChild = [&](uint32_t targetIdx) -> const Menu* {
		uint32_t idx = 0;
		for(const auto &child : children)
		{
			if(child->isVisible())
			{
				if(idx == targetIdx)
					return child.get();
				idx++;
			}
		}
		return nullptr;
	};

	// Render the 3 visible menu slots
	char rowBuf[21];
	for(uint32_t i = 0; i < 3; i++)
	{
		uint32_t menuIdx = (uint32_t)firstMenu + i;
		disp->gotoxy(0, i);

		if(menuIdx < totalVisible)
		{
			const Menu* item = findVisibleChild(menuIdx);
			const char* name = item ? item->getName().c_str() : "";
			snprintf(rowBuf, sizeof(rowBuf), "%c %-18.18s", (selector == menuIdx) ? '>' : ' ', name);
			disp->print(rowBuf);
		}
		else
		{
			// Blank line if there are no more menu choices
			disp->print("                    ");
		}
	}

	DisplayEvent ev;
	if(getMenuInputEvent(&ev))
	{
		if(ev.type == DisplayEventType::KEY_PRESS)
		{
			if(ev.keyNum == 1 && selector > 0)
			{
				selector--;
				handleButtonPress(1);
			}
			else if(ev.keyNum == 2 && selector < totalVisible - 1)
			{
				selector++;
				handleButtonPress(2);
			}
			else if(ev.keyNum == 3)
			{
				lastButtonNum = 0;
				isHolding = false;
				return MenuEvent::FORWARD;
			}
			else if(ev.keyNum == 4)
			{
				lastButtonNum = 0;
				isHolding = false;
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

void MenuDigitThumbwheel::onEnter()
{
	Menu::onEnter();
	uint32_t totalDigits = std::clamp<uint32_t>(static_cast<uint32_t>(iDigits) + fDigits, 1U, 9U);
	uint32_t maxVal = 1;
	for (uint32_t d = 0; d < totalDigits; ++d)
	{
		maxVal *= 10U;
	}
	maxVal -= 1U;

	uint32_t initVal = std::min<uint32_t>(getValue(), maxVal);
	originalVal = initVal;
	char buf[24];
	snprintf(buf, sizeof(buf), "%0*lu", static_cast<int>(totalDigits), static_cast<unsigned long>(initVal));
	modStr.assign(buf);
	curDigit = 0;
}

MenuEvent MenuDigitThumbwheel::update()
{
	disp->backlightOn();
	disp->gotoxy(0, 0);
	disp->print(menuName);
	disp->gotoxy(1, 3);
	disp->print("++");
	disp->gotoxy(6, 3);
	disp->print(">>");
	disp->gotoxy(10, 3);
	disp->print("SAVE");
	disp->gotoxy(16, 3);
	disp->print("CNCL");

	bool leading = true;
	int keepIndex = (int)modStr.length() - (int)fDigits - 1;

	// Assemble row 1 ("[...]") and row 2 ("^") into stack buffers for single I2C prints
	char valRow[21];
	size_t valPos = 0;
	valRow[valPos++] = '[';
	for(uint32_t i = 0; i < modStr.length() && valPos < 19; i++)
	{
		if(fDigits > 0 && i == (modStr.length() - fDigits) && valPos < 19)
			valRow[valPos++] = '.';
		char ch = modStr[i];
		if(suppressLeadingZeros && (int)i < keepIndex)
		{
			if(leading && ch == '0')
				ch = ' ';
			else
				leading = false;
		}
		if(valPos < 19)
			valRow[valPos++] = ch;
	}
	valRow[valPos++] = ']';
	valRow[valPos] = '\0';
	disp->gotoxy(1, 1);
	disp->print(valRow);

	char curRow[21];
	size_t curPos = 0;
	for(uint32_t i = 0; i < modStr.length() && curPos < 18; i++)
	{
		if(fDigits > 0 && i == (modStr.length() - fDigits) && curPos < 18)
			curRow[curPos++] = ' ';
		if(curPos < 18)
			curRow[curPos++] = (i == curDigit ? '^' : ' ');
	}
	curRow[curPos] = '\0';
	disp->gotoxy(2, 2);
	disp->print(curRow);

	DisplayEvent ev;
	if(getMenuInputEvent(&ev))
	{
		if(ev.type == DisplayEventType::KEY_PRESS)
		{
			if(ev.keyNum == 1 && !modStr.empty())
			{
				modStr[curDigit] = ((modStr[curDigit] - '0' + 1) % 10) + '0';
				handleButtonPress(1);
				if(realTime)
				{
					setValue(parseThumbwheelValue(modStr));
				}
			}
			else if(ev.keyNum == 2 && !modStr.empty())
			{
				curDigit = (curDigit + 1) % modStr.length();
				handleButtonPress(2);
			}
			else if(ev.keyNum == 3)
			{
				applyChange(parseThumbwheelValue(modStr));
				return MenuEvent::BACK;
			}
			else if(ev.keyNum == 4)
			{
				cancel();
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

void MenuNumberDial::onEnter()
{
	Menu::onEnter();
	int32_t initVal = static_cast<int32_t>(getValue());
	currentVal = std::clamp(initVal, minVal, maxVal);
	originalVal = static_cast<uint32_t>(currentVal);
}

MenuEvent MenuNumberDial::update()
{
	disp->backlightOn();
	disp->gotoxy(0, 0);
	disp->print(menuName);

	disp->gotoxy(1, 3);
	disp->print("--");
	disp->gotoxy(6, 3);
	disp->print("++");
	disp->gotoxy(11, 3);
	disp->print("SAVE");
	disp->gotoxy(16, 3);
	disp->print("CNCL");

	// Format directly into a stack buffer with leading-space padding and optional units (18 cols from x=2)
	char valBuf[19];
	if(!units.empty())
	{
		snprintf(valBuf, sizeof(valBuf), "%*ld %s", maxDigits, static_cast<long>(currentVal), units.c_str());
	}
	else
	{
		snprintf(valBuf, sizeof(valBuf), "%*ld", maxDigits, static_cast<long>(currentVal));
	}

	disp->gotoxy(2, 1);
	disp->print(valBuf);

	DisplayEvent ev;
	if(getMenuInputEvent(&ev))
	{
		if(ev.type == DisplayEventType::KEY_PRESS)
		{
			switch(ev.keyNum)
			{
				case 1:
				{
					int64_t nextVal = static_cast<int64_t>(currentVal) - static_cast<int64_t>(stepVal);
					currentVal = static_cast<int32_t>(std::max<int64_t>(minVal, nextVal));
					handleButtonPress(1);
					if(realTime)
					{
						setValue(static_cast<uint32_t>(currentVal));
					}
					break;
				}
				case 2:
				{
					int64_t nextVal = static_cast<int64_t>(currentVal) + static_cast<int64_t>(stepVal);
					currentVal = static_cast<int32_t>(std::min<int64_t>(maxVal, nextVal));
					handleButtonPress(2);
					if(realTime)
					{
						setValue(static_cast<uint32_t>(currentVal));
					}
					break;
				}
				case 3:
					applyChange(static_cast<uint32_t>(currentVal));
					return MenuEvent::BACK;
				case 4:
					cancel();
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

void MenuBoolSelector::onEnter()
{
	Menu::onEnter();
	currentVal = (getValue() != 0);
	originalVal = currentVal;
}

MenuEvent MenuBoolSelector::update()
{
	disp->backlightOn();
	disp->gotoxy(0, 0);
	disp->print(menuName);

	disp->gotoxy(1, 3);
	disp->print(btnTrueName);
	disp->gotoxy(6, 3);
	disp->print(btnFalseName);
	disp->gotoxy(11, 3);
	disp->print("SAVE");
	disp->gotoxy(16, 3);
	disp->print("CNCL");

	// 1. Render Option 1 (associated with true) on line 1
	char rowBuf[21];
	snprintf(rowBuf, sizeof(rowBuf), "%s%-16.16s", currentVal ? "[*] " : "[ ] ", optTrueName.c_str());
	disp->gotoxy(0, 1);
	disp->print(rowBuf);

	// 2. Render Option 2 (associated with false) on line 2
	snprintf(rowBuf, sizeof(rowBuf), "%s%-16.16s", !currentVal ? "[*] " : "[ ] ", optFalseName.c_str());
	disp->gotoxy(0, 2);
	disp->print(rowBuf);
	
	DisplayEvent ev;
	if(getMenuInputEvent(&ev)) // Now robustly tracks hold configurations consistently
	{
		if(ev.type == DisplayEventType::KEY_PRESS)
		{
			switch(ev.keyNum)
			{
				case 1:
					currentVal = true;
					handleButtonPress(1);
					if(realTime)
					{
						setValue(1);
					}
					break;
				case 2:
					currentVal = false;
					handleButtonPress(2);
					if(realTime)
					{
						setValue(0);
					}
					break;
				case 3:
					applyChange(currentVal ? 1 : 0);
					return MenuEvent::BACK;
				case 4:
					cancel();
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

void MenuOptionSelector::onEnter()
{
	Menu::onEnter();
	currentVal = getValue();
	originalVal = currentVal;

	// If the value is beyond the end of the list, go to the last item
	if(currentVal >= options.size())
	{
		currentVal = options.empty() ? 0 : (uint32_t)options.size() - 1;
	}
	topIndex = 0;
}

MenuEvent MenuOptionSelector::update()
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

	// Scroll management to keep focus visible inside the available 2 lines
	if(currentVal < topIndex)
	{
		topIndex = currentVal;
	}
	else if(currentVal >= topIndex + 2)
	{
		topIndex = currentVal - 1;
	}

	// Clamp window bounds safely
	if(options.size() <= 2)
	{
		topIndex = 0;
	}
	else if(topIndex > options.size() - 2)
	{
		topIndex = (uint32_t)options.size() - 2;
	}

	// Render the 2 available rows for options
	char rowBuf[21];
	for(uint32_t i = 0; i < 2; i++)
	{
		uint32_t optIdx = topIndex + i;
		disp->gotoxy(0, i + 1);

		if(optIdx < options.size())
		{
			snprintf(rowBuf, sizeof(rowBuf), "%s%-16.16s", (currentVal == optIdx) ? "[*] " : "[ ] ", options[optIdx].c_str());
			disp->print(rowBuf);
		}
		else
		{
			// Clear the line if there are no items to show
			disp->print("                    ");
		}
	}

	DisplayEvent ev;
	if(getMenuInputEvent(&ev))
	{
		if(ev.type == DisplayEventType::KEY_PRESS)
		{
			switch(ev.keyNum)
			{
				case 1:
					if(!options.empty() && currentVal > 0)
						currentVal--;
					handleButtonPress(1);
					if(realTime && !options.empty())
					{
						setValue(currentVal);
					}
					break;
				case 2:
					if(!options.empty() && currentVal + 1 < options.size())
						currentVal++;
					handleButtonPress(2);
					if(realTime && !options.empty())
					{
						setValue(currentVal);
					}
					break;
				case 3:
					if(!options.empty())
					{
						applyChange(currentVal);
					}
					return MenuEvent::BACK;
				case 4:
					cancel();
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

void MenuPercentageBar::onEnter()
{
	Menu::onEnter();
	originalVal = getValue();

	// 1. Convert raw value to percentage with proper mathematical rounding (+ maxVal/2)
	uint32_t rawVal = std::clamp<uint32_t>(getValue(), 0U, maxVal);
	uint32_t initialPct = (uint32_t)((((uint64_t)rawVal * 100) + (maxVal / 2)) / maxVal);

	if(stepVal > 0)
	{
		uint32_t remainder = initialPct % stepVal;
		if(remainder >= (stepVal + 1) / 2)
		{
			initialPct += (stepVal - remainder); // Round up
		}
		else
		{
			initialPct -= remainder; // Round down
		}
	}

	// Final safety clamp to percentage boundaries
	currentVal = (int32_t)std::clamp<uint32_t>(initialPct, 0U, 100U);

	// Initialize the 5 custom fractional-width column bar pieces (5x8 pixels)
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

MenuEvent MenuPercentageBar::update()
{
	disp->backlightOn();
	disp->gotoxy(0, 0);
	disp->print(menuName);

	disp->gotoxy(1, 3);
	disp->print("--");
	disp->gotoxy(6, 3);
	disp->print("++");
	disp->gotoxy(11, 3);
	disp->print("SAVE");
	disp->gotoxy(16, 3);
	disp->print("CNCL");

	// Dynamic calculation of percentage bounds based on inputs
	uint32_t percentage = std::clamp<int32_t>(currentVal, 0, 100);

	// --- Visual Bar Render Math (Line 1) ---
	// 15 display slots * 5 internal columns per slot = 75 discrete steps total.
	// We map the 0-100 percentage scale smoothly down to the 0-75 bar step scale.
	uint32_t totalSteps = (percentage * 75) / 100;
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

	// Center aligned value text on row 2
	char textBuf[16];
	char rowBuf[21];
	snprintf(textBuf, sizeof(textBuf), "%lu%%", static_cast<unsigned long>(percentage));
	formatCentered20(rowBuf, textBuf);

	disp->gotoxy(0, 2);
	disp->print(rowBuf);

	auto percentToRaw = [this](uint32_t pct) -> uint32_t {
		return std::min<uint32_t>(
			static_cast<uint32_t>(((static_cast<uint64_t>(pct) * maxVal) + 50U) / 100U),
			maxVal);
	};

	DisplayEvent ev;
	if(getMenuInputEvent(&ev))
	{
		if(ev.type == DisplayEventType::KEY_PRESS)
		{
			switch(ev.keyNum)
			{
				case 1:
					currentVal -= (int32_t)stepVal;
					if(currentVal < 0)
						currentVal = 0;
					handleButtonPress(1);
					if(realTime)
					{
						setValue(percentToRaw(static_cast<uint32_t>(currentVal)));
					}
					break;

				case 2:
					currentVal += (int32_t)stepVal;
					if(currentVal > 100)
						currentVal = 100;
					handleButtonPress(2);
					if(realTime)
					{
						setValue(percentToRaw(static_cast<uint32_t>(currentVal)));
					}
					break;

				case 3:
					applyChange(percentToRaw(percentage));
					return MenuEvent::BACK;

				case 4:
					cancel();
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
