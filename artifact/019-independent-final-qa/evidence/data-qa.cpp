#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <limits>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include "application/SortingOutcomePipeline.hpp"
#include "cloud/Esp32NetworkWorker.hpp"
#include "cloud/NetworkWorkerBridge.hpp"
#include "cloud/OfflineRecordQueue.hpp"

using namespace orange_sorter;
using namespace orange_sorter::application;
using namespace orange_sorter::cloud;
using namespace orange_sorter::models;

namespace {
constexpr const char* modelVersion = "audit,\"scope\" case";

void require(bool ok, const char* label) {
    if (!ok) {
        std::cerr << "FAIL " << label << '\n';
        std::exit(2);
    }
}

struct Clock {
    uint32_t ms = 0;
    MonotonicClockPort port() {
        return {this,
                [](void* ctx) { return static_cast<Clock*>(ctx)->ms; },
                [](void* ctx) { return static_cast<Clock*>(ctx)->ms * 1000u; }};
    }
};

struct Sink {
    std::string data;
    unsigned reads = 0;
    SerialOutputPort port() {
        return {this,
                [](void*) { return true; },
                [](void* ctx) -> std::size_t {
                    return (++static_cast<Sink*>(ctx)->reads % 5u == 0u) ? 0u : 11u;
                },
                [](void* ctx, const uint8_t* ptr, std::size_t n) -> std::size_t {
                    auto& sink = *static_cast<Sink*>(ctx);
                    n = n > 3u ? 3u : n;
                    sink.data.append(reinterpret_cast<const char*>(ptr), n);
                    return n;
                }};
    }
};

struct Backend {
    explicit Backend(Clock* fakeClock) : clock(fakeClock) {}
    Clock* clock = nullptr;
    uint32_t ip = 0xc0a80102u;
    uint32_t syncSeq = 0;
    int64_t epoch = 0;
    bool ap = false;
    bool wifi = false;
    bool sn = false;
    bool blynk = false;
    bool blynkReachable = true;
    bool expectTls = true;
    uint32_t afterEpochMs = 0;
    bool rejectTerminal = false;
    unsigned ntpStartCount = 0;
    const char* primaryPointer = nullptr;
    std::string nameAtStart;
    std::string nameAtPoll;
    bool compareBorrowedName = false;
    std::vector<std::pair<uint32_t, BlynkPinWrite>> writes;
    WorkerBackendPort port() {
        return {
            this,
            [](void* ctx, const char*, const char*, uint8_t) {
                auto& self = *static_cast<Backend*>(ctx);
                self.wifi = self.ap;
                return self.wifi;
            },
            [](void* ctx) { static_cast<Backend*>(ctx)->wifi = false; },
            [](void* ctx, uint32_t& ipOut) {
                const auto& self = *static_cast<Backend*>(ctx);
                ipOut = self.wifi ? self.ip : 0u;
                return self.wifi ? WifiTransportStatus::Connected : WifiTransportStatus::Disconnected;
            },
            [](void* ctx, const char* prim, const char*, int32_t, int32_t) {
                auto& self = *static_cast<Backend*>(ctx);
                ++self.ntpStartCount;
                self.sn = true;
                if (self.compareBorrowedName) {
                    self.primaryPointer = prim;
                    self.nameAtStart = prim;
                }
                return true;
            },
            [](void* ctx) { static_cast<Backend*>(ctx)->sn = false; },
            [](void* ctx, int64_t& outEpoch, uint32_t& outSeq) {
                auto& self = *static_cast<Backend*>(ctx);
                if (self.compareBorrowedName && self.primaryPointer != nullptr) {
                    // Captured during the same stepWorker call, while the reused ctrl object lives.
                    self.nameAtPoll = self.primaryPointer;
                    self.primaryPointer = nullptr;
                }
                outEpoch = self.epoch;
                outSeq = self.syncSeq;
                return self.sn && self.syncSeq != 0u;
            },
            [](void* ctx, const char*, const char*, const char*, uint16_t, bool tls) {
                auto& self = *static_cast<Backend*>(ctx);
                self.blynk = (tls || !self.expectTls) && self.blynkReachable;
                return self.blynk;
            },
            [](void* ctx) { static_cast<Backend*>(ctx)->blynk = false; },
            [](void* ctx) {
                auto& self = *static_cast<Backend*>(ctx);
                if (self.afterEpochMs != 0u) {
                    self.clock->ms += self.afterEpochMs;
                    self.afterEpochMs = 0u;
                }
                return self.blynk ? BlynkTransportStatus::Connected : BlynkTransportStatus::Disconnected;
            },
            [](void* ctx, const BlynkPinWrite& pin) {
                auto& self = *static_cast<Backend*>(ctx);
                if (self.rejectTerminal && pin.vpin == 11u) {
                    return false;
                }
                self.writes.emplace_back(self.clock == nullptr ? 0u : self.clock->ms, pin);
                return true;
            },
            nullptr
        };
    }
};

struct Stack {
    Clock clock;
    NetworkWorkerBridge bridge;
    Backend backend{&clock};
    WorkerBackendPort port = backend.port();
    NetworkTimeService net{clock.port(), bridge.wifiPort(), bridge.ntpPort()};
    CloudClient cloud{clock.port(), bridge.blynkPort()};
    OfflineRecordQueue fifo;
    NetworkStatusSnapshot simulatedNetwork;

    void init(bool configureWifi = true) {
        NetworkTimeConfig n;
        if (configureWifi) {
            n.credentials.ssid = "audit-ssid";
            n.credentials.password = "";
        }
        const auto netResult = net.begin(n);
        require(netResult == (configureWifi ? NetworkError::Ok : NetworkError::InvalidConfig), "network config result");
        CloudClientConfig c;
        c.credentials = {"TMPL_audit_id", "Audit fixture", "audit_fixture_token_no_live_target"};
        c.policy.initialBackoffMs = 100;
        c.policy.maxBackoffMs = 1600;
        require(cloud.begin(c) == CloudError::Ok, "loopback cloud init");
        require(fifo.begin({}) == QueueError::Ok, "queue init");
        simulatedNetwork.wifiConnected = true;
    }

    void stepWorker() {
        bridge.stepWorker(port, clock.ms);
        bridge.drainWorkerStatus(clock.ms);
    }

    void tickCloud(const SystemLiveStatus& live, bool allow = true, uint32_t delay = 100) {
        clock.ms += delay;
        const auto res = cloud.tick(simulatedNetwork, live, allow);
        require(res.writesSubmittedThisTick <= 1u, "at most one Core-1 submission per tick");
        stepWorker();
    }
};

CycleOutcome makeOutcome(uint32_t id, uint32_t uptime, unsigned sample) {
    CycleOutcome out{};
    out.cycleId = id;
    out.uptimeMs = uptime;
    if (sample % 5u == 0u) {
        out.disposition = sample % 10u == 0u ? CycleDisposition::Rejected : CycleDisposition::Fault;
        out.reason = CycleReason::Sensor;
        return out;
    }

    const auto maturity = static_cast<MaturityCategory>(sample % 3u);
    const auto bin = static_cast<TargetBin>(sample % 3u);
    const auto size = static_cast<SizeCategory>((sample / 3u) % 3u);
    constexpr std::array<float, 3> sizeMm{55.5f, 67.5f, 84.5f};
    constexpr std::array<float, 3> angleDeg{-35.0f, 0.0f, 35.0f};
    constexpr std::array<BusinessGrade, 3> ripeGrade{
        BusinessGrade::Ekonomis, BusinessGrade::Standar, BusinessGrade::Premium};
    const auto grade = maturity == MaturityCategory::Matang
        ? ripeGrade[static_cast<unsigned>(size)] : BusinessGrade::NotApplicable;

    out.attemptId = id;
    FruitMeasurement m{};
    m.sequenceId = id;
    m.color = {static_cast<uint16_t>(1000u + sample), 116u, 321u, 1000u, true, uptime - 2u};
    m.size = {99.0f, sizeMm[static_cast<unsigned>(size)], true, uptime - 1u};
    m.complete = true;
    m.provenance = {42u, CalibrationOrigin::Synthetic};
    out.measurement = m;
    out.labels = ClassificationResult{maturity, size, TargetBin::None, BusinessGrade::Unknown, true, modelVersion};
    classification::RoutingDecision route{};
    route.targetBin = bin;
    route.businessGrade = grade;
    route.modelVersion = modelVersion;
    route.provenance = m.provenance;
    out.route = route;
    out.guideCommandDeg = angleDeg[static_cast<unsigned>(maturity)];
    out.openAccepted = true;
    out.commandedOpen = true;
    out.chamberExit = true;
    out.disposition = sample % 4u == 0u ? CycleDisposition::Fault : CycleDisposition::Success;
    out.reason = out.disposition == CycleDisposition::Fault ? CycleReason::Actuator : CycleReason::None;
    return out;
}

void flush(SortingOutcomePipeline& pipeline) {
    for (unsigned ticks = 0; pipeline.hasPendingLog() && ticks < 300; ++ticks) {
        (void)pipeline.pumpLogger();
    }
    require(!pipeline.hasPendingLog(), "short writes eventually finish");
}

SystemLiveStatus clearIdle() {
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

uint32_t advanceId(uint32_t id) {
    return id == std::numeric_limits<uint32_t>::max() ? 1u : id + 1u;
}

void ledger() {
    Stack test;
    test.clock.ms = 0xffffff00u;
    test.init();
    test.simulatedNetwork.wifiConnected = false;
    const auto live = clearIdle();
    Sink sink;
    SortingOutcomePipeline pipeline{sink.port(), {EventLogFormat::CsvRow, 7u, false}};
    uint32_t id = 0xfffffff5u;
    std::array<unsigned, 4> buckets{};
    unsigned faultAfterExit = 0;
    std::vector<uint32_t> admitted;
    unsigned admittedSecond = 0;

    auto push = [&](unsigned sample) {
        test.clock.ms += 9u;
        (void)test.net.tick(false);
        const auto outcome = makeOutcome(id, test.clock.ms, sample);
        const auto accepted = pipeline.ingest(outcome);
        require(accepted.logAccepted && accepted.counterUpdate.counted, "every valid outcome counted and queued to Serial");
        require(!accepted.counterUpdate.physicalArrivalConfirmed, "logical exit never claims landing");
        if (sample % 5u == 0u) {
            ++buckets[3];
        } else {
            ++buckets[sample % 3u];
            if (sample % 4u == 0u) {
                ++faultAfterExit;
            }
        }
        const auto synced = test.fifo.stepSync(pipeline, test.net, test.cloud, live);
        if (synced.observedNewEvent) {
            admitted.push_back(id);
        }
        flush(pipeline);
        require(pipeline.ingest(outcome).counterError == CounterError::DuplicateCycle, "duplicate not counted or logged");
        (void)test.fifo.stepSync(pipeline, test.net, test.cloud, live);
        id = advanceId(id);
    };
    for (unsigned sample = 1; sample <= 80; ++sample) {
        push(sample);
    }
    auto q = test.fifo.status();
    require(q.occupancy == 64u && q.droppedOverflowCount == 16u && q.totalObservedCount == 80u,
            "capacity 64, reject newest 16, count every outcome");
    for (unsigned offset = 0; offset < 64; ++offset) {
        StampedEventRecord stamp{};
        require(test.fifo.peekAt(offset, stamp), "peek admitted FIFO slot");
        require(stamp.stage11Event.record.sequenceId == admitted[offset] &&
                stamp.timestamp.source == TimestampSource::UptimeOnly && stamp.stampedRecord.timestampIso[0] == 0,
                "pre-sync time and order retained");
    }
    const auto snapshot = pipeline.countersSnapshot();
    require(snapshot.mentahCount == buckets[0] && snapshot.setengahMatangCount == buckets[1] &&
            snapshot.matangCount == buckets[2] && snapshot.invalidCount == buckets[3],
            "independent counter tally");
    require(pipeline.counterDiagnostics().faultAfterExitCycles == faultAfterExit, "fault-after-exit tally");

    test.simulatedNetwork.wifiConnected = true;
    for (unsigned i = 0; i < 4000 && test.fifo.status().occupancy != 0u; ++i) {
        if (i == 55u || i == 132u) {
            test.simulatedNetwork.wifiConnected = false;
        }
        if (i == 60u || i == 145u) {
            test.simulatedNetwork.wifiConnected = true;
        }
        (void)test.fifo.stepSync(pipeline, test.net, test.cloud, live);
        test.tickCloud(live);
    }
    require(test.fifo.status().occupancy == 0u, "FIFO drained across disconnect windows");
    q = test.fifo.status();
    require(q.locallySubmittedCount == 64u && q.deliveryUnknownCount == 64u && q.confirmedDeliveryCount == 0u,
            "completed local submissions remain cloud-unknown");

    test.simulatedNetwork.wifiConnected = false;
    test.tickCloud(live);
    for (unsigned sample = 81; sample <= 89; ++sample) {
        push(sample);
        ++admittedSecond;
    }
    test.simulatedNetwork.wifiConnected = true;
    for (unsigned i = 0; i < 800 && test.fifo.status().occupancy != 0u; ++i) {
        (void)test.fifo.stepSync(pipeline, test.net, test.cloud, live);
        test.tickCloud(live);
    }
    q = test.fifo.status();
    require(q.occupancy == 0u && q.locallySubmittedCount == 64u + admittedSecond &&
            q.deliveryUnknownCount == q.locallySubmittedCount && q.totalAdmittedCount == admitted.size(),
            "reuse ring slots and preserve conservation");
    std::vector<uint32_t> actualReplay;
    const auto latest = pipeline.countersSnapshot();
    std::array<bool, 15> seen{};
    std::array<int32_t, 15> lastInt{};
    for (std::size_t i = 0; i < test.backend.writes.size(); ++i) {
        const auto& [at, pin] = test.backend.writes[i];
        if (i > 0u) {
            require(at - test.backend.writes[i - 1].first >= 100u, "100 ms spacing at isolated backend");
        }
        require(pin.vpin <= 14u && pin.vpin != 4u, "V0-V14 mapping V4 incoming only");
        seen[pin.vpin] = true;
        lastInt[pin.vpin] = pin.intValue;
        if (pin.vpin == 11u) {
            require(pin.stringValue[0] == '#', "V11 terminal cycle prefix");
            const std::string payload(pin.stringValue);
            const auto cycle = static_cast<uint32_t>(std::stoul(payload.substr(1, payload.find(' ') - 1)));
            require(payload.find(" UP:") != std::string::npos, "no NTP backfill after reconnect");
            actualReplay.push_back(cycle);
        }
    }
    for (unsigned pin = 0; pin <= 14u; ++pin) {
        require(seen[pin] == (pin != 4u), "all fourteen outbound streams exercised");
    }
    require(actualReplay == admitted, "V11 order and exact IDs from independent admission vector");
    require(lastInt[8] == static_cast<int32_t>(latest.mentahCount) &&
            lastInt[9] == static_cast<int32_t>(latest.setengahMatangCount) &&
            lastInt[3] == static_cast<int32_t>(latest.matangCount), "replay ends with latest counters");
    require(pipeline.logger().emittedCount() == 89u, "89 complete CSV emissions");
    std::cout << "LEDGER PASS: 89 outcomes; 73 V11 FIFO submissions, 16 counted overflow drops; "
                 "all 14 outbound pins; short writes; fault-after-exit=" << faultAfterExit << '\n';
    std::cout << "CSV_BEGIN\n" << sink.data << "CSV_END\n";
}

void bridgeBoundary() {
    Stack test;
    test.init();
    const auto live = clearIdle();
    test.tickCloud(live);
    test.tickCloud(live);
    require(test.cloud.status().blynkConnected, "Blynk connected fixture");
    auto b = test.bridge.blynkPort();
    BlynkPinWrite pin{};
    pin.vpin = 3;
    bool confirmed = true;
    for (unsigned i = 0; i < kTelemetryQueueCapacity; ++i) {
        require(b.writePin(b.context, 1u, pin, confirmed) && !confirmed, "bounded telemetry admitted");
    }
    require(!b.writePin(b.context, 1u, pin, confirmed), "full telemetry ring rejects");
    auto wifi = test.bridge.wifiPort();
    for (unsigned i = 0; i < kControlQueueCapacity; ++i) {
        wifi.abortAttempt(wifi.context, 0);
    }
    require(!test.bridge.requestWorkerReset(), "full control ring loses explicit reset message");
    require(test.bridge.currentGeneration() == 2u, "out-of-band generation updated");
    BlynkIncomingCommand stale{4u, 0, 0u, 9u, false};
    require(test.bridge.pushIncomingRemoteCommand(stale), "old callback accepted into ring");
    test.stepWorker();
    BlynkIncomingCommand received{};
    require(!b.pollCommand(b.context, 1u, received), "stale remote ignored after generation reset");
    const auto d = test.bridge.diagnostics();
    require(d.staleWriteDiscardCount == kTelemetryQueueCapacity && d.telemetryDropFullCount == 1u &&
            d.staleRemoteCmdDiscardCount == 1u, "stale telemetry/remote accounting");
    require(!test.bridge.isWorkerStalled(209u, 10u) && test.bridge.isWorkerStalled(210u, 10u),
            "elapsed heartbeat stalled boundary");
    std::cout << "BRIDGE PASS: telemetry full, forced control-full reset, stale V4, stale writes, heartbeat age\n";
}

void wifiBoundaries() {
    Stack test;
    test.init();
    test.backend.ap = true;
    test.backend.ip = 0u;
    (void)test.net.tick(true);
    test.stepWorker();
    (void)test.net.tick(true);
    require(!test.net.status().wifiConnected && test.net.status().wifiState == WifiState::Connecting,
            "DHCP address required even with transport Connected");
    test.backend.ip = 0xc0a80102u;
    ++test.clock.ms;
    test.stepWorker();
    (void)test.net.tick(true);
    require(test.net.status().wifiConnected && test.net.status().ipv4 == 0xc0a80102u,
            "valid DHCP address accepted");
    ++test.clock.ms;
    (void)test.net.tick(true);
    test.stepWorker();
    ResolvedTimestamp pre{};
    require(test.net.resolveEventTimestamp(1u, pre) == NetworkError::Ok &&
            pre.source == TimestampSource::UptimeOnly, "offline time is uptime only");
    test.clock.ms = 1000u;
    test.backend.epoch = 1709164800LL;
    test.backend.syncSeq = 1u;
    test.stepWorker();
    require(test.net.tick(true).timeSyncedThisTick, "valid first NTP sync");
    ResolvedTimestamp first{};
    require(test.net.resolveEventTimestamp(1000u, first) == NetworkError::Ok &&
            std::string(first.utcIso8601) == "2024-02-29T00:00:00Z" &&
            std::string(first.localIso) == "2024-02-29 07:00:00" &&
            first.source == TimestampSource::WallClockUtcSynced, "leap day UTC/WIB golden vector");
    test.stepWorker();
    test.backend.wifi = false;
    test.clock.ms = 7999u;
    test.stepWorker();
    (void)test.net.tick(true);
    ResolvedTimestamp hold{};
    require(test.net.resolveEventTimestamp(7999u, hold) == NetworkError::Ok &&
            std::string(hold.localIso) == "2024-02-29 07:00:06" &&
            hold.source == TimestampSource::WallClockHoldover, "WiFi-loss holdover from monotonic");
    require(test.net.resolveEventTimestamp(1u, pre) == NetworkError::Ok &&
            pre.source == TimestampSource::UptimeOnly, "pre-sync event not backfilled");
    std::cout << "TIME PASS: DHCP no-IP guard, leap day UTC/WIB, Wi-Fi-loss holdover, anti-backfill\n";
}

unsigned adversarial() {
    const auto live = clearIdle();
    unsigned detected = 0;
    {
        Stack test;
        test.init();
        test.backend.compareBorrowedName = true;
        auto n = test.bridge.ntpPort();
        auto b = test.bridge.blynkPort();
        const NtpConfig config;
        const TimezoneConfig timezone;
        require(n.startSync(n.context, config, timezone, 1u), "queue NTP request");
        require(b.beginConnect(b.context, {"TMPL_audit", "Audit", "synthetic_token_fixture"}, {}, 1u),
                "queue another control request in the same worker pass");
        test.stepWorker();
        require(test.backend.nameAtStart == config.primaryServer, "correct name at SNTP start");
        const bool overwritten = test.backend.nameAtStart != test.backend.nameAtPoll;
        detected += overwritten;
        std::cout << "N-02 SNTP retained buffer overwritten before stepWorker returns=" << overwritten << '\n';
    }
    {
        Stack test;
        test.init();
        test.tickCloud(live);
        test.tickCloud(live);
        require(test.cloud.status().blynkConnected, "V4 test authenticated transport");
        BlynkIncomingV4Tracker tracker{};
        tracker.onConnectStart(0);
        tracker.onConnectedCallback(0);
        tracker.onConnectFinished(true, 0);
        for (unsigned i = 0; i < kRemoteCmdQueueCapacity; ++i) {
            require(test.bridge.pushIncomingRemoteCommand(tracker.makeCommand(1, 2000 + i, 1500)),
                    "fill V4 ring with valid live resume");
        }
        const bool pauseAdmitted = test.bridge.pushIncomingRemoteCommand(tracker.makeCommand(0, 2200, 1500));
        for (unsigned i = 0; i < kRemoteCmdQueueCapacity + 3u; ++i) {
            test.tickCloud(live);
        }
        const bool pauseLost = !pauseAdmitted && !test.cloud.isRemotePaused();
        detected += pauseLost;
        std::cout << "N-03 V4 pause admitted=" << pauseAdmitted
                  << " remotePaused=" << test.cloud.isRemotePaused()
                  << " dropped=" << test.bridge.diagnostics().remoteCmdDropFullCount << '\n';

        require(test.bridge.pushIncomingRemoteCommand(tracker.makeCommand(0, 3000u, 1500u)), "pause queued when room");
        for (unsigned i = 0; i < 10; ++i) {
            test.tickCloud(live, false);
        }
        require(!test.cloud.isRemotePaused(), "pause left waiting with network scheduling disabled");
        test.tickCloud(live);
        require(test.cloud.isRemotePaused(), "pause applied after quiescent scheduling resumes");
        std::cout << "N-03 active-phase gate delayed an admitted V4 pause for all 10 simulated ticks\n";
    }
    {
        Stack test;
        test.init(false);
        Sink sink;
        SortingOutcomePipeline pipe{sink.port(), {EventLogFormat::CsvRow, 7u, false}};
        for (uint32_t i = 1; i <= 3; ++i) {
            test.clock.ms += 10u;
            require(pipe.ingest(makeOutcome(i, test.clock.ms, i)).logAccepted, "local log accepts unconfigured wifi");
            flush(pipe);
            const auto res = test.fifo.stepSync(pipe, test.net, test.cloud, live);
            require(res.error == QueueError::InvalidRecord, "observed timestamp failure");
        }
        const auto q = test.fifo.status();
        const bool neverQueued = q.occupancy == 0u && q.totalObservedCount == 0u && pipe.logger().emittedCount() == 3u;
        detected += neverQueued;
        std::cout << "N-05 with no Wi-Fi credentials: Serial emitted=" << pipe.logger().emittedCount()
                  << " RAM FIFO occupancy=" << q.occupancy << " observed=" << q.totalObservedCount << '\n';
    }
    {
        Stack test;
        test.init();
        test.backend.ap = true;
        (void)test.net.tick(true);
        test.stepWorker();
        (void)test.net.tick(true);
        (void)test.net.tick(true);
        test.stepWorker();
        test.clock.ms = 1000u;
        test.backend.epoch = 1709164800LL;
        test.backend.syncSeq = 1u;
        test.backend.afterEpochMs = 4000u;
        test.stepWorker();
        require(test.net.tick(true).timeSyncedThisTick, "delayed sample accepted");
        ResolvedTimestamp stamp;
        require(test.net.resolveEventTimestamp(5000u, stamp) == NetworkError::Ok, "resolve exactly at current time");
        const bool old = stamp.utcEpochSec == test.backend.epoch;
        detected += old;
        std::cout << "N-06 NTP sample lag=4000 ms; event stamp "
                  << stamp.utcIso8601 << "; reference=2024-02-29T00:00:04Z" << '\n';
    }
    {
        Stack test;
        test.init();
        Sink sink;
        SortingOutcomePipeline pipe{sink.port(), {EventLogFormat::CsvRow, 7u, false}};
        test.backend.rejectTerminal = true;
        test.clock.ms += 25u;
        require(pipe.ingest(makeOutcome(1u, test.clock.ms, 1u)).logAccepted, "local event fixture");
        for (unsigned i = 0; i < 100u; ++i) {
            (void)test.fifo.stepSync(pipe, test.net, test.cloud, live);
            test.tickCloud(live);
        }
        const auto q = test.fifo.status();
        const auto d = test.bridge.diagnostics();
        const bool terminalLost = d.workerWritesFailed == 1u && q.occupancy == 0u &&
            q.locallySubmittedCount == 1u && q.partialTransmissionCount == 0u;
        detected += terminalLost;
        std::cout << "N-07 backend rejected V11; workerFailed=" << d.workerWritesFailed
                  << " queueOccupancy=" << q.occupancy << " countedLocallySubmitted="
                  << q.locallySubmittedCount << " partialTransmissions=" << q.partialTransmissionCount << '\n';
    }
    return detected;
}

void spsc() {
    struct Payload {
        uint32_t number;
        uint32_t complement;
        std::array<uint64_t, 32> fingerprint;
    };
    SpscRingBuffer<Payload, 8> ring;
    constexpr uint32_t initial = 0xfffffffe;
    constexpr uint32_t count = 1'000'000;
    ring.setIndicesForTest(initial, initial);
    const auto payload = [](uint32_t i) {
        Payload data{};
        data.number = i;
        data.complement = ~i;
        data.fingerprint.fill(static_cast<uint64_t>(i) * 0x9e3779b97f4a7c15ULL);
        return data;
    };
    std::thread writer([&] {
        for (uint32_t i = 0; i < count; ++i) {
            while (!ring.tryPush(payload(i))) {
                std::this_thread::yield();
            }
        }
    });
    std::thread reader([&] {
        for (uint32_t i = 0; i < count; ++i) {
            Payload got{};
            while (!ring.tryPop(got)) {
                std::this_thread::yield();
            }
            const auto want = payload(i);
            require(got.number == want.number && got.complement == want.complement &&
                    got.fingerprint == want.fingerprint, "SPSC full payload order and integrity");
        }
    });
    writer.join();
    reader.join();
    require(ring.empty(), "SPSC quiescent empty");
    std::cout << "SPSC PASS: two real host threads transferred " << count
              << " 264-byte entries across uint32 index rollover\n";
}
void threadedBridge() {
    NetworkWorkerBridge bridge;
    Backend backend{nullptr};
    auto port = backend.port();
    auto blynk = bridge.blynkPort();
    constexpr uint32_t scenarios = 3000u;
    std::atomic<bool> stop{false};
    std::thread worker([&] {
        uint32_t now = 0;
        uint32_t lastCommandAttempt = 0;
        while (!stop.load(std::memory_order_acquire)) {
            bridge.stepWorker(port, ++now);
            const uint32_t activeAttempt = bridge.workerActiveBlynkAttemptId();
            if (activeAttempt != 0u && activeAttempt != lastCommandAttempt) {
                const BlynkIncomingCommand command{4u, 0, 0u, activeAttempt, false};
                require(bridge.pushIncomingRemoteCommand(command), "one callback for each observed attempt");
                lastCommandAttempt = activeAttempt;
            }
            std::this_thread::yield();
        }
    });

    uint32_t consumerMs = 0u;
    for (uint32_t i = 1; i <= scenarios; ++i) {
        while (!blynk.beginConnect(blynk.context, {"TMPL_audit", "Audit", "synthetic_token_fixture"}, {}, i)) {
            std::this_thread::yield();
        }
        uint32_t attempt = 0u;
        BlynkTransportStatus status = BlynkTransportStatus::Disconnected;
        do {
            bridge.drainWorkerStatus(++consumerMs);
            status = blynk.pollStatus(blynk.context, i, attempt);
            std::this_thread::yield();
        } while (attempt != i || status != BlynkTransportStatus::Connected);
        BlynkIncomingCommand cmd{};
        while (!blynk.pollCommand(blynk.context, 100u + i, cmd)) {
            bridge.drainWorkerStatus(++consumerMs);
            std::this_thread::yield();
        }
        require(cmd.commandSeq == i && cmd.sessionId == 100u + i, "callback bound to exact concurrent attempt");
        BlynkPinWrite pin{};
        pin.vpin = 3u;
        pin.intValue = static_cast<int32_t>(i);
        bool confirmed = true;
        while (!blynk.writePin(blynk.context, 100u + i, pin, confirmed)) {
            std::this_thread::yield();
        }
        require(!confirmed, "threaded bridge queues without ACK");
        if (i % 3u == 0u) {
            (void)bridge.requestWorkerReset();
        }
    }
    auto last = bridge.diagnostics();
    while (last.workerWritesSubmitted + last.workerWritesFailed + last.staleWriteDiscardCount < scenarios) {
        bridge.drainWorkerStatus(++consumerMs);
        last = bridge.diagnostics();
        std::this_thread::yield();
    }
    stop.store(true, std::memory_order_release);
    worker.join();
    require(last.workerWritesFailed == 0u && last.workerWritesSubmitted == backend.writes.size() &&
            last.workerWritesSubmitted + last.staleWriteDiscardCount == scenarios,
            "threaded bridge telemetry conservation");
    int32_t previous = 0;
    for (const auto& entry : backend.writes) {
        require(entry.second.intValue > previous, "threaded bridge submissions monotonic");
        previous = entry.second.intValue;
    }
    std::cout << "BRIDGE THREADS PASS: " << scenarios << " connect/remote/write cycles, "
              << last.workerWritesSubmitted << " writes and " << last.staleWriteDiscardCount
              << " stale generation discards, " << bridge.currentGeneration() - 1u
              << " resets and zero lost payloads beyond explicit discards\n";
}
}  // namespace

int main(int argc, char** argv) {
    const std::string mode = argc > 1 ? argv[1] : "all";
    if (mode == "all" || mode == "spsc" || mode == "threads") spsc();
    if (mode == "all" || mode == "threads") threadedBridge();
    if (mode == "all" || mode == "bridge") bridgeBoundary();
    if (mode == "all" || mode == "time") wifiBoundaries();
    if (mode == "all" || mode == "ledger") ledger();
    if (mode == "all" || mode == "adversarial") {
        const auto detected = adversarial();
        std::cout << "ADVERSARIAL failures reproduced=" << detected << " of 5\n";
        return detected == 0u ? 0 : 1;
    }
    return 0;
}
