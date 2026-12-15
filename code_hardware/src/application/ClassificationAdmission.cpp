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

bool admissionAllows(
    const AcquisitionResult& attempt, 
    uint32_t currentSequenceId,
    uint32_t nowMs, uint32_t maxAgeMs
) {
    const auto& measurement = attempt.measurement;

    if (
        attempt.error != AcquisitionError::Ok 
        || currentSequenceId == 0 
        || measurement.sequenceId != currentSequenceId 
        || !measurement.complete 
        || !measurement.color.valid 
        || !measurement.size.valid 
        || attempt.colorStatus != hardware::ColorSensorError::Ok 
        || attempt.calibrationStatus != hardware::ColorSensorError::Ok 
        || attempt.sizeStatus != hardware::SizeSensorError::Ok 
        || !attempt.startedAtMs || !attempt.finishedAtMs 
        || maxAgeMs == 0 || maxAgeMs > kMaxComparableDurationMs
    ) {
        return false;
    }

    const auto& color = attempt.calibratedColor;
    if (
        !color.valid 
        || color.capturedAtMs != measurement.color.capturedAtMs 
        || !unitInterval(color.red) 
        || !unitInterval(color.green) 
        || !unitInterval(color.blue) 
        || !unitInterval(color.clear)
    ) {
        return false;
    }

    const uint32_t durationMs = *attempt.finishedAtMs - *attempt.startedAtMs;
    const uint32_t colorOffsetMs = measurement.color.capturedAtMs - *attempt.startedAtMs;
    const uint32_t sizeOffsetMs = measurement.size.capturedAtMs - *attempt.startedAtMs;
    const uint32_t nowOffsetMs = nowMs - *attempt.startedAtMs;
    const uint32_t ageMs = nowMs - measurement.color.capturedAtMs;
    
    return nowOffsetMs <= kMaxComparableDurationMs 
        && durationMs <= nowOffsetMs 
        && colorOffsetMs <= sizeOffsetMs 
        && sizeOffsetMs <= durationMs 
        && ageMs <= maxAgeMs
    ;
}

bool labelsOnly(const models::ClassificationResult& result, const char* version) {
    return result.valid 
        && (
                result.maturity == MaturityCategory::Mentah 
                || result.maturity == MaturityCategory::SetengahMatang 
                || result.maturity == MaturityCategory::Matang
            ) 
        && (
                result.size == SizeCategory::Kecil 
                || result.size == SizeCategory::Sedang 
                || result.size == SizeCategory::Besar
            ) 
        && result.targetBin == models::TargetBin::None 
        && result.businessGrade == models::BusinessGrade::Unknown 
        && result.modelVersion && std::strcmp(result.modelVersion, version) == 0
    ;
}

}  // namespace

bool admitsCurrentAttempt(const AcquisitionResult& attempt, uint32_t currentSequenceId,
                          uint32_t nowMs, uint32_t maxAgeMs) {
    return admissionAllows(attempt, currentSequenceId, nowMs, maxAgeMs);
}

classification::ClassifierError classifyCurrentAttempt(
    const AcquisitionResult& attempt, uint32_t currentSequenceId, uint32_t nowMs, uint32_t maxAgeMs,

    const classification::IClassifier& classifier, models::ClassificationResult& outResult) {
        outResult = {};

        if (!admitsCurrentAttempt(attempt, currentSequenceId, nowMs, maxAgeMs)) {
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
