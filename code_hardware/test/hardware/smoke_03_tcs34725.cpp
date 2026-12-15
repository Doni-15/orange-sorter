#include <Arduino.h>

#include "config/SystemConfig.hpp"
#include "hardware/ColorSensor.hpp"
#include "utils/Logger.hpp"

using orange_sorter::config::SystemConfig;
using orange_sorter::hardware::ColorSensor;
using orange_sorter::hardware::ColorSensorError;
using orange_sorter::models::ColorReading;

namespace {
constexpr const char* kTag = "SMOKE3";
constexpr uint32_t kReadIntervalMs = 1000u;

ColorSensor gColorSensor;
bool gSensorReady = false;
uint32_t gLastReadMs = 0u;
void printReading(const char* kind, ColorSensorError error, const ColorReading& reading) {
    if (error != ColorSensorError::Ok || !reading.valid) {
        OS_LOG_WARN(kTag, "%s RGBC invalid, error=%u", kind, static_cast<unsigned>(error));
        return;
    }
    OS_LOG_INFO(kTag, "%s RGBC valid | R=%u | G=%u | B=%u | C=%u | uptime=%lu ms", kind,
                static_cast<unsigned>(reading.red), static_cast<unsigned>(reading.green),
                static_cast<unsigned>(reading.blue), static_cast<unsigned>(reading.clear),
                static_cast<unsigned long>(reading.capturedAtMs));
}
}  // namespace

void setup() {
    Serial.begin(SystemConfig::kSerialBaudRate);
    delay(200);

    OS_LOG_INFO(kTag, "=== Smoke Test 3: TCS34725 Raw Driver | A: average batch, R: re-init ===");
    const auto result = gColorSensor.begin();
    if (result != ColorSensorError::Ok) {
        OS_LOG_ERROR(kTag, "TCS34725 begin error=%u", static_cast<unsigned>(result));
        return;
    }
    gSensorReady = gColorSensor.isReady();
    if (gSensorReady) {
        OS_LOG_INFO(kTag, "TCS34725 initialized and responding.");
    } else {
        OS_LOG_ERROR(kTag, "TCS34725 did not ACK after initialization.");
    }
}

void loop() {
    if (Serial.available() > 0) {
        const int command = Serial.read();
        if (command == 'R' || command == 'r') {
            const auto result = gColorSensor.begin();
            gSensorReady = result == ColorSensorError::Ok;
            OS_LOG_INFO(kTag, "Re-init status=%u", static_cast<unsigned>(result));
            gLastReadMs = millis();
            return;
        }
        if (command == 'A' || command == 'a') {
            ColorReading average{};
            const uint32_t startedAtMs = millis();
            const auto result = gColorSensor.readAveraged(SystemConfig::kColorSampleCount, average);
            gLastReadMs = millis();
            printReading("AVERAGED", result, average);
            OS_LOG_INFO(kTag, "Batch elapsed=%lu ms", static_cast<unsigned long>(gLastReadMs - startedAtMs));
            return;
        }
    }

    if (!gSensorReady) {
        return;
    }

    const uint32_t nowMs = millis();
    if (nowMs - gLastReadMs >= kReadIntervalMs) {
        gLastReadMs = nowMs;
        ColorReading reading{};
        const auto result = gColorSensor.readRaw(reading);
        printReading("RAW", result, reading);
    }
}
