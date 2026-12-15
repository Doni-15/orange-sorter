#pragma once

#include "application/FruitPresenceTracker.hpp"
#include "hardware/detail/EchoCapture.hpp"
#include "hardware/detail/UltrasonicReading.hpp"

namespace orange_sorter::application {
    // A port is bound only in a fixture/test until the production timing gate.
    // start() triggers one ping and writes the epoch at the end of TRIG.
    // stop() must drain/disable capture before returning true.
    struct EchoPort {
        void* context = nullptr;
        bool (*start)(void*, uint32_t, uint32_t&) = nullptr;
        std::optional<hardware::detail::EchoPulse> (*snapshot)(void*) = nullptr;
        bool (*stop)(void*) = nullptr;

        bool bound() const { return context && start && snapshot && stop; }
    };

    // Both acquisition paths for a chamber must use this instance sequentially.
    // There is no concurrent access contract. The driver is owned privately so
    // there is no raw driver entry point through this instance.
    class UltrasonicSampler {
    public:
        UltrasonicSampler();
        explicit UltrasonicSampler(EchoPort port);
        UltrasonicSampler(const UltrasonicSampler&) = delete;
        UltrasonicSampler& operator=(const UltrasonicSampler&) = delete;

        hardware::SizeSensorError begin();
        // No value when not due. When due this can block in pulseIn.
        std::optional<PresenceSample> tryReadPresence();
        // SizeSensor owns the initial and intra-batch waits. Always rebases the
        // guard for the next standalone ping, including failed batches.
        hardware::SizeSensorError readSize(
            const calibration::SizeCalibration& profile,
            models::SizeReading& outReading
        );

        std::optional<PresenceSample> pollCapturedPresence();
        hardware::SizeSensorError startCapturedSize(const calibration::SizeCalibration& profile);
        std::optional<hardware::SizeSensorError> pollCapturedSize(models::SizeReading& out);
        bool cancelCapture();
        bool idle() const { return owner_ == Owner::Idle; }
        bool captureReady() const { return captureReady_; }
        bool captureCleanupFailed() const { return captureCleanupFailed_; }
        std::optional<PresenceSample> lastCapturedPresence() const { return lastCapturedPresence_; }
        bool reserveForMeasurement();
        void releaseMeasurement();

    private:
        enum class Owner : uint8_t { Idle, Presence, Batch };
        uint32_t nextPingId();
        std::optional<PresenceSample> pollPing();
        hardware::SizeSensorError finishSize(hardware::SizeSensorError status);
        bool stopPing();

        hardware::SizeSensor sensor_{};
        EchoPort port_{};
        uint32_t lastReturnUs_;
        uint32_t nextPingId_ = 1;
        Owner owner_ = Owner::Idle;
        bool captureReady_ = false;
        bool captureCleanupFailed_ = false;
        std::optional<PresenceSample> lastCapturedPresence_{};
        bool measurementReserved_ = false;
        bool pingActive_ = false;
        uint32_t pingId_ = 0;
        uint32_t triggerEndUs_ = 0;
        uint32_t batchStartedUs_ = 0;
        calibration::SizeCalibration profile_{};
        hardware::detail::DistancesMm distancesMm_{};
        std::size_t captured_ = 0;
    };
}  // namespace orange_sorter::application
