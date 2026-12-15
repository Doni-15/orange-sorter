#pragma once

#include "../hardware/ColorSensor.hpp"

namespace orange_sorter::calibration {
    struct ColorReference {
        models::ColorReading reading{};
        uint8_t atime = 0;
        uint8_t gainX = 0;
    };

    struct CalibratedColor {
        float red = 0.0f;
        float green = 0.0f;
        float blue = 0.0f;
        float clear = 0.0f;
        bool valid = false;
        uint32_t capturedAtMs = 0;
    };

    // Apply exposure-matched optical references to raw or averaged count data.
    // Outputs are unitless, independent of any classifier preprocessing.
    hardware::ColorSensorError calibrateColor(
        const models::ColorReading& input,
        const ColorReference& black,
        const ColorReference& white,
        CalibratedColor& out
    );
}  // namespace orange_sorter::calibration
