#include <unity.h>

#include <Arduino.h>
#include <ESP32Servo.h>
#include <Wire.h>

#include <array>
#include <cstdint>
#include <string>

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
#include "config/HardwareConfig.hpp"
#include "config/SystemConfig.hpp"
#include "hardware/ColorSensor.hpp"
#include "hardware/Display.hpp"
#include "hardware/GateActuator.hpp"
#include "hardware/SortingActuator.hpp"
#include "TcsExposureModel.hpp"

using namespace orange_sorter;
using namespace orange_sorter::application;
using namespace orange_sorter::calibration;
using namespace orange_sorter::classification;
using namespace orange_sorter::cloud;
using namespace orange_sorter::config;
using namespace orange_sorter::hardware;
using namespace orange_sorter::models;

namespace {

stage5_test::TcsExposureModel gTcs;

TwoWire::Exchange handleI2c(const TwoWire::Exchange& req) {
    if (req.address == HardwareConfig::kTcs34725I2cAddress) {
        return gTcs.exchange(req);
    }
    return {req.tx, req.requestedBytes, {}, 0u, std::nullopt, req.address};
}

// Convert target distance (mm) to HC-SR04 echo pulse width (us) using locked speed of sound.
uint32_t distanceMmToWidthUs(float mm) {
    return static_cast<uint32_t>((mm * 2.0f) / 0.343f + 0.5f);
}

struct ChamberEcho {
    detail::EchoCapture capture{};
    bool active = false;
    bool providePulse = true;
    bool stopSucceeds = true;
    float distanceMm = 165.0f;
    uint32_t token = 0u;
    uint64_t epoch = 0u;
    uint32_t starts = 0u;

    EchoPort port() {
        return {
            this,
            [](void* ctx, uint32_t id, uint32_t& triggerEndUs) -> bool {
                auto& s = *static_cast<ChamberEcho*>(ctx);
                if (s.active) {
                    return false;
                }
                s.active = true;
                ++s.starts;
                test_clock::advance(12u);
                s.epoch = test_clock::nowUs;
                triggerEndUs = micros();
                s.token = id;
                s.capture.begin(id, triggerEndUs);
                return true;
            },
            [](void* ctx) -> std::optional<detail::EchoPulse> {
                auto& s = *static_cast<ChamberEcho*>(ctx);
                if (!s.active) {
                    return std::nullopt;
                }
                if (s.providePulse) {
                    const uint32_t w = distanceMmToWidthUs(s.distanceMm);
                    const uint64_t rise = s.epoch + 200u;
                    const uint64_t fall = rise + w;
                    if (test_clock::nowUs >= fall) {
                        s.capture.edge(s.token, true, static_cast<uint32_t>(rise), static_cast<uint32_t>(rise / 1000u));
                        s.capture.edge(s.token, false, static_cast<uint32_t>(fall), static_cast<uint32_t>(fall / 1000u));
                    }
                }
                return s.capture.snapshot();
            },
            [](void* ctx) -> bool {
                auto& s = *static_cast<ChamberEcho*>(ctx);
                s.capture.cancel();
                s.active = false;
                return s.stopSucceeds;
            },
        };
    }
};

struct CaptureSerial {
    std::string buffer;
    SerialOutputPort port() {
        return {
            this,
            [](void*) { return true; },
            [](void*) -> std::size_t { return 512u; },
            [](void* ctx, const uint8_t* data, std::size_t len) -> std::size_t {
                static_cast<CaptureSerial*>(ctx)->buffer.append(reinterpret_cast<const char*>(data), len);
                return len;
            },
        };
    }
};

class SequenceClassifier final : public IClassifier {
public:
    bool ready = true;
    MaturityCategory nextMaturity = MaturityCategory::Mentah;
    SizeCategory nextSize = SizeCategory::Sedang;
    const char* version = "ISO_QUAL_FIXTURE_V1";

    bool isReady() const override { return ready; }
    const char* modelVersion() const override { return ready ? version : nullptr; }
    ClassifierError classify(const FruitMeasurement&, ClassificationResult& out) const override {
        if (!ready) {
            out = {};
            return ClassifierError::ModelNotReady;
        }
        out = {nextMaturity, nextSize, TargetBin::None, BusinessGrade::Unknown, true, version};
        return ClassifierError::Ok;
    }
};

AcquisitionProfile physicalTestProfile(CalibrationOrigin origin = CalibrationOrigin::Physical) {
    const ColorReference black{{0, 0, 0, 0, true, 0}, HardwareConfig::kTcs34725NominalAtime,
                               HardwareConfig::kTcs34725NominalGainX};
    const ColorReference white{{1000, 1000, 1000, 1000, true, 0}, HardwareConfig::kTcs34725NominalAtime,
                               HardwareConfig::kTcs34725NominalGainX};
    return {41u, origin, black, white, {165.0f, 35.0f, 50.0f, 125.0f}};
}

PresenceProfile physicalPresenceProfile(CalibrationOrigin origin = CalibrationOrigin::Physical) {
    return {{41u, origin}, {165.0f, 35.0f, 50.0f, 125.0f}, 145.0f, 185.0f};
}

SortingPolicy prodPolicy() {
    SortingPolicy p{};
    p.motionTimeoutMs = 1500u;
    p.acquisitionTimeoutMs = SystemConfig::kMeasurementPublicationDeadlineMs;
    p.admissionAgeMs = 500u;
    p.decisionAgeMs = 1000u;
    p.guideSettleMs = 200u;
    p.openAllowanceMs = 250u;
    p.holdMs = SystemConfig::kServoSettleHoldNominalMs;
    p.gateClearanceMs = 200u;
    p.releaseTimeoutMs = 2000u;
    p.closedAllowanceMs = 200u;
    p.downstreamClearanceMs = 300u;
    return p;
}

struct IsolatedProductionRig {
    ChamberEcho echo;
    ColorSensor color;
    UltrasonicSampler sampler{echo.port()};
    FruitPresenceTracker tracker;
    GateActuator gate;
    SortingActuator guide;
    Display display;
    SequenceClassifier classifier;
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

    static AcquisitionControl readAcqControl(void* ctx) {
        auto* rig = static_cast<IsolatedProductionRig*>(ctx);
        if (!rig || !rig->sorterPtr) {
            return {};
        }
        return {rig->sorterPtr->measurementHold(), rig->sorterPtr->measurementStopRequested()};
    }

    static SorterPermission readPerm(void* ctx) {
        auto* rig = static_cast<IsolatedProductionRig*>(ctx);
        if (!rig || !rig->appPtr) {
            return {};
        }
        return rig->appPtr->effectiveSorterPermission();
    }

    explicit IsolatedProductionRig(CalibrationOrigin profileOrigin = CalibrationOrigin::Physical,
                                   bool timingGateClosed = true)
        : tracker(physicalPresenceProfile(profileOrigin), {3u, 3u, 1000u, 300u}, 1u, CalibrationOrigin::Physical),
          acquisition(color, sampler, &readAcqControl, this, CalibrationOrigin::Physical),
          sorter(ProductionBindingTag{}, ProductionSortingBinding{
              buildSorterSensors(sampler, acquisition),
              tracker,
              gate,
              guide,
              classifier,
              physicalTestProfile(profileOrigin),
              prodPolicy(),
              &readPerm,
              this,
              timingGateClosed,
          }),
          app({
              color, sampler, acquisition, tracker, gate, guide, display, sorter, pipeline,
              supervisor, bridge, netTime, cloudClient, offlineQueue, clock, dispClock,
          }) {
        sorterPtr = &sorter;
        appPtr = &app;
    }

    bool initHardware() {
        const bool cOk = (color.begin() == ColorSensorError::Ok);
        gTcs.startObservation();
        const bool sOk = (sampler.begin() == SizeSensorError::Ok);
        const bool aOk = app.begin({});
        return cOk && sOk && aOk;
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
};

}  // namespace

void setUp() {
    Wire = {};
    gTcs = {};
    test_clock::virtualTime = true;
    test_clock::nowUs = 100'000u;
    test_clock::waitedUs = 0u;
    test_clock::beforeMicros = nullptr;
    test_servo::reset();
    Wire.peripheral = &handleI2c;
}

void tearDown() {
    Wire.peripheral = nullptr;
}

void test_cold_start_to_idle_and_fifteen_cycles_all_three_routes() {
    IsolatedProductionRig rig(CalibrationOrigin::Physical, true);
    TEST_ASSERT_TRUE(rig.initHardware());
    TEST_ASSERT_TRUE(rig.app.isDisarmed());

    // 1. Passive empty observation while DISARMED (no manual tracker.observe()!).
    rig.echo.distanceMm = 165.0f;
    for (unsigned i = 0; i < 400u; ++i) {
        test_clock::advance(1000u);
        (void)rig.app.tick(rig.readyGates());
        if (rig.tracker.view(millis()).liveEvidence &&
            rig.tracker.view(millis()).state == PresenceState::Empty) {
            break;
        }
    }
    TEST_ASSERT_TRUE(rig.tracker.view(millis()).liveEvidence);
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(PresenceState::Empty),
                            static_cast<uint8_t>(rig.tracker.view(millis()).state));
    TEST_ASSERT_TRUE(rig.sampler.cancelCapture());

    // 2. Local start triggers ProductionSortingBinding::begin() + cold sequential rehome -> Idle.
    TEST_ASSERT_TRUE(rig.app.requestLocalStart(rig.readyGates(), true, false));
    TEST_ASSERT_FALSE(rig.app.isDisarmed());
    for (unsigned i = 0; i < 2500u; ++i) {
        test_clock::advance(1000u);
        (void)rig.app.tick(rig.readyGates());
        if (rig.sorter.state() == SystemState::Idle) {
            break;
        }
    }
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(SystemState::Idle),
                            static_cast<uint8_t>(rig.sorter.state()));
    TEST_ASSERT_FALSE(rig.supervisor.hasLatchedFault());
    TEST_ASSERT_TRUE(rig.gate.isReady() && rig.gate.state() == GateState::Closed);
    TEST_ASSERT_TRUE(rig.guide.isReady());

    // 3. Execute 15 consecutive sorting cycles across ALL 3 maturity routes (5x W1, 5x W2, 5x W3).
    constexpr std::array<MaturityCategory, 3> kCycleRoutes{
        MaturityCategory::Mentah,
        MaturityCategory::SetengahMatang,
        MaturityCategory::Matang,
    };
    constexpr std::array<TargetBin, 3> kExpectedBins{
        TargetBin::W1_Mentah,
        TargetBin::W2_SetengahMatang,
        TargetBin::W3_Matang,
    };

    for (unsigned c = 0; c < 15u; ++c) {
        const unsigned routeIdx = c % 3u;
        rig.classifier.nextMaturity = kCycleRoutes[routeIdx];
        rig.classifier.nextSize = (c % 2u == 0u) ? SizeCategory::Besar : SizeCategory::Sedang;
        rig.echo.distanceMm = 100.0f;  // Fruit arrives in chamber

        bool consumed = false;
        for (unsigned step = 0; step < 8000u; ++step) {
            test_clock::advance(1000u);
            if (rig.gate.state() == GateState::Open) {
                rig.echo.distanceMm = 165.0f;  // Fruit exits chamber after S1 opens
            }
            const auto tr = rig.app.tick(rig.readyGates());
            TEST_ASSERT_FALSE(tr.pipelineOrderingViolation);
            TEST_ASSERT_FALSE_MESSAGE(rig.supervisor.hasLatchedFault(), "Unexpected fault during 15-cycle run");
            if (tr.outcomeConsumed) {
                consumed = true;
            }
            if (consumed && rig.sorter.state() == SystemState::Idle) {
                break;
            }
        }
        TEST_ASSERT_TRUE_MESSAGE(consumed, "Cycle did not produce consumed outcome");
        TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(SystemState::Idle),
                                static_cast<uint8_t>(rig.sorter.state()));

        const auto view = rig.pipeline.displayView();
        TEST_ASSERT_TRUE(view.lastEvent.has_value());
        TEST_ASSERT_EQUAL_UINT32(c + 1u, view.lastEvent->record.sequenceId);
        TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(CycleDisposition::Success),
                                static_cast<uint8_t>(view.lastEvent->disposition));
        TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(kExpectedBins[routeIdx]),
                                static_cast<uint8_t>(view.lastEvent->record.classification.targetBin));
        TEST_ASSERT_TRUE(view.lastEvent->commandedOpen);
        TEST_ASSERT_TRUE(view.lastEvent->chamberExit);
    }

    const auto counters = rig.pipeline.countersSnapshot();
    TEST_ASSERT_EQUAL_UINT32(5u, counters.mentahCount);
    TEST_ASSERT_EQUAL_UINT32(5u, counters.setengahMatangCount);
    TEST_ASSERT_EQUAL_UINT32(5u, counters.matangCount);
    TEST_ASSERT_EQUAL_UINT32(0u, counters.invalidCount);
    TEST_ASSERT_EQUAL_UINT32(15u, counters.mentahCount + counters.setengahMatangCount + counters.matangCount);
    TEST_ASSERT_EQUAL_UINT32(0u, rig.supervisor.snapshot().missedPipelineSnapshotCount);
}

void test_s08_unique_bad_echo_streak_without_duplicate_counting() {
    IsolatedProductionRig rig(CalibrationOrigin::Physical, true);
    TEST_ASSERT_TRUE(rig.initHardware());

    // Reach Idle via passive empty + local start.
    rig.echo.distanceMm = 165.0f;
    for (unsigned i = 0; i < 400u && !(rig.tracker.view(millis()).liveEvidence &&
         rig.tracker.view(millis()).state == PresenceState::Empty); ++i) {
        test_clock::advance(1000u);
        (void)rig.app.tick(rig.readyGates());
    }
    TEST_ASSERT_TRUE(rig.sampler.cancelCapture());
    TEST_ASSERT_TRUE(rig.app.requestLocalStart(rig.readyGates(), true, false));
    for (unsigned i = 0; i < 2500u && rig.sorter.state() != SystemState::Idle; ++i) {
        test_clock::advance(1000u);
        (void)rig.app.tick(rig.readyGates());
    }
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(SystemState::Idle),
                            static_cast<uint8_t>(rig.sorter.state()));

    // Inject exactly 4 echo timeouts (default limit is 5): MUST count exactly 4, NOT per 1 ms tick!
    rig.echo.providePulse = false;
    const uint32_t basePingId = rig.sampler.lastCapturedPresence() ? rig.sampler.lastCapturedPresence()->pingId : 0u;
    uint32_t observedBadPings = 0u;
    uint32_t lastSeen = basePingId;
    for (unsigned i = 0; i < 1200u && observedBadPings < 4u; ++i) {
        test_clock::advance(1000u);
        (void)rig.app.tick(rig.readyGates());
        const auto cur = rig.sampler.lastCapturedPresence();
        if (cur && cur->pingId != lastSeen) {
            lastSeen = cur->pingId;
            if (cur->status == SizeSensorError::EchoTimeout) {
                ++observedBadPings;
            }
        }
    }
    TEST_ASSERT_EQUAL_UINT32(4u, observedBadPings);
    // Run 30 more idle ticks between pings: count MUST remain 4 (zero per-tick inflation)!
    for (unsigned i = 0; i < 30u; ++i) {
        test_clock::advance(1000u);
        (void)rig.app.tick(rig.readyGates());
    }
    TEST_ASSERT_EQUAL_UINT8(4u, rig.supervisor.snapshot().consecutiveBadEchoCount);
    TEST_ASSERT_FALSE(rig.supervisor.hasLatchedFault());

    // Restore 1 healthy echo -> streak MUST reset to 0!
    rig.echo.providePulse = true;
    for (unsigned i = 0; i < 200u; ++i) {
        test_clock::advance(1000u);
        (void)rig.app.tick(rig.readyGates());
        if (rig.supervisor.snapshot().consecutiveBadEchoCount == 0u) {
            break;
        }
    }
    TEST_ASSERT_EQUAL_UINT8(0u, rig.supervisor.snapshot().consecutiveBadEchoCount);
    TEST_ASSERT_FALSE(rig.supervisor.hasLatchedFault());

    // Now inject 5 consecutive echo timeouts -> supervisor MUST latch AmbiguousPresence!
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

void test_s08_cleanup_failure_and_acquisition_size_fault_reach_supervisor() {
    // Subtest A: Ultrasonic capture cleanup failure propagates directly without manual gate flag.
    {
        IsolatedProductionRig rig(CalibrationOrigin::Physical, true);
        TEST_ASSERT_TRUE(rig.initHardware());
        rig.echo.stopSucceeds = false;
        for (unsigned i = 0; i < 300u && !rig.supervisor.hasLatchedFault(); ++i) {
            test_clock::advance(1000u);
            (void)rig.app.tick(rig.readyGates());
        }
        TEST_ASSERT_TRUE(rig.sampler.captureCleanupFailed());
        TEST_ASSERT_TRUE(rig.supervisor.hasLatchedFault());
        TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(FailureCode::CleanupFailed),
                                static_cast<uint8_t>(rig.supervisor.snapshot().activeCode));
    }

    // Subtest B: SizeReadFailed during Measuring reaches supervisor as UltrasonicEchoFault!
    {
        IsolatedProductionRig rig(CalibrationOrigin::Physical, true);
        TEST_ASSERT_TRUE(rig.initHardware());
        rig.echo.distanceMm = 165.0f;
        for (unsigned i = 0; i < 400u && !(rig.tracker.view(millis()).liveEvidence &&
             rig.tracker.view(millis()).state == PresenceState::Empty); ++i) {
            test_clock::advance(1000u);
            (void)rig.app.tick(rig.readyGates());
        }
        TEST_ASSERT_TRUE(rig.sampler.cancelCapture());
        TEST_ASSERT_TRUE(rig.app.requestLocalStart(rig.readyGates(), true, false));
        for (unsigned i = 0; i < 2500u && rig.sorter.state() != SystemState::Idle; ++i) {
            test_clock::advance(1000u);
            (void)rig.app.tick(rig.readyGates());
        }
        // Present fruit so FSM enters Measuring, then cut off echoes during size phase.
        rig.echo.distanceMm = 100.0f;
        for (unsigned i = 0; i < 4000u && !rig.supervisor.hasLatchedFault(); ++i) {
            test_clock::advance(1000u);
            if (rig.sorter.state() == SystemState::Measuring) {
                rig.echo.providePulse = false;
            }
            (void)rig.app.tick(rig.readyGates());
        }
        TEST_ASSERT_TRUE(rig.supervisor.hasLatchedFault());
        TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(FailureCode::UltrasonicEchoFault),
                                static_cast<uint8_t>(rig.supervisor.snapshot().activeCode));
    }
}

void test_s04_negative_gates_local_stop_and_recovery_lifecycle() {
    // 1. Provisional profile MUST fail-closed on requestLocalStart even if all booleans are set!
    {
        IsolatedProductionRig provRig(CalibrationOrigin::Provisional, true);
        TEST_ASSERT_TRUE(provRig.initHardware());
        TEST_ASSERT_FALSE(provRig.tracker.profileValid());
        TEST_ASSERT_FALSE(provRig.app.requestLocalStart(provRig.readyGates(), true, false));
        TEST_ASSERT_TRUE(provRig.app.isDisarmed());
    }

    // 2. Missing model / open timing gate / stop / recovery lifecycle.
    {
        IsolatedProductionRig rig(CalibrationOrigin::Physical, true);
        TEST_ASSERT_TRUE(rig.initHardware());

        // Passive empty
        rig.echo.distanceMm = 165.0f;
        for (unsigned i = 0; i < 400u && !(rig.tracker.view(millis()).liveEvidence &&
             rig.tracker.view(millis()).state == PresenceState::Empty); ++i) {
            test_clock::advance(1000u);
            (void)rig.app.tick(rig.readyGates());
        }
        TEST_ASSERT_TRUE(rig.sampler.cancelCapture());

        // Missing model MUST block requestLocalStart.
        rig.classifier.ready = false;
        TEST_ASSERT_FALSE(rig.app.requestLocalStart(rig.readyGates(), true, false));
        rig.classifier.ready = true;

        // Open timing gate MUST block requestLocalStart.
        auto openTiming = rig.readyGates();
        openTiming.productionTimingGateClosed = false;
        TEST_ASSERT_FALSE(rig.app.requestLocalStart(openTiming, true, false));

        // Start cleanly, reach Idle, then trigger local disarm (STOP).
        TEST_ASSERT_TRUE(rig.app.requestLocalStart(rig.readyGates(), true, false));
        for (unsigned i = 0; i < 2500u && rig.sorter.state() != SystemState::Idle; ++i) {
            test_clock::advance(1000u);
            (void)rig.app.tick(rig.readyGates());
        }
        TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(SystemState::Idle),
                                static_cast<uint8_t>(rig.sorter.state()));

        // Local stop -> sorter halts & app disarms!
        rig.app.disarm();
        test_clock::advance(1000u);
        (void)rig.app.tick(rig.readyGates());
        TEST_ASSERT_TRUE(rig.app.isDisarmed());
        TEST_ASSERT_FALSE(rig.sorter.running());

        // Refresh passive empty evidence after stop, then verify explicit recovery restarts cleanly!
        for (unsigned i = 0; i < 400u && !(rig.tracker.view(millis()).liveEvidence &&
             rig.tracker.view(millis()).state == PresenceState::Empty); ++i) {
            test_clock::advance(1000u);
            (void)rig.app.tick(rig.readyGates());
        }
        TEST_ASSERT_TRUE(rig.sampler.cancelCapture());
        // If fault latched by stop during active state, acknowledgeFault=false MUST be rejected.
        if (rig.supervisor.hasLatchedFault()) {
            TEST_ASSERT_FALSE(rig.app.requestLocalStart(rig.readyGates(), true, false));
        }
        TEST_ASSERT_TRUE(rig.app.requestLocalStart(rig.readyGates(), true, true));
        for (unsigned i = 0; i < 2500u && rig.sorter.state() != SystemState::Idle; ++i) {
            test_clock::advance(1000u);
            (void)rig.app.tick(rig.readyGates());
        }
        TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(SystemState::Idle),
                                static_cast<uint8_t>(rig.sorter.state()));
        TEST_ASSERT_FALSE(rig.supervisor.hasLatchedFault());
    }
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_cold_start_to_idle_and_fifteen_cycles_all_three_routes);
    RUN_TEST(test_s08_unique_bad_echo_streak_without_duplicate_counting);
    RUN_TEST(test_s08_cleanup_failure_and_acquisition_size_fault_reach_supervisor);
    RUN_TEST(test_s04_negative_gates_local_stop_and_recovery_lifecycle);
    return UNITY_END();
}
