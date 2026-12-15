#pragma once

#include <cstdint>

namespace orange_sorter::config {
    /**
     * @brief Hardware electrical, bus, sensor, geometry, and actuator limits.
     *
     * Status legend:
     * - [VERIFIED]                      : Datasheet / locked architectural specification.
     * - [PROVISIONAL]                   : Baseline engineering value; may change during Phase 1..6.
     * - [REQUIRES PHYSICAL CALIBRATION] : Simulator / nominal value; MUST be calibrated on physical hardware.
     */
    struct HardwareConfig {
        // ------------------------------------------------------------------------
        // I2C Bus & Device Addresses
        // ------------------------------------------------------------------------
        static constexpr uint32_t kI2cClockHz = 100000u;          // [VERIFIED] 100 kHz Standard Mode
        static constexpr uint8_t kTcs34725I2cAddress = 0x29;      // [VERIFIED] Fixed ams TCS34725 address
        static constexpr uint8_t kOledI2cAddress = 0x3C;          // [VERIFIED] Typical SSD1306 0.96" address (verify via I2C scan)

        // ------------------------------------------------------------------------
        // OLED SSD1306 Display Dimensions
        // ------------------------------------------------------------------------
        static constexpr uint8_t kOledWidthPx = 128;              // [VERIFIED]
        static constexpr uint8_t kOledHeightPx = 64;              // [VERIFIED]
        static constexpr int8_t kOledResetPin = -1;               // [VERIFIED] No dedicated reset GPIO

        // ------------------------------------------------------------------------
        // TCS34725 Color Sensor Nominal Settings
        // Confirm exposure and optical headroom in the physical measurement tunnel.
        // ------------------------------------------------------------------------
        static constexpr uint16_t kTcs34725MaxAdcCount = 65535u;  // [VERIFIED] 16-bit RGBC ADC ceiling
        static constexpr uint16_t kTcs34725SaturationGuard = 60000u;  // [PROVISIONAL] Upper guard in ADC counts
        static constexpr uint8_t kTcs34725NominalAtime = 0xEB;   // [REQUIRES PHYSICAL CALIBRATION] 50.4 ms nominal
        static constexpr uint8_t kTcs34725NominalGainX = 4u;      // [REQUIRES PHYSICAL CALIBRATION]

        // TCS3472 ATIME encoding and per-step digital ADC capacity (datasheet).
        static constexpr uint32_t tcsIntegrationSteps(uint8_t atime) {
            return 256u - atime;
        }

        static constexpr uint16_t tcsDigitalClippingLimit(uint8_t atime) {
            const uint32_t adcCounts = tcsIntegrationSteps(atime) * 1024u;
            constexpr uint16_t ceiling = kTcs34725SaturationGuard < kTcs34725MaxAdcCount
                ? kTcs34725SaturationGuard : kTcs34725MaxAdcCount;
            return adcCounts < ceiling ? static_cast<uint16_t>(adcCounts) : ceiling;
        }

        // ------------------------------------------------------------------------
        // HC-SR04 Ultrasonic Sensor & EC-01 Measurement Chamber Geometry
        // Source: Engineering simulator baseline (REV D-S v1.2 EC-01).
        // NOTE: Legacy d0 = 140 mm (v1.1 vertical mount) is RETIRED and NOT used here.
        // Do NOT treat these values as physically calibrated constants.
        // ------------------------------------------------------------------------
        static constexpr uint8_t kHcSr04TriggerPulseUs = 10u;     // [VERIFIED] Datasheet minimum 10 us pulse
        static constexpr uint32_t kHcSr04EchoTimeoutUs = 30000u;  // [PROVISIONAL] ~5 m timeout guard to prevent lockup
        static constexpr float kSpeedOfSoundMmPerUs = 0.343f;     // [PROVISIONAL] ~20 C dry air (adjust for ambient temp)
        static constexpr float kHcSr04DeadZoneMm = 20.0f;         // [VERIFIED] Datasheet minimum reliable range
        static constexpr float kHcSr04RatedMaxDistanceMm = 4000.0f;  // Nominal datasheet range, distinct from ping timeout.

        // EC-01 Elevated Upper-Right Side Cantilever Geometry:
        // - kHcSr04AngleFromRampNormalDeg (alpha = 35 deg from ramp normal, i.e. 55 deg elevation above ramp deck)
        // - kHcSr04BaselineDistanceMm (d0 = 165.0 mm from transducer face to bottom-center reference P_ref)
        static constexpr float kHcSr04AngleFromRampNormalDeg = 35.0f;  // [REQUIRES PHYSICAL CALIBRATION] EC-01 simulator baseline
        static constexpr float kHcSr04BaselineDistanceMm = 165.0f;     // [REQUIRES PHYSICAL CALIBRATION] EC-01 simulator baseline

        // ------------------------------------------------------------------------
        // Servo Mechanical Limits & Provisional PWM Envelope
        // Model baseline (REV D-S v1.2):
        // - S1: SG90 Micro Servo (Main Release Gate + S-P09B dual rounded stopper pins)
        // - S2: MG996R Metal Gear Servo + 25T Aluminum Horn (Three-Way Sweeping Guide)
        //
        // WARNING: Never command final sorting positions on assembled hardware without
        // detaching horns first and performing physical endpoint calibration!
        // ------------------------------------------------------------------------
        static constexpr uint16_t kServoPwmFrequencyHz = 50u;     // [VERIFIED] Standard analog servo PWM

        // Servo S1 (SG90) — Swings OUTWARD from 0 deg (Closed) to +90 deg (Open)
        static constexpr float kServoS1MinAngleDeg = 0.0f;        // [REQUIRES PHYSICAL CALIBRATION] Closed / holding
        static constexpr float kServoS1MaxAngleDeg = 90.0f;       // [REQUIRES PHYSICAL CALIBRATION] Fully open outward
        static constexpr uint16_t kServoS1MinPulseUs = 500u;      // [REQUIRES PHYSICAL CALIBRATION] Provisional SG90 0 deg
        static constexpr uint16_t kServoS1MaxPulseUs = 1500u;     // [REQUIRES PHYSICAL CALIBRATION] Provisional SG90 +90 deg
        static constexpr bool kServoS1InvertedMount = false;      // [REQUIRES PHYSICAL CALIBRATION] Verify horn orientation

        // Servo S2 (MG996R) — Three-way guide relative to center W2 (0 deg mechanical = ~90 deg servo)
        // Mechanical angles: -35 deg (W1 Mentah), 0 deg (W2 Setengah Matang), +35 deg (W3 Matang).
        static constexpr float kServoS2MinMechAngleDeg = -38.0f;  // [REQUIRES PHYSICAL CALIBRATION] Hard stop guard
        static constexpr float kServoS2MaxMechAngleDeg = 38.0f;   // [REQUIRES PHYSICAL CALIBRATION] Hard stop guard
        static constexpr float kServoS2CenterOffsetDeg = 90.0f;   // [REQUIRES PHYSICAL CALIBRATION] Servo neutral = 90 deg
        static constexpr uint16_t kServoS2MinPulseUs = 500u;      // [REQUIRES PHYSICAL CALIBRATION] Full range clamp
        static constexpr uint16_t kServoS2MaxPulseUs = 2500u;     // [REQUIRES PHYSICAL CALIBRATION] Full range clamp
        static constexpr bool kServoS2InvertedMount = false;      // [REQUIRES PHYSICAL CALIBRATION] Verify horn orientation

        // Provisional target mechanical angles (MUST be verified/tuned on physical chute!)
        static constexpr float kServoS2ProvisionalW1Deg = -35.0f; // [REQUIRES PHYSICAL CALIBRATION] W1 Mentah (Left)
        static constexpr float kServoS2ProvisionalW2Deg = 0.0f;   // [REQUIRES PHYSICAL CALIBRATION] W2 Setengah Matang (Center)
        static constexpr float kServoS2ProvisionalW3Deg = 35.0f;  // [REQUIRES PHYSICAL CALIBRATION] W3 Matang (Right)
    };
}  // namespace orange_sorter::config
