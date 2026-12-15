#pragma once

#include <cstdint>

namespace orange_sorter::models {
    /**
     * @brief Raw 16-bit RGBC measurement captured from the TCS34725 sensor.
     *
     * Data container ONLY — contains no calibration, normalization, or classification logic.
     */
    struct ColorReading {
        uint16_t red = 0u;
        uint16_t green = 0u;
        uint16_t blue = 0u;
        uint16_t clear = 0u;
        bool valid = false;
        uint32_t capturedAtMs = 0u;  // Monotonic uptime (ms) when reading was taken
    };
}  // namespace orange_sorter::models
