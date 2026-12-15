#pragma once

#include <cstdint>

namespace orange_sorter::config {
    /**
     * @brief Single Source of Truth for all ESP32 DOIT DevKit V1 (30-pin) GPIO mappings.
     *
     * Alignment:
     * - Official Assignment (FASILKOMTI USU), Modul 14 Slide 19, and Figma REV D-S v1.2 (EC-01).
     * - Boot-strapping audit:
     *   - GPIO 0, 2, 12, 15 are UNUSED (avoided).
     *   - SPI Flash pins GPIO 6..11 are UNUSED (avoided).
     *   - Input-only pins GPIO 34, 35, 36, 39 are UNUSED as outputs.
     *   - GPIO 5 (kUltrasonicTrig) is a boot-strapping pin (controls SDIO slave timing,
     *     internally pulled HIGH on reset). Driving the high-Z CMOS HC-SR04 TRIG input does
     *     not affect ESP32 boot, though one harmless brief boot pulse may occur before setup().
     *     Startup pin behavior MUST be verified on physical hardware.
     *     Fallback alternative (ONLY if physical tests show an issue on GPIO 5): GPIO 25.
     *   - Optional hatch interlock switch (GPIO 27 from older Revision D) is intentionally
     *     EXCLUDED from the production baseline.
     */
    struct Pins {
        // Shared I2C Bus (3.3 V logic) — TCS34725 (0x29) & OLED SSD1306 (0x3C)
        static constexpr uint8_t kI2cSda = 21;            // [VERIFIED] Default ESP32 SDA
        static constexpr uint8_t kI2cScl = 22;            // [VERIFIED] Default ESP32 SCL

        // HC-SR04 Ultrasonic Distance Sensor
        // TRIG: 3.3 V output -> 5 V TTL input OK (3.3 V > 2.0 V V_IH)
        // ECHO: route the 5 V output through the locked divider in PROJECT_BASELINE.md.
        static constexpr uint8_t kUltrasonicTrig = 5;     // [VERIFIED] Strapping pin — verify startup on physical HW
        static constexpr uint8_t kUltrasonicEcho = 18;    // [VERIFIED] Requires the approved ECHO divider

        // Servo Actuators (3.3 V 50 Hz PWM signal; power strictly from isolated External 5 V Rail B)
        static constexpr uint8_t kServoGateS1Pwm = 23;    // [VERIFIED] S1: SG90 Main Release Gate
        static constexpr uint8_t kServoGuideS2Pwm = 19;   // [VERIFIED] S2: MG996R Three-Way Sorting Guide
    };
}  // namespace orange_sorter::config
