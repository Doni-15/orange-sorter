#include "classification/RuleBaselineClassifier.hpp"

#include "detail/MeasurementValidation.hpp"

namespace orange_sorter::classification {
    namespace {
        using models::MaturityCategory;
        using Rules = std::array<ColorRule, 3>;

        bool validMaturity(MaturityCategory maturity) {
            return maturity == MaturityCategory::Mentah 
                || maturity == MaturityCategory::SetengahMatang 
                || maturity == MaturityCategory::Matang
            ;
        }

        bool contains(ChannelBand band, float value) {
            return value >= band.lower && (value < band.upper || (band.upper == 1.0f && value == 1.0f));
        }

        bool regionsOverlap(const ColorRule& left, const ColorRule& right) {
            for (std::size_t channel = 0; channel < left.rgb.size(); ++channel) {
                if (left.rgb[channel].upper <= right.rgb[channel].lower 
                    || right.rgb[channel].upper <= left.rgb[channel].lower
                ){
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
                if (contains(rule.rgb[0], color.red) 
                    && contains(rule.rgb[1], color.green) 
                    && contains(rule.rgb[2], color.blue)
                ){
                    if (match != MaturityCategory::Unknown) {
                        return MaturityCategory::Unknown;
                    }
                    match = rule.maturity;
                }
            }
            return match;
        }

    }  // namespace

    RuleBaselineClassifier::RuleBaselineClassifier(
        const RuleBaselineConfig& config
    ) : 
        config_(config), 
        ready_(detail::validCalibration(config_.calibration) 
            && detail::validSizeBands(config_.size, config_.calibration.chamber) 
            && detail::validSyntheticVersion(config_.version) 
            && validRules(config_.rules)
        ) 
    {}

    bool RuleBaselineClassifier::isReady() const {
        return ready_;
    }

    const char* RuleBaselineClassifier::modelVersion() const {
        return isReady() ? config_.version : models::ClassificationResult{}.modelVersion;
    }

    ClassifierError RuleBaselineClassifier::classify(
        const models::FruitMeasurement& measurement,
        models::ClassificationResult& outResult) 
    const {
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
