#include "cloud/OfflineRecordQueue.hpp"

#include <cmath>
#include <cstring>
#include <limits>

namespace orange_sorter::cloud {
namespace {

constexpr uint32_t kHalfU32 = static_cast<uint32_t>(std::numeric_limits<int32_t>::max());

bool isAsciiDigit(char ch) {
    return ch >= '0' && ch <= '9';
}

// Bounded check for "YYYY-MM-DD HH:MM:SS" (never calls unbounded std::strlen on untrusted buffers).
bool isValidLocalIsoTimestamp(const char (&buf)[24]) {
    if (buf[19] != '\0') {
        return false;
    }
    for (std::size_t i = 0u; i < 19u; ++i) {
        if (i == 4u || i == 7u) {
            if (buf[i] != '-') return false;
        } else if (i == 10u) {
            if (buf[i] != ' ') return false;
        } else if (i == 13u || i == 16u) {
            if (buf[i] != ':') return false;
        } else {
            if (!isAsciiDigit(buf[i])) return false;
        }
    }
    return true;
}

bool validateTimestampForEvent(const application::SortingEventRecord& ev, const ResolvedTimestamp& ts) {
    if (ts.eventUptimeMs != ev.record.uptimeMs) {
        return false;
    }
    if (ts.source == TimestampSource::UptimeOnly) {
        return ts.utcEpochSec == 0 &&
               ts.utcIso8601[0] == '\0' &&
               ts.localIso[0] == '\0';
    }
    if (ts.source == TimestampSource::WallClockUtcSynced ||
        ts.source == TimestampSource::WallClockHoldover) {
        return isValidEpochUtcSec(ts.utcEpochSec) &&
               isValidLocalIsoTimestamp(ts.localIso);
    }
    return false;
}

bool countersEqual(const hardware::SortingCountersSnapshot& a,
                   const hardware::SortingCountersSnapshot& b) {
    return a.mentahCount == b.mentahCount &&
           a.setengahMatangCount == b.setengahMatangCount &&
           a.matangCount == b.matangCount &&
           a.invalidCount == b.invalidCount;
}

bool isCloudInitialized(const BlynkStatusSnapshot& cStatus) {
    return cStatus.blynkState != BlynkConnectionState::Uninitialized &&
           cStatus.blynkState != BlynkConnectionState::ConfigInvalid;
}

}  // namespace

bool validateOfflineQueueConfig(const OfflineQueueConfig& config) {
    if (config.capacity == 0u || config.capacity > kOfflineQueueMaxCapacity) {
        return false;
    }
    if (config.overflowPolicy != QueueOverflowPolicy::RejectNewest) {
        return false;
    }
    if (config.maxStepDurationUs == 0u ||
        config.maxStepDurationUs > config::SystemConfig::kHealthyTickUs) {
        return false;
    }
    return true;
}

bool isStrictlyNewerCycleId(uint32_t candidate, uint32_t reference) {
    if (candidate == 0u || reference == 0u) {
        return false;
    }
    const uint32_t delta = candidate - reference;
    return delta != 0u && delta <= kHalfU32;
}

bool validateOfflineQueuedRecord(const OfflineQueuedRecord& entry) {
    const auto& ev = entry.event;
    if (application::validateEventRecord(ev) != application::EventLogError::Ok) {
        return false;
    }
    // Fail-closed parity with Stage 12 counters: Rejected cycles must never assert gate release/exit.
    if (ev.disposition == application::CycleDisposition::Rejected &&
        (ev.openAccepted || ev.commandedOpen || ev.chamberExit)) {
        return false;
    }
    if (ev.hasSize) {
        const float mm = ev.record.measurement.size.estimatedDiameterMm;
        if (!ev.record.measurement.size.valid || !std::isfinite(mm) || mm <= 0.0f || mm > kMaxBlynkDiameterMm) {
            return false;
        }
    }
    if (ev.hasColor && !ev.record.measurement.color.valid) {
        return false;
    }
    if (ev.hasGuideCommandDeg) {
        const float deg = ev.record.servoS2AngleDeg;
        if (!std::isfinite(deg) || deg < -180.0f || deg > 180.0f) {
            return false;
        }
    }
    return validateTimestampForEvent(ev, entry.timestamp);
}

bool validateStampedEventForQueue(const StampedEventRecord& stamped) {
    OfflineQueuedRecord entry{};
    entry.event = stamped.stage11Event;
    entry.timestamp = stamped.timestamp;
    return validateOfflineQueuedRecord(entry);
}

bool reconstructStampedEventRecord(const OfflineQueuedRecord& entry, StampedEventRecord& outStamped) {
    static_assert(sizeof(models::SortingRecord::timestampIso) == sizeof(ResolvedTimestamp::localIso),
                  "SortingRecord::timestampIso and ResolvedTimestamp::localIso sizes must match");
    outStamped = {};
    if (!validateOfflineQueuedRecord(entry)) {
        return false;
    }
    outStamped.stage11Event = entry.event;
    outStamped.stampedRecord = entry.event.record;
    std::memcpy(outStamped.stampedRecord.timestampIso,
                entry.timestamp.localIso,
                sizeof(outStamped.stampedRecord.timestampIso));
    outStamped.timestamp = entry.timestamp;
    return true;
}

OfflineRecordQueue::BlynkProjectedLiveStatus OfflineRecordQueue::projectLiveStatus(
    const SystemLiveStatus& liveStatus) {
    BlynkProjectedLiveStatus proj{};
    proj.allowsAuto = liveStatus.safetyGates.allowsAutoSorting();
    switch (liveStatus.sorterState) {
        case application::SystemState::Uninitialized:
            proj.group = BlynkStatusGroup::Uninit;
            break;
        case application::SystemState::Idle:
            proj.group = BlynkStatusGroup::Ready;
            break;
        case application::SystemState::FruitDetected:
        case application::SystemState::Measuring:
        case application::SystemState::Classifying:
            proj.group = BlynkStatusGroup::Measuring;
            break;
        case application::SystemState::PositioningGuide:
        case application::SystemState::GuideSettling:
        case application::SystemState::ReleasingFruit:
        case application::SystemState::WaitingSettle:
        case application::SystemState::ClosingGate:
        case application::SystemState::WaitingClearance:
        case application::SystemState::ReturningGuide:
        case application::SystemState::LoggingAndReset:
            proj.group = BlynkStatusGroup::Sorting;
            break;
        case application::SystemState::Hold:
            proj.group = BlynkStatusGroup::Hold;
            break;
        case application::SystemState::Fault:
            proj.group = BlynkStatusGroup::Fault;
            break;
        default:
            proj.group = BlynkStatusGroup::Invalid;
            break;
    }
    return proj;
}

void OfflineRecordQueue::reset() {
    config_ = {};
    status_ = {};
    initialized_ = false;
    lastObservedSnapshotVersion_ = 0u;
    hasPushedLiveStatus_ = false;
    lastPushedCounters_ = {};
    lastPushedLiveProj_ = {};
    hasObservedCloudState_ = false;
    lastObservedCloudSessionId_ = 0u;
    lastObservedCloudWrites_ = 0u;
    lastObservedCloudSubmittedCycleId_ = 0u;
    lastObservedCloudAcceptedCycleId_ = 0u;
    lastObservedCloudAcceptedCmds_ = 0u;
    lastObservedCloudStatusSyncPending_ = false;
    inFlightStatusSyncWasPending_ = false;
    inFlightWritesAtHandover_ = 0u;
    inFlightPartialFailuresAtHandover_ = 0u;
    inFlightSubmittedEventsAtHandover_ = 0u;
    inFlightConfirmedAtHandover_ = 0u;
    for (uint16_t i = 0u; i < kOfflineQueueMaxCapacity; ++i) {
        slots_[i] = {};
    }
}

void OfflineRecordQueue::resetSession() {
    if (!initialized_) {
        return;
    }
    status_.clearedOnResetCount += static_cast<uint64_t>(status_.occupancy);
    for (uint16_t i = 0u; i < status_.capacity; ++i) {
        slots_[i] = {};
    }
    status_.occupancy = 0u;
    status_.headIndex = 0u;
    status_.tailIndex = 0u;
    status_.hasInFlight = false;
    status_.inFlightCycleId = 0u;
    status_.inFlightPartialWriteSeen = false;
    status_.lastRecordState = RecordDeliveryState::None;
    status_.hasSeenCycle = false;
    status_.lastAdmittedCycleId = 0u;
    status_.lastSeenIntakeCycleId = 0u;
    lastObservedSnapshotVersion_ = 0u;
    hasPushedLiveStatus_ = false;
    inFlightStatusSyncWasPending_ = false;
    inFlightWritesAtHandover_ = 0u;
    inFlightPartialFailuresAtHandover_ = 0u;
    inFlightSubmittedEventsAtHandover_ = 0u;
    inFlightConfirmedAtHandover_ = 0u;
}

QueueError OfflineRecordQueue::begin(const OfflineQueueConfig& config) {
    reset();
    if (!validateOfflineQueueConfig(config)) {
        return QueueError::InvalidConfig;
    }
    config_ = config;
    initialized_ = true;
    status_.initialized = true;
    status_.volatileRamOnly = true;
    status_.deliveryConfirmationSupported = false;
    status_.overflowPolicy = config.overflowPolicy;
    status_.capacity = config.capacity;
    return QueueError::Ok;
}

QueueError OfflineRecordQueue::enqueueParts(const application::SortingEventRecord& event,
                                            const ResolvedTimestamp& timestamp) {
    if (!initialized_) {
        return QueueError::InvalidConfig;
    }
    ++status_.totalObservedCount;

    OfflineQueuedRecord candidate{};
    candidate.event = event;
    candidate.timestamp = timestamp;
    if (!validateOfflineQueuedRecord(candidate)) {
        ++status_.rejectedInvalidCount;
        return QueueError::InvalidRecord;
    }

    const uint32_t cid = event.record.sequenceId;
    if (status_.hasSeenCycle) {
        if (cid == status_.lastSeenIntakeCycleId) {
            ++status_.rejectedDuplicateOrStaleCount;
            return QueueError::DuplicateCycle;
        }
        if (!isStrictlyNewerCycleId(cid, status_.lastSeenIntakeCycleId)) {
            ++status_.rejectedDuplicateOrStaleCount;
            return QueueError::StaleOrOutOfOrderCycle;
        }
    }

    if (status_.occupancy >= status_.capacity) {
        // Explicit RejectNewest policy: never overwrite admitted FIFO records or an in-flight head.
        status_.hasSeenCycle = true;
        status_.lastSeenIntakeCycleId = cid;
        status_.lastDroppedCycleId = cid;
        status_.overflowOccurred = true;
        ++status_.droppedOverflowCount;
        status_.lastRecordState = RecordDeliveryState::DroppedOverflow;
        return QueueError::QueueFull;
    }

    slots_[status_.tailIndex] = candidate;
    status_.tailIndex = static_cast<uint16_t>((status_.tailIndex + 1u) % status_.capacity);
    ++status_.occupancy;
    if (status_.occupancy > status_.peakOccupancy) {
        status_.peakOccupancy = status_.occupancy;
    }
    status_.hasSeenCycle = true;
    status_.lastSeenIntakeCycleId = cid;
    status_.lastAdmittedCycleId = cid;
    ++status_.totalAdmittedCount;
    status_.lastRecordState = RecordDeliveryState::Queued;
    return QueueError::Ok;
}

QueueError OfflineRecordQueue::enqueue(const StampedEventRecord& stamped) {
    return enqueueParts(stamped.stage11Event, stamped.timestamp);
}

bool OfflineRecordQueue::peekOldest(StampedEventRecord& outStamped) const {
    return peekAt(0u, outStamped);
}

bool OfflineRecordQueue::peekAt(uint16_t offsetFromHead, StampedEventRecord& outStamped) const {
    outStamped = {};
    if (!initialized_ || offsetFromHead >= status_.occupancy) {
        return false;
    }
    const uint16_t idx = static_cast<uint16_t>((status_.headIndex + offsetFromHead) % status_.capacity);
    return reconstructStampedEventRecord(slots_[idx], outStamped);
}

QueueError OfflineRecordQueue::observeDisplayView(const application::DisplaySyncView& view,
                                                  const NetworkTimeService& netTime) {
    if (!initialized_) {
        return QueueError::InvalidConfig;
    }
    if (!view.lastEvent.has_value() || view.snapshotVersion == lastObservedSnapshotVersion_) {
        return QueueError::Ok;
    }

    ResolvedTimestamp ts{};
    const uint32_t uptimeMs = view.lastEvent->record.uptimeMs;
    const auto timeError = netTime.resolveEventTimestamp(uptimeMs, ts);
    if (timeError == NetworkError::NotInitialized) {
        // Local intake is also available when WiFi/NTP use empty or invalid configuration.
        ts = {};
        ts.eventUptimeMs = uptimeMs;
    } else if (timeError != NetworkError::Ok) {
        return QueueError::InvalidRecord;
    }

    const auto err = enqueueParts(*view.lastEvent, ts);
    if (err != QueueError::InvalidConfig) {
        // Advance snapshotVersion for every observed pipeline outcome (including QueueFull & InvalidRecord)
        // so high-frequency polling never double-counts the same snapshot.
        lastObservedSnapshotVersion_ = view.snapshotVersion;
    }
    return err;
}

QueueError OfflineRecordQueue::observePipeline(const application::SortingOutcomePipeline& pipeline,
                                               const NetworkTimeService& netTime) {
    if (!initialized_) {
        return QueueError::InvalidConfig;
    }
    const auto view = pipeline.displayView();
    return observeDisplayView(view, netTime);
}

QueueError OfflineRecordQueue::adoptPendingFromCloud(CloudClient& cloud) {
    if (!initialized_) {
        return QueueError::InvalidConfig;
    }
    // Never steal our own active in-flight record back out of CloudClient.
    if (status_.hasInFlight) {
        return QueueError::CloudBusy;
    }
    if (!cloud.hasPendingEvent()) {
        return QueueError::QueueEmpty;
    }
    if (status_.occupancy >= status_.capacity) {
        return QueueError::QueueFull;
    }

    // Non-destructive pre-check against CloudClient's accepted cycleId before taking ownership.
    const auto cStatus = cloud.status();
    if (status_.hasSeenCycle && cStatus.lastAcceptedCycleId != 0u) {
        if (cStatus.lastAcceptedCycleId == status_.lastSeenIntakeCycleId) {
            return QueueError::DuplicateCycle;
        }
        if (!isStrictlyNewerCycleId(cStatus.lastAcceptedCycleId, status_.lastSeenIntakeCycleId)) {
            return QueueError::StaleOrOutOfOrderCycle;
        }
    }

    const auto handed = cloud.takePendingEventForStage15Handover();
    if (!handed.has_value()) {
        return QueueError::QueueEmpty;
    }
    const auto err = enqueue(handed->stamped);
    if (err != QueueError::Ok) {
        // Restore pending event to CloudClient if enqueue rejected it (strictly non-destructive on refusal).
        (void)cloud.submitHandoverReplayEvent(*handed);
    }
    return err;
}

void OfflineRecordQueue::popHeadSlot() {
    if (status_.occupancy == 0u || status_.capacity == 0u) {
        return;
    }
    slots_[status_.headIndex] = {};
    status_.headIndex = static_cast<uint16_t>((status_.headIndex + 1u) % status_.capacity);
    --status_.occupancy;
}

void OfflineRecordQueue::detectExternalCloudReset(const BlynkStatusSnapshot& cStatus) {
    if (!isCloudInitialized(cStatus)) {
        hasPushedLiveStatus_ = false;
        hasObservedCloudState_ = false;
        return;
    }
    if (hasObservedCloudState_) {
        const bool directReinit = (cStatus.submittedWriteCount < lastObservedCloudWrites_);
        const bool newSession = (cStatus.activeSessionId != 0u &&
                                 cStatus.activeSessionId != lastObservedCloudSessionId_);
        const bool sessionCycleCleared =
            (cStatus.lastSubmittedCycleId == 0u && lastObservedCloudSubmittedCycleId_ != 0u) ||
            (cStatus.lastAcceptedCycleId == 0u && lastObservedCloudAcceptedCycleId_ != 0u);
        const bool unexpectedStatusSyncReset =
            cStatus.blynkConnected &&
            !lastObservedCloudStatusSyncPending_ &&
            cStatus.statusSyncPending &&
            (cStatus.acceptedCommandCount == lastObservedCloudAcceptedCmds_);
        if (directReinit || newSession || sessionCycleCleared || unexpectedStatusSyncReset) {
            hasPushedLiveStatus_ = false;
        }
    }
}

void OfflineRecordQueue::recordObservedCloudState(const BlynkStatusSnapshot& cStatus) {
    hasObservedCloudState_ = isCloudInitialized(cStatus);
    if (!hasObservedCloudState_) {
        lastObservedCloudSessionId_ = 0u;
        lastObservedCloudWrites_ = 0u;
        lastObservedCloudSubmittedCycleId_ = 0u;
        lastObservedCloudAcceptedCycleId_ = 0u;
        lastObservedCloudAcceptedCmds_ = 0u;
        lastObservedCloudStatusSyncPending_ = false;
        return;
    }
    lastObservedCloudSessionId_ = cStatus.activeSessionId;
    lastObservedCloudWrites_ = cStatus.submittedWriteCount;
    lastObservedCloudSubmittedCycleId_ = cStatus.lastSubmittedCycleId;
    lastObservedCloudAcceptedCycleId_ = cStatus.lastAcceptedCycleId;
    lastObservedCloudAcceptedCmds_ = cStatus.acceptedCommandCount;
    lastObservedCloudStatusSyncPending_ = cStatus.statusSyncPending;
}

void OfflineRecordQueue::syncLiveStatusIfChanged(CloudClient& cloud,
                                                 const hardware::SortingCountersSnapshot& latestCounters,
                                                 const SystemLiveStatus& liveStatus,
                                                 bool& outSynced) {
    outSynced = false;
    const auto cStatus = cloud.status();
    if (!isCloudInitialized(cStatus)) {
        hasPushedLiveStatus_ = false;
        return;
    }

    const auto curProj = projectLiveStatus(liveStatus);
    const bool firstPush = !hasPushedLiveStatus_;
    const bool liveChanged = firstPush ||
                             curProj.group != lastPushedLiveProj_.group ||
                             curProj.allowsAuto != lastPushedLiveProj_.allowsAuto;
    const bool cntChanged = firstPush || !countersEqual(latestCounters, lastPushedCounters_);
    if (!liveChanged && !cntChanged) {
        return;
    }

    // Urgent safety transitions preempt active statusSync or in-flight event batches immediately.
    const bool urgentLive =
        liveChanged &&
        (curProj.group == BlynkStatusGroup::Fault ||
         curProj.group == BlynkStatusGroup::Hold ||
         (hasPushedLiveStatus_ && lastPushedLiveProj_.allowsAuto && !curProj.allowsAuto));

    // When offline (!blynkConnected), CloudClient::updateLiveStatus() does zero I/O and never
    // triggers statusSyncPending: update immediately so latestCounters_ is exact on reconnect.
    // When online:
    // - firstPush always syncs once so CloudClient::latestCounters_ can never stay stale (C-01/I-01).
    // - Routine counter or non-urgent state changes (e.g., READY <-> MEASURING <-> SORTING) wait
    //   for any active statusSync or in-flight batch to finish, eliminating livelock & starvation (C-02).
    if (cStatus.blynkConnected && !firstPush && !urgentLive &&
        (cStatus.statusSyncPending || status_.hasInFlight)) {
        return;
    }

    if (cloud.updateLiveStatus(latestCounters, liveStatus) == CloudError::Ok) {
        lastPushedCounters_ = latestCounters;
        lastPushedLiveProj_ = curProj;
        hasPushedLiveStatus_ = true;
        outSynced = true;
    }
}

void OfflineRecordQueue::reconcileInFlight(const CloudClient& cloud, OfflineSyncStepResult& res) {
    const auto cStatus = cloud.status();
    status_.deliveryConfirmationSupported = cStatus.deliveryConfirmationSupported;

    if (!status_.hasInFlight) {
        return;
    }

    if (cStatus.statusSyncPending) {
        // Priority-1 statusSync is active: failures or writes here belong to statusSync, NOT this event.
        inFlightPartialFailuresAtHandover_ = cStatus.partialBatchFailureCount;
        inFlightStatusSyncWasPending_ = true;
        if (cStatus.hasPendingEvent) {
            inFlightWritesAtHandover_ = cStatus.submittedWriteCount;
            return;
        }
    } else if (inFlightStatusSyncWasPending_) {
        // statusSyncPending transitioned true -> false.
        // Under maxWritesPerTick == 1, at most 1 write was the 5th (final) pin of statusSync itself.
        inFlightStatusSyncWasPending_ = false;
        if (cStatus.hasPendingEvent) {
            if (cStatus.submittedWriteCount <= inFlightWritesAtHandover_ + 1u) {
                inFlightWritesAtHandover_ = cStatus.submittedWriteCount;
                inFlightPartialFailuresAtHandover_ = cStatus.partialBatchFailureCount;
                return;
            }
            // More than 1 write elapsed across the transition: at least 1 pin of the event was sent.
            status_.inFlightPartialWriteSeen = true;
            if (cStatus.partialBatchFailureCount > inFlightPartialFailuresAtHandover_) {
                status_.partialTransmissionCount +=
                    static_cast<uint64_t>(cStatus.partialBatchFailureCount - inFlightPartialFailuresAtHandover_);
                inFlightPartialFailuresAtHandover_ = cStatus.partialBatchFailureCount;
            }
            return;
        }
    } else {
        if (cStatus.partialBatchFailureCount > inFlightPartialFailuresAtHandover_) {
            status_.partialTransmissionCount +=
                static_cast<uint64_t>(cStatus.partialBatchFailureCount - inFlightPartialFailuresAtHandover_);
            inFlightPartialFailuresAtHandover_ = cStatus.partialBatchFailureCount;
            status_.inFlightPartialWriteSeen = true;
        }
        if (cStatus.hasPendingEvent) {
            if (cStatus.submittedWriteCount > inFlightWritesAtHandover_) {
                status_.inFlightPartialWriteSeen = true;
            }
            return;
        }
    }

    // CloudClient no longer holds pendingEvent_. Distinguish completed local submission from loss/reset.
    inFlightStatusSyncWasPending_ = false;
    const bool completedLocally =
        (cStatus.lastSubmittedCycleId == status_.inFlightCycleId) &&
        (cStatus.submittedEventCount != inFlightSubmittedEventsAtHandover_);

    if (completedLocally) {
        const uint32_t doneCid = status_.inFlightCycleId;
        popHeadSlot();
        status_.hasInFlight = false;
        status_.inFlightCycleId = 0u;
        status_.inFlightPartialWriteSeen = false;
        status_.lastSubmittedCycleId = doneCid;
        ++status_.locallySubmittedCount;
        if (cStatus.confirmedDeliveryCount != inFlightConfirmedAtHandover_) {
            ++status_.confirmedDeliveryCount;
            status_.lastRecordState = RecordDeliveryState::LocallySubmitted;
        } else {
            ++status_.deliveryUnknownCount;
            status_.lastRecordState = RecordDeliveryState::DeliveryUnknown;
        }
        res.recordCompletedLocally = true;
    } else {
        // Pending event disappeared before local completion (e.g. external CloudClient::reset/resetSession/discard).
        // Preserve head slot in FIFO ring buffer (ZERO silent drop!) and force live status resync (I-01).
        status_.hasInFlight = false;
        status_.inFlightCycleId = 0u;
        hasPushedLiveStatus_ = false;
        ++status_.requeuedAfterLossCount;
        res.inFlightRequeued = true;
        if (status_.inFlightPartialWriteSeen) {
            ++status_.ambiguousSubmissionCount;
            res.ambiguousDetected = true;
        }
        status_.inFlightPartialWriteSeen = false;
        status_.lastRecordState = RecordDeliveryState::Queued;
    }
}

void OfflineRecordQueue::tryHandoverOldest(CloudClient& cloud,
                                           const hardware::SortingCountersSnapshot& latestCounters,
                                           const SystemLiveStatus& liveStatus,
                                           OfflineSyncStepResult& res) {
    if (status_.hasInFlight || status_.occupancy == 0u) {
        return;
    }

    const auto cStatus = cloud.status();
    if (!isCloudInitialized(cStatus)) {
        if (res.error == QueueError::Ok) {
            res.error = QueueError::CloudNotConfigured;
        }
        return;
    }
    if (!cStatus.blynkConnected || cStatus.statusSyncPending) {
        return;
    }
    if (cStatus.hasPendingEvent) {
        if (res.error == QueueError::Ok) {
            res.error = QueueError::CloudBusy;
        }
        return;
    }

    // Reconstruct PendingCloudEvent with ORIGINAL event & timestamp, but LATEST counters & liveStatus
    // so historical replay NEVER overwrites current system state or cumulative counters.
    PendingCloudEvent handedEvent{};
    if (!reconstructStampedEventRecord(slots_[status_.headIndex], handedEvent.stamped)) {
        ++status_.handoverFailedCount;
        status_.lastRecordState = RecordDeliveryState::SubmissionFailed;
        if (res.error == QueueError::Ok) {
            res.error = QueueError::InvalidRecord;
        }
        return;
    }
    handedEvent.counters = latestCounters;
    handedEvent.liveStatus = liveStatus;

    const CloudError err = cloud.submitHandoverReplayEvent(handedEvent);
    res.lastCloudError = err;

    if (err == CloudError::Ok) {
        const auto afterStatus = cloud.status();
        status_.hasInFlight = true;
        status_.inFlightCycleId = slots_[status_.headIndex].event.record.sequenceId;
        status_.inFlightPartialWriteSeen = false;
        inFlightStatusSyncWasPending_ = afterStatus.statusSyncPending;
        inFlightWritesAtHandover_ = afterStatus.submittedWriteCount;
        inFlightPartialFailuresAtHandover_ = afterStatus.partialBatchFailureCount;
        inFlightSubmittedEventsAtHandover_ = afterStatus.submittedEventCount;
        inFlightConfirmedAtHandover_ = afterStatus.confirmedDeliveryCount;
        ++status_.handoverAcceptedCount;
        status_.lastRecordState = RecordDeliveryState::HandoverAccepted;
        res.handoverSubmitted = true;
    } else if (err == CloudError::DuplicateEvent) {
        // Already submitted to CloudClient previously outside this queue: dequeue to avoid deadlock
        // while keeping honest deduplicated accounting separate from locallySubmittedCount.
        popHeadSlot();
        ++status_.deduplicatedAtHandoverCount;
        res.deduplicatedAtHandover = true;
    } else if (err == CloudError::PendingEventBusy) {
        if (res.error == QueueError::Ok) {
            res.error = QueueError::CloudBusy;
        }
    } else {
        ++status_.handoverFailedCount;
        status_.lastRecordState = RecordDeliveryState::SubmissionFailed;
        if (res.error == QueueError::Ok) {
            res.error = QueueError::HandoverRejected;
        }
    }
}

void OfflineRecordQueue::finalizeStepTiming(const MonotonicClockPort* optionalClock,
                                            uint32_t startedUs,
                                            OfflineSyncStepResult& res) {
    if (!optionalClock || !optionalClock->bound()) {
        return;
    }
    const uint32_t elapsedUs = optionalClock->nowUs(optionalClock->context) - startedUs;
    status_.lastStepDurationUs = elapsedUs;
    status_.lastStepOverrun = (elapsedUs > config_.maxStepDurationUs);
    res.elapsedUs = elapsedUs;
    res.timingOverrun = status_.lastStepOverrun;
    if (status_.lastStepOverrun) {
        ++status_.timingOverrunCount;
        res.error = QueueError::TimingOverrun;
    }
}

OfflineSyncStepResult OfflineRecordQueue::stepCloudReplay(CloudClient& cloud,
                                                          const hardware::SortingCountersSnapshot& latestCounters,
                                                          const SystemLiveStatus& liveStatus,
                                                          const MonotonicClockPort* optionalClock) {
    OfflineSyncStepResult res{};
    if (!initialized_) {
        res.error = QueueError::InvalidConfig;
        return res;
    }

    const uint32_t startedUs = (optionalClock && optionalClock->bound())
        ? optionalClock->nowUs(optionalClock->context)
        : 0u;

    detectExternalCloudReset(cloud.status());

    // 1. Reconcile in-flight head slot first against current CloudClient status.
    reconcileInFlight(cloud, res);

    // 2. Push latest counters / projected liveStatus when changed (C-01/C-02/I-01 safe).
    syncLiveStatusIfChanged(cloud, latestCounters, liveStatus, res.liveStatusSynced);

    // 3. Handover oldest FIFO record if CloudClient is connected, idle, and post-statusSync.
    tryHandoverOldest(cloud, latestCounters, liveStatus, res);

    recordObservedCloudState(cloud.status());
    finalizeStepTiming(optionalClock, startedUs, res);
    return res;
}

OfflineSyncStepResult OfflineRecordQueue::stepSync(const application::SortingOutcomePipeline& pipeline,
                                                   const NetworkTimeService& netTime,
                                                   CloudClient& cloud,
                                                   const SystemLiveStatus& liveStatus,
                                                   const MonotonicClockPort* optionalClock) {
    OfflineSyncStepResult res{};
    if (!initialized_) {
        res.error = QueueError::InvalidConfig;
        return res;
    }

    const uint32_t startedUs = (optionalClock && optionalClock->bound())
        ? optionalClock->nowUs(optionalClock->context)
        : 0u;

    // 1. Single-owner read-only observation of Stage 12 pipeline via single DisplaySyncView copy (M-03).
    const auto view = pipeline.displayView();
    if (view.lastEvent.has_value() && view.snapshotVersion != lastObservedSnapshotVersion_) {
        const auto obsErr = observeDisplayView(view, netTime);
        if (obsErr == QueueError::Ok) {
            res.observedNewEvent = true;
        } else if (obsErr != QueueError::QueueFull) {
            res.error = obsErr;
        }
    }

    detectExternalCloudReset(cloud.status());

    // 2. Reconcile in-flight -> Push latest status/counters if changed -> Handover oldest FIFO.
    reconcileInFlight(cloud, res);
    syncLiveStatusIfChanged(cloud, view.counters, liveStatus, res.liveStatusSynced);
    tryHandoverOldest(cloud, view.counters, liveStatus, res);

    recordObservedCloudState(cloud.status());
    finalizeStepTiming(optionalClock, startedUs, res);
    return res;
}

}  // namespace orange_sorter::cloud
