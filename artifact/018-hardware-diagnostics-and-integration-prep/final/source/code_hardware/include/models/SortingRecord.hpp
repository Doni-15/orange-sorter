#pragma once

#include <cstdint>

#include "models/ClassificationResult.hpp"
#include "models/FruitMeasurement.hpp"

namespace orange_sorter::models {
    /**
     * @brief Complete per-fruit audit record required by the Official Assignment.
     *
     * Official requirement (Bagian A): Every sorted orange must record:
     * - Color (R, G, B, Clear)
     * - Size (measured distance & estimated diameter + SizeCategory)
     * - Category (MaturityCategory + BusinessGrade)
     * - Servo position (S2 mechanical angle & gate release flag)
     * - Sorting timestamp (monotonic uptimeMs always present; NTP WIB ISO-8601 when online)
     */
    struct SortingRecord {
        uint32_t sequenceId = 0u;
        uint32_t uptimeMs = 0u;
        char timestampIso[24] = "";  // "YYYY-MM-DD HH:MM:SS" when NTP synced, empty when offline
        FruitMeasurement measurement{};
        ClassificationResult classification{};
        float servoS2AngleDeg = 0.0f;
        bool gateReleased = false;
        bool syncedToCloud = false;
    };
}  // namespace orange_sorter::models
