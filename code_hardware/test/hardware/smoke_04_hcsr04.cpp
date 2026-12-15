#include <Arduino.h>

#include <cerrno>
#include <cstdlib>
#include <cstring>

#include "config/Pins.hpp"
#include "config/SystemConfig.hpp"
#include "hardware/SizeSensor.hpp"
#include "utils/Logger.hpp"

using orange_sorter::config::Pins;
using orange_sorter::config::SystemConfig;
using orange_sorter::hardware::SizeSensor;
using orange_sorter::hardware::SizeSensorError;

namespace {
constexpr const char* kTag = "SMOKE4";
constexpr uint32_t kMeasureIntervalMs = 500u;
SizeSensor gSizeSensor;
bool gInitialized = false;
uint32_t gLastMeasureMs = 0u;
// Candidate values are supplied explicitly for a single bench comparison.
char gCommand[80]{};
std::size_t gLength = 0;
bool gLineTooLong = false;

bool readProfile(const char* command, orange_sorter::calibration::SizeCalibration& profile) {
    constexpr char kPrefix[] = "SIZE ";
    if (std::strncmp(command, kPrefix, sizeof(kPrefix) - 1) != 0) {
        return false;
    }
    const char* cursor = command + sizeof(kPrefix) - 1;
    for (float* dest : {&profile.d0Mm, &profile.alphaDeg, &profile.dMinMm, &profile.dMaxMm}) {
        while (*cursor == ' ') {
            ++cursor;
        }
        char* end = nullptr;
        errno = 0;
        const float value = std::strtof(cursor, &end);
        if (end == cursor || errno == ERANGE || (*end != ' ' && *end != '\0')) {
            return false;
        }
        *dest = value;
        cursor = end;
    }
    while (*cursor == ' ') {
        ++cursor;
    }
    return *cursor == '\0' && orange_sorter::calibration::isValidSizeCalibration(profile);
}

bool pollBatchCommand() {
    if (Serial.available() <= 0) {
        return false;
    }
    const int ch = Serial.read();
    if (ch != '\r' && ch != '\n') {
        if (gLength + 1 < sizeof(gCommand) && ch >= ' ' && ch <= '~') {
            gCommand[gLength++] = static_cast<char>(ch);
        } else {
            gLineTooLong = true;
        }
        return false;
    }
    if (gLength == 0 && !gLineTooLong) {
        return false;
    }

    gCommand[gLength] = '\0';
    orange_sorter::calibration::SizeCalibration profile{};
    const bool valid = !gLineTooLong && readProfile(gCommand, profile);
    gLength = 0;
    gLineTooLong = false;
    if (!valid) {
        OS_LOG_WARN(kTag, "Use SIZE <d0_mm> <alpha_deg> <dmin_mm> <dmax_mm>");
        return false;
    }

    orange_sorter::models::SizeReading reading{};
    const uint32_t startedAtMs = millis();
    const auto result = gSizeSensor.readSize(profile, reading);
    // Resume the raw schedule from the end of the batch, including errors.
    gLastMeasureMs = millis();
    const auto elapsedMs = static_cast<unsigned long>(gLastMeasureMs - startedAtMs);
    OS_LOG_INFO(kTag, "CANDIDATE d0=%.3f mm | alpha=%.3f deg | window=[%.3f,%.3f] mm",
                profile.d0Mm, profile.alphaDeg, profile.dMinMm, profile.dMaxMm);
    if (result != SizeSensorError::Ok || !reading.valid) {
        OS_LOG_WARN(kTag, "CANDIDATE SIZE invalid | error=%u | elapsed=%lu ms",
                    static_cast<unsigned>(result), elapsedMs);
    } else {
        OS_LOG_INFO(kTag, "CANDIDATE SIZE median=%.3f mm | diameter=%.3f mm | uptime=%lu ms | elapsed=%lu ms",
                    reading.rawDistanceMm, reading.estimatedDiameterMm,
                    static_cast<unsigned long>(reading.capturedAtMs), elapsedMs);
    }
    return true;
}
}  // namespace

void setup() {
    const auto result = gSizeSensor.begin();
    Serial.begin(SystemConfig::kSerialBaudRate);
    delay(200);

    OS_LOG_INFO(kTag, "=== Smoke Test 4: HC-SR04 Raw Ultrasonic Distance ===");
    if (result != SizeSensorError::Ok) {
        OS_LOG_ERROR(kTag, "HC-SR04 begin error=%u", static_cast<unsigned>(result));
        return;
    }
    gInitialized = true;
    OS_LOG_INFO(kTag, "Single test batch: SIZE <d0_mm> <alpha_deg> <dmin_mm> <dmax_mm>");
    OS_LOG_INFO(kTag, "TRIG=GPIO%u idle LOW after setup | ECHO=GPIO%u via PROJECT_BASELINE.md divider",
                static_cast<unsigned>(Pins::kUltrasonicTrig),
                static_cast<unsigned>(Pins::kUltrasonicEcho));
}

void loop() {
    if (!gInitialized) {
        return;
    }
    if (pollBatchCommand()) {
        return;
    }

    const uint32_t nowMs = millis();
    if (nowMs - gLastMeasureMs < kMeasureIntervalMs) {
        return;
    }
    gLastMeasureMs = nowMs;

    float distanceMm = 0.0f;
    const auto result = gSizeSensor.readDistanceMm(distanceMm);
    if (result != SizeSensorError::Ok) {
        OS_LOG_WARN(kTag, "HC-SR04 raw distance invalid | error=%u", static_cast<unsigned>(result));
        return;
    }
    OS_LOG_INFO(kTag, "HC-SR04 rawDist=%.1f mm", distanceMm);
}
