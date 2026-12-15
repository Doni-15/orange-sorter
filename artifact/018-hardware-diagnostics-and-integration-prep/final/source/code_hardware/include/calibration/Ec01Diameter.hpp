#pragma once

namespace orange_sorter::calibration {
    struct SizeCalibration {
        float d0Mm = 0.0f;
        float alphaDeg = 0.0f;
        float dMinMm = 0.0f;
        float dMaxMm = 0.0f;
    };

    // Rated transducer range, independent of the calibrated chamber window.
    bool isRatedDistanceMm(float distanceMm);
    bool isValidSizeCalibration(const SizeCalibration& profile);
    bool estimateEc01DiameterMm(float distanceMm, const SizeCalibration& profile, float& outDiameterMm);
}  // namespace orange_sorter::calibration
