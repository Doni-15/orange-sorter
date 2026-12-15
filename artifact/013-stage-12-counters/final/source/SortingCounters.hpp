#pragma once

#include <cstdint>

#include "application/SortingEventLogger.hpp"
#include "hardware/Display.hpp"

namespace orange_sorter::application {

enum class CounterError : uint8_t {
    Ok = 0,
    InvalidEvent,
    DuplicateCycle,
    StaleOrOutOfOrderCycle,
    CounterOverflow
};

enum class CounterBucket : uint8_t {
    None = 0,
    Mentah,
    SetengahMatang,
    Matang,
    Invalid
};

// Explicit per-event accounting result.
// - confirmedExit indicates validated HC-SR04 chamber exit for this cycleId.
// - completedCycle indicates CycleDisposition::Success (full cycle completion).
// - faultAfterExit indicates CycleDisposition::Fault after confirmed chamber exit.
// - physicalArrivalConfirmed is ALWAYS false (no physical bin arrival sensors exist).
struct CounterUpdate {
    CounterBucket bucket = CounterBucket::None;
    uint32_t cycleId = 0u;
    bool counted = false;
    bool confirmedExit = false;
    bool completedCycle = false;
    bool faultAfterExit = false;
    bool physicalArrivalConfirmed = false;
};

// Cumulative session diagnostics (64-bit exact conservation across all four 32-bit buckets).
// Invariants:
// - totalAccountedCycles == confirmedExitCycles + rejectedOrFaultBeforeExitCycles
// - confirmedExitCycles == completedSuccessCycles + faultAfterExitCycles
struct CounterDiagnostics {
    uint64_t totalAccountedCycles = 0u;
    uint64_t confirmedExitCycles = 0u;
    uint64_t completedSuccessCycles = 0u;
    uint64_t faultAfterExitCycles = 0u;
    uint64_t rejectedOrFaultBeforeExitCycles = 0u;
    bool overflowDetected = false;
};

// Single owner of cumulative per-category sorting counters (zero-heap, RAM-only).
// Shares hardware::SortingCountersSnapshot as the immutable single source of truth
// for local OLED rendering and future Blynk Cloud telemetry (Stage 14).
// Note: OrangeSorter::counters() remains an inert Phase 0 stub; consumers must read
// counters exclusively from SortingCounters / SortingOutcomePipeline.
// Does NOT provide persistence across reboots or power loss.
class SortingCounters {
public:
    explicit SortingCounters(hardware::SortingCountersSnapshot initial = {});
    SortingCounters(const SortingCounters&) = delete;
    SortingCounters& operator=(const SortingCounters&) = delete;

    // Pure read-only validation and bucket classification (no state mutation).
    CounterError validateCandidate(const SortingEventRecord& event, CounterBucket& outBucket) const;

    // Atomically validate and apply one SortingEventRecord.
    // - CycleDisposition::Rejected with any gate/exit actuation flag is rejected as InvalidEvent.
    // - Category increment requires Success or Fault with a validated confirmed chamber exit
    //   on a routable target bin whose maturity and commanded guide angle match Stage 9 rules.
    // - Fault after confirmed exit counts once in the exited category (faultAfterExit=true,
    //   completedCycle=false) to prevent lost counts or double counting.
    // - Rejected or Fault before confirmed exit increments invalidCount only.
    // - Overflow saturates at UINT32_MAX, latches diagnostics_.overflowDetected=true,
    //   does not advance lastSeenCycleId_, and returns CounterOverflow without wrap-around.
    CounterError apply(const SortingEventRecord& event, CounterUpdate& outUpdate);

    void reset();

    hardware::SortingCountersSnapshot snapshot() const { return snapshot_; }
    CounterDiagnostics diagnostics() const { return diagnostics_; }
    bool hasSeenCycle() const { return hasSeenCycle_; }
    uint32_t lastSeenCycleId() const { return lastSeenCycleId_; }
    uint64_t totalCount() const {
        return static_cast<uint64_t>(snapshot_.mentahCount) +
               static_cast<uint64_t>(snapshot_.setengahMatangCount) +
               static_cast<uint64_t>(snapshot_.matangCount) +
               static_cast<uint64_t>(snapshot_.invalidCount);
    }

private:
    hardware::SortingCountersSnapshot snapshot_{};
    CounterDiagnostics diagnostics_{};
    bool hasSeenCycle_ = false;
    uint32_t lastSeenCycleId_ = 0u;
};

}  // namespace orange_sorter::application
