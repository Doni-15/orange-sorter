#pragma once

#include <cmath>
#include <cstring>
#include <limits>
#include <vector>
#include <unity.h>

#include "Oracle.hpp"

namespace offline_queue_test {

// 1. SSOT capacity (64), config validation, and static resource bounds.
inline void test_config_validation_ssot_capacity_64_and_resource_bounds() {
    TEST_ASSERT_EQUAL_UINT16(64u, SystemConfig::kOfflineLogBufferCapacity);
    TEST_ASSERT_EQUAL_UINT16(SystemConfig::kOfflineLogBufferCapacity, kOfflineQueueMaxCapacity);

    OfflineQueueConfig defCfg{};
    TEST_ASSERT_EQUAL_UINT16(64u, defCfg.capacity);
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(QueueOverflowPolicy::RejectNewest),
                            static_cast<uint8_t>(defCfg.overflowPolicy));
    TEST_ASSERT_EQUAL_UINT32(SystemConfig::kHealthyTickUs, defCfg.maxStepDurationUs);
    TEST_ASSERT_TRUE(validateOfflineQueueConfig(defCfg));

    // Boundary invalid configs: capacity 0, capacity > 64, invalid enum, tick budget 0 or > 4000 us.
    auto badCap0 = defCfg;
    badCap0.capacity = 0u;
    TEST_ASSERT_FALSE(validateOfflineQueueConfig(badCap0));

    auto badCap65 = defCfg;
    badCap65.capacity = 65u;
    TEST_ASSERT_FALSE(validateOfflineQueueConfig(badCap65));

    auto badPolicy = defCfg;
    badPolicy.overflowPolicy = static_cast<QueueOverflowPolicy>(99u);
    TEST_ASSERT_FALSE(validateOfflineQueueConfig(badPolicy));

    auto badBudget0 = defCfg;
    badBudget0.maxStepDurationUs = 0u;
    TEST_ASSERT_FALSE(validateOfflineQueueConfig(badBudget0));

    // Must NOT claim Stage 10A 8,000 us fault allowance!
    auto badBudgetFault = defCfg;
    badBudgetFault.maxStepDurationUs = SystemConfig::kHeldColorFaultTickUs;
    TEST_ASSERT_FALSE(validateOfflineQueueConfig(badBudgetFault));

    OfflineRecordQueue q;
    TEST_ASSERT_FALSE(q.isInitialized());
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(QueueError::InvalidConfig),
                            static_cast<uint8_t>(q.enqueue(makeStampedSuccessEvent(1u, 1'000u))));
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(QueueError::InvalidConfig),
                            static_cast<uint8_t>(q.begin(badCap0)));
    TEST_ASSERT_FALSE(q.isInitialized());

    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(QueueError::Ok), static_cast<uint8_t>(q.begin(defCfg)));
    TEST_ASSERT_TRUE(q.isInitialized());
    TEST_ASSERT_TRUE(q.isEmpty());
    TEST_ASSERT_FALSE(q.isFull());
    TEST_ASSERT_EQUAL_UINT16(64u, q.capacity());
    assertQueueConservationAndGeometryInvariants(q);

    // Sanity resource envelope: compact record (no duplicate stampedRecord/counters) keeps 64 slots <= 24 KB.
    TEST_ASSERT_TRUE(sizeof(OfflineQueuedRecord) < sizeof(StampedEventRecord));
    TEST_ASSERT_TRUE(sizeof(OfflineRecordQueue) <= 24'576u);
}

// 2. Empty, single, capacity-1, capacity, capacity+1, repeated overflow & zero silent overwrite.
inline void test_empty_single_capacity_minus1_exact_plus1_and_repeated_overflow() {
    OfflineRecordQueue q;
    ReferenceFifoOracle oracle;
    constexpr uint16_t kCap = 4u;
    OfflineQueueConfig cfg{};
    cfg.capacity = kCap;
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(QueueError::Ok), static_cast<uint8_t>(q.begin(cfg)));
    oracle.onBegin(kCap);

    // Empty queue checks.
    StampedEventRecord out{};
    TEST_ASSERT_FALSE(q.peekOldest(out));
    TEST_ASSERT_FALSE(q.peekAt(0u, out));
    oracle.assertMatches(q);

    // Single record -> cap-1 -> cap.
    for (uint32_t cid = 1u; cid <= kCap; ++cid) {
        const auto ev = makeStampedSuccessEvent(
            cid, 1'000u + cid * 100u,
            static_cast<MaturityCategory>(cid % 3u),
            static_cast<SizeCategory>(cid % 3u), false);
        TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(oracle.expectEnqueue(ev, true)),
                                static_cast<uint8_t>(q.enqueue(ev)));
        oracle.assertMatches(q);
    }
    TEST_ASSERT_TRUE(q.isFull());
    TEST_ASSERT_EQUAL_UINT16(kCap, q.occupancy());
    TEST_ASSERT_FALSE(q.status().overflowOccurred);

    // cap + 1 and repeated overflow -> RejectNewest preserves #1..#4 untouched (ZERO silent overwrite!).
    for (uint32_t cid = kCap + 1u; cid <= kCap + 5u; ++cid) {
        const auto ev = makeStampedSuccessEvent(cid, 2'000u + cid * 100u, MaturityCategory::Matang, SizeCategory::Besar, false);
        TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(QueueError::QueueFull),
                                static_cast<uint8_t>(q.enqueue(ev)));
        TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(QueueError::QueueFull),
                                static_cast<uint8_t>(oracle.expectEnqueue(ev, true)));
        TEST_ASSERT_TRUE(q.status().overflowOccurred);
        TEST_ASSERT_EQUAL_UINT32(cid, q.status().lastDroppedCycleId);
        TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(RecordDeliveryState::DroppedOverflow),
                                static_cast<uint8_t>(q.status().lastRecordState));
        oracle.assertMatches(q);
    }

    // Re-attempting the already-dropped cycleId (kCap + 5) is DuplicateCycle, NOT a second overflow!
    const auto dupDropped = makeStampedSuccessEvent(kCap + 5u, 3'000u, MaturityCategory::Matang, SizeCategory::Besar, false);
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(QueueError::DuplicateCycle),
                            static_cast<uint8_t>(q.enqueue(dupDropped)));
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(QueueError::DuplicateCycle),
                            static_cast<uint8_t>(oracle.expectEnqueue(dupDropped, true)));
    TEST_ASSERT_EQUAL_UINT64(5u, q.status().droppedOverflowCount);
    oracle.assertMatches(q);

    // Confirm #1..#4 remain intact at offsets 0..3.
    for (uint16_t i = 0u; i < kCap; ++i) {
        StampedEventRecord rec{};
        TEST_ASSERT_TRUE(q.peekAt(i, rec));
        TEST_ASSERT_EQUAL_UINT32(static_cast<uint32_t>(i + 1u), rec.stage11Event.record.sequenceId);
    }
}

// 3. Ring head/tail wraparound across multiple full revolutions and pure FIFO ordering.
inline void test_ring_head_tail_wraparound_and_fifo_order_preservation() {
    VirtualClock clk;
    clk.setMs(1'000u);
    FakeBlynkTransport tr{&clk};
    CloudClient cloud(clk.port(), tr.port());
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(CloudError::Ok),
                            static_cast<uint8_t>(cloud.begin(makeValidCloudConfig())));

    const auto net = makeOnlineNetwork(true);
    const SystemLiveStatus live{SystemState::Idle, makeAllGatesReady()};
    bringCloudOnlineAndDrainStatusSync(clk, tr, cloud, net, live);
    tr.writes.clear();

    OfflineRecordQueue q;
    ReferenceFifoOracle oracle;
    OfflineQueueConfig cfg{};
    cfg.capacity = 3u;
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(QueueError::Ok), static_cast<uint8_t>(q.begin(cfg)));
    oracle.onBegin(3u);

    SortingCountersSnapshot counters{0u, 0u, 0u, 0u};
    bool wrappedHead = false;
    bool wrappedTail = false;

    const auto clkPort = clk.port();
    // Push 12 records through a 3-slot ring (4 full wraparounds!), maintaining 2-3 items buffered.
    for (uint32_t cid = 1u; cid <= 12u; ++cid) {
        const auto ev = makeStampedSuccessEvent(
            cid, clk.nowMs(),
            static_cast<MaturityCategory>(cid % 3u),
            static_cast<SizeCategory>((cid + 1u) % 3u),
            true, 1797163200LL + static_cast<int64_t>(cid));
        TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(oracle.expectEnqueue(ev, true)),
                                static_cast<uint8_t>(q.enqueue(ev)));
        ++counters.matangCount;
        oracle.assertMatches(q);

        if (q.status().tailIndex == 0u && q.occupancy() > 0u) wrappedTail = true;

        // Drain 1 full record whenever queue reaches capacity 3.
        if (q.isFull()) {
            const uint64_t targetDone = q.status().locallySubmittedCount + 1u;
            for (unsigned step = 0u; step < 60u && q.status().locallySubmittedCount < targetDone; ++step) {
                const auto beforeC = cloud.status();
                const auto sRes = q.stepCloudReplay(cloud, counters, live, &clkPort);
                oracle.onStepCloudReplayObserved(beforeC, sRes, cloud.status());
                oracle.assertMatches(q);
                clk.advanceMs(100u);
                cloud.tick(net, live, true);
            }
            TEST_ASSERT_EQUAL_UINT64(targetDone, q.status().locallySubmittedCount);
            if (q.status().headIndex == 0u && q.status().locallySubmittedCount >= 3u) wrappedHead = true;
        }
    }

    // Drain remaining buffered records.
    for (unsigned step = 0u; step < 200u && q.hasPending(); ++step) {
        const auto beforeC = cloud.status();
        const auto sRes = q.stepCloudReplay(cloud, counters, live, &clkPort);
        oracle.onStepCloudReplayObserved(beforeC, sRes, cloud.status());
        oracle.assertMatches(q);
        clk.advanceMs(100u);
        cloud.tick(net, live, true);
    }
    TEST_ASSERT_TRUE(q.isEmpty());
    TEST_ASSERT_TRUE(wrappedHead);
    TEST_ASSERT_TRUE(wrappedTail);

    const auto submittedIds = extractSubmittedV11CycleIds(tr.writes);
    TEST_ASSERT_EQUAL_UINT(12u, submittedIds.size());
    for (uint32_t i = 0u; i < 12u; ++i) {
        TEST_ASSERT_EQUAL_UINT32(i + 1u, submittedIds[i]);
    }
}

// 4. Cycle ID rollover UINT32_MAX -> 1 across BOTH OfflineRecordQueue and CloudClient!
inline void test_cycle_id_rollover_uint32_max_to_1_across_queue_and_cloud_client() {
    // Direct unit checks of modular wraparound ordering.
    TEST_ASSERT_TRUE(isStrictlyNewerCycleId(0xFFFFFFFFu, 0xFFFFFFFEu));
    TEST_ASSERT_TRUE(isStrictlyNewerCycleId(1u, 0xFFFFFFFFu));          // Rollover UINT32_MAX -> 1!
    TEST_ASSERT_TRUE(isStrictlyNewerCycleId(2u, 1u));
    TEST_ASSERT_FALSE(isStrictlyNewerCycleId(0xFFFFFFFFu, 1u));         // Pre-rollover stale!
    TEST_ASSERT_FALSE(isStrictlyNewerCycleId(0xFFFFFFFFu, 0xFFFFFFFFu));
    TEST_ASSERT_FALSE(isStrictlyNewerCycleId(1u, 1u));
    TEST_ASSERT_FALSE(isStrictlyNewerCycleId(0u, 1u));
    TEST_ASSERT_FALSE(isStrictlyNewerCycleId(1u, 0u));
    TEST_ASSERT_TRUE(isStrictlyNewerCycleId(0x80000000u, 1u));          // Exact kHalfU32 boundary
    TEST_ASSERT_FALSE(isStrictlyNewerCycleId(0x80000001u, 1u));         // Just past kHalfU32

    VirtualClock clk;
    clk.setMs(5'000u);
    FakeBlynkTransport tr{&clk};
    CloudClient cloud(clk.port(), tr.port());
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(CloudError::Ok),
                            static_cast<uint8_t>(cloud.begin(makeValidCloudConfig())));

    const auto netOnline = makeOnlineNetwork(true);
    const SystemLiveStatus live{SystemState::Idle, makeAllGatesReady()};
    bringCloudOnlineAndDrainStatusSync(clk, tr, cloud, netOnline, live);
    tr.writes.clear();

    OfflineRecordQueue q;
    ReferenceFifoOracle oracle;
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(QueueError::Ok), static_cast<uint8_t>(q.begin()));
    oracle.onBegin(64u);

    const auto clkPort = clk.port();
    // Step A: Submit cycle 0xFFFFFFFE online so CloudClient::lastSubmittedCycleId = 0xFFFFFFFE!
    const auto evPrev = makeStampedSuccessEvent(0xFFFFFFFEu, 5'000u, MaturityCategory::Mentah, SizeCategory::Kecil, true);
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(oracle.expectEnqueue(evPrev, true)),
                            static_cast<uint8_t>(q.enqueue(evPrev)));
    SortingCountersSnapshot counters{1u, 0u, 0u, 0u};
    for (unsigned i = 0u; i < 60u && q.hasPending(); ++i) {
        const auto bc = cloud.status();
        const auto sr = q.stepCloudReplay(cloud, counters, live, &clkPort);
        oracle.onStepCloudReplayObserved(bc, sr, cloud.status());
        clk.advanceMs(100u);
        cloud.tick(netOnline, live, true);
    }
    TEST_ASSERT_EQUAL_UINT32(0xFFFFFFFEu, cloud.status().lastSubmittedCycleId);
    oracle.assertMatches(q);

    // Step B: Go offline, buffer 0xFFFFFFFF -> 1 -> 2 across UINT32_MAX rollover!
    tr.status = BlynkTransportStatus::Disconnected;
    clk.advanceMs(100u);
    cloud.tick(makeOfflineNetwork(), live, true);

    const uint32_t rolloverSeq[3] = {0xFFFFFFFFu, 1u, 2u};
    for (uint32_t idx = 0u; idx < 3u; ++idx) {
        clk.advanceMs(200u);
        const auto ev = makeStampedSuccessEvent(rolloverSeq[idx], clk.nowMs(), MaturityCategory::Matang, SizeCategory::Besar, false);
        TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(oracle.expectEnqueue(ev, true)),
                                static_cast<uint8_t>(q.enqueue(ev)));
        ++counters.matangCount;
        oracle.assertMatches(q);
    }

    // Stale pre-rollover 0xFFFFFFFF after 2 MUST be rejected!
    const auto stale = makeStampedSuccessEvent(0xFFFFFFFFu, clk.nowMs(), MaturityCategory::Matang, SizeCategory::Besar, false);
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(QueueError::StaleOrOutOfOrderCycle),
                            static_cast<uint8_t>(q.enqueue(stale)));
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(QueueError::StaleOrOutOfOrderCycle),
                            static_cast<uint8_t>(oracle.expectEnqueue(stale, true)));
    oracle.assertMatches(q);

    // Step C: Reconnect and replay 0xFFFFFFFF -> 1 -> 2 through actual CloudClient::submitHandoverReplayEvent()!
    bringCloudOnlineAndDrainStatusSync(clk, tr, cloud, netOnline, live);
    for (unsigned i = 0u; i < 200u && q.hasPending(); ++i) {
        const auto bc = cloud.status();
        const auto sr = q.stepCloudReplay(cloud, counters, live, &clkPort);
        oracle.onStepCloudReplayObserved(bc, sr, cloud.status());
        oracle.assertMatches(q);
        clk.advanceMs(100u);
        cloud.tick(netOnline, live, true);
    }
    TEST_ASSERT_TRUE(q.isEmpty());
    TEST_ASSERT_EQUAL_UINT32(2u, cloud.status().lastSubmittedCycleId);
    TEST_ASSERT_EQUAL_UINT32(4u, cloud.status().submittedEventCount);
    TEST_ASSERT_EQUAL_UINT32(0u, cloud.status().duplicateEventRejectCount);

    const auto submittedIds = extractSubmittedV11CycleIds(tr.writes);
    TEST_ASSERT_EQUAL_UINT(4u, submittedIds.size());
    TEST_ASSERT_EQUAL_UINT32(0xFFFFFFFEu, submittedIds[0]);
    TEST_ASSERT_EQUAL_UINT32(0xFFFFFFFFu, submittedIds[1]);
    TEST_ASSERT_EQUAL_UINT32(1u, submittedIds[2]);
    TEST_ASSERT_EQUAL_UINT32(2u, submittedIds[3]);
}

// 5. Invalid, stale, duplicate, and out-of-order record rejection + exact conservation.
inline void test_invalid_stale_duplicate_and_out_of_order_record_rejection() {
    OfflineRecordQueue q;
    ReferenceFifoOracle oracle;
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(QueueError::Ok), static_cast<uint8_t>(q.begin()));
    oracle.onBegin(64u);

    // (a) sequenceId == 0
    auto badZero = makeStampedSuccessEvent(1u, 1'000u, MaturityCategory::Mentah, SizeCategory::Sedang, false);
    badZero.stage11Event.record.sequenceId = 0u;
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(QueueError::InvalidRecord), static_cast<uint8_t>(q.enqueue(badZero)));
    oracle.expectEnqueue(badZero, false);

    // (b) NaN diameter
    auto badNan = makeStampedSuccessEvent(2u, 1'100u, MaturityCategory::Mentah, SizeCategory::Sedang, false);
    badNan.stage11Event.record.measurement.size.estimatedDiameterMm = std::numeric_limits<float>::quiet_NaN();
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(QueueError::InvalidRecord), static_cast<uint8_t>(q.enqueue(badNan)));
    oracle.expectEnqueue(badNan, false);

    // (c) Diameter > 150 mm (exceeds Blynk V1 contract)
    auto badLarge = makeStampedSuccessEvent(3u, 1'200u, MaturityCategory::Mentah, SizeCategory::Sedang, false);
    badLarge.stage11Event.record.measurement.size.estimatedDiameterMm = 151.0f;
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(QueueError::InvalidRecord), static_cast<uint8_t>(q.enqueue(badLarge)));
    oracle.expectEnqueue(badLarge, false);

    // (d) Mismatched timestamp.eventUptimeMs vs record.uptimeMs
    auto badUptime = makeStampedSuccessEvent(4u, 1'300u, MaturityCategory::Mentah, SizeCategory::Sedang, false);
    badUptime.timestamp.eventUptimeMs = 9'999u;
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(QueueError::InvalidRecord), static_cast<uint8_t>(q.enqueue(badUptime)));
    oracle.expectEnqueue(badUptime, false);

    // (e) UptimeOnly carrying fabricated epoch/localIso
    auto badFabricated = makeStampedSuccessEvent(5u, 1'400u, MaturityCategory::Mentah, SizeCategory::Sedang, false);
    badFabricated.timestamp.utcEpochSec = 1797163200LL;
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(QueueError::InvalidRecord), static_cast<uint8_t>(q.enqueue(badFabricated)));
    oracle.expectEnqueue(badFabricated, false);

    // (f) WallClock with non-NUL-terminated 24-byte localIso (ASan bounded check)
    auto badIso = makeStampedSuccessEvent(6u, 1'500u, MaturityCategory::Mentah, SizeCategory::Sedang, true);
    std::memset(badIso.timestamp.localIso, '9', sizeof(badIso.timestamp.localIso));
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(QueueError::InvalidRecord), static_cast<uint8_t>(q.enqueue(badIso)));
    oracle.expectEnqueue(badIso, false);

    // (g) Rejected event carrying route + openAccepted/chamberExit (passes Stage 11 validateEventRecord, caught by Stage 12/15 guard!)
    auto badRej = makeStampedSuccessEvent(7u, 1'600u, MaturityCategory::Mentah, SizeCategory::Sedang, false);
    badRej.stage11Event.disposition = CycleDisposition::Rejected;
    badRej.stage11Event.reason = CycleReason::Classification;
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(QueueError::InvalidRecord), static_cast<uint8_t>(q.enqueue(badRej)));
    oracle.expectEnqueue(badRej, false);

    // Valid records: Fault-before-exit, Fault-after-exit, Rejected, and Success at cycle 10.
    const auto fBefore = makeStampedFaultEvent(8u, 1'700u, false, false);
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(oracle.expectEnqueue(fBefore, true)), static_cast<uint8_t>(q.enqueue(fBefore)));
    const auto fAfter = makeStampedFaultEvent(9u, 1'800u, true, true);
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(oracle.expectEnqueue(fAfter, true)), static_cast<uint8_t>(q.enqueue(fAfter)));
    const auto rej = makeStampedRejectedEvent(10u, 1'900u);
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(oracle.expectEnqueue(rej, true)), static_cast<uint8_t>(q.enqueue(rej)));

    // Duplicate cycle 10 & stale/out-of-order cycle 9 and cycle 1!
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(QueueError::DuplicateCycle), static_cast<uint8_t>(q.enqueue(rej)));
    oracle.expectEnqueue(rej, true);

    const auto ooo9 = makeStampedSuccessEvent(9u, 2'000u, MaturityCategory::Matang, SizeCategory::Besar, false);
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(QueueError::StaleOrOutOfOrderCycle), static_cast<uint8_t>(q.enqueue(ooo9)));
    oracle.expectEnqueue(ooo9, true);

    const auto ooo1 = makeStampedSuccessEvent(1u, 2'100u, MaturityCategory::Matang, SizeCategory::Besar, false);
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(QueueError::StaleOrOutOfOrderCycle), static_cast<uint8_t>(q.enqueue(ooo1)));
    oracle.expectEnqueue(ooo1, true);

    oracle.assertMatches(q);
}

// 6. Timestamp preservation (no replay-time substitution, no NTP backfill) & latest counters/status never clobbered!
inline void test_timestamp_preservation_no_backfill_and_latest_state_not_clobbered_by_replay() {
    VirtualClock clk;
    clk.setMs(1'000u);

    // Stage 13 NetworkTimeService starts offline & unsynced.
    network_time_test::FakeWifiTransport wifi{&clk};
    network_time_test::FakeNtpTransport ntp{&clk};
    NetworkTimeService net(clk.port(), wifi.port(), ntp.port());
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(NetworkError::Ok),
                            static_cast<uint8_t>(net.begin(network_time_test::makeValidConfig())));
    net.tick(true);

    FakeBlynkTransport tr{&clk};
    CloudClient cloud(clk.port(), tr.port());
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(CloudError::Ok),
                            static_cast<uint8_t>(cloud.begin(makeValidCloudConfig())));

    event_log_test::FakeSerialSink sink;
    sink.txSpace = 512u;
    SortingOutcomePipeline pipe(sink.port(), {EventLogFormat::CsvRow, 256u, false});

    OfflineRecordQueue q;
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(QueueError::Ok), static_cast<uint8_t>(q.begin()));

    // Event #1 happens OFFLINE before NTP sync (at uptime 1,234 ms) -> MUST stay UptimeOnly ("UP:1234ms")!
    clk.setMs(1'234u);
    pipe.ingest(event_log_test::makeValidSuccessOutcome(1u, 1u, 1'234u, MaturityCategory::Mentah, SizeCategory::Kecil));
    while (pipe.hasPendingLog()) { sink.txSpace = 512u; pipe.pumpLogger(); }
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(QueueError::Ok), static_cast<uint8_t>(q.observePipeline(pipe, net)));

    // Bring WiFi + NTP online at t = 10,000 ms (epoch 1797163200 => WIB "2026-12-13 19:00:00").
    clk.setMs(10'000u);
    wifi.status = WifiTransportStatus::Connected;
    wifi.ipv4 = 0xC0A80164u;
    ntp.hasResponse = true;
    ntp.responseEpochUtcSec = 1797163200LL;
    ntp.responseSyncSeq = 1u;
    for (unsigned i = 0u; i < 10u && !net.isNtpSynchronized(); ++i) {
        clk.advanceMs(100u);
        net.tick(true);
    }
    TEST_ASSERT_TRUE(net.isNtpSynchronized());
    const uint32_t ev2Uptime = clk.nowMs();

    // Event #2 happens AFTER NTP sync at ev2Uptime (before Blynk connects) -> stamped with exact WIB time!
    pipe.ingest(event_log_test::makeValidSuccessOutcome(2u, 2u, ev2Uptime, MaturityCategory::Matang, SizeCategory::Kecil));
    while (pipe.hasPendingLog()) { sink.txSpace = 512u; pipe.pumpLogger(); }
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(QueueError::Ok), static_cast<uint8_t>(q.observePipeline(pipe, net)));

    StampedEventRecord ev2Expected{};
    TEST_ASSERT_TRUE(q.peekAt(1u, ev2Expected));
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(TimestampSource::WallClockUtcSynced),
                            static_cast<uint8_t>(ev2Expected.timestamp.source));
    const std::string ev2OriginalLocalIso(ev2Expected.timestamp.localIso);
    TEST_ASSERT_TRUE(ev2OriginalLocalIso.size() == 19u);

    // Advance time by +120 seconds (2 full minutes later!) and add Event #3 (latest counters: Mentah=1, SetMat=1, Matang=1)
    // AND transition system state to Fault before Blynk reconnects!
    clk.advanceMs(120'000u);
    net.tick(true);
    pipe.ingest(event_log_test::makeValidSuccessOutcome(3u, 3u, clk.nowMs(), MaturityCategory::SetengahMatang, SizeCategory::Sedang));
    while (pipe.hasPendingLog()) { sink.txSpace = 512u; pipe.pumpLogger(); }
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(QueueError::Ok), static_cast<uint8_t>(q.observePipeline(pipe, net)));

    const auto clkPort = clk.port();
    // Replay all 3 buffered events while live state is Fault and latest counters are {1, 1, 1, 0}!
    const SystemLiveStatus liveFault{SystemState::Fault, makeAllGatesReady()};
    bringCloudOnlineAndDrainStatusSync(clk, tr, cloud, net.status(), liveFault);
    tr.writes.clear();

    for (unsigned i = 0u; i < 200u && q.hasPending(); ++i) {
        q.stepSync(pipe, net, cloud, liveFault, &clkPort);
        clk.advanceMs(100u);
        cloud.tick(net.status(), liveFault, true);
    }
    TEST_ASSERT_TRUE(q.isEmpty());
    assertQueueConservationAndGeometryInvariants(q);

    // Verify:
    // (1) Event #1 V11 contains "UP:1234ms" (NO fabricated NTP backfill!).
    // (2) Event #2 V11 contains exact original WIB timestamp (NOT +120s replay time!).
    // (3) EVERY V8/V9/V3/V7/V14 written during replay carries LATEST counters {1,1,1} & "FAULT"/0 (NEVER historical 0 or READY!).
    std::vector<std::string> v11Lines{};
    for (const auto& w : tr.writes) {
        if (w.write.vpin == BlynkPins::kEventLog) {
            v11Lines.push_back(w.write.stringValue);
        } else if (w.write.vpin == BlynkPins::kMentahCounter) {
            TEST_ASSERT_EQUAL_INT32(1, w.write.intValue);
        } else if (w.write.vpin == BlynkPins::kSetengahMatangCounter) {
            TEST_ASSERT_EQUAL_INT32(1, w.write.intValue);
        } else if (w.write.vpin == BlynkPins::kMatangCounter) {
            TEST_ASSERT_EQUAL_INT32(1, w.write.intValue);
        } else if (w.write.vpin == BlynkPins::kSystemStatus) {
            TEST_ASSERT_EQUAL_STRING("FAULT", w.write.stringValue);
        } else if (w.write.vpin == BlynkPins::kSystemReadyIndicator) {
            TEST_ASSERT_EQUAL_INT32(0, w.write.intValue);
        }
    }
    TEST_ASSERT_EQUAL_UINT(3u, v11Lines.size());
    TEST_ASSERT_NOT_NULL(std::strstr(v11Lines[0].c_str(), "#1 UP:1234ms "));
    TEST_ASSERT_NOT_NULL(std::strstr(v11Lines[1].c_str(), ("#2 " + ev2OriginalLocalIso + " ").c_str()));
    TEST_ASSERT_NOT_NULL(std::strstr(v11Lines[2].c_str(), "#3 "));
}

// 7. Disconnect mid-replay, partial transmission failure, reconnect storm, rate-limit, and delivery honesty.
inline void test_disconnect_mid_replay_partial_transmission_reconnect_storm_and_rate_limit() {
    VirtualClock clk;
    clk.setMs(1'000u);
    FakeBlynkTransport tr{&clk};
    CloudClient cloud(clk.port(), tr.port());
    auto cCfg = makeValidCloudConfig();
    cCfg.policy.initialBackoffMs = 1'000u;
    cCfg.policy.maxBackoffMs = 4'000u;
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(CloudError::Ok), static_cast<uint8_t>(cloud.begin(cCfg)));

    const auto netOnline = makeOnlineNetwork(true);
    const SystemLiveStatus live{SystemState::Idle, makeAllGatesReady()};

    OfflineRecordQueue q;
    ReferenceFifoOracle oracle;
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(QueueError::Ok), static_cast<uint8_t>(q.begin()));
    oracle.onBegin(64u);

    const auto clkPort = clk.port();
    // Enqueue 5 events while offline.
    for (uint32_t cid = 1u; cid <= 5u; ++cid) {
        const auto ev = makeStampedSuccessEvent(cid, 1'000u + cid * 100u, MaturityCategory::Matang, SizeCategory::Sedang, false);
        TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(oracle.expectEnqueue(ev, true)), static_cast<uint8_t>(q.enqueue(ev)));
    }
    const SortingCountersSnapshot counters{0u, 0u, 5u, 0u};

    // Reconnect storm: connect & immediately drop 3 times during statusSync (before handover!).
    for (unsigned storm = 0u; storm < 3u; ++storm) {
        tr.status = BlynkTransportStatus::Connected;
        clk.advanceMs(5'000u);
        cloud.tick(netOnline, live, true);
        clk.advanceMs(100u);
        cloud.tick(netOnline, live, true);  // Now Connected with statusSyncPending=true
        TEST_ASSERT_TRUE(cloud.status().blynkConnected);
        TEST_ASSERT_TRUE(cloud.status().statusSyncPending);

        // stepCloudReplay MUST NOT hand over while statusSyncPending is true!
        const auto bc = cloud.status();
        const auto sr = q.stepCloudReplay(cloud, counters, live, &clkPort);
        oracle.onStepCloudReplayObserved(bc, sr, cloud.status());
        TEST_ASSERT_FALSE(sr.handoverSubmitted);
        TEST_ASSERT_FALSE(q.hasInFlight());

        // Drop WiFi before statusSync completes!
        tr.status = BlynkTransportStatus::Disconnected;
        clk.advanceMs(100u);
        cloud.tick(makeOfflineNetwork(), live, true);
    }
    TEST_ASSERT_EQUAL_UINT64(0u, q.status().handoverAcceptedCount);
    oracle.assertMatches(q);

    // Now come online cleanly, drain statusSync + initial C-01 counter sync until event #1 is in-flight,
    // then inject mid-batch TransportWriteFailed on the 5th pin of event #1!
    bringCloudOnlineAndDrainStatusSync(clk, tr, cloud, netOnline, live);
    for (unsigned step = 0u; step < 12u && !q.hasInFlight(); ++step) {
        const auto bc = cloud.status();
        const auto sr = q.stepCloudReplay(cloud, counters, live, &clkPort);
        oracle.onStepCloudReplayObserved(bc, sr, cloud.status());
        if (!q.hasInFlight()) {
            clk.advanceMs(100u);
            cloud.tick(netOnline, live, true);
        }
    }
    TEST_ASSERT_TRUE(q.hasInFlight());
    tr.writes.clear();
    tr.failOnWriteNumber = static_cast<int>(tr.writeCalls) + 5;  // Fail on 5th pin of event #1!

    // Step rapidly at 25 ms intervals (must enforce >= 100 ms rate limit and 1 write/tick!).
    for (unsigned step = 0u; step < 80u && cloud.status().blynkConnected; ++step) {
        const auto bc = cloud.status();
        const auto sr = q.stepCloudReplay(cloud, counters, live, &clkPort);
        oracle.onStepCloudReplayObserved(bc, sr, cloud.status());
        clk.advanceMs(25u);
        const auto tRes = cloud.tick(netOnline, live, true);
        TEST_ASSERT_TRUE(tRes.writesSubmittedThisTick <= 1u);
    }
    // Partial failure occurred: event #1 MUST still be in-flight at head, NOT dequeued!
    TEST_ASSERT_FALSE(cloud.status().blynkConnected);
    TEST_ASSERT_TRUE(cloud.hasPendingEvent());
    TEST_ASSERT_TRUE(q.hasInFlight());
    TEST_ASSERT_EQUAL_UINT16(5u, q.occupancy());

    // Reconcile observes partial failure while offline.
    {
        const auto bc = cloud.status();
        const auto sr = q.stepCloudReplay(cloud, counters, live, &clkPort);
        oracle.onStepCloudReplayObserved(bc, sr, cloud.status());
        TEST_ASSERT_EQUAL_UINT64(1u, q.status().partialTransmissionCount);
        TEST_ASSERT_TRUE(q.status().inFlightPartialWriteSeen);
        oracle.assertMatches(q);
    }

    // Reconnect and finish all 5 events while checking strict >= 100 ms spacing on every write!
    tr.failOnWriteNumber = -1;
    tr.status = BlynkTransportStatus::Connected;
    clk.advanceMs(2'000u);
    for (unsigned step = 0u; step < 500u && q.hasPending(); ++step) {
        const auto bc = cloud.status();
        const auto sr = q.stepCloudReplay(cloud, counters, live, &clkPort);
        oracle.onStepCloudReplayObserved(bc, sr, cloud.status());
        oracle.assertMatches(q);
        clk.advanceMs(50u);
        const auto tRes = cloud.tick(netOnline, live, true);
        TEST_ASSERT_TRUE(tRes.writesSubmittedThisTick <= 1u);
    }
    TEST_ASSERT_TRUE(q.isEmpty());
    TEST_ASSERT_EQUAL_UINT64(5u, q.status().locallySubmittedCount);
    TEST_ASSERT_EQUAL_UINT64(5u, q.status().deliveryUnknownCount);
    TEST_ASSERT_EQUAL_UINT64(0u, q.status().confirmedDeliveryCount);  // Honest: no cloud ACK!
    TEST_ASSERT_FALSE(q.status().deliveryConfirmationSupported);

    // Verify >= 100 ms rate spacing across ALL recorded transport writes.
    for (std::size_t i = 1u; i < tr.writes.size(); ++i) {
        TEST_ASSERT_TRUE((tr.writes[i].uptimeMs - tr.writes[i - 1u].uptimeMs) >= kMinBlynkWriteIntervalMs);
    }

    // Verify exact 5 unique V11 lines #1..#5 (zero local duplication despite partial failure!).
    const auto ids = extractSubmittedV11CycleIds(tr.writes);
    TEST_ASSERT_EQUAL_UINT(5u, ids.size());
    for (uint32_t i = 0u; i < 5u; ++i) {
        TEST_ASSERT_EQUAL_UINT32(i + 1u, ids[i]);
    }
}

// 8. Failed handover, external CloudClient::reset() before/after partial write (ambiguous), zero silent drop.
inline void test_failed_handover_external_cloud_reset_ambiguous_submission_and_no_silent_drop() {
    VirtualClock clk;
    clk.setMs(1'000u);
    FakeBlynkTransport tr{&clk};
    CloudClient cloud(clk.port(), tr.port());

    const auto netOnline = makeOnlineNetwork(true);
    const SystemLiveStatus live{SystemState::Idle, makeAllGatesReady()};
    const SortingCountersSnapshot counters{1u, 0u, 0u, 0u};

    OfflineRecordQueue q;
    ReferenceFifoOracle oracle;
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(QueueError::Ok), static_cast<uint8_t>(q.begin()));
    oracle.onBegin(64u);

    const auto clkPort = clk.port();
    const auto ev1 = makeStampedSuccessEvent(1u, 1'000u, MaturityCategory::Mentah, SizeCategory::Sedang, false);
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(oracle.expectEnqueue(ev1, true)), static_cast<uint8_t>(q.enqueue(ev1)));

    // (a) CloudClient uninitialized -> returns CloudNotConfigured, record stays safely queued!
    {
        const auto sr = q.stepCloudReplay(cloud, counters, live, &clkPort);
        TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(QueueError::CloudNotConfigured), static_cast<uint8_t>(sr.error));
        TEST_ASSERT_EQUAL_UINT16(1u, q.occupancy());
        TEST_ASSERT_FALSE(q.hasInFlight());
    }

    // (b) Connect CloudClient; handover rejected due to invalid counters (> INT32_MAX) -> record NOT dequeued!
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(CloudError::Ok),
                            static_cast<uint8_t>(cloud.begin(makeValidCloudConfig())));
    bringCloudOnlineAndDrainStatusSync(clk, tr, cloud, netOnline, live);
    {
        SortingCountersSnapshot badCounters{0x80000000u, 0u, 0u, 0u};
        const auto bc = cloud.status();
        const auto sr = q.stepCloudReplay(cloud, badCounters, live, &clkPort);
        oracle.onStepCloudReplayObserved(bc, sr, cloud.status());
        TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(QueueError::HandoverRejected), static_cast<uint8_t>(sr.error));
        TEST_ASSERT_EQUAL_UINT64(1u, q.status().handoverFailedCount);
        TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(RecordDeliveryState::SubmissionFailed),
                                static_cast<uint8_t>(q.status().lastRecordState));
        TEST_ASSERT_EQUAL_UINT16(1u, q.occupancy());
        oracle.assertMatches(q);
    }

    // (c) Valid handover accepted (after mandatory C-01 initial counter sync) -> external cloud.reset() BEFORE any write -> clean requeue, ambiguous == 0!
    for (unsigned step = 0u; step < 12u && !q.hasInFlight(); ++step) {
        const auto bc = cloud.status();
        const auto sr = q.stepCloudReplay(cloud, counters, live, &clkPort);
        oracle.onStepCloudReplayObserved(bc, sr, cloud.status());
        oracle.assertMatches(q);
        if (!q.hasInFlight()) {
            clk.advanceMs(100u);
            cloud.tick(netOnline, live, true);
        }
    }
    TEST_ASSERT_TRUE(q.hasInFlight());
    TEST_ASSERT_TRUE(cloud.hasPendingEvent());
    cloud.reset();  // Abrupt external reset BEFORE any pin write!
    {
        const auto bc = cloud.status();
        const auto sr = q.stepCloudReplay(cloud, counters, live, &clkPort);
        oracle.onStepCloudReplayObserved(bc, sr, cloud.status());
        TEST_ASSERT_TRUE(sr.inFlightRequeued);
        TEST_ASSERT_FALSE(sr.ambiguousDetected);
        TEST_ASSERT_EQUAL_UINT64(1u, q.status().requeuedAfterLossCount);
        TEST_ASSERT_EQUAL_UINT64(0u, q.status().ambiguousSubmissionCount);
        TEST_ASSERT_EQUAL_UINT16(1u, q.occupancy());  // ZERO silent drop!
        oracle.assertMatches(q);
    }

    // (d) Re-init & reconnect CloudClient -> handover -> send 3 pins -> abrupt cloud.reset() -> AMBIGUOUS detected & requeued!
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(CloudError::Ok),
                            static_cast<uint8_t>(cloud.begin(makeValidCloudConfig())));
    bringCloudOnlineAndDrainStatusSync(clk, tr, cloud, netOnline, live);
    tr.writes.clear();
    for (unsigned step = 0u; step < 12u && !q.hasInFlight(); ++step) {
        const auto bc = cloud.status();
        const auto sr = q.stepCloudReplay(cloud, counters, live, &clkPort);
        oracle.onStepCloudReplayObserved(bc, sr, cloud.status());
        oracle.assertMatches(q);
        if (!q.hasInFlight()) {
            clk.advanceMs(100u);
            cloud.tick(netOnline, live, true);
        }
    }
    TEST_ASSERT_TRUE(q.hasInFlight());
    for (unsigned p = 0u; p < 3u; ++p) {
        clk.advanceMs(100u);
        cloud.tick(netOnline, live, true);
        const auto bc = cloud.status();
        const auto sr = q.stepCloudReplay(cloud, counters, live, &clkPort);
        oracle.onStepCloudReplayObserved(bc, sr, cloud.status());
    }
    TEST_ASSERT_TRUE(q.status().inFlightPartialWriteSeen);
    cloud.reset();  // Abrupt external reset AFTER 3 pins were already sent (ambiguous partial transmission)!
    {
        const auto bc = cloud.status();
        const auto sr = q.stepCloudReplay(cloud, counters, live, &clkPort);
        oracle.onStepCloudReplayObserved(bc, sr, cloud.status());
        TEST_ASSERT_TRUE(sr.inFlightRequeued);
        TEST_ASSERT_TRUE(sr.ambiguousDetected);
        TEST_ASSERT_EQUAL_UINT64(2u, q.status().requeuedAfterLossCount);
        TEST_ASSERT_EQUAL_UINT64(1u, q.status().ambiguousSubmissionCount);
        TEST_ASSERT_EQUAL_UINT16(1u, q.occupancy());
        oracle.assertMatches(q);
    }

    // (e) Re-init & reconnect again -> record completes cleanly!
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(CloudError::Ok),
                            static_cast<uint8_t>(cloud.begin(makeValidCloudConfig())));
    bringCloudOnlineAndDrainStatusSync(clk, tr, cloud, netOnline, live);
    for (unsigned step = 0u; step < 80u && q.hasPending(); ++step) {
        const auto bc = cloud.status();
        const auto sr = q.stepCloudReplay(cloud, counters, live, &clkPort);
        oracle.onStepCloudReplayObserved(bc, sr, cloud.status());
        oracle.assertMatches(q);
        clk.advanceMs(100u);
        cloud.tick(netOnline, live, true);
    }
    TEST_ASSERT_TRUE(q.isEmpty());
    TEST_ASSERT_EQUAL_UINT64(1u, q.status().locallySubmittedCount);
    oracle.assertMatches(q);
}

// 9. New live event arriving during backlog replay enters tail (FIFO) and never bypasses backlog.
inline void test_new_live_event_during_backlog_replay_follows_fifo_and_updates_latest_counters() {
    VirtualClock clk;
    clk.setMs(1'000u);
    FakeBlynkTransport tr{&clk};
    CloudClient cloud(clk.port(), tr.port());
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(CloudError::Ok),
                            static_cast<uint8_t>(cloud.begin(makeValidCloudConfig())));

    const auto netOnline = makeOnlineNetwork(true);
    const SystemLiveStatus live{SystemState::Idle, makeAllGatesReady()};

    OfflineRecordQueue q;
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(QueueError::Ok), static_cast<uint8_t>(q.begin()));

    // Queue 3 offline events (#1, #2, #3).
    for (uint32_t cid = 1u; cid <= 3u; ++cid) {
        TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(QueueError::Ok),
                                static_cast<uint8_t>(q.enqueue(makeStampedSuccessEvent(cid, 1'000u + cid * 100u, MaturityCategory::Mentah, SizeCategory::Sedang, false))));
    }
    SortingCountersSnapshot counters{3u, 0u, 0u, 0u};

    bringCloudOnlineAndDrainStatusSync(clk, tr, cloud, netOnline, live);
    tr.writes.clear();

    const auto clkPort = clk.port();
    // Start replaying #1 (wait for C-01 initial counter sync, then send 4 pins of #1).
    for (unsigned step = 0u; step < 12u && !q.hasInFlight(); ++step) {
        q.stepCloudReplay(cloud, counters, live, &clkPort);
        clk.advanceMs(100u);
        cloud.tick(netOnline, live, true);
    }
    TEST_ASSERT_TRUE(q.hasInFlight());
    for (unsigned step = 0u; step < 4u; ++step) {
        q.stepCloudReplay(cloud, counters, live, &clkPort);
        clk.advanceMs(100u);
        cloud.tick(netOnline, live, true);
    }
    TEST_ASSERT_TRUE(q.hasInFlight());
    TEST_ASSERT_EQUAL_UINT32(1u, q.status().inFlightCycleId);

    // While #1 is in-flight, TWO new live events (#4, #5) arrive!
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(QueueError::Ok),
                            static_cast<uint8_t>(q.enqueue(makeStampedSuccessEvent(4u, clk.nowMs(), MaturityCategory::Matang, SizeCategory::Besar, true))));
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(QueueError::Ok),
                            static_cast<uint8_t>(q.enqueue(makeStampedSuccessEvent(5u, clk.nowMs() + 10u, MaturityCategory::SetengahMatang, SizeCategory::Kecil, true))));
    counters.matangCount = 1u;
    counters.setengahMatangCount = 1u;

    // Drain all 5 events; verify strict FIFO order #1, #2, #3, #4, #5 and latest counter sync without starvation!
    for (unsigned step = 0u; step < 300u && q.hasPending(); ++step) {
        q.stepCloudReplay(cloud, counters, live, &clkPort);
        clk.advanceMs(100u);
        cloud.tick(netOnline, live, true);
    }
    TEST_ASSERT_TRUE(q.isEmpty());
    assertQueueConservationAndGeometryInvariants(q);

    const auto ids = extractSubmittedV11CycleIds(tr.writes);
    TEST_ASSERT_EQUAL_UINT(5u, ids.size());
    for (uint32_t i = 0u; i < 5u; ++i) {
        TEST_ASSERT_EQUAL_UINT32(i + 1u, ids[i]);
    }
    // Last V8/V9/V3 writes must equal {3, 1, 1}.
    int32_t lastV8 = -1, lastV9 = -1, lastV3 = -1;
    for (const auto& w : tr.writes) {
        if (w.write.vpin == BlynkPins::kMentahCounter) lastV8 = w.write.intValue;
        if (w.write.vpin == BlynkPins::kSetengahMatangCounter) lastV9 = w.write.intValue;
        if (w.write.vpin == BlynkPins::kMatangCounter) lastV3 = w.write.intValue;
    }
    TEST_ASSERT_EQUAL_INT32(3, lastV8);
    TEST_ASSERT_EQUAL_INT32(1, lastV9);
    TEST_ASSERT_EQUAL_INT32(1, lastV3);
}

// 10. Remote V4=0 stop command during 10-record backlog replay is honored immediately (zero starvation).
inline void test_remote_v4_stop_during_backlog_replay_without_starvation() {
    VirtualClock clk;
    clk.setMs(1'000u);
    FakeBlynkTransport tr{&clk};
    CloudClient cloud(clk.port(), tr.port());
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(CloudError::Ok),
                            static_cast<uint8_t>(cloud.begin(makeValidCloudConfig())));

    const auto netOnline = makeOnlineNetwork(true);
    const SystemLiveStatus live{SystemState::Idle, makeAllGatesReady()};

    OfflineRecordQueue q;
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(QueueError::Ok), static_cast<uint8_t>(q.begin()));
    for (uint32_t cid = 1u; cid <= 10u; ++cid) {
        TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(QueueError::Ok),
                                static_cast<uint8_t>(q.enqueue(makeStampedSuccessEvent(cid, 1'000u + cid * 50u, MaturityCategory::Matang, SizeCategory::Sedang, false))));
    }
    const SortingCountersSnapshot counters{0u, 0u, 10u, 0u};

    bringCloudOnlineAndDrainStatusSync(clk, tr, cloud, netOnline, live);
    tr.writes.clear();

    const auto clkPort = clk.port();
    // Start replaying #1 (wait for C-01 initial counter sync, then send 2 pins while 10 remain pending).
    for (unsigned step = 0u; step < 12u && !q.hasInFlight(); ++step) {
        q.stepCloudReplay(cloud, counters, live, &clkPort);
        clk.advanceMs(100u);
        cloud.tick(netOnline, live, true);
    }
    TEST_ASSERT_TRUE(q.hasInFlight());
    for (unsigned step = 0u; step < 2u; ++step) {
        q.stepCloudReplay(cloud, counters, live, &clkPort);
        clk.advanceMs(100u);
        cloud.tick(netOnline, live, true);
    }
    TEST_ASSERT_TRUE(q.hasInFlight());
    TEST_ASSERT_EQUAL_UINT16(10u, q.occupancy());

    // Push remote V4=0 stop during active backlog replay -> MUST be accepted on the VERY NEXT tick!
    const uint32_t sess = cloud.status().activeSessionId;
    tr.incomingCommands.push({BlynkPins::kAutoMode, 0, sess, 1u, false});
    clk.advanceMs(100u);
    const auto cmdTick = cloud.tick(netOnline, live, true);
    TEST_ASSERT_TRUE(cmdTick.commandReceivedThisTick);
    TEST_ASSERT_TRUE(cmdTick.commandAcceptedThisTick);
    TEST_ASSERT_TRUE(cloud.isRemotePaused());
    TEST_ASSERT_TRUE(cloud.status().statusSyncPending);

    // Next outbound writes MUST prioritize statusSync (V14=0) BEFORE finishing backlog #1!
    bool sawV14ZeroBeforeV11 = false;
    bool sawV11 = false;
    for (unsigned step = 0u; step < 10u && !sawV14ZeroBeforeV11; ++step) {
        q.stepCloudReplay(cloud, counters, live, &clkPort);
        clk.advanceMs(100u);
        cloud.tick(netOnline, live, true);
        for (const auto& w : tr.writes) {
            if (w.write.vpin == BlynkPins::kEventLog) sawV11 = true;
            if (w.write.vpin == BlynkPins::kSystemReadyIndicator && w.write.intValue == 0 && !sawV11) {
                sawV14ZeroBeforeV11 = true;
            }
        }
    }
    TEST_ASSERT_TRUE(sawV14ZeroBeforeV11);
    assertQueueConservationAndGeometryInvariants(q);
}

// 11. Reset session, power-loss semantics, adoptPendingFromCloud, and Option A timing overrun detection.
inline void test_reset_session_power_loss_semantics_adopt_and_timing_overrun() {
    VirtualClock clk;
    clk.setMs(1'000u);
    FakeBlynkTransport tr{&clk};
    CloudClient cloud(clk.port(), tr.port());
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(CloudError::Ok),
                            static_cast<uint8_t>(cloud.begin(makeValidCloudConfig())));

    OfflineRecordQueue q;
    OfflineQueueConfig cfg{};
    cfg.capacity = 2u;
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(QueueError::Ok), static_cast<uint8_t>(q.begin(cfg)));

    // adoptPendingFromCloud when CloudClient holds cycle #1 -> transfers cleanly!
    const SystemLiveStatus live{SystemState::Idle, makeAllGatesReady()};
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(CloudError::Ok),
                            static_cast<uint8_t>(cloud.submitCycleEvent(
                                makeStampedSuccessEvent(1u, 1'000u, MaturityCategory::Mentah, SizeCategory::Kecil, false),
                                {1u, 0u, 0u, 0u}, live)));
    TEST_ASSERT_TRUE(cloud.hasPendingEvent());
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(QueueError::Ok),
                            static_cast<uint8_t>(q.adoptPendingFromCloud(cloud)));
    TEST_ASSERT_FALSE(cloud.hasPendingEvent());
    TEST_ASSERT_EQUAL_UINT16(1u, q.occupancy());

    // Fill slot 2 so queue is full, then put cycle #3 in CloudClient -> adoptPendingFromCloud MUST NOT drop it!
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(QueueError::Ok),
                            static_cast<uint8_t>(q.enqueue(makeStampedSuccessEvent(2u, 1'100u, MaturityCategory::Matang, SizeCategory::Besar, false))));
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(CloudError::Ok),
                            static_cast<uint8_t>(cloud.submitCycleEvent(
                                makeStampedSuccessEvent(3u, 1'200u, MaturityCategory::Matang, SizeCategory::Sedang, false),
                                {1u, 0u, 2u, 0u}, live)));
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(QueueError::QueueFull),
                            static_cast<uint8_t>(q.adoptPendingFromCloud(cloud)));
    TEST_ASSERT_TRUE(cloud.hasPendingEvent());  // Preserved intact inside CloudClient!
    TEST_ASSERT_EQUAL_UINT64(0u, q.status().droppedOverflowCount);  // Pre-check refused without polluting intake!

    // resetSession() explicitly accounts cleared RAM records (2) and re-opens cycleId=1 for new session!
    q.resetSession();
    TEST_ASSERT_TRUE(q.isEmpty());
    TEST_ASSERT_EQUAL_UINT64(2u, q.status().clearedOnResetCount);
    assertQueueConservationAndGeometryInvariants(q);
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(QueueError::Ok),
                            static_cast<uint8_t>(q.enqueue(makeStampedSuccessEvent(1u, 2'000u, MaturityCategory::Mentah, SizeCategory::Sedang, false))));
    assertQueueConservationAndGeometryInvariants(q);

    // Timing overrun (> 4,000 us) on stepCloudReplay via custom slow clock port!
    struct SlowClock {
        uint32_t ms = 3'000u;
        uint32_t us = 3'000'000u;
        uint32_t stepUs = 4'500u;
    } slowClk;
    MonotonicClockPort slowPort{
        &slowClk,
        [](void* ctx) { return static_cast<SlowClock*>(ctx)->ms; },
        [](void* ctx) {
            auto& c = *static_cast<SlowClock*>(ctx);
            const uint32_t v = c.us;
            c.us += c.stepUs;
            return v;
        }
    };
    const auto ovRes = q.stepCloudReplay(cloud, {1u, 0u, 2u, 0u}, live, &slowPort);
    TEST_ASSERT_TRUE(ovRes.timingOverrun);
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(QueueError::TimingOverrun), static_cast<uint8_t>(ovRes.error));
    TEST_ASSERT_EQUAL_UINT32(1u, q.status().timingOverrunCount);
    TEST_ASSERT_TRUE(q.status().lastStepOverrun);

    // Full power-loss reset() clears all volatile RAM state and marks Uninitialized.
    q.reset();
    TEST_ASSERT_FALSE(q.isInitialized());
    TEST_ASSERT_TRUE(q.isEmpty());
    TEST_ASSERT_EQUAL_UINT64(0u, q.status().totalAdmittedCount);
    assertQueueConservationAndGeometryInvariants(q);
}

// 12. Long offline sequence exceeding SSOT capacity 64 (80 offline + 5 post-reconnect) with full replay & conservation.
inline void test_long_offline_sequence_exceeding_capacity_64_and_full_replay_conservation() {
    VirtualClock clk;
    clk.setMs(1'000u);
    FakeBlynkTransport tr{&clk};
    CloudClient cloud(clk.port(), tr.port());
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(CloudError::Ok),
                            static_cast<uint8_t>(cloud.begin(makeValidCloudConfig())));

    const auto netOnline = makeOnlineNetwork(true);
    const SystemLiveStatus live{SystemState::Idle, makeAllGatesReady()};

    OfflineRecordQueue q;
    ReferenceFifoOracle oracle;
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(QueueError::Ok), static_cast<uint8_t>(q.begin()));
    oracle.onBegin(64u);

    // 80 offline fruits: 64 admitted (#1..#64), 16 dropped overflow (#65..#80).
    SortingCountersSnapshot counters{0u, 0u, 0u, 0u};
    for (uint32_t cid = 1u; cid <= 80u; ++cid) {
        const auto mat = static_cast<MaturityCategory>(cid % 3u);
        const auto sz = static_cast<SizeCategory>((cid / 3u) % 3u);
        const auto ev = makeStampedSuccessEvent(cid, 1'000u + cid * 100u, mat, sz, false);
        TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(oracle.expectEnqueue(ev, true)),
                                static_cast<uint8_t>(q.enqueue(ev)));
        if (mat == MaturityCategory::Mentah) ++counters.mentahCount;
        else if (mat == MaturityCategory::SetengahMatang) ++counters.setengahMatangCount;
        else ++counters.matangCount;
    }
    TEST_ASSERT_EQUAL_UINT16(64u, q.occupancy());
    TEST_ASSERT_EQUAL_UINT16(64u, q.status().peakOccupancy);
    TEST_ASSERT_EQUAL_UINT64(64u, q.status().totalAdmittedCount);
    TEST_ASSERT_EQUAL_UINT64(16u, q.status().droppedOverflowCount);
    TEST_ASSERT_EQUAL_UINT32(80u, q.status().lastDroppedCycleId);
    oracle.assertMatches(q);

    // Reconnect and replay all 64 buffered records cleanly!
    bringCloudOnlineAndDrainStatusSync(clk, tr, cloud, netOnline, live);
    tr.writes.clear();

    const auto clkPort = clk.port();
    // Drain 10 records, then enqueue 5 new post-reconnect records (#81..#85) while 54 remain!
    bool injectedPostReconnect = false;
    for (unsigned step = 0u; step < 3'000u && q.hasPending(); ++step) {
        const auto bc = cloud.status();
        const auto sr = q.stepCloudReplay(cloud, counters, live, &clkPort);
        oracle.onStepCloudReplayObserved(bc, sr, cloud.status());
        if (!injectedPostReconnect && q.status().locallySubmittedCount == 10u) {
            injectedPostReconnect = true;
            for (uint32_t cid = 81u; cid <= 85u; ++cid) {
                const auto ev = makeStampedSuccessEvent(cid, clk.nowMs() + cid, MaturityCategory::Matang, SizeCategory::Besar, true);
                TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(oracle.expectEnqueue(ev, true)),
                                        static_cast<uint8_t>(q.enqueue(ev)));
                ++counters.matangCount;
            }
        }
        clk.advanceMs(100u);
        cloud.tick(netOnline, live, true);
    }
    TEST_ASSERT_TRUE(injectedPostReconnect);
    TEST_ASSERT_TRUE(q.isEmpty());
    oracle.assertMatches(q);
    TEST_ASSERT_EQUAL_UINT64(69u, q.status().locallySubmittedCount);
    TEST_ASSERT_EQUAL_UINT64(16u, q.status().droppedOverflowCount);

    const auto ids = extractSubmittedV11CycleIds(tr.writes);
    TEST_ASSERT_EQUAL_UINT(69u, ids.size());
    for (uint32_t i = 0u; i < 64u; ++i) {
        TEST_ASSERT_EQUAL_UINT32(i + 1u, ids[i]);
    }
    for (uint32_t i = 0u; i < 5u; ++i) {
        TEST_ASSERT_EQUAL_UINT32(81u + i, ids[64u + i]);
    }
}

// 13. Exhaustive small-capacity sequences (cap = 1, 2, 3) against independent ReferenceFifoOracle.
inline void test_exhaustive_small_capacity_sequences_against_independent_fifo_oracle() {
    // Actions over 4-step sequences: 0=EnqueueValid, 1=StepOnline, 2=DisconnectAndDrop, 3=CloudReset.
    // 4^4 = 256 sequences x 3 capacities (1, 2, 3) = 768 exhaustive small-domain sequences!
    unsigned totalSequences = 0u;
    for (uint16_t cap = 1u; cap <= 3u; ++cap) {
        for (unsigned mask = 0u; mask < 256u; ++mask) {
            VirtualClock clk;
            clk.setMs(1'000u);
            FakeBlynkTransport tr{&clk};
            CloudClient cloud(clk.port(), tr.port());
            auto cCfg = makeValidCloudConfig();
            cCfg.policy.initialBackoffMs = 500u;
            cCfg.policy.maxBackoffMs = 1'000u;
            TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(CloudError::Ok), static_cast<uint8_t>(cloud.begin(cCfg)));

            OfflineRecordQueue q;
            ReferenceFifoOracle oracle;
            OfflineQueueConfig qCfg{};
            qCfg.capacity = cap;
            TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(QueueError::Ok), static_cast<uint8_t>(q.begin(qCfg)));
            oracle.onBegin(cap);

            const auto clkPort = clk.port();
            const auto netOnline = makeOnlineNetwork(true);
            const SystemLiveStatus live{SystemState::Idle, makeAllGatesReady()};
            SortingCountersSnapshot counters{0u, 0u, 0u, 0u};
            uint32_t nextCid = 1u;

            for (unsigned d = 0u; d < 4u; ++d) {
                const unsigned op = (mask >> (d * 2u)) & 3u;
                if (op == 0u) {
                    const auto ev = makeStampedSuccessEvent(nextCid, clk.nowMs(), MaturityCategory::Matang, SizeCategory::Sedang, false);
                    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(oracle.expectEnqueue(ev, true)),
                                            static_cast<uint8_t>(q.enqueue(ev)));
                    ++counters.matangCount;
                    nextCid = nextNonZeroCycleId(nextCid);
                } else if (op == 1u) {
                    if (!cloud.status().blynkConnected) {
                        if (cloud.status().blynkState == BlynkConnectionState::Uninitialized) {
                            TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(CloudError::Ok),
                                                    static_cast<uint8_t>(cloud.begin(cCfg)));
                        }
                        bringCloudOnlineAndDrainStatusSync(clk, tr, cloud, netOnline, live);
                    }
                    // Run 16 ticks (enough to complete 1 full 14-pin record!).
                    for (unsigned t = 0u; t < 16u; ++t) {
                        const auto bc = cloud.status();
                        const auto sr = q.stepCloudReplay(cloud, counters, live, &clkPort);
                        oracle.onStepCloudReplayObserved(bc, sr, cloud.status());
                        clk.advanceMs(100u);
                        cloud.tick(netOnline, live, true);
                    }
                } else if (op == 2u) {
                    tr.status = BlynkTransportStatus::Disconnected;
                    clk.advanceMs(100u);
                    cloud.tick(makeOfflineNetwork(), live, true);
                    const auto bc = cloud.status();
                    const auto sr = q.stepCloudReplay(cloud, counters, live, &clkPort);
                    oracle.onStepCloudReplayObserved(bc, sr, cloud.status());
                } else {
                    cloud.reset();
                    const auto bc = cloud.status();
                    const auto sr = q.stepCloudReplay(cloud, counters, live, &clkPort);
                    oracle.onStepCloudReplayObserved(bc, sr, cloud.status());
                }
                oracle.assertMatches(q);
            }
            ++totalSequences;
        }
    }
    TEST_ASSERT_EQUAL_UINT(768u, totalSequences);
}

// 14. Fixed-seed 4,000-step randomized fault injection against independent ReferenceFifoOracle.
inline void test_fixed_seed_4000_step_randomized_fault_injection_against_fifo_oracle() {
    uint32_t rng = 0xEC010015u;
    auto nextRand = [&]() -> uint32_t {
        rng ^= (rng << 13u);
        rng ^= (rng >> 17u);
        rng ^= (rng << 5u);
        return rng;
    };

    VirtualClock clk;
    clk.setMs(1'000u);
    FakeBlynkTransport tr{&clk};
    CloudClient cloud(clk.port(), tr.port());
    auto cCfg = makeValidCloudConfig();
    cCfg.policy.initialBackoffMs = 500u;
    cCfg.policy.maxBackoffMs = 2'000u;
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(CloudError::Ok), static_cast<uint8_t>(cloud.begin(cCfg)));

    OfflineRecordQueue q;
    ReferenceFifoOracle oracle;
    OfflineQueueConfig qCfg{};
    qCfg.capacity = 5u;  // Small capacity maximizes wraparound, full, and overflow stress!
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(QueueError::Ok), static_cast<uint8_t>(q.begin(qCfg)));
    oracle.onBegin(5u);

    const auto clkPort = clk.port();
    bool wifiUp = true;
    uint32_t nextCid = 0xFFFFFFFAu;  // Start near UINT32_MAX to stress rollover live!
    SortingCountersSnapshot counters{0u, 0u, 0u, 0u};
    SystemLiveStatus live{SystemState::Idle, makeAllGatesReady()};
    uint32_t cmdSeq = 1u;

    for (unsigned step = 0u; step < 4'000u; ++step) {
        const uint32_t r = nextRand();
        const unsigned action = r % 100u;

        if (action < 12u) {
            // Valid new event (mix of Success, Fault-after-exit, Fault-before-exit, Rejected).
            StampedEventRecord ev{};
            const unsigned kind = (r >> 8u) % 4u;
            if (kind == 0u) {
                ev = makeStampedSuccessEvent(nextCid, clk.nowMs(),
                                             static_cast<MaturityCategory>((r >> 12u) % 3u),
                                             static_cast<SizeCategory>((r >> 14u) % 3u),
                                             (r & 0x10000u) != 0u);
            } else if (kind == 1u) {
                ev = makeStampedFaultEvent(nextCid, clk.nowMs(), true, false);
            } else if (kind == 2u) {
                ev = makeStampedFaultEvent(nextCid, clk.nowMs(), false, false);
            } else {
                ev = makeStampedRejectedEvent(nextCid, clk.nowMs());
            }
            const auto expected = oracle.expectEnqueue(ev, true);
            const auto actual = q.enqueue(ev);
            TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(expected), static_cast<uint8_t>(actual));
            ++counters.matangCount;
            nextCid = nextNonZeroCycleId(nextCid);
        } else if (action < 15u) {
            // Invalid record injection.
            auto bad = makeStampedSuccessEvent(nextCid, clk.nowMs(), MaturityCategory::Matang, SizeCategory::Sedang, false);
            bad.stage11Event.record.measurement.size.estimatedDiameterMm = std::numeric_limits<float>::infinity();
            TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(oracle.expectEnqueue(bad, false)),
                                    static_cast<uint8_t>(q.enqueue(bad)));
        } else if (action < 18u && oracle.hasSeenCycle) {
            // Duplicate or stale injection.
            const uint32_t dupCid = (r & 1u) ? oracle.lastSeenIntakeCycleId : (oracle.lastSeenIntakeCycleId - 1u);
            if (dupCid != 0u) {
                const auto dup = makeStampedSuccessEvent(dupCid, clk.nowMs(), MaturityCategory::Mentah, SizeCategory::Kecil, false);
                TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(oracle.expectEnqueue(dup, true)),
                                        static_cast<uint8_t>(q.enqueue(dup)));
            }
        } else if (action < 20u) {
            // Toggle WiFi/Blynk link.
            wifiUp = !wifiUp;
            tr.status = wifiUp ? BlynkTransportStatus::Connected : BlynkTransportStatus::Disconnected;
            tr.acceptWrite = wifiUp;
        } else if (action < 22u) {
            // Single partial write failure.
            tr.acceptWrite = false;
        } else if (action < 23u) {
            // Abrupt CloudClient reset + re-init!
            cloud.reset();
            const auto bc = cloud.status();
            const auto sr = q.stepCloudReplay(cloud, counters, live, &clkPort);
            oracle.onStepCloudReplayObserved(bc, sr, cloud.status());
            TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(CloudError::Ok), static_cast<uint8_t>(cloud.begin(cCfg)));
            cmdSeq = 1u;
            tr.status = wifiUp ? BlynkTransportStatus::Connected : BlynkTransportStatus::Disconnected;
            tr.acceptWrite = true;
        } else if (action < 25u && cloud.status().blynkConnected) {
            // Inject remote V4 toggle!
            tr.incomingCommands.push({BlynkPins::kAutoMode, static_cast<int32_t>(r & 1u),
                                      cloud.status().activeSessionId, cmdSeq++, false});
        } else {
            // Normal replay + cloud tick step.
            tr.acceptWrite = true;
            if (wifiUp && tr.status == BlynkTransportStatus::Disconnected) {
                tr.status = BlynkTransportStatus::Connected;
            }
        }

        // Advance clock and step both queue and cloud.
        clk.advanceMs(100u);
        const auto netSnap = wifiUp ? makeOnlineNetwork(true) : makeOfflineNetwork();
        cloud.tick(netSnap, live, true);
        const auto bc = cloud.status();
        const auto sr = q.stepCloudReplay(cloud, counters, live, &clkPort);
        oracle.onStepCloudReplayObserved(bc, sr, cloud.status());
        oracle.assertMatches(q);
    }

    // Confirm substantial real exercise happened across all fault/recovery classes (4,000 steps).
    TEST_ASSERT_GREATER_OR_EQUAL_UINT64(50u, q.status().totalAdmittedCount);
    TEST_ASSERT_GREATER_OR_EQUAL_UINT64(5u, q.status().droppedOverflowCount);
    TEST_ASSERT_GREATER_OR_EQUAL_UINT64(20u, q.status().locallySubmittedCount);
    TEST_ASSERT_GREATER_OR_EQUAL_UINT64(1u, q.status().requeuedAfterLossCount);
    TEST_ASSERT_GREATER_OR_EQUAL_UINT64(1u, q.status().partialTransmissionCount);
    TEST_ASSERT_EQUAL_UINT64(0u, q.status().confirmedDeliveryCount);
}

// 17. Remediation C-01: adoptPendingFromCloud & q.resetSession() MUST NEVER let CloudClient's stale
// latestCounters_ clobber newer counters on Blynk.
inline void test_remediation_c01_adopt_and_reset_session_never_clobber_blynk_with_stale_cloud_counters() {
    VirtualClock clk;
    clk.setMs(1'000u);
    FakeBlynkTransport tr{&clk};
    CloudClient cloud(clk.port(), tr.port());
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(CloudError::Ok),
                            static_cast<uint8_t>(cloud.begin(makeValidCloudConfig())));

    const auto netOnline = makeOnlineNetwork(true);
    const SystemLiveStatus live{SystemState::Idle, makeAllGatesReady()};
    const auto clkPort = clk.port();

    // Proof A: Stage 14 -> Stage 15 adoptPendingFromCloud when CloudClient already has hasLatestStatus_ == true ({1,0,0,0}).
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(CloudError::Ok),
                            static_cast<uint8_t>(cloud.submitCycleEvent(
                                makeStampedSuccessEvent(1u, 1'000u, MaturityCategory::Mentah, SizeCategory::Kecil, false),
                                {1u, 0u, 0u, 0u}, live)));
    OfflineRecordQueue q;
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(QueueError::Ok), static_cast<uint8_t>(q.begin()));
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(QueueError::Ok), static_cast<uint8_t>(q.adoptPendingFromCloud(cloud)));
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(QueueError::Ok),
                            static_cast<uint8_t>(q.enqueue(makeStampedSuccessEvent(2u, 1'200u, MaturityCategory::Mentah, SizeCategory::Sedang, false))));

    bringCloudOnlineAndDrainStatusSync(clk, tr, cloud, netOnline, live);
    tr.writes.clear();

    const SortingCountersSnapshot latestA{2u, 0u, 0u, 0u};
    for (unsigned step = 0u; step < 120u && q.hasPending(); ++step) {
        q.stepCloudReplay(cloud, latestA, live, &clkPort);
        clk.advanceMs(100u);
        cloud.tick(netOnline, live, true);
    }
    TEST_ASSERT_TRUE(q.isEmpty());
    int32_t lastV8 = -1;
    for (const auto& w : tr.writes) {
        if (w.write.vpin == BlynkPins::kMentahCounter) lastV8 = w.write.intValue;
    }
    TEST_ASSERT_EQUAL_INT32(2, lastV8);

    // Proof B: q.resetSession() while cloud still holds Session 1 counters ({0,0,5,0}).
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(CloudError::Ok),
                            static_cast<uint8_t>(cloud.updateLiveStatus({0u, 0u, 5u, 0u}, live)));
    for (unsigned i = 0u; i < 15u && cloud.status().statusSyncPending; ++i) {
        clk.advanceMs(100u);
        cloud.tick(netOnline, live, true);
    }
    cloud.resetSession();
    // Re-seed cloud with stale Session 1 counter {0,0,5,0} then reset q only!
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(CloudError::Ok),
                            static_cast<uint8_t>(cloud.updateLiveStatus({0u, 0u, 5u, 0u}, live)));
    for (unsigned i = 0u; i < 15u && cloud.status().statusSyncPending; ++i) {
        clk.advanceMs(100u);
        cloud.tick(netOnline, live, true);
    }
    q.resetSession();
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(QueueError::Ok),
                            static_cast<uint8_t>(q.enqueue(makeStampedSuccessEvent(1u, clk.nowMs(), MaturityCategory::Mentah, SizeCategory::Besar, true))));
    tr.writes.clear();

    const SortingCountersSnapshot latestB{1u, 0u, 0u, 0u};
    for (unsigned step = 0u; step < 80u && q.hasPending(); ++step) {
        q.stepCloudReplay(cloud, latestB, live, &clkPort);
        clk.advanceMs(100u);
        cloud.tick(netOnline, live, true);
    }
    TEST_ASSERT_TRUE(q.isEmpty());
    int32_t lastV3B = -1;
    int32_t lastV8B = -1;
    for (const auto& w : tr.writes) {
        if (w.write.vpin == BlynkPins::kMatangCounter) lastV3B = w.write.intValue;
        if (w.write.vpin == BlynkPins::kMentahCounter) lastV8B = w.write.intValue;
    }
    TEST_ASSERT_EQUAL_INT32(0, lastV3B);
    TEST_ASSERT_EQUAL_INT32(1, lastV8B);
}

// 18. Remediation C-02: rapid transitions across 8 SORTING sub-states & non-Blynk gate flags
// MUST NOT livelock statusSync or starve backlog replay, while urgent Fault still preempts immediately.
inline void test_remediation_c02_continuous_active_sorting_substates_never_livelock_status_sync_or_starve_replay() {
    VirtualClock clk;
    clk.setMs(1'000u);
    FakeBlynkTransport tr{&clk};
    CloudClient cloud(clk.port(), tr.port());
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(CloudError::Ok),
                            static_cast<uint8_t>(cloud.begin(makeValidCloudConfig())));

    const auto netOnline = makeOnlineNetwork(true);
    const auto clkPort = clk.port();
    bringCloudOnlineAndDrainStatusSync(clk, tr, cloud, netOnline, {SystemState::Idle, makeAllGatesReady()});

    OfflineRecordQueue q;
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(QueueError::Ok), static_cast<uint8_t>(q.begin()));
    for (uint32_t cid = 1u; cid <= 3u; ++cid) {
        TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(QueueError::Ok),
                                static_cast<uint8_t>(q.enqueue(makeStampedSuccessEvent(cid, 1'000u + cid * 100u, MaturityCategory::Matang, SizeCategory::Sedang, false))));
    }
    const SortingCountersSnapshot counters{0u, 0u, 3u, 0u};

    const SystemState sortingSubstates[8] = {
        SystemState::PositioningGuide,
        SystemState::GuideSettling,
        SystemState::ReleasingFruit,
        SystemState::WaitingSettle,
        SystemState::ClosingGate,
        SystemState::WaitingClearance,
        SystemState::ReturningGuide,
        SystemState::LoggingAndReset
    };

    tr.writes.clear();
    unsigned v7SortingWrites = 0u;
    // Step through rapid 100 ms transitions across all 8 SORTING sub-states + gatePathClear/downstreamClear toggles!
    // Must complete all 3 backlog records within 80 ticks (zero livelock / zero starvation!).
    for (unsigned step = 0u; step < 80u && q.hasPending(); ++step) {
        LocalSafetyGates g = makeAllGatesReady();
        g.gatePathClear = ((step & 1u) == 0u);
        g.downstreamClear = ((step & 2u) == 0u);
        g.rehomeAuthorized = ((step & 4u) == 0u);
        const SystemLiveStatus activeLive{sortingSubstates[step % 8u], g};
        q.stepCloudReplay(cloud, counters, activeLive, &clkPort);
        clk.advanceMs(100u);
        cloud.tick(netOnline, activeLive, true);
    }
    TEST_ASSERT_TRUE(q.isEmpty());
    TEST_ASSERT_EQUAL_UINT64(3u, q.status().locallySubmittedCount);

    for (const auto& w : tr.writes) {
        if (w.write.vpin == BlynkPins::kSystemStatus && std::strcmp(w.write.stringValue, "SORTING") == 0) {
            ++v7SortingWrites;
        }
    }
    // Only 1 initial statusSync V7 + 3 event batch V7s = 4 writes (never 40+ livelocked V7 writes!).
    TEST_ASSERT_TRUE(v7SortingWrites <= 6u);

    // Now verify an URGENT transition into Fault preempts active statusSync / in-flight immediately!
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(QueueError::Ok),
                            static_cast<uint8_t>(q.enqueue(makeStampedSuccessEvent(4u, clk.nowMs(), MaturityCategory::Mentah, SizeCategory::Kecil, false))));
    const SystemLiveStatus liveIdle{SystemState::Idle, makeAllGatesReady()};
    // Start statusSync or handover for #4.
    q.stepCloudReplay(cloud, {1u, 0u, 3u, 0u}, liveIdle, &clkPort);
    clk.advanceMs(100u);
    cloud.tick(netOnline, liveIdle, true);

    // Urgent Fault occurs!
    tr.writes.clear();
    const SystemLiveStatus liveFault{SystemState::Fault, makeAllGatesReady()};
    const auto faultRes = q.stepCloudReplay(cloud, {1u, 0u, 3u, 0u}, liveFault, &clkPort);
    TEST_ASSERT_TRUE(faultRes.liveStatusSynced);
    TEST_ASSERT_TRUE(cloud.status().statusSyncPending);
    clk.advanceMs(100u);
    cloud.tick(netOnline, liveFault, true);
    TEST_ASSERT_TRUE(!tr.writes.empty());
    TEST_ASSERT_EQUAL_UINT8(BlynkPins::kSystemStatus, tr.writes[0].write.vpin);
    TEST_ASSERT_EQUAL_STRING("FAULT", tr.writes[0].write.stringValue);
}

// 19. Remediation I-01: external cloud.resetSession(), direct cloud.begin() re-init,
// and offline counter increments while hasInFlight == true MUST NEVER send stale counters to Blynk!
inline void test_remediation_i01_external_cloud_reset_session_reinit_and_offline_inflight_counter_sync() {
    VirtualClock clk;
    clk.setMs(1'000u);
    FakeBlynkTransport tr{&clk};
    CloudClient cloud(clk.port(), tr.port());
    const auto cCfg = makeValidCloudConfig();
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(CloudError::Ok), static_cast<uint8_t>(cloud.begin(cCfg)));

    const auto netOnline = makeOnlineNetwork(true);
    const SystemLiveStatus live{SystemState::Idle, makeAllGatesReady()};
    const auto clkPort = clk.port();
    bringCloudOnlineAndDrainStatusSync(clk, tr, cloud, netOnline, live);

    OfflineRecordQueue q;
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(QueueError::Ok), static_cast<uint8_t>(q.begin()));

    // (a) Sync {5,3,2,0} online (0 events ever submitted yet!), then call external cloud.resetSession()!
    const SortingCountersSnapshot c532{5u, 3u, 2u, 0u};
    for (unsigned i = 0u; i < 15u; ++i) {
        q.stepCloudReplay(cloud, c532, live, &clkPort);
        clk.advanceMs(100u);
        cloud.tick(netOnline, live, true);
    }
    TEST_ASSERT_FALSE(cloud.status().statusSyncPending);

    tr.writes.clear();
    cloud.resetSession();  // Wipes cloud.latestCounters_ to {0,0,0,0} while staying Connected!
    for (unsigned i = 0u; i < 15u; ++i) {
        q.stepCloudReplay(cloud, c532, live, &clkPort);
        clk.advanceMs(100u);
        cloud.tick(netOnline, live, true);
    }
    int32_t v8 = -1, v9 = -1, v3 = -1;
    for (const auto& w : tr.writes) {
        if (w.write.vpin == BlynkPins::kMentahCounter) v8 = w.write.intValue;
        if (w.write.vpin == BlynkPins::kSetengahMatangCounter) v9 = w.write.intValue;
        if (w.write.vpin == BlynkPins::kMatangCounter) v3 = w.write.intValue;
    }
    TEST_ASSERT_EQUAL_INT32(5, v8);
    TEST_ASSERT_EQUAL_INT32(3, v9);
    TEST_ASSERT_EQUAL_INT32(2, v3);

    // (b) Direct cloud.begin(cCfg) re-init (never seen Uninitialized) MUST immediately invalidate
    // hasPushedLiveStatus_ via directReinit even BEFORE reconnect, and re-sync {5,3,2,0} on reconnect!
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(CloudError::Ok), static_cast<uint8_t>(cloud.begin(cCfg)));
    const auto reinitOffRes = q.stepCloudReplay(cloud, c532, live, &clkPort);
    TEST_ASSERT_TRUE(reinitOffRes.liveStatusSynced);  // Detected direct cloud.begin() before reconnect!
    tr.status = BlynkTransportStatus::Connected;
    tr.writes.clear();
    for (unsigned i = 0u; i < 20u; ++i) {
        q.stepCloudReplay(cloud, c532, live, &clkPort);
        clk.advanceMs(100u);
        cloud.tick(netOnline, live, true);
    }
    v8 = -1; v9 = -1; v3 = -1;
    for (const auto& w : tr.writes) {
        if (w.write.vpin == BlynkPins::kMentahCounter) v8 = w.write.intValue;
        if (w.write.vpin == BlynkPins::kSetengahMatangCounter) v9 = w.write.intValue;
        if (w.write.vpin == BlynkPins::kMatangCounter) v3 = w.write.intValue;
    }
    TEST_ASSERT_EQUAL_INT32(5, v8);
    TEST_ASSERT_EQUAL_INT32(3, v9);
    TEST_ASSERT_EQUAL_INT32(2, v3);

    // (c) WiFi drops mid-event (hasInFlight == true) at {5,3,2,0}; 10 fruits sorted offline -> {15,3,2,0};
    // on reconnect, FIRST reconnect statusSync AND resumed in-flight event MUST write V8 == 15 (NEVER stale 5)!
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(QueueError::Ok),
                            static_cast<uint8_t>(q.enqueue(makeStampedSuccessEvent(1u, clk.nowMs(), MaturityCategory::Mentah, SizeCategory::Sedang, false))));
    for (unsigned i = 0u; i < 8u && !q.hasInFlight(); ++i) {
        q.stepCloudReplay(cloud, c532, live, &clkPort);
        clk.advanceMs(100u);
        cloud.tick(netOnline, live, true);
    }
    TEST_ASSERT_TRUE(q.hasInFlight());
    // Write 2 pins of #1 then drop WiFi!
    for (unsigned i = 0u; i < 2u; ++i) {
        clk.advanceMs(100u);
        cloud.tick(netOnline, live, true);
        q.stepCloudReplay(cloud, c532, live, &clkPort);
    }
    tr.status = BlynkTransportStatus::Disconnected;
    clk.advanceMs(100u);
    cloud.tick(makeOfflineNetwork(), live, true);
    TEST_ASSERT_FALSE(cloud.status().blynkConnected);
    TEST_ASSERT_TRUE(q.hasInFlight());

    // 10 more Mentah fruits sorted offline while #1 stays in-flight!
    const SortingCountersSnapshot c1532{15u, 3u, 2u, 0u};
    for (uint32_t cid = 2u; cid <= 11u; ++cid) {
        TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(QueueError::Ok),
                                static_cast<uint8_t>(q.enqueue(makeStampedSuccessEvent(cid, clk.nowMs() + cid, MaturityCategory::Mentah, SizeCategory::Kecil, false))));
    }
    const auto offSyncRes = q.stepCloudReplay(cloud, c1532, live, &clkPort);
    TEST_ASSERT_TRUE(offSyncRes.liveStatusSynced);  // Updated CloudClient::latestCounters_ in RAM offline!

    // Reconnect and check EVERY V8 write from reconnect onward is 15 (never stale 5)!
    tr.writes.clear();
    tr.status = BlynkTransportStatus::Connected;
    for (unsigned i = 0u; i < 40u && q.status().locallySubmittedCount < 1u; ++i) {
        clk.advanceMs(100u);
        cloud.tick(netOnline, live, true);
        q.stepCloudReplay(cloud, c1532, live, &clkPort);
    }
    TEST_ASSERT_EQUAL_UINT64(1u, q.status().locallySubmittedCount);
    unsigned sawV8Count = 0u;
    for (const auto& w : tr.writes) {
        if (w.write.vpin == BlynkPins::kMentahCounter) {
            ++sawV8Count;
            TEST_ASSERT_EQUAL_INT32(15, w.write.intValue);
        }
    }
    TEST_ASSERT_TRUE(sawV8Count >= 1u);
}

// 20. Remediation I-02 & M-01: observePipeline() advances snapshotVersion on InvalidRecord (diameter > 150 mm)
// without repeated 250 Hz double-counting, and stepSync() preserves observe error instead of overwriting it.
inline void test_remediation_i02_m01_observe_pipeline_invalid_record_no_repeated_double_count_and_error_preserved() {
    VirtualClock clk;
    clk.setMs(2'000u);
    network_time_test::FakeWifiTransport wifi{&clk};
    network_time_test::FakeNtpTransport ntp{&clk};
    NetworkTimeService net(clk.port(), wifi.port(), ntp.port());
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(NetworkError::Ok),
                            static_cast<uint8_t>(net.begin(network_time_test::makeValidConfig())));

    FakeBlynkTransport tr{&clk};
    CloudClient uninitCloud(clk.port(), tr.port());  // Intentionally uninitialized to test M-01 error preservation!

    event_log_test::FakeSerialSink sink;
    sink.txSpace = 512u;
    SortingOutcomePipeline pipe(sink.port(), {EventLogFormat::CsvRow, 256u, false});

    // Stage 11/12 accepts estimatedDiameterMm = 160.0f (<= 4000 mm), while Stage 14/15 Blynk rejects > 150 mm!
    auto out160 = event_log_test::makeValidSuccessOutcome(1u, 1u, 2'000u, MaturityCategory::Matang, SizeCategory::Besar);
    out160.measurement->size.estimatedDiameterMm = 160.0f;
    const auto pRes = pipe.ingest(out160);
    TEST_ASSERT_TRUE(pRes.consumedOutcome);
    TEST_ASSERT_TRUE(pRes.logAccepted);
    while (pipe.hasPendingLog()) { sink.txSpace = 512u; pipe.pumpLogger(); }

    OfflineRecordQueue q;
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(QueueError::Ok), static_cast<uint8_t>(q.begin()));
    // Pre-seed 1 valid event so q.occupancy() == 1 and tryHandoverOldest() executes !isCloudInitialized()!
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(QueueError::Ok),
                            static_cast<uint8_t>(q.enqueue(makeStampedSuccessEvent(1u, 1'900u, MaturityCategory::Mentah, SizeCategory::Kecil, false))));
    const SystemLiveStatus live{SystemState::Idle, makeAllGatesReady()};
    const auto clkPort = clk.port();

    // First stepSync observes snapshotVersion=1 -> rejects as InvalidRecord (and M-01 preserves InvalidRecord
    // instead of overwriting it with CloudNotConfigured from tryHandoverOldest!).
    const auto r1 = q.stepSync(pipe, net, uninitCloud, live, &clkPort);
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(QueueError::InvalidRecord), static_cast<uint8_t>(r1.error));
    TEST_ASSERT_EQUAL_UINT64(2u, q.status().totalObservedCount);
    TEST_ASSERT_EQUAL_UINT64(1u, q.status().rejectedInvalidCount);

    // 10 subsequent 250 Hz stepSync calls on the SAME snapshotVersion MUST NOT double-count InvalidRecord!
    for (unsigned i = 0u; i < 10u; ++i) {
        const auto rn = q.stepSync(pipe, net, uninitCloud, live, &clkPort);
        TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(QueueError::CloudNotConfigured), static_cast<uint8_t>(rn.error));
    }
    TEST_ASSERT_EQUAL_UINT64(2u, q.status().totalObservedCount);
    TEST_ASSERT_EQUAL_UINT64(1u, q.status().rejectedInvalidCount);
    assertQueueConservationAndGeometryInvariants(q);

    // A valid event still enters the FIFO when the time service is unavailable.
    clk.setMs(2'100u);
    NetworkTimeService uninitNet(clk.port(), wifi.port(), ntp.port());
    pipe.ingest(event_log_test::makeValidSuccessOutcome(2u, 2u, 2'100u, MaturityCategory::Mentah, SizeCategory::Sedang));
    while (pipe.hasPendingLog()) { sink.txSpace = 512u; pipe.pumpLogger(); }
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(QueueError::Ok),
                            static_cast<uint8_t>(q.observePipeline(pipe, uninitNet)));
    TEST_ASSERT_EQUAL_UINT64(3u, q.status().totalObservedCount);
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(QueueError::Ok),
                            static_cast<uint8_t>(q.observePipeline(pipe, net)));
    TEST_ASSERT_EQUAL_UINT16(2u, q.occupancy());
    TEST_ASSERT_EQUAL_UINT64(3u, q.status().totalObservedCount);
    StampedEventRecord queued{};
    TEST_ASSERT_TRUE(q.peekAt(1u, queued));
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(TimestampSource::UptimeOnly),
                           static_cast<uint8_t>(queued.timestamp.source));
    TEST_ASSERT_EQUAL_UINT32(2'100u, queued.timestamp.eventUptimeMs);
    TEST_ASSERT_EQUAL_STRING("", queued.timestamp.localIso);
    assertQueueConservationAndGeometryInvariants(q);
}

// 21. Remediation I-03: Priority-1 statusSync finishing its 5th pin or failing during statusSync
// MUST NOT falsely set inFlightPartialWriteSeen or ambiguousSubmissionCount for an untouched event!
inline void test_remediation_i03_status_sync_fifth_pin_and_failure_never_false_flag_ambiguous_submission() {
    VirtualClock clk;
    clk.setMs(1'000u);
    FakeBlynkTransport tr{&clk};
    CloudClient cloud(clk.port(), tr.port());
    auto cCfg = makeValidCloudConfig();
    cCfg.policy.initialBackoffMs = 500u;
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(CloudError::Ok), static_cast<uint8_t>(cloud.begin(cCfg)));

    const auto netOnline = makeOnlineNetwork(true);
    const SystemLiveStatus live{SystemState::Idle, makeAllGatesReady()};
    const SortingCountersSnapshot counters{1u, 0u, 0u, 0u};
    const auto clkPort = clk.port();

    bringCloudOnlineAndDrainStatusSync(clk, tr, cloud, netOnline, live);

    OfflineRecordQueue q;
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(QueueError::Ok), static_cast<uint8_t>(q.begin()));
    // Push initial live status so queue is in steady state before handover.
    for (unsigned i = 0u; i < 10u; ++i) {
        q.stepCloudReplay(cloud, counters, live, &clkPort);
        clk.advanceMs(100u);
        cloud.tick(netOnline, live, true);
    }

    // Enqueue #1 and hand over to CloudClient (0 pins of #1 sent yet!).
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(QueueError::Ok),
                            static_cast<uint8_t>(q.enqueue(makeStampedSuccessEvent(1u, clk.nowMs(), MaturityCategory::Mentah, SizeCategory::Sedang, false))));
    const auto hRes = q.stepCloudReplay(cloud, counters, live, &clkPort);
    TEST_ASSERT_TRUE(hRes.handoverSubmitted);
    TEST_ASSERT_TRUE(q.hasInFlight());
    TEST_ASSERT_FALSE(q.status().inFlightPartialWriteSeen);

    // Trigger Priority-1 statusSync via remote V4=0 BEFORE any pin of #1 is written!
    tr.incomingCommands.push({BlynkPins::kAutoMode, 0, cloud.status().activeSessionId, 1u, false});
    clk.advanceMs(100u);
    cloud.tick(netOnline, live, true);
    q.stepCloudReplay(cloud, counters, live, &clkPort);
    TEST_ASSERT_TRUE(cloud.status().statusSyncPending);

    // Inject a write failure on pin 2 of Priority-1 statusSync -> MUST NOT blame #1!
    tr.failOnWriteNumber = static_cast<int>(tr.writeCalls) + 2;
    for (unsigned i = 0u; i < 4u && cloud.status().blynkConnected; ++i) {
        clk.advanceMs(100u);
        cloud.tick(netOnline, live, true);
        q.stepCloudReplay(cloud, counters, live, &clkPort);
    }
    TEST_ASSERT_FALSE(cloud.status().blynkConnected);
    TEST_ASSERT_EQUAL_UINT64(0u, q.status().partialTransmissionCount);
    TEST_ASSERT_FALSE(q.status().inFlightPartialWriteSeen);

    // Reconnect and let ALL 5 pins of Priority-1 statusSync finish cleanly (still 0 pins of #1 written!).
    tr.failOnWriteNumber = -1;
    tr.status = BlynkTransportStatus::Connected;
    clk.advanceMs(1'000u);
    for (unsigned i = 0u; i < 20u && (!cloud.status().blynkConnected || cloud.status().statusSyncPending); ++i) {
        clk.advanceMs(100u);
        cloud.tick(netOnline, live, true);
        q.stepCloudReplay(cloud, counters, live, &clkPort);
    }
    TEST_ASSERT_TRUE(cloud.status().blynkConnected);
    TEST_ASSERT_FALSE(cloud.status().statusSyncPending);
    // Pin 5 of statusSync just completed; 0 pins of #1 were sent -> inFlightPartialWriteSeen MUST STILL BE FALSE!
    TEST_ASSERT_FALSE(q.status().inFlightPartialWriteSeen);

    // External cloud.reset() NOW must requeue cleanly with ambiguousSubmissionCount == 0!
    cloud.reset();
    const auto rRes = q.stepCloudReplay(cloud, counters, live, &clkPort);
    TEST_ASSERT_TRUE(rRes.inFlightRequeued);
    TEST_ASSERT_FALSE(rRes.ambiguousDetected);
    TEST_ASSERT_EQUAL_UINT64(0u, q.status().ambiguousSubmissionCount);
    assertQueueConservationAndGeometryInvariants(q);
}

// 22. Remediation I-04 & I-05: adoptPendingFromCloud in-flight & non-destructive refusal guards,
// deduplicatedAtHandover conservation, QueueError::CloudBusy, and validateStampedEventForQueue API.
inline void test_remediation_i04_i05_adopt_guards_dedup_at_handover_cloud_busy_and_validate_api() {
    // (a) Public validateStampedEventForQueue() API coverage.
    const auto goodSt = makeStampedSuccessEvent(1u, 1'000u, MaturityCategory::Matang, SizeCategory::Besar, true);
    TEST_ASSERT_TRUE(validateStampedEventForQueue(goodSt));
    auto badSt = goodSt;
    badSt.timestamp.eventUptimeMs = 9'999u;
    TEST_ASSERT_FALSE(validateStampedEventForQueue(badSt));

    VirtualClock clk;
    clk.setMs(1'000u);
    FakeBlynkTransport tr{&clk};
    CloudClient cloud(clk.port(), tr.port());
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(CloudError::Ok),
                            static_cast<uint8_t>(cloud.begin(makeValidCloudConfig())));

    const auto netOnline = makeOnlineNetwork(true);
    const SystemLiveStatus live{SystemState::Idle, makeAllGatesReady()};
    const SortingCountersSnapshot counters{1u, 0u, 1u, 0u};
    const auto clkPort = clk.port();
    bringCloudOnlineAndDrainStatusSync(clk, tr, cloud, netOnline, live);

    OfflineRecordQueue q;
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(QueueError::Ok), static_cast<uint8_t>(q.begin()));

    // (b) External pending event in CloudClient (#4) while queue already saw #5:
    // adoptPendingFromCloud MUST refuse non-destructively (leave #4 intact in CloudClient!),
    // AND stepCloudReplay MUST return CloudBusy while #4 occupies CloudClient!
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(CloudError::Ok),
                            static_cast<uint8_t>(cloud.submitCycleEvent(
                                makeStampedSuccessEvent(4u, 1'000u, MaturityCategory::Mentah, SizeCategory::Sedang, false),
                                counters, live)));
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(QueueError::Ok),
                            static_cast<uint8_t>(q.enqueue(makeStampedSuccessEvent(5u, 1'100u, MaturityCategory::Matang, SizeCategory::Besar, false))));

    // Pre-sync live status so statusSyncPending is false when testing CloudBusy.
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(QueueError::StaleOrOutOfOrderCycle),
                            static_cast<uint8_t>(q.adoptPendingFromCloud(cloud)));
    TEST_ASSERT_TRUE(cloud.hasPendingEvent());  // #4 NOT destroyed!
    TEST_ASSERT_EQUAL_UINT64(0u, q.status().rejectedDuplicateOrStaleCount);  // Non-destructive pre-check!

    // Drain initial liveStatus sync while #4 stays pending, then verify CloudBusy when trying to hand over #5.
    for (unsigned i = 0u; i < 6u; ++i) {
        q.stepCloudReplay(cloud, counters, live, &clkPort);
        clk.advanceMs(100u);
        cloud.tick(netOnline, live, true);
    }
    if (cloud.hasPendingEvent() && !cloud.status().statusSyncPending) {
        const auto busyRes = q.stepCloudReplay(cloud, counters, live, &clkPort);
        TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(QueueError::CloudBusy), static_cast<uint8_t>(busyRes.error));
    }

    // Drain #4 and #5 cleanly; now CloudClient::lastSubmittedCycleId == 5!
    for (unsigned i = 0u; i < 80u && (cloud.hasPendingEvent() || q.hasPending()); ++i) {
        q.stepCloudReplay(cloud, counters, live, &clkPort);
        clk.advanceMs(100u);
        cloud.tick(netOnline, live, true);
    }
    TEST_ASSERT_TRUE(q.isEmpty());
    TEST_ASSERT_EQUAL_UINT32(5u, cloud.status().lastSubmittedCycleId);

    // (c) adoptPendingFromCloud MUST refuse with CloudBusy when q itself has an active in-flight record!
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(QueueError::Ok),
                            static_cast<uint8_t>(q.enqueue(makeStampedSuccessEvent(6u, clk.nowMs(), MaturityCategory::Matang, SizeCategory::Kecil, false))));
    for (unsigned i = 0u; i < 10u && !q.hasInFlight(); ++i) {
        q.stepCloudReplay(cloud, counters, live, &clkPort);
        clk.advanceMs(100u);
        cloud.tick(netOnline, live, true);
    }
    TEST_ASSERT_TRUE(q.hasInFlight());
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(QueueError::CloudBusy),
                            static_cast<uint8_t>(q.adoptPendingFromCloud(cloud)));
    TEST_ASSERT_TRUE(cloud.hasPendingEvent());  // Own in-flight event NOT stolen!

    // Finish #6 cleanly.
    for (unsigned i = 0u; i < 40u && q.hasPending(); ++i) {
        q.stepCloudReplay(cloud, counters, live, &clkPort);
        clk.advanceMs(100u);
        cloud.tick(netOnline, live, true);
    }
    TEST_ASSERT_EQUAL_UINT32(6u, cloud.status().lastSubmittedCycleId);

    // (d) deduplicatedAtHandover: reset q session only so q admits cycle #3 (already <= CloudClient's lastSubmittedCycleId=6),
    // verify CloudClient rejects DuplicateEvent -> queue dequeues as deduplicatedAtHandoverCount == 1 without deadlock!
    q.resetSession();
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(QueueError::Ok),
                            static_cast<uint8_t>(q.enqueue(makeStampedSuccessEvent(3u, clk.nowMs(), MaturityCategory::Mentah, SizeCategory::Kecil, false))));
    bool sawDedup = false;
    for (unsigned i = 0u; i < 20u && q.hasPending(); ++i) {
        const auto sr = q.stepCloudReplay(cloud, counters, live, &clkPort);
        if (sr.deduplicatedAtHandover) sawDedup = true;
        clk.advanceMs(100u);
        cloud.tick(netOnline, live, true);
    }
    TEST_ASSERT_TRUE(sawDedup);
    TEST_ASSERT_TRUE(q.isEmpty());
    TEST_ASSERT_EQUAL_UINT64(1u, q.status().deduplicatedAtHandoverCount);
    assertQueueConservationAndGeometryInvariants(q);
}

}  // namespace offline_queue_test
