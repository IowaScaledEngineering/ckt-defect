#include <cmath>
#include "temperature.h"

TemperatureManager::TemperatureManager(DetectorConfiguration* cfg) : _config(cfg) {
	// Register this instance globally if one doesn't exist yet
	if (_instance == nullptr)
	{
		_instance = this;
	}
}

TemperatureManager::~TemperatureManager() {
	if (_instance == this) {
		_instance = nullptr;
	}
}

TemperatureManager* TemperatureManager::getInstance() {
	return _instance;
}

bool TemperatureManager::begin() {
	_isInitialized = _sensor.begin();
	if (_isInitialized) {
		Serial.println("TMP1075 temperature sensor initialized.");
	} else {
		Serial.println("! TMP1075 temperature sensor not detected.");
	}
	reprime();
	return _isInitialized;
}

void TemperatureManager::reprime() {
	if (!_config) return;

	if (!_config->temperatureReal) {
		// Prime current temperature and an independent initial target within current bounds
		_currentTemperatureC = generateRandomTargetCelsius();
		_targetTemperatureC = generateRandomTargetCelsius();
		_updateCounter = 0;
	}

	update(); // Run an update pass immediately
}

void TemperatureManager::update() {
	if (!_config) return;

	if (_config->temperatureReal) {
		// Mode: Real Chip Reading
		if (!_isInitialized) {
			_isInitialized = _sensor.begin();
			if (!_isInitialized) return;
			Serial.println("TMP1075 temperature sensor re-initialized.");
		}
		float readingC = 0.0f;
		if (_sensor.readTemperatureC(readingC)) {
			_currentTemperatureC = readingC;
		}
	} else {
		// Mode: Filtered Simulation Reading
		_updateCounter++;

		if (_updateCounter >= _targetInterval)
		{
			_targetTemperatureC = generateRandomTargetCelsius();
			_updateCounter = 0;
		}

		// Compute the delta and apply the fraction back to the current temperature
		float delta = _targetTemperatureC - _currentTemperatureC;
		_currentTemperatureC += (_filterCoefficient * delta);

		char unit = _config->temperatureUnitsF ? 'F' : 'C';
		float currentTemp = getTemperature();
		int32_t roundedTemp = static_cast<int32_t>(std::lround(currentTemp));
		float targetTemp = _config->temperatureUnitsF ? ((_targetTemperatureC * 1.8f) + 32.0f) : _targetTemperatureC;
		Serial.printf("Temp: %.2f %c -> %ld %c (sim, target: %.2f %c, %lu/%lu)\n",
			currentTemp, unit, static_cast<long>(roundedTemp), unit, targetTemp, unit,
			static_cast<unsigned long>(_updateCounter), static_cast<unsigned long>(_targetInterval));
	}
}

// Private helper to centralize absolute random generation logic
float TemperatureManager::generateRandomTargetCelsius() {
	if (!_config) return 0.0f;

	// Boundaries are now guaranteed to be natively in Celsius
	float minT = _config->minTemperatureC;
	float maxT = _config->maxTemperatureC;
	
	// Generate a smooth random number cleanly between the Celsius boundaries using hardware RNG
	float randFraction = static_cast<float>(getHardwareRandom() % 10000U) / 10000.0f;
	return minT + randFraction * (maxT - minT);
}

void TemperatureManager::setFilterParameters(float n, uint32_t m) {
	if (n > 0.0f && n <= 1.0f) _filterCoefficient = n;
	if (m > 0) _targetInterval = m;
}

float TemperatureManager::getTemperatureC() const {
	return _currentTemperatureC;
}

float TemperatureManager::getTemperatureF() const {
	return (_currentTemperatureC * 1.8f) + 32.0f;
}

// Automatically formats output based on configuration's unit flag
float TemperatureManager::getTemperature() const
{
	if (_config && _config->temperatureUnitsF) {
		return getTemperatureF();
	}
	return _currentTemperatureC;
}
