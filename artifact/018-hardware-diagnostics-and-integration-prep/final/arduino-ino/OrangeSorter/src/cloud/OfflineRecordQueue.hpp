#pragma once

#include <cstddef>
#include <cstdint>

#include "../application/SortingEventLogger.hpp"
#include "../application/SortingOutcomePipeline.hpp"
#include "CloudClient.hpp"
#include "NetworkTimeService.hpp"
#include "../config/SystemConfig.hpp"
#include "../hardware/Display.hpp"

namespace orange_sorter::cloud {

// SSOT capacity reconciled with SystemConfig::kOfflineLogBufferCapacity (64 records).
inline constexpr uint16_t kOfflineQueueMaxCapacity =
    config::SystemConfig::kOfflineLogBufferCapacity;

// Explicit overflow policy:
// - RejectNewest preserves admitted FIFO records and protects an in-flight head slot
//   without silent overwrite while keeping local sorting, counters, and Serial CSV non-blocking.
enum class QueueOverflowPolicy : uint8_t {
    RejectNewest = 0
};

enum class QueueError : uint8_t {
    Ok = 0,
    InvalidConfig,
    InvalidRecord,
    DuplicateCycle,
    StaleOrOutOfOrderCycle,
    QueueFull,
    QueueEmpty,
    CloudNotConfigured,
    CloudBusy,
    HandoverRejected,
    TimingOverrun
};

// Explicit delivery / lifecycle states separating local submission from cloud ACK.
enum class RecordDeliveryState : uint8_t {
    None = 0,
    Queued,
    HandoverAccepted,
    LocallySubmitted,
    SubmissionFailed,
    DeliveryUnknown,
    DroppedOverflow
};

struct OfflineQueueConfig {
    uint16_t capacity = kOfflineQueueMaxCapacity;  // Valid range: 1 .. 64
    QueueOverflowPolicy overflowPolicy = QueueOverflowPolicy::RejectNewest;
    // Option A strict healthy tick budget (<= 4,000 us); never claims 8,000 us fault allowance.
    uint32_t maxStepDurationUs = config::SystemConfig::kHealthyTickUs;
};

// Compact, lossless per-fruit record stored in fixed-size RAM ring buffer.
// Preserves all mandatory PAS/Stage 11/Stage 13 fields verbatim without duplicating
// SortingRecord (stampedRecord is reconstructed deterministically on handover) and
// without storing historical counters/liveStatus that could overwrite latest telemetry.
struct OfflineQueuedRecord {
    application::SortingEventRecord event{};
    ResolvedTimestamp timestamp{};
};

// Explicit queue & delivery status snapshot with exact 64-bit conservation accounting:
// - Intake:   totalObservedCount == totalAdmittedCount + droppedOverflowCount
//                                 + rejectedInvalidCount + rejectedDuplicateOrStaleCount
// - Admitted: totalAdmittedCount == occupancy + locallySubmittedCount
//                                 + deduplicatedAtHandoverCount + clearedOnResetCount
// - Delivery: locallySubmittedCount == deliveryUnknownCount + confirmedDeliveryCount
struct OfflineQueueStatus {
    bool initialized = false;
    bool volatileRamOnly = true;                 // Lost on reboot/power-loss (no flash persistence)
    bool deliveryConfirmationSupported = false;  // Honest: false for standard Blynk.virtualWrite()
    QueueOverflowPolicy overflowPolicy = QueueOverflowPolicy::RejectNewest;

    uint16_t capacity = 0u;
    uint16_t occupancy = 0u;
    uint16_t headIndex = 0u;
    uint16_t tailIndex = 0u;
    uint16_t peakOccupancy = 0u;

    bool hasInFlight = false;
    uint32_t inFlightCycleId = 0u;
    bool inFlightPartialWriteSeen = false;
    RecordDeliveryState lastRecordState = RecordDeliveryState::None;

    bool hasSeenCycle = false;
    uint32_t lastAdmittedCycleId = 0u;
    uint32_t lastSeenIntakeCycleId = 0u;
    uint32_t lastSubmittedCycleId = 0u;
    uint32_t lastDroppedCycleId = 0u;

    uint64_t totalObservedCount = 0u;
    uint64_t totalAdmittedCount = 0u;
    uint64_t droppedOverflowCount = 0u;
    uint64_t rejectedInvalidCount = 0u;
    uint64_t rejectedDuplicateOrStaleCount = 0u;

    uint64_t handoverAcceptedCount = 0u;
    uint64_t handoverFailedCount = 0u;
    uint64_t locallySubmittedCount = 0u;
    uint64_t deduplicatedAtHandoverCount = 0u;
    uint64_t deliveryUnknownCount = 0u;
    uint64_t confirmedDeliveryCount = 0u;
    uint64_t partialTransmissionCount = 0u;
    uint64_t ambiguousSubmissionCount = 0u;
    uint64_t requeuedAfterLossCount = 0u;
    uint64_t clearedOnResetCount = 0u;

    bool overflowOccurred = false;
    uint32_t lastStepDurationUs = 0u;
    bool lastStepOverrun = false;
    uint32_t timingOverrunCount = 0u;
};

struct OfflineSyncStepResult {
    QueueError error = QueueError::Ok;
    CloudError lastCloudError = CloudError::Ok;
    bool observedNewEvent = false;
    bool liveStatusSynced = false;
    bool handoverSubmitted = false;
    bool recordCompletedLocally = false;
    bool deduplicatedAtHandover = false;
    bool inFlightRequeued = false;
    bool ambiguousDetected = false;
    uint32_t elapsedUs = 0u;
    bool timingOverrun = false;
};

bool validateOfflineQueueConfig(const OfflineQueueConfig& config);
// Modular rollover-safe ordering for non-zero 32-bit cycle IDs wrapping UINT32_MAX -> 1.
bool isStrictlyNewerCycleId(uint32_t candidate, uint32_t reference);
bool validateOfflineQueuedRecord(const OfflineQueuedRecord& entry);
bool validateStampedEventForQueue(const StampedEventRecord& stamped);
bool reconstructStampedEventRecord(const OfflineQueuedRecord& entry, StampedEventRecord& outStamped);

/**
 * @brief Fixed-capacity, zero-heap, RAM-only FIFO ring buffer & offline replay coordinator (Stage 15).
 *
 * Guarantees:
 * - Static capacity up to SystemConfig::kOfflineLogBufferCapacity (64 records), zero dynamic allocation.
 * - Never calls OrangeSorter::takeOutcome() (preserves Stage 12 single outcome ownership).
 * - Never blocks local sorting, counters, or Serial logging when offline or queue full.
 * - Enforces strict oldest-first FIFO replay via CloudClient::submitHandoverReplayEvent().
 * - Preserves original event timestamps (never substitutes replay time or backfills NTP).
 * - Never clobbers latest counters or latest system state with historical record values.
 * - Does NOT claim cloud delivery confirmation or cross-reboot persistence.
 */
class OfflineRecordQueue {
public:
    OfflineRecordQueue() = default;
    OfflineRecordQueue(const OfflineRecordQueue&) = delete;
    OfflineRecordQueue& operator=(const OfflineRecordQueue&) = delete;

    QueueError begin(const OfflineQueueConfig& config = {});

    // Bounded O(1) direct queue primitives.
    QueueError enqueue(const StampedEventRecord& stamped);
    QueueError enqueueParts(const application::SortingEventRecord& event,
                            const ResolvedTimestamp& timestamp);
    bool peekOldest(StampedEventRecord& outStamped) const;
    bool peekAt(uint16_t offsetFromHead, StampedEventRecord& outStamped) const;

    // Single-owner read-only observer of Stage 12 SortingOutcomePipeline + Stage 13 NetworkTimeService.
    QueueError observePipeline(const application::SortingOutcomePipeline& pipeline,
                               const NetworkTimeService& netTime);

    // Explicitly adopt a single pending event already held by CloudClient if queue space permits.
    // Non-destructive on refusal: never steals active in-flight records or drops rejected events.
    QueueError adoptPendingFromCloud(CloudClient& cloud);

    // Bounded non-blocking coordination step between SortingOutcomePipeline, NetworkTimeService,
    // this FIFO queue, and CloudClient. Never loops over backlog; sends at most 1 handover per step.
    OfflineSyncStepResult stepSync(const application::SortingOutcomePipeline& pipeline,
                                   const NetworkTimeService& netTime,
                                   CloudClient& cloud,
                                   const SystemLiveStatus& liveStatus,
                                   const MonotonicClockPort* optionalClock = nullptr);

    // Replay-only coordination step without observing a pipeline (useful for direct queue tests
    // and explicit latest-status/counter injection).
    OfflineSyncStepResult stepCloudReplay(CloudClient& cloud,
                                          const hardware::SortingCountersSnapshot& latestCounters,
                                          const SystemLiveStatus& liveStatus,
                                          const MonotonicClockPort* optionalClock = nullptr);

    // Reset queue for a new sorting session (keeps config & cumulative diagnostics; accounts dropped RAM records).
    void resetSession();
    // Full power-loss / reboot reset (clears all volatile RAM state and returns to Uninitialized).
    void reset();

    OfflineQueueStatus status() const { return status_; }
    bool isInitialized() const { return initialized_; }
    bool isEmpty() const { return status_.occupancy == 0u; }
    bool isFull() const { return initialized_ && status_.occupancy >= status_.capacity; }
    bool hasPending() const { return status_.occupancy > 0u; }
    bool hasInFlight() const { return status_.hasInFlight; }
    uint16_t occupancy() const { return status_.occupancy; }
    uint16_t capacity() const { return status_.capacity; }

private:
    enum class BlynkStatusGroup : uint8_t {
        Uninit = 0,
        Ready,
        Measuring,
        Sorting,
        Hold,
        Fault,
        Invalid
    };

    struct BlynkProjectedLiveStatus {
        BlynkStatusGroup group = BlynkStatusGroup::Invalid;
        bool allowsAuto = false;
    };

    static BlynkProjectedLiveStatus projectLiveStatus(const SystemLiveStatus& liveStatus);

    void popHeadSlot();
    QueueError observeDisplayView(const application::DisplaySyncView& view,
                                  const NetworkTimeService& netTime);
    void detectExternalCloudReset(const BlynkStatusSnapshot& cStatus);
    void recordObservedCloudState(const BlynkStatusSnapshot& cStatus);
    void syncLiveStatusIfChanged(CloudClient& cloud,
                                 const hardware::SortingCountersSnapshot& latestCounters,
                                 const SystemLiveStatus& liveStatus,
                                 bool& outSynced);
    void reconcileInFlight(const CloudClient& cloud, OfflineSyncStepResult& res);
    void tryHandoverOldest(CloudClient& cloud,
                           const hardware::SortingCountersSnapshot& latestCounters,
                           const SystemLiveStatus& liveStatus,
                           OfflineSyncStepResult& res);
    void finalizeStepTiming(const MonotonicClockPort* optionalClock,
                            uint32_t startedUs,
                            OfflineSyncStepResult& res);

    OfflineQueueConfig config_{};
    OfflineQueueStatus status_{};
    bool initialized_ = false;
    uint32_t lastObservedSnapshotVersion_ = 0u;

    bool hasPushedLiveStatus_ = false;
    hardware::SortingCountersSnapshot lastPushedCounters_{};
    BlynkProjectedLiveStatus lastPushedLiveProj_{};

    bool hasObservedCloudState_ = false;
    uint32_t lastObservedCloudSessionId_ = 0u;
    uint32_t lastObservedCloudWrites_ = 0u;
    uint32_t lastObservedCloudSubmittedCycleId_ = 0u;
    uint32_t lastObservedCloudAcceptedCycleId_ = 0u;
    uint32_t lastObservedCloudAcceptedCmds_ = 0u;
    bool lastObservedCloudStatusSyncPending_ = false;

    bool inFlightStatusSyncWasPending_ = false;
    uint32_t inFlightWritesAtHandover_ = 0u;
    uint32_t inFlightPartialFailuresAtHandover_ = 0u;
    uint32_t inFlightSubmittedEventsAtHandover_ = 0u;
    uint32_t inFlightConfirmedAtHandover_ = 0u;

    OfflineQueuedRecord slots_[kOfflineQueueMaxCapacity]{};
};

}  // namespace orange_sorter::cloud
