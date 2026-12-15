#include <Arduino.h>

#include "config/SystemConfig.hpp"
#include "hardware/ColorSensor.hpp"
#include "hardware/Display.hpp"
#include "utils/Logger.hpp"

using orange_sorter::config::SystemConfig;
using namespace orange_sorter::hardware;
using namespace orange_sorter::models;

namespace {
constexpr const char* kTag = "SMOKE5";
constexpr uint32_t kFrameIntervalMs = 2000u;
constexpr SortingCountersSnapshot kDemoCounters{4, 3, 2, 1};

ColorSensor colorSensor;
Display oled;
bool colorReady = false;
bool displayReady = false;
bool showDemoSummary = false;
uint32_t lastFrameMs = 0u;

SortingRecord demoRecord() {
    SortingRecord record;
    record.measurement.color = {400, 250, 100, 700, true, 0};
    record.measurement.size.estimatedDiameterMm = 68.0f;
    record.measurement.size.valid = true;
    record.measurement.complete = true;
    record.classification = {MaturityCategory::Matang, SizeCategory::Sedang, TargetBin::W3_Matang,
                             BusinessGrade::Standar, true, "SMOKE5"};
    record.servoS2AngleDeg = 35.0f;
    record.gateReleased = true;
    return record;
}
}  // namespace

void setup() {
    Serial.begin(SystemConfig::kSerialBaudRate);
    OS_LOG_INFO(kTag, "SSD1306 academic fixture | synthetic status and summary");

    const auto colorResult = colorSensor.begin();
    colorReady = colorResult == ColorSensorError::Ok;
    if (!colorReady) {
        OS_LOG_ERROR(kTag, "TCS34725 init error=%u", static_cast<unsigned>(colorResult));
    }

    const auto displayResult = oled.begin();
    displayReady = displayResult == DisplayError::Ok;
    if (!displayReady) {
        OS_LOG_ERROR(kTag, "SSD1306 init error=%u", static_cast<unsigned>(displayResult));
    }
}

void loop() {
    const uint32_t nowMs = millis();
    if (!displayReady || nowMs - lastFrameMs < kFrameIntervalMs) {
        return;
    }
    lastFrameMs = nowMs;

    const auto result = showDemoSummary
        ? oled.showSortingSummary(demoRecord(), kDemoCounters, false)
        : oled.showStatus("READY", "SMOKE 05 ACADEMIC", true);
    if (result != DisplayError::Ok) {
        OS_LOG_ERROR(kTag, "SSD1306 frame error=%u", static_cast<unsigned>(result));
        displayReady = false;
        return;
    }
    OS_LOG_INFO(kTag, "OLED %s frame submitted", showDemoSummary ? "summary" : "status");
    showDemoSummary = !showDemoSummary;

    if (colorReady) {
        ColorReading reading;
        const auto colorResult = colorSensor.readRaw(reading);
        if (colorResult == ColorSensorError::Ok && reading.valid) {
            OS_LOG_INFO(kTag, "TCS34725 RGBC valid after OLED | C=%u", static_cast<unsigned>(reading.clear));
        } else {
            OS_LOG_WARN(kTag, "TCS34725 read after OLED error=%u", static_cast<unsigned>(colorResult));
        }
    }
}
