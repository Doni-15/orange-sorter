#include <array>
#include <atomic>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <limits>
#include <string>
#include <thread>
#include <vector>

#include "application/SortingOutcomePipeline.hpp"
#include "cloud/CloudClient.hpp"
#include "cloud/Esp32NetworkWorker.hpp"
#include "cloud/NetworkTimeService.hpp"
#include "cloud/NetworkWorkerBridge.hpp"
#include "cloud/OfflineRecordQueue.hpp"

using namespace orange_sorter;
using namespace orange_sorter::application;
using namespace orange_sorter::classification;
using namespace orange_sorter::cloud;
using namespace orange_sorter::models;

namespace {

unsigned failures = 0u;
void verify(bool ok, const char* what) {
    std::cout << (ok ? "PASS " : "FAIL ") << what << '\n';
    if (!ok) {
        ++failures;
    }
}

struct FakeClock {
    uint32_t ms = 1000u;
    MonotonicClockPort port() {
        return {this,
                [](void* c) { return static_cast<FakeClock*>(c)->ms; },
                [](void* c) { return static_cast<FakeClock*>(c)->ms * 1000u; }};
    }
};

struct NullSink {
    SerialOutputPort port() {
        return {this,
                [](void*) { return true; },
                [](void*) -> std::size_t { return 256u; },
                [](void*, const uint8_t*, std::size_t n) -> std::size_t { return n; }};
    }
};

struct SimBackend {
    explicit SimBackend(FakeClock* clk) : clock(clk) {}
    FakeClock* clock = nullptr;
    bool wifi = true;
    uint32_t ip = 0xC0A8010Au;
    bool ntpActive = false;
    int64_t ntpEpoch = 0;
    uint32_t ntpCapturedAtMs = 0u;
    uint16_t ntpFractionMs = 0u;
    uint32_t ntpSyncSeq = 0u;
    bool useCapturedNtp = false;
    uint32_t blynkPollDelayMs = 0u;
    bool blynkConnected = false;
    int rejectPin = -1;  // -1 = accept all, >=0 = reject specific vpin
    std::vector<BlynkPinWrite> writes;

    WorkerBackendPort port() {
        return {
            this,
            [](void* c, const char*, const char*, uint8_t) {
                static_cast<SimBackend*>(c)->wifi = true;
                return true;
            },
            [](void* c) { static_cast<SimBackend*>(c)->wifi = false; },
            [](void* c, uint32_t& outIp) {
                auto& s = *static_cast<SimBackend*>(c);
                outIp = s.wifi ? s.ip : 0u;
                return s.wifi ? WifiTransportStatus::Connected : WifiTransportStatus::Disconnected;
            },
            [](void* c, const char*, const char*, int32_t, int32_t) {
                static_cast<SimBackend*>(c)->ntpActive = true;
                return true;
            },
            [](void* c) { static_cast<SimBackend*>(c)->ntpActive = false; },
            [](void* c, int64_t& outEpoch, uint32_t& outSeq) {
                auto& s = *static_cast<SimBackend*>(c);
                if (!s.ntpActive || s.ntpSyncSeq == 0u) {
                    return false;
                }
                outEpoch = s.ntpEpoch;
                outSeq = s.ntpSyncSeq;
                return true;
            },
            [](void* c, const char*, const char*, const char*, uint16_t, bool tls) {
                auto& s = *static_cast<SimBackend*>(c);
                s.blynkConnected = tls;
                return tls;
            },
            [](void* c) { static_cast<SimBackend*>(c)->blynkConnected = false; },
            [](void* c) {
                auto& s = *static_cast<SimBackend*>(c);
                if (s.blynkPollDelayMs != 0u && s.clock != nullptr) {
                    s.clock->ms += s.blynkPollDelayMs;
                    s.blynkPollDelayMs = 0u;
                }
                return s.blynkConnected ? BlynkTransportStatus::Connected
                                        : BlynkTransportStatus::Disconnected;
            },
            [](void* c, const BlynkPinWrite& w) {
                auto& s = *static_cast<SimBackend*>(c);
                if (s.rejectPin >= 0 && static_cast<int>(w.vpin) == s.rejectPin) {
                    return false;
                }
                s.writes.push_back(w);
                return true;
            },
            nullptr,
            [](void* c, NtpEpochSample& outSample, uint32_t& outSeq) {
                auto& s = *static_cast<SimBackend*>(c);
                if (!s.ntpActive || s.ntpSyncSeq == 0u) {
                    return false;
                }
                outSample.utcEpochSec = s.ntpEpoch;
                outSample.capturedAtMs = s.useCapturedNtp ? s.ntpCapturedAtMs
                                                          : (s.clock ? s.clock->ms : 0u);
                outSample.millisecondsInSecond = s.useCapturedNtp ? s.ntpFractionMs : 0u;
                outSeq = s.ntpSyncSeq;
                return true;
            },
        };
    }
};

CycleOutcome makeSuccessOutcome(uint32_t id, uint32_t uptimeMs) {
    CycleOutcome out{};
    out.cycleId = id;
    out.uptimeMs = uptimeMs;
    out.disposition = CycleDisposition::Success;
    out.reason = CycleReason::None;
    out.attemptId = id;
    const MeasurementProvenance prov{42u, CalibrationOrigin::Synthetic};
    out.measurement = FruitMeasurement{
        id, {400u, 220u, 110u, 800u, true, uptimeMs - 2u},
        {98.0f, 70.0f, true, uptimeMs - 1u}, true, prov};
    out.labels = ClassificationResult{MaturityCategory::Matang, SizeCategory::Sedang,
                                      TargetBin::None, BusinessGrade::Unknown, true, "D_QA_V1"};
    out.route = RoutingDecision{TargetBin::W3_Matang, BusinessGrade::Standar, "D_QA_V1", prov};
    out.guideCommandDeg = 35.0f;
    out.openAccepted = true;
    out.commandedOpen = true;
    out.chamberExit = true;
    return out;
}

SystemLiveStatus armedIdle() {
    SystemLiveStatus live{};
    live.sorterState = SystemState::Idle;
    live.safetyGates.productionArmed = true;
    live.safetyGates.timingGateClosed = true;
    live.safetyGates.calibrationReady = true;
    live.safetyGates.modelReady = true;
    live.safetyGates.rehomeAuthorized = true;
    live.safetyGates.gatePathClear = true;
    live.safetyGates.downstreamClear = true;
    return live;
}

void testN03PriorityPause() {
    FakeClock clock;
    NetworkWorkerBridge bridge;
    SimBackend backend{&clock};
    auto bp = backend.port();
    CloudClient cloud{clock.port(), bridge.blynkPort()};
    CloudClientConfig cfg{};
    cfg.credentials = {"TMPL_DQA", "DQA", "dqa_valid_token_00000001"};
    verify(cloud.begin(cfg) == CloudError::Ok, "N-03 cloud init");

    NetworkStatusSnapshot net{};
    net.wifiConnected = true;
    const auto live = armedIdle();
    for (int i = 0; i < 3; ++i) {
        clock.ms += 100u;
        (void)cloud.tick(net, live, true);
        bridge.stepWorker(bp, clock.ms);
        bridge.drainWorkerStatus(clock.ms);
    }
    verify(cloud.status().blynkConnected, "N-03 connected");

    BlynkIncomingV4Tracker tracker{};
    tracker.onConnectStart(0u);
    tracker.onConnectedCallback(0u);
    tracker.onConnectFinished(true, 0u);

    // 1. Fill remote command ring completely with 8 live resumes, then push V4=0 pause.
    for (unsigned i = 0; i < kRemoteCmdQueueCapacity; ++i) {
        verify(bridge.pushIncomingRemoteCommand(tracker.makeCommand(1, 2000u + i, 1500u)),
               "N-03 saturate remote FIFO with resume");
    }
    const bool pauseAdmitted = bridge.pushIncomingRemoteCommand(tracker.makeCommand(0, 2200u, 1500u));
    verify(pauseAdmitted, "N-03 V4=0 pause admitted even when resume FIFO is full");

    // 2. Apply pause IMMEDIATELY during allowNetworkIo==false (active sorting phase) with zero delay!
    clock.ms += 5u;
    (void)cloud.tick(net, live, false);
    verify(cloud.isRemotePaused(), "N-03 pause takes effect immediately during allowNetworkIo=false");

    // 3. Drain all 8 older queued resumes -> NONE may override the newer pause!
    for (unsigned i = 0; i < kRemoteCmdQueueCapacity + 3u; ++i) {
        clock.ms += 100u;
        (void)cloud.tick(net, live, true);
        bridge.stepWorker(bp, clock.ms);
        bridge.drainWorkerStatus(clock.ms);
    }
    verify(cloud.isRemotePaused(), "N-03 older queued resumes cannot override newer V4=0 pause");
    const auto perm = cloud.computeSorterPermission(live.safetyGates);
    verify(!perm.enabled && perm.stop && !perm.hardwareFault,
           "N-03 pause halts via stop without triggering hardwareFault safety bypass");

    // 4. Stale pause from previous generation after reset is rejected!
    verify(bridge.requestWorkerReset(), "N-03 generation reset");
    bridge.stepWorker(bp, clock.ms);
    bridge.drainWorkerStatus(clock.ms);
    BlynkIncomingCommand stalePause{4u, 0, 999u, 999u, false};
    verify(!bridge.blynkPort().pollUrgentPause(
               bridge.blynkPort().context, cloud.status().currentAttemptId,
               cloud.status().activeSessionId, stalePause),
           "N-03 stale generation pause discarded");
}

void testN05NoCredentialsOfflineIntake() {
    FakeClock clock;
    NetworkWorkerBridge bridge;
    NetworkTimeService net{clock.port(), bridge.wifiPort(), bridge.ntpPort()};
    CloudClient cloud{clock.port(), bridge.blynkPort()};
    OfflineRecordQueue fifo;
    NullSink sink;
    SortingOutcomePipeline pipe{sink.port(), {EventLogFormat::CsvRow, 256u, false}};

    // Unconfigured WiFi + unconfigured Cloud
    verify(net.begin({}) == NetworkError::InvalidConfig, "N-05 empty WiFi config fails closed");
    verify(cloud.begin({}) == CloudError::InvalidConfig, "N-05 empty Cloud config fails closed");
    OfflineQueueConfig qCfg{};
    qCfg.capacity = 3u;
    verify(fifo.begin(qCfg) == QueueError::Ok, "N-05 queue init");

    const auto live = armedIdle();
    for (uint32_t cid = 1u; cid <= 4u; ++cid) {
        clock.ms += 20u;
        verify(pipe.ingest(makeSuccessOutcome(cid, clock.ms)).logAccepted, "N-05 local outcome logged");
        const auto step = fifo.stepSync(pipe, net, cloud, live);
        verify(step.error == QueueError::Ok || step.error == QueueError::CloudNotConfigured,
               "N-05 stepSync admits locally without InvalidRecord");
    }
    const auto st = fifo.status();
    verify(st.occupancy == 3u && st.totalObservedCount == 4u &&
           st.totalAdmittedCount == 3u && st.droppedOverflowCount == 1u,
           "N-05 3 admitted + 1 RejectNewest overflow with exact conservation without credentials");
    StampedEventRecord oldest{};
    verify(fifo.peekOldest(oldest) && oldest.timestamp.source == TimestampSource::UptimeOnly &&
           oldest.stampedRecord.timestampIso[0] == '\0',
           "N-05 offline queued record uses honest UptimeOnly with empty ISO");
}

void testN06NtpCaptureLagRolloverAndStale() {
    FakeClock clock;
    clock.ms = 1000u;
    NetworkWorkerBridge bridge;
    SimBackend backend{&clock};
    auto bp = backend.port();
    NetworkTimeService net{clock.port(), bridge.wifiPort(), bridge.ntpPort()};

    NetworkTimeConfig cfg{};
    cfg.credentials.ssid = "AuditNet";
    cfg.ntp.syncTimeoutMs = 10'000u;
    verify(net.begin(cfg) == NetworkError::Ok, "N-06 net init");

    // Bring WiFi online and start NTP request at t=1000 ms
    (void)net.tick(true);
    bridge.stepWorker(bp, clock.ms);
    bridge.drainWorkerStatus(clock.ms);
    (void)net.tick(true);
    (void)net.tick(true);
    bridge.stepWorker(bp, clock.ms);
    bridge.drainWorkerStatus(clock.ms);

    // Capture epoch=2024-02-29T00:00:00.500Z at t=1000 ms, then inject 4,000 ms worker stall!
    backend.ntpEpoch = 1709164800LL;
    backend.ntpSyncSeq = 1u;
    backend.useCapturedNtp = true;
    backend.ntpCapturedAtMs = 1000u;
    backend.ntpFractionMs = 500u;
    backend.blynkPollDelayMs = 4000u;
    bridge.stepWorker(bp, clock.ms);
    bridge.drainWorkerStatus(clock.ms);
    verify(clock.ms == 5000u, "N-06 simulated 4000 ms worker stall elapsed");
    verify(net.tick(true).timeSyncedThisTick, "N-06 lagged NTP sample accepted with capture timestamp");

    ResolvedTimestamp ts{};
    verify(net.resolveEventTimestamp(5000u, ts) == NetworkError::Ok &&
           ts.utcEpochSec == 1709164804LL &&
           std::strcmp(ts.utcIso8601, "2024-02-29T00:00:04Z") == 0,
           "N-06 4000 ms transport lag compensated exactly (00:00:04Z, not 00:00:00Z)");
    // Sub-second 500 ms fraction carries cleanly across +500 ms -> 00:00:05Z!
    clock.ms = 5500u;
    verify(net.resolveEventTimestamp(5500u, ts) == NetworkError::Ok &&
           ts.utcEpochSec == 1709164805LL &&
           std::strcmp(ts.utcIso8601, "2024-02-29T00:00:05Z") == 0,
           "N-06 sub-second millisecondsInSecond fraction advances cleanly");

    // Pre-sync event at t=500 ms MUST stay UptimeOnly (no backfill)!
    verify(net.resolveEventTimestamp(500u, ts) == NetworkError::Ok &&
           ts.source == TimestampSource::UptimeOnly,
           "N-06 pre-sync event never backfilled");
}

void testN07PerSubmissionDispositionAndFifoPreservation() {
    FakeClock clock;
    NetworkWorkerBridge bridge;
    SimBackend backend{&clock};
    auto bp = backend.port();
    NetworkTimeService net{clock.port(), bridge.wifiPort(), bridge.ntpPort()};
    CloudClient cloud{clock.port(), bridge.blynkPort()};
    OfflineRecordQueue fifo;
    NullSink sink;
    SortingOutcomePipeline pipe{sink.port(), {EventLogFormat::CsvRow, 256u, false}};

    NetworkTimeConfig nCfg{};
    nCfg.credentials.ssid = "AuditNet";
    CloudClientConfig cCfg{};
    cCfg.credentials = {"TMPL_DQA", "DQA", "dqa_valid_token_00000001"};
    cCfg.policy.initialBackoffMs = 100u;
    cCfg.policy.maxBackoffMs = 400u;
    verify(net.begin(nCfg) == NetworkError::Ok, "N-07 net init");
    verify(cloud.begin(cCfg) == CloudError::Ok, "N-07 cloud init");
    verify(fifo.begin({}) == QueueError::Ok, "N-07 fifo init");

    NetworkStatusSnapshot netSnap{};
    netSnap.wifiConnected = true;
    const auto live = armedIdle();

    // 1. Reject V11 (terminal log pin, last in event batch!)
    backend.rejectPin = 11;
    clock.ms += 25u;
    verify(pipe.ingest(makeSuccessOutcome(1u, clock.ms)).logAccepted, "N-07 ingest cycle 1");

    for (unsigned i = 0; i < 60u; ++i) {
        (void)fifo.stepSync(pipe, net, cloud, live);
        clock.ms += 100u;
        (void)cloud.tick(netSnap, live, true);
        bridge.stepWorker(bp, clock.ms);
        bridge.drainWorkerStatus(clock.ms);
    }
    const auto qFail = fifo.status();
    const auto dFail = bridge.diagnostics();
    std::cout << "OBS N-07 V11 rejected: workerFailed=" << dFail.workerWritesFailed
              << " occupancy=" << qFail.occupancy
              << " locallySubmitted=" << qFail.locallySubmittedCount
              << " partialTransmissions=" << qFail.partialTransmissionCount << '\n';
    verify(dFail.workerWritesFailed >= 1u && qFail.occupancy == 1u &&
           qFail.locallySubmittedCount == 0u && qFail.partialTransmissionCount >= 1u,
           "N-07 V11 worker rejection retains FIFO head and accounts partial transmission");

    // 2. Allow V11 again -> reconnect & complete replay cleanly without losing event 1!
    backend.rejectPin = -1;
    for (unsigned i = 0; i < 80u && fifo.status().occupancy > 0u; ++i) {
        (void)fifo.stepSync(pipe, net, cloud, live);
        clock.ms += 100u;
        (void)cloud.tick(netSnap, live, true);
        bridge.stepWorker(bp, clock.ms);
        bridge.drainWorkerStatus(clock.ms);
    }
    const auto qOk = fifo.status();
    verify(qOk.occupancy == 0u && qOk.locallySubmittedCount == 1u &&
           qOk.deliveryUnknownCount == 1u && qOk.confirmedDeliveryCount == 0u,
           "N-07 recovery completes V11 locally while keeping cloud delivery explicitly unknown");

    // 3. Session reset while write in-flight preserves FIFO head & marks ambiguous submission!
    backend.rejectPin = 0;  // Fail pin V0 on cycle 2 -> partial failure, then resetSession()
    clock.ms += 50u;
    verify(pipe.ingest(makeSuccessOutcome(2u, clock.ms)).logAccepted, "N-07 ingest cycle 2");
    for (unsigned i = 0; i < 15u; ++i) {
        (void)fifo.stepSync(pipe, net, cloud, live);
        clock.ms += 100u;
        (void)cloud.tick(netSnap, live, true);
        bridge.stepWorker(bp, clock.ms);
        bridge.drainWorkerStatus(clock.ms);
    }
    verify(fifo.status().occupancy == 1u && fifo.status().hasInFlight, "N-07 cycle 2 in-flight on V0 rejection");
    cloud.resetSession();
    (void)fifo.stepSync(pipe, net, cloud, live);
    const auto qReset = fifo.status();
    verify(qReset.occupancy == 1u && qReset.requeuedAfterLossCount >= 1u,
           "N-07 resetSession preserves FIFO head and records requeue");
}

void testThreadedAsyncWriteAndUrgentPauseTsan() {
    NetworkWorkerBridge bridge;
    SimBackend backend{nullptr};
    backend.blynkConnected = true;
    auto bp = backend.port();
    auto blynk = bridge.blynkPort();

    std::atomic<bool> stop{false};
    std::thread worker([&] {
        uint32_t now = 100u;
        uint32_t seq = 1u;
        while (!stop.load(std::memory_order_acquire)) {
            bridge.stepWorker(bp, ++now);
            if ((now % 17u) == 0u) {
                (void)bridge.pushIncomingRemoteCommand({4u, 0, 0u, seq++, false});
            }
            std::this_thread::yield();
        }
    });

    uint32_t cMs = 100u;
    uint32_t completed = 0u;
    for (uint32_t i = 1u; i <= 500u; ++i) {
        while (!blynk.beginConnect(blynk.context, {"TMPL_T", "T", "token_tsan_test_00001"}, {}, i)) {
            std::this_thread::yield();
        }
        uint32_t att = 0u;
        while (blynk.pollStatus(blynk.context, i, att) != BlynkTransportStatus::Connected || att != i) {
            bridge.drainWorkerStatus(++cMs);
            std::this_thread::yield();
        }
        BlynkPinWrite w{};
        w.vpin = 3u;
        w.intValue = static_cast<int32_t>(i);
        bool confirmed = true;
        while (!blynk.writePinAsync(blynk.context, 10u + i, i, w, confirmed)) {
            std::this_thread::yield();
        }
        TransportWriteOutcome out = TransportWriteOutcome::Pending;
        while (out == TransportWriteOutcome::Pending) {
            out = blynk.pollWriteOutcome(blynk.context, 10u + i, i);
            BlynkIncomingCommand pauseCmd{};
            (void)blynk.pollUrgentPause(blynk.context, i, 10u + i, pauseCmd);
            std::this_thread::yield();
        }
        if (out == TransportWriteOutcome::SubmittedLocally) {
            ++completed;
        }
        if ((i % 25u) == 0u) {
            (void)bridge.requestWorkerReset();
        }
    }
    stop.store(true, std::memory_order_release);
    worker.join();
    verify(completed > 0u, "N-03/N-07 threaded async write + urgent pause + reset completed cleanly under TSan");
}

}  // namespace

int main() {
    testN03PriorityPause();
    testN05NoCredentialsOfflineIntake();
    testN06NtpCaptureLagRolloverAndStale();
    testN07PerSubmissionDispositionAndFifoPreservation();
    testThreadedAsyncWriteAndUrgentPauseTsan();
    std::cout << "FAILURES=" << failures << '\n';
    return failures == 0u ? 0 : 1;
}
