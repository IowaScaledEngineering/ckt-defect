#include "display-lcd.h"

namespace {
inline char sanitizeLcdChar(char c)
{
	uint8_t b = static_cast<uint8_t>(c);
	if (b == SPECIAL_COMMAND || b == '\r' || b == '\n' || b == '\b') // 0xFE, CR, LF, BS
		return ' ';
	return c;
}
} // namespace

DisplayLcd::DisplayLcd(TwoWire &wirePort, uint8_t i2c_addr)
	: _i2cPort(&wirePort), 
	  _i2cAddr(i2c_addr),
	  _displayControl(LCD_DISPLAYON | LCD_CURSOROFF | LCD_BLINKOFF),
	  _displayMode(LCD_ENTRYLEFT | LCD_ENTRYSHIFTDECREMENT),
	  _lastButtonState(0), // Initialize all buttons as unpressed
	  _cursorX(0),
	  _cursorY(0),
	  _clearPending(false),
	  _backlight(false),               // Defaults to off
	  _brightnessValue(128),          // Default mid brightness (0-255 range)
	  _hardwareBrightness(0),       // 128-157 range.  Out-of-bounds flag to guarantee initial sync
	  _customChars{},
	  _customCharMask(0)
{
	// Initialize cache with spaces
	for (int r = 0; r < LCD_ROWS; ++r) {
		for (int c = 0; c < LCD_COLS; ++c) {
			_cache[r][c] = ' ';
		}
	}
	init();
}

DisplayLcd::~DisplayLcd()
{
	// No terminal states or settings to restore
}

void DisplayLcd::init(void)
{
	beginTransmission();
	transmit(SPECIAL_COMMAND);                      // Send special command character
	transmit(LCD_DISPLAYCONTROL | _displayControl); // Send the display command
	transmit(SPECIAL_COMMAND);                      // Send special command character
	transmit(LCD_ENTRYMODESET | _displayMode);      // Send the entry mode command
	transmit(SETTING_COMMAND);                      // Put LCD into setting mode
	transmit(CLEAR_COMMAND);                        // Send clear display command
	if (endTransmission() == 0) {                   // Stop transmission
		delay(5);                                   // Let things settle
		_clearPending = false;
	} else {
		_clearPending = true;
	}

	// Push initial default brightness setup over I2C
	syncBacklightHardware();
}

void DisplayLcd::beginTransmission(void)
{
	_i2cPort->beginTransmission(_i2cAddr);
}

void DisplayLcd::transmit(uint8_t data)
{
	_i2cPort->write(data);
}

void DisplayLcd::transmitChar(char c)
{
	uint8_t b = static_cast<uint8_t>(c);
	if (b == SETTING_COMMAND) {
		// OpenLCD escapes literal '|' (0x7C) by sending it twice ("||")
		transmit(SETTING_COMMAND);
	}
	transmit(b);
}

uint8_t DisplayLcd::endTransmission(void)
{
	return _i2cPort->endTransmission();
}

uint8_t DisplayLcd::command(uint8_t cmd)
{
	beginTransmission();
	transmit(SETTING_COMMAND); // Put LCD into setting mode
	transmit(cmd);             // Send the command code
	return endTransmission();
}

uint8_t DisplayLcd::specialCommand(uint8_t cmd)
{
	beginTransmission();
	transmit(SPECIAL_COMMAND); // Send special command character
	transmit(cmd);             // Send the command code
	return endTransmission();
}

void DisplayLcd::retryPendingClear(void)
{
	if (!_clearPending) {
		return;
	}
	if (command(CLEAR_COMMAND) == 0) {
		delay(5);
		_clearPending = false;
		for (int r = 0; r < LCD_ROWS; ++r) {
			for (int c = 0; c < LCD_COLS; ++c) {
				_cache[r][c] = ' ';
			}
		}
	}
}

void DisplayLcd::clear(void)
{
	// Skip hardware clear and 5 ms settle delay if cached screen is already blank and no clear is pending
	bool alreadyBlank = true;
	for (int r = 0; r < LCD_ROWS && alreadyBlank; ++r) {
		for (int c = 0; c < LCD_COLS; ++c) {
			if (_cache[r][c] != ' ') {
				alreadyBlank = false;
				break;
			}
		}
	}

	if (!alreadyBlank || _clearPending) {
		// Force immediate physical clear; only blank _cache on ACK so a transient NACK retries cleanly
		if (command(CLEAR_COMMAND) == 0) {
			delay(5);
			_clearPending = false;
			for (int r = 0; r < LCD_ROWS; ++r) {
				for (int c = 0; c < LCD_COLS; ++c) {
					_cache[r][c] = ' ';
				}
			}
		} else {
			_clearPending = true;
		}
	}

	_cursorX = 0;
	_cursorY = 0;
}

void DisplayLcd::refresh(void)
{
	beginTransmission();
	endTransmission();

	// 1. Force rewrite the backlight / brightness configuration
	// Set to an impossible hardware domain value to guarantee the cache mismatch triggers
	_hardwareBrightness = 0; 
	syncBacklightHardware();

	// 2. Clear the physical screen hardware and reset hardware position
	const bool cleared = (command(CLEAR_COMMAND) == 0);
	if (cleared) {
		delay(5); // Settle time for a screen clear
		_clearPending = false;
	} else {
		_clearPending = true;
	}

	// Re-upload any custom characters to CGRAM
	for (uint8_t loc = 0; loc < 8; ++loc)
	{
		if (_customCharMask & (1 << loc))
		{
			beginTransmission();
			transmit(SETTING_COMMAND);
			transmit(27 + loc);
			for (int i = 0; i < 8; ++i)
			{
				transmit(_customChars[loc][i]);
			}
			endTransmission();
		}
	}

	// 3. Loop through the entire local cache and dump it directly to hardware
	for (int r = 0; r < LCD_ROWS; ++r) {
		// Reposition the physical LCD cursor to the start of this row
		bool rowOk = (gotoxySendCmd(0, r) == 0);
		if (rowOk) {
			beginTransmission();
			for (int c = 0; c < LCD_COLS; ++c) {
				// Stream the cached characters line-by-line straight into the I2C transaction
				transmitChar(_cache[r][c]);
			}
			rowOk = (endTransmission() == 0);
		}
		if (!rowOk && cleared) {
			// Hardware row was blanked by CLEAR_COMMAND but failed to repaint;
			// clear _cache[r] so the next 100 Hz tick repaints it automatically
			for (int c = 0; c < LCD_COLS; ++c) {
				_cache[r][c] = ' ';
			}
		}
	}

	// 4. Align internal tracking states back to the hardware home position
	_cursorX = 0;
	_cursorY = 0;
}

// Only updates the internal cache cursor positions
void DisplayLcd::gotoxy(int x, int y)
{
	// Keep variables within LCD matrix bounds
	if (x < 0) x = 0;
	if (x >= LCD_COLS) x = LCD_COLS - 1;
	if (y < 0) y = 0;
	if (y >= LCD_ROWS) y = LCD_ROWS - 1;

	_cursorX = x;
	_cursorY = y;
}

// Only sends the command to the physical LCD screen
uint8_t DisplayLcd::gotoxySendCmd(int x, int y)
{
	if (x < 0) x = 0;
	if (x >= LCD_COLS) x = LCD_COLS - 1;
	if (y < 0) y = 0;
	if (y >= LCD_ROWS) y = LCD_ROWS - 1;

	int row_offsets[] = {0x00, 0x40, 0x14, 0x54};
	return specialCommand(LCD_SETDDRAMADDR | (x + row_offsets[y]));
}

void DisplayLcd::advanceCursor(void)
{
	_cursorX++;
	if (_cursorX >= LCD_COLS) {
		_cursorX = 0;
		_cursorY++;
		if (_cursorY >= LCD_ROWS) {
			_cursorY = 0; // Wrap around to the top left
		}
	}
}

void DisplayLcd::print(char c)
{
	retryPendingClear();
	c = sanitizeLcdChar(c);

	// Skip I2C writes if a clear is still pending or cache already matches
	if (!_clearPending && _cache[_cursorY][_cursorX] != c) {
		// Force physical hardware to align with current cache cursor tracking before writing;
		// only write & commit cache if cursor positioning ACK'd
		if (gotoxySendCmd(_cursorX, _cursorY) == 0) {
			beginTransmission();
			transmitChar(c);
			if (endTransmission() == 0) {
				_cache[_cursorY][_cursorX] = c;
			}
		}
	}
	
	// Advance position state regardless of whether we physically wrote it
	advanceCursor();
}

void DisplayLcd::print(const char *str)
{
	if (str == nullptr) return;
	retryPendingClear();

	char pendingChars[LCD_COLS];
	int pendingRow = 0;
	int pendingStartX = 0;
	int pendingCount = 0;
	bool inTransaction = false;
	// Short-circuit further I2C attempts for this string if clear is pending or any transaction NACKs
	bool busError = _clearPending;

	auto flushTransaction = [&]() {
		if (!inTransaction) return;
		if (endTransmission() == 0) {
			for (int k = 0; k < pendingCount; ++k) {
				_cache[pendingRow][pendingStartX + k] = pendingChars[k];
			}
		} else {
			busError = true;
		}
		pendingCount = 0;
		inTransaction = false;
	};

	while (*str) {
		char c = sanitizeLcdChar(*str);

		if (!busError && _cache[_cursorY][_cursorX] != c) {
			// Found a mismatch! If we aren't transmitting yet, position the hardware and start
			if (!inTransaction) {
				// Hardware relocation — only start transmitting if cursor positioning ACK'd
				if (gotoxySendCmd(_cursorX, _cursorY) == 0) {
					beginTransmission();
					pendingRow = _cursorY;
					pendingStartX = _cursorX;
					pendingCount = 0;
					inTransaction = true;
				} else {
					busError = true;
				}
			}

			if (inTransaction) {
				// Stage character for cache commit on ACK and write into the active I2C packet
				if (pendingCount < LCD_COLS) {
					pendingChars[pendingCount++] = c;
				}
				transmitChar(c);
			}
		} 
		else {
			// This character already matches the cache (or bus errored).
			// If we were actively streaming a mismatched block, send it over I2C now before we skip ahead.
			flushTransaction();
		}
		
		// Internal cursor state must advance in tandem with the processed string element
		advanceCursor();
		if (_cursorX == 0 && inTransaction) {
			// Close the I2C transaction on row wrap so the next character re-issues
			// gotoxySendCmd() for the non-contiguous HD44780 DDRAM row offset
			flushTransaction();
		}
		str++;
	}

	// Clean up any remaining buffered mismatch data at the end of the string loop
	flushTransaction();
}

void DisplayLcd::print(const std::string &str)
{
	print(str.c_str());
}

void DisplayLcd::createCustomChar(uint8_t location, const uint8_t* charmap)
{
	if (charmap == nullptr) return;
	location &= 0x07; // OpenLCD has 8 slots available: 0-7

	// Cache custom character pattern in memory
	for (int i = 0; i < 8; i++) {
		_customChars[location][i] = charmap[i];
	}
	_customCharMask |= (1 << location);
	
	beginTransmission();
	transmit(SETTING_COMMAND);   // Put LCD into setting mode
	transmit(27 + location);     // OpenLCD command range for custom chars is 27-34
	
	for (int i = 0; i < 8; i++) {
		transmit(charmap[i]);
	}
	
	endTransmission();
}

bool DisplayLcd::getEvent(DisplayEvent *event)
{
	if (event == nullptr || eventQueue.isEmpty())
		return false;
		
	auto e = eventQueue.pop();
	if (!e.has_value())
		return false;
		
	*event = *e;
	return true;
}

void DisplayLcd::backlightOn(void)
{
	_backlight = true;
	syncBacklightHardware();
}

void DisplayLcd::backlightOff(void)
{
	_backlight = false;
	syncBacklightHardware();
}

bool DisplayLcd::getBacklight(void) const
{
	return _backlight;
}

void DisplayLcd::setBrightness(uint8_t value)
{
	_brightnessValue = value;
	syncBacklightHardware();
}

uint8_t DisplayLcd::getBrightness(void) const
{
	return _brightnessValue;
}

// Caching helper logic for OpenLCD backlighting commands
void DisplayLcd::syncBacklightHardware(void)
{
	uint8_t targetPhysicalBrightness = 128; // OpenLCD backlight command address (128-157 range)

	if (_backlight) {
		// Fast 8-bit AVR approximation for (brightness * 29) / 255.
		// Maximum divergence from true division across 0-255 range is 0.11,
		// which safely truncates to the exact same integer.
		uint16_t intermediate = static_cast<uint16_t>(_brightnessValue);
		
		// intermediate * 29 -> (b * 16) + (b * 8) + (b * 4) + b
		intermediate = (intermediate << 4) + (intermediate << 3) + (intermediate << 2) + intermediate; //

		// Add half of 256 divisor to ensure clean round-to-nearest mapping
		intermediate += 128;
		
		// Extract high byte directly to handle zero-overhead register evaluation
		targetPhysicalBrightness += static_cast<uint8_t>(intermediate >> 8); //
	}

	// Safely checks physical domain registers (128 - 157) against cached properties
	if (_hardwareBrightness != targetPhysicalBrightness) {
		beginTransmission();
		transmit(SETTING_COMMAND); // Set backlight amount
		transmit(targetPhysicalBrightness);
		if (endTransmission() == 0) {
			_hardwareBrightness = targetPhysicalBrightness; // Caches active physical state only on ACK
		}
	}
}

bool DisplayLcd::readKeys(void)
{
	// Request 1 byte of data containing button states from the LCD module
	if (_i2cPort->requestFrom(_i2cAddr, static_cast<uint8_t>(1)) == 1)
	{
		// Only lower nibble (buttons 1-4 press/release) is consumed by menus;
		// upper nibble (KEY_LONG) is unused and omitted so it cannot fill eventQueue
		uint8_t currentButtonState = _i2cPort->read() & 0x0F;
		uint8_t changed = currentButtonState ^ (_lastButtonState & 0x0F);

		if (changed)
		{
			for (int i = 0; i < 4; ++i)
			{
				const uint8_t mask = static_cast<uint8_t>(1U << i);
				if (changed & mask)
				{
					DisplayEventType type = (currentButtonState & mask)
						? DisplayEventType::KEY_PRESS
						: DisplayEventType::KEY_RELEASE;

					DisplayEvent newEvent = {type, i + 1};
					// Only commit this bit if push succeeded so a dropped KEY_RELEASE retries next tick
					if (eventQueue.push(newEvent))
					{
						if (currentButtonState & mask)
							_lastButtonState |= mask;
						else
							_lastButtonState &= static_cast<uint8_t>(~mask);
					}
				}
			}
		}

		return true; // I2C request was successful (ACK'd)
	}

	// I2C request failed (NACK'd): synthesize KEY_RELEASE for any held buttons to stop auto-repeat;
	// only clear each bit once pushed so a full queue retries on the next poll
	if (_lastButtonState & 0x0F)
	{
		for (int i = 0; i < 4; ++i)
		{
			const uint8_t mask = static_cast<uint8_t>(1U << i);
			if (_lastButtonState & mask)
			{
				DisplayEvent relEvent = {DisplayEventType::KEY_RELEASE, i + 1};
				if (eventQueue.push(relEvent))
				{
					_lastButtonState &= static_cast<uint8_t>(~mask);
				}
			}
		}
	}

	return false; // I2C request failed (NACK'd)
}
