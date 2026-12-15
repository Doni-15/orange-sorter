#include "classification/SortingDecision.hpp"

namespace orange_sorter::classification {
    namespace {
        using models::BusinessGrade;
        using models::MaturityCategory;
        using models::SizeCategory;
        using models::TargetBin;

        TargetBin binForMaturity(MaturityCategory maturity) noexcept {
            switch (maturity) {
                case MaturityCategory::Mentah: return TargetBin::W1_Mentah;
                case MaturityCategory::SetengahMatang: return TargetBin::W2_SetengahMatang;
                case MaturityCategory::Matang: return TargetBin::W3_Matang;
                default: return TargetBin::None;
            }
        }

        BusinessGrade ripeGradeForSize(SizeCategory size) noexcept {
            switch (size) {
                case SizeCategory::Kecil: return BusinessGrade::Ekonomis;
                case SizeCategory::Sedang: return BusinessGrade::Standar;
                case SizeCategory::Besar: return BusinessGrade::Premium;
                default: return BusinessGrade::Unknown;
            }
        }
    }  // namespace

    RoutingDecision mapSortingDecision(
        const models::ClassificationResult& classification,
        models::MeasurementProvenance provenance
    ) noexcept {
        RoutingDecision decision{};
        decision.modelVersion = classification.modelVersion;
        decision.provenance = provenance;

        if (!classification.valid) {
            return decision;
        }

        const auto bin = binForMaturity(classification.maturity);
        const auto ripeGrade = ripeGradeForSize(classification.size);

        if (bin != TargetBin::None 
            && ripeGrade != BusinessGrade::Unknown
        ){
            decision.targetBin = bin;
            decision.businessGrade = classification.maturity == MaturityCategory::Matang
                ? ripeGrade : BusinessGrade::NotApplicable
            ;
        }
        return decision;
    }
}  // namespace orange_sorter::classification
