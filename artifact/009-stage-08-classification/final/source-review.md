# Stage 8A — Source lengkap untuk review

> Snapshot historis. Status penerimaan lokal ada di [README final](README.md).

Snapshot tinjauan, 13 Desember 2026 WIB. Source aktif tetap di path yang ditautkan. [Manifest SHA-256](source.sha256)

## Classifier.hpp

[Source aktif](../../../code_hardware/include/classification/Classifier.hpp)

```cpp
#pragma once

#include <cstdint>

#include "models/ClassificationResult.hpp"
#include "models/FruitMeasurement.hpp"

namespace orange_sorter::classification {

enum class ClassifierError : uint8_t {
    Ok = 0,
    ModelNotReady,
    InvalidInput,
    OutOfDomain
};

/**
 * @brief Provisional feature vector contract for Random Forest integration.
 *
 * IMPORTANT — STATUS: [PROVISIONAL — AWAITING AI TEAM CONFIRMATION]
 * Do NOT lock feature ordering, normalization formula, or inclusion of diameterCm
 * based solely on Figma drawings. Confirm the exact preprocessing & feature order
 * with the AI sub-team before implementing Phase 8.
 */
struct ProvisionalFeatureVector {
    float rNormalized = 0.0f;  // [PROVISIONAL] Exact normalization TBD with AI team
    float gNormalized = 0.0f;  // [PROVISIONAL] Exact normalization TBD with AI team
    float bNormalized = 0.0f;  // [PROVISIONAL] Exact normalization TBD with AI team
    float diameterCm = 0.0f;   // [PROVISIONAL] Confirm whether RF uses diameter as feature #4
    bool valid = false;
};

/**
 * @brief Pluggable classification interface supporting BOTH required academic methods:
 *
 * 1. Mandatory Calibrated Threshold Baseline (Soal Tahap 1 & 2, Modul 14):
 *    Rule-based RGB threshold classifier derived from >= 9 calibrated sample oranges.
 * 2. Random Forest Classifier (AI sub-team C/C++ generated model via micromlgen/emlearn):
 *    Trained offline in Python/Colab on real dataset; inference runs 100% locally on ESP32.
 *
 * Contract Rules:
 * - MaturityCategory and SizeCategory MUST remain independent.
 * - Invalid inputs or unready models MUST yield MaturityCategory::Unknown (-1) and
 *   TargetBin::None (-1) — NEVER silently coerced to Mentah (0).
 * - Do NOT invent confidence scores unless the exported model explicitly supplies them.
 *
 * Stage 8 publishes independent category labels. Stage 9 owns bin and business grade.
 */
class IClassifier {
public:
    virtual ~IClassifier() = default;

    // True only when the configuration and its backend are usable in the current build.
    virtual bool isReady() const = 0;

    // Stable revision identifier, or UNINITIALIZED while unavailable.
    virtual const char* modelVersion() const = 0;

    // The caller verifies freshness and session identity before calling this interface.
    // Ok and valid describe two labels; targetBin stays None and businessGrade
    // stays Unknown. The result gives no actuator authorization.
    // Any error clears the result to its defaults.
    virtual ClassifierError classify(const models::FruitMeasurement& measurement,
                                     models::ClassificationResult& outResult) const = 0;
};

}  // namespace orange_sorter::classification
```

## ClassifierConfig.hpp

[Source aktif](../../../code_hardware/include/classification/ClassifierConfig.hpp)

```cpp
#pragma once

#include "calibration/ColorCalibration.hpp"
#include "calibration/Ec01Diameter.hpp"
#include "models/FruitMeasurement.hpp"

#if defined(ORANGE_SORTER_NATIVE_CLASSIFICATION_TEST) && (defined(ARDUINO) || defined(ESP_PLATFORM))
#error "Stage 8A synthetic classifier binding is native-only"
#endif

namespace orange_sorter::classification {

struct ClassifierCalibration {
    models::MeasurementProvenance provenance{};
    calibration::ColorReference black{};
    calibration::ColorReference white{};
    calibration::SizeCalibration chamber{};
};

struct SizeBands {
    float minDiameterMm = 0.0f;
    float smallLimitMm = 0.0f;
    float largeLimitMm = 0.0f;
    float maxDiameterMm = 0.0f;
};

}  // namespace orange_sorter::classification
```

## ClassificationAdmission.hpp

[Source aktif](../../../code_hardware/include/application/ClassificationAdmission.hpp)

```cpp
#pragma once

#include "application/MeasurementAcquisition.hpp"
#include "classification/Classifier.hpp"

namespace orange_sorter::application {

// The caller supplies the current attempt ID and uptime from the same
// acquisition session. Stage 6 owns its publication deadline.
classification::ClassifierError classifyCurrentAttempt(
    const AcquisitionResult& attempt, uint32_t currentSequenceId, uint32_t nowMs, uint32_t maxAgeMs,
    const classification::IClassifier& classifier, models::ClassificationResult& outResult);

}  // namespace orange_sorter::application
```

## ClassificationAdmission.cpp

[Source aktif](../../../code_hardware/src/application/ClassificationAdmission.cpp)

```cpp
#include "application/ClassificationAdmission.hpp"

#include <cstring>
#include <limits>

namespace orange_sorter::application {
namespace {

using classification::ClassifierError;
using models::MaturityCategory;
using models::SizeCategory;
constexpr uint32_t kMaxComparableDurationMs = std::numeric_limits<int32_t>::max();

bool unitInterval(float value) {
    return value >= 0 && value <= 1;
}

bool admissionAllows(const AcquisitionResult& attempt, uint32_t currentSequenceId,
                     uint32_t nowMs, uint32_t maxAgeMs) {
    const auto& measurement = attempt.measurement;
    if (attempt.error != AcquisitionError::Ok || currentSequenceId == 0 ||
        measurement.sequenceId != currentSequenceId || !measurement.complete ||
        !measurement.color.valid || !measurement.size.valid ||
        attempt.colorStatus != hardware::ColorSensorError::Ok ||
        attempt.calibrationStatus != hardware::ColorSensorError::Ok ||
        attempt.sizeStatus != hardware::SizeSensorError::Ok ||
        !attempt.startedAtMs || !attempt.finishedAtMs ||
        maxAgeMs == 0 || maxAgeMs > kMaxComparableDurationMs) {
        return false;
    }

    const auto& color = attempt.calibratedColor;
    if (!color.valid || color.capturedAtMs != measurement.color.capturedAtMs ||
        !unitInterval(color.red) || !unitInterval(color.green) ||
        !unitInterval(color.blue) || !unitInterval(color.clear)) {
        return false;
    }

    const uint32_t durationMs = *attempt.finishedAtMs - *attempt.startedAtMs;
    const uint32_t colorOffsetMs = measurement.color.capturedAtMs - *attempt.startedAtMs;
    const uint32_t sizeOffsetMs = measurement.size.capturedAtMs - *attempt.startedAtMs;
    const uint32_t nowOffsetMs = nowMs - *attempt.startedAtMs;
    const uint32_t ageMs = nowMs - measurement.color.capturedAtMs;
    return nowOffsetMs <= kMaxComparableDurationMs && durationMs <= nowOffsetMs &&
           colorOffsetMs <= sizeOffsetMs && sizeOffsetMs <= durationMs && ageMs <= maxAgeMs;
}

bool labelsOnly(const models::ClassificationResult& result, const char* version) {
    return result.valid &&
           (result.maturity == MaturityCategory::Mentah || result.maturity == MaturityCategory::SetengahMatang ||
            result.maturity == MaturityCategory::Matang) &&
           (result.size == SizeCategory::Kecil || result.size == SizeCategory::Sedang || result.size == SizeCategory::Besar) &&
           result.targetBin == models::TargetBin::None && result.businessGrade == models::BusinessGrade::Unknown &&
           result.modelVersion && std::strcmp(result.modelVersion, version) == 0;
}

}  // namespace

classification::ClassifierError classifyCurrentAttempt(
    const AcquisitionResult& attempt, uint32_t currentSequenceId, uint32_t nowMs, uint32_t maxAgeMs,
    const classification::IClassifier& classifier, models::ClassificationResult& outResult) {
    outResult = {};
    if (!admissionAllows(attempt, currentSequenceId, nowMs, maxAgeMs)) {
        return ClassifierError::InvalidInput;
    }
    if (!classifier.isReady()) {
        return ClassifierError::ModelNotReady;
    }
    const char* version = classifier.modelVersion();
    if (!version || version[0] == '\0' || std::strcmp(version, outResult.modelVersion) == 0) {
        return ClassifierError::ModelNotReady;
    }
    models::ClassificationResult candidate{};
    const auto status = classifier.classify(attempt.measurement, candidate);
    if (status != ClassifierError::Ok) {
        return status;
    }
    if (!labelsOnly(candidate, version)) {
        return ClassifierError::InvalidInput;
    }
    outResult = candidate;
    return ClassifierError::Ok;
}

}  // namespace orange_sorter::application
```

## MeasurementValidation.hpp

[Source aktif](../../../code_hardware/src/classification/detail/MeasurementValidation.hpp)

```cpp
#pragma once

#include "classification/ClassifierConfig.hpp"
#include "models/ClassificationResult.hpp"

namespace orange_sorter::classification::detail {

bool sameProvenance(models::MeasurementProvenance left, models::MeasurementProvenance right);
bool validCalibration(const ClassifierCalibration& profile);
bool validSyntheticVersion(const char* version);
bool validateMeasurement(const models::FruitMeasurement& measurement,
                         const ClassifierCalibration& profile, calibration::CalibratedColor& color);
bool validSizeBands(const SizeBands& bands, const calibration::SizeCalibration& chamber);
models::SizeCategory classifySize(float diameterMm, const SizeBands& bands);

}  // namespace orange_sorter::classification::detail
```

## MeasurementValidation.cpp

[Source aktif](../../../code_hardware/src/classification/MeasurementValidation.cpp)

```cpp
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
    return profile.provenance.profileId != 0 &&
           profile.provenance.origin == models::CalibrationOrigin::Synthetic &&
           calibration::isValidSizeCalibration(profile.chamber) &&
           calibration::calibrateColor(profile.black.reading, profile.black, profile.white, probe) ==
               hardware::ColorSensorError::Ok;
#else
    // Stage 8B owns the physical profile activation contract.
    (void)profile;
    return false;
#endif
}

bool validSyntheticVersion(const char* version) {
    constexpr char kPrefix[] = "SYNTHETIC_";
    constexpr auto kPrefixLength = sizeof(kPrefix) - 1;
    return version && std::strncmp(version, kPrefix, kPrefixLength) == 0 &&
           version[kPrefixLength] != '\0';
}

bool validateMeasurement(const models::FruitMeasurement& measurement,
                         const ClassifierCalibration& profile, calibration::CalibratedColor& color) {
    color = {};
    const uint32_t captureGapMs = measurement.size.capturedAtMs - measurement.color.capturedAtMs;
    if (!measurement.complete || !measurement.color.valid || !measurement.size.valid ||
        measurement.sequenceId == 0 ||
        !sameProvenance(measurement.provenance, profile.provenance) ||
        captureGapMs > std::numeric_limits<int32_t>::max() ||
        !std::isfinite(measurement.size.estimatedDiameterMm) || measurement.size.estimatedDiameterMm <= 0) {
        return false;
    }

    float expectedDiameterMm = 0;
    if (!calibration::estimateEc01DiameterMm(measurement.size.rawDistanceMm, profile.chamber, expectedDiameterMm) ||
        measurement.size.estimatedDiameterMm != expectedDiameterMm) {
        return false;
    }
    return calibration::calibrateColor(measurement.color, profile.black, profile.white, color) ==
           hardware::ColorSensorError::Ok;
}

bool validSizeBands(const SizeBands& bands, const calibration::SizeCalibration& chamber) {
    float chamberMinDiameterMm = 0;
    float chamberMaxDiameterMm = 0;
    return bands.minDiameterMm > 0 && bands.minDiameterMm < bands.smallLimitMm &&
           bands.smallLimitMm < bands.largeLimitMm && bands.largeLimitMm < bands.maxDiameterMm &&
           std::isfinite(bands.maxDiameterMm) &&
           calibration::estimateEc01DiameterMm(chamber.dMaxMm, chamber, chamberMinDiameterMm) &&
           calibration::estimateEc01DiameterMm(chamber.dMinMm, chamber, chamberMaxDiameterMm) &&
           bands.minDiameterMm >= chamberMinDiameterMm && bands.maxDiameterMm <= chamberMaxDiameterMm;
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
```

## RuleBaselineClassifier.hpp

[Source aktif](../../../code_hardware/include/classification/RuleBaselineClassifier.hpp)

```cpp
#pragma once

#include <array>

#include "classification/Classifier.hpp"
#include "classification/ClassifierConfig.hpp"

namespace orange_sorter::classification {

struct ChannelBand {
    float lower = 0.0f;
    float upper = 0.0f;
};

struct ColorRule {
    models::MaturityCategory maturity = models::MaturityCategory::Unknown;
    // Unitless white/black corrected channels, in red, green, blue order.
    std::array<ChannelBand, 3> rgb{};
};

struct RuleBaselineConfig {
    ClassifierCalibration calibration{};
    SizeBands size{};
    std::array<ColorRule, 3> rules{};
    // An immutable identifier with static lifetime, including after classification.
    const char* version = nullptr;
};

class RuleBaselineClassifier final : public IClassifier {
public:
    explicit RuleBaselineClassifier(const RuleBaselineConfig& config);

    bool isReady() const override;
    const char* modelVersion() const override;
    ClassifierError classify(const models::FruitMeasurement& measurement,
                             models::ClassificationResult& outResult) const override;

private:
    const RuleBaselineConfig config_;
    const bool ready_;
};

}  // namespace orange_sorter::classification
```

## RuleBaselineClassifier.cpp

[Source aktif](../../../code_hardware/src/classification/RuleBaselineClassifier.cpp)

```cpp
#include "classification/RuleBaselineClassifier.hpp"

#include "detail/MeasurementValidation.hpp"

namespace orange_sorter::classification {
namespace {

using models::MaturityCategory;
using Rules = std::array<ColorRule, 3>;

bool validMaturity(MaturityCategory maturity) {
    return maturity == MaturityCategory::Mentah || maturity == MaturityCategory::SetengahMatang ||
           maturity == MaturityCategory::Matang;
}

bool contains(ChannelBand band, float value) {
    return value >= band.lower && (value < band.upper || (band.upper == 1.0f && value == 1.0f));
}

bool regionsOverlap(const ColorRule& left, const ColorRule& right) {
    for (std::size_t channel = 0; channel < left.rgb.size(); ++channel) {
        if (left.rgb[channel].upper <= right.rgb[channel].lower ||
            right.rgb[channel].upper <= left.rgb[channel].lower) {
            return false;
        }
    }
    return true;
}

bool validRules(const Rules& rules) {
    for (std::size_t i = 0; i < rules.size(); ++i) {
        const auto& rule = rules[i];
        if (!validMaturity(rule.maturity)) {
            return false;
        }
        for (const auto band : rule.rgb) {
            if (!(band.lower >= 0.0f && band.lower < band.upper && band.upper <= 1.0f)) {
                return false;
            }
        }
        for (std::size_t j = 0; j < i; ++j) {
            if (rule.maturity == rules[j].maturity || regionsOverlap(rule, rules[j])) {
                return false;
            }
        }
    }
    return true;
}

MaturityCategory matchColor(const Rules& rules, const calibration::CalibratedColor& color) {
    auto match = MaturityCategory::Unknown;
    for (const auto& rule : rules) {
        if (contains(rule.rgb[0], color.red) && contains(rule.rgb[1], color.green) &&
            contains(rule.rgb[2], color.blue)) {
            if (match != MaturityCategory::Unknown) {
                return MaturityCategory::Unknown;
            }
            match = rule.maturity;
        }
    }
    return match;
}

}  // namespace

RuleBaselineClassifier::RuleBaselineClassifier(const RuleBaselineConfig& config)
    : config_(config), ready_(detail::validCalibration(config_.calibration) &&
                             detail::validSizeBands(config_.size, config_.calibration.chamber) &&
                             detail::validSyntheticVersion(config_.version) && validRules(config_.rules)) {}

bool RuleBaselineClassifier::isReady() const {
    return ready_;
}

const char* RuleBaselineClassifier::modelVersion() const {
    return isReady() ? config_.version : models::ClassificationResult{}.modelVersion;
}

ClassifierError RuleBaselineClassifier::classify(const models::FruitMeasurement& measurement,
                                                  models::ClassificationResult& outResult) const {
    outResult = {};
    if (!isReady()) {
        return ClassifierError::ModelNotReady;
    }

    calibration::CalibratedColor color{};
    if (!detail::validateMeasurement(measurement, config_.calibration, color)) {
        return ClassifierError::InvalidInput;
    }
    const auto maturity = matchColor(config_.rules, color);
    const auto size = detail::classifySize(measurement.size.estimatedDiameterMm, config_.size);
    if (maturity == MaturityCategory::Unknown || size == models::SizeCategory::Unknown) {
        return ClassifierError::OutOfDomain;
    }
    outResult.maturity = maturity;
    outResult.size = size;
    outResult.valid = true;
    outResult.modelVersion = modelVersion();
    return ClassifierError::Ok;
}

}  // namespace orange_sorter::classification
```

## RandomForestClassifier.hpp

[Source aktif](../../../code_hardware/include/classification/RandomForestClassifier.hpp)

```cpp
#pragma once

#include "classification/Classifier.hpp"
#include "classification/ClassifierConfig.hpp"

namespace orange_sorter::classification {

#if defined(ORANGE_SORTER_NATIVE_CLASSIFICATION_TEST)
// Test seam only. The generated model ABI and feature schema belong to Stage 8B.
struct NativeRfPrediction {
    ClassifierError status = ClassifierError::OutOfDomain;
    int64_t classId = -1;
};

struct NativeRfBinding {
    NativeRfPrediction (*predict)(const models::FruitMeasurement&) = nullptr;
    models::MeasurementProvenance provenance{};
    uint32_t schemaVersion = 0;
    // Immutable version string with static lifetime, marked SYNTHETIC_.
    const char* version = nullptr;
};
#endif

class RandomForestClassifier final : public IClassifier {
public:
    RandomForestClassifier() = default;

#if defined(ORANGE_SORTER_NATIVE_CLASSIFICATION_TEST)
    RandomForestClassifier(const ClassifierCalibration& calibration, const SizeBands& size,
                           NativeRfBinding model, uint32_t expectedSchemaVersion,
                           const char* expectedModelVersion);
#endif

    bool isReady() const override;
    const char* modelVersion() const override;
    ClassifierError classify(const models::FruitMeasurement& measurement,
                             models::ClassificationResult& outResult) const override;

private:
#if defined(ORANGE_SORTER_NATIVE_CLASSIFICATION_TEST)
    const ClassifierCalibration calibration_{};
    const SizeBands size_{};
    const NativeRfBinding model_{};
    const bool ready_ = false;
#endif
};

}  // namespace orange_sorter::classification
```

## RandomForestClassifier.cpp

[Source aktif](../../../code_hardware/src/classification/RandomForestClassifier.cpp)

```cpp
#include "classification/RandomForestClassifier.hpp"

#if defined(ORANGE_SORTER_NATIVE_CLASSIFICATION_TEST)
#include <cstring>
#include "detail/MeasurementValidation.hpp"
#endif

namespace orange_sorter::classification {

#if defined(ORANGE_SORTER_NATIVE_CLASSIFICATION_TEST)
namespace {

using models::MaturityCategory;

MaturityCategory decodeClass(int64_t classId) {
    switch (classId) {
        case static_cast<int64_t>(MaturityCategory::Mentah): return MaturityCategory::Mentah;
        case static_cast<int64_t>(MaturityCategory::SetengahMatang): return MaturityCategory::SetengahMatang;
        case static_cast<int64_t>(MaturityCategory::Matang): return MaturityCategory::Matang;
        default: return MaturityCategory::Unknown;
    }
}

}  // namespace

RandomForestClassifier::RandomForestClassifier(const ClassifierCalibration& calibration, const SizeBands& size,
                                               NativeRfBinding model, uint32_t expectedSchemaVersion,
                                               const char* expectedModelVersion)
    : calibration_(calibration), size_(size), model_(model),
      ready_(detail::validCalibration(calibration_) && detail::validSizeBands(size_, calibration_.chamber) && model_.predict &&
             detail::sameProvenance(model_.provenance, calibration_.provenance) &&
             expectedSchemaVersion != 0 && model_.schemaVersion == expectedSchemaVersion &&
             detail::validSyntheticVersion(model_.version) && expectedModelVersion &&
             std::strcmp(model_.version, expectedModelVersion) == 0) {}
#endif

bool RandomForestClassifier::isReady() const {
#if defined(ORANGE_SORTER_NATIVE_CLASSIFICATION_TEST)
    return ready_;
#else
    return false;
#endif
}

const char* RandomForestClassifier::modelVersion() const {
#if defined(ORANGE_SORTER_NATIVE_CLASSIFICATION_TEST)
    if (isReady()) {
        return model_.version;
    }
#endif
    return models::ClassificationResult{}.modelVersion;
}

ClassifierError RandomForestClassifier::classify(const models::FruitMeasurement& measurement,
                                                  models::ClassificationResult& outResult) const {
    outResult = {};
#if defined(ORANGE_SORTER_NATIVE_CLASSIFICATION_TEST)
    if (!isReady()) {
        return ClassifierError::ModelNotReady;
    }

    // The optical correction confirms the Stage 6 domain. The fixture receives
    // the original measurement and owns any synthetic feature transformation.
    calibration::CalibratedColor validatedColor{};
    if (!detail::validateMeasurement(measurement, calibration_, validatedColor)) {
        return ClassifierError::InvalidInput;
    }
    const auto size = detail::classifySize(measurement.size.estimatedDiameterMm, size_);
    if (size == models::SizeCategory::Unknown) {
        return ClassifierError::OutOfDomain;
    }

    const auto prediction = model_.predict(measurement);
    const auto maturity = decodeClass(prediction.classId);
    if (prediction.status != ClassifierError::Ok || maturity == MaturityCategory::Unknown) {
        return ClassifierError::OutOfDomain;
    }
    outResult.maturity = maturity;
    outResult.size = size;
    outResult.valid = true;
    outResult.modelVersion = modelVersion();
    return ClassifierError::Ok;
#else
    (void)measurement;
    return ClassifierError::ModelNotReady;
#endif
}

}  // namespace orange_sorter::classification
```
