#pragma once

#include "application/AcquisitionTiming.hpp"
#include "application/MeasurementAcquisition.hpp"
#include "application/UltrasonicSampler.hpp"
#include "hardware/ColorSensor.hpp"

namespace orange_sorter::application {
    struct AcquisitionControl {
        MeasurementHold hold;
        bool stopRequested = false;
    };

    // Local software/fixture entry point. No actuator or arming API. The callback
    // supplies a fresh view of a local stop latch and of the validated hold policy.
    class CooperativeAcquisition {
        public:
            using ReadControl = AcquisitionControl (*)(void*);

            CooperativeAcquisition(
                hardware::ColorSensor& color, UltrasonicSampler& size,
                ReadControl readControl, void* context
            );
            
            CooperativeAcquisition(const CooperativeAcquisition&) = delete;
            CooperativeAcquisition& operator=(const CooperativeAcquisition&) = delete;

            bool start(const AcquisitionProfile& profile);
            std::optional<AcquisitionResult> poll();
            bool active() const { return phase_ != Phase::Idle; }
            std::optional<uint32_t> activeAttemptId() const {
                return active() ? std::optional{result_.measurement.sequenceId} : std::nullopt;
            }

            bool inColorPhase() const { 
                return phase_ == Phase::Color || phase_ == Phase::Cleanup; 
            }

            // Quarantine a timed-out attempt without issuing another Wire slot.
            void abandon();
            std::optional<uint32_t> inhibitedAtUs() const { 
                return inhibitedAtUs_; 
            }

            std::optional<hardware::ColorSensor::WireStep> lastWireStep() const { 
                return wireStep_; 
            }

            TickTiming lastTiming() const { 
                return lastTiming_; 
            }

        private:
            enum class Phase : uint8_t { 
                Idle, Color, SizeStart, Size, Cleanup, Report 
            };

            void stop(AcquisitionError reason, MeasurementHold hold, bool canRestore);

            bool expired() const;
            void recordTiming(bool colorPhase, MeasurementHold hold);

            std::optional<AcquisitionResult> endTick(
                bool colorPhase, 
                AcquisitionError step = AcquisitionError::Ok
            );

            hardware::ColorSensor& color_;
            UltrasonicSampler& size_;
            ReadControl readControl_;

            void* context_;
            AcquisitionTiming timing_{};
            Phase phase_ = Phase::Idle;
            uint32_t nextId_ = 1;
            uint32_t sizeStartedAtMs_ = 0;
            uint32_t cleanupStartedUs_ = 0;
            
            bool reserved_ = false;
            std::optional<uint32_t> inhibitedAtUs_{};
            std::optional<hardware::ColorSensor::WireStep> wireStep_{};
            TickTiming lastTiming_ = TickTiming::Healthy;
            AcquisitionProfile profile_{};
            AcquisitionResult result_{};
            models::FruitMeasurement candidate_{};
            calibration::CalibratedColor corrected_{};
    };
}  // namespace orange_sorter::application
