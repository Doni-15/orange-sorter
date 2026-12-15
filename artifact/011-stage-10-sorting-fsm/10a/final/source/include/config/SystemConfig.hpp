#pragma once

#include <cstdint>

namespace orange_sorter::config {
    /**
     * @brief System-level communication, sampling, and provisional timing contracts.
     *
     * NOTE:
     * - No color maturity RGB thresholds are defined here (must come from physical calibration
     *   on >= 9 real oranges per Soal Tahap 2 and/or AI Random Forest training).
     * - No final size boundary thresholds are locked here (must come from physical calibration
     *   on >= 9 varied oranges per Soal Tahap 3).
     * - All timing windows are provisional baselines for future non-blocking state machine design.
     */
    struct SystemConfig {
        // ------------------------------------------------------------------------
        // Serial Console & Metadata
        // ------------------------------------------------------------------------
        static constexpr uint32_t kSerialBaudRate = 115200u;      // [VERIFIED]
        static constexpr const char* kFirmwareName = "OrangeSorter";
        static constexpr const char* kFirmwarePhase = "Phase-0-Foundation";
        static constexpr const char* kHardwareRevision = "REV D-S v1.2 (EC-01)";

        // ------------------------------------------------------------------------
        // Measurement Acquisition Requirements (Official Assignment)
        // ------------------------------------------------------------------------
        static constexpr uint8_t kColorSampleCount = 10u;         // [VERIFIED] Soal Tahap 2: 10x read & average
        static constexpr uint8_t kSizeSampleCount = 5u;           // [PROVISIONAL] Multi-sample median baseline

        // Stage 5A software limits. Physical timing remains subject to bench validation.
        static constexpr uint32_t kColorBatchBudgetUs = 2000000u;
        static constexpr uint32_t kSizeBatchBudgetUs = 500000u;
        static constexpr uint32_t kSizePingIdleUs = 61000u;  // Datasheet recommends >60 ms start-to-start.
        static constexpr uint32_t kMeasurementPublicationDeadlineMs =
            (kColorBatchBudgetUs + kSizeBatchBudgetUs) / 1000u;

        // Provisional Stage 10A targets pending ESP32 timing qualification.
        static constexpr uint32_t kHealthyTickUs = 4000u;
        static constexpr uint32_t kHealthyTickGapUs = 5000u;
        static constexpr uint32_t kHeldColorFaultTickUs = 8000u;
        static constexpr uint32_t kHeldColorFaultGapUs = 10000u;
        static constexpr uint32_t kHeldColorStopResponseUs = 18000u;
        static constexpr uint16_t kTimingFixtureWireTimeoutMs = 2u;

        // ------------------------------------------------------------------------
        // Expected Physical Fruit Envelope (Design Specification — Not Calibration!)
        // ------------------------------------------------------------------------
        static constexpr float kFruitMinDiameterMm = 50.0f;       // [PROVISIONAL] Design envelope lower bound
        static constexpr float kFruitMaxDiameterMm = 90.0f;       // [PROVISIONAL] Design envelope upper bound

        // ------------------------------------------------------------------------
        // Provisional Non-Blocking Timing Contracts (Soal Tahap 4 & Architecture)
        // WARNING: Do NOT lock final timing values until physical ramp/chute tests run.
        // ------------------------------------------------------------------------
        static constexpr uint32_t kServoSettleHoldMinMs = 1000u;  // [VERIFIED] Soal Tahap 4 minimum (1-2 s)
        static constexpr uint32_t kServoSettleHoldMaxMs = 2000u;  // [VERIFIED] Soal Tahap 4 maximum (1-2 s)
        static constexpr uint32_t kServoSettleHoldNominalMs = 1200u;  // [REQUIRES PHYSICAL CALIBRATION]
        static constexpr uint16_t kServoRampStepIntervalMs = 15u; // [REQUIRES PHYSICAL CALIBRATION] Smooth non-blocking slew
        static constexpr float kServoRampStepDeg = 2.0f;          // [REQUIRES PHYSICAL CALIBRATION]

        // ------------------------------------------------------------------------
        // Offline Record Queue Capacity (RAM Ring Buffer Contract)
        // ------------------------------------------------------------------------
        static constexpr uint16_t kOfflineLogBufferCapacity = 64u;  // [PROVISIONAL] Future Phase 15 offline queue
    };
}  // namespace orange_sorter::config
