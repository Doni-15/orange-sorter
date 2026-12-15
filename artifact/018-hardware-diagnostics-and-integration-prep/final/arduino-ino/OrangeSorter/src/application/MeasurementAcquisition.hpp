#pragma once

#include <cstdint>
#include <optional>

#include "../calibration/ColorCalibration.hpp"
#include "../calibration/Ec01Diameter.hpp"
#include "../hardware/SizeSensor.hpp"
#include "../models/FruitMeasurement.hpp"

namespace orange_sorter::application {
    struct AcquisitionInputs {
        void* context = nullptr;
        hardware::ColorSensorError (*readAveraged)(void*, uint8_t, models::ColorReading&) = nullptr;
        hardware::SizeSensorError (*readSize)(void*, const calibration::SizeCalibration&, models::SizeReading&) = nullptr;
        uint32_t (*uptimeMs)(void*) = nullptr;
    };

    struct AcquisitionProfile {
        uint32_t profileId = 0;
        models::CalibrationOrigin origin = models::CalibrationOrigin::Unspecified;
        calibration::ColorReference black{};
        calibration::ColorReference white{};
        calibration::SizeCalibration size{};
    };

    enum class AcquisitionError : uint8_t {
        InvalidBinding = 0,
        ProfileNotAllowed,
        InvalidProfile,
        ColorReadFailed,
        InvalidColor,
        ColorCalibrationFailed,
        SizeReadFailed,
        InvalidSize,
        TimestampMismatch,
        DeadlineExceeded,
        Ok,
        Cancelled,
        TimingViolation,
        InterlockLost,
    };

    struct AcquisitionResult {
        models::FruitMeasurement measurement{};
        calibration::CalibratedColor calibratedColor{};
        AcquisitionError error = AcquisitionError::InvalidBinding;
        std::optional<hardware::ColorSensorError> colorStatus{};
        std::optional<hardware::ColorSensorError> calibrationStatus{};
        std::optional<hardware::SizeSensorError> sizeStatus{};
        std::optional<uint32_t> startedAtMs{};
        std::optional<uint32_t> finishedAtMs{};
    };

    // Use sequentially with one owner. Borrowed context must outlive this instance.
    // Callbacks block synchronously and share an uptime epoch with the sensor outputs.
    class MeasurementAcquisition {
        public:
            explicit MeasurementAcquisition(AcquisitionInputs inputs, uint32_t firstSequenceId = 1);
            MeasurementAcquisition(const MeasurementAcquisition&) = delete;
            MeasurementAcquisition& operator=(const MeasurementAcquisition&) = delete;

            // Local synthetic acquisition only. The profile is copied at entry. An
            // expired attempt never publishes, even if a sensor callback finishes later.
            AcquisitionResult acquire(const AcquisitionProfile& profile);

        private:
            AcquisitionInputs inputs_;
            uint32_t nextSequenceId_;
    };
}  // namespace orange_sorter::application
