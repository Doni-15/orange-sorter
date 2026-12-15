#include <unity.h>

#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstring>
#include <thread>
#include <vector>

#include "cloud/CloudClient.hpp"
#include "cloud/Esp32NetworkWorker.hpp"
#include "cloud/NetworkTimeService.hpp"
#include "cloud/NetworkWorkerBridge.hpp"
#include "cloud/OfflineRecordQueue.hpp"
#include "cloud/SpscRingBuffer.hpp"

using namespace orange_sorter::cloud;
using namespace orange_sorter::application;
using namespace orange_sorter::hardware;
using namespace orange_sorter::models;

namespace {

struct FakeClock {
    uint32_t nowMs = 1000u;
    uint32_t nowUs = 1'000'000u;

    MonotonicClockPort port() {
        return {this, &readMs, &readUs};
    }

    void advanceMs(uint32_t deltaMs) {
        nowMs += deltaMs;
        nowUs += deltaMs * 1000u;
    }

    static uint32_t readMs(void* ctx) { return static_cast<FakeClock*>(ctx)->nowMs; }
    static uint32_t readUs(void* ctx) { return static_cast<FakeClock*>(ctx)->nowUs; }
};

struct FakeBackend {
    WifiTransportStatus wifiStatus = WifiTransportStatus::Disconnected;
    uint32_t ipv4 = 0u;
    bool ntpReady = false;
    int64_t ntpEpoch = 1765700000LL;
    uint32_t ntpSyncSeq = 0u;
    BlynkTransportStatus blynkStatus = BlynkTransportStatus::Disconnected;
    bool writeShouldSucceed = true;
    uint32_t wifiBeginCalls = 0u;
    uint32_t wifiAbortCalls = 0u;
    uint32_t ntpStartCalls = 0u;
    uint32_t blynkConnectCalls = 0u;
    uint32_t blynkAbortCalls = 0u;
    std::vector<BlynkPinWrite> receivedWrites;

    uint32_t freeHeap = 180000u;
    uint32_t minFreeHeap = 165000u;
    uint32_t stackHwm = 2800u;

    WorkerBackendPort port() {
        return {this, &wifiBegin, &wifiAbort, &wifiPoll,
                &ntpStart, &ntpStop, &ntpPollEpoch,
                &blynkConnect, &blynkAbort, &blynkPoll, &blynkWritePin,
                &sampleMetrics};
    }

    static bool wifiBegin(void* ctx, const char* /*ssid*/, const char* /*pass*/, uint8_t /*ch*/) {
        auto& self = *static_cast<FakeBackend*>(ctx);
        ++self.wifiBeginCalls;
        self.wifiStatus = WifiTransportStatus::InProgress;
        return true;
    }
    static void wifiAbort(void* ctx) {
        auto& self = *static_cast<FakeBackend*>(ctx);
        ++self.wifiAbortCalls;
        self.wifiStatus = WifiTransportStatus::Disconnected;
        self.ipv4 = 0u;
    }
    static WifiTransportStatus wifiPoll(void* ctx, uint32_t& outIpv4) {
        auto& self = *static_cast<FakeBackend*>(ctx);
        outIpv4 = self.ipv4;
        return self.wifiStatus;
    }
    static bool ntpStart(void* ctx, const char* /*p*/, const char* /*b*/, int32_t, int32_t) {
        auto& self = *static_cast<FakeBackend*>(ctx);
        ++self.ntpStartCalls;
        return true;
    }
    static void ntpStop(void* ctx) {
        static_cast<FakeBackend*>(ctx)->ntpReady = false;
    }
    static bool ntpPollEpoch(void* ctx, int64_t& outEpoch, uint32_t& outSeq) {
        auto& self = *static_cast<FakeBackend*>(ctx);
        if (!self.ntpReady) {
            return false;
        }
        outEpoch = self.ntpEpoch;
        outSeq = self.ntpSyncSeq;
        return true;
    }
    static bool blynkConnect(void* ctx, const char*, const char*, const char*, uint16_t, bool) {
        auto& self = *static_cast<FakeBackend*>(ctx);
        ++self.blynkConnectCalls;
        self.blynkStatus = BlynkTransportStatus::Connecting;
        return true;
    }
    static void blynkAbort(void* ctx) {
        auto& self = *static_cast<FakeBackend*>(ctx);
        ++self.blynkAbortCalls;
        self.blynkStatus = BlynkTransportStatus::Disconnected;
    }
    static BlynkTransportStatus blynkPoll(void* ctx) {
        return static_cast<FakeBackend*>(ctx)->blynkStatus;
    }
    static bool blynkWritePin(void* ctx, const BlynkPinWrite& w) {
        auto& self = *static_cast<FakeBackend*>(ctx);
        if (!self.writeShouldSucceed) {
            return false;
        }
        self.receivedWrites.push_back(w);
        return true;
    }
    static void sampleMetrics(void* ctx, uint32_t& fh, uint32_t& mfh, uint32_t& shwm) {
        auto& self = *static_cast<FakeBackend*>(ctx);
        fh = self.freeHeap;
        mfh = self.minFreeHeap;
        shwm = self.stackHwm;
    }
};

NetworkTimeConfig validNetConfig() {
    NetworkTimeConfig cfg{};
    cfg.credentials.ssid = "TestWiFi";
    cfg.credentials.password = "SecretPass";
    return cfg;
}

CloudClientConfig validCloudConfig() {
    CloudClientConfig cfg{};
    cfg.credentials.templateId = "TMPL12345";
    cfg.credentials.templateName = "Orange Sorter";
    cfg.credentials.authToken = "ValidTestAuthToken12345";
    cfg.server.host = "blynk.cloud";
    cfg.server.port = 443u;
    cfg.server.useTls = true;
    return cfg;
}

LocalSafetyGates armedGates() {
    LocalSafetyGates g{};
    g.productionArmed = true;
    g.timingGateClosed = true;
    g.calibrationReady = true;
    g.modelReady = true;
    g.hardwareFaultActive = false;
    g.rehomeAuthorized = true;
    g.gatePathClear = true;
    g.downstreamClear = true;
    g.staleCycleActive = false;
    g.localStopRequested = false;
    return g;
}

}  // namespace

void setUp() {}
void tearDown() {}

void test_spsc_fifo_capacity_and_uint32_wraparound() {
    SpscRingBuffer<uint32_t, 4u> ring;
    TEST_ASSERT_TRUE(ring.empty());
    TEST_ASSERT_FALSE(ring.full());
    TEST_ASSERT_EQUAL_UINT32(0u, static_cast<uint32_t>(ring.size()));

    for (uint32_t i = 1u; i <= 4u; ++i) {
        TEST_ASSERT_TRUE(ring.tryPush(i * 10u));
    }
    TEST_ASSERT_TRUE(ring.full());
    TEST_ASSERT_EQUAL_UINT32(4u, static_cast<uint32_t>(ring.size()));
    TEST_ASSERT_FALSE(ring.tryPush(999u));

    for (uint32_t i = 1u; i <= 4u; ++i) {
        uint32_t v = 0u;
        TEST_ASSERT_TRUE(ring.tryPop(v));
        TEST_ASSERT_EQUAL_UINT32(i * 10u, v);
    }
    TEST_ASSERT_TRUE(ring.empty());
    uint32_t unused = 0u;
    TEST_ASSERT_FALSE(ring.tryPop(unused));

    // Rollover across UINT32_MAX -> 0
    ring.setIndicesForTest(0xFFFFFFFEu, 0xFFFFFFFEu);
    for (uint32_t i = 0u; i < 4u; ++i) {
        TEST_ASSERT_TRUE(ring.tryPush(100u + i));
    }
    TEST_ASSERT_TRUE(ring.full());
    TEST_ASSERT_FALSE(ring.tryPush(999u));
    for (uint32_t i = 0u; i < 4u; ++i) {
        uint32_t v = 0u;
        TEST_ASSERT_TRUE(ring.tryPop(v));
        TEST_ASSERT_EQUAL_UINT32(100u + i, v);
    }
    TEST_ASSERT_TRUE(ring.empty());
}

void test_bridge_connects_wifi_ntp_blynk_and_propagates_metrics() {
    FakeClock clock;
    FakeBackend backend;
    auto bport = backend.port();
    NetworkWorkerBridge bridge;

    NetworkTimeService net(clock.port(), bridge.wifiPort(), bridge.ntpPort());
    CloudClient cloud(clock.port(), bridge.blynkPort());
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(NetworkError::Ok),
                            static_cast<uint8_t>(net.begin(validNetConfig())));
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(CloudError::Ok),
                            static_cast<uint8_t>(cloud.begin(validCloudConfig())));

    // Core 1 starts WiFi connect
    net.tick(true);
    bridge.stepWorker(bport, clock.nowMs, 120u);
    TEST_ASSERT_EQUAL_UINT32(1u, backend.wifiBeginCalls);

    // Core 0 reports WiFi connected + valid IP
    backend.wifiStatus = WifiTransportStatus::Connected;
    backend.ipv4 = 0xC0A80164u;
    clock.advanceMs(100u);
    bridge.stepWorker(bport, clock.nowMs, 200u);
    bridge.drainWorkerStatus(clock.nowMs);
    net.tick(true);
    TEST_ASSERT_TRUE(net.isWifiConnected());
    TEST_ASSERT_EQUAL_UINT32(0xC0A80164u, net.status().ipv4);

    // NTP start & sync (NetworkTimeService starts NTP on the tick following WiFi Connected transition)
    net.tick(true);
    bridge.stepWorker(bport, clock.nowMs, 150u);
    TEST_ASSERT_EQUAL_UINT32(1u, backend.ntpStartCalls);
    backend.ntpReady = true;
    backend.ntpSyncSeq = 1u;
    clock.advanceMs(200u);
    bridge.stepWorker(bport, clock.nowMs, 180u);
    bridge.drainWorkerStatus(clock.nowMs);
    net.tick(true);
    TEST_ASSERT_TRUE(net.isNtpSynchronized());

    // Blynk connect via Core 0
    SystemLiveStatus live{SystemState::Idle, armedGates()};
    cloud.tick(net.status(), live, true);
    bridge.stepWorker(bport, clock.nowMs, 450000u);  // Simulated 450 ms TLS handshake on Core 0!
    TEST_ASSERT_EQUAL_UINT32(1u, backend.blynkConnectCalls);

    backend.blynkStatus = BlynkTransportStatus::Connected;
    clock.advanceMs(500u);
    bridge.stepWorker(bport, clock.nowMs, 800u);
    bridge.drainWorkerStatus(clock.nowMs);
    const auto cRes = cloud.tick(net.status(), live, true);
    TEST_ASSERT_TRUE(cloud.status().blynkConnected);
    TEST_ASSERT_FALSE(cRes.timingOverrun);
    TEST_ASSERT_EQUAL_UINT32(165000u, bridge.diagnostics().minFreeHeapBytes);
    TEST_ASSERT_EQUAL_UINT32(2800u, bridge.diagnostics().stackHighWaterBytes);
    TEST_ASSERT_EQUAL_UINT32(450000u, bridge.diagnostics().maxWorkerOpUs);
}

void test_queue_saturation_never_blocks_core1_and_remote_pause_preempts_backlog() {
    FakeClock clock;
    FakeBackend backend;
    auto bport = backend.port();
    NetworkWorkerBridge bridge;

    auto bp = bridge.blynkPort();
    TEST_ASSERT_TRUE(bp.bound());
    // Establish connected session 1
    BlynkCredentials creds{"TMPL1", "OS", "ValidToken123"};
    BlynkServerConfig srv{};
    TEST_ASSERT_TRUE(bp.beginConnect(bp.context, creds, srv, 1u));
    bridge.stepWorker(bport, clock.nowMs);
    backend.blynkStatus = BlynkTransportStatus::Connected;
    bridge.stepWorker(bport, clock.nowMs);
    bridge.drainWorkerStatus(clock.nowMs);

    // Saturate outbound telemetry ring completely while Core 0 is stalled (not stepping)
    BlynkPinWrite pin{};
    pin.vpin = 0u;
    pin.kind = BlynkValueKind::Int32;
    pin.intValue = 100;
    bool confirmed = true;
    for (std::size_t i = 0u; i < kTelemetryQueueCapacity; ++i) {
        pin.intValue = static_cast<int32_t>(i);
        TEST_ASSERT_TRUE(bp.writePin(bp.context, 1u, pin, confirmed));
        // Blynk virtualWrite NEVER confirms cloud delivery!
        TEST_ASSERT_FALSE(confirmed);
    }
    // Queue full: MUST fail immediately non-blocking and increment drop counter
    TEST_ASSERT_FALSE(bp.writePin(bp.context, 1u, pin, confirmed));
    TEST_ASSERT_EQUAL_UINT32(1u, bridge.diagnostics().telemetryDropFullCount);

    // Even with telemetry queue 100% saturated, remote V4=0 pause arrives IMMEDIATELY!
    BlynkIncomingCommand pauseCmd{};
    pauseCmd.vpin = 4u;
    pauseCmd.intValue = 0;
    pauseCmd.sessionId = 1u;
    pauseCmd.commandSeq = 1u;
    pauseCmd.retained = false;
    TEST_ASSERT_TRUE(bridge.pushIncomingRemoteCommand(pauseCmd));

    BlynkIncomingCommand rx{};
    TEST_ASSERT_TRUE(bp.pollCommand(bp.context, 1u, rx));
    TEST_ASSERT_EQUAL_UINT8(4u, rx.vpin);
    TEST_ASSERT_EQUAL_INT32(0, rx.intValue);
}

void test_stale_remote_enable_and_stale_session_writes_rejected() {
    FakeClock clock;
    FakeBackend backend;
    auto bport = backend.port();
    NetworkWorkerBridge bridge;

    NetworkTimeService net(clock.port(), bridge.wifiPort(), bridge.ntpPort());
    CloudClient cloud(clock.port(), bridge.blynkPort());
    net.begin(validNetConfig());
    cloud.begin(validCloudConfig());

    // Bring up WiFi + Blynk session 1
    net.tick(true);
    bridge.stepWorker(bport, clock.nowMs);
    backend.wifiStatus = WifiTransportStatus::Connected;
    backend.ipv4 = 0x0A000002u;
    bridge.stepWorker(bport, clock.nowMs);
    bridge.drainWorkerStatus(clock.nowMs);
    net.tick(true);

    // Disarmed system: retained V4=1 and live V4=1 MUST NOT arm or bypass local gates
    SystemLiveStatus disarmedLive{SystemState::Hold, {}};  // All gates false!
    cloud.tick(net.status(), disarmedLive, true);
    bridge.stepWorker(bport, clock.nowMs);
    backend.blynkStatus = BlynkTransportStatus::Connected;
    bridge.stepWorker(bport, clock.nowMs);
    bridge.drainWorkerStatus(clock.nowMs);
    cloud.tick(net.status(), disarmedLive, true);
    TEST_ASSERT_TRUE(cloud.status().blynkConnected);
    const uint32_t session1 = cloud.status().activeSessionId;

    // Push V4=0 pause (accepted), then retained V4=1 (rejected), then live V4=1 while disarmed (rejected)
    TEST_ASSERT_TRUE(bridge.pushIncomingRemoteCommand({4u, 0, session1, 1u, false}));
    cloud.tick(net.status(), disarmedLive, true);
    TEST_ASSERT_TRUE(cloud.isRemotePaused());

    TEST_ASSERT_TRUE(bridge.pushIncomingRemoteCommand({4u, 1, session1, 2u, true}));
    cloud.tick(net.status(), disarmedLive, true);
    TEST_ASSERT_TRUE(cloud.isRemotePaused());
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(BlynkCommandRejectReason::StaleCommand),
                            static_cast<uint8_t>(cloud.lastCommandRejectReason()));

    TEST_ASSERT_TRUE(bridge.pushIncomingRemoteCommand({4u, 1, session1, 3u, false}));
    cloud.tick(net.status(), disarmedLive, true);
    TEST_ASSERT_TRUE(cloud.isRemotePaused());
    TEST_ASSERT_FALSE(cloud.computeSorterPermission(disarmedLive.safetyGates).enabled);

    // Push a write tagged for session1, then requestWorkerReset() before Core 0 consumes it:
    // Core 0 MUST discard the old-generation write!
    auto bp = bridge.blynkPort();
    BlynkPinWrite pin{};
    pin.vpin = 7u;
    pin.kind = BlynkValueKind::String;
    std::strcpy(pin.stringValue, "OLD_GEN");
    bool confirmed = false;
    TEST_ASSERT_TRUE(bp.writePin(bp.context, session1, pin, confirmed));

    const uint32_t genBefore = bridge.currentGeneration();
    TEST_ASSERT_TRUE(bridge.requestWorkerReset());
    TEST_ASSERT_EQUAL_UINT32(genBefore + 1u, bridge.currentGeneration());

    // Step worker: old-generation write must be discarded, never sent to backend!
    backend.receivedWrites.clear();
    bridge.stepWorker(bport, clock.nowMs);
    TEST_ASSERT_EQUAL_UINT32(0u, static_cast<uint32_t>(backend.receivedWrites.size()));
    TEST_ASSERT_GREATER_OR_EQUAL_UINT32(1u, bridge.diagnostics().staleWriteDiscardCount);
}

void test_worker_stall_detected_without_halting_core1() {
    FakeClock clock;
    FakeBackend backend;
    auto bport = backend.port();
    NetworkWorkerBridge bridge;

    bridge.stepWorker(bport, clock.nowMs);
    bridge.drainWorkerStatus(clock.nowMs);
    TEST_ASSERT_FALSE(bridge.isWorkerStalled(clock.nowMs, 5000u));

    // Worker stops stepping for 6000 ms (simulated Core-0 TLS hang)
    clock.advanceMs(6000u);
    bridge.drainWorkerStatus(clock.nowMs);
    TEST_ASSERT_TRUE(bridge.isWorkerStalled(clock.nowMs, 5000u));

    // Worker resumes -> stall clears
    bridge.stepWorker(bport, clock.nowMs);
    bridge.drainWorkerStatus(clock.nowMs);
    TEST_ASSERT_FALSE(bridge.isWorkerStalled(clock.nowMs, 5000u));
}

void test_real_multithreaded_cross_core_spsc_stress() {
    NetworkWorkerBridge bridge;
    FakeBackend backend;
    backend.wifiStatus = WifiTransportStatus::Connected;
    backend.ipv4 = 0xC0A8010Au;
    backend.blynkStatus = BlynkTransportStatus::Connected;
    auto bport = backend.port();

    auto bp = bridge.blynkPort();
    BlynkCredentials creds{"TMPL1", "OS", "Token123"};
    BlynkServerConfig srv{};
    TEST_ASSERT_TRUE(bp.beginConnect(bp.context, creds, srv, 1u));
    bridge.stepWorker(bport, 100u);
    backend.blynkStatus = BlynkTransportStatus::Connected;
    bridge.stepWorker(bport, 100u);
    bridge.drainWorkerStatus(100u);

    std::atomic<bool> stopWorker{false};
    std::atomic<uint32_t> remotePushed{0u};
    std::thread core0([&]() {
        uint32_t tMs = 100u;
        uint32_t seq = 1u;
        while (!stopWorker.load(std::memory_order_acquire)) {
            bridge.stepWorker(bport, tMs, 50u);
            if ((tMs % 50u) == 0u && seq <= 40u) {
                BlynkIncomingCommand cmd{4u, (seq % 2u == 0u) ? 0 : 1, 1u, seq, false};
                if (bridge.pushIncomingRemoteCommand(cmd)) {
                    ++seq;
                    remotePushed.fetch_add(1u, std::memory_order_release);
                }
            }
            ++tMs;
            std::this_thread::yield();
        }
        // Final drain pass
        for (int i = 0; i < 64; ++i) {
            bridge.stepWorker(bport, tMs++, 50u);
        }
    });

    uint32_t pushedWrites = 0u;
    uint32_t receivedCmds = 0u;
    uint32_t lastCmdSeq = 0u;
    for (uint32_t i = 0u; i < 1000u; ++i) {
        BlynkPinWrite pin{};
        pin.vpin = 0u;
        pin.kind = BlynkValueKind::Int32;
        pin.intValue = static_cast<int32_t>(i);
        bool confirmed = true;
        if (bp.writePin(bp.context, 1u, pin, confirmed)) {
            TEST_ASSERT_FALSE(confirmed);
            ++pushedWrites;
        }
        bridge.drainWorkerStatus(100u + i);
        BlynkIncomingCommand cmd{};
        while (bp.pollCommand(bp.context, 1u, cmd)) {
            TEST_ASSERT_TRUE(cmd.commandSeq > lastCmdSeq);
            lastCmdSeq = cmd.commandSeq;
            ++receivedCmds;
        }
        if ((i % 8u) == 0u) {
            std::this_thread::yield();
        }
    }

    stopWorker.store(true, std::memory_order_release);
    core0.join();

    // Drain any remaining remote commands after Core-0 stopped
    BlynkIncomingCommand cmd{};
    while (bp.pollCommand(bp.context, 1u, cmd)) {
        TEST_ASSERT_TRUE(cmd.commandSeq > lastCmdSeq);
        lastCmdSeq = cmd.commandSeq;
        ++receivedCmds;
    }

    // Conservation & strict FIFO ordering oracle on received writes
    TEST_ASSERT_EQUAL_UINT32(pushedWrites, static_cast<uint32_t>(backend.receivedWrites.size()));
    int32_t prevVal = -1;
    for (const auto& w : backend.receivedWrites) {
        TEST_ASSERT_TRUE(w.intValue > prevVal);
        prevVal = w.intValue;
    }
    TEST_ASSERT_EQUAL_UINT32(remotePushed.load(std::memory_order_acquire), receivedCmds);
    TEST_ASSERT_GREATER_THAN_UINT32(0u, pushedWrites);
}

void test_reconnect_storm_discards_stale_attempt_writes_and_commands() {
    FakeClock clock;
    FakeBackend backend;
    auto bport = backend.port();
    NetworkWorkerBridge bridge;
    auto bp = bridge.blynkPort();

    BlynkCredentials creds{"TMPL1", "OS", "Token123"};
    BlynkServerConfig srv{};
    TEST_ASSERT_TRUE(bp.beginConnect(bp.context, creds, srv, 1u));
    bridge.stepWorker(bport, clock.nowMs);
    backend.blynkStatus = BlynkTransportStatus::Connected;
    bridge.stepWorker(bport, clock.nowMs);
    bridge.drainWorkerStatus(clock.nowMs);

    // Queue write under attempt 1, plus remote command under attempt 1
    BlynkPinWrite pin{};
    pin.vpin = 11u;
    pin.kind = BlynkValueKind::String;
    std::strcpy(pin.stringValue, "ATTEMPT1_WRITE");
    bool confirmed = false;
    TEST_ASSERT_TRUE(bp.writePin(bp.context, 1u, pin, confirmed));
    TEST_ASSERT_TRUE(bridge.pushIncomingRemoteCommand({4u, 1, 0u, 1u, false}));

    // Before Core 0 drains write, Core 1 aborts attempt 1 and begins attempt 2
    bp.abortConnect(bp.context, 1u);
    TEST_ASSERT_TRUE(bp.beginConnect(bp.context, creds, srv, 2u));
    backend.receivedWrites.clear();
    bridge.stepWorker(bport, clock.nowMs);
    backend.blynkStatus = BlynkTransportStatus::Connected;
    bridge.stepWorker(bport, clock.nowMs);
    bridge.drainWorkerStatus(clock.nowMs);

    // Old attempt-1 write MUST have been discarded by Core 0!
    TEST_ASSERT_EQUAL_UINT32(0u, static_cast<uint32_t>(backend.receivedWrites.size()));
    TEST_ASSERT_GREATER_OR_EQUAL_UINT32(1u, bridge.diagnostics().staleWriteDiscardCount);

    // Old attempt-1 remote command MUST be discarded by Core 1 when now on attempt 2!
    BlynkIncomingCommand rx{};
    TEST_ASSERT_FALSE(bp.pollCommand(bp.context, 2u, rx));
    TEST_ASSERT_GREATER_OR_EQUAL_UINT32(1u, bridge.diagnostics().staleRemoteCmdDiscardCount);
}

void test_port_poll_before_drain_still_refreshes_heartbeat_no_false_stall() {
    FakeClock clock;
    FakeBackend backend;
    auto bport = backend.port();
    NetworkWorkerBridge bridge;
    auto wp = bridge.wifiPort();
    auto bp = bridge.blynkPort();

    // Establish initial heartbeat baseline at t = 1000 ms
    bridge.stepWorker(bport, clock.nowMs);
    bridge.drainWorkerStatus(clock.nowMs);
    TEST_ASSERT_FALSE(bridge.isWorkerStalled(clock.nowMs, 5000u));

    // Worker makes healthy progress at t = 4000 ms, then port*Poll() drains statusToCore1_
    // BEFORE drainWorkerStatus(4000) runs!
    clock.advanceMs(3000u);  // nowMs = 4000
    bridge.stepWorker(bport, clock.nowMs);
    uint32_t outId = 0u;
    (void)wp.pollStatus(wp.context, 0u, outId);
    (void)bp.pollStatus(bp.context, 0u, outId);
    bridge.drainWorkerStatus(clock.nowMs);

    // At t = 7000 ms (6000 ms since 1000, but only 3000 ms since healthy heartbeat at 4000),
    // worker MUST NOT be falsely flagged stalled!
    clock.advanceMs(3000u);  // nowMs = 7000
    TEST_ASSERT_EQUAL_UINT32(4000u, bridge.diagnostics().lastHeartbeatObservedMs);
    TEST_ASSERT_FALSE(bridge.isWorkerStalled(clock.nowMs, 5000u));
}

void test_inflight_remote_command_racing_worker_reset_uses_worker_generation() {
    FakeClock clock;
    FakeBackend backend;
    auto bport = backend.port();
    NetworkWorkerBridge bridge;
    auto bp = bridge.blynkPort();

    // Session 1 on generation 1 with attemptId = 1
    BlynkCredentials creds{"TMPL1", "OS", "Token123"};
    BlynkServerConfig srv{};
    TEST_ASSERT_TRUE(bp.beginConnect(bp.context, creds, srv, 1u));
    bridge.stepWorker(bport, clock.nowMs);
    backend.blynkStatus = BlynkTransportStatus::Connected;
    bridge.stepWorker(bport, clock.nowMs);
    bridge.drainWorkerStatus(clock.nowMs);

    // Core 1 requests worker reset (generation 1 -> 2) BEFORE Core 0 notices!
    TEST_ASSERT_TRUE(bridge.requestWorkerReset());
    TEST_ASSERT_EQUAL_UINT32(2u, bridge.currentGeneration());

    // In-flight Core-0 BLYNK_WRITE(V4=1) from old gen-1 session pushes BEFORE Core 0 next stepWorker()
    TEST_ASSERT_TRUE(bridge.pushIncomingRemoteCommand({4u, 1, 0u, 77u, false}));

    // Core 1 resets its CloudClient session (next attemptId restarts at 1) and connects on generation 2
    TEST_ASSERT_TRUE(bp.beginConnect(bp.context, creds, srv, 1u));
    bridge.stepWorker(bport, clock.nowMs);
    backend.blynkStatus = BlynkTransportStatus::Connected;
    bridge.stepWorker(bport, clock.nowMs);
    bridge.drainWorkerStatus(clock.nowMs);

    // Stale pre-reset gen-1 V4=1 MUST be discarded even though gen-2 also uses attemptId == 1!
    BlynkIncomingCommand rx{};
    TEST_ASSERT_FALSE(bp.pollCommand(bp.context, 1u, rx));
    TEST_ASSERT_GREATER_OR_EQUAL_UINT32(1u, bridge.diagnostics().staleRemoteCmdDiscardCount);
}

void test_v4_tracker_connect_retained_49day_rollover_seq_wrap_and_placeholder_guard() {
    BlynkIncomingV4Tracker tracker{};

    // 1. Callback arriving BEFORE connect finishes (even when millis() > 1500!) MUST be retained!
    tracker.onConnectStart(10'000u);
    const auto duringConnBeforeCb = tracker.makeCommand(1, 10'050u, 1500u);
    TEST_ASSERT_TRUE(duringConnBeforeCb.retained);
    TEST_ASSERT_EQUAL_UINT32(1u, duringConnBeforeCb.commandSeq);

    tracker.onConnectedCallback(10'100u);
    const auto duringConnAfterCb = tracker.makeCommand(1, 12'000u, 1500u);
    // Still inside connectBounded() -> unconditionally retained!
    TEST_ASSERT_TRUE(duringConnAfterCb.retained);
    TEST_ASSERT_EQUAL_UINT32(2u, duringConnAfterCb.commandSeq);

    tracker.onConnectFinished(true, 10'150u);
    // Within 1500 ms of BLYNK_CONNECTED() stamp (10'100 + 500 = 10'600 < 11'600) -> retained!
    const auto insideWindow = tracker.makeCommand(1, 10'600u, 1500u);
    TEST_ASSERT_TRUE(insideWindow.retained);

    // Past 1500 ms window -> live (retained == false) and sticky latched!
    const auto liveCmd = tracker.makeCommand(0, 11'700u, 1500u);
    TEST_ASSERT_FALSE(liveCmd.retained);

    // 49.7-day millis() rollover returning to 10'200 ms MUST stay non-retained via sticky latch!
    const auto postRollover = tracker.makeCommand(0, 10'200u, 1500u);
    TEST_ASSERT_FALSE(postRollover.retained);

    // UINT32_MAX sequence wraparound MUST skip 0u (CloudClient rejects seq == 0u)!
    tracker.nextSeq = 0xFFFFFFFFu;
    const auto sMax = tracker.makeCommand(0, 12'000u, 1500u);
    const auto sWrap = tracker.makeCommand(0, 12'100u, 1500u);
    TEST_ASSERT_EQUAL_UINT32(0xFFFFFFFFu, sMax.commandSeq);
    TEST_ASSERT_EQUAL_UINT32(1u, sWrap.commandSeq);

    // Disconnect clears retained latch cleanly for next session
    tracker.onDisconnect();
    const auto afterDisc = tracker.makeCommand(1, 20'000u, 1500u);
    TEST_ASSERT_TRUE(afterDisc.retained);

    // Placeholder secret guard consistency (M-06): open WiFi empty password allowed, placeholders rejected
    TEST_ASSERT_TRUE(isPlaceholderNetworkSecret(nullptr, false));
    TEST_ASSERT_TRUE(isPlaceholderNetworkSecret("", false));
    TEST_ASSERT_FALSE(isPlaceholderNetworkSecret("", true));  // Open AP (Wokwi-GUEST)
    TEST_ASSERT_TRUE(isPlaceholderNetworkSecret("REPLACE_WITH_WIFI_PASSWORD", true));
    TEST_ASSERT_TRUE(isPlaceholderNetworkSecret("TMPL_REPLACE_ME", false));
    TEST_ASSERT_FALSE(isPlaceholderNetworkSecret("RealPassword123", true));

    // Timeout budget ordering invariant (M2-01): outer connect loop strictly exceeds socket/TLS cap
    TEST_ASSERT_GREATER_THAN_UINT32(Esp32NetworkWorker::kBlynkSocketTimeoutMs,
                                    Esp32NetworkWorker::kBlynkConnectTimeoutMs);
    TEST_ASSERT_GREATER_THAN_UINT32(Esp32NetworkWorker::kBlynkTlsHandshakeTimeoutSec * 1000u,
                                    Esp32NetworkWorker::kBlynkConnectTimeoutMs);
}

void test_control_queue_full_reset_syncs_worker_generation_before_new_command() {
    FakeClock clock;
    struct RaceCtx {
        NetworkWorkerBridge* bridge = nullptr;
        WifiTransportPort wp{};
        bool injected = false;
        uint32_t gen2ConnectCount = 0u;
        uint32_t abortCount = 0u;
    };

    NetworkWorkerBridge raceBridge;
    auto rwp = raceBridge.wifiPort();
    RaceCtx rctx{&raceBridge, rwp, false, 0u, 0u};

    // Push kControlQueueCapacity gen-1 WifiBegin commands to saturate controlToWorker_ completely
    const WifiCredentials oldCreds{"OldAP", "OldPass", 0u};
    for (uint32_t i = 1u; i <= kControlQueueCapacity; ++i) {
        TEST_ASSERT_TRUE(rwp.beginConnect(rwp.context, oldCreds, i));
    }

    WorkerBackendPort racePort{};
    racePort.context = &rctx;
    racePort.wifiBegin = [](void* c, const char* ssid, const char*, uint8_t) {
        auto& r = *static_cast<RaceCtx*>(c);
        if (!r.injected) {
            r.injected = true;
            // Core 0 just popped 1st command (14 left in ring; 1 free slot).
            // Re-fill that slot so requestWorkerReset() drops ResetSession while bumping generation_ 1 -> 2!
            const WifiCredentials fillCreds{"OldFill", "OldPass", 0u};
            (void)r.wp.beginConnect(r.wp.context, fillCreds, 99u);
            (void)r.bridge->requestWorkerReset();
        } else if (ssid != nullptr && std::strcmp(ssid, "NewGen2AP") == 0) {
            ++r.gen2ConnectCount;
        }
        return true;
    };
    racePort.wifiAbort = [](void* c) { ++static_cast<RaceCtx*>(c)->abortCount; };
    racePort.wifiPoll = [](void*, uint32_t& ip) { ip = 0u; return WifiTransportStatus::Disconnected; };
    racePort.ntpStart = [](void*, const char*, const char*, int32_t, int32_t) { return true; };
    racePort.ntpStop = [](void*) {};
    racePort.ntpPollEpoch = [](void*, int64_t&, uint32_t&) { return false; };
    racePort.blynkConnect = [](void*, const char*, const char*, const char*, uint16_t, bool) { return true; };
    racePort.blynkAbort = [](void*) {};
    racePort.blynkPoll = [](void*) { return BlynkTransportStatus::Disconnected; };
    racePort.blynkWritePin = [](void*, const BlynkPinWrite&) { return true; };
    racePort.sampleMetrics = nullptr;

    // Because generation_ bumped 1->2 DURING stepWorker()'s control loop (with ResetSession dropped),
    // Core 0 MUST sync workerGeneration_ == 2 & abort old gen-1 session inside that loop!
    raceBridge.stepWorker(racePort, clock.nowMs);
    TEST_ASSERT_GREATER_OR_EQUAL_UINT32(1u, rctx.abortCount);
    const uint32_t abortsAfterFirstStep = rctx.abortCount;

    // Subsequent gen-2 command MUST execute cleanly without a late generation-mismatch abort!
    const WifiCredentials newCreds{"NewGen2AP", "NewPass", 0u};
    TEST_ASSERT_TRUE(rwp.beginConnect(rwp.context, newCreds, 1u));
    raceBridge.stepWorker(racePort, clock.nowMs + 10u);
    TEST_ASSERT_EQUAL_UINT32(1u, rctx.gen2ConnectCount);
    TEST_ASSERT_EQUAL_UINT32(abortsAfterFirstStep, rctx.abortCount);
}

void test_urgent_pause_survives_full_resume_fifo_and_active_phase_gate() {
    FakeClock clock;
    FakeBackend backend;
    auto bp = backend.port();
    NetworkWorkerBridge bridge;
    CloudClient cloud(clock.port(), bridge.blynkPort());
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(CloudError::Ok),
                            static_cast<uint8_t>(cloud.begin(validCloudConfig())));

    NetworkStatusSnapshot net{};
    net.wifiConnected = true;
    SystemLiveStatus live{SystemState::Idle, armedGates()};
    clock.advanceMs(100u);
    (void)cloud.tick(net, live, true);
    bridge.stepWorker(bp, clock.nowMs);
    backend.blynkStatus = BlynkTransportStatus::Connected;
    for (int i = 0; i < 3; ++i) {
        clock.advanceMs(100u);
        bridge.stepWorker(bp, clock.nowMs);
        bridge.drainWorkerStatus(clock.nowMs);
        (void)cloud.tick(net, live, true);
    }
    TEST_ASSERT_TRUE(cloud.status().blynkConnected);

    // Saturate remote FIFO with 8 live resumes, then push V4=0 pause via atomic mailbox
    for (uint32_t i = 1u; i <= kRemoteCmdQueueCapacity; ++i) {
        TEST_ASSERT_TRUE(bridge.pushIncomingRemoteCommand({4u, 1, 0u, i, false}));
    }
    TEST_ASSERT_TRUE(bridge.pushIncomingRemoteCommand({4u, 0, 0u, 100u, false}));

    // Pause takes effect immediately even with allowNetworkIo=false!
    clock.advanceMs(5u);
    (void)cloud.tick(net, live, false);
    TEST_ASSERT_TRUE(cloud.isRemotePaused());

    // Older queued resumes cannot clear newer V4=0 pause
    for (unsigned i = 0u; i < kRemoteCmdQueueCapacity + 2u; ++i) {
        clock.advanceMs(100u);
        (void)cloud.tick(net, live, true);
        bridge.stepWorker(bp, clock.nowMs);
        bridge.drainWorkerStatus(clock.nowMs);
    }
    TEST_ASSERT_TRUE(cloud.isRemotePaused());
}

void test_async_write_disposition_preserves_fifo_head_on_worker_rejection() {
    FakeClock clock;
    FakeBackend backend;
    auto bp = backend.port();
    NetworkWorkerBridge bridge;
    NetworkTimeService net(clock.port(), bridge.wifiPort(), bridge.ntpPort());
    CloudClient cloud(clock.port(), bridge.blynkPort());
    OfflineRecordQueue fifo;
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(NetworkError::Ok),
                            static_cast<uint8_t>(net.begin(validNetConfig())));
    auto cCfg = validCloudConfig();
    cCfg.policy.initialBackoffMs = 100u;
    cCfg.policy.maxBackoffMs = 200u;
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(CloudError::Ok),
                            static_cast<uint8_t>(cloud.begin(cCfg)));
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(QueueError::Ok),
                            static_cast<uint8_t>(fifo.begin({})));

    // Enqueue 1 valid event
    StampedEventRecord st{};
    const MeasurementProvenance prov{1u, CalibrationOrigin::Synthetic};
    CycleOutcome out{};
    out.cycleId = 1u;
    out.uptimeMs = clock.nowMs;
    out.disposition = CycleDisposition::Success;
    out.reason = CycleReason::None;
    out.attemptId = 1u;
    out.measurement = FruitMeasurement{
        1u, {300u, 200u, 100u, 700u, true, clock.nowMs},
        {95.0f, 70.0f, true, clock.nowMs}, true, prov};
    out.labels = ClassificationResult{MaturityCategory::Matang, SizeCategory::Sedang,
                                      TargetBin::None, BusinessGrade::Unknown, true, "NW_V1"};
    out.route = orange_sorter::classification::RoutingDecision{
        TargetBin::W3_Matang, BusinessGrade::Standar, "NW_V1", prov};
    out.guideCommandDeg = 35.0f;
    out.openAccepted = true;
    out.commandedOpen = true;
    out.chamberExit = true;
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(EventLogError::Ok),
                            static_cast<uint8_t>(mapOutcomeToEventRecord(out, st.stage11Event)));
    st.stampedRecord = st.stage11Event.record;
    st.timestamp.source = TimestampSource::UptimeOnly;
    st.timestamp.eventUptimeMs = clock.nowMs;
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(QueueError::Ok),
                            static_cast<uint8_t>(fifo.enqueue(st)));

    NetworkStatusSnapshot netSnap{};
    netSnap.wifiConnected = true;
    SystemLiveStatus live{SystemState::Idle, armedGates()};
    SortingCountersSnapshot cnt{0u, 0u, 1u, 0u};

    // Establish connected Blynk session first (FakeBackend::blynkConnect sets Connecting).
    clock.advanceMs(100u);
    (void)cloud.tick(netSnap, live, true);
    bridge.stepWorker(bp, clock.nowMs);
    backend.blynkStatus = BlynkTransportStatus::Connected;
    for (int i = 0; i < 3; ++i) {
        clock.advanceMs(100u);
        bridge.stepWorker(bp, clock.nowMs);
        bridge.drainWorkerStatus(clock.nowMs);
        (void)cloud.tick(netSnap, live, true);
    }
    TEST_ASSERT_TRUE(cloud.status().blynkConnected);

    // Reject V11 at worker backend -> FIFO head MUST remain occupied & locallySubmittedCount == 0!
    bp.blynkWritePin = [](void* ctx, const BlynkPinWrite& w) {
        auto& self = *static_cast<FakeBackend*>(ctx);
        if (!self.writeShouldSucceed && w.vpin == 11u) {
            return false;
        }
        self.receivedWrites.push_back(w);
        return true;
    };
    backend.writeShouldSucceed = false;

    for (unsigned i = 0u; i < 45u; ++i) {
        (void)fifo.stepCloudReplay(cloud, cnt, live);
        clock.advanceMs(100u);
        (void)cloud.tick(netSnap, live, true);
        bridge.stepWorker(bp, clock.nowMs);
        bridge.drainWorkerStatus(clock.nowMs);
    }
    TEST_ASSERT_EQUAL_UINT16(1u, fifo.status().occupancy);
    TEST_ASSERT_EQUAL_UINT64(0u, fifo.status().locallySubmittedCount);
    TEST_ASSERT_GREATER_OR_EQUAL_UINT64(1u, fifo.status().partialTransmissionCount);

    // Restore backend -> replay completes cleanly!
    backend.writeShouldSucceed = true;
    for (unsigned i = 0u; i < 80u && fifo.status().occupancy > 0u; ++i) {
        (void)fifo.stepCloudReplay(cloud, cnt, live);
        clock.advanceMs(100u);
        (void)cloud.tick(netSnap, live, true);
        if (backend.blynkStatus == BlynkTransportStatus::Connecting) {
            backend.blynkStatus = BlynkTransportStatus::Connected;
        }
        bridge.stepWorker(bp, clock.nowMs);
        bridge.drainWorkerStatus(clock.nowMs);
    }
    TEST_ASSERT_EQUAL_UINT16(0u, fifo.status().occupancy);
    TEST_ASSERT_EQUAL_UINT64(1u, fifo.status().locallySubmittedCount);
    TEST_ASSERT_EQUAL_UINT64(1u, fifo.status().deliveryUnknownCount);
    TEST_ASSERT_EQUAL_UINT64(0u, fifo.status().confirmedDeliveryCount);
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_spsc_fifo_capacity_and_uint32_wraparound);
    RUN_TEST(test_bridge_connects_wifi_ntp_blynk_and_propagates_metrics);
    RUN_TEST(test_queue_saturation_never_blocks_core1_and_remote_pause_preempts_backlog);
    RUN_TEST(test_stale_remote_enable_and_stale_session_writes_rejected);
    RUN_TEST(test_worker_stall_detected_without_halting_core1);
    RUN_TEST(test_real_multithreaded_cross_core_spsc_stress);
    RUN_TEST(test_reconnect_storm_discards_stale_attempt_writes_and_commands);
    RUN_TEST(test_port_poll_before_drain_still_refreshes_heartbeat_no_false_stall);
    RUN_TEST(test_inflight_remote_command_racing_worker_reset_uses_worker_generation);
    RUN_TEST(test_v4_tracker_connect_retained_49day_rollover_seq_wrap_and_placeholder_guard);
    RUN_TEST(test_control_queue_full_reset_syncs_worker_generation_before_new_command);
    RUN_TEST(test_urgent_pause_survives_full_resume_fifo_and_active_phase_gate);
    RUN_TEST(test_async_write_disposition_preserves_fifo_head_on_worker_rejection);
    return UNITY_END();
}
