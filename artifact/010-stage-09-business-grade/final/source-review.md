# Stage 9 — Source lengkap untuk review

> Snapshot historis. Penerimaan lokal dan pemeriksaan source tercatat pada [README final](README.md).

Snapshot dari working tree saat verifikasi, 13 Desember 2026 WIB. Source aktif tetap pada path terkait. [Manifest SHA-256](source.sha256)

## SortingDecision.hpp

[Source aktif](../../../code_hardware/include/classification/SortingDecision.hpp)

```cpp
#pragma once

#include "models/ClassificationResult.hpp"
#include "models/FruitMeasurement.hpp"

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
    models::MeasurementProvenance provenance) noexcept;

}  // namespace orange_sorter::classification
```

## SortingDecision.cpp

[Source aktif](../../../code_hardware/src/classification/SortingDecision.cpp)

```cpp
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

RoutingDecision mapSortingDecision(const models::ClassificationResult& classification,
                                   models::MeasurementProvenance provenance) noexcept {
    RoutingDecision decision{};
    decision.modelVersion = classification.modelVersion;
    decision.provenance = provenance;
    if (!classification.valid) {
        return decision;
    }

    const auto bin = binForMaturity(classification.maturity);
    const auto ripeGrade = ripeGradeForSize(classification.size);
    if (bin != TargetBin::None && ripeGrade != BusinessGrade::Unknown) {
        decision.targetBin = bin;
        decision.businessGrade = classification.maturity == MaturityCategory::Matang
                                     ? ripeGrade : BusinessGrade::NotApplicable;
    }
    return decision;
}

}  // namespace orange_sorter::classification
```

## test_main.cpp

[Source aktif](../../../code_hardware/test/native/test_sorting_decision/test_main.cpp)

```cpp
#include <unity.h>

#include <array>
#include <cstdint>
#include <cstdio>
#include <iterator>
#include <limits>
#include <type_traits>

#include "classification/SortingDecision.hpp"

using namespace orange_sorter::classification;
using namespace orange_sorter::models;

namespace {

static_assert(std::is_same_v<std::underlying_type_t<MaturityCategory>, int8_t>);
static_assert(std::is_same_v<std::underlying_type_t<SizeCategory>, int8_t>);
static_assert(std::is_same_v<std::underlying_type_t<TargetBin>, int8_t>);
static_assert(std::is_same_v<std::underlying_type_t<BusinessGrade>, int8_t>);
constexpr int kMin = std::numeric_limits<int8_t>::min();
constexpr int kMax = std::numeric_limits<int8_t>::max();
constexpr char kVersionA[] = "SYNTHETIC_STAGE9_A";
constexpr char kVersionB[] = "SYNTHETIC_STAGE9_B";
constexpr char kVersionSameText[] = "SYNTHETIC_STAGE9_A";
constexpr MeasurementProvenance kProvenance{31u, CalibrationOrigin::Synthetic};

struct Expected {
    bool routable;
    TargetBin bin;
    BusinessGrade grade;
};
constexpr Expected kReject{false, TargetBin::None, BusinessGrade::Unknown};

// Independent reference lookup transcribed from the nine locked business rows.
// Integer labels are the externally fixed encodings, not casts between enums.
struct Rule {
    int maturity;
    int size;
    Expected expected;
};
constexpr Rule kOracle[] = {
    {0, 0, {true, TargetBin::W1_Mentah, BusinessGrade::NotApplicable}},
    {0, 1, {true, TargetBin::W1_Mentah, BusinessGrade::NotApplicable}},
    {0, 2, {true, TargetBin::W1_Mentah, BusinessGrade::NotApplicable}},
    {1, 0, {true, TargetBin::W2_SetengahMatang, BusinessGrade::NotApplicable}},
    {1, 1, {true, TargetBin::W2_SetengahMatang, BusinessGrade::NotApplicable}},
    {1, 2, {true, TargetBin::W2_SetengahMatang, BusinessGrade::NotApplicable}},
    {2, 0, {true, TargetBin::W3_Matang, BusinessGrade::Ekonomis}},
    {2, 1, {true, TargetBin::W3_Matang, BusinessGrade::Standar}},
    {2, 2, {true, TargetBin::W3_Matang, BusinessGrade::Premium}},
};

Expected reference(int maturity, int size, bool valid) {
    if (valid) {
        for (const auto& row : kOracle) {
            if (row.maturity == maturity && row.size == size) {
                return row.expected;
            }
        }
    }
    return kReject;
}

ClassificationResult sample(int maturity, int size, bool valid, const char* version = kVersionA) {
    // The callers enumerate only the int8_t range using a wider loop counter.
    return {static_cast<MaturityCategory>(static_cast<int8_t>(maturity)),
            static_cast<SizeCategory>(static_cast<int8_t>(size)),
            TargetBin::None, BusinessGrade::Unknown, valid, version};
}

void check(const ClassificationResult& original, const ClassificationResult& input,
           MeasurementProvenance provenance, const RoutingDecision& result, Expected expected) {
    const bool unchanged = input.maturity == original.maturity && input.size == original.size &&
                           input.valid == original.valid && input.targetBin == original.targetBin &&
                           input.businessGrade == original.businessGrade &&
                           input.modelVersion == original.modelVersion;
    const bool metadata = result.modelVersion == original.modelVersion &&
                          result.provenance.profileId == provenance.profileId &&
                          result.provenance.origin == provenance.origin;
    const bool invariant = result.isRoutable() == (result.targetBin != TargetBin::None) &&
                           result.isRoutable() == (result.businessGrade != BusinessGrade::Unknown) &&
                           (original.maturity != MaturityCategory::Matang || !result.isRoutable() ||
                            result.targetBin == TargetBin::W3_Matang);
    const bool matches = result.isRoutable() == expected.routable &&
                         result.targetBin == expected.bin && result.businessGrade == expected.grade;
    if (unchanged && metadata && invariant && matches) {
        return;
    }

    char context[800];
    std::snprintf(context, sizeof context,
                  "maturity=%d size=%d valid=%d old_bin=%d old_grade=%d version=%s profile=%lu origin=%d "
                  "expected(routable,bin,grade)=(%d,%d,%d) actual=(%d,%d,%d) "
                  "actual_version=%s actual_profile=%lu actual_origin=%d version_pointer_match=%d "
                  "after_input(maturity,size,valid,bin,grade)=(%d,%d,%d,%d,%d) "
                  "input_unchanged=%d input_version_pointer_match=%d metadata_match=%d invariant=%d",
                  int(original.maturity), int(original.size), original.valid, int(original.targetBin),
                  int(original.businessGrade), original.modelVersion ? original.modelVersion : "<null>",
                  static_cast<unsigned long>(provenance.profileId), int(provenance.origin),
                  expected.routable, int(expected.bin), int(expected.grade), result.isRoutable(),
                  int(result.targetBin), int(result.businessGrade), result.modelVersion ? result.modelVersion : "<null>",
                  static_cast<unsigned long>(result.provenance.profileId), int(result.provenance.origin),
                  result.modelVersion == original.modelVersion, int(input.maturity), int(input.size), input.valid,
                  int(input.targetBin), int(input.businessGrade), unchanged,
                  input.modelVersion == original.modelVersion, metadata, invariant);
    TEST_FAIL_MESSAGE(context);
}

void mapAndCheck(const ClassificationResult& input, Expected expected,
                 MeasurementProvenance provenance = kProvenance) {
    const auto original = input;
    const auto result = mapSortingDecision(input, provenance);
    check(original, input, provenance, result, expected);
}

void test_nine_locked_business_rows() {
    for (const auto& row : kOracle) {
        mapAndCheck(sample(row.maturity, row.size, true), row.expected);
        mapAndCheck(sample(row.maturity, row.size, false), kReject);
    }
}

void test_exhaustive_category_and_validity_domain() {
    unsigned visited = 0;
    std::array<unsigned, 2> routable{};
    std::array<unsigned, 2> rejected{};
    for (int maturity = kMin; maturity <= kMax; ++maturity) {
        for (int size = kMin; size <= kMax; ++size) {
            for (bool valid : {false, true}) {
                auto input = sample(maturity, size, valid);
                const auto original = input;
                const auto result = mapSortingDecision(input, kProvenance);
                check(original, input, kProvenance, result, reference(maturity, size, valid));
                ++visited;
                if (result.isRoutable()) {
                    ++routable[valid];
                } else {
                    ++rejected[valid];
                }
            }
        }
    }
    TEST_ASSERT_EQUAL_UINT(131072, visited);
    TEST_ASSERT_EQUAL_UINT(0, routable[0]);
    TEST_ASSERT_EQUAL_UINT(9, routable[1]);
    TEST_ASSERT_EQUAL_UINT(65536, rejected[0]);
    TEST_ASSERT_EQUAL_UINT(65527, rejected[1]);
    std::printf("SORTING_ORACLE combinations=%u routable=%u rejected=%u false_rejected=%u true_rejected=%u\n",
                visited, routable[0] + routable[1], rejected[0] + rejected[1], rejected[0], rejected[1]);
}

void test_old_bin_and_grade_all_representations_cannot_change_decision() {
    std::array<ClassificationResult, 13> inputs{};
    unsigned position = 0;
    for (const auto& row : kOracle) {
        inputs[position++] = sample(row.maturity, row.size, true, kVersionB);
    }
    inputs[position++] = sample(2, 2, false, kVersionB);
    inputs[position++] = sample(-1, 2, true, kVersionB);
    inputs[position++] = sample(0, kMax, true, kVersionB);
    inputs[position++] = sample(kMin, -1, true, kVersionB);
    TEST_ASSERT_EQUAL_UINT(inputs.size(), position);

    unsigned visited = 0;
    for (auto input : inputs) {
        const auto expected = reference(int(input.maturity), int(input.size), input.valid);
        for (int oldBin = kMin; oldBin <= kMax; ++oldBin) {
            input.targetBin = static_cast<TargetBin>(static_cast<int8_t>(oldBin));
            for (int oldGrade = kMin; oldGrade <= kMax; ++oldGrade) {
                input.businessGrade = static_cast<BusinessGrade>(static_cast<int8_t>(oldGrade));
                mapAndCheck(input, expected);
                ++visited;
            }
        }
    }
    TEST_ASSERT_EQUAL_UINT(851968, visited);
    std::printf("SORTING_STALE old_bins=256 old_grades=256 pairs=65536 category_partitions=%zu combinations=%u\n",
                inputs.size(), visited);
}

void test_reuse_recovery_and_decision_value_semantics() {
    const RoutingDecision empty{};
    TEST_ASSERT_FALSE(empty.isRoutable());
    TEST_ASSERT_TRUE(empty.targetBin == TargetBin::None);
    TEST_ASSERT_TRUE(empty.businessGrade == BusinessGrade::Unknown);
    TEST_ASSERT_NULL(empty.modelVersion);
    TEST_ASSERT_EQUAL_UINT32(0, empty.provenance.profileId);
    TEST_ASSERT_TRUE(empty.provenance.origin == CalibrationOrigin::Unspecified);

    auto first = sample(2, 2, true, kVersionA);
    first.targetBin = TargetBin::W1_Mentah;
    first.businessGrade = BusinessGrade::Ekonomis;
    const auto firstOriginal = first;
    RoutingDecision output = mapSortingDecision(first, kProvenance);
    check(firstOriginal, first, kProvenance, output, reference(2, 2, true));

    const RoutingDecision saved(output);
    RoutingDecision assigned;
    assigned = output;
    auto failed = sample(2, 2, false, kVersionB);
    failed.targetBin = output.targetBin;
    failed.businessGrade = output.businessGrade;
    const auto failedOriginal = failed;
    const MeasurementProvenance rejectedProfile{72, CalibrationOrigin::Provisional};
    output = mapSortingDecision(failed, rejectedProfile);
    check(failedOriginal, failed, rejectedProfile, output, kReject);

    auto recovery = sample(1, 0, true, kVersionSameText);
    const auto recoveryOriginal = recovery;
    const MeasurementProvenance recoveredProfile{22, CalibrationOrigin::Synthetic};
    output = mapSortingDecision(recovery, recoveredProfile);
    check(recoveryOriginal, recovery, recoveredProfile, output, reference(1, 0, true));
    check(firstOriginal, first, kProvenance, saved, reference(2, 2, true));
    check(firstOriginal, first, kProvenance, assigned, reference(2, 2, true));
}

void test_metadata_partitions_and_input_immutability() {
    constexpr const char* versions[]{nullptr, "", kVersionA, kVersionSameText, kVersionB, "UNINITIALIZED"};
    for (auto version : versions) {
        for (auto origin : {CalibrationOrigin::Synthetic, CalibrationOrigin::Provisional,
                            CalibrationOrigin::Physical, CalibrationOrigin::Unspecified,
                            static_cast<CalibrationOrigin>(255u)}) {
            for (uint32_t profile : {0u, 31u, UINT32_MAX}) {
                for (bool valid : {false, true}) {
                    auto input = sample(2, 0, valid, version);
                    mapAndCheck(input, reference(2, 0, valid), {profile, origin});
                }
            }
        }
    }
}

void test_repeated_interleaved_mapping_is_deterministic() {
    for (unsigned pass = 0; pass < 24; ++pass) {
        for (unsigned ordinal = 0; ordinal < std::size(kOracle); ++ordinal) {
            const auto& row = kOracle[pass % 2 == 0 ? ordinal : std::size(kOracle) - 1 - ordinal];
            mapAndCheck(sample(-1, row.size, true, kVersionB), kReject);
            mapAndCheck(sample(row.maturity, row.size, true), row.expected);
            mapAndCheck(sample(row.maturity, -1, true, kVersionSameText), kReject);
            mapAndCheck(sample(row.maturity, row.size, true), row.expected);
        }
    }
}

}  // namespace

void setUp() {}
void tearDown() {}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_nine_locked_business_rows);
    RUN_TEST(test_exhaustive_category_and_validity_domain);
    RUN_TEST(test_old_bin_and_grade_all_representations_cannot_change_decision);
    RUN_TEST(test_reuse_recovery_and_decision_value_semantics);
    RUN_TEST(test_metadata_partitions_and_input_immutability);
    RUN_TEST(test_repeated_interleaved_mapping_is_deterministic);
    return UNITY_END();
}
```
