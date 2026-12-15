# Stage 6 — Source lengkap untuk review

12 Desember 2026 WIB · **READY FOR REVIEW / PARTIAL**. Salinan berikut cocok dengan source aktif saat verifikasi dan menjadi referensi review. Pengembangan selanjutnya dilakukan pada direktori pemilik. [Suite native](../../code_hardware/test/native/test_measurement_acquisition/) · [Laporan](003-implementation-report.md)

## `include/application/MeasurementAcquisition.hpp`

[Source aktif](../../code_hardware/include/application/MeasurementAcquisition.hpp) · SHA-256 `4d42397417c044f68b3831287609cece2203abfbfa0f25dc78531b780f7711f4`

```cpp
#pragma once

#include <cstdint>
#include <optional>

#include "calibration/ColorCalibration.hpp"
#include "calibration/Ec01Diameter.hpp"
#include "hardware/SizeSensor.hpp"
#include "models/FruitMeasurement.hpp"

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
```

## `src/application/MeasurementAcquisition.cpp`

[Source aktif](../../code_hardware/src/application/MeasurementAcquisition.cpp) · SHA-256 `ec82e9f4baa79d748edcdcf0604ba2ccd261bc00c060be7dfa58c4911c332b69`

```cpp
#include "application/MeasurementAcquisition.hpp"

#include <limits>

#include "config/SystemConfig.hpp"

namespace orange_sorter::application {
namespace {

using config::SystemConfig;
using hardware::ColorSensorError;
using hardware::SizeSensorError;
using models::CalibrationOrigin;

constexpr uint32_t kUsPerMs = 1000;
static_assert(SystemConfig::kColorBatchBudgetUs % kUsPerMs == 0);
static_assert(SystemConfig::kSizeBatchBudgetUs % kUsPerMs == 0);
constexpr uint32_t kColorBudgetMs = SystemConfig::kColorBatchBudgetUs / kUsPerMs;
constexpr uint32_t kSizeBudgetMs = SystemConfig::kSizeBatchBudgetUs / kUsPerMs;
constexpr uint32_t kPublicationDeadlineMs = kColorBudgetMs + kSizeBudgetMs;
static_assert(kPublicationDeadlineMs == 2500, "Review the approved Stage 6 publication deadline");

class AttemptTiming {
public:
    explicit AttemptTiming(const AcquisitionInputs& inputs)
        : inputs_(inputs), startedAtMs_(inputs_.uptimeMs(inputs_.context)), latestAtMs_(startedAtMs_) {}

    AcquisitionError observe() {
        const uint32_t previousOffsetMs = elapsedMs();
        latestAtMs_ = inputs_.uptimeMs(inputs_.context);
        if (elapsedMs() >= kPublicationDeadlineMs) {
            fault_ = AcquisitionError::DeadlineExceeded;
        } else if (fault_ == AcquisitionError::Ok && elapsedMs() < previousOffsetMs) {
            fault_ = AcquisitionError::TimestampMismatch;
        }
        return fault_;
    }

    AcquisitionError admit(uint32_t phaseBudgetMs) {
        if (observe() == AcquisitionError::Ok && elapsedMs() > kPublicationDeadlineMs - phaseBudgetMs) {
            fault_ = AcquisitionError::DeadlineExceeded;
        }
        return fault_;
    }

    uint32_t startedAtMs() const { return startedAtMs_; }
    uint32_t latestAtMs() const { return latestAtMs_; }

    bool containsCapture(uint32_t callStartedAtMs, uint32_t capturedAtMs) const {
        const uint32_t captureOffsetMs = capturedAtMs - startedAtMs_;
        return captureOffsetMs >= callStartedAtMs - startedAtMs_ && captureOffsetMs <= elapsedMs();
    }

private:
    uint32_t elapsedMs() const { return latestAtMs_ - startedAtMs_; }

    const AcquisitionInputs& inputs_;
    const uint32_t startedAtMs_;
    uint32_t latestAtMs_;
    AcquisitionError fault_ = AcquisitionError::Ok;
};

AcquisitionError readSnapshot(const AcquisitionInputs& inputs, const AcquisitionProfile& profile,
                              AttemptTiming& timing, AcquisitionResult& diagnostic,
                              models::FruitMeasurement& candidate, calibration::CalibratedColor& corrected) {
    if (profile.origin != CalibrationOrigin::Synthetic) {
        return AcquisitionError::ProfileNotAllowed;
    }
    if (profile.profileId == 0 || !calibration::isValidSizeCalibration(profile.size)) {
        return AcquisitionError::InvalidProfile;
    }

    const auto colorAdmission = timing.admit(kColorBudgetMs);
    if (colorAdmission != AcquisitionError::Ok) {
        return colorAdmission;
    }
    const uint32_t colorStartedAtMs = timing.latestAtMs();
    models::ColorReading color{};
    diagnostic.colorStatus = inputs.readAveraged(inputs.context, SystemConfig::kColorSampleCount, color);
    const auto colorTiming = timing.observe();
    if (colorTiming != AcquisitionError::Ok) {
        return colorTiming;
    }
    if (diagnostic.colorStatus != ColorSensorError::Ok) {
        return AcquisitionError::ColorReadFailed;
    }
    if (!color.valid) {
        return AcquisitionError::InvalidColor;
    }
    if (!timing.containsCapture(colorStartedAtMs, color.capturedAtMs)) {
        return AcquisitionError::TimestampMismatch;
    }
    diagnostic.calibrationStatus = calibration::calibrateColor(color, profile.black, profile.white, corrected);
    switch (*diagnostic.calibrationStatus) {
        case ColorSensorError::InvalidCalibration: return AcquisitionError::InvalidProfile;
        case ColorSensorError::Saturated: return AcquisitionError::InvalidColor;
        case ColorSensorError::Ok: break;
        default: return AcquisitionError::ColorCalibrationFailed;
    }
    if (!corrected.valid) {
        return AcquisitionError::ColorCalibrationFailed;
    }
    candidate.color = color;

    const auto sizeAdmission = timing.admit(kSizeBudgetMs);
    if (sizeAdmission != AcquisitionError::Ok) {
        return sizeAdmission;
    }
    const uint32_t sizeStartedAtMs = timing.latestAtMs();
    models::SizeReading size{};
    diagnostic.sizeStatus = inputs.readSize(inputs.context, profile.size, size);
    const auto sizeTiming = timing.observe();
    if (sizeTiming != AcquisitionError::Ok) {
        return sizeTiming;
    }
    if (diagnostic.sizeStatus != SizeSensorError::Ok) {
        return AcquisitionError::SizeReadFailed;
    }
    if (!size.valid) {
        return AcquisitionError::InvalidSize;
    }
    if (!timing.containsCapture(sizeStartedAtMs, size.capturedAtMs)) {
        return AcquisitionError::TimestampMismatch;
    }
    // Compare with the same float output contract used by the size driver.
    // The helper owns the domain and finite/positive diameter checks.
    float expectedDiameterMm = 0.0f;
    if (!calibration::estimateEc01DiameterMm(size.rawDistanceMm, profile.size, expectedDiameterMm) ||
        size.estimatedDiameterMm != expectedDiameterMm) {
        return AcquisitionError::InvalidSize;
    }
    candidate.size = size;
    return AcquisitionError::Ok;
}
}  // namespace

MeasurementAcquisition::MeasurementAcquisition(AcquisitionInputs inputs, uint32_t firstSequenceId)
    : inputs_(inputs), nextSequenceId_(firstSequenceId == 0 ? 1 : firstSequenceId) {}

AcquisitionResult MeasurementAcquisition::acquire(const AcquisitionProfile& profile) {
    AcquisitionResult result{};
    result.measurement.sequenceId = nextSequenceId_;
    nextSequenceId_ = nextSequenceId_ == std::numeric_limits<uint32_t>::max() ? 1 : nextSequenceId_ + 1;
    if (!inputs_.context || !inputs_.readAveraged || !inputs_.readSize || !inputs_.uptimeMs) {
        return result;
    }

    AttemptTiming timing(inputs_);
    result.startedAtMs = timing.startedAtMs();
    const AcquisitionProfile attemptProfile = profile;
    models::FruitMeasurement candidate{};
    calibration::CalibratedColor corrected{};
    result.error = readSnapshot(inputs_, attemptProfile, timing, result, candidate, corrected);
    const auto finalTiming = timing.observe();
    result.finishedAtMs = timing.latestAtMs();
    if (finalTiming != AcquisitionError::Ok) {
        result.error = finalTiming;
        return result;
    }

    // A phase stages its reading only once all of its checks have passed.
    if (candidate.color.valid && candidate.size.valid) {
        candidate.sequenceId = result.measurement.sequenceId;
        candidate.provenance = {attemptProfile.profileId, attemptProfile.origin};
        candidate.complete = true;
        result.measurement = candidate;
        result.calibratedColor = corrected;
    }
    return result;
}

}  // namespace orange_sorter::application
```

## `include/models/FruitMeasurement.hpp`

[Source aktif](../../code_hardware/include/models/FruitMeasurement.hpp) · SHA-256 `48e0298cb3506a9346c4af05a5e2c2a1213786504c0559abc49f16ba0f2a682b`

```cpp
#pragma once

#include <cstdint>

#include "models/ColorReading.hpp"
#include "models/SizeReading.hpp"

namespace orange_sorter::models {

enum class CalibrationOrigin : uint8_t {
    Unspecified = 0,
    Synthetic,
    Provisional,
    Physical,
};

struct MeasurementProvenance {
    uint32_t profileId = 0u;
    CalibrationOrigin origin = CalibrationOrigin::Unspecified;
};

/**
 * @brief Combined sensor snapshot from one acquisition attempt.
 *
 * Sequence is attempt-local to the acquisition session. It does not establish
 * that the sensors observed the same physical object.
 */
struct FruitMeasurement {
    uint32_t sequenceId = 0u;
    ColorReading color{};
    SizeReading size{};
    bool complete = false;  // Validated for the declared provenance, not a physical authorization.
    MeasurementProvenance provenance{};
};

}  // namespace orange_sorter::models
```
