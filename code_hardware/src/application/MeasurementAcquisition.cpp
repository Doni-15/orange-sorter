#include "application/MeasurementAcquisition.hpp"

#include "detail/AcquisitionChecks.hpp"

#include "config/SystemConfig.hpp"

namespace orange_sorter::application {
    namespace {
        using config::SystemConfig;
        constexpr uint32_t kUsPerMs = 1000;

        static_assert(SystemConfig::kColorBatchBudgetUs % kUsPerMs == 0);
        static_assert(SystemConfig::kSizeBatchBudgetUs % kUsPerMs == 0);

        constexpr uint32_t kColorBudgetMs = SystemConfig::kColorBatchBudgetUs / kUsPerMs;
        constexpr uint32_t kSizeBudgetMs = SystemConfig::kSizeBatchBudgetUs / kUsPerMs;
        constexpr uint32_t kPublicationDeadlineMs = SystemConfig::kMeasurementPublicationDeadlineMs;

        static_assert(kPublicationDeadlineMs == 2500, "Review the approved Stage 6 publication deadline");

        class AttemptTiming {
            public:
                explicit AttemptTiming(
                    const AcquisitionInputs& inputs
                ) : 
                    inputs_(inputs), 
                    startedAtMs_(inputs_.uptimeMs(inputs_.context)), 
                    latestAtMs_(startedAtMs_) 
                {}

                AcquisitionError observe() {
                    const uint32_t previousOffsetMs = elapsedMs();
                    latestAtMs_ = inputs_.uptimeMs(inputs_.context);

                    if (elapsedMs() >= kPublicationDeadlineMs) {
                        fault_ = AcquisitionError::DeadlineExceeded;
                    } 
                    else if (fault_ == AcquisitionError::Ok && elapsedMs() < previousOffsetMs) {
                        fault_ = AcquisitionError::TimestampMismatch;
                    }
                    return fault_;
                }

                AcquisitionError admit(uint32_t phaseBudgetMs) {
                    if (observe() == AcquisitionError::Ok && elapsedMs() > kPublicationDeadlineMs - phaseBudgetMs) {
                        fault_ = AcquisitionError::DeadlineExceeded;
                    }
                    return fault_;
                }

                uint32_t startedAtMs() const { return startedAtMs_; }
                uint32_t latestAtMs() const { return latestAtMs_; }

                bool containsCapture(uint32_t callStartedAtMs, uint32_t capturedAtMs) const {
                    const uint32_t captureOffsetMs = capturedAtMs - startedAtMs_;
                    return captureOffsetMs >= callStartedAtMs - startedAtMs_ && captureOffsetMs <= elapsedMs();
                }

            private:
                uint32_t elapsedMs() const { return latestAtMs_ - startedAtMs_; }

                const AcquisitionInputs& inputs_;
                const uint32_t startedAtMs_;
                
                uint32_t latestAtMs_;
                AcquisitionError fault_ = AcquisitionError::Ok;
        };

        AcquisitionError readSnapshot(
            const AcquisitionInputs& inputs, 
            const AcquisitionProfile& profile,
            AttemptTiming& timing, 
            AcquisitionResult& diagnostic,
            models::FruitMeasurement& candidate, 
            calibration::CalibratedColor& corrected
        ) {
            const auto profileStatus = detail::validateProfile(profile);
            if (profileStatus != AcquisitionError::Ok) {
                return profileStatus;
            }

            const auto colorAdmission = timing.admit(kColorBudgetMs);
            if (colorAdmission != AcquisitionError::Ok) {
                return colorAdmission;
            }

            const uint32_t colorStartedAtMs = timing.latestAtMs();
            models::ColorReading color{};
            diagnostic.colorStatus = inputs.readAveraged(inputs.context, SystemConfig::kColorSampleCount, color);
            
            const auto colorTiming = timing.observe();
            if (colorTiming != AcquisitionError::Ok) {
                return colorTiming;
            }

            const auto colorStatus = detail::validateColor(
                *diagnostic.colorStatus, 
                color,
                timing.containsCapture(colorStartedAtMs, color.capturedAtMs), 
                profile, 
                diagnostic, 
                corrected
            );

            if (colorStatus != AcquisitionError::Ok) {
                return colorStatus;
            }

            candidate.color = color;

            const auto sizeAdmission = timing.admit(kSizeBudgetMs);
            if (sizeAdmission != AcquisitionError::Ok) {
                return sizeAdmission;
            }

            const uint32_t sizeStartedAtMs = timing.latestAtMs();
            models::SizeReading size{};
            diagnostic.sizeStatus = inputs.readSize(inputs.context, profile.size, size);

            const auto sizeTiming = timing.observe();
            if (sizeTiming != AcquisitionError::Ok) {
                return sizeTiming;
            }

            const auto sizeStatus = detail::validateSize(
                *diagnostic.sizeStatus, 
                size,
                timing.containsCapture(sizeStartedAtMs, size.capturedAtMs), 
                profile
            );

            if (sizeStatus != AcquisitionError::Ok) {
                return sizeStatus;
            }

            candidate.size = size;
            return AcquisitionError::Ok;
        }
    }  // namespace


    MeasurementAcquisition::MeasurementAcquisition(
        AcquisitionInputs inputs, 
        uint32_t firstSequenceId
    ) : 
        inputs_(inputs), 
        nextSequenceId_(firstSequenceId == 0 ? 1 : firstSequenceId) 
    {}

    AcquisitionResult MeasurementAcquisition::acquire(const AcquisitionProfile& profile) {
        AcquisitionResult result{};
        result.measurement.sequenceId = detail::takeId(nextSequenceId_);

        if (!inputs_.context || !inputs_.readAveraged || !inputs_.readSize || !inputs_.uptimeMs) {
            return result;
        }

        AttemptTiming timing(inputs_);
        result.startedAtMs = timing.startedAtMs();
        
        const AcquisitionProfile attemptProfile = profile;
        models::FruitMeasurement candidate{};
        calibration::CalibratedColor corrected{};
        result.error = readSnapshot(inputs_, attemptProfile, timing, result, candidate, corrected);

        const auto finalTiming = timing.observe();
        result.finishedAtMs = timing.latestAtMs();

        if (finalTiming != AcquisitionError::Ok) {
            result.error = finalTiming;
            return result;
        }

        detail::publish(result, candidate, corrected, attemptProfile);
        return result;
    }

}  // namespace orange_sorter::application
