#pragma once

#include <cstdint>

namespace orange_sorter::models {
    /**
     * @brief Independent fruit ripeness / maturity category.
     *
     * Class IDs (0, 1, 2) preserve contract compatibility with Modul 14, Blynk V2,
     * and Random Forest training labels. Unknown (-1) must NEVER be coerced to Mentah (0).
     */
    enum class MaturityCategory : int8_t {
        Unknown = -1,
        Mentah = 0,
        SetengahMatang = 1,
        Matang = 2
    };

    /**
     * @brief Independent fruit physical size category.
     *
     * Size does NOT overwrite MaturityCategory; both remain orthogonal variables.
     */
    enum class SizeCategory : int8_t {
        Unknown = -1,
        Kecil = 0,
        Sedang = 1,
        Besar = 2
    };

    /**
     * @brief Physical sorting destination bin.
     *
     * None (-1) keeps Main Release Gate S1 CLOSED for operator inspection / reject handling.
     */
    enum class TargetBin : int8_t {
        None = -1,
        W1_Mentah = 0,
        W2_SetengahMatang = 1,
        W3_Matang = 2
    };

    /**
     * @brief Commercial sub-grade representation (Soal Tahap 3 business rule contract).
     *
     * Initial project design rule (to be implemented later, NOT in Phase 0):
     * - Matang + Kecil  -> Ekonomis (still physically routed to W3_Matang)
     * - Matang + Sedang -> Standar  (W3_Matang)
     * - Matang + Besar  -> Premium  (W3_Matang)
     */
    enum class BusinessGrade : int8_t {
        Unknown = -1,
        NotApplicable = 0,
        Ekonomis = 1,
        Standar = 2,
        Premium = 3
    };

    /**
     * @brief Output contract for classification (supports both Rule Baseline and Random Forest).
     *
     * NOTE (Phase 0 Alignment):
     * - No `confidence` score field is included because the AI sub-team has not confirmed
     *   whether the exported C/C++ Random Forest model produces probability/vote scores.
     * - Do NOT add artificial confidence thresholds before AI model contract sign-off.
     */
    struct ClassificationResult {
        MaturityCategory maturity = MaturityCategory::Unknown;
        SizeCategory size = SizeCategory::Unknown;
        TargetBin targetBin = TargetBin::None;
        BusinessGrade businessGrade = BusinessGrade::Unknown;
        bool valid = false;
        const char* modelVersion = "UNINITIALIZED";
    };

}  // namespace orange_sorter::models
