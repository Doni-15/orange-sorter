#pragma once

#include <limits>
#include "application/MeasurementAcquisition.hpp"

namespace orange_sorter::application::detail {
    inline uint32_t takeId(uint32_t& next) {
        const uint32_t id = next;
        next = id == std::numeric_limits<uint32_t>::max() ? 1 : id + 1;
        return id;
    }

    inline AcquisitionError validateProfile(
        const AcquisitionProfile& profile,
        models::CalibrationOrigin allowedOrigin = models::CalibrationOrigin::Synthetic
    ) {
        using models::CalibrationOrigin;
        if ((allowedOrigin != CalibrationOrigin::Synthetic && allowedOrigin != CalibrationOrigin::Physical) ||
            profile.origin != allowedOrigin) {
            return AcquisitionError::ProfileNotAllowed;
        }
        if (profile.profileId == 0 || !calibration::isValidSizeCalibration(profile.size)) {
            return AcquisitionError::InvalidProfile;
        }
        if (allowedOrigin == CalibrationOrigin::Physical) {
            calibration::CalibratedColor verifiedWhite{};
            if (calibration::calibrateColor(profile.white.reading, profile.black, profile.white, verifiedWhite) !=
                hardware::ColorSensorError::Ok) {
                return AcquisitionError::InvalidProfile;
            }
        }
        return AcquisitionError::Ok;
    }

    inline bool containsCapture(uint32_t startMs, uint32_t endMs, uint32_t captureMs) {
        return captureMs - startMs <= endMs - startMs;
    }

    inline AcquisitionError validateColor(
        hardware::ColorSensorError status, 
        const models::ColorReading& color,
        bool current, const AcquisitionProfile& profile, 
        AcquisitionResult& result,
        calibration::CalibratedColor& corrected
    ){
        using hardware::ColorSensorError;
        if (status != ColorSensorError::Ok) {
            return AcquisitionError::ColorReadFailed;
        }

        if (!color.valid) {
            return AcquisitionError::InvalidColor;
        }

        if (!current) {
            return AcquisitionError::TimestampMismatch;
        }

        result.calibrationStatus = calibration::calibrateColor(color, profile.black, profile.white, corrected);

        switch (*result.calibrationStatus) {
            case ColorSensorError::InvalidCalibration: return AcquisitionError::InvalidProfile;
            case ColorSensorError::Saturated: return AcquisitionError::InvalidColor;
            case ColorSensorError::Ok: break;
            default: return AcquisitionError::ColorCalibrationFailed;
        }

        return corrected.valid 
            ? AcquisitionError::Ok 
            : AcquisitionError::ColorCalibrationFailed
        ;
    }

    inline AcquisitionError validateSize(
        hardware::SizeSensorError status, 
        const models::SizeReading& size,
        bool current, 
        const AcquisitionProfile& profile
    ){
        if (status != hardware::SizeSensorError::Ok) {
            return AcquisitionError::SizeReadFailed;
        }

        if (!size.valid) {
            return AcquisitionError::InvalidSize;
        }

        if (!current) {
            return AcquisitionError::TimestampMismatch;
        }

        float expectedDiameterMm = 0.0f;
        return calibration::estimateEc01DiameterMm(
            size.rawDistanceMm, profile.size, expectedDiameterMm
        ) 
        && size.estimatedDiameterMm == expectedDiameterMm 
            ? AcquisitionError::Ok 
            : AcquisitionError::InvalidSize
        ;
    }

    inline void publish(
        AcquisitionResult& result, 
        models::FruitMeasurement candidate,
        const calibration::CalibratedColor& corrected, 
        const AcquisitionProfile& profile
    ){
        if (
            result.error == AcquisitionError::Ok 
            && candidate.color.valid 
            && candidate.size.valid 
            && corrected.valid
        ){
            candidate.sequenceId = result.measurement.sequenceId;
            candidate.provenance = {profile.profileId, profile.origin};
            candidate.complete = true;
            result.measurement = candidate;
            result.calibratedColor = corrected;
        }
    }
}  // namespace orange_sorter::application::detail
