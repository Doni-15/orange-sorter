#pragma once

#include <cstdint>
#include <optional>

#include "../config/SystemConfig.hpp"

namespace orange_sorter::application {
    // Only a validated pre-release holding phase can use the I2C fault allowance.
    // These are caller assertions about interlock evidence, not position feedback.
    struct MeasurementHold {
        bool releaseInhibited = false;
        bool s1HoldingValidated = false;
        bool s2Stationary = false;

        bool allowsWire() const {
            return releaseInhibited && s1HoldingValidated && s2Stationary;
        }
    };

    enum class TickTiming : uint8_t { Healthy, Contain, Overrun };

    class AcquisitionTiming {
    public:
        void reset() {
            previousStartUs_.reset();
            heldColor_ = false;
        }

        TickTiming begin(uint32_t nowUs, bool colorPhase, MeasurementHold hold);
        TickTiming finish(uint32_t nowUs, bool colorPhase, MeasurementHold hold) const;

    private:
        std::optional<uint32_t> previousStartUs_{};
        bool heldColor_ = false;

        static TickTiming grade(uint32_t elapsedUs, uint32_t healthyUs, uint32_t faultUs, bool heldColor) {
            if (elapsedUs <= healthyUs) {
                return TickTiming::Healthy;
            }
            return heldColor && elapsedUs <= faultUs ? TickTiming::Contain : TickTiming::Overrun;
        }
    };

    inline TickTiming AcquisitionTiming::begin(uint32_t nowUs, bool colorPhase, MeasurementHold hold) {
        using config::SystemConfig;
        const bool heldColor = colorPhase && hold.allowsWire();
        const auto result = previousStartUs_ 
            ? grade(
                nowUs - *previousStartUs_, SystemConfig::kHealthyTickGapUs,
                SystemConfig::kHeldColorFaultGapUs, heldColor && heldColor_
            ) 
            : TickTiming::Healthy;

        previousStartUs_ = nowUs;
        heldColor_ = heldColor;
        return result;
    }

    inline TickTiming AcquisitionTiming::finish(uint32_t nowUs, bool colorPhase, MeasurementHold hold) const {
        using config::SystemConfig;
        return previousStartUs_ 
            ? grade(
                nowUs - *previousStartUs_, 
                SystemConfig::kHealthyTickUs,
                SystemConfig::kHeldColorFaultTickUs, 
                heldColor_ && colorPhase && hold.allowsWire()
            ) 
            : TickTiming::Overrun;
    }
}  // namespace orange_sorter::application
