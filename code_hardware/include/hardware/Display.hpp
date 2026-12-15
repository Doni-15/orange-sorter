#pragma once

#include <cstdint>

#include "models/SortingRecord.hpp"

namespace orange_sorter::hardware {
    enum class DisplayError : uint8_t {
        Ok = 0,
        NotInitialized,
        DeviceNotFound,
        RenderFailed
    };

    /**
     * @brief Counters snapshot rendered identically on OLED and Blynk Cloud.
     */
    struct SortingCountersSnapshot {
        uint32_t mentahCount = 0u;
        uint32_t setengahMatangCount = 0u;
        uint32_t matangCount = 0u;
        uint32_t invalidCount = 0u;
    };

    struct DisplayClockPort {
        void* context = nullptr;
        uint32_t (*nowUs)(void*) = nullptr;
    };

    // Bounded incremental / page-sliced OLED flush telemetry (Alt-O1: 16 B chunk @ 100 kHz I2C).
    // Measured durations include SSD1306 page/column addressing, Wire TX overhead, and cleanup.
    struct IncrementalFlushStats {
        bool active = false;
        bool pending = false;
        bool preempted = false;
        uint8_t dirtyChunkCount = 0u;
        uint8_t chunksSentThisFrame = 0u;
        uint32_t totalChunksSent = 0u;
        uint32_t framesCompleted = 0u;
        uint32_t preemptCount = 0u;
        uint32_t busErrorCount = 0u;
        uint32_t lastChunkDurationUs = 0u;
        uint32_t maxChunkDurationUs = 0u;
        uint32_t frameSequence = 0u;
        uint32_t completedFrameSequence = 0u;
        bool degraded = false;
        uint32_t recoveryAttempts = 0u;
        uint32_t recoverySuccesses = 0u;
    };

    /**
     * @brief Hardware abstraction contract for the 0.96" OLED SSD1306 I2C display (0x3C).
     *
     * Responsibilities:
     * - Initialize SSD1306 (128x64) on the shared I2C bus (GPIO 21/22, address 0x3C).
     * - Render live status, RGB, diameter, maturity/size/business grade, servo position,
     *   counters, and [ONLINE]/[OFFLINE] mode from the SAME SortingRecord & counters snapshot
     *   used by Blynk Cloud consumers for Soal Tahap 5.
     * - Support quiescent full flush (showStatus / showSortingSummary) AND Option A-safe
     *   incremental 16-byte chunked flush (stage*Frame + stepIncrementalFlush, Alt-O1) using
     *   the existing Adafruit_SSD1306 1024-byte framebuffer under STD-I2C-01 single bus ownership.
     */
    class Display {
        public:
            static constexpr uint8_t kIncrementalChunkBytes = 16u;
            static constexpr uint8_t kPages = 8u;
            static constexpr uint8_t kChunksPerPage = 128u / kIncrementalChunkBytes;  // 8
            static constexpr uint8_t kTotalChunks = kPages * kChunksPerPage;          // 64
            static constexpr uint16_t kIncrementalAddrWireTimeoutMs = 2u;  // Provisional (matches TCS34725)
            static constexpr uint16_t kIncrementalDataWireTimeoutMs = 3u;  // Provisional temporary 16B data timeout
            static constexpr uint32_t kRecoveryInitialBackoffMs = 100u;
            static constexpr uint32_t kRecoveryMaxBackoffMs = 2000u;

            Display() = default;

            // Probe and initialize SSD1306 on the shared bus, then request a blank frame.
            DisplayError begin();
            bool isInitialized() const { return initialized_; }
            bool isDegraded() const { return degraded_; }
            bool wasEverInitialized() const { return everInitialized_; }

            // Quiescent full-frame blocking renderers (Hold/Fault only during armed operation).
            DisplayError showStatus(const char* title, const char* detail, bool isOnline);
            DisplayError showSortingSummary(
                const models::SortingRecord& record,
                const SortingCountersSnapshot& counters,
                bool isOnline
            );

            // Alt-O1 pure-RAM frame staging (ZERO I2C Wire transactions).
            // Computes exact 64-bit dirty chunk mask against lastSentBuffer_.
            DisplayError stageStatusFrame(const char* title, const char* detail, bool isOnline);
            DisplayError stageSortingSummaryFrame(
                const models::SortingRecord& record,
                const SortingCountersSnapshot& counters,
                bool isOnline
            );

            // Alt-O1 bounded single-chunk (16 B) I2C flush step.
            // Performs ZERO Wire transactions when sensorBusIdle == false (preempts cleanly).
            // On NACK/write/bus error, invalidates initialization without marking the failed chunk sent.
            DisplayError stepIncrementalFlush(
                bool sensorBusIdle,
                bool& outChunkSent,
                bool& outFrameCompleted,
                const DisplayClockPort* optionalClock = nullptr
            );

            // Option A-safe bounded runtime OLED recovery following a transient I2C bus error (S-07).
            // Issues AT MOST ONE short Wire transaction per safe scheduling slot (<= 15 B @ 100 kHz,
            // 2 ms RAII-restored timeout, ZERO full framebuffer dumps, exponential backoff 100..2000 ms).
            // Emits ZERO Wire traffic when !degraded_, initialized_, !sensorBusIdle, or during backoff.
            DisplayError stepRecovery(
                bool sensorBusIdle,
                uint32_t nowMs,
                const DisplayClockPort* optionalClock = nullptr
            );

            bool hasPendingIncrementalFlush() const { return dirtyChunkMask_ != 0u; }
            IncrementalFlushStats incrementalStats() const;

        private:
            DisplayError prepareFrame(bool isOnline);
            void renderStatusIntoBuffer(const char* title, const char* detail, bool isOnline);
            void renderSortingSummaryIntoBuffer(
                const models::SortingRecord& record,
                const SortingCountersSnapshot& counters,
                bool isOnline
            );
            void syncShadowAfterFullFlush();
            void recomputeDirtyMask();
            void markBusDegraded();
            static uint8_t countBits64(uint64_t mask);

            bool initialized_ = false;
            bool everInitialized_ = false;
            bool degraded_ = false;
            uint8_t recoveryStep_ = 0u;
            bool recoveryTimerArmed_ = false;
            uint32_t lastRecoveryAnchorMs_ = 0u;
            uint32_t recoveryBackoffMs_ = kRecoveryInitialBackoffMs;
            uint32_t recoveryAttempts_ = 0u;
            uint32_t recoverySuccesses_ = 0u;
            uint8_t lastSentBuffer_[1024]{};
            uint64_t dirtyChunkMask_ = 0u;
            bool flushActive_ = false;
            bool preempted_ = false;
            bool addressWindowPrepared_ = false;
            uint8_t preparedChunkIdx_ = 0u;
            uint8_t chunksSentThisFrame_ = 0u;
            uint32_t totalChunksSent_ = 0u;
            uint32_t framesCompleted_ = 0u;
            uint32_t preemptCount_ = 0u;
            uint32_t busErrorCount_ = 0u;
            uint32_t lastChunkDurationUs_ = 0u;
            uint32_t maxChunkDurationUs_ = 0u;
            uint32_t frameSequence_ = 0u;
            uint32_t completedFrameSequence_ = 0u;
        };
}  // namespace orange_sorter::hardware
