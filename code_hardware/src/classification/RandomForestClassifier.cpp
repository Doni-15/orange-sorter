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

        RandomForestClassifier::RandomForestClassifier(
            const ClassifierCalibration& calibration, 
            const SizeBands& size,
            NativeRfBinding model, uint32_t expectedSchemaVersion,
            const char* expectedModelVersion
        ) : 
            calibration_(calibration), 
            size_(size), 
            model_(model),
            ready_(
                detail::validCalibration(calibration_) 
                && detail::validSizeBands(size_, calibration_.chamber) 
                && model_.predict 
                && detail::sameProvenance(model_.provenance, calibration_.provenance) 
                && expectedSchemaVersion != 0 
                && model_.schemaVersion == expectedSchemaVersion 
                && detail::validSyntheticVersion(model_.version) 
                && expectedModelVersion
                && std::strcmp(model_.version, expectedModelVersion) == 0
            ) 
        {}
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

    ClassifierError RandomForestClassifier::classify(
        const models::FruitMeasurement& measurement,
        models::ClassificationResult& outResult) 
    const {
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
