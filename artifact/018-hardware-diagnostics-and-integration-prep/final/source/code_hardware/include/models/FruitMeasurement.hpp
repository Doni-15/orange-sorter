#pragma once

#include <cstdint>

#include "models/ColorReading.hpp"
#include "models/SizeReading.hpp"

namespace orange_sorter::models {
    enum class CalibrationOrigin : uint8_t {
        Unspecified = 0,
        Synthetic,
        Provisional,
        Physical,
    };

    struct MeasurementProvenance {
        uint32_t profileId = 0u;
        CalibrationOrigin origin = CalibrationOrigin::Unspecified;
    };

    /**
     * @brief Combined sensor snapshot from one acquisition attempt.
     *
     * Sequence is attempt-local to the acquisition session. It does not establish
     * that the sensors observed the same physical object.
     */
    struct FruitMeasurement {
        uint32_t sequenceId = 0u;
        ColorReading color{};
        SizeReading size{};
        bool complete = false;  // Validated for the declared provenance, not a physical authorization.
        MeasurementProvenance provenance{};
    };
}  // namespace orange_sorter::models
