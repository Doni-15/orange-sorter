#pragma once

#include <cstdint>

#include "calibration/Ec01Diameter.hpp"
#include "models/SizeReading.hpp"

namespace orange_sorter::hardware {
    enum class SizeSensorError : uint8_t {
        Ok = 0,
        NotInitialized,
        EchoTimeout,
        OutOfRange,
        BelowDeadZone
    };

    /**
     * @brief Hardware abstraction contract for the HC-SR04 ultrasonic size sensor.
     *
     * Responsibilities:
     * - Configure TRIG (GPIO 5) and ECHO (GPIO 18 via the approved ECHO divider).
     * - Acquire bounded-timeout raw ultrasonic distance measurements in millimeters (mm).
     * - Estimate fruit diameter from a median distance and an explicit EC-01 profile.
     *
     * Stage 2 provides raw distance. Stage 5 owns calibrated size acquisition.
     */
    class SizeSensor {
        public:
            SizeSensor() = default;

            // Configure TRIG as OUTPUT and drive it LOW, then configure ECHO as INPUT.
            // This establishes idle after setup. GPIO 5 cold boot requires a bench check.
            SizeSensorError begin();

            // Read one raw distance in mm. All errors clear outDistanceMm to 0.0f.
            // Synchronous nominal budget is 30.012 ms plus overhead and scheduling jitter.
            // The caller schedules non-overlapping pings with a validated start-to-start
            // interval, including after errors. A failed read allows a later retry.
            SizeSensorError readDistanceMm(float& outDistanceMm);

            // Enforce >= SystemConfig::kSizePingIdleUs reverberation guard after any previous
            // ping completion (including errors and uint32_t micros rollover) before triggering.
            SizeSensorError readDistanceMmGuarded(float& outDistanceMm);

            // Record completion of an ultrasonic ping issued via another owner (e.g. UltrasonicSampler).
            void noteExternalPingCompleted();

            // No default physical profile is approved. Returns OutOfRange after init without a ping.
            SizeSensorError readSize(models::SizeReading& outReading);
            // Bounded synchronous batch. On success rawDistanceMm is the median of five
            // pings and capturedAtMs is the final ping uptime. Every error clears the output.
            // The caller schedules any subsequent standalone readDistanceMm() after a batch.
            SizeSensorError readSize(const calibration::SizeCalibration& profile, models::SizeReading& outReading);

        private:
            bool initialized_ = false;
            bool hasLastPing_ = false;
            uint32_t lastPingEndUs_ = 0u;
    };
}  // namespace orange_sorter::hardware
