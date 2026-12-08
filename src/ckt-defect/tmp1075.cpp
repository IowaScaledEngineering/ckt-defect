#include "tmp1075.h"

TMP1075::TMP1075(uint8_t address)
	: _address(address), _i2cPort(nullptr)
{
}

bool TMP1075::begin(TwoWire &wirePort)
{
	_i2cPort = &wirePort;
	
	// Verify device is responding on the I2C bus
	_i2cPort->beginTransmission(_address);
	return (_i2cPort->endTransmission() == 0);
}

bool TMP1075::readTemperatureC(float& tempC)
{
	int16_t raw = 0;
	if (!readRegister16(TMP1075_REG_TEMP, raw)) {
		return false;
	}
	
	// TMP1075 returns a 12-bit signed value left-justified in a 16-bit field.
	// The bottom 4 bits are 0. Shift right by 4 and sign-extend from 12 bits.
	uint16_t u12 = static_cast<uint16_t>(raw) >> 4;
	if (u12 & 0x0800) {
		u12 |= 0xF000;
	}
	
	// LSB resolution is 0.0625°C
	tempC = static_cast<float>(static_cast<int16_t>(u12)) * 0.0625f;
	return true;
}

bool TMP1075::shutdown(bool enable)
{
	int16_t rawConfig = 0;
	if (!readRegister16(TMP1075_REG_CONFIG, rawConfig)) {
		return false;
	}
	uint16_t config = static_cast<uint16_t>(rawConfig);
	if (enable) {
		config |= 0x0100; // Set SD (Shutdown) bit
	} else {
		config &= ~0x0100; // Clear SD bit
	}
	return writeRegister16(TMP1075_REG_CONFIG, config);
}

bool TMP1075::readRegister16(uint8_t reg, int16_t& value)
{
	if (_i2cPort == nullptr) {
		return false;
	}
	_i2cPort->beginTransmission(_address);
	_i2cPort->write(reg);
	if (_i2cPort->endTransmission(false) != 0) { // Send repeated start
		return false;
	}
	
	if (_i2cPort->requestFrom(_address, (uint8_t)2) == 2 && _i2cPort->available() >= 2) {
		uint8_t msb = _i2cPort->read();
		uint8_t lsb = _i2cPort->read();
		value = static_cast<int16_t>((msb << 8) | lsb);
		return true;
	}
	return false;
}

bool TMP1075::writeRegister16(uint8_t reg, uint16_t value)
{
	if (_i2cPort == nullptr) {
		return false;
	}
	_i2cPort->beginTransmission(_address);
	_i2cPort->write(reg);
	_i2cPort->write((uint8_t)(value >> 8));   // MSB
	_i2cPort->write((uint8_t)(value & 0xFF)); // LSB
	return (_i2cPort->endTransmission() == 0);
}
