#pragma once

#include <cstdint>
#include <optional>

#include "application/OrangeSorter.hpp"
#include "application/SortingCounters.hpp"
#include "application/SortingEventLogger.hpp"
#include "hardware/Display.hpp"

namespace orange_sorter::application {

// Immutable read-only view shared by local OLED rendering and future Stage 14 Blynk telemetry.
struct DisplaySyncView {
    std::optional<SortingEventRecord> lastEvent{};
    hardware::SortingCountersSnapshot counters{};
    uint32_t snapshotVersion = 0u;
    uint32_t syncedSnapshotVersion = 0u;
    std::optional<bool> lastSyncedOnline{};
    bool dirty = false;
};

// Explicit outcome of one poll() or ingest() step.
// - consumedOutcome: true if poll() drained an outcome from OrangeSorter (or if ingest()
//   examined a caller-supplied outcome after passing config & busy preconditions).
// - logAccepted: true only when SortingEventLogger::accept() queued the outcome for TX.
//   On CounterOverflow, both counter and logger fail closed atomically (logAccepted=false,
//   counterError=CounterOverflow, logError=Ok) to preserve 1-to-1 counter/log parity.
struct PipelineStepResult {
    bool consumedOutcome = false;
    bool logAccepted = false;
    CounterError counterError = CounterError::Ok;
    CounterUpdate counterUpdate{};
    EventLogError logError = EventLogError::Ok;
    bool displayDirty = false;
};

// Single-consumer outcome coordinator uniting SortingCounters and SortingEventLogger.
// - Sole consumer of OrangeSorter::takeOutcome() (eliminates competing consumers).
// - OrangeSorter::counters() remains an inert Phase 0 all-zero stub; Stage 14/17 integrators
//   must read counters exclusively from this pipeline's single source of truth.
// - Preserves Stage 11 pending-outcome backpressure when Serial is unavailable, full,
//   or flushing partially; logger retries never re-increment counters.
// - Enforces Option A timing (006-10a-timing-decision.md) for full ~92 ms OLED I2C flushes:
//   permitted ONLY in non-running, bus-quiescent states (Hold, or Fault with sensorBusIdle=true).
//   Armed Idle (<=4 ms tick / <=5 ms gap) forbids full blocking OLED flushes; future armed
//   live display updates must consume displayView() via sliced I2C transactions under T03/T07.
// - Zero heap allocation; RAM-only session state (no cross-reboot persistence).
class SortingOutcomePipeline {
public:
    explicit SortingOutcomePipeline(
        SerialOutputPort sink,
        EventLoggerConfig logConfig = {},
        hardware::SortingCountersSnapshot initialCounters = {}
    );
    SortingOutcomePipeline(const SortingOutcomePipeline&) = delete;
    SortingOutcomePipeline& operator=(const SortingOutcomePipeline&) = delete;

    // Non-blocking poll of OrangeSorter: drains pending log bytes first without touching
    // counters or takeOutcome(), and only takes an outcome when the sink can accept bytes.
    PipelineStepResult poll(OrangeSorter& sorter);

    // Direct single-outcome ingestion through the exact same atomic counter+logger path.
    PipelineStepResult ingest(const CycleOutcome& outcome);

    // Bounded non-blocking logger flush without touching counters or OrangeSorter.
    EventLogError pumpLogger();

    // Explicit operator recovery to drop an untransmittable pending log buffer without
    // losing already-accounted counts or re-opening duplicate cycle acceptance.
    void discardPendingLog();

    // Atomic session reset for counters, logger, and display sync state.
    // Call before reusing this pipeline with a reconstructed/restarted OrangeSorter.
    void resetSession();

    // Option A full-frame OLED flush guard (~92 ms @ 100 kHz):
    // True ONLY when sensorBusIdle is true AND state is Hold or Fault (non-running states).
    // Armed Idle and all active/rehoming states MUST return false.
    static bool canFlushFullDisplay(SystemState state, bool sensorBusIdle);

    // Option A incremental 16-byte chunked OLED flush guard (Alt-O1):
    // True ONLY when sensorBusIdle is true AND state is Idle, Hold, or Fault.
    // All active sensing/actuation/rehoming phases MUST return false.
    static bool canStepIncrementalDisplay(SystemState state, bool sensorBusIdle);

    // Flush the latest SortingRecord + SortingCountersSnapshot to read-only Display when
    // (displayDirty || online indicator changed) AND canFlushFullDisplay(sorterState, sensorBusIdle).
    // Never mutates counters or logger on display failure.
    hardware::DisplayError syncDisplayIfAllowed(
        hardware::Display& display,
        SystemState sorterState,
        bool sensorBusIdle,
        bool isOnline,
        bool& outFlushed
    );

    // Stage latest SortingRecord + SortingCountersSnapshot into RAM framebuffer and advance
    // at most ONE 16-byte I2C chunk when canStepIncrementalDisplay(sorterState, sensorBusIdle).
    // Preempts cleanly with ZERO Wire traffic if fruit arrival / acquisition starts.
    hardware::DisplayError syncDisplayIncremental(
        hardware::Display& display,
        SystemState sorterState,
        bool sensorBusIdle,
        bool isOnline,
        bool& outChunkSent,
        bool& outFrameCompleted,
        const hardware::DisplayClockPort* optionalClock = nullptr
    );

    // Explicit invalidation hook so external OLED frames (e.g. FaultSupervisor banners or
    // Display::begin() re-init) force live summary re-staging on next syncDisplayIncremental().
    void invalidateDisplayStage();

    hardware::SortingCountersSnapshot countersSnapshot() const { return counters_.snapshot(); }
    CounterDiagnostics counterDiagnostics() const { return counters_.diagnostics(); }
    DisplaySyncView displayView() const {
        return {lastEvent_, counters_.snapshot(), snapshotVersion_, syncedSnapshotVersion_,
                lastSyncedOnline_, displayDirty_};
    }
    const SortingCounters& counters() const { return counters_; }
    const SortingEventLogger& logger() const { return logger_; }
    bool hasPendingLog() const { return logger_.hasPending(); }

private:
    SerialOutputPort sink_{};
    EventLoggerConfig logConfig_{};
    SortingCounters counters_{};
    SortingEventLogger logger_;
    std::optional<SortingEventRecord> lastEvent_{};
    uint32_t snapshotVersion_ = 0u;
    uint32_t syncedSnapshotVersion_ = 0u;
    uint32_t stagedSnapshotVersion_ = 0u;
    uint32_t lastStagedDisplayFrameSeq_ = 0u;
    bool hasStagedDisplayFrame_ = false;
    std::optional<bool> lastSyncedOnline_{};
    std::optional<bool> stagedOnline_{};
    bool displayDirty_ = false;
};

}  // namespace orange_sorter::application
