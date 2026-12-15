#pragma once

#include "application/MeasurementAcquisition.hpp"
#include "classification/Classifier.hpp"

namespace orange_sorter::application {
    bool admitsCurrentAttempt(
        const AcquisitionResult& attempt, 
        uint32_t currentSequenceId,
        uint32_t nowMs, 
        uint32_t maxAgeMs
    );

    // The caller supplies the current attempt ID and uptime from the same
    // acquisition session. Stage 6 owns its publication deadline.
    classification::ClassifierError classifyCurrentAttempt(
        const AcquisitionResult& attempt, 
        uint32_t currentSequenceId, 
        uint32_t nowMs, 
        uint32_t maxAgeMs,
        const classification::IClassifier& classifier, 
        models::ClassificationResult& outResult
    );
}  // namespace orange_sorter::application
