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
                RandomForestClassifier(
                    const ClassifierCalibration& calibration, 
                    const SizeBands& size,
                    NativeRfBinding model, uint32_t expectedSchemaVersion,
                    const char* expectedModelVersion
                );
            #endif

            bool isReady() const override;
            const char* modelVersion() const override;
            ClassifierError classify(
                const models::FruitMeasurement& measurement,
                models::ClassificationResult& outResult
            ) const override;

        private:
            #if defined(ORANGE_SORTER_NATIVE_CLASSIFICATION_TEST)
                const ClassifierCalibration calibration_{};
                const SizeBands size_{};
                const NativeRfBinding model_{};
                const bool ready_ = false;
            #endif
    };
}  // namespace orange_sorter::classification
