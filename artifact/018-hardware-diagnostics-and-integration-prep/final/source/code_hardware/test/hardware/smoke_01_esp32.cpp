#include <Arduino.h>

#include "config/Pins.hpp"
#include "config/SystemConfig.hpp"
#include "utils/Logger.hpp"

using orange_sorter::config::Pins;
using orange_sorter::config::SystemConfig;

namespace {
constexpr const char* kTag = "SMOKE1";
constexpr uint32_t kHeartbeatIntervalMs = 2000u;
uint32_t gLastHeartbeatMs = 0u;
uint32_t gBeatCount = 0u;
}  // namespace

void setup() {
    Serial.begin(SystemConfig::kSerialBaudRate);
    delay(200);

    OS_LOG_INFO(kTag, "=== Smoke Test 1: ESP32 Startup & Serial ===");
    OS_LOG_INFO(kTag, "Chip Model   : %s (rev %u)", ESP.getChipModel(), ESP.getChipRevision());
    OS_LOG_INFO(kTag, "CPU Freq     : %lu MHz", static_cast<unsigned long>(ESP.getCpuFreqMHz()));
    OS_LOG_INFO(kTag, "Free Heap    : %lu bytes", static_cast<unsigned long>(ESP.getFreeHeap()));
    OS_LOG_INFO(kTag, "Pin Contract : SDA=%u SCL=%u TRIG=%u ECHO=%u S1=%u S2=%u",
                Pins::kI2cSda,
                Pins::kI2cScl,
                Pins::kUltrasonicTrig,
                Pins::kUltrasonicEcho,
                Pins::kServoGateS1Pwm,
                Pins::kServoGuideS2Pwm);
    OS_LOG_INFO(kTag, "[PASS] ESP32 booted and Serial output active.");
}

void loop() {
    const uint32_t nowMs = millis();
    if (nowMs - gLastHeartbeatMs >= kHeartbeatIntervalMs) {
        gLastHeartbeatMs = nowMs;
        ++gBeatCount;
        OS_LOG_INFO(kTag, "Heartbeat #%lu | uptime=%lu ms | freeHeap=%lu B",
                    static_cast<unsigned long>(gBeatCount),
                    static_cast<unsigned long>(nowMs),
                    static_cast<unsigned long>(ESP.getFreeHeap()));
    }
}
