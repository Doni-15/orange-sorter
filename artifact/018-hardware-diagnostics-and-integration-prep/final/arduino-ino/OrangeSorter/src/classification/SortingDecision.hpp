#pragma once

#include "../models/ClassificationResult.hpp"
#include "../models/FruitMeasurement.hpp"

namespace orange_sorter::classification {
    struct RoutingDecision {
        models::TargetBin targetBin = models::TargetBin::None;
        models::BusinessGrade businessGrade = models::BusinessGrade::Unknown;
        const char* modelVersion = nullptr;
        models::MeasurementProvenance provenance{};

        // On a mapper result, this indicates a logical destination only.
        [[nodiscard]] bool isRoutable() const noexcept {
            return targetBin != models::TargetBin::None;
        }
    };

    // The caller supplies provenance from the same attempt as the classification.
    // The version retains the lifetime of the classification's immutable string.
    [[nodiscard]] RoutingDecision mapSortingDecision(
        const models::ClassificationResult& classification,
        models::MeasurementProvenance provenance
    ) noexcept;

}  // namespace orange_sorter::classification
