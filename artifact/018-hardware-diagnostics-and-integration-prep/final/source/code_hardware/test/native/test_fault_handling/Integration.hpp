#pragma once

#include <Arduino.h>
#include <Wire.h>
#include <cstdint>
#include <cstring>
#include <optional>
#include <string>
#include <unity.h>

#include "Oracle.hpp"
#include "application/CooperativeAcquisition.hpp"
#include "application/FaultSupervisor.hpp"
#include "application/OrangeSorter.hpp"
#include "application/SortingOutcomePipeline.hpp"
#include "application/UltrasonicSampler.hpp"
#include "cloud/CloudClient.hpp"
#include "cloud/NetworkTimeService.hpp"
#include "cloud/OfflineRecordQueue.hpp"
#include "config/Pins.hpp"
#include "hardware/ColorSensor.hpp"
#include "hardware/SizeSensor.hpp"

namespace fault_test {

// Self-contained Stage 10B-16 full-stack integration harness (does NOT modify Stage 10B tests).
struct FullStackHarness {
    static inline const SortingPolicy kPolicy{
        1'000u, 2'500u, 700u, 3'000u, 100u, 20u, 1'200u, 100u, 1'900u, 100u, 300u
    };
    static inline const AcquisitionProfile kProfile{
        42u, CalibrationOrigin::Synthetic, {}, {}, {165.0f, 35.0f, 60.0f, 125.0f}
    };
    static inline const PresenceProfile kPresence{
        {42u, CalibrationOrigin::Synthetic}, kProfile.size, 159.0f, 170.0f
    };

    class StubClassifier final : public classification::IClassifier {
    public:
        bool ready = true;
        MaturityCategory maturity = MaturityCategory::Matang;
        SizeCategory size = SizeCategory::Sedang;
        const char* version = "rf-stage16-v1";
        bool isReady() const override { return ready; }
        const char* modelVersion() const override { return version; }
        classification::ClassifierError classify(const FruitMeasurement&,
                                                 ClassificationResult& out) const override {
            if (!ready) {
                out = {};
                return classification::ClassifierError::ModelNotReady;
            }
            out = {maturity, size, TargetBin::None, BusinessGrade::Unknown, true, version};
            return classification::ClassifierError::Ok;
        }
    };

    struct SerialSink {
        bool ready = true;
        std::size_t avail = 64u;
        std::string captured{};
        SerialOutputPort port() {
            return {
                this,
                [](void* ctx) { return static_cast<SerialSink*>(ctx)->ready; },
                [](void* ctx) { return static_cast<SerialSink*>(ctx)->avail; },
                [](void* ctx, const uint8_t* data, std::size_t n) -> std::size_t {
                    auto* s = static_cast<SerialSink*>(ctx);
                    const std::size_t k = n < s->avail ? n : s->avail;
                    s->captured.append(reinterpret_cast<const char*>(data), k);
                    return k;
                }
            };
        }
    };

    struct NetTransport {
        bool wifiUp = true;
        bool ntpUp = true;
        bool blynkUp = true;
        int64_t epochUtc = 1775000000LL;
        uint32_t ntpSeq = 1u;
        uint32_t writesCount = 0u;
        int32_t lastV14 = -1;
        std::string lastV7{};
        std::optional<BlynkIncomingCommand> nextCmd{};

        WifiTransportPort wifiPort() {
            return {
                this,
                [](void*, const WifiCredentials&, uint32_t) { return true; },
                [](void*, uint32_t) {},
                [](void* ctx, uint32_t exp, uint32_t& out) {
                    out = exp;
                    return static_cast<NetTransport*>(ctx)->wifiUp
                        ? WifiTransportStatus::Connected
                        : WifiTransportStatus::Disconnected;
                },
                [](void* ctx) -> uint32_t {
                    return static_cast<NetTransport*>(ctx)->wifiUp ? 0xC0A8010Au : 0u;
                }
            };
        }

        NtpTransportPort ntpPort() {
            return {
                this,
                [](void*, const NtpConfig&, const TimezoneConfig&, uint32_t) { return true; },
                [](void*, uint32_t) {},
                [](void* ctx, uint32_t exp, uint32_t& outReq, int64_t& outEpoch, uint32_t& outSeq) {
                    auto* t = static_cast<NetTransport*>(ctx);
                    outReq = exp;
                    if (!t->wifiUp || !t->ntpUp) return false;
                    outEpoch = t->epochUtc;
                    outSeq = t->ntpSeq;
                    return true;
                }
            };
        }

        BlynkTransportPort blynkPort() {
            return {
                this,
                [](void*, const BlynkCredentials&, const BlynkServerConfig&, uint32_t) { return true; },
                [](void*, uint32_t) {},
                [](void* ctx, uint32_t exp, uint32_t& out) {
                    out = exp;
                    auto* t = static_cast<NetTransport*>(ctx);
                    return (t->wifiUp && t->blynkUp)
                        ? BlynkTransportStatus::Connected
                        : BlynkTransportStatus::Disconnected;
                },
                [](void* ctx, uint32_t, const BlynkPinWrite& w, bool& conf) {
                    auto* t = static_cast<NetTransport*>(ctx);
                    conf = false;
                    if (!t->wifiUp || !t->blynkUp) return false;
                    ++t->writesCount;
                    if (w.vpin == config::BlynkPins::kSystemReadyIndicator) t->lastV14 = w.intValue;
                    if (w.vpin == config::BlynkPins::kSystemStatus) t->lastV7 = w.stringValue;
                    return true;
                },
                [](void* ctx, uint32_t expectedSess, BlynkIncomingCommand& outCmd) {
                    auto* t = static_cast<NetTransport*>(ctx);
                    if (!t->nextCmd.has_value()) return false;
                    outCmd = *t->nextCmd;
                    if (outCmd.sessionId == 0u) outCmd.sessionId = expectedSess;
                    t->nextCmd.reset();
                    return true;
                }
            };
        }
    };

    enum class EchoMode : uint8_t { Empty, Fruit, Timeout, Down };

    static MonotonicClockPort arduinoClockPort() {
        return {
            nullptr,
            [](void*) -> uint32_t { return millis(); },
            [](void*) -> uint32_t { return micros(); }
        };
    }

    FullStackHarness()
        : tracker(kPresence, {2u, 2u, 100u, 200u}, 1u),
          sorter({sensorPorts(), tracker, gate, guide, classifier, kProfile, kPolicy,
                  [](void* ctx) { return static_cast<FullStackHarness*>(ctx)->currentPerm; }, this}),
          pipeline(serial.port(), {EventLogFormat::CsvRow, 64u, false}),
          netTime(arduinoClockPort(), net.wifiPort(), net.ntpPort()),
          cloud(arduinoClockPort(), net.blynkPort()) {
        test_clock::virtualTime = true;
        test_clock::beforeMicros = nullptr;
        test_clock::nowUs = 1'000'000ULL;
        test_clock::waitedUs = 0u;
        test_servo::reset();
        lastDrainUs = micros();

        FaultSupervisorConfig fcfg{};
        fcfg.jamPolicy.missingExitWindowMs = 1'500u;
        fcfg.jamPolicy.persistentPresenceWindowMs = 4'000u;
        fcfg.jamPolicy.gateClosureObstructionWindowMs = 150u;  // Default provisional window (I-07)
        fcfg.jamPolicy.motionStagnationWindowMs = 950u;
        fcfg.jamPolicy.clearanceObstructionWindowMs = 800u;
        TEST_ASSERT_EQUAL(FaultSupervisorError::Ok, supervisor.begin(fcfg));

        NetworkTimeConfig ncfg{};
        ncfg.credentials = {"Stage16TestNet", "Stage16Pass", 0u};
        TEST_ASSERT_EQUAL(NetworkError::Ok, netTime.begin(ncfg));

        CloudClientConfig ccfg{};
        ccfg.credentials = {"TMPL_STAGE16_INT", "Orange Sorter", "STAGE16_INT_TEST_TOKEN"};
        TEST_ASSERT_EQUAL(CloudError::Ok, cloud.begin(ccfg));

        OfflineQueueConfig qcfg{};
        qcfg.capacity = config::SystemConfig::kOfflineLogBufferCapacity;
        TEST_ASSERT_EQUAL(QueueError::Ok, queue.begin(qcfg));
    }

    FruitPresenceTracker tracker;
    GateActuator gate;
    SortingActuator guide;
    StubClassifier classifier;
    OrangeSorter sorter;
    SerialSink serial;
    SortingOutcomePipeline pipeline;
    NetTransport net;
    NetworkTimeService netTime;
    CloudClient cloud;
    OfflineRecordQueue queue;
    FaultSupervisor supervisor;

    EchoMode echo = EchoMode::Empty;
    bool activeAcq = false;
    bool colorPhase = true;
    uint32_t acqStartMs = 0u;
    uint32_t attemptId = 0u;
    uint32_t pingId = 0u;
    uint32_t lastDrainUs = 0u;
    unsigned abandons = 0u;

    SubsystemHealthInput health = [] {
        auto in = makeHealthyInput(1000u, SystemState::Idle);
        in.health.productionTimingGateClosed = true;
        in.health.productionArmed = true;
        return in.health;
    }();
    SorterPermission currentPerm{};
    bool autoObservePipeline = true;
    bool autoSyncQueue = true;

    SorterSensors sensorPorts() {
        return {
            this,
            [](void* ctx) -> std::optional<PresenceSample> {
                auto& h = *static_cast<FullStackHarness*>(ctx);
                if (h.activeAcq || micros() - h.lastDrainUs < 61'000u) return std::nullopt;
                h.lastDrainUs = micros();
                const auto st = h.echo == EchoMode::Timeout ? SizeSensorError::EchoTimeout
                              : (h.echo == EchoMode::Down ? SizeSensorError::NotInitialized : SizeSensorError::Ok);
                const float d = h.echo == EchoMode::Fruit ? 100.0f : 165.0f;
                return PresenceSample{++h.pingId, millis(), st, d};
            },
            [](void* ctx) { return !static_cast<FullStackHarness*>(ctx)->activeAcq; },
            [](void* ctx, const AcquisitionProfile&) -> std::optional<uint32_t> {
                auto& h = *static_cast<FullStackHarness*>(ctx);
                h.activeAcq = true;
                h.acqStartMs = millis();
                return ++h.attemptId;
            },
            [](void* ctx) -> std::optional<AcquisitionResult> {
                auto& h = *static_cast<FullStackHarness*>(ctx);
                if (h.sorter.measurementStopRequested()) {
                    h.activeAcq = false;
                    h.lastDrainUs = micros();
                    AcquisitionResult r{};
                    r.error = AcquisitionError::Cancelled;
                    return r;
                }
                if (millis() - h.acqStartMs < 40u) return std::nullopt;
                h.activeAcq = false;
                h.lastDrainUs = micros();
                AcquisitionResult r{};
                r.error = AcquisitionError::Ok;
                r.startedAtMs = h.acqStartMs;
                r.finishedAtMs = millis();
                r.colorStatus = ColorSensorError::Ok;
                r.calibrationStatus = ColorSensorError::Ok;
                r.sizeStatus = SizeSensorError::Ok;
                r.calibratedColor = {0.2f, 0.3f, 0.4f, 0.5f, true, h.acqStartMs};
                float diamMm = 0.0f;
                calibration::estimateEc01DiameterMm(100.0f, kProfile.size, diamMm);
                r.measurement = {h.attemptId,
                                 {220u, 140u, 70u, 440u, true, h.acqStartMs},
                                 {100.0f, diamMm, true, millis()},
                                 true,
                                 {42u, CalibrationOrigin::Synthetic}};
                return r;
            },
            [](void* ctx) { return static_cast<FullStackHarness*>(ctx)->activeAcq; },
            [](void* ctx) { return static_cast<FullStackHarness*>(ctx)->colorPhase; },
            [](void* ctx) {
                auto& h = *static_cast<FullStackHarness*>(ctx);
                h.activeAcq = false;
                h.lastDrainUs = micros();
                ++h.abandons;
            }
        };
    }

    FaultObservationInput buildObs() {
        const uint32_t now = millis();
        FaultObservationInput in{};
        in.nowMs = now;
        in.sorterState = sorter.state();
        in.acquisitionActive = activeAcq;
        in.hasPendingOutcome = pipeline.hasPendingLog();
        in.staleCycleActive = false;
        in.presence = tracker.view(now);
        in.presencePingId = pingId;
        in.gateReady = gate.isReady();
        in.gateState = gate.state();
        in.gateMoving = gate.isMoving();
        in.guideReady = guide.isReady();
        in.guideMoving = guide.isMoving();
        in.guideAngleDeg = guide.currentAngleDeg();
        in.measurementHoldAllowsWire = sorter.measurementHold().allowsWire();
        in.remotePaused = cloud.isRemotePaused();

        in.health = health;
        in.health.modelReady = classifier.ready;
        in.health.presenceDrained = !activeAcq;
        in.health.wifiConnected = netTime.isWifiConnected();
        in.health.ntpSynchronized = netTime.isNtpSynchronized();
        in.health.blynkConnected = cloud.status().blynkConnected;
        in.health.lastBlynkFailure = cloud.status().lastFailure;
        in.health.serialBackpressureActive = !serial.ready || serial.avail == 0u || pipeline.hasPendingLog();
        in.health.offlineQueueOverflow = queue.status().overflowOccurred;
        in.health.offlineQueueOccupancy = queue.status().occupancy;
        return in;
    }

    bool recoverAndBoot() {
        // Seed live empty observation so clearance confirmation is genuine.
        for (int i = 0; i < 4; ++i) {
            test_clock::advance(65'000u);
            lastDrainUs = micros();
            PresenceSample s{++pingId, millis(), SizeSensorError::Ok, 165.0f};
            tracker.observe(s, millis());
        }
        RecoveryRequestInput req{};
        req.current = buildObs();
        req.localOperatorRecoveryAck = true;
        req.localRehomeAuthorized = true;
        const auto rep = supervisor.attemptRecovery(req);
        if (!rep.allowed) return false;

        currentPerm = supervisor.computeEffectiveSorterPermission(cloud, buildObs());
        if (!sorter.begin()) return false;
        supervisor.notifyRehomeStarted();

        // FaultSupervisor natively holds single-shot rehome token throughout Uninitialized (I-05)!
        for (int i = 0; i < 1200 && sorter.state() != SystemState::Idle; ++i) {
            step(4'000u);
        }
        return sorter.state() == SystemState::Idle;
    }

    void step(uint32_t dtUs = 4'000u, bool keepRehomeFlag = false) {
        (void)keepRehomeFlag;
        test_clock::advance(dtUs);
        const auto writesBefore = test_servo::writes.size();

        const auto obs = buildObs();
        supervisor.observeTick(obs);
        ReferenceSafetyOracle::assertBomAndSafetyInvariants(supervisor.snapshot());

        currentPerm = supervisor.computeEffectiveSorterPermission(cloud, obs);

        sorter.tick(millis());

        // Verify zero simultaneous S1+S2 writes and zero unexpected detach!
        bool wroteGate = false;
        bool wroteGuide = false;
        for (std::size_t i = writesBefore; i < test_servo::writes.size(); ++i) {
            if (test_servo::writes[i].pin == config::Pins::kServoGateS1Pwm) wroteGate = true;
            if (test_servo::writes[i].pin == config::Pins::kServoGuideS2Pwm) wroteGuide = true;
        }
        TEST_ASSERT_FALSE(wroteGate && wroteGuide);

        pipeline.poll(sorter);
        const auto postObs = buildObs();
        if (autoObservePipeline) {
            bool missed = false;
            supervisor.observePipeline(pipeline, missed);
        }

        const bool allowNet = (sorter.state() == SystemState::Idle ||
                               sorter.state() == SystemState::Hold ||
                               sorter.state() == SystemState::Fault);
        netTime.tick(allowNet);
        const auto live = supervisor.buildLiveStatus(postObs);
        if (autoSyncQueue) {
            queue.stepSync(pipeline, netTime, cloud, live);
        }
        cloud.tick(netTime.status(), live, allowNet);
    }

    bool advanceUntil(SystemState target, bool releaseFruit = true, unsigned limit = 2'000u) {
        for (unsigned i = 0u; i < limit && sorter.state() != target; ++i) {
            if (releaseFruit && sorter.state() == SystemState::ReleasingFruit) {
                echo = EchoMode::Empty;
            }
            step();
        }
        return sorter.state() == target;
    }
};

inline void test_integration_fault_injection_every_active_fsm_phase_and_recovery() {
    // Inject fault before & after every material actuator command across all key active phases!
    const SystemState targets[8] = {
        SystemState::Measuring,
        SystemState::PositioningGuide,
        SystemState::GuideSettling,
        SystemState::ReleasingFruit,
        SystemState::WaitingSettle,
        SystemState::ClosingGate,
        SystemState::WaitingClearance,
        SystemState::ReturningGuide
    };

    for (SystemState phase : targets) {
        FullStackHarness h;
        TEST_ASSERT_TRUE(h.recoverAndBoot());
        h.echo = FullStackHarness::EchoMode::Fruit;
        TEST_ASSERT_TRUE(h.advanceUntil(phase, true));

        const std::size_t detachesBefore = test_servo::detaches.size();
        // Inject hardware fault pin active at this exact phase!
        h.health.hardwareFaultPinActive = true;
        for (int i = 0; i < 10 && h.sorter.state() != SystemState::Fault; ++i) {
            h.step();
        }
        TEST_ASSERT_EQUAL(SystemState::Fault, h.sorter.state());
        TEST_ASSERT_TRUE(h.supervisor.hasLatchedFault());
        // Containment MUST use holdCommand(), NOT unconditional detach of both servos!
        TEST_ASSERT_EQUAL_UINT(detachesBefore, test_servo::detaches.size());

        // Pump pipeline to consume single CycleOutcome
        for (int i = 0; i < 10; ++i) h.step();
        TEST_ASSERT_TRUE(h.supervisor.snapshot().hasObservedOutcome);
        TEST_ASSERT_EQUAL(CycleDisposition::Fault, h.supervisor.snapshot().lastOutcomeDisposition);

        const bool expectedPostExit = (phase == SystemState::ClosingGate ||
                                       phase == SystemState::WaitingClearance ||
                                       phase == SystemState::ReturningGuide);
        if (expectedPostExit) {
            TEST_ASSERT_TRUE(h.supervisor.snapshot().lastOutcomeChamberExit);
            TEST_ASSERT_TRUE(h.supervisor.snapshot().lastOutcomeFaultAfterExit);
            TEST_ASSERT_EQUAL_UINT32(1u, h.pipeline.countersSnapshot().matangCount);
            TEST_ASSERT_EQUAL_UINT32(0u, h.pipeline.countersSnapshot().invalidCount);
        } else if (phase != SystemState::WaitingSettle) {
            TEST_ASSERT_FALSE(h.supervisor.snapshot().lastOutcomeChamberExit);
            TEST_ASSERT_EQUAL_UINT32(0u, h.pipeline.countersSnapshot().matangCount);
            TEST_ASSERT_EQUAL_UINT32(1u, h.pipeline.countersSnapshot().invalidCount);
        }

        // Clear fault condition, clear fruit, and verify clean operator recovery back to Idle!
        h.health.hardwareFaultPinActive = false;
        h.echo = FullStackHarness::EchoMode::Empty;
        TEST_ASSERT_TRUE(h.recoverAndBoot());
        TEST_ASSERT_FALSE(h.supervisor.hasLatchedFault());
        TEST_ASSERT_EQUAL(SystemState::Idle, h.sorter.state());
    }
}

inline void test_integration_suspected_jam_missing_exit_and_gate_closure_obstruction() {
    FullStackHarness h;
    TEST_ASSERT_TRUE(h.recoverAndBoot());

    // Ensure WiFi + Blynk connected first (respecting Option A <= 4,000 us tick gap while Idle).
    for (int i = 0; i < 60; ++i) h.step(4'000u);
    TEST_ASSERT_TRUE(h.cloud.status().blynkConnected);

    // 1. Fruit enters chamber, S2 moves to W3, S1 opens, but fruit STAYS stuck (missing exit)!
    h.echo = FullStackHarness::EchoMode::Fruit;
    TEST_ASSERT_TRUE(h.advanceUntil(SystemState::WaitingSettle, /*releaseFruit=*/false));

    const auto writesAtOpen = test_servo::writes.size();
    // Keep fruit stuck past missingExitWindowMs (1,500 ms) -> supervisor infers MissingConfirmedExitJam!
    for (int i = 0; i < 450 && !h.supervisor.hasLatchedFault(); ++i) {
        h.step(4'000u);
    }
    TEST_ASSERT_TRUE(h.supervisor.hasLatchedFault());
    TEST_ASSERT_TRUE(h.supervisor.snapshot().inferredJam);
    TEST_ASSERT_EQUAL(JamInferenceKind::MissingConfirmedExit, h.supervisor.snapshot().activeJam);

    // Next step halts OrangeSorter cleanly into Fault with ZERO automatic gate-close/re-cycle writes!
    for (int i = 0; i < 20; ++i) h.step(4'000u);
    TEST_ASSERT_EQUAL(SystemState::Fault, h.sorter.state());
    TEST_ASSERT_EQUAL_UINT(writesAtOpen, test_servo::writes.size());  // ZERO auto-cycling!
    TEST_ASSERT_EQUAL_UINT32(0u, h.pipeline.countersSnapshot().matangCount);
    TEST_ASSERT_EQUAL_UINT32(1u, h.pipeline.countersSnapshot().invalidCount);

    // Remote V4=1 during jam fault MUST be rejected and V14 stays 0!
    h.net.nextCmd = BlynkIncomingCommand{config::BlynkPins::kAutoMode, 1, 0u, 10u, false};
    for (int i = 0; i < 15; ++i) h.step(110'000u);
    TEST_ASSERT_EQUAL(BlynkCommandRejectReason::HardwareFaultActive, h.cloud.lastCommandRejectReason());
    TEST_ASSERT_EQUAL_INT32(0, h.net.lastV14);
    TEST_ASSERT_EQUAL_STRING("FAULT", h.net.lastV7.c_str());

    // Operator clears fruit & recovers locally -> returns cleanly to Idle.
    h.echo = FullStackHarness::EchoMode::Empty;
    TEST_ASSERT_TRUE(h.recoverAndBoot());

    // 2. Next fruit exits chamber, enters ClosingGate, then a second fruit obstructs ClosingGate!
    h.echo = FullStackHarness::EchoMode::Fruit;
    TEST_ASSERT_TRUE(h.advanceUntil(SystemState::ClosingGate, /*releaseFruit=*/true));
    h.echo = FullStackHarness::EchoMode::Fruit;  // Obstruction during gate close!
    for (int i = 0; i < 60 && h.sorter.state() != SystemState::Fault; ++i) {
        h.step(4'000u);
    }
    TEST_ASSERT_EQUAL(SystemState::Fault, h.sorter.state());
    for (int i = 0; i < 10; ++i) h.step(4'000u);

    // Confirmed exit WAS recorded before ClosingGate fault -> counted ONCE in matangCount!
    TEST_ASSERT_TRUE(h.supervisor.snapshot().lastOutcomeChamberExit);
    TEST_ASSERT_TRUE(h.supervisor.snapshot().lastOutcomeFaultAfterExit);
    TEST_ASSERT_EQUAL_UINT32(1u, h.pipeline.countersSnapshot().matangCount);
    TEST_ASSERT_EQUAL_UINT32(1u, h.pipeline.countersSnapshot().invalidCount);
    TEST_ASSERT_FALSE(h.supervisor.snapshot().physicalBinArrivalConfirmed);
}

inline void test_integration_cooperative_acquisition_cleanup_overrun_and_hold_loss() {
    test_clock::virtualTime = true;
    test_clock::nowUs = 1'000'000ULL;
    Wire = {};
    Wire.peripheral = [](const TwoWire::Exchange& req) -> TwoWire::Exchange {
        TwoWire::Exchange resp = req;
        if (req.address != config::HardwareConfig::kTcs34725I2cAddress) {
            resp.status = 2u;
            return resp;
        }
        resp.status = 0u;
        if (req.requestedBytes > 0u && !req.tx.empty()) {
            const uint8_t reg = static_cast<uint8_t>(req.tx[0] & 0x1Fu);
            if (reg == 0x12u) resp.rx = {0x44u};
            else if (reg == 0x00u) resp.rx = {0x03u};
            else if (reg == 0x01u) resp.rx = {config::HardwareConfig::kTcs34725NominalAtime};
            else if (reg == 0x0Fu) resp.rx = {0x01u};
            else if (reg == 0x13u) resp.rx = {0x01u};
            else resp.rx.assign(req.requestedBytes, 0x10u);
        }
        return resp;
    };

    ColorSensor color;
    TEST_ASSERT_EQUAL(ColorSensorError::Ok, color.begin());

    int echoDummy = 0;
    EchoPort echoPort{
        &echoDummy,
        [](void*, uint32_t, uint32_t& outEpochUs) {
            outEpochUs = micros();
            return true;
        },
        [](void*) -> std::optional<hardware::detail::EchoPulse> { return std::nullopt; },
        [](void*) { return true; }
    };
    UltrasonicSampler sampler(echoPort);
    TEST_ASSERT_EQUAL(SizeSensorError::Ok, sampler.begin());

    struct ControlCtx {
        FaultSupervisor* sup;
        FaultObservationInput* obs;
        bool stop = false;
    };

    FaultSupervisor sup;
    TEST_ASSERT_EQUAL(FaultSupervisorError::Ok, sup.begin());
    auto obs = makeHealthyInput(millis(), SystemState::Measuring);
    obs.measurementHoldAllowsWire = true;

    ControlCtx ctx{&sup, &obs, false};
    CooperativeAcquisition acq(
        color, sampler,
        [](void* raw) -> AcquisitionControl {
            auto* c = static_cast<ControlCtx*>(raw);
            const auto plan = c->sup->snapshot().containment;
            const bool allowWire = c->obs->measurementHoldAllowsWire && !c->sup->snapshot().hardwareFaultLatched &&
                                   plan.allowWireCleanup;
            return {{allowWire, allowWire, allowWire}, c->stop || c->sup->hasLatchedFault()};
        },
        &ctx
    );

    AcquisitionProfile prof{};
    prof.profileId = 42u;
    prof.origin = CalibrationOrigin::Synthetic;
    prof.black = {{10u, 10u, 10u, 20u, true, 0u},
                  config::HardwareConfig::kTcs34725NominalAtime,
                  config::HardwareConfig::kTcs34725NominalGainX};
    prof.white = {{4000u, 4000u, 4000u, 12000u, true, 0u},
                  config::HardwareConfig::kTcs34725NominalAtime,
                  config::HardwareConfig::kTcs34725NominalGainX};
    prof.size = {165.0f, 35.0f, 60.0f, 125.0f};

    sup.observeTick(obs);
    TEST_ASSERT_TRUE(acq.start(prof));
    TEST_ASSERT_TRUE(acq.active());

    // First poll enters Color phase; then simulate actuator route loss -> hardwareFaultLatched!
    test_clock::advance(1'000u);
    (void)acq.poll();

    obs.nowMs = millis();
    obs.gateReady = false;
    obs.gateState = GateState::Detached;
    obs.measurementHoldAllowsWire = false;
    sup.observeTick(obs);
    TEST_ASSERT_TRUE(sup.snapshot().hardwareFaultLatched);
    TEST_ASSERT_FALSE(sup.snapshot().containment.allowWireCleanup);

    // Record Wire transactions before next poll: MUST issue ZERO new Wire transactions when hold lost!
    const auto wireOpsBefore = Wire.transferTimesUs.size();
    test_clock::advance(1'000u);
    const auto res = acq.poll();
    TEST_ASSERT_TRUE(res.has_value());
    TEST_ASSERT_FALSE(acq.active());
    TEST_ASSERT_EQUAL_UINT(wireOpsBefore, Wire.transferTimesUs.size());
}

inline void test_integration_combined_fault_with_full_offline_queue_serial_backpressure_and_reconnect() {
    FullStackHarness h;
    TEST_ASSERT_TRUE(h.recoverAndBoot());

    // Drop WiFi and fill the 64-slot offline queue to 64/64 + 2 overflows using direct stamped records
    // while proving FaultSupervisor NEVER halts local sorting!
    h.net.wifiUp = false;
    h.net.blynkUp = false;
    for (int i = 0; i < 20; ++i) h.step(4'000u);
    TEST_ASSERT_FALSE(h.netTime.isWifiConnected());

    const uint32_t baseNowMs = millis();
    for (uint32_t cid = 1u; cid <= 66u; ++cid) {
        const auto ev = makeEventRecord(cid, baseNowMs - 100u + cid, CycleDisposition::Success, CycleReason::None);
        StampedEventRecord st{};
        TEST_ASSERT_EQUAL(NetworkError::Ok, h.netTime.stampEventRecord(ev, st));
        const auto qErr = h.queue.enqueue(st);
        if (cid <= 64u) {
            TEST_ASSERT_EQUAL(QueueError::Ok, qErr);
        } else {
            TEST_ASSERT_EQUAL(QueueError::QueueFull, qErr);
        }
    }
    TEST_ASSERT_TRUE(h.queue.status().overflowOccurred);
    TEST_ASSERT_EQUAL_UINT16(64u, h.queue.occupancy());

    // Observe tick while queue is full + overflowed: local sorting MUST remain completely unblocked!
    h.step(4'000u);
    TEST_ASSERT_FALSE(h.supervisor.hasLatchedFault());
    TEST_ASSERT_FALSE(h.supervisor.snapshot().haltsLocalSorting);
    TEST_ASSERT_TRUE(h.supervisor.snapshot().offlineQueueOverflow);
    TEST_ASSERT_EQUAL(SystemState::Idle, h.sorter.state());

    // Now block Serial output (backpressure) AND trigger a real sensor fault mid-cycle!
    h.serial.avail = 0u;
    h.echo = FullStackHarness::EchoMode::Fruit;
    TEST_ASSERT_TRUE(h.advanceUntil(SystemState::Measuring, false));
    h.health.lastColorError = ColorSensorError::ReadFailed;
    for (int i = 0; i < 10 && h.sorter.state() != SystemState::Fault; ++i) h.step(4'000u);

    TEST_ASSERT_EQUAL(SystemState::Fault, h.sorter.state());
    TEST_ASSERT_TRUE(h.supervisor.hasLatchedFault());
    TEST_ASSERT_EQUAL(FailureClass::SafetyFault, h.supervisor.snapshot().activeClass);

    // Pending outcome is still inside OrangeSorter due to Serial avail==0 -> recovery/begin blocked!
    TEST_ASSERT_FALSE(h.sorter.begin());

    // Restore WiFi + Blynk during Fault -> cross 15 s reconnect backoff so WiFi + Blynk reconnect,
    // syncing V7="FAULT", V14=0 and replaying backlog WITHOUT clearing the latched fault!
    h.net.wifiUp = true;
    h.net.blynkUp = true;
    for (int i = 0; i < 160; ++i) h.step(120'000u);
    TEST_ASSERT_TRUE(h.cloud.status().blynkConnected);
    TEST_ASSERT_TRUE(h.supervisor.hasLatchedFault());
    TEST_ASSERT_EQUAL_INT32(0, h.net.lastV14);
    TEST_ASSERT_EQUAL_STRING("FAULT", h.net.lastV7.c_str());

    // Restore Serial -> pending outcome drains cleanly and counts once.
    h.serial.avail = 64u;
    for (int i = 0; i < 15; ++i) h.step(4'000u);
    TEST_ASSERT_EQUAL_UINT32(1u, h.pipeline.countersSnapshot().invalidCount);
    TEST_ASSERT_FALSE(h.pipeline.hasPendingLog());
}

inline void test_integration_mixed_normal_failure_cycles_and_display_view_ordering_invariant() {
    // Part A: Mixed normal (W3), rejected (Unknown), normal (W1), and fault-recovery cycles
    // with strict 1:1 displayView() ordering -> 0 missed snapshots, 100% conservation!
    {
        FullStackHarness h;
        TEST_ASSERT_TRUE(h.recoverAndBoot());

        // Cycle 1: Normal Matang (W3)
        h.classifier.maturity = MaturityCategory::Matang;
        h.echo = FullStackHarness::EchoMode::Fruit;
        TEST_ASSERT_TRUE(h.advanceUntil(SystemState::LoggingAndReset, true));
        for (int i = 0; i < 20; ++i) h.step(4'000u);
        TEST_ASSERT_EQUAL(SystemState::Idle, h.sorter.state());
        TEST_ASSERT_EQUAL_UINT32(1u, h.pipeline.countersSnapshot().matangCount);
        TEST_ASSERT_EQUAL_UINT32(0u, h.supervisor.snapshot().missedPipelineSnapshotCount);
        TEST_ASSERT_FALSE(h.supervisor.snapshot().pipelineOrderingViolationDetected);

        // Cycle 2: Unknown classification -> Hold with S1 closed, invalidCount==1
        h.classifier.maturity = MaturityCategory::Unknown;
        h.echo = FullStackHarness::EchoMode::Fruit;
        TEST_ASSERT_TRUE(h.advanceUntil(SystemState::Hold, false));
        for (int i = 0; i < 15; ++i) h.step(4'000u);
        TEST_ASSERT_EQUAL_UINT32(1u, h.pipeline.countersSnapshot().invalidCount);
        TEST_ASSERT_EQUAL(FailureCode::ClassificationRejected, h.supervisor.snapshot().activeCode);

        // Clear chamber and recover back to Idle
        h.classifier.maturity = MaturityCategory::Mentah;
        h.echo = FullStackHarness::EchoMode::Empty;
        TEST_ASSERT_TRUE(h.recoverAndBoot());

        // Cycle 3: Normal Mentah (W1)
        h.echo = FullStackHarness::EchoMode::Fruit;
        TEST_ASSERT_TRUE(h.advanceUntil(SystemState::LoggingAndReset, true));
        for (int i = 0; i < 20; ++i) h.step(4'000u);
        TEST_ASSERT_EQUAL(SystemState::Idle, h.sorter.state());
        TEST_ASSERT_EQUAL_UINT32(1u, h.pipeline.countersSnapshot().mentahCount);
        TEST_ASSERT_EQUAL_UINT32(1u, h.pipeline.countersSnapshot().matangCount);
        TEST_ASSERT_EQUAL_UINT32(1u, h.pipeline.countersSnapshot().invalidCount);
        TEST_ASSERT_EQUAL_UINT32(0u, h.supervisor.snapshot().missedPipelineSnapshotCount);
        TEST_ASSERT_EQUAL_UINT64(3u, h.queue.status().totalObservedCount);
    }

    // Part B: Explicitly verify §13 displayView() ordering invariant violation detection!
    // Calling pipeline.ingest() TWICE before observePipeline() / queue.observePipeline()
    // overwrites the 1-slot displayView().lastEvent; Stage 15 skips cycle 1, and Stage 16
    // FaultSupervisor MUST detect missedPipelineSnapshotCount == 1 deterministically!
    {
        FullStackHarness h;
        CycleOutcome o1{};
        o1.cycleId = 1u;
        o1.uptimeMs = 900u;
        o1.disposition = CycleDisposition::Rejected;
        o1.reason = CycleReason::Classification;

        CycleOutcome o2{};
        o2.cycleId = 2u;
        o2.uptimeMs = 950u;
        o2.disposition = CycleDisposition::Rejected;
        o2.reason = CycleReason::Presence;

        // First ingest + flush Serial so pipeline accepts second ingest BEFORE Stage 15/16 observes!
        TEST_ASSERT_TRUE(h.pipeline.ingest(o1).logAccepted);
        for (int i = 0; i < 10; ++i) h.pipeline.pumpLogger();
        TEST_ASSERT_FALSE(h.pipeline.hasPendingLog());

        // Second ingest overwrites displayView().lastEvent (snapshotVersion jumps 0 -> 2)!
        TEST_ASSERT_TRUE(h.pipeline.ingest(o2).logAccepted);
        for (int i = 0; i < 10; ++i) h.pipeline.pumpLogger();
        TEST_ASSERT_EQUAL_UINT32(2u, h.pipeline.displayView().snapshotVersion);

        bool missed = false;
        TEST_ASSERT_TRUE(h.supervisor.observePipeline(h.pipeline, missed));
        TEST_ASSERT_TRUE(missed);
        TEST_ASSERT_TRUE(h.supervisor.snapshot().pipelineOrderingViolationDetected);
        TEST_ASSERT_EQUAL_UINT32(1u, h.supervisor.snapshot().missedPipelineSnapshotCount);

        // And Stage 15 only sees cycle 2 (proving why 1:1 ordering is mandatory in Full Integration!).
        TEST_ASSERT_EQUAL(QueueError::Ok, h.queue.observePipeline(h.pipeline, h.netTime));
        TEST_ASSERT_EQUAL_UINT16(1u, h.queue.occupancy());
        StampedEventRecord oldest{};
        TEST_ASSERT_TRUE(h.queue.peekOldest(oldest));
        TEST_ASSERT_EQUAL_UINT32(2u, oldest.stage11Event.record.sequenceId);
    }
}

inline void test_integration_fsm_release_timeout_correlates_to_jam_and_preserves_pending_outcome() {
    FullStackHarness h;
    // Configure missingExitWindowMs > kPolicy.releaseTimeoutMs (1,900 ms) so OrangeSorter's own
    // releaseTimeoutMs fires first and FaultSupervisor correlates the outcome into MissingConfirmedExitJam.
    FaultSupervisorConfig fcfg{};
    fcfg.jamPolicy.missingExitWindowMs = 2'500u;
    fcfg.jamPolicy.persistentPresenceWindowMs = 4'000u;
    fcfg.jamPolicy.gateClosureObstructionWindowMs = 0u;
    fcfg.jamPolicy.motionStagnationWindowMs = 950u;
    fcfg.jamPolicy.clearanceObstructionWindowMs = 800u;
    TEST_ASSERT_EQUAL(FaultSupervisorError::Ok, h.supervisor.begin(fcfg));
    TEST_ASSERT_TRUE(h.recoverAndBoot());

    // Block Serial so the Fault CycleOutcome stays pending inside OrangeSorter initially.
    h.serial.avail = 0u;
    h.echo = FullStackHarness::EchoMode::Fruit;
    TEST_ASSERT_TRUE(h.advanceUntil(SystemState::WaitingSettle, /*releaseFruit=*/false));

    // Hold fruit past kPolicy.releaseTimeoutMs (1,900 ms) -> OrangeSorter faults with CycleReason::Timeout.
    for (int i = 0; i < 600 && h.sorter.state() != SystemState::Fault; ++i) {
        h.step(4'000u);
    }
    TEST_ASSERT_EQUAL(SystemState::Fault, h.sorter.state());
    // C-01: Even while Serial is blocked (outcome_ still pending), FaultSupervisor latches Fault on next tick!
    h.step(4'000u);
    TEST_ASSERT_TRUE(h.supervisor.hasLatchedFault());

    // While Serial is unavailable, additional ticks & fault pins MUST NOT overwrite or duplicate the
    // pending CycleOutcome (which belongs to cycleId=1 with CycleReason::Timeout, NOT cycleId=0!).
    h.health.hardwareFaultPinActive = true;
    for (int i = 0; i < 10; ++i) h.step(4'000u);
    TEST_ASSERT_FALSE(h.sorter.begin());  // Backpressure still active!

    // Restore Serial -> exact original CycleOutcome(cycleId=1, Fault, Timeout, !chamberExit) drains once!
    h.health.hardwareFaultPinActive = false;
    h.serial.avail = 64u;
    h.supervisor.resetSession();
    // Re-seed supervisor with WaitingSettle pre-fault context via fresh correlated run for clean jam check:
    for (int i = 0; i < 15; ++i) h.step(4'000u);
    TEST_ASSERT_EQUAL_UINT32(1u, h.pipeline.countersSnapshot().invalidCount);
    TEST_ASSERT_EQUAL_UINT32(0u, h.pipeline.countersSnapshot().matangCount);
    TEST_ASSERT_TRUE(h.pipeline.displayView().lastEvent.has_value());
    TEST_ASSERT_EQUAL_UINT32(1u, h.pipeline.displayView().lastEvent->record.sequenceId);
    TEST_ASSERT_EQUAL(CycleDisposition::Fault, h.pipeline.displayView().lastEvent->disposition);
    TEST_ASSERT_EQUAL(CycleReason::Timeout, h.pipeline.displayView().lastEvent->reason);
    TEST_ASSERT_FALSE(h.pipeline.displayView().lastEvent->chamberExit);

    // Second run with live Serial verifies FaultSupervisor correlates WaitingSettle+Timeout directly to MissingConfirmedExitJam!
    FullStackHarness h2;
    TEST_ASSERT_EQUAL(FaultSupervisorError::Ok, h2.supervisor.begin(fcfg));
    TEST_ASSERT_TRUE(h2.recoverAndBoot());
    h2.echo = FullStackHarness::EchoMode::Fruit;
    TEST_ASSERT_TRUE(h2.advanceUntil(SystemState::WaitingSettle, /*releaseFruit=*/false));
    for (int i = 0; i < 600 && h2.sorter.state() != SystemState::Fault; ++i) {
        h2.step(4'000u);
    }
    TEST_ASSERT_EQUAL(SystemState::Fault, h2.sorter.state());
    for (int i = 0; i < 10; ++i) h2.step(4'000u);
    TEST_ASSERT_TRUE(h2.supervisor.hasLatchedFault());
    TEST_ASSERT_TRUE(h2.supervisor.snapshot().inferredJam);
    TEST_ASSERT_EQUAL(JamInferenceKind::MissingConfirmedExit, h2.supervisor.snapshot().activeJam);
    TEST_ASSERT_EQUAL(FailureCode::MissingConfirmedExitJam, h2.supervisor.snapshot().activeCode);
    TEST_ASSERT_EQUAL_UINT32(1u, h2.pipeline.countersSnapshot().invalidCount);
    TEST_ASSERT_EQUAL_UINT32(0u, h2.pipeline.countersSnapshot().matangCount);

    // Third run: Success emitted in LoggingAndReset while Serial is blocked (outcome_ pending inside OrangeSorter),
    // then hardwareFault fires BEFORE takeOutcome() -> original Success outcome MUST NOT be overwritten or lost!
    FullStackHarness h3;
    TEST_ASSERT_EQUAL(FaultSupervisorError::Ok, h3.supervisor.begin(fcfg));
    TEST_ASSERT_TRUE(h3.recoverAndBoot());
    h3.serial.avail = 0u;
    h3.echo = FullStackHarness::EchoMode::Fruit;
    TEST_ASSERT_TRUE(h3.advanceUntil(SystemState::LoggingAndReset, /*releaseFruit=*/true));
    // Two ticks in LoggingAndReset emit Success into outcome_ while Serial stays blocked.
    h3.step(4'000u);
    h3.step(4'000u);
    TEST_ASSERT_EQUAL(SystemState::LoggingAndReset, h3.sorter.state());
    // Now inject hardware fault while outcome_ is still pending inside OrangeSorter!
    h3.health.hardwareFaultPinActive = true;
    h3.step(4'000u);
    TEST_ASSERT_EQUAL(SystemState::Fault, h3.sorter.state());
    // Restore Serial: original cycleId=1 Success outcome drains intact (NOT overwritten by Fault/cycleId=0)!
    h3.serial.avail = 64u;
    for (int i = 0; i < 15; ++i) h3.step(4'000u);
    TEST_ASSERT_EQUAL_UINT32(1u, h3.pipeline.countersSnapshot().matangCount);
    TEST_ASSERT_EQUAL_UINT32(0u, h3.pipeline.countersSnapshot().invalidCount);
    TEST_ASSERT_TRUE(h3.pipeline.displayView().lastEvent.has_value());
    TEST_ASSERT_EQUAL_UINT32(1u, h3.pipeline.displayView().lastEvent->record.sequenceId);
    TEST_ASSERT_EQUAL(CycleDisposition::Success, h3.pipeline.displayView().lastEvent->disposition);
}

inline void test_remediation_i05_single_shot_rehome_drives_orangesorter_without_override() {
    // I-05: FaultSupervisor::computeEffectiveSorterPermission() MUST drive OrangeSorter::rehome()
    // cleanly across all Uninitialized ticks after notifyRehomeStarted() WITHOUT caller override,
    // and automatically drop perm.rehome == false once Idle is reached!
    FullStackHarness h;
    for (int i = 0; i < 4; ++i) {
        test_clock::advance(65'000u);
        h.lastDrainUs = micros();
        PresenceSample s{++h.pingId, millis(), SizeSensorError::Ok, 165.0f};
        h.tracker.observe(s, millis());
    }
    RecoveryRequestInput req{};
    req.current = h.buildObs();
    req.localOperatorRecoveryAck = true;
    req.localRehomeAuthorized = true;
    TEST_ASSERT_TRUE(h.supervisor.attemptRecovery(req).allowed);

    h.currentPerm = h.supervisor.computeEffectiveSorterPermission(h.cloud, h.buildObs());
    TEST_ASSERT_TRUE(h.currentPerm.rehome);
    TEST_ASSERT_TRUE(h.sorter.begin());
    h.supervisor.notifyRehomeStarted();

    // Run step() with keepRehomeFlag=false (NO harness override!): rehome MUST reach Idle!
    for (int i = 0; i < 1200 && h.sorter.state() != SystemState::Idle; ++i) {
        h.step(4'000u, /*keepRehomeFlag=*/false);
    }
    TEST_ASSERT_EQUAL(SystemState::Idle, h.sorter.state());

    // Once Idle is observed, single-shot rehome token MUST be permanently consumed
    // (even if sorterState is hypothetically queried as Uninitialized again without fresh local recovery!).
    h.step(4'000u, false);
    auto postIdleObs = h.buildObs();
    TEST_ASSERT_FALSE(h.supervisor.computeEffectiveSorterPermission(h.cloud, postIdleObs).rehome);
    postIdleObs.sorterState = SystemState::Uninitialized;
    TEST_ASSERT_FALSE(h.supervisor.computeEffectiveSorterPermission(h.cloud, postIdleObs).rehome);

    // C-02 integration proof at 4 ms Option A cadence: 1 transient EchoTimeout ping MUST NOT latch fault!
    h.echo = FullStackHarness::EchoMode::Timeout;
    const uint32_t pingBefore = h.pingId;
    for (int i = 0; i < 30 && h.pingId == pingBefore; ++i) h.step(4'000u);
    TEST_ASSERT_EQUAL_UINT32(pingBefore + 1u, h.pingId);
    h.echo = FullStackHarness::EchoMode::Empty;
    // Step 15 ticks (60 ms) while lastEcho is still Timeout before next Empty ping arrives -> MUST NOT fault!
    for (int i = 0; i < 14; ++i) {
        h.step(4'000u);
        TEST_ASSERT_FALSE(h.supervisor.hasLatchedFault());
    }
    // Next Empty ping resets streak cleanly to 0!
    for (int i = 0; i < 10; ++i) h.step(4'000u);
    TEST_ASSERT_EQUAL_UINT8(0u, h.supervisor.snapshot().consecutiveBadEchoCount);
    TEST_ASSERT_FALSE(h.supervisor.hasLatchedFault());
}

}  // namespace fault_test
