#include "application/CooperativeAcquisition.hpp"

#include <Arduino.h>
#include "application/OrangeSorter.hpp"
#include "detail/AcquisitionChecks.hpp"

namespace orange_sorter::application {
    using config::SystemConfig;
    using hardware::ColorSensorError;
    using hardware::SizeSensorError;

    void CooperativeAcquisition::abandon() {
        if (active()) {
            color_.abandonAveraged();
            size_.cancelCapture();
            if (reserved_) {
                size_.releaseMeasurement();
                reserved_ = false;
            }
            result_ = {};
            candidate_ = {};
            corrected_ = {};
            phase_ = Phase::Idle;
        }
    }

    constexpr uint32_t kSizeBudgetMs = SystemConfig::kSizeBatchBudgetUs / 1000u;
    // Two bounded restore slots and one gap to schedule the first restore.
    constexpr uint32_t kCleanupBudgetUs = 2u * SystemConfig::kHeldColorFaultGapUs + SystemConfig::kHeldColorFaultTickUs;

    CooperativeAcquisition::CooperativeAcquisition(
        hardware::ColorSensor& color, 
        UltrasonicSampler& size,
        ReadControl readControl, 
        void* context,
        models::CalibrationOrigin allowedOrigin,
        uint32_t firstAttemptId
    ) : 
        color_(color), 
        size_(size), 
        readControl_(readControl), 
        context_(context),
        allowedOrigin_(allowedOrigin),
        nextId_(firstAttemptId == 0u ? 1u : firstAttemptId)
    {}

    bool CooperativeAcquisition::start(const AcquisitionProfile& profile) {
        return startWithAttempt(profile).has_value();
    }

    std::optional<uint32_t> CooperativeAcquisition::startWithAttempt(const AcquisitionProfile& profile) {
        if (active() || !readControl_ || color_.batchActive() || !size_.reserveForMeasurement()) {
            return std::nullopt;
        }

        reserved_ = true;
        timing_.reset();
        lastTiming_ = TickTiming::Healthy;
        inhibitedAtUs_.reset();
        wireStep_.reset();
        candidate_ = {};
        corrected_ = {};
        result_ = {};
        const uint32_t attemptId = detail::takeId(nextId_);
        result_.measurement.sequenceId = attemptId;
        result_.startedAtMs = millis();
        profile_ = profile;
        result_.error = detail::validateProfile(profile_, allowedOrigin_);
        phase_ = Phase::Report;

        if (result_.error != AcquisitionError::Ok) {
            return attemptId;
        }

        const auto control = readControl_(context_);
        if (control.stopRequested || !control.hold.allowsWire()) {
            stop(control.stopRequested 
                ? AcquisitionError::Cancelled 
                : AcquisitionError::InterlockLost, control.hold, false
            );
            return attemptId;
        }
        
        result_.colorStatus = color_.startAveraged(SystemConfig::kColorSampleCount);
        if (result_.colorStatus != ColorSensorError::Ok) {
            stop(AcquisitionError::ColorReadFailed, control.hold, false);
            return attemptId;
        }

        result_.colorStatus.reset();
        phase_ = Phase::Color;
        return attemptId;
    }

    SorterSensors buildSorterSensors(UltrasonicSampler& sampler, CooperativeAcquisition& acquisition) {
        if (&sampler != &acquisition.size_) {
            return {};
        }
        return {
            &acquisition,
            [](void* context) { return static_cast<CooperativeAcquisition*>(context)->size_.pollCapturedPresence(); },
            [](void* context) {
                auto& source = *static_cast<CooperativeAcquisition*>(context);
                return !source.active() && source.size_.cancelCapture();
            },
            [](void* context, const AcquisitionProfile& profile) {
                return static_cast<CooperativeAcquisition*>(context)->startWithAttempt(profile);
            },
            [](void* context) { return static_cast<CooperativeAcquisition*>(context)->poll(); },
            [](void* context) { return static_cast<CooperativeAcquisition*>(context)->active(); },
            [](void* context) { return static_cast<CooperativeAcquisition*>(context)->inColorPhase(); },
            [](void* context) { static_cast<CooperativeAcquisition*>(context)->abandon(); },
        };
    }

    bool CooperativeAcquisition::expired() const {
        return static_cast<uint32_t>(
            millis()) - *result_.startedAtMs >= SystemConfig::kMeasurementPublicationDeadlineMs
        ;
    }

    void CooperativeAcquisition::stop(AcquisitionError reason, MeasurementHold hold, bool canRestore) {
        if (!inhibitedAtUs_) {
            inhibitedAtUs_ = micros();
            result_.error = reason;
        } 
        else if (reason == AcquisitionError::DeadlineExceeded) {
            result_.error = reason;
        }

        if (!size_.cancelCapture()) {
            result_.sizeStatus = SizeSensorError::NotInitialized;
        }

        if (phase_ != Phase::Cleanup) {
            cleanupStartedUs_ = micros();
        }

        if (canRestore && hold.allowsWire() && color_.batchActive()) {
            color_.cancelAveraged();
            phase_ = color_.batchActive() ? Phase::Cleanup : Phase::Report;
        } 
        else {
            color_.abandonAveraged();
            phase_ = Phase::Report;
        }
    }

    void CooperativeAcquisition::recordTiming(bool colorPhase, MeasurementHold hold) {
        const TickTiming duration = timing_.finish(micros(), colorPhase, hold);
        if (duration > lastTiming_) {
            lastTiming_ = duration;
        }
    }

    std::optional<AcquisitionResult> CooperativeAcquisition::endTick(bool colorPhase, AcquisitionError step) {
        const auto after = readControl_(context_);
        recordTiming(colorPhase, after.hold);
        const bool late = expired();
        const bool holdLost = !after.hold.allowsWire();
        if (phase_ == Phase::Cleanup && (holdLost || lastTiming_ == TickTiming::Overrun)) {
            stop(holdLost ? AcquisitionError::InterlockLost : AcquisitionError::TimingViolation,
                 after.hold, false);
        } else if (!inhibitedAtUs_ && result_.error == AcquisitionError::Ok &&
                   (holdLost || late || after.stopRequested || lastTiming_ != TickTiming::Healthy ||
                    step != AcquisitionError::Ok)) {
            const auto reason = late ? AcquisitionError::DeadlineExceeded :
                                holdLost ? AcquisitionError::InterlockLost :
                                after.stopRequested ? AcquisitionError::Cancelled :
                                lastTiming_ != TickTiming::Healthy ? AcquisitionError::TimingViolation : step;
            stop(reason, after.hold, lastTiming_ != TickTiming::Overrun);
        }

        if (phase_ != Phase::Report) {
            recordTiming(colorPhase, after.hold);
            if (lastTiming_ == TickTiming::Overrun) {
                stop(AcquisitionError::TimingViolation, after.hold, false);
            } else if (lastTiming_ == TickTiming::Contain && !inhibitedAtUs_) {
                stop(AcquisitionError::TimingViolation, after.hold, true);
                recordTiming(colorPhase, after.hold);
                if (lastTiming_ == TickTiming::Overrun) {
                    stop(AcquisitionError::TimingViolation, after.hold, false);
                }
            }
            if (phase_ != Phase::Report) {
                return std::nullopt;
            }
        }
        if (reserved_) {
            size_.releaseMeasurement();
            reserved_ = false;
        }

        // Budget includes resource drain and commit preparation, not merely the
        // peripheral call. The fixture records the full poll() return separately.
        phase_ = Phase::Idle;
        recordTiming(colorPhase, after.hold);
        result_.finishedAtMs = millis();
        if (*result_.finishedAtMs - *result_.startedAtMs >= SystemConfig::kMeasurementPublicationDeadlineMs) {
            result_.error = AcquisitionError::DeadlineExceeded;
        } else if (result_.error == AcquisitionError::Ok && lastTiming_ != TickTiming::Healthy) {
            result_.error = AcquisitionError::TimingViolation;
        }
        if (!inhibitedAtUs_ && result_.error != AcquisitionError::Ok) {
            inhibitedAtUs_ = micros();
        }
        detail::publish(result_, candidate_, corrected_, profile_);
        lastResult_ = result_;
        return result_;
    }

    std::optional<AcquisitionResult> CooperativeAcquisition::poll() {
        wireStep_.reset();
        if (phase_ == Phase::Idle) {
            return std::nullopt;
        }

        const uint32_t tickStartUs = micros();
        const auto before = readControl_(context_);
        const bool colorPhase = phase_ == Phase::Color || phase_ == Phase::Cleanup;
        const TickTiming gap = timing_.begin(tickStartUs, colorPhase, before.hold);
        lastTiming_ = gap;

        if (phase_ == Phase::Report) {
            return endTick(colorPhase);
        }

        if (phase_ == Phase::Cleanup) {
            if (!before.hold.allowsWire() || gap == TickTiming::Overrun ||
            tickStartUs - cleanupStartedUs_ >
                kCleanupBudgetUs - SystemConfig::kHeldColorFaultTickUs) {
                stop(AcquisitionError::TimingViolation, before.hold, false);
                return endTick(colorPhase);
            }
        } 
        else {
            const bool late = expired();
            if (late || before.stopRequested || !before.hold.allowsWire() || gap != TickTiming::Healthy) {
                stop(late 
                    ? AcquisitionError::DeadlineExceeded 
                    : before.stopRequested 
                        ? AcquisitionError::Cancelled 
                        : !before.hold.allowsWire() 
                            ? AcquisitionError::InterlockLost 
                            : AcquisitionError::TimingViolation, before.hold, gap != TickTiming::Overrun
                );
                return endTick(colorPhase);
            }
        }

        // A timely start-to-start gap does not bound scheduling delay incurred
        // inside this tick. Do not launch a transaction from an expired slot.
        const TickTiming admission = timing_.finish(micros(), colorPhase, before.hold);
        if (admission != TickTiming::Healthy) {
            lastTiming_ = admission > lastTiming_ ? admission : lastTiming_;
            stop(expired() ? AcquisitionError::DeadlineExceeded : AcquisitionError::TimingViolation,
                 before.hold, phase_ != Phase::Cleanup && admission != TickTiming::Overrun);
            return endTick(colorPhase);
        }

        AcquisitionError step = AcquisitionError::Ok;
        switch (phase_) {
            case Phase::Color:
            case Phase::Cleanup: {
                const auto status = color_.pollAveraged(candidate_.color);
                wireStep_ = color_.lastWireStep();
                if (!status) {
                    if (phase_ == Phase::Color && color_.batchFault()) {
                        result_.colorStatus = color_.batchFault();
                        step = AcquisitionError::ColorReadFailed;
                    }
                    break;
                }

                result_.colorStatus = status;
                if (phase_ == Phase::Cleanup) {
                    phase_ = Phase::Report;
                    break;
                }

                step = detail::validateColor(
                    *status, candidate_.color,
                    detail::containsCapture(*result_.startedAtMs, millis(), candidate_.color.capturedAtMs),
                    profile_, result_, corrected_
                );

                if (step == AcquisitionError::Ok) {
                    phase_ = Phase::SizeStart;
                }
                break;
            }

            case Phase::SizeStart:
                sizeStartedAtMs_ = millis();
                if (sizeStartedAtMs_ - *result_.startedAtMs >
                    SystemConfig::kMeasurementPublicationDeadlineMs - kSizeBudgetMs) {
                    step = AcquisitionError::DeadlineExceeded;
                    break;
                }

                result_.sizeStatus = size_.startCapturedSize(profile_.size);
                if (result_.sizeStatus == SizeSensorError::Ok) {
                    phase_ = Phase::Size;
                    result_.sizeStatus.reset();
                } 
                else {
                    step = AcquisitionError::SizeReadFailed;
                }
                break;
            case Phase::Size: {
                const auto status = size_.pollCapturedSize(candidate_.size);
                if (status) {
                    result_.sizeStatus = status;
                    step = detail::validateSize(
                        *status, 
                        candidate_.size,
                        detail::containsCapture(sizeStartedAtMs_, millis(), candidate_.size.capturedAtMs), 
                        profile_
                    );

                    if (step == AcquisitionError::Ok) {
                        phase_ = Phase::Report;
                    }
                }
                break;
            }
            case Phase::Idle:
            case Phase::Report:
                break;
        }

        return endTick(colorPhase, step);
    }

}  // namespace orange_sorter::application
