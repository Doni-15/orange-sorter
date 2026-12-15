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
            ClassifierError classify(
                const models::FruitMeasurement& measurement,
                models::ClassificationResult& outResult
            ) const override;

        private:
            const RuleBaselineConfig config_;
            const bool ready_;
    };

}  // namespace orange_sorter::classification
