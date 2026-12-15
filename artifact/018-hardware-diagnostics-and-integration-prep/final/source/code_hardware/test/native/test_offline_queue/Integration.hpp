#pragma once

#include <cstring>
#include <queue>
#include <string>
#include <vector>
#include <unity.h>

#include "../test_network_time/Integration.hpp"
#include "Oracle.hpp"

namespace offline_queue_test {

// 15. Full Stage 10B -> 11 -> 12 -> 13 -> 14 -> 15 integration:
// AT-05 mid-run WiFi shutoff, logging backpressure, single outcome ownership,
// zero actuator/classifier/counter interference, FIFO reconnect flush with original timestamps.
inline void test_integration_stage10b_to_15_at05_offline_sorting_logging_backpressure_and_fifo_reconnect() {
    fsm_test::Fixture f;
    f.boot();

    // Tight Serial chunk size (16 B/pump) + small txSpace (12 B) to force real Stage 11 logging backpressure!
    event_log_test::FakeSerialSink serialSink;
    SortingOutcomePipeline pipe(serialSink.port(), {EventLogFormat::CsvRow, 16u, false});

    struct SharedWifi {
        WifiTransportStatus status = WifiTransportStatus::Connected;
        uint32_t ipv4 = 0xC0A80164u;
    } wifiCtx;
    WifiTransportPort wifiPort{
        &wifiCtx,
        [](void*, const WifiCredentials&, uint32_t) { test_clock::advance(40u); return true; },
        [](void* ctx, uint32_t) {
            test_clock::advance(20u);
            auto& w = *static_cast<SharedWifi*>(ctx);
            w.status = WifiTransportStatus::Disconnected;
            w.ipv4 = 0u;
        },
        [](void* ctx, uint32_t exp, uint32_t& out) {
            test_clock::advance(10u);
            out = exp;
            return static_cast<SharedWifi*>(ctx)->status;
        },
        [](void* ctx) { test_clock::advance(10u); return static_cast<SharedWifi*>(ctx)->ipv4; }
    };

    struct SharedNtp {
        bool hasResp = true;
        int64_t epoch = 1797163200LL;
        uint32_t seq = 1u;
    } ntpCtx;
    NtpTransportPort ntpPort{
        &ntpCtx,
        [](void*, const NtpConfig&, const TimezoneConfig&, uint32_t) { test_clock::advance(40u); return true; },
        [](void*, uint32_t) { test_clock::advance(20u); },
        [](void* ctx, uint32_t exp, uint32_t& outReq, int64_t& outEp, uint32_t& outSeq) {
            test_clock::advance(15u);
            auto& n = *static_cast<SharedNtp*>(ctx);
            if (!n.hasResp) return false;
            outReq = exp;
            outEp = n.epoch;
            outSeq = n.seq;
            return true;
        }
    };

    NetworkTimeService net(network_time_test::testClockPort(), wifiPort, ntpPort);
    auto netCfg = network_time_test::makeValidConfig("Wokwi-GUEST", "");
    netCfg.retry.connectTimeoutMs = 2'000u;
    netCfg.retry.initialBackoffMs = 1'000u;
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(NetworkError::Ok), static_cast<uint8_t>(net.begin(netCfg)));

    struct SharedBlynk {
        BlynkTransportStatus status = BlynkTransportStatus::Connected;
        std::vector<cloud_client_test::RecordedWrite> writes{};
        std::queue<BlynkIncomingCommand> cmds{};
    } blynkCtx;
    BlynkTransportPort blynkPort{
        &blynkCtx,
        [](void* ctx, const BlynkCredentials&, const BlynkServerConfig&, uint32_t) {
            test_clock::advance(40u);
            auto& b = *static_cast<SharedBlynk*>(ctx);
            if (b.status == BlynkTransportStatus::Disconnected) b.status = BlynkTransportStatus::Connecting;
            return true;
        },
        [](void* ctx, uint32_t) {
            test_clock::advance(20u);
            static_cast<SharedBlynk*>(ctx)->status = BlynkTransportStatus::Disconnected;
        },
        [](void* ctx, uint32_t exp, uint32_t& out) {
            test_clock::advance(10u);
            out = exp;
            return static_cast<SharedBlynk*>(ctx)->status;
        },
        [](void* ctx, uint32_t sess, const BlynkPinWrite& w, bool& outConfirmed) {
            auto& b = *static_cast<SharedBlynk*>(ctx);
            test_clock::advance(60u);
            outConfirmed = false;
            if (b.status != BlynkTransportStatus::Connected) return false;
            b.writes.push_back({sess, static_cast<uint32_t>(test_clock::nowUs / 1000u), w});
            return true;
        },
        [](void* ctx, uint32_t, BlynkIncomingCommand& outCmd) {
            test_clock::advance(10u);
            auto& b = *static_cast<SharedBlynk*>(ctx);
            if (b.cmds.empty()) return false;
            outCmd = b.cmds.front();
            b.cmds.pop();
            return true;
        }
    };

    CloudClient cloud(network_time_test::testClockPort(), blynkPort);
    auto cCfg = makeValidCloudConfig();
    cCfg.policy.connectTimeoutMs = 2'000u;
    cCfg.policy.initialBackoffMs = 1'000u;
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(CloudError::Ok), static_cast<uint8_t>(cloud.begin(cCfg)));

    OfflineRecordQueue queue;
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(QueueError::Ok), static_cast<uint8_t>(queue.begin()));

    const LocalSafetyGates readyGates = makeAllGatesReady();
    const auto clockPort = network_time_test::testClockPort();

    auto stepCloudStack = [&](bool allowIo) {
        const auto servoWritesBefore = test_servo::writes.size();
        const auto clsCallsBefore = f.classifier.calls;
        const auto cntBefore = pipe.countersSnapshot();
        const auto serialBefore = serialSink.written.size();

        const auto netRes = net.tick(allowIo);
        TEST_ASSERT_FALSE(netRes.timingOverrun);
        const SystemLiveStatus live{f.sorter.state(), readyGates};
        const auto qRes = queue.stepSync(pipe, net, cloud, live, &clockPort);
        TEST_ASSERT_FALSE(qRes.timingOverrun);
        const auto cRes = cloud.tick(net.status(), live, allowIo);
        TEST_ASSERT_FALSE(cRes.timingOverrun);
        f.permission = cloud.computeSorterPermission(readyGates);

        // Strict non-interference: Stage 13–15 NEVER touch servos, classifier, counters, or Serial!
        TEST_ASSERT_EQUAL_UINT(servoWritesBefore, test_servo::writes.size());
        TEST_ASSERT_EQUAL_UINT(clsCallsBefore, f.classifier.calls);
        const auto cntAfter = pipe.countersSnapshot();
        TEST_ASSERT_EQUAL_MEMORY(&cntBefore, &cntAfter, sizeof(cntBefore));
        TEST_ASSERT_EQUAL_UINT(serialBefore, serialSink.written.size());
    };

    // Bring WiFi + NTP + Blynk online initially.
    for (unsigned i = 0u; i < 400u && (!net.isNtpSynchronized() || !cloud.status().blynkConnected || cloud.status().statusSyncPending); ++i) {
        f.step(4'000u);
        stepCloudStack(true);
    }
    TEST_ASSERT_TRUE(net.isNtpSynchronized());
    TEST_ASSERT_TRUE(cloud.status().blynkConnected);

    auto runOneFruitWithBackpressure = [&](MaturityCategory m, SizeCategory s, bool cutWifiMidCycle) {
        f.classifier.maturity = m;
        f.classifier.size = s;
        f.echo = fsm_test::Fixture::Echo::Fruit;
        bool cutDone = false;
        for (unsigned i = 0u; i < 2'000u && f.sorter.state() != SystemState::LoggingAndReset; ++i) {
            if (f.sorter.state() == SystemState::ReleasingFruit) f.echo = fsm_test::Fixture::Echo::Empty;
            if (cutWifiMidCycle && !cutDone && f.sorter.state() == SystemState::PositioningGuide) {
                wifiCtx.status = WifiTransportStatus::Disconnected;
                wifiCtx.ipv4 = 0u;
                blynkCtx.status = BlynkTransportStatus::Disconnected;
                cutDone = true;
            }
            f.step(4'000u);
            stepCloudStack(f.sorter.state() == SystemState::Idle);
        }
        TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(SystemState::LoggingAndReset), static_cast<uint8_t>(f.sorter.state()));
        f.step(4'000u);  // Publish CycleOutcome

        // Pump Serial with tiny 12-byte chunks while repeatedly stepping queue.stepSync()
        // -> proves logging backpressure NEVER duplicates or drops queue entries!
        unsigned guard = 0u;
        do {
            serialSink.txSpace = 12u;
            pipe.poll(f.sorter);
            stepCloudStack(true);
            ++guard;
        } while (pipe.hasPendingLog() && guard < 128u);
        TEST_ASSERT_FALSE(pipe.hasPendingLog());

        f.step(4'000u);  // Return to Idle
        TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(SystemState::Idle), static_cast<uint8_t>(f.sorter.state()));
        stepCloudStack(true);
    };

    // Fruits #1 and #2: ONLINE!
    runOneFruitWithBackpressure(MaturityCategory::Mentah, SizeCategory::Sedang, false);
    runOneFruitWithBackpressure(MaturityCategory::SetengahMatang, SizeCategory::Kecil, false);
    // Drain #1 and #2 online.
    for (unsigned i = 0u; i < 1'500u && queue.hasPending(); ++i) {
        f.step(4'000u);
        stepCloudStack(true);
    }
    TEST_ASSERT_TRUE(queue.isEmpty());
    TEST_ASSERT_EQUAL_UINT64(2u, queue.status().locallySubmittedCount);

    // AT-05: Cut WiFi mid-Fruit #3, then sort Fruits #4, #5, #6 completely OFFLINE!
    runOneFruitWithBackpressure(MaturityCategory::Matang, SizeCategory::Kecil, true);   // #3 Matang+Kecil -> W3 Ekonomis
    runOneFruitWithBackpressure(MaturityCategory::Mentah, SizeCategory::Besar, false);  // #4
    runOneFruitWithBackpressure(MaturityCategory::Matang, SizeCategory::Besar, false);  // #5
    runOneFruitWithBackpressure(MaturityCategory::SetengahMatang, SizeCategory::Sedang, false);  // #6

    // Local sorting, counting, and Serial CSV are 100% intact while offline!
    TEST_ASSERT_FALSE(cloud.status().blynkConnected);
    TEST_ASSERT_EQUAL_UINT16(4u, queue.occupancy());
    TEST_ASSERT_EQUAL_UINT32(2u, pipe.countersSnapshot().mentahCount);
    TEST_ASSERT_EQUAL_UINT32(2u, pipe.countersSnapshot().setengahMatangCount);
    TEST_ASSERT_EQUAL_UINT32(2u, pipe.countersSnapshot().matangCount);
    TEST_ASSERT_EQUAL_UINT32(6u, pipe.logger().emittedCount());

    // Restore WiFi + Blynk; start replaying backlog (#3..#6), and sort live Fruit #7 MID-REPLAY!
    wifiCtx.status = WifiTransportStatus::Connected;
    wifiCtx.ipv4 = 0xC0A80164u;
    blynkCtx.status = BlynkTransportStatus::Connected;
    for (unsigned i = 0u; i < 1'200u && queue.status().locallySubmittedCount < 3u; ++i) {
        f.step(4'000u);
        stepCloudStack(true);
    }
    TEST_ASSERT_EQUAL_UINT64(3u, queue.status().locallySubmittedCount);
    TEST_ASSERT_EQUAL_UINT16(3u, queue.occupancy());  // #4, #5, #6 still pending

    // Fruit #7 sorted live while #4..#6 are still queued -> MUST enter tail after #6!
    runOneFruitWithBackpressure(MaturityCategory::Matang, SizeCategory::Sedang, false);

    // Finish draining remaining backlog (#4, #5, #6, #7).
    for (unsigned i = 0u; i < 3'000u && queue.hasPending(); ++i) {
        f.step(4'000u);
        stepCloudStack(true);
    }
    TEST_ASSERT_TRUE(queue.isEmpty());
    assertQueueConservationAndGeometryInvariants(queue);

    // Final 1:1 parity across Stage 11 Serial CSV, Stage 12 Counters, Stage 14 Blynk, and Stage 15 Queue!
    TEST_ASSERT_EQUAL_UINT32(7u, pipe.logger().emittedCount());
    TEST_ASSERT_EQUAL_UINT32(2u, pipe.countersSnapshot().mentahCount);
    TEST_ASSERT_EQUAL_UINT32(2u, pipe.countersSnapshot().setengahMatangCount);
    TEST_ASSERT_EQUAL_UINT32(3u, pipe.countersSnapshot().matangCount);
    TEST_ASSERT_EQUAL_UINT64(7u, queue.status().locallySubmittedCount);
    TEST_ASSERT_EQUAL_UINT64(0u, queue.status().droppedOverflowCount);
    TEST_ASSERT_EQUAL_UINT64(0u, queue.status().confirmedDeliveryCount);

    const auto submittedIds = extractSubmittedV11CycleIds(blynkCtx.writes);
    TEST_ASSERT_EQUAL_UINT(7u, submittedIds.size());
    for (uint32_t i = 0u; i < 7u; ++i) {
        TEST_ASSERT_EQUAL_UINT32(i + 1u, submittedIds[i]);
    }
}

// 16. Queue full NEVER blocks local sorting + remote V4=0 stops OrangeSorter during backlog replay.
inline void test_integration_stage10b_to_15_queue_full_never_blocks_local_sorting_and_v4_stop_during_replay() {
    fsm_test::Fixture f;
    f.boot();

    event_log_test::FakeSerialSink serialSink;
    SortingOutcomePipeline pipe(serialSink.port(), {EventLogFormat::CsvRow, 128u, false});

    struct SharedWifi {
        WifiTransportStatus status = WifiTransportStatus::NoApFound;
        uint32_t ipv4 = 0u;
    } wifiCtx;
    WifiTransportPort wifiPort{
        &wifiCtx,
        [](void*, const WifiCredentials&, uint32_t) { test_clock::advance(40u); return true; },
        [](void* ctx, uint32_t) {
            test_clock::advance(20u);
            auto& w = *static_cast<SharedWifi*>(ctx);
            w.status = WifiTransportStatus::Disconnected;
            w.ipv4 = 0u;
        },
        [](void* ctx, uint32_t exp, uint32_t& out) {
            test_clock::advance(10u);
            out = exp;
            return static_cast<SharedWifi*>(ctx)->status;
        },
        [](void* ctx) { test_clock::advance(10u); return static_cast<SharedWifi*>(ctx)->ipv4; }
    };
    struct SharedNtp {
        bool hasResp = false;
    } ntpCtx;
    NtpTransportPort ntpPort{
        &ntpCtx,
        [](void*, const NtpConfig&, const TimezoneConfig&, uint32_t) { test_clock::advance(40u); return true; },
        [](void*, uint32_t) { test_clock::advance(20u); },
        [](void*, uint32_t, uint32_t&, int64_t&, uint32_t&) { test_clock::advance(10u); return false; }
    };

    NetworkTimeService net(network_time_test::testClockPort(), wifiPort, ntpPort);
    auto netCfg = network_time_test::makeValidConfig("Wokwi-GUEST", "");
    netCfg.retry.connectTimeoutMs = 1'000u;
    netCfg.retry.initialBackoffMs = 1'000u;
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(NetworkError::Ok), static_cast<uint8_t>(net.begin(netCfg)));

    struct SharedBlynk {
        BlynkTransportStatus status = BlynkTransportStatus::Disconnected;
        std::vector<cloud_client_test::RecordedWrite> writes{};
        std::queue<BlynkIncomingCommand> cmds{};
    } blynkCtx;
    BlynkTransportPort blynkPort{
        &blynkCtx,
        [](void* ctx, const BlynkCredentials&, const BlynkServerConfig&, uint32_t) {
            test_clock::advance(40u);
            auto& b = *static_cast<SharedBlynk*>(ctx);
            if (b.status == BlynkTransportStatus::Disconnected) b.status = BlynkTransportStatus::Connecting;
            return true;
        },
        [](void* ctx, uint32_t) {
            test_clock::advance(20u);
            static_cast<SharedBlynk*>(ctx)->status = BlynkTransportStatus::Disconnected;
        },
        [](void* ctx, uint32_t exp, uint32_t& out) {
            test_clock::advance(10u);
            out = exp;
            return static_cast<SharedBlynk*>(ctx)->status;
        },
        [](void* ctx, uint32_t sess, const BlynkPinWrite& w, bool& outConfirmed) {
            auto& b = *static_cast<SharedBlynk*>(ctx);
            test_clock::advance(60u);
            outConfirmed = false;
            if (b.status != BlynkTransportStatus::Connected) return false;
            b.writes.push_back({sess, static_cast<uint32_t>(test_clock::nowUs / 1000u), w});
            return true;
        },
        [](void* ctx, uint32_t, BlynkIncomingCommand& outCmd) {
            test_clock::advance(10u);
            auto& b = *static_cast<SharedBlynk*>(ctx);
            if (b.cmds.empty()) return false;
            outCmd = b.cmds.front();
            b.cmds.pop();
            return true;
        }
    };

    CloudClient cloud(network_time_test::testClockPort(), blynkPort);
    auto cCfg = makeValidCloudConfig();
    cCfg.policy.connectTimeoutMs = 1'000u;
    cCfg.policy.initialBackoffMs = 1'000u;
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(CloudError::Ok), static_cast<uint8_t>(cloud.begin(cCfg)));

    // Small capacity=3 to force overflow while offline!
    OfflineRecordQueue queue;
    OfflineQueueConfig qCfg{};
    qCfg.capacity = 3u;
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(QueueError::Ok), static_cast<uint8_t>(queue.begin(qCfg)));

    const LocalSafetyGates gates = makeAllGatesReady();
    const auto clockPort = network_time_test::testClockPort();

    auto stepCloud = [&](bool allowIo) {
        net.tick(allowIo);
        const SystemLiveStatus live{f.sorter.state(), gates};
        queue.stepSync(pipe, net, cloud, live, &clockPort);
        cloud.tick(net.status(), live, allowIo);
        f.permission = cloud.computeSorterPermission(gates);
    };

    // Sort 5 fruits completely OFFLINE into capacity-3 queue!
    // Fruits #4 and #5 overflow queue -> MUST NOT block local sorting, counters, or Serial CSV!
    for (unsigned fruit = 0u; fruit < 5u; ++fruit) {
        f.classifier.maturity = MaturityCategory::Matang;
        f.classifier.size = SizeCategory::Sedang;
        f.echo = fsm_test::Fixture::Echo::Fruit;
        for (unsigned i = 0u; i < 2'000u && f.sorter.state() != SystemState::LoggingAndReset; ++i) {
            if (f.sorter.state() == SystemState::ReleasingFruit) f.echo = fsm_test::Fixture::Echo::Empty;
            f.step(4'000u);
            stepCloud(f.sorter.state() == SystemState::Idle);
        }
        TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(SystemState::LoggingAndReset), static_cast<uint8_t>(f.sorter.state()));
        f.step(4'000u);
        unsigned guard = 0u;
        do {
            serialSink.txSpace = 512u;
            pipe.poll(f.sorter);
            ++guard;
        } while (pipe.hasPendingLog() && guard < 32u);
        f.step(4'000u);
        TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(SystemState::Idle), static_cast<uint8_t>(f.sorter.state()));
        stepCloud(true);
    }

    TEST_ASSERT_EQUAL_UINT32(5u, pipe.countersSnapshot().matangCount);
    TEST_ASSERT_EQUAL_UINT32(5u, pipe.logger().emittedCount());
    TEST_ASSERT_EQUAL_UINT16(3u, queue.occupancy());
    TEST_ASSERT_EQUAL_UINT64(2u, queue.status().droppedOverflowCount);
    TEST_ASSERT_EQUAL_UINT64(0u, queue.status().rejectedDuplicateOrStaleCount);
    TEST_ASSERT_EQUAL_UINT32(5u, queue.status().lastDroppedCycleId);
    assertQueueConservationAndGeometryInvariants(queue);

    // Reconnect and begin replaying #1..#3; inject remote V4=0 mid-replay -> OrangeSorter stops immediately!
    wifiCtx.status = WifiTransportStatus::Connected;
    wifiCtx.ipv4 = 0xC0A80164u;
    blynkCtx.status = BlynkTransportStatus::Connected;
    for (unsigned i = 0u; i < 800u && !queue.hasInFlight(); ++i) {
        f.step(4'000u);
        stepCloud(true);
    }
    TEST_ASSERT_TRUE(cloud.status().blynkConnected);
    TEST_ASSERT_TRUE(queue.hasInFlight());

    blynkCtx.cmds.push({BlynkPins::kAutoMode, 0, cloud.status().activeSessionId, 1u, false});
    f.step(4'000u);
    stepCloud(true);
    TEST_ASSERT_TRUE(cloud.isRemotePaused());
    TEST_ASSERT_TRUE(f.permission.stop);
    f.step(4'000u);
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(SystemState::Fault), static_cast<uint8_t>(f.sorter.state()));

    // Finish draining remaining backlog #1..#3 while paused; latest counter V3 MUST report 5 (all 5 sorted fruits)!
    for (unsigned i = 0u; i < 2'000u && queue.hasPending(); ++i) {
        f.step(4'000u);
        stepCloud(true);
    }
    TEST_ASSERT_TRUE(queue.isEmpty());
    assertQueueConservationAndGeometryInvariants(queue);

    const auto ids = extractSubmittedV11CycleIds(blynkCtx.writes);
    TEST_ASSERT_EQUAL_UINT(3u, ids.size());
    TEST_ASSERT_EQUAL_UINT32(1u, ids[0]);
    TEST_ASSERT_EQUAL_UINT32(2u, ids[1]);
    TEST_ASSERT_EQUAL_UINT32(3u, ids[2]);

    int32_t lastV3 = -1;
    for (const auto& w : blynkCtx.writes) {
        if (w.write.vpin == BlynkPins::kMatangCounter) lastV3 = w.write.intValue;
    }
    TEST_ASSERT_EQUAL_INT32(5, lastV3);
}

}  // namespace offline_queue_test
