#pragma once

#include <cstdint>

namespace orange_sorter::models {
    /**
     * @brief Distance and diameter measurement container for the size sensor (HC-SR04).
     *
     * Explicit units:
     * - rawDistanceMm       : Raw measured distance from transducer face to fruit surface (mm).
     * - estimatedDiameterMm : Estimated fruit diameter derived later by calibrated geometry model (mm).
     *
     * Data container ONLY — contains no diameter estimation formula.
     */
    struct SizeReading {
        float rawDistanceMm = 0.0f;
        float estimatedDiameterMm = 0.0f;
        bool valid = false;
        uint32_t capturedAtMs = 0u;  // Monotonic uptime (ms) when reading was taken
    };
}  // namespace orange_sorter::models
