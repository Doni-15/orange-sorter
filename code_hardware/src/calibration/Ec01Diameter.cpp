#include "calibration/Ec01Diameter.hpp"

#include <cmath>
#include <limits>

#include "config/HardwareConfig.hpp"

namespace orange_sorter::calibration {
    bool isRatedDistanceMm(float distanceMm) {
        return distanceMm >= config::HardwareConfig::kHcSr04DeadZoneMm 
            && distanceMm <= config::HardwareConfig::kHcSr04RatedMaxDistanceMm
        ;
    }

    bool isValidSizeCalibration(const SizeCalibration& profile) {
        return std::isfinite(profile.d0Mm) 
            && profile.alphaDeg >= 0.0f 
            && profile.alphaDeg < 90.0f 
            && isRatedDistanceMm(profile.dMinMm) 
            && isRatedDistanceMm(profile.dMaxMm) 
            && profile.dMinMm < profile.dMaxMm 
            && profile.dMaxMm < profile.d0Mm
        ;
    }

    bool estimateEc01DiameterMm(float distanceMm, const SizeCalibration& profile, float& outDiameterMm) {
        outDiameterMm = 0.0f;
        if (!isValidSizeCalibration(profile) ||
            !(distanceMm >= profile.dMinMm && distanceMm <= profile.dMaxMm)) {
            return false;
        }

        constexpr double kDegreesToRadians = 0.017453292519943295;
        const double d0 = profile.d0Mm;
        const double d = distanceMm;
        const double cosine = std::cos(profile.alphaDeg * kDegreesToRadians);
        const double denominator = d + d0 * cosine;

        if (!std::isfinite(denominator) || denominator <= 0.0) {
            return false;
        }

        // Factoring the difference of squares avoids cancellation near d0.
        const double diameter = (d0 - d) * (d0 + d) / denominator;
        if (!std::isfinite(diameter) || diameter <= 0.0 || diameter > std::numeric_limits<float>::max()) {
            return false;
        }

        const float narrowedMm = static_cast<float>(diameter);
        if (narrowedMm <= 0.0f) {
            return false;
        }

        outDiameterMm = narrowedMm;
        return true;
    }
}  // namespace orange_sorter::calibration
