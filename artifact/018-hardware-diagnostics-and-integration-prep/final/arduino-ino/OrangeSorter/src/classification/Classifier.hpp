#pragma once

#include <cstdint>

#include "../models/ClassificationResult.hpp"
#include "../models/FruitMeasurement.hpp"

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
            virtual ClassifierError classify(
                const models::FruitMeasurement& measurement,
                models::ClassificationResult& outResult
            ) const = 0;
    };
}  // namespace orange_sorter::classification
