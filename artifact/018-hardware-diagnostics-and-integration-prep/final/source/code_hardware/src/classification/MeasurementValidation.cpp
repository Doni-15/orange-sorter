#include "detail/MeasurementValidation.hpp"

#include <cmath>
#include <cstring>
#include <limits>

namespace orange_sorter::classification::detail {
    bool sameProvenance(models::MeasurementProvenance left, models::MeasurementProvenance right) {
        return left.profileId == right.profileId && left.origin == right.origin;
    }

    bool validCalibration(const ClassifierCalibration& profile) {
        #if defined(ORANGE_SORTER_NATIVE_CLASSIFICATION_TEST)
            calibration::CalibratedColor probe{};

            return profile.provenance.profileId != 0 
                && profile.provenance.origin == models::CalibrationOrigin::Synthetic 
                && calibration::isValidSizeCalibration(profile.chamber) 
                && calibration::calibrateColor(profile.black.reading, profile.black, profile.white, probe) 
                    == hardware::ColorSensorError::Ok
            ;
        #else
            // Stage 8B owns the physical profile activation contract.
            (void)profile;
            return false;
        #endif
    }

    bool validSyntheticVersion(const char* version) {
        constexpr char kPrefix[] = "SYNTHETIC_";
        constexpr auto kPrefixLength = sizeof(kPrefix) - 1;

        return version 
            && std::strncmp(version, kPrefix, kPrefixLength) == 0 
            && version[kPrefixLength] != '\0'
        ;
    }

    bool validateMeasurement(
        const models::FruitMeasurement& measurement,
        const ClassifierCalibration& profile, calibration::CalibratedColor& color
    ) {
        color = {};
        const uint32_t captureGapMs = measurement.size.capturedAtMs - measurement.color.capturedAtMs;

        if (!measurement.complete 
            || !measurement.color.valid 
            || !measurement.size.valid 
            || measurement.sequenceId == 0 
            || !sameProvenance(measurement.provenance, profile.provenance) 
            || captureGapMs > std::numeric_limits<int32_t>::max() 
            || !std::isfinite(measurement.size.estimatedDiameterMm) 
            || measurement.size.estimatedDiameterMm <= 0
        ){
            return false;
        }

        float expectedDiameterMm = 0;
        if (!calibration::estimateEc01DiameterMm(
                measurement.size.rawDistanceMm, profile.chamber, expectedDiameterMm
            ) 
            || measurement.size.estimatedDiameterMm != expectedDiameterMm
        ){
            return false;
        }

        return calibration::calibrateColor(
            measurement.color, profile.black, profile.white, color
        ) == hardware::ColorSensorError::Ok;
    }

    bool validSizeBands(const SizeBands& bands, const calibration::SizeCalibration& chamber) {
        float chamberMinDiameterMm = 0;
        float chamberMaxDiameterMm = 0;

        return bands.minDiameterMm > 0 
            && bands.minDiameterMm < bands.smallLimitMm 
            && bands.smallLimitMm < bands.largeLimitMm 
            && bands.largeLimitMm < bands.maxDiameterMm 
            && std::isfinite(bands.maxDiameterMm) 
            && calibration::estimateEc01DiameterMm(chamber.dMaxMm, chamber, chamberMinDiameterMm) 
            && calibration::estimateEc01DiameterMm(chamber.dMinMm, chamber, chamberMaxDiameterMm) 
            && bands.minDiameterMm >= chamberMinDiameterMm && bands.maxDiameterMm <= chamberMaxDiameterMm
        ;
    }

    models::SizeCategory classifySize(float diameterMm, const SizeBands& bands) {
        using models::SizeCategory;
        if (!(diameterMm >= bands.minDiameterMm && diameterMm <= bands.maxDiameterMm)) {
            return SizeCategory::Unknown;
        }

        if (diameterMm < bands.smallLimitMm) {
            return SizeCategory::Kecil;
        }

        if (diameterMm <= bands.largeLimitMm) {
            return SizeCategory::Sedang;
        }

        return SizeCategory::Besar;
    }
}  // namespace orange_sorter::classification::detail
