#pragma once

#include <array>

#include "config/SystemConfig.hpp"
#include "hardware/SizeSensor.hpp"

namespace orange_sorter::hardware::detail {
    inline constexpr uint32_t kTriggerLowUs = 2u;

    using DistancesMm = std::array<float, config::SystemConfig::kSizeSampleCount>;

    void triggerPing();
    SizeSensorError distanceFromEcho(unsigned long widthUs, float& outMm);
    SizeSensorError estimateSize(
        DistancesMm& distances, 
        const calibration::SizeCalibration& profile,
        uint32_t capturedAtMs, models::SizeReading& out
    );
}  // namespace orange_sorter::hardware::detail
