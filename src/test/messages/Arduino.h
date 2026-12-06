#pragma once
#include <iostream>
#include <string>
#include <cstdarg>
#include <cstdio>
#include <cstdint>

// FreeRTOS Mock Stubs
using StackType_t = uint8_t;
inline uint32_t uxTaskGetStackHighWaterMark(void*) { return 4096; }
inline uint32_t xPortGetFreeHeapSize(void) { return 128000; }
inline uint32_t xPortGetMinimumEverFreeHeapSize(void) { return 120000; }

class MockEspClass {
public:
    uint32_t getHeapSize() { return 320000; }
    uint32_t getFreeHeap() { return 128000; }
    uint32_t getMinFreeHeap() { return 120000; }
};
inline MockEspClass ESP;

// Simulating Arduino Serial Object
class MockSerial {
public:
    void print(const char* s) { std::cout << s; }
    void print(int n) { std::cout << n; }
    void println(const char* s) { std::cout << s << "\n"; }
    void println(int n) { std::cout << n << "\n"; }

    // Implement printf for MockSerial
    void printf(const char* format, ...) {
        va_list args;
        va_start(args, format);
        vprintf(format, args);
        va_end(args);
    }
};
extern MockSerial Serial;

// Mock the real Arduino TwoWire class name
class TwoWire {
public:
    void begin() {}
    void beginTransmission(int) {}
    int endTransmission() { return 0; }
    void write(int) {}
    int read() { return 0; }
    void requestFrom(int, int) {}
};
extern TwoWire Wire;

// Mock TemperatureManager completely inline here so messages.cpp can see it
class TemperatureManager {
private:
    inline static TemperatureManager* _instance = nullptr;
    double _temp = 72.0;
public:
    static TemperatureManager* getInstance() {
        if (!_instance) {
            static TemperatureManager instance;
            _instance = &instance;
        }
        return _instance;
    }
    void setMockTemperature(double t) { _temp = t; }
    // Added const to exactly match what messages.cpp expects
    double getTemperature() const { return _temp; } 
};