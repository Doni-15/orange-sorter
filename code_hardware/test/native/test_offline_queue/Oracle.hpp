#pragma once

#include <cmath>
#include <cstdint>
#include <cstring>
#include <deque>
#include <limits>
#include <string>
#include <vector>
#include <unity.h>

#include "../test_cloud_client/Oracle.hpp"
#include "cloud/OfflineRecordQueue.hpp"

namespace offline_queue_test {

using namespace orange_sorter;
using namespace orange_sorter::application;
using namespace orange_sorter::cloud;
using namespace orange_sorter::config;
using namespace orange_sorter::hardware;
using namespace orange_sorter::models;
using cloud_client_test::FakeBlynkTransport;
using cloud_client_test::makeAllGatesReady;
using cloud_client_test::makeOfflineNetwork;
using cloud_client_test::makeOnlineNetwork;
using cloud_client_test::makeStampedSuccessEvent;
using cloud_client_test::makeValidCloudConfig;
using network_time_test::VirtualClock;

inline constexpr uint32_t kOracleHalfU32 = static_cast<uint32_t>(std::numeric_limits<int32_t>::max());

inline bool oracleIsStrictlyNewer(uint32_t candidate, uint32_t reference) {
    if (candidate == 0u || reference == 0u) return false;
    const uint32_t delta = candidate - reference;
    return delta != 0u && delta <= kOracleHalfU32;
}

inline uint32_t nextNonZeroCycleId(uint32_t cid) {
    const uint32_t next = cid + 1u;
    return next == 0u ? 1u : next;
}

inline StampedEventRecord makeStampedFaultEvent(uint32_t cycleId,
                                                uint32_t uptimeMs,
                                                bool afterExit,
                                                bool wallClockSynced = false,
                                                int64_t epochUtc = 1797163200LL) {
    CycleOutcome out{};
    if (afterExit) {
        out = event_log_test::makeValidSuccessOutcome(cycleId, cycleId, uptimeMs, MaturityCategory::Matang, SizeCategory::Besar);
        out.disposition = CycleDisposition::Fault;
        out.reason = CycleReason::Actuator;
    } else {
        out.cycleId = cycleId;
        out.attemptId = cycleId;
        out.disposition = CycleDisposition::Fault;
        out.reason = CycleReason::Sensor;
        out.uptimeMs = uptimeMs;
    }
    SortingEventRecord ev{};
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(EventLogError::Ok),
                            static_cast<uint8_t>(mapOutcomeToEventRecord(out, ev)));
    StampedEventRecord st{};
    st.stage11Event = ev;
    st.stampedRecord = ev.record;
    st.timestamp.eventUptimeMs = uptimeMs;
    if (wallClockSynced) {
        st.timestamp.source = TimestampSource::WallClockHoldover;
        st.timestamp.utcEpochSec = epochUtc;
        st.timestamp.wifiConnected = false;
        TEST_ASSERT_TRUE(formatUtcIso8601(epochUtc, st.timestamp.utcIso8601));
        TEST_ASSERT_TRUE(formatLocalIso(epochUtc, TimezoneConfig{7 * 3600, 0}, st.timestamp.localIso));
        std::memcpy(st.stampedRecord.timestampIso, st.timestamp.localIso, sizeof(st.stampedRecord.timestampIso));
    } else {
        st.timestamp.source = TimestampSource::UptimeOnly;
        st.stampedRecord.timestampIso[0] = '\0';
    }
    return st;
}

inline StampedEventRecord makeStampedRejectedEvent(uint32_t cycleId, uint32_t uptimeMs) {
    auto out = event_log_test::makeValidSuccessOutcome(cycleId, cycleId, uptimeMs, MaturityCategory::Mentah, SizeCategory::Sedang);
    out.disposition = CycleDisposition::Rejected;
    out.reason = CycleReason::Classification;
    out.labels.reset();
    out.route.reset();
    out.guideCommandDeg.reset();
    out.openAccepted = false;
    out.commandedOpen = false;
    out.chamberExit = false;
    SortingEventRecord ev{};
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(EventLogError::Ok),
                            static_cast<uint8_t>(mapOutcomeToEventRecord(out, ev)));
    StampedEventRecord st{};
    st.stage11Event = ev;
    st.stampedRecord = ev.record;
    st.timestamp.eventUptimeMs = uptimeMs;
    st.timestamp.source = TimestampSource::UptimeOnly;
    return st;
}

inline void assertStampedRecordsEqual(const StampedEventRecord& expected, const StampedEventRecord& actual) {
    TEST_ASSERT_EQUAL_UINT32(expected.stage11Event.record.sequenceId, actual.stage11Event.record.sequenceId);
    TEST_ASSERT_EQUAL_UINT32(expected.stage11Event.record.uptimeMs, actual.stage11Event.record.uptimeMs);
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(expected.stage11Event.disposition),
                            static_cast<uint8_t>(actual.stage11Event.disposition));
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(expected.stage11Event.reason),
                            static_cast<uint8_t>(actual.stage11Event.reason));
    TEST_ASSERT_EQUAL(expected.stage11Event.attemptId.has_value(), actual.stage11Event.attemptId.has_value());
    if (expected.stage11Event.attemptId.has_value()) {
        TEST_ASSERT_EQUAL_UINT32(*expected.stage11Event.attemptId, *actual.stage11Event.attemptId);
    }
    TEST_ASSERT_EQUAL(expected.stage11Event.hasColor, actual.stage11Event.hasColor);
    TEST_ASSERT_EQUAL(expected.stage11Event.hasSize, actual.stage11Event.hasSize);
    TEST_ASSERT_EQUAL(expected.stage11Event.hasClassification, actual.stage11Event.hasClassification);
    TEST_ASSERT_EQUAL(expected.stage11Event.hasRoute, actual.stage11Event.hasRoute);
    TEST_ASSERT_EQUAL(expected.stage11Event.hasGuideCommandDeg, actual.stage11Event.hasGuideCommandDeg);
    TEST_ASSERT_EQUAL(expected.stage11Event.openAccepted, actual.stage11Event.openAccepted);
    TEST_ASSERT_EQUAL(expected.stage11Event.commandedOpen, actual.stage11Event.commandedOpen);
    TEST_ASSERT_EQUAL(expected.stage11Event.chamberExit, actual.stage11Event.chamberExit);
    TEST_ASSERT_EQUAL_UINT16(expected.stage11Event.record.measurement.color.red,
                             actual.stage11Event.record.measurement.color.red);
    TEST_ASSERT_EQUAL_UINT16(expected.stage11Event.record.measurement.color.green,
                             actual.stage11Event.record.measurement.color.green);
    TEST_ASSERT_EQUAL_UINT16(expected.stage11Event.record.measurement.color.blue,
                             actual.stage11Event.record.measurement.color.blue);
    TEST_ASSERT_EQUAL_UINT16(expected.stage11Event.record.measurement.color.clear,
                             actual.stage11Event.record.measurement.color.clear);
    if (expected.stage11Event.hasSize) {
        TEST_ASSERT_TRUE(std::fabs(expected.stage11Event.record.measurement.size.estimatedDiameterMm -
                                   actual.stage11Event.record.measurement.size.estimatedDiameterMm) <= 0.0001f);
    }
    TEST_ASSERT_EQUAL_INT8(static_cast<int8_t>(expected.stage11Event.record.classification.maturity),
                           static_cast<int8_t>(actual.stage11Event.record.classification.maturity));
    TEST_ASSERT_EQUAL_INT8(static_cast<int8_t>(expected.stage11Event.record.classification.size),
                           static_cast<int8_t>(actual.stage11Event.record.classification.size));
    TEST_ASSERT_EQUAL_INT8(static_cast<int8_t>(expected.stage11Event.record.classification.targetBin),
                           static_cast<int8_t>(actual.stage11Event.record.classification.targetBin));
    TEST_ASSERT_EQUAL_INT8(static_cast<int8_t>(expected.stage11Event.record.classification.businessGrade),
                           static_cast<int8_t>(actual.stage11Event.record.classification.businessGrade));
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(expected.timestamp.source),
                            static_cast<uint8_t>(actual.timestamp.source));
    TEST_ASSERT_EQUAL_UINT32(expected.timestamp.eventUptimeMs, actual.timestamp.eventUptimeMs);
    TEST_ASSERT_EQUAL_INT64(expected.timestamp.utcEpochSec, actual.timestamp.utcEpochSec);
    TEST_ASSERT_EQUAL_STRING(expected.timestamp.utcIso8601, actual.timestamp.utcIso8601);
    TEST_ASSERT_EQUAL_STRING(expected.timestamp.localIso, actual.timestamp.localIso);
    TEST_ASSERT_EQUAL_STRING(expected.timestamp.localIso, actual.stampedRecord.timestampIso);
}

// Strict invariant checker applied after EVERY operation on OfflineRecordQueue.
inline void assertQueueConservationAndGeometryInvariants(const OfflineRecordQueue& q) {
    const auto st = q.status();
    TEST_ASSERT_TRUE(st.volatileRamOnly);
    if (!st.initialized) {
        TEST_ASSERT_EQUAL_UINT16(0u, st.occupancy);
        TEST_ASSERT_FALSE(st.hasInFlight);
        return;
    }

    TEST_ASSERT_TRUE(st.capacity >= 1u && st.capacity <= kOfflineQueueMaxCapacity);
    TEST_ASSERT_TRUE(st.occupancy <= st.capacity);
    TEST_ASSERT_TRUE(st.headIndex < st.capacity);
    TEST_ASSERT_TRUE(st.tailIndex < st.capacity);
    TEST_ASSERT_TRUE(st.peakOccupancy >= st.occupancy);
    TEST_ASSERT_TRUE(st.peakOccupancy <= st.capacity);

    const uint16_t expectedTail = static_cast<uint16_t>((st.headIndex + st.occupancy) % st.capacity);
    TEST_ASSERT_EQUAL_UINT16(expectedTail, st.tailIndex);

    // Exact 64-bit intake conservation (no lost or double-counted observations).
    TEST_ASSERT_EQUAL_UINT64(
        st.totalAdmittedCount + st.droppedOverflowCount +
            st.rejectedInvalidCount + st.rejectedDuplicateOrStaleCount,
        st.totalObservedCount);

    // Exact 64-bit admitted conservation (every admitted record has one exact disposition/owner).
    TEST_ASSERT_EQUAL_UINT64(
        static_cast<uint64_t>(st.occupancy) + st.locallySubmittedCount +
            st.deduplicatedAtHandoverCount + st.clearedOnResetCount,
        st.totalAdmittedCount);

    // Honest delivery accounting (never fabricate cloud delivery confirmation).
    TEST_ASSERT_EQUAL_UINT64(st.deliveryUnknownCount + st.confirmedDeliveryCount, st.locallySubmittedCount);
    if (!st.deliveryConfirmationSupported) {
        TEST_ASSERT_EQUAL_UINT64(0u, st.confirmedDeliveryCount);
        TEST_ASSERT_EQUAL_UINT64(st.locallySubmittedCount, st.deliveryUnknownCount);
    }

    if (st.hasInFlight) {
        TEST_ASSERT_TRUE(st.occupancy >= 1u);
        StampedEventRecord headRec{};
        TEST_ASSERT_TRUE(q.peekOldest(headRec));
        TEST_ASSERT_EQUAL_UINT32(st.inFlightCycleId, headRec.stage11Event.record.sequenceId);
    } else {
        TEST_ASSERT_EQUAL_UINT32(0u, st.inFlightCycleId);
    }

    // Strict FIFO monotonic wraparound order across all buffered slots.
    uint32_t prevCid = 0u;
    for (uint16_t i = 0u; i < st.occupancy; ++i) {
        StampedEventRecord rec{};
        TEST_ASSERT_TRUE(q.peekAt(i, rec));
        const uint32_t cid = rec.stage11Event.record.sequenceId;
        TEST_ASSERT_TRUE(cid != 0u);
        if (i > 0u) {
            TEST_ASSERT_TRUE(oracleIsStrictlyNewer(cid, prevCid));
        }
        prevCid = cid;
    }
    StampedEventRecord oob{};
    TEST_ASSERT_FALSE(q.peekAt(st.occupancy, oob));
}

// Independent reference FIFO oracle built purely from host std::deque (never shares ring-buffer code).
struct ReferenceFifoOracle {
    uint16_t capacity = kOfflineQueueMaxCapacity;
    bool initialized = false;
    std::deque<StampedEventRecord> fifo{};
    bool hasSeenCycle = false;
    uint32_t lastSeenIntakeCycleId = 0u;
    uint32_t lastAdmittedCycleId = 0u;
    uint32_t lastSubmittedCycleId = 0u;
    uint32_t lastDroppedCycleId = 0u;
    uint16_t peakOccupancy = 0u;

    bool hasInFlight = false;
    uint32_t inFlightCycleId = 0u;
    bool inFlightPartialSeen = false;
    bool inFlightStatusSyncWasPending = false;
    uint32_t inFlightWritesBaseline = 0u;
    uint32_t inFlightPartialBaseline = 0u;
    uint32_t inFlightSubmittedBaseline = 0u;
    uint32_t inFlightConfirmedBaseline = 0u;

    uint64_t totalObserved = 0u;
    uint64_t totalAdmitted = 0u;
    uint64_t droppedOverflow = 0u;
    uint64_t rejectedInvalid = 0u;
    uint64_t rejectedDupOrStale = 0u;
    uint64_t handoverAccepted = 0u;
    uint64_t handoverFailed = 0u;
    uint64_t locallySubmitted = 0u;
    uint64_t deduplicatedAtHandover = 0u;
    uint64_t deliveryUnknown = 0u;
    uint64_t confirmedDelivery = 0u;
    uint64_t partialTransmissions = 0u;
    uint64_t ambiguousSubmissions = 0u;
    uint64_t requeuedAfterLoss = 0u;
    uint64_t clearedOnReset = 0u;
    bool overflowOccurred = false;

    void onBegin(uint16_t cap) {
        *this = ReferenceFifoOracle{};
        capacity = cap;
        initialized = true;
    }

    void onResetSession() {
        clearedOnReset += static_cast<uint64_t>(fifo.size());
        fifo.clear();
        hasSeenCycle = false;
        lastSeenIntakeCycleId = 0u;
        lastAdmittedCycleId = 0u;
        hasInFlight = false;
        inFlightCycleId = 0u;
        inFlightPartialSeen = false;
        inFlightStatusSyncWasPending = false;
    }

    QueueError expectEnqueue(const StampedEventRecord& stamped, bool validRecord) {
        if (!initialized) return QueueError::InvalidConfig;
        ++totalObserved;
        if (!validRecord) {
            ++rejectedInvalid;
            return QueueError::InvalidRecord;
        }
        const uint32_t cid = stamped.stage11Event.record.sequenceId;
        if (hasSeenCycle) {
            if (cid == lastSeenIntakeCycleId) {
                ++rejectedDupOrStale;
                return QueueError::DuplicateCycle;
            }
            if (!oracleIsStrictlyNewer(cid, lastSeenIntakeCycleId)) {
                ++rejectedDupOrStale;
                return QueueError::StaleOrOutOfOrderCycle;
            }
        }
        if (fifo.size() >= capacity) {
            hasSeenCycle = true;
            lastSeenIntakeCycleId = cid;
            lastDroppedCycleId = cid;
            overflowOccurred = true;
            ++droppedOverflow;
            return QueueError::QueueFull;
        }
        fifo.push_back(stamped);
        if (fifo.size() > peakOccupancy) peakOccupancy = static_cast<uint16_t>(fifo.size());
        hasSeenCycle = true;
        lastSeenIntakeCycleId = cid;
        lastAdmittedCycleId = cid;
        ++totalAdmitted;
        return QueueError::Ok;
    }

    // Mirror stepCloudReplay state transitions independently against observed CloudClient status
    // BEFORE and AFTER CloudClient::submitHandoverReplayEvent().
    void onStepCloudReplayObserved(const BlynkStatusSnapshot& beforeCloud,
                                   const OfflineSyncStepResult& actualRes,
                                   const BlynkStatusSnapshot& afterCloud) {
        if (!initialized) return;

        // 1. Reconcile in-flight based on beforeCloud (mirroring I-03 statusSync transition logic).
        if (hasInFlight) {
            bool keepInFlight = false;
            if (beforeCloud.statusSyncPending) {
                inFlightPartialBaseline = beforeCloud.partialBatchFailureCount;
                inFlightStatusSyncWasPending = true;
                if (beforeCloud.hasPendingEvent) {
                    inFlightWritesBaseline = beforeCloud.submittedWriteCount;
                    keepInFlight = true;
                }
            } else if (inFlightStatusSyncWasPending) {
                inFlightStatusSyncWasPending = false;
                if (beforeCloud.hasPendingEvent) {
                    if (beforeCloud.submittedWriteCount <= inFlightWritesBaseline + 1u) {
                        inFlightWritesBaseline = beforeCloud.submittedWriteCount;
                        inFlightPartialBaseline = beforeCloud.partialBatchFailureCount;
                    } else {
                        inFlightPartialSeen = true;
                        if (beforeCloud.partialBatchFailureCount > inFlightPartialBaseline) {
                            partialTransmissions += (beforeCloud.partialBatchFailureCount - inFlightPartialBaseline);
                            inFlightPartialBaseline = beforeCloud.partialBatchFailureCount;
                        }
                    }
                    keepInFlight = true;
                }
            } else {
                if (beforeCloud.partialBatchFailureCount > inFlightPartialBaseline) {
                    partialTransmissions += (beforeCloud.partialBatchFailureCount - inFlightPartialBaseline);
                    inFlightPartialBaseline = beforeCloud.partialBatchFailureCount;
                    inFlightPartialSeen = true;
                }
                if (beforeCloud.hasPendingEvent) {
                    if (beforeCloud.submittedWriteCount > inFlightWritesBaseline) {
                        inFlightPartialSeen = true;
                    }
                    keepInFlight = true;
                }
            }

            if (!keepInFlight && !beforeCloud.hasPendingEvent) {
                inFlightStatusSyncWasPending = false;
                const bool completed = (beforeCloud.lastSubmittedCycleId == inFlightCycleId) &&
                                       (beforeCloud.submittedEventCount != inFlightSubmittedBaseline);
                if (completed) {
                    TEST_ASSERT_TRUE(actualRes.recordCompletedLocally);
                    TEST_ASSERT_FALSE(fifo.empty());
                    fifo.pop_front();
                    hasInFlight = false;
                    lastSubmittedCycleId = inFlightCycleId;
                    inFlightCycleId = 0u;
                    inFlightPartialSeen = false;
                    ++locallySubmitted;
                    if (beforeCloud.confirmedDeliveryCount != inFlightConfirmedBaseline) {
                        ++confirmedDelivery;
                    } else {
                        ++deliveryUnknown;
                    }
                } else {
                    TEST_ASSERT_TRUE(actualRes.inFlightRequeued);
                    hasInFlight = false;
                    inFlightCycleId = 0u;
                    ++requeuedAfterLoss;
                    if (inFlightPartialSeen) {
                        ++ambiguousSubmissions;
                        TEST_ASSERT_TRUE(actualRes.ambiguousDetected);
                    }
                    inFlightPartialSeen = false;
                }
            }
        }

        // 2. Handover attempt if eligible (note: syncLiveStatusIfChanged may trigger statusSyncPending
        // before tryHandoverOldest runs, so check actualRes and assert strict exclusivity!).
        if (!hasInFlight && !fifo.empty() &&
            beforeCloud.blynkConnected && !beforeCloud.hasPendingEvent && !beforeCloud.statusSyncPending) {
            if (actualRes.handoverSubmitted) {
                TEST_ASSERT_TRUE(afterCloud.hasPendingEvent);
                hasInFlight = true;
                inFlightCycleId = fifo.front().stage11Event.record.sequenceId;
                inFlightPartialSeen = false;
                inFlightStatusSyncWasPending = afterCloud.statusSyncPending;
                inFlightWritesBaseline = afterCloud.submittedWriteCount;
                inFlightPartialBaseline = afterCloud.partialBatchFailureCount;
                inFlightSubmittedBaseline = afterCloud.submittedEventCount;
                inFlightConfirmedBaseline = afterCloud.confirmedDeliveryCount;
                ++handoverAccepted;
            } else if (actualRes.deduplicatedAtHandover) {
                fifo.pop_front();
                ++deduplicatedAtHandover;
            } else if (actualRes.error == QueueError::HandoverRejected) {
                ++handoverFailed;
            } else {
                // If eligible and not handed over, must be because liveStatus sync just armed statusSyncPending!
                TEST_ASSERT_TRUE(afterCloud.statusSyncPending);
            }
        }
    }

    void assertMatches(const OfflineRecordQueue& q) const {
        assertQueueConservationAndGeometryInvariants(q);
        const auto st = q.status();
        TEST_ASSERT_EQUAL(initialized, st.initialized);
        TEST_ASSERT_EQUAL_UINT16(capacity, st.capacity);
        TEST_ASSERT_EQUAL_UINT16(static_cast<uint16_t>(fifo.size()), st.occupancy);
        TEST_ASSERT_EQUAL_UINT16(peakOccupancy, st.peakOccupancy);
        TEST_ASSERT_EQUAL(hasInFlight, st.hasInFlight);
        TEST_ASSERT_EQUAL_UINT32(inFlightCycleId, st.inFlightCycleId);
        TEST_ASSERT_EQUAL(hasSeenCycle, st.hasSeenCycle);
        TEST_ASSERT_EQUAL_UINT32(lastSeenIntakeCycleId, st.lastSeenIntakeCycleId);
        TEST_ASSERT_EQUAL_UINT32(lastAdmittedCycleId, st.lastAdmittedCycleId);
        TEST_ASSERT_EQUAL_UINT32(lastSubmittedCycleId, st.lastSubmittedCycleId);
        TEST_ASSERT_EQUAL_UINT32(lastDroppedCycleId, st.lastDroppedCycleId);
        TEST_ASSERT_EQUAL(overflowOccurred, st.overflowOccurred);

        TEST_ASSERT_EQUAL_UINT64(totalObserved, st.totalObservedCount);
        TEST_ASSERT_EQUAL_UINT64(totalAdmitted, st.totalAdmittedCount);
        TEST_ASSERT_EQUAL_UINT64(droppedOverflow, st.droppedOverflowCount);
        TEST_ASSERT_EQUAL_UINT64(rejectedInvalid, st.rejectedInvalidCount);
        TEST_ASSERT_EQUAL_UINT64(rejectedDupOrStale, st.rejectedDuplicateOrStaleCount);
        TEST_ASSERT_EQUAL_UINT64(handoverAccepted, st.handoverAcceptedCount);
        TEST_ASSERT_EQUAL_UINT64(handoverFailed, st.handoverFailedCount);
        TEST_ASSERT_EQUAL_UINT64(locallySubmitted, st.locallySubmittedCount);
        TEST_ASSERT_EQUAL_UINT64(deduplicatedAtHandover, st.deduplicatedAtHandoverCount);
        TEST_ASSERT_EQUAL_UINT64(deliveryUnknown, st.deliveryUnknownCount);
        TEST_ASSERT_EQUAL_UINT64(confirmedDelivery, st.confirmedDeliveryCount);
        TEST_ASSERT_EQUAL_UINT64(partialTransmissions, st.partialTransmissionCount);
        TEST_ASSERT_EQUAL_UINT64(ambiguousSubmissions, st.ambiguousSubmissionCount);
        TEST_ASSERT_EQUAL_UINT64(requeuedAfterLoss, st.requeuedAfterLossCount);
        TEST_ASSERT_EQUAL_UINT64(clearedOnReset, st.clearedOnResetCount);

        for (std::size_t i = 0u; i < fifo.size(); ++i) {
            StampedEventRecord rec{};
            TEST_ASSERT_TRUE(q.peekAt(static_cast<uint16_t>(i), rec));
            assertStampedRecordsEqual(fifo[i], rec);
        }
    }
};

inline void bringCloudOnlineAndDrainStatusSync(VirtualClock& clk,
                                               FakeBlynkTransport& tr,
                                               CloudClient& cloud,
                                               const NetworkStatusSnapshot& net,
                                               const SystemLiveStatus& live) {
    tr.status = BlynkTransportStatus::Connected;
    for (unsigned i = 0u; i < 60u && (!cloud.status().blynkConnected || cloud.status().statusSyncPending); ++i) {
        clk.advanceMs(100u);
        cloud.tick(net, live, true);
    }
    TEST_ASSERT_TRUE(cloud.status().blynkConnected);
    TEST_ASSERT_FALSE(cloud.status().statusSyncPending);
}

inline std::vector<uint32_t> extractSubmittedV11CycleIds(const std::vector<cloud_client_test::RecordedWrite>& writes) {
    std::vector<uint32_t> ids{};
    for (const auto& w : writes) {
        if (w.write.vpin == BlynkPins::kEventLog && w.write.stringValue[0] == '#') {
            uint32_t v = 0u;
            std::size_t i = 1u;
            while (w.write.stringValue[i] >= '0' && w.write.stringValue[i] <= '9') {
                v = v * 10u + static_cast<uint32_t>(w.write.stringValue[i] - '0');
                ++i;
            }
            ids.push_back(v);
        }
    }
    return ids;
}

}  // namespace offline_queue_test
