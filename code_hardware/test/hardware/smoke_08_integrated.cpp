#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>
#include <Adafruit_TCS34725.h>
#include <Arduino.h>
#include <ESP32Servo.h>
#include <Wire.h>

#include <cstdlib>
#include <cstring>

#include "config/HardwareConfig.hpp"
#include "config/Pins.hpp"
#include "config/SystemConfig.hpp"
#include "utils/Logger.hpp"

using orange_sorter::config::HardwareConfig;
using orange_sorter::config::Pins;
using orange_sorter::config::SystemConfig;

namespace {
constexpr const char* kTag = "SMOKE8";

Adafruit_TCS34725 gTcs(TCS34725_INTEGRATIONTIME_50MS, TCS34725_GAIN_4X);
Adafruit_SSD1306 gOled(HardwareConfig::kOledWidthPx,
                       HardwareConfig::kOledHeightPx,
                       &Wire,
                       HardwareConfig::kOledResetPin);
Servo gServoS1;
Servo gServoS2;

bool gTcsOk = false;
bool gOledOk = false;
bool gS1Armed = false;
bool gS2Armed = false;
char gCmdBuf[48];
size_t gCmdLen = 0u;

void renderStaticStatus(const char* lastAction) {
    if (!gOledOk) {
        return;
    }
    gOled.clearDisplay();
    gOled.setTextSize(1);
    gOled.setTextColor(SSD1306_WHITE);
    gOled.setCursor(0, 0);
    gOled.println("SMOKE 8: INTEGRATED");
    gOled.printf("TCS: %s  OLED: OK\n", gTcsOk ? "OK" : "ERR");
    gOled.printf("S1:%s  S2:%s\n", gS1Armed ? "ARM" : "OFF", gS2Armed ? "ARM" : "OFF");
    gOled.printf("ACT: %s\n", lastAction);
    gOled.println("NO SORTING WORKFLOW");
    gOled.display();
}

void readSensorsOnce() {
    if (gTcsOk) {
        uint16_t r = 0u, g = 0u, b = 0u, c = 0u;
        gTcs.getRawData(&r, &g, &b, &c);
        OS_LOG_INFO(kTag, "TCS34725 RAW: R=%u G=%u B=%u C=%u", r, g, b, c);
    } else {
        OS_LOG_WARN(kTag, "TCS34725 unavailable.");
    }

    digitalWrite(Pins::kUltrasonicTrig, LOW);
    delayMicroseconds(2);
    digitalWrite(Pins::kUltrasonicTrig, HIGH);
    delayMicroseconds(HardwareConfig::kHcSr04TriggerPulseUs);
    digitalWrite(Pins::kUltrasonicTrig, LOW);

    const unsigned long echoUs =
        pulseIn(Pins::kUltrasonicEcho, HIGH, HardwareConfig::kHcSr04EchoTimeoutUs);
    if (echoUs == 0ul) {
        OS_LOG_WARN(kTag, "HC-SR04: timeout");
    } else {
        const float distMm =
            (static_cast<float>(echoUs) * HardwareConfig::kSpeedOfSoundMmPerUs) * 0.5f;
        OS_LOG_INFO(kTag, "HC-SR04 RAW: echo=%lu us | dist=%.1f mm", echoUs, distMm);
    }
    renderStaticStatus("READ_RAW");
}

void detachAllServos() {
    if (gS1Armed) {
        gServoS1.detach();
        gS1Armed = false;
    }
    if (gS2Armed) {
        gServoS2.detach();
        gS2Armed = false;
    }
    pinMode(Pins::kServoGateS1Pwm, INPUT);
    pinMode(Pins::kServoGuideS2Pwm, INPUT);
    OS_LOG_INFO(kTag, "All servos DETACHED (zero PWM pulses).");
    renderStaticStatus("DETACHED");
}

void handleCommand(const char* cmd) {
    if (std::strcmp(cmd, "READ") == 0) {
        readSensorsOnce();
    } else if (std::strcmp(cmd, "DETACH") == 0) {
        detachAllServos();
    } else if (std::strncmp(cmd, "S1 ", 3) == 0) {
        int deg = std::atoi(cmd + 3);
        if (deg < 0) deg = 0;
        if (deg > 90) deg = 90;
        const uint16_t us = static_cast<uint16_t>(
            HardwareConfig::kServoS1MinPulseUs +
            (deg / 90.0f) * (HardwareConfig::kServoS1MaxPulseUs - HardwareConfig::kServoS1MinPulseUs));
        if (!gS1Armed) {
            gServoS1.setPeriodHertz(HardwareConfig::kServoPwmFrequencyHz);
            gServoS1.attach(Pins::kServoGateS1Pwm,
                            HardwareConfig::kServoS1MinPulseUs,
                            HardwareConfig::kServoS1MaxPulseUs);
            gS1Armed = true;
        }
        gServoS1.writeMicroseconds(us);
        OS_LOG_INFO(kTag, "S1 manual -> %d deg (%u us)", deg, us);
        renderStaticStatus("S1_CMD");
    } else if (std::strncmp(cmd, "S2 ", 3) == 0) {
        float mech = static_cast<float>(std::atof(cmd + 3));
        if (mech < HardwareConfig::kServoS2MinMechAngleDeg) mech = HardwareConfig::kServoS2MinMechAngleDeg;
        if (mech > HardwareConfig::kServoS2MaxMechAngleDeg) mech = HardwareConfig::kServoS2MaxMechAngleDeg;
        const float servoDeg = HardwareConfig::kServoS2CenterOffsetDeg + mech;
        const uint16_t us = static_cast<uint16_t>(
            HardwareConfig::kServoS2MinPulseUs +
            (servoDeg / 180.0f) * (HardwareConfig::kServoS2MaxPulseUs - HardwareConfig::kServoS2MinPulseUs));
        if (!gS2Armed) {
            gServoS2.setPeriodHertz(HardwareConfig::kServoPwmFrequencyHz);
            gServoS2.attach(Pins::kServoGuideS2Pwm,
                            HardwareConfig::kServoS2MinPulseUs,
                            HardwareConfig::kServoS2MaxPulseUs);
            gS2Armed = true;
        }
        gServoS2.writeMicroseconds(us);
        OS_LOG_INFO(kTag, "S2 manual -> mech=%.1f deg (%u us)", mech, us);
        renderStaticStatus("S2_CMD");
    } else {
        OS_LOG_WARN(kTag, "Commands: READ | S1 <0..90> | S2 <-38..38> | DETACH");
    }
}
}  // namespace

void setup() {
    // SAFETY: Keep both servo PWM pins high-impedance at startup (zero unintended pulses).
    pinMode(Pins::kServoGateS1Pwm, INPUT);
    pinMode(Pins::kServoGuideS2Pwm, INPUT);

    // Pull TRIG LOW immediately.
    pinMode(Pins::kUltrasonicTrig, OUTPUT);
    digitalWrite(Pins::kUltrasonicTrig, LOW);
    pinMode(Pins::kUltrasonicEcho, INPUT);

    Serial.begin(SystemConfig::kSerialBaudRate);
    delay(200);

    OS_LOG_INFO(kTag, "=== Smoke Test 8: Integrated Hardware Coexistence Check ===");
    OS_LOG_INFO(kTag, "Note: Pin/bus coexistence test only — NO sorting workflow.");

    Wire.begin(Pins::kI2cSda, Pins::kI2cScl);
    Wire.setClock(HardwareConfig::kI2cClockHz);

    gTcsOk = gTcs.begin(HardwareConfig::kTcs34725I2cAddress, &Wire);
    gOledOk = gOled.begin(SSD1306_SWITCHCAPVCC, HardwareConfig::kOledI2cAddress);

    OS_LOG_INFO(kTag, "TCS34725 (0x%02X): %s", HardwareConfig::kTcs34725I2cAddress, gTcsOk ? "OK" : "FAIL");
    OS_LOG_INFO(kTag, "OLED     (0x%02X): %s", HardwareConfig::kOledI2cAddress, gOledOk ? "OK" : "FAIL");
    OS_LOG_INFO(kTag, "HC-SR04  (TRIG=%u, ECHO=%u): Configured", Pins::kUltrasonicTrig, Pins::kUltrasonicEcho);
    OS_LOG_WARN(kTag, "Servos S1 (GPIO %u) & S2 (GPIO %u): DISARMED at boot (zero PWM).",
                Pins::kServoGateS1Pwm,
                Pins::kServoGuideS2Pwm);
    OS_LOG_INFO(kTag, "Commands: READ | S1 <0..90> | S2 <-38..38> | DETACH");
    renderStaticStatus("READY");
}

void loop() {
    while (Serial.available() > 0) {
        const char ch = static_cast<char>(Serial.read());
        if (ch == '\r' || ch == '\n') {
            if (gCmdLen > 0u) {
                gCmdBuf[gCmdLen] = '\0';
                handleCommand(gCmdBuf);
                gCmdLen = 0u;
            }
        } else if (gCmdLen + 1u < sizeof(gCmdBuf)) {
            gCmdBuf[gCmdLen++] = (ch >= 'a' && ch <= 'z') ? static_cast<char>(ch - 'a' + 'A') : ch;
        }
    }
}
