#include <Arduino.h>
#include <Wire.h>

#include "config/HardwareConfig.hpp"
#include "config/Pins.hpp"
#include "config/SystemConfig.hpp"
#include "utils/Logger.hpp"

using orange_sorter::config::HardwareConfig;
using orange_sorter::config::Pins;
using orange_sorter::config::SystemConfig;

namespace {
constexpr const char* kTag = "SMOKE2";
constexpr uint32_t kScanIntervalMs = 5000u;
uint32_t gLastScanMs = 0u;

void runI2cScan() {
    bool foundTcs = false;
    bool foundOled = false;
    uint8_t deviceCount = 0u;

    OS_LOG_INFO(kTag, "Scanning I2C bus (SDA=GPIO%u, SCL=GPIO%u)...",
                Pins::kI2cSda,
                Pins::kI2cScl);

    for (uint8_t addr = 0x01; addr < 0x7F; ++addr) {
        Wire.beginTransmission(addr);
        const uint8_t err = Wire.endTransmission();
        if (err == 0u) {
            ++deviceCount;
            const char* label = "Unknown device";
            if (addr == HardwareConfig::kTcs34725I2cAddress) {
                foundTcs = true;
                label = "TCS34725 Color Sensor";
            } else if (addr == HardwareConfig::kOledI2cAddress) {
                foundOled = true;
                label = "OLED SSD1306 Display";
            }
            OS_LOG_INFO(kTag, "  Found I2C device at 0x%02X (%s)", addr, label);
        }
    }

    OS_LOG_INFO(kTag, "Scan complete: %u device(s) found.", deviceCount);
    OS_LOG_INFO(kTag, "  TCS34725 (0x%02X): %s",
                HardwareConfig::kTcs34725I2cAddress,
                foundTcs ? "DETECTED" : "MISSING");
    OS_LOG_INFO(kTag, "  OLED     (0x%02X): %s",
                HardwareConfig::kOledI2cAddress,
                foundOled ? "DETECTED" : "MISSING");
}
}  // namespace

void setup() {
    Serial.begin(SystemConfig::kSerialBaudRate);
    delay(200);

    OS_LOG_INFO(kTag, "=== Smoke Test 2: Shared I2C Bus Scan ===");
    Wire.begin(Pins::kI2cSda, Pins::kI2cScl);
    Wire.setClock(HardwareConfig::kI2cClockHz);

    runI2cScan();
    gLastScanMs = millis();
}

void loop() {
    const uint32_t nowMs = millis();
    if (nowMs - gLastScanMs >= kScanIntervalMs) {
        gLastScanMs = nowMs;
        runI2cScan();
    }
}
