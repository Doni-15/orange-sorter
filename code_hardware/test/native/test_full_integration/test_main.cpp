#include <unity.h>

#include <Adafruit_SSD1306.h>
#include <Arduino.h>
#include <ESP32Servo.h>
#include <Wire.h>

#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

#include "application/CooperativeAcquisition.hpp"
#include "application/FaultSupervisor.hpp"
#include "application/FruitPresenceTracker.hpp"
#include "application/OrangeSorter.hpp"
#include "application/ProductionApplication.hpp"
#include "application/SortingOutcomePipeline.hpp"
#include "application/UltrasonicSampler.hpp"
#include "classification/RandomForestClassifier.hpp"
#include "cloud/CloudClient.hpp"
#include "cloud/NetworkTimeService.hpp"
#include "cloud/NetworkWorkerBridge.hpp"
#include "cloud/OfflineRecordQueue.hpp"
#include "hardware/ColorSensor.hpp"
#include "hardware/Display.hpp"
#include "hardware/GateActuator.hpp"
#include "hardware/SortingActuator.hpp"
#include "../test_calibration/TcsExposureModel.hpp"

using namespace orange_sorter::application;
using namespace orange_sorter::calibration;
using namespace orange_sorter::classification;
using namespace orange_sorter::cloud;
using namespace orange_sorter::config;
using namespace orange_sorter::hardware;
using namespace orange_sorter::models;

namespace {

struct SimClock {
    uint32_t ms = 1000u;
    uint32_t us = 1'000'000u;

    void advanceMs(uint32_t deltaMs) {
        ms += deltaMs;
        us += deltaMs * 1000u;
        test_clock::uptimeMs = ms;
        test_clock::waitedUs = us;
    }

    MonotonicClockPort monoPort() { return {this, &readMs, &readUs}; }
    DisplayClockPort dispPort() { return {this, &readUs}; }

    static uint32_t readMs(void* ctx) { return static_cast<SimClock*>(ctx)->ms; }
    static uint32_t readUs(void* ctx) { return static_cast<SimClock*>(ctx)->us; }
};

struct CaptureSerial {
    std::string buffer;
    bool readyFlag = true;
    std::size_t availBytes = 512u;

    SerialOutputPort port() { return {this, &ready, &avail, &write}; }
    static bool ready(void* ctx) { return static_cast<CaptureSerial*>(ctx)->readyFlag; }
    static std::size_t avail(void* ctx) { return static_cast<CaptureSerial*>(ctx)->availBytes; }
    static std::size_t write(void* ctx, const uint8_t* data, std::size_t n) {
        auto& self = *static_cast<CaptureSerial*>(ctx);
        const std::size_t take = n < self.availBytes ? n : self.availBytes;
        self.buffer.append(reinterpret_cast<const char*>(data), take);
        return take;
    }
};

struct SimOledPeripheral {
    uint32_t oledTxCount = 0u;
    uint32_t addrTxCount = 0u;
    uint32_t dataTxCount = 0u;

    static TwoWire::Exchange handle(const TwoWire::Exchange& req) {
        if (req.address == 0x3Cu && active != nullptr) {
            ++active->oledTxCount;
            if (!req.tx.empty() && req.tx[0] == 0x00u) {
                ++active->addrTxCount;
            } else if (!req.tx.empty() && req.tx[0] == 0x40u) {
                ++active->dataTxCount;
            }
            return {req.tx, req.requestedBytes, {}, 0u, std::nullopt, req.address};
        }
        return {req.tx, req.requestedBytes, {}, 0u, std::nullopt, req.address};
    }

    static SimOledPeripheral* active;
};
SimOledPeripheral* SimOledPeripheral::active = nullptr;

struct SimWorkerBackend {
    WifiTransportStatus wifi = WifiTransportStatus::Disconnected;
    uint32_t ip = 0u;
    bool ntpReady = false;
    int64_t epoch = 1765700000LL;
    uint32_t syncSeq = 0u;
    BlynkTransportStatus blynk = BlynkTransportStatus::Disconnected;
    std::vector<BlynkPinWrite> writes;

    WorkerBackendPort port() {
        return {this, &wBegin, &wAbort, &wPoll,
                &nStart, &nStop, &nPoll,
                &bConnect, &bAbort, &bPoll, &bWrite, &metrics};
    }

    static bool wBegin(void* ctx, const char*, const char*, uint8_t) {
        static_cast<SimWorkerBackend*>(ctx)->wifi = WifiTransportStatus::InProgress;
        return true;
    }
    static void wAbort(void* ctx) {
        auto& s = *static_cast<SimWorkerBackend*>(ctx);
        s.wifi = WifiTransportStatus::Disconnected;
        s.ip = 0u;
    }
    static WifiTransportStatus wPoll(void* ctx, uint32_t& outIp) {
        auto& s = *static_cast<SimWorkerBackend*>(ctx);
        outIp = s.ip;
        return s.wifi;
    }
    static bool nStart(void*, const char*, const char*, int32_t, int32_t) { return true; }
    static void nStop(void* ctx) { static_cast<SimWorkerBackend*>(ctx)->ntpReady = false; }
    static bool nPoll(void* ctx, int64_t& outEpoch, uint32_t& outSeq) {
        auto& s = *static_cast<SimWorkerBackend*>(ctx);
        if (!s.ntpReady) {
            return false;
        }
        outEpoch = s.epoch;
        outSeq = s.syncSeq;
        return true;
    }
    static bool bConnect(void* ctx, const char*, const char*, const char*, uint16_t, bool) {
        static_cast<SimWorkerBackend*>(ctx)->blynk = BlynkTransportStatus::Connecting;
        return true;
    }
    static void bAbort(void* ctx) {
        static_cast<SimWorkerBackend*>(ctx)->blynk = BlynkTransportStatus::Disconnected;
    }
    static BlynkTransportStatus bPoll(void* ctx) {
        return static_cast<SimWorkerBackend*>(ctx)->blynk;
    }
    static bool bWrite(void* ctx, const BlynkPinWrite& w) {
        static_cast<SimWorkerBackend*>(ctx)->writes.push_back(w);
        return true;
    }
    static void metrics(void*, uint32_t& fh, uint32_t& mfh, uint32_t& hwm) {
        fh = 175000u;
        mfh = 160000u;
        hwm = 3072u;
    }
};

struct DummyEcho {
    EchoPort port() { return {this, &start, &snap, &stop}; }
    static bool start(void*, uint32_t, uint32_t&) { return false; }
    static std::optional<detail::EchoPulse> snap(void*) { return std::nullopt; }
    static bool stop(void*) { return true; }
};

void feedEmptyChamberPresence(FruitPresenceTracker& tracker, SimClock& clock, uint32_t& pingId) {
    for (int i = 0; i < 4; ++i) {
        clock.advanceMs(70u);
        ++pingId;
        (void)tracker.observe({pingId, clock.ms, SizeSensorError::Ok, 165.0f}, clock.ms);
    }
}

struct StubClassifier final : public IClassifier {
    bool isReady() const override { return true; }
    const char* modelVersion() const override { return "SYNTHETIC_INT_V1"; }
    ClassifierError classify(const FruitMeasurement&, ClassificationResult& out) const override {
        out = {MaturityCategory::Matang, SizeCategory::Sedang, TargetBin::None,
               BusinessGrade::Unknown, true, "SYNTHETIC_INT_V1"};
        return ClassifierError::Ok;
    }
};

PresenceProfile makePresenceProfile(CalibrationOrigin origin) {
    return {{1u, origin}, {165.0f, 35.0f, 50.0f, 120.0f}, 145.0f, 185.0f};
}

PresencePolicy makePresencePolicy() {
    return {3u, 3u, 1000u, 300u};
}

AcquisitionProfile makeProfile(CalibrationOrigin origin) {
    const ColorReference black{{10, 10, 10, 40, true, 0}, HardwareConfig::kTcs34725NominalAtime,
                               HardwareConfig::kTcs34725NominalGainX};
    const ColorReference white{{900, 900, 900, 3000, true, 0}, HardwareConfig::kTcs34725NominalAtime,
                               HardwareConfig::kTcs34725NominalGainX};
    return {1u, origin, black, white, {165.0f, 35.0f, 50.0f, 120.0f}};
}

SortingPolicy makePolicy() {
    SortingPolicy p{};
    p.motionTimeoutMs = 1500u;
    p.acquisitionTimeoutMs = SystemConfig::kMeasurementPublicationDeadlineMs;
    p.admissionAgeMs = 500u;
    p.decisionAgeMs = 1000u;
    p.guideSettleMs = 200u;
    p.openAllowanceMs = 250u;
    p.holdMs = 1200u;
    p.gateClearanceMs = 200u;
    p.releaseTimeoutMs = 2000u;
    p.closedAllowanceMs = 200u;
    p.downstreamClearanceMs = 300u;
    return p;
}

CycleOutcome makeOutcome(uint32_t cycleId, MaturityCategory mat, TargetBin bin, BusinessGrade grade) {
    CycleOutcome out{};
    out.cycleId = cycleId;
    out.uptimeMs = 1000u + cycleId * 1200u;
    out.disposition = CycleDisposition::Success;
    out.reason = CycleReason::None;
    out.attemptId = cycleId;
    const MeasurementProvenance prov{1u, CalibrationOrigin::Synthetic};
    out.measurement = FruitMeasurement{
        cycleId,
        {static_cast<uint16_t>(300u + cycleId * 10u), 200u, 90u, 800u, true, out.uptimeMs},
        {98.0f, 70.0f, true, out.uptimeMs},
        true,
        prov,
    };
    out.labels = ClassificationResult{mat, SizeCategory::Sedang, TargetBin::None,
                                      BusinessGrade::Unknown, true, "SYNTHETIC_INT_V1"};
    out.route = RoutingDecision{bin, grade, "SYNTHETIC_INT_V1", prov};
    out.guideCommandDeg = (bin == TargetBin::W1_Mentah) ? -35.0f : (bin == TargetBin::W3_Matang ? 35.0f : 0.0f);
    out.openAccepted = true;
    out.commandedOpen = true;
    out.chamberExit = true;
    return out;
}

}  // namespace

void setUp() {
    Wire = {};
    test_oled::state = {};
    test_clock::uptimeMs = 1000u;
    test_clock::waitedUs = 1'000'000u;
    test_clock::virtualTime = false;
}

void tearDown() {
    Wire.peripheral = nullptr;
    SimOledPeripheral::active = nullptr;
}

void test_production_binding_and_app_fail_closed_disarmed_when_gates_open() {
    SimClock clock;
    CaptureSerial serial;
    SimOledPeripheral oledBus;
    SimOledPeripheral::active = &oledBus;
    Wire.peripheral = &SimOledPeripheral::handle;

    ColorSensor color;
    DummyEcho echo;
    UltrasonicSampler sampler(echo.port());
    AcquisitionControl (*ctrlFn)(void*) = [](void*) { return AcquisitionControl{}; };
    CooperativeAcquisition acq(color, sampler, ctrlFn, nullptr);
    FruitPresenceTracker tracker(makePresenceProfile(CalibrationOrigin::Provisional), makePresencePolicy());
    GateActuator gate;
    SortingActuator guide;
    Display display;
    RandomForestClassifier rfClassifier;  // Production RF returns ModelNotReady!
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(DisplayError::Ok),
                            static_cast<uint8_t>(display.begin()));

    // Wire real ProductionSortingBinding with default fail-closed gates
    SorterSensors dummySensors{};
    dummySensors.context = &acq;
    dummySensors.presence = [](void*) -> std::optional<PresenceSample> { return std::nullopt; };
    dummySensors.drainPresence = [](void*) { return true; };
    dummySensors.start = [](void*, const AcquisitionProfile&) -> std::optional<uint32_t> { return std::nullopt; };
    dummySensors.poll = [](void*) -> std::optional<AcquisitionResult> { return std::nullopt; };
    dummySensors.active = [](void*) { return false; };
    dummySensors.heldColorPhase = [](void*) { return false; };
    dummySensors.abandon = [](void*) {};

    ProductionSortingBinding binding{
        dummySensors,
        tracker,
        gate,
        guide,
        rfClassifier,
        makeProfile(CalibrationOrigin::Provisional),  // Not Physical!
        makePolicy(),
        [](void*) { return SorterPermission{true, false, false, true, true, true}; },
        nullptr,
        false,  // productionTimingGateClosed = OPEN
    };
    OrangeSorter prodSorter(ProductionBindingTag{}, binding);
    // MUST refuse begin() while timing gate OPEN / Provisional / DISARMED / ModelNotReady!
    TEST_ASSERT_FALSE(prodSorter.begin());

    // Even when tracker & profile are matching Synthetic and timing is qualified,
    // ProductionSortingBinding MUST STILL reject Synthetic calibration origin fail-closed!
    FruitPresenceTracker synTracker(makePresenceProfile(CalibrationOrigin::Synthetic), makePresencePolicy());
    ProductionSortingBinding synBinding{
        dummySensors,
        synTracker,
        gate,
        guide,
        rfClassifier,
        makeProfile(CalibrationOrigin::Synthetic),
        makePolicy(),
        [](void*) { return SorterPermission{true, false, false, true, true, true}; },
        nullptr,
        true,
    };
    OrangeSorter prodSorterRejectsSynthetic(ProductionBindingTag{}, synBinding);
    TEST_ASSERT_FALSE(prodSorterRejectsSynthetic.begin());

    SortingOutcomePipeline pipeline(serial.port(), EventLoggerConfig{EventLogFormat::CsvRow, 256u, true});
    FaultSupervisor faultSup;
    NetworkWorkerBridge bridge;
    NetworkTimeService netTime(clock.monoPort(), bridge.wifiPort(), bridge.ntpPort());
    CloudClient cloud(clock.monoPort(), bridge.blynkPort());
    OfflineRecordQueue offlineQ;

    ProductionApplication app({
        color, sampler, acq, synTracker, gate, guide, display, prodSorter, pipeline, faultSup,
        bridge, netTime, cloud, offlineQ, clock.monoPort(), clock.dispPort(),
    });

    ProductionAppConfig cfg{};  // Placeholder/empty WiFi & Blynk creds allowed for offline boot
    TEST_ASSERT_TRUE(app.begin(cfg));
    TEST_ASSERT_TRUE(app.isDisarmed());

    // Attempting requestArm with ANY unmet gate MUST fail closed and stay DISARMED!
    ProductionReadinessGates gates{};
    gates.colorSensorReady = true;
    gates.sizeSensorReady = true;
    gates.displayReady = true;
    gates.gatePathClear = true;
    gates.downstreamClear = true;
    // Timing gate still OPEN
    gates.physicalCalibrationVerified = true;
    gates.actualModelReady = true;
    TEST_ASSERT_FALSE(app.requestArm(gates, true));
    TEST_ASSERT_TRUE(app.isDisarmed());
    TEST_ASSERT_EQUAL_UINT32(0u, faultSup.snapshot().recoveryAttemptCount);

    // Close timing gate, open calibration -> still refused fail-fast!
    gates.productionTimingGateClosed = true;
    gates.physicalCalibrationVerified = false;
    TEST_ASSERT_FALSE(app.requestArm(gates, true));
    TEST_ASSERT_TRUE(app.isDisarmed());
    TEST_ASSERT_EQUAL_UINT32(0u, faultSup.snapshot().recoveryAttemptCount);

    // Restore calibration, open model -> still refused fail-fast!
    gates.physicalCalibrationVerified = true;
    gates.actualModelReady = false;
    TEST_ASSERT_FALSE(app.requestArm(gates, true));
    TEST_ASSERT_TRUE(app.isDisarmed());
    TEST_ASSERT_EQUAL_UINT32(0u, faultSup.snapshot().recoveryAttemptCount);

    // All gates true, but missing local operator ack -> refused fail-fast!
    gates.actualModelReady = true;
    TEST_ASSERT_FALSE(app.requestArm(gates, false));
    TEST_ASSERT_TRUE(app.isDisarmed());
    TEST_ASSERT_EQUAL_UINT32(0u, faultSup.snapshot().recoveryAttemptCount);
    // With local operator ack, chamber presence not yet empty/drained -> rejected by FaultSupervisor!
    TEST_ASSERT_FALSE(app.requestArm(gates, true));
    TEST_ASSERT_TRUE(app.isDisarmed());
    TEST_ASSERT_TRUE(faultSup.isDisarmed());
    TEST_ASSERT_EQUAL_UINT32(1u, faultSup.snapshot().recoveryAttemptCount);

    // Confirm live empty chamber & drained presence -> requestArm() MUST clear FaultSupervisor::isDisarmed()
    // AND authorize effectiveSorterPermission().enabled == true without split-brain!
    uint32_t pingId = 0u;
    feedEmptyChamberPresence(synTracker, clock, pingId);
    gates.presenceDrained = true;
    TEST_ASSERT_TRUE(app.requestArm(gates, true));
    TEST_ASSERT_FALSE(app.isDisarmed());
    TEST_ASSERT_FALSE(faultSup.isDisarmed());
    TEST_ASSERT_TRUE(app.effectiveSorterPermission().enabled);
    app.tick(gates);
    TEST_ASSERT_TRUE(app.effectiveSorterPermission().enabled);

    // disarm() MUST synchronize BOTH ProductionApplication and FaultSupervisor back to DISARMED!
    app.disarm();
    TEST_ASSERT_TRUE(app.isDisarmed());
    TEST_ASSERT_TRUE(faultSup.isDisarmed());
    TEST_ASSERT_FALSE(app.effectiveSorterPermission().enabled);
    app.tick(gates);
    TEST_ASSERT_FALSE(app.effectiveSorterPermission().enabled);

    // Latch a safety fault, then clear the external fault pin: requestArm() MUST STILL refuse
    // and MUST NOT silently clear the latched fault via FaultSupervisor::attemptRecovery()!
    gates.hardwareFaultPinActive = true;
    clock.advanceMs(20u);
    app.tick(gates);
    TEST_ASSERT_TRUE(faultSup.hasLatchedFault());
    gates.hardwareFaultPinActive = false;
    const uint32_t priorRecoveryAttempts = faultSup.snapshot().recoveryAttemptCount;
    TEST_ASSERT_FALSE(app.requestArm(gates, true));
    TEST_ASSERT_TRUE(app.isDisarmed());
    TEST_ASSERT_TRUE(faultSup.hasLatchedFault());
    TEST_ASSERT_EQUAL_UINT32(priorRecoveryAttempts, faultSup.snapshot().recoveryAttemptCount);
}

void test_end_to_end_lockstep_online_offline_replay_incremental_oled_and_remote_pause() {
    SimClock clock;
    CaptureSerial serial;
    SimOledPeripheral oledBus;
    SimOledPeripheral::active = &oledBus;
    Wire.peripheral = &SimOledPeripheral::handle;
    SimWorkerBackend backend;
    auto bport = backend.port();

    ColorSensor color;
    DummyEcho echo;
    UltrasonicSampler sampler(echo.port());
    AcquisitionControl (*ctrlFn)(void*) = [](void*) { return AcquisitionControl{}; };
    CooperativeAcquisition acq(color, sampler, ctrlFn, nullptr);
    FruitPresenceTracker tracker(makePresenceProfile(CalibrationOrigin::Synthetic), makePresencePolicy());
    GateActuator gate;
    SortingActuator guide;
    Display display;
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(DisplayError::Ok),
                            static_cast<uint8_t>(display.begin()));
    StubClassifier classifier;
    OrangeSorter sorter;  // Safe idle sorter while we drive outcomes via pipeline lockstep
    SortingOutcomePipeline pipeline(serial.port(), EventLoggerConfig{EventLogFormat::CsvRow, 256u, false});
    FaultSupervisor faultSup;
    NetworkWorkerBridge bridge;
    NetworkTimeService netTime(clock.monoPort(), bridge.wifiPort(), bridge.ntpPort());
    CloudClient cloud(clock.monoPort(), bridge.blynkPort());
    OfflineRecordQueue offlineQ;

    ProductionApplication app({
        color, sampler, acq, tracker, gate, guide, display, sorter, pipeline, faultSup,
        bridge, netTime, cloud, offlineQ, clock.monoPort(), clock.dispPort(),
    });

    ProductionAppConfig cfg{};
    cfg.network.credentials.ssid = "CampusWiFi";
    cfg.network.credentials.password = "Secret123";
    cfg.cloud.credentials.templateId = "TMPL12345";
    cfg.cloud.credentials.templateName = "Orange Sorter";
    cfg.cloud.credentials.authToken = "ValidTestToken123456";
    TEST_ASSERT_TRUE(app.begin(cfg));

    ProductionReadinessGates gates{};
    gates.productionTimingGateClosed = true;
    gates.physicalCalibrationVerified = true;
    gates.actualModelReady = true;
    gates.colorSensorReady = true;
    gates.sizeSensorReady = true;
    gates.displayReady = true;
    gates.networkWorkerStarted = true;
    gates.gatePathClear = true;
    gates.downstreamClear = true;

    // Bring WiFi + NTP + Blynk online via Core-0 worker steps
    auto stepAll = [&](uint32_t advanceMs) {
        clock.advanceMs(advanceMs);
        bridge.stepWorker(bport, clock.ms, 150u);
        return app.tick(gates);
    };

    stepAll(10u);  // app.tick pushes WifiBegin
    stepAll(10u);  // worker executes WifiBegin -> InProgress
    backend.wifi = WifiTransportStatus::Connected;
    backend.ip = 0xC0A8010Au;
    stepAll(10u);  // worker reports Connected + app.tick transitions WiFi Connected
    stepAll(10u);  // app.tick pushes NtpStart & BlynkConnect
    stepAll(10u);  // worker executes NtpStart & BlynkConnect -> Connecting
    backend.ntpReady = true;
    backend.syncSeq = 1u;
    backend.blynk = BlynkTransportStatus::Connected;
    stepAll(10u);  // worker reports NTP epoch & Blynk Connected + app.tick transitions both!
    stepAll(10u);

    const auto stOnline = app.status(gates);
    TEST_ASSERT_TRUE(stOnline.wifiConnected);
    TEST_ASSERT_TRUE(stOnline.ntpSynchronized);
    TEST_ASSERT_TRUE(stOnline.blynkConnected);

    // Phase 1 (Online): Ingest 2 fruits one-by-one with strict 1:1 app.tick() after each!
    TEST_ASSERT_TRUE(pipeline.ingest(makeOutcome(1u, MaturityCategory::Mentah,
                                                 TargetBin::W1_Mentah, BusinessGrade::NotApplicable)).logAccepted);
    for (int i = 0; i < 40; ++i) {
        const auto tr = stepAll(120u);
        TEST_ASSERT_FALSE(tr.pipelineOrderingViolation);
    }
    TEST_ASSERT_TRUE(pipeline.ingest(makeOutcome(2u, MaturityCategory::Matang,
                                                 TargetBin::W3_Matang, BusinessGrade::Standar)).logAccepted);
    for (int i = 0; i < 40; ++i) {
        const auto tr = stepAll(120u);
        TEST_ASSERT_FALSE(tr.pipelineOrderingViolation);
    }

    TEST_ASSERT_EQUAL_UINT32(0u, app.status(gates).offlineQueueOccupancy);
    TEST_ASSERT_GREATER_THAN_UINT32(0u, static_cast<uint32_t>(backend.writes.size()));
    TEST_ASSERT_GREATER_THAN_UINT32(0u, oledBus.dataTxCount);

    // Phase 2 (AT-05 Offline failover): drop WiFi & Blynk, ingest 3 more fruits -> MUST buffer in FIFO!
    backend.wifi = WifiTransportStatus::Disconnected;
    backend.ip = 0u;
    backend.blynk = BlynkTransportStatus::Disconnected;
    stepAll(50u);
    stepAll(50u);
    TEST_ASSERT_FALSE(app.status(gates).wifiConnected);
    TEST_ASSERT_FALSE(app.status(gates).blynkConnected);

    for (uint32_t cid = 3u; cid <= 5u; ++cid) {
        TEST_ASSERT_TRUE(pipeline.ingest(makeOutcome(cid, MaturityCategory::SetengahMatang,
                                                     TargetBin::W2_SetengahMatang,
                                                     BusinessGrade::NotApplicable)).logAccepted);
        const auto tr = stepAll(100u);
        TEST_ASSERT_FALSE(tr.pipelineOrderingViolation);
    }
    // All 3 offline fruits queued in RAM FIFO, zero local halt, zero ordering violation, exact counters!
    const auto stOffline = app.status(gates);
    TEST_ASSERT_EQUAL_UINT16(3u, stOffline.offlineQueueOccupancy);
    TEST_ASSERT_EQUAL_UINT32(1u, stOffline.counters.mentahCount);
    TEST_ASSERT_EQUAL_UINT32(3u, stOffline.counters.setengahMatangCount);
    TEST_ASSERT_EQUAL_UINT32(1u, stOffline.counters.matangCount);
    TEST_ASSERT_FALSE(stOffline.pipelineOrderingViolation);
    TEST_ASSERT_EQUAL_UINT32(0u, stOffline.missedPipelineSnapshots);

    // Phase 3 (Reconnect & Replay): restore WiFi & Blynk -> FIFO drains 3 -> 0 without duplicating counters!
    clock.advanceMs(16000u);  // Past WiFi backoff
    stepAll(10u);  // app.tick pushes WifiBegin
    stepAll(10u);  // worker executes WifiBegin
    backend.wifi = WifiTransportStatus::Connected;
    backend.ip = 0xC0A8010Au;
    stepAll(10u);  // worker reports WiFi Connected -> netTime Connected & cloud transitions WaitingForWifi->Connecting!
    stepAll(10u);  // worker executes BlynkConnect -> Connecting
    backend.blynk = BlynkTransportStatus::Connected;
    for (int i = 0; i < 120; ++i) {
        const auto tr = stepAll(120u);
        TEST_ASSERT_FALSE(tr.pipelineOrderingViolation);
    }
    const auto stReplayed = app.status(gates);
    TEST_ASSERT_TRUE(stReplayed.blynkConnected);
    TEST_ASSERT_EQUAL_UINT16(0u, stReplayed.offlineQueueOccupancy);
    // Counters MUST NOT double-increment on replay!
    TEST_ASSERT_EQUAL_UINT32(1u, stReplayed.counters.mentahCount);
    TEST_ASSERT_EQUAL_UINT32(3u, stReplayed.counters.setengahMatangCount);
    TEST_ASSERT_EQUAL_UINT32(1u, stReplayed.counters.matangCount);
    TEST_ASSERT_EQUAL_UINT32(0u, stReplayed.missedPipelineSnapshots);

    // Phase 4: Remote V4=0 pause arrives via Core 0 -> FIRST prove armed permission is actually enabled!
    uint32_t armPingId = 0u;
    feedEmptyChamberPresence(tracker, clock, armPingId);
    gates.presenceDrained = true;
    TEST_ASSERT_TRUE(app.requestArm(gates, true));
    TEST_ASSERT_FALSE(faultSup.isDisarmed());
    stepAll(10u);
    TEST_ASSERT_TRUE(app.effectiveSorterPermission().enabled);
    TEST_ASSERT_FALSE(app.effectiveSorterPermission().stop);

    TEST_ASSERT_TRUE(bridge.pushIncomingRemoteCommand({4u, 0, 0u, 1u, false}));
    stepAll(20u);
    TEST_ASSERT_FALSE(app.effectiveSorterPermission().enabled);
    TEST_ASSERT_TRUE(app.effectiveSorterPermission().stop);
}

void test_network_state_gate_and_fault_oled_projection_and_remote_bypass_block() {
    // Network I/O is ONLY allowed in Uninitialized/Idle/Hold/Fault (never active sorting phases)
    const SystemState activeStates[] = {
        SystemState::FruitDetected, SystemState::Measuring, SystemState::Classifying,
        SystemState::PositioningGuide, SystemState::GuideSettling, SystemState::ReleasingFruit,
        SystemState::WaitingSettle, SystemState::ClosingGate, SystemState::WaitingClearance,
        SystemState::ReturningGuide, SystemState::LoggingAndReset,
    };
    for (SystemState s : activeStates) {
        TEST_ASSERT_FALSE(ProductionApplication::isNetworkAllowedState(s));
    }
    TEST_ASSERT_TRUE(ProductionApplication::isNetworkAllowedState(SystemState::Uninitialized));
    TEST_ASSERT_TRUE(ProductionApplication::isNetworkAllowedState(SystemState::Idle));
    TEST_ASSERT_TRUE(ProductionApplication::isNetworkAllowedState(SystemState::Hold));
    TEST_ASSERT_TRUE(ProductionApplication::isNetworkAllowedState(SystemState::Fault));

    // Inject hardware fault -> FaultSupervisor latches, OLED stages fault incrementally, requestArm blocked
    SimClock clock;
    CaptureSerial serial;
    SimOledPeripheral oledBus;
    SimOledPeripheral::active = &oledBus;
    Wire.peripheral = &SimOledPeripheral::handle;

    ColorSensor color;
    DummyEcho echo;
    UltrasonicSampler sampler(echo.port());
    AcquisitionControl (*ctrlFn)(void*) = [](void*) { return AcquisitionControl{}; };
    CooperativeAcquisition acq(color, sampler, ctrlFn, nullptr);
    FruitPresenceTracker tracker(makePresenceProfile(CalibrationOrigin::Synthetic), makePresencePolicy());
    GateActuator gate;
    SortingActuator guide;
    Display display;
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(DisplayError::Ok),
                            static_cast<uint8_t>(display.begin()));
    OrangeSorter sorter;
    SortingOutcomePipeline pipeline(serial.port(), EventLoggerConfig{EventLogFormat::CsvRow, 256u, false});
    FaultSupervisor faultSup;
    NetworkWorkerBridge bridge;
    NetworkTimeService netTime(clock.monoPort(), bridge.wifiPort(), bridge.ntpPort());
    CloudClient cloud(clock.monoPort(), bridge.blynkPort());
    OfflineRecordQueue offlineQ;

    ProductionApplication app({
        color, sampler, acq, tracker, gate, guide, display, sorter, pipeline, faultSup,
        bridge, netTime, cloud, offlineQ, clock.monoPort(), clock.dispPort(),
    });
    TEST_ASSERT_TRUE(app.begin({}));

    ProductionReadinessGates gates{};
    gates.productionTimingGateClosed = true;
    gates.physicalCalibrationVerified = true;
    gates.actualModelReady = true;
    gates.colorSensorReady = true;
    gates.sizeSensorReady = true;
    gates.displayReady = true;
    gates.hardwareFaultPinActive = true;  // Inject hardware fault!

    app.tick(gates);
    const auto st = app.status(gates);
    TEST_ASSERT_TRUE(st.faultLatched);
    TEST_ASSERT_FALSE(app.requestArm(gates, true));
    TEST_ASSERT_TRUE(app.isDisarmed());
    // Clear fault pin -> fault stays latched until explicit local recovery; arm still blocked!
    gates.hardwareFaultPinActive = false;
    TEST_ASSERT_FALSE(app.requestArm(gates, true));

    // Verify disarm() during a latched fault NEVER clears the latched fault or pending outcome!
    app.disarm();
    TEST_ASSERT_TRUE(faultSup.isDisarmed());
    TEST_ASSERT_TRUE(faultSup.hasLatchedFault());

    // Ingest fruit 1, flush summary, verify OLED recovery after fault clears (I-05)
    TEST_ASSERT_TRUE(pipeline.ingest(makeOutcome(1u, MaturityCategory::Matang,
                                                 TargetBin::W3_Matang, BusinessGrade::Standar)).logAccepted);
    // While fault latched, OLED stages FAULT screen
    for (int i = 0; i < 40; ++i) {
        clock.advanceMs(20u);
        app.tick(gates);
    }
    const uint32_t frameSeqDuringFault = display.incrementalStats().frameSequence;

    // M2-05: If Display::begin() is re-called while fault remains latched (same activeCode/isOnline),
    // ProductionApplication MUST detect frameSequence bump and re-stage the FAULT banner!
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(DisplayError::Ok),
                            static_cast<uint8_t>(display.begin()));
    const uint32_t frameSeqAfterReinit = display.incrementalStats().frameSequence;
    TEST_ASSERT_GREATER_THAN_UINT32(frameSeqDuringFault, frameSeqAfterReinit);
    clock.advanceMs(20u);
    app.tick(gates);
    TEST_ASSERT_GREATER_THAN_UINT32(frameSeqAfterReinit, display.incrementalStats().frameSequence);
    const uint32_t frameSeqAfterFaultRestage = display.incrementalStats().frameSequence;

    // Explicit local recovery clears fault -> next app.tick() MUST re-stage live summary onto OLED!
    // (After hardwareFaultPinActive -> ActuatorRouteLost, recovery requires verified ready actuators.)
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(ActuatorError::Ok), static_cast<uint8_t>(gate.begin()));
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(ActuatorError::Ok), static_cast<uint8_t>(guide.begin()));
    uint32_t recPingId = 0u;
    feedEmptyChamberPresence(tracker, clock, recPingId);
    gates.gatePathClear = true;
    gates.downstreamClear = true;
    gates.presenceDrained = true;
    RecoveryRequestInput recReq{};
    recReq.current.nowMs = clock.ms;
    recReq.current.sorterState = sorter.state();
    recReq.current.presence = tracker.view(clock.ms);
    recReq.current.gateReady = gate.isReady();
    recReq.current.gateState = gate.state();
    recReq.current.guideReady = guide.isReady();
    recReq.current.health.colorSensorReady = true;
    recReq.current.health.sizeSensorReady = true;
    recReq.current.health.calibrationReady = true;
    recReq.current.health.modelReady = true;
    recReq.current.health.gatePathClear = true;
    recReq.current.health.downstreamClear = true;
    recReq.current.health.presenceDrained = true;
    recReq.current.health.productionTimingGateClosed = true;
    recReq.current.health.productionArmed = false;
    recReq.localOperatorRecoveryAck = true;
    recReq.localRehomeAuthorized = true;
    const auto recRep = faultSup.attemptRecovery(recReq);
    TEST_ASSERT_TRUE(recRep.allowed);
    TEST_ASSERT_FALSE(faultSup.hasLatchedFault());

    clock.advanceMs(20u);
    app.tick(gates);
    TEST_ASSERT_GREATER_THAN_UINT32(frameSeqAfterFaultRestage, display.incrementalStats().frameSequence);

    // Also test 0-fruit fault recovery: reset pipeline so lastEvent is empty, latch fault -> OLED shows FAULT,
    // recover fault -> next app.tick() MUST clear stale FAULT banner by staging clean DISARMED/READY status!
    pipeline.resetSession();
    gates.hardwareFaultPinActive = true;
    clock.advanceMs(20u);
    app.tick(gates);
    TEST_ASSERT_TRUE(faultSup.hasLatchedFault());
    const uint32_t frameSeqZeroFruitFault = display.incrementalStats().frameSequence;

    gates.hardwareFaultPinActive = false;
    feedEmptyChamberPresence(tracker, clock, recPingId);
    recReq.current.nowMs = clock.ms;
    recReq.current.presence = tracker.view(clock.ms);
    TEST_ASSERT_TRUE(faultSup.attemptRecovery(recReq).allowed);
    clock.advanceMs(20u);
    app.tick(gates);
    TEST_ASSERT_GREATER_THAN_UINT32(frameSeqZeroFruitFault, display.incrementalStats().frameSequence);
}

void test_post_tick_sorter_state_is_propagated_immediately_to_live_status() {
    SimClock clock;
    CaptureSerial serial;
    SimOledPeripheral oledBus;
    SimOledPeripheral::active = &oledBus;
    Wire.peripheral = &SimOledPeripheral::handle;
    SimWorkerBackend backend;
    auto bport = backend.port();

    ColorSensor color;
    DummyEcho echo;
    UltrasonicSampler sampler(echo.port());
    AcquisitionControl (*ctrlFn)(void*) = [](void*) { return AcquisitionControl{}; };
    CooperativeAcquisition acq(color, sampler, ctrlFn, nullptr);
    FruitPresenceTracker tracker(makePresenceProfile(CalibrationOrigin::Synthetic), makePresencePolicy());
    GateActuator gate;
    SortingActuator guide;
    Display display;
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(DisplayError::Ok),
                            static_cast<uint8_t>(display.begin()));
    StubClassifier classifier;

    // Bind OrangeSorter so its first tick transitions Uninitialized -> Fault/Hold deterministically
    // when permission changes, verifying buildLiveStatus() sees POST-tick sorter.state()!
    bool allowPerm = true;
    SorterSensors sensors{};
    sensors.context = &acq;
    sensors.presence = [](void*) -> std::optional<PresenceSample> { return std::nullopt; };
    sensors.drainPresence = [](void*) -> bool { return true; };
    sensors.start = [](void*, const AcquisitionProfile&) -> std::optional<uint32_t> { return std::nullopt; };
    sensors.poll = [](void*) -> std::optional<AcquisitionResult> { return std::nullopt; };
    sensors.active = [](void*) -> bool { return false; };
    sensors.heldColorPhase = [](void*) -> bool { return false; };
    sensors.abandon = [](void*) {};
    OrangeSorter sorter(LocalSortingBinding{
        sensors, tracker, gate, guide, classifier,
        makeProfile(CalibrationOrigin::Synthetic), makePolicy(),
        [](void* ctx) {
            SorterPermission p{};
            const bool allowed = *static_cast<bool*>(ctx);
            p.enabled = allowed;
            p.stop = !allowed;
            p.rehome = true;
            p.gatePathClear = true;
            p.downstreamClear = true;
            return p;
        },
        &allowPerm,
    });

    SortingOutcomePipeline pipeline(serial.port(), EventLoggerConfig{EventLogFormat::CsvRow, 256u, false});
    FaultSupervisor faultSup;
    NetworkWorkerBridge bridge;
    NetworkTimeService netTime(clock.monoPort(), bridge.wifiPort(), bridge.ntpPort());
    CloudClient cloud(clock.monoPort(), bridge.blynkPort());
    OfflineRecordQueue offlineQ;

    ProductionApplication app({
        color, sampler, acq, tracker, gate, guide, display, sorter, pipeline, faultSup,
        bridge, netTime, cloud, offlineQ, clock.monoPort(), clock.dispPort(),
    });
    ProductionAppConfig cfg{};
    cfg.network.credentials.ssid = "CampusWiFi";
    cfg.network.credentials.password = "Secret123";
    cfg.cloud.credentials.templateId = "TMPL12345";
    cfg.cloud.credentials.templateName = "Orange Sorter";
    cfg.cloud.credentials.authToken = "ValidTestToken123456";
    TEST_ASSERT_TRUE(app.begin(cfg));

    ProductionReadinessGates gates{};
    gates.colorSensorReady = true;
    gates.sizeSensorReady = true;
    gates.displayReady = true;
    gates.gatePathClear = true;
    gates.downstreamClear = true;
    gates.presenceDrained = true;

    // Connect WiFi + Blynk while sorter is not begun yet (state == Uninitialized), drain initial status sync
    auto stepAll = [&](uint32_t advanceMs) {
        clock.advanceMs(advanceMs);
        bridge.stepWorker(bport, clock.ms, 100u);
        return app.tick(gates);
    };
    stepAll(10u);
    stepAll(10u);
    backend.wifi = WifiTransportStatus::Connected;
    backend.ip = 0xC0A8010Au;
    stepAll(10u);
    stepAll(10u);
    stepAll(10u);
    backend.blynk = BlynkTransportStatus::Connected;
    for (int i = 0; i < 15; ++i) {
        stepAll(120u);
    }
    TEST_ASSERT_TRUE(cloud.status().blynkConnected);
    TEST_ASSERT_FALSE(cloud.status().statusSyncPending);

    // Begin sorter -> starts in Uninitialized; then set allowPerm=false so first tick() transitions Uninitialized -> Hold!
    TEST_ASSERT_TRUE(sorter.begin());
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(SystemState::Uninitialized),
                            static_cast<uint8_t>(sorter.state()));

    // Trigger status sync on the exact tick where sorter transitions Uninitialized -> Fault (Stop during rehome)!
    allowPerm = false;
    backend.writes.clear();
    clock.advanceMs(150u);  // Past >= 100 ms Blynk write rate limit
    (void)cloud.updateLiveStatus(pipeline.countersSnapshot(), SystemLiveStatus{SystemState::Fault, {}});
    app.tick(gates);
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(SystemState::Fault),
                            static_cast<uint8_t>(sorter.state()));
    // Drain the single V7 write queued during that exact tick!
    bridge.stepWorker(bport, clock.ms, 100u);

    bool foundV7 = false;
    for (const auto& w : backend.writes) {
        if (w.vpin == BlynkPins::kSystemStatus) {
            foundV7 = true;
            // MUST be "FAULT" (post-tick sorter state), NOT stale pre-tick "UNINIT"!
            TEST_ASSERT_EQUAL_STRING("FAULT", w.stringValue);
        }
    }
    TEST_ASSERT_TRUE(foundV7);
}

namespace {

stage5_test::TcsExposureModel gIntTcs;

TwoWire::Exchange handleIntI2c(const TwoWire::Exchange& req) {
    if (req.address == HardwareConfig::kTcs34725I2cAddress) {
        return gIntTcs.exchange(req);
    }
    return SimOledPeripheral::handle(req);
}

uint32_t distMmToPulseUs(float mm) {
    return static_cast<uint32_t>((mm * 2.0f) / 0.343f + 0.5f);
}

struct FullChamberEcho {
    detail::EchoCapture capture{};
    bool active = false;
    bool providePulse = true;
    bool stopSucceeds = true;
    float distanceMm = 165.0f;
    uint32_t token = 0u;
    uint64_t epoch = 0u;

    EchoPort port() {
        return {
            this,
            [](void* ctx, uint32_t id, uint32_t& triggerEndUs) -> bool {
                auto& s = *static_cast<FullChamberEcho*>(ctx);
                if (s.active) {
                    return false;
                }
                s.active = true;
                test_clock::advance(12u);
                s.epoch = test_clock::nowUs;
                triggerEndUs = micros();
                s.token = id;
                s.capture.begin(id, triggerEndUs);
                return true;
            },
            [](void* ctx) -> std::optional<detail::EchoPulse> {
                auto& s = *static_cast<FullChamberEcho*>(ctx);
                if (!s.active) {
                    return std::nullopt;
                }
                if (s.providePulse) {
                    const uint32_t w = distMmToPulseUs(s.distanceMm);
                    const uint64_t rise = s.epoch + 200u;
                    const uint64_t fall = rise + w;
                    if (test_clock::nowUs >= fall) {
                        s.capture.edge(s.token, true, static_cast<uint32_t>(rise),
                                       static_cast<uint32_t>(rise / 1000u));
                        s.capture.edge(s.token, false, static_cast<uint32_t>(fall),
                                       static_cast<uint32_t>(fall / 1000u));
                    }
                }
                return s.capture.snapshot();
            },
            [](void* ctx) -> bool {
                auto& s = *static_cast<FullChamberEcho*>(ctx);
                s.capture.cancel();
                s.active = false;
                return s.stopSucceeds;
            },
        };
    }
};

class ConfigurableStubClassifier final : public IClassifier {
public:
    bool ready = true;
    MaturityCategory nextMaturity = MaturityCategory::Mentah;
    SizeCategory nextSize = SizeCategory::Sedang;
    bool isReady() const override { return ready; }
    const char* modelVersion() const override { return ready ? "SYNTHETIC_QUAL_V2" : nullptr; }
    ClassifierError classify(const FruitMeasurement&, ClassificationResult& out) const override {
        if (!ready) {
            out = {};
            return ClassifierError::ModelNotReady;
        }
        out = {nextMaturity, nextSize, TargetBin::None, BusinessGrade::Unknown, true, "SYNTHETIC_QUAL_V2"};
        return ClassifierError::Ok;
    }
};

struct FullLifecycleRig {
    FullChamberEcho echo;
    ColorSensor color;
    UltrasonicSampler sampler{echo.port()};
    FruitPresenceTracker tracker;
    GateActuator gate;
    SortingActuator guide;
    Display display;
    ConfigurableStubClassifier classifier;
    CaptureSerial serial;
    SortingOutcomePipeline pipeline{serial.port(), EventLoggerConfig{EventLogFormat::CsvRow, 256u, false}};
    FaultSupervisor supervisor;
    NetworkWorkerBridge bridge;
    MonotonicClockPort clock{nullptr, [](void*) { return millis(); }, [](void*) { return micros(); }};
    DisplayClockPort dispClock{nullptr, [](void*) { return micros(); }};
    NetworkTimeService netTime{clock, bridge.wifiPort(), bridge.ntpPort()};
    CloudClient cloudClient{clock, bridge.blynkPort()};
    OfflineRecordQueue offlineQueue;
    OrangeSorter* sorterPtr = nullptr;
    ProductionApplication* appPtr = nullptr;
    CooperativeAcquisition acquisition;
    OrangeSorter sorter;
    ProductionApplication app;

    static AcquisitionControl readAcq(void* ctx) {
        auto* r = static_cast<FullLifecycleRig*>(ctx);
        return (r && r->sorterPtr)
                   ? AcquisitionControl{r->sorterPtr->measurementHold(),
                                        r->sorterPtr->measurementStopRequested()}
                   : AcquisitionControl{};
    }
    static SorterPermission readPerm(void* ctx) {
        auto* r = static_cast<FullLifecycleRig*>(ctx);
        return (r && r->appPtr) ? r->appPtr->effectiveSorterPermission() : SorterPermission{};
    }

    explicit FullLifecycleRig(CalibrationOrigin origin = CalibrationOrigin::Physical)
        : tracker(makePresenceProfile(origin), makePresencePolicy(), 1u, CalibrationOrigin::Physical),
          acquisition(color, sampler, &readAcq, this, CalibrationOrigin::Physical),
          sorter(ProductionBindingTag{}, ProductionSortingBinding{
              buildSorterSensors(sampler, acquisition),
              tracker,
              gate,
              guide,
              classifier,
              makeProfile(origin),
              makePolicy(),
              &readPerm,
              this,
              true,
          }),
          app({
              color, sampler, acquisition, tracker, gate, guide, display, sorter, pipeline,
              supervisor, bridge, netTime, cloudClient, offlineQueue, clock, dispClock,
          }) {
        sorterPtr = &sorter;
        appPtr = &app;
    }

    ProductionReadinessGates readyGates() const {
        ProductionReadinessGates g{};
        g.productionTimingGateClosed = true;
        g.physicalCalibrationVerified = true;
        g.actualModelReady = classifier.isReady();
        g.colorSensorReady = color.initializedWithoutProbe() && !color.batchFault().has_value();
        g.sizeSensorReady = sampler.captureReady();
        g.displayReady = display.isInitialized();
        g.gatePathClear = true;
        g.downstreamClear = true;
        g.presenceDrained = sampler.idle();
        return g;
    }

    bool initAll() {
        const bool c = (color.begin() == ColorSensorError::Ok);
        gIntTcs.startObservation();
        const bool s = (sampler.begin() == SizeSensorError::Ok);
        const bool a = app.begin({});
        return c && s && a;
    }
};

}  // namespace

void test_production_cold_start_fifteen_cycles_three_routes_and_s08_supervision() {
    gIntTcs = {};
    test_clock::virtualTime = true;
    test_clock::nowUs = 100'000u;
    test_clock::waitedUs = 0u;
    test_clock::beforeMicros = nullptr;
    test_servo::reset();
    SimOledPeripheral oledBus;
    SimOledPeripheral::active = &oledBus;
    Wire.peripheral = &handleIntI2c;

    FullLifecycleRig rig(CalibrationOrigin::Physical);
    TEST_ASSERT_TRUE(rig.initAll());
    TEST_ASSERT_TRUE(rig.app.isDisarmed());

    // Passive empty observation while disarmed
    rig.echo.distanceMm = 165.0f;
    for (unsigned i = 0; i < 400u && !(rig.tracker.view(millis()).liveEvidence &&
         rig.tracker.view(millis()).state == PresenceState::Empty); ++i) {
        test_clock::advance(1000u);
        (void)rig.app.tick(rig.readyGates());
    }
    TEST_ASSERT_TRUE(rig.tracker.view(millis()).liveEvidence);
    TEST_ASSERT_TRUE(rig.sampler.cancelCapture());

    // Local start -> sequential cold rehome -> Idle
    TEST_ASSERT_TRUE(rig.app.requestLocalStart(rig.readyGates(), true, false));
    for (unsigned i = 0; i < 2500u && rig.sorter.state() != SystemState::Idle; ++i) {
        test_clock::advance(1000u);
        (void)rig.app.tick(rig.readyGates());
    }
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(SystemState::Idle),
                            static_cast<uint8_t>(rig.sorter.state()));
    TEST_ASSERT_FALSE(rig.supervisor.hasLatchedFault());

    // 15 consecutive cycles across W1/W2/W3
    const MaturityCategory mats[3] = {
        MaturityCategory::Mentah, MaturityCategory::SetengahMatang, MaturityCategory::Matang};
    const TargetBin bins[3] = {
        TargetBin::W1_Mentah, TargetBin::W2_SetengahMatang, TargetBin::W3_Matang};
    for (unsigned c = 0; c < 15u; ++c) {
        rig.classifier.nextMaturity = mats[c % 3u];
        rig.echo.distanceMm = 100.0f;
        bool done = false;
        for (unsigned step = 0; step < 8000u; ++step) {
            test_clock::advance(1000u);
            if (rig.gate.state() == GateState::Open) {
                rig.echo.distanceMm = 165.0f;
            }
            const auto tr = rig.app.tick(rig.readyGates());
            TEST_ASSERT_FALSE(tr.pipelineOrderingViolation);
            TEST_ASSERT_FALSE(rig.supervisor.hasLatchedFault());
            if (tr.outcomeConsumed) {
                done = true;
            }
            if (done && rig.sorter.state() == SystemState::Idle) {
                break;
            }
        }
        TEST_ASSERT_TRUE(done);
        TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(bins[c % 3u]),
                                static_cast<uint8_t>(rig.pipeline.displayView().lastEvent->record.classification.targetBin));
    }
    const auto cnt = rig.pipeline.countersSnapshot();
    TEST_ASSERT_EQUAL_UINT32(5u, cnt.mentahCount);
    TEST_ASSERT_EQUAL_UINT32(5u, cnt.setengahMatangCount);
    TEST_ASSERT_EQUAL_UINT32(5u, cnt.matangCount);

    // S-08: 4 unique bad pings -> count==4 across 30 idle ticks -> 1 good ping resets -> 5 bad pings latch
    rig.echo.providePulse = false;
    uint32_t lastSeen = rig.sampler.lastCapturedPresence() ? rig.sampler.lastCapturedPresence()->pingId : 0u;
    uint32_t badCount = 0u;
    for (unsigned i = 0; i < 1200u && badCount < 4u; ++i) {
        test_clock::advance(1000u);
        (void)rig.app.tick(rig.readyGates());
        if (const auto s = rig.sampler.lastCapturedPresence(); s && s->pingId != lastSeen) {
            lastSeen = s->pingId;
            if (s->status == SizeSensorError::EchoTimeout) {
                ++badCount;
            }
        }
    }
    for (unsigned i = 0; i < 30u; ++i) {
        test_clock::advance(1000u);
        (void)rig.app.tick(rig.readyGates());
    }
    TEST_ASSERT_EQUAL_UINT8(4u, rig.supervisor.snapshot().consecutiveBadEchoCount);
    TEST_ASSERT_FALSE(rig.supervisor.hasLatchedFault());

    rig.echo.providePulse = true;
    for (unsigned i = 0; i < 200u && rig.supervisor.snapshot().consecutiveBadEchoCount != 0u; ++i) {
        test_clock::advance(1000u);
        (void)rig.app.tick(rig.readyGates());
    }
    TEST_ASSERT_EQUAL_UINT8(0u, rig.supervisor.snapshot().consecutiveBadEchoCount);

    rig.echo.providePulse = false;
    for (unsigned i = 0; i < 1500u && !rig.supervisor.hasLatchedFault(); ++i) {
        test_clock::advance(1000u);
        (void)rig.app.tick(rig.readyGates());
    }
    TEST_ASSERT_TRUE(rig.supervisor.hasLatchedFault());
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(FailureCode::AmbiguousPresence),
                            static_cast<uint8_t>(rig.supervisor.snapshot().activeCode));
    TEST_ASSERT_TRUE(rig.app.isDisarmed());
}

void test_production_s08_cleanup_size_fault_and_local_recovery() {
    gIntTcs = {};
    test_clock::virtualTime = true;
    test_clock::nowUs = 100'000u;
    test_clock::waitedUs = 0u;
    test_clock::beforeMicros = nullptr;
    test_servo::reset();
    SimOledPeripheral oledBus;
    SimOledPeripheral::active = &oledBus;
    Wire.peripheral = &handleIntI2c;

    // Cleanup failure propagates directly to FaultSupervisor as CleanupFailed
    FullLifecycleRig rig(CalibrationOrigin::Physical);
    TEST_ASSERT_TRUE(rig.initAll());
    rig.echo.stopSucceeds = false;
    for (unsigned i = 0; i < 300u && !rig.supervisor.hasLatchedFault(); ++i) {
        test_clock::advance(1000u);
        (void)rig.app.tick(rig.readyGates());
    }
    TEST_ASSERT_TRUE(rig.supervisor.hasLatchedFault());
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(FailureCode::CleanupFailed),
                            static_cast<uint8_t>(rig.supervisor.snapshot().activeCode));

    // Re-init sampler cleanly, collect empty evidence, verify acknowledgeFault=false rejected, true accepted!
    rig.echo.stopSucceeds = true;
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(SizeSensorError::Ok),
                            static_cast<uint8_t>(rig.sampler.begin()));
    rig.echo.distanceMm = 165.0f;
    for (unsigned i = 0; i < 400u && !(rig.tracker.view(millis()).liveEvidence &&
         rig.tracker.view(millis()).state == PresenceState::Empty); ++i) {
        test_clock::advance(1000u);
        (void)rig.app.tick(rig.readyGates());
    }
    TEST_ASSERT_TRUE(rig.sampler.cancelCapture());
    TEST_ASSERT_FALSE(rig.app.requestLocalStart(rig.readyGates(), true, false));
    TEST_ASSERT_TRUE(rig.app.requestLocalStart(rig.readyGates(), true, true));
    for (unsigned i = 0; i < 2500u && rig.sorter.state() != SystemState::Idle; ++i) {
        test_clock::advance(1000u);
        (void)rig.app.tick(rig.readyGates());
    }
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(SystemState::Idle),
                            static_cast<uint8_t>(rig.sorter.state()));
    TEST_ASSERT_FALSE(rig.supervisor.hasLatchedFault());
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_production_binding_and_app_fail_closed_disarmed_when_gates_open);
    RUN_TEST(test_end_to_end_lockstep_online_offline_replay_incremental_oled_and_remote_pause);
    RUN_TEST(test_network_state_gate_and_fault_oled_projection_and_remote_bypass_block);
    RUN_TEST(test_post_tick_sorter_state_is_propagated_immediately_to_live_status);
    RUN_TEST(test_production_cold_start_fifteen_cycles_three_routes_and_s08_supervision);
    RUN_TEST(test_production_s08_cleanup_size_fault_and_local_recovery);
    return UNITY_END();
}
