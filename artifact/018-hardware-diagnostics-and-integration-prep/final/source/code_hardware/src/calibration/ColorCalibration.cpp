#include <array>
#include "calibration/ColorCalibration.hpp"
#include "config/HardwareConfig.hpp"

namespace orange_sorter::calibration {
    namespace {
        using config::HardwareConfig;
        using hardware::ColorSensorError;
        using models::ColorReading;

        constexpr std::array<uint16_t ColorReading::*, 4> kCountFields{
            &ColorReading::red, &ColorReading::green, &ColorReading::blue, &ColorReading::clear,
        };

        constexpr std::array<float CalibratedColor::*, 4> kCalibratedFields{
            &CalibratedColor::red, &CalibratedColor::green, &CalibratedColor::blue, &CalibratedColor::clear,
        };

        bool matchesActiveExposure(const ColorReference& reference) {
            return reference.reading.valid 
                && reference.atime == HardwareConfig::kTcs34725NominalAtime 
                && reference.gainX == HardwareConfig::kTcs34725NominalGainX
            ;
        }

    }  // namespace

    ColorSensorError calibrateColor(
        const ColorReading& input, 
        const ColorReference& black,
        const ColorReference& white, 
        CalibratedColor& out
    ){
        out = {};
        if (!matchesActiveExposure(black) || !matchesActiveExposure(white)) {
            return ColorSensorError::InvalidCalibration;
        }

        constexpr auto limit = HardwareConfig::tcsDigitalClippingLimit(HardwareConfig::kTcs34725NominalAtime);
        for (const auto count : kCountFields) {
            if (white.reading.*count >= limit || white.reading.*count <= black.reading.*count) {
                return ColorSensorError::InvalidCalibration;
            }
        }

        if (!input.valid) {
            return ColorSensorError::ReadFailed;
        }

        for (const auto count : kCountFields) {
            if (input.*count >= limit) {
                return ColorSensorError::Saturated;
            }
        }

        CalibratedColor result{};
        for (std::size_t i = 0; i < kCountFields.size(); ++i) {
            const int32_t low = black.reading.*kCountFields[i];
            const int32_t high = white.reading.*kCountFields[i];
            const int32_t value = input.*kCountFields[i];

            if (value < low || value > high) {
                return ColorSensorError::ReadFailed;
            }

            result.*kCalibratedFields[i] = static_cast<float>(value - low) / static_cast<float>(high - low);
        }

        result.capturedAtMs = input.capturedAtMs;
        result.valid = true;
        out = result;
        return ColorSensorError::Ok;
    }
}  // namespace orange_sorter::calibration
