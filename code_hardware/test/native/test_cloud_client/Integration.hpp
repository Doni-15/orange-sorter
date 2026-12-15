#pragma once

#include <cstring>
#include <queue>
#include <vector>
#include <unity.h>

#include "../test_network_time/Integration.hpp"
#include "Oracle.hpp"

namespace cloud_client_test {

inline void test_integration_full_stage10b_to_14_pipeline_online_offline_reconnect_and_v4_safety() {
    fsm_test::Fixture f;
    f.boot();

    event_log_test::FakeSerialSink serialSink;
    SortingOutcomePipeline pipe(serialSink.port(), {EventLogFormat::CsvRow, 64u, false});

    // Wire Stage 13 NetworkTimeService to test_clock.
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
        int64_t epoch = 1797163200LL;
        uint32_t seq = 1u;
    } ntpCtx;
    NtpTransportPort ntpPort{
        &ntpCtx,
        [](void*, const NtpConfig&, const TimezoneConfig&, uint32_t) { test_clock::advance(50u); return true; },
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
    netCfg.retry.initialBackoffMs = 5'000u;
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(NetworkError::Ok), static_cast<uint8_t>(net.begin(netCfg)));

    // Wire Stage 14 CloudClient to test_clock.
    struct SharedBlynk {
        BlynkTransportStatus status = BlynkTransportStatus::Disconnected;
        std::vector<BlynkPinWrite> writes{};
        std::queue<BlynkIncomingCommand> cmds{};
        uint32_t writeCostUs = 70u;
    } blynkCtx;
    BlynkTransportPort blynkPort{
        &blynkCtx,
        [](void* ctx, const BlynkCredentials&, const BlynkServerConfig&, uint32_t) {
            test_clock::advance(50u);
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
        [](void* ctx, uint32_t, const BlynkPinWrite& w, bool& outConfirmed) {
            auto& b = *static_cast<SharedBlynk*>(ctx);
            test_clock::advance(b.writeCostUs);
            outConfirmed = false;
            if (b.status != BlynkTransportStatus::Connected) return false;
            b.writes.push_back(w);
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
    cCfg.policy.initialBackoffMs = 5'000u;
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(CloudError::Ok), static_cast<uint8_t>(cloud.begin(cCfg)));

    // Bind OrangeSorter permission directly through CloudClient::computeSorterPermission (safe local gates)!
    struct PermBridge {
        CloudClient* cloud = nullptr;
        LocalSafetyGates gates = makeAllGatesReady();
    } bridge{&cloud, makeAllGatesReady()};
    // Note: f.permission is used by f's local sorter fixture; sync it every tick from computeSorterPermission!

    auto stepCloudAndSyncPermission = [&](bool allowIo) {
        const auto writesBefore = test_servo::writes.size();
        const auto clsBefore = f.classifier.calls;
        const auto cntBefore = pipe.countersSnapshot();

        const auto netRes = net.tick(allowIo);
        TEST_ASSERT_FALSE(netRes.timingOverrun);
        const SystemLiveStatus live{f.sorter.state(), bridge.gates};
        const auto cloudRes = cloud.tick(net.status(), live, allowIo);
        TEST_ASSERT_FALSE(cloudRes.timingOverrun);
        f.permission = cloud.computeSorterPermission(bridge.gates);

        // Strict non-interference invariant: cloud tick NEVER touches actuators, classifier, or counters!
        TEST_ASSERT_EQUAL_UINT(writesBefore, test_servo::writes.size());
        TEST_ASSERT_EQUAL_UINT(clsBefore, f.classifier.calls);
        const auto cntAfter = pipe.countersSnapshot();
        TEST_ASSERT_EQUAL_MEMORY(&cntBefore, &cntAfter, sizeof(cntBefore));
    };

    auto runOneCycle = [&](MaturityCategory m, SizeCategory s, bool dropWifiMidCycle) {
        f.classifier.maturity = m;
        f.classifier.size = s;
        f.echo = fsm_test::Fixture::Echo::Fruit;
        bool dropped = false;
        for (unsigned i = 0; i < 2'000u && f.sorter.state() != SystemState::LoggingAndReset; ++i) {
            if (f.sorter.state() == SystemState::ReleasingFruit) f.echo = fsm_test::Fixture::Echo::Empty;
            if (dropWifiMidCycle && !dropped && f.sorter.state() == SystemState::PositioningGuide) {
                wifiCtx.status = WifiTransportStatus::Disconnected;
                wifiCtx.ipv4 = 0u;
                blynkCtx.status = BlynkTransportStatus::Disconnected;
                dropped = true;
            }
            f.step(4'000u);
            stepCloudAndSyncPermission(f.sorter.state() == SystemState::Idle);
        }
        TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(SystemState::LoggingAndReset),
                                static_cast<uint8_t>(f.sorter.state()));
        f.step(4'000u);  // Publish CycleOutcome

        unsigned guard = 0u;
        do {
            serialSink.txSpace = 512u;
            pipe.poll(f.sorter);
            ++guard;
        } while (pipe.hasPendingLog() && guard < 32u);
        f.step(4'000u);  // Back to Idle
        TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(SystemState::Idle), static_cast<uint8_t>(f.sorter.state()));
    };

    // 1. Offline cycle #1: WiFi/Blynk offline -> sorting, counting, Serial CSV work 100%; observePipeline queues pending event!
    runOneCycle(MaturityCategory::Mentah, SizeCategory::Kecil, false);
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(CloudError::Ok),
                            static_cast<uint8_t>(cloud.observePipeline(pipe, net, {f.sorter.state(), bridge.gates})));
    // Calling observePipeline again on same snapshotVersion is a no-op (0 duplicates!).
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(CloudError::Ok),
                            static_cast<uint8_t>(cloud.observePipeline(pipe, net, {f.sorter.state(), bridge.gates})));
    TEST_ASSERT_TRUE(cloud.hasPendingEvent());
    TEST_ASSERT_EQUAL_UINT32(1u, pipe.countersSnapshot().mentahCount);

    // 2. Bring WiFi + NTP + Blynk online and drain reconnect sync + pending event #1 cleanly!
    wifiCtx.status = WifiTransportStatus::Connected;
    wifiCtx.ipv4 = 0xC0A80164u;
    ntpCtx.hasResp = true;
    blynkCtx.status = BlynkTransportStatus::Connected;
    for (unsigned i = 0; i < 4'000u && (!cloud.status().blynkConnected || cloud.hasPendingEvent() || cloud.status().statusSyncPending); ++i) {
        f.step(4'000u);
        stepCloudAndSyncPermission(true);
    }
    TEST_ASSERT_TRUE(net.isNtpSynchronized());
    TEST_ASSERT_TRUE(cloud.status().blynkConnected);
    TEST_ASSERT_FALSE(cloud.hasPendingEvent());
    TEST_ASSERT_EQUAL_UINT32(1u, cloud.status().submittedEventCount);
    TEST_ASSERT_EQUAL_UINT32(0u, cloud.status().confirmedDeliveryCount);  // Honest: no ACK

    // 3. Cycle #2 online (Matang + Kecil -> W3 Ekonomis) with WiFi/Blynk disconnect mid-PositioningGuide!
    runOneCycle(MaturityCategory::Matang, SizeCategory::Kecil, true);
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(CloudError::Ok),
                            static_cast<uint8_t>(cloud.observePipeline(pipe, net, {f.sorter.state(), bridge.gates})));
    TEST_ASSERT_TRUE(cloud.hasPendingEvent());

    // Reconnect and flush Cycle #2!
    wifiCtx.status = WifiTransportStatus::Connected;
    wifiCtx.ipv4 = 0xC0A80164u;
    blynkCtx.status = BlynkTransportStatus::Connected;
    for (unsigned i = 0; i < 4'000u && (!cloud.status().blynkConnected || cloud.hasPendingEvent() || cloud.status().statusSyncPending); ++i) {
        f.step(4'000u);
        stepCloudAndSyncPermission(true);
    }
    TEST_ASSERT_EQUAL_UINT32(2u, cloud.status().submittedEventCount);

    // 4. Remote V4 = 0 pause/stop -> OrangeSorter enters fail-closed Fault(Stop) per Stage 10B contract;
    // retained V4 = 1 rejected; live V4 = 1 while disarmed rejected; live V4 = 1 when ready clears remotePaused!
    const uint32_t sess = cloud.status().activeSessionId;
    blynkCtx.cmds.push({BlynkPins::kAutoMode, 0, sess, 1u, false});
    f.step(4'000u);
    stepCloudAndSyncPermission(true);
    TEST_ASSERT_TRUE(cloud.isRemotePaused());
    TEST_ASSERT_FALSE(f.permission.enabled);
    TEST_ASSERT_TRUE(f.permission.stop);
    f.step(4'000u);
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(SystemState::Fault), static_cast<uint8_t>(f.sorter.state()));

    // Retained V4 = 1 rejected!
    blynkCtx.cmds.push({BlynkPins::kAutoMode, 1, sess, 2u, true});
    f.step(4'000u);
    stepCloudAndSyncPermission(true);
    TEST_ASSERT_TRUE(cloud.isRemotePaused());

    // Live V4 = 1 while production disarmed rejected!
    bridge.gates.productionArmed = false;
    blynkCtx.cmds.push({BlynkPins::kAutoMode, 1, sess, 3u, false});
    f.step(4'000u);
    stepCloudAndSyncPermission(true);
    TEST_ASSERT_TRUE(cloud.isRemotePaused());
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(BlynkCommandRejectReason::DisarmedProduction),
                            static_cast<uint8_t>(cloud.lastCommandRejectReason()));

    // Restore armed local gates + fresh live V4 = 1 -> resumes cleanly!
    bridge.gates.productionArmed = true;
    blynkCtx.cmds.push({BlynkPins::kAutoMode, 1, sess, 4u, false});
    f.step(4'000u);
    stepCloudAndSyncPermission(true);
    TEST_ASSERT_FALSE(cloud.isRemotePaused());
    TEST_ASSERT_TRUE(f.permission.enabled);

    // Verify final 1:1 parity between Stage 12 counters, Stage 11 Serial CSV, and Stage 14 Blynk writes!
    const auto snap = pipe.countersSnapshot();
    TEST_ASSERT_EQUAL_UINT32(1u, snap.mentahCount);
    TEST_ASSERT_EQUAL_UINT32(0u, snap.setengahMatangCount);
    TEST_ASSERT_EQUAL_UINT32(1u, snap.matangCount);
    TEST_ASSERT_EQUAL_UINT32(2u, pipe.logger().emittedCount());
    unsigned v11Count = 0u;
    int32_t lastV3 = -1;
    int32_t lastV8 = -1;
    std::string lastV13;
    for (const auto& w : blynkCtx.writes) {
        if (w.vpin == BlynkPins::kEventLog) ++v11Count;
        if (w.vpin == BlynkPins::kMatangCounter) lastV3 = w.intValue;
        if (w.vpin == BlynkPins::kMentahCounter) lastV8 = w.intValue;
        if (w.vpin == BlynkPins::kBusinessGrade) lastV13 = w.stringValue;
    }
    TEST_ASSERT_EQUAL_UINT(2u, v11Count);
    TEST_ASSERT_EQUAL_INT32(1, lastV3);
    TEST_ASSERT_EQUAL_INT32(1, lastV8);
    TEST_ASSERT_EQUAL_STRING("Ekonomis", lastV13.c_str());
}

inline void test_integration_phase0_compatibility_and_offline_burst_stage15_handover() {
    // 1. Default-constructed Phase 0 CloudClient fails closed cleanly.
    CloudClient defaultClient;
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(CloudError::NotConfigured),
                            static_cast<uint8_t>(defaultClient.begin()));
    defaultClient.tick(100u);
    TEST_ASSERT_FALSE(defaultClient.isOnline());
    TEST_ASSERT_FALSE(defaultClient.isTimeSynced());
    TEST_ASSERT_FALSE(defaultClient.isAutoModeEnabled());  // Fail-closed until configured!
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(ConnectionState::Disconnected),
                            static_cast<uint8_t>(defaultClient.connectionState()));
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(CloudError::NotConfigured),
                            static_cast<uint8_t>(defaultClient.publishRecord(SortingRecord{}, {}, "READY", "CMD")));
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(CloudError::DeferredToStage15),
                            static_cast<uint8_t>(defaultClient.enqueueOfflineRecord(SortingRecord{})));

    // 2. When 2 fruits finish offline via SortingOutcomePipeline, Stage 14 protects fruit #1
    // in pending slot and signals PendingEventBusy for fruit #2 so Stage 15 can buffer it!
    VirtualClock clk;
    clk.setMs(1'000u);
    FakeBlynkTransport tr{&clk};
    CloudClient cloud(clk.port(), tr.port());
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(CloudError::Ok),
                            static_cast<uint8_t>(cloud.begin(makeValidCloudConfig())));

    network_time_test::FakeWifiTransport wifi{&clk};
    network_time_test::FakeNtpTransport ntp{&clk};
    NetworkTimeService net(clk.port(), wifi.port(), ntp.port());
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(NetworkError::Ok),
                            static_cast<uint8_t>(net.begin(network_time_test::makeValidConfig())));

    event_log_test::FakeSerialSink sink;
    sink.txSpace = 512u;
    SortingOutcomePipeline pipe(sink.port(), {EventLogFormat::CsvRow, 128u, false});
    const SystemLiveStatus live{SystemState::Idle, makeAllGatesReady()};

    pipe.ingest(event_log_test::makeValidSuccessOutcome(1u, 1u, 1'000u, MaturityCategory::Mentah, SizeCategory::Sedang));
    while (pipe.hasPendingLog()) { sink.txSpace = 512u; pipe.pumpLogger(); }
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(CloudError::Ok),
                            static_cast<uint8_t>(cloud.observePipeline(pipe, net, live)));
    TEST_ASSERT_TRUE(cloud.hasPendingEvent());

    pipe.ingest(event_log_test::makeValidSuccessOutcome(2u, 2u, 1'000u, MaturityCategory::Matang, SizeCategory::Besar));
    while (pipe.hasPendingLog()) { sink.txSpace = 512u; pipe.pumpLogger(); }
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(CloudError::PendingEventBusy),
                            static_cast<uint8_t>(cloud.observePipeline(pipe, net, live)));

    // Stage 15 handover extracts fruit #1 & #2 safely, then replays both cleanly once online!
    const auto ev1 = cloud.takePendingEventForStage15Handover();
    TEST_ASSERT_TRUE(ev1.has_value());
    TEST_ASSERT_EQUAL_UINT32(1u, ev1->stamped.stage11Event.record.sequenceId);
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(CloudError::Ok),
                            static_cast<uint8_t>(cloud.observePipeline(pipe, net, live)));
    const auto ev2 = cloud.takePendingEventForStage15Handover();
    TEST_ASSERT_TRUE(ev2.has_value());
    TEST_ASSERT_EQUAL_UINT32(2u, ev2->stamped.stage11Event.record.sequenceId);

    // Connect Blynk and verify deadlock-free FIFO replay of both handed-over events!
    const auto onNet = makeOnlineNetwork(false);
    cloud.tick(onNet, live, true);
    tr.status = BlynkTransportStatus::Connected;
    clk.advanceMs(100u);
    cloud.tick(onNet, live, true);
    for (unsigned i = 0; i < 10u && cloud.status().statusSyncPending; ++i) {
        clk.advanceMs(100u);
        cloud.tick(onNet, live, true);
    }
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(CloudError::Ok),
                            static_cast<uint8_t>(cloud.submitHandoverReplayEvent(*ev1)));
    for (unsigned i = 0; i < 30u && cloud.hasPendingEvent(); ++i) {
        clk.advanceMs(100u);
        cloud.tick(onNet, live, true);
    }
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(CloudError::Ok),
                            static_cast<uint8_t>(cloud.submitHandoverReplayEvent(*ev2)));
    for (unsigned i = 0; i < 30u && cloud.hasPendingEvent(); ++i) {
        clk.advanceMs(100u);
        cloud.tick(onNet, live, true);
    }
    TEST_ASSERT_EQUAL_UINT32(2u, cloud.status().submittedEventCount);
}

}  // namespace cloud_client_test
