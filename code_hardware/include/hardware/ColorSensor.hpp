#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include "models/ColorReading.hpp"

namespace orange_sorter::hardware {
    enum class ColorSensorError : uint8_t {
        Ok = 0,
        NotInitialized,
        DeviceNotFound,
        ReadFailed,
        Saturated,
        InvalidCalibration
    };

    /**
     * @brief Hardware abstraction contract for the TCS34725 RGB+C color sensor.
     *
     * Responsibilities:
     * - Initialize the TCS34725 on the shared I2C bus (0x29).
     * - Provide raw 16-bit RGBC readings without embedding classification rules.
     * - Acquire an averaged batch in counts for independent white/black calibration
     *   (Soal Tahap 2: 10x reading & average).
     *
     * The raw and averaged APIs both return RGBC counts and uptime.
     */
    class ColorSensor {
        public:
            ColorSensor() = default;

            // Verify device ID and apply nominal exposure settings on the shared I2C bus.
            ColorSensorError begin();

            // Check initialization and I2C presence. A conversion may still be pending.
            bool isReady() const;

            // Fill raw RGBC and uptime on success. Each word is read separately and
            // the four words can span a conversion boundary. Errors clear the output.
            ColorSensorError readRaw(models::ColorReading& outReading);

            // Wait up to maxWaitUs for initial/pending AVALID without restarting AEN, then
            // read raw RGBC. Bus/I2C failures clear initialized_; AVALID timeout preserves it.
            ColorSensorError waitReadyAndReadRaw(models::ColorReading& outReading,
                                                 uint32_t maxWaitUs = 80'000u);

            // Synchronous, single-owner batch of 1..SystemConfig::kColorSampleCount exposures.
            // The standard measurement uses 10. On any error the output is cleared.
            // Returns averaged counts with uptime of the last sample. Physical timing
            // and AEN/AVALID behavior still require bench validation.
            ColorSensorError readAveraged(uint8_t sampleCount, models::ColorReading& outReading);

            // Single-owner cooperative path. An empty poll result means pending.
            // At most one complete Wire transaction per poll, including restore.
            ColorSensorError startAveraged(uint8_t sampleCount);
            std::optional<ColorSensorError> pollAveraged(models::ColorReading& outReading);
            void cancelAveraged();
            void abandonAveraged();
            bool batchActive() const { return batchPhase_ != BatchPhase::Idle; }
            bool initializedWithoutProbe() const { return initialized_; }
            bool batchCleanupFailed() const { return batchCleanupFailed_; }
            std::optional<ColorSensorError> batchFault() const {
                return batchStatus_ == ColorSensorError::Ok ? std::nullopt : std::optional{batchStatus_};
            }

            struct WireStep {
                uint32_t startedUs;
                uint32_t finishedUs;
                uint8_t reg;
                bool write;
                bool ok;
                bool restoring = false;
                uint32_t exposureAgeUs = 0;
            };
            std::optional<WireStep> lastWireStep() const { return lastWireStep_; }

        private:
            enum class BatchPhase : uint8_t {
                Idle, CheckAtime, CheckGain, CheckRunning, Disable, CheckDisabled,
                CheckStale, Enable, CheckFresh, ReadChannel, Restore, VerifyRestore
            };
            std::optional<ColorSensorError> failBatch(ColorSensorError status);
            ColorSensorError readFreshSample(uint32_t batchStartedUs, models::ColorReading& sample);
            
            bool initialized_ = false;
            BatchPhase batchPhase_ = BatchPhase::Idle;
            ColorSensorError batchStatus_ = ColorSensorError::Ok;
            uint32_t startedUs_ = 0;
            uint32_t readyFromUs_ = 0;
            uint32_t beforeEnableUs_ = 0;
            uint8_t requested_ = 0;
            uint8_t captured_ = 0;
            uint8_t channel_ = 0;
            bool dirty_ = false;
            bool batchCleanupFailed_ = false;
            models::ColorReading sample_{};
            std::array<uint32_t, 4> totals_{};
            std::optional<WireStep> lastWireStep_{};
    };
}  // namespace orange_sorter::hardware
