#include <Arduino.h>
#include <Wire.h>
#include <cstdio>
#include <cstdlib>

#include "application/ProductionApplication.hpp"
#include "calibration/Ec01Diameter.hpp"
#include "classification/RandomForestClassifier.hpp"
#include "config/HardwareConfig.hpp"
#include "config/SystemConfig.hpp"

using namespace orange_sorter;
using namespace application;
using namespace calibration;
using namespace classification;
using namespace hardware;
using namespace models;

constexpr AcquisitionProfile kProfile{123, CalibrationOrigin::Synthetic, {}, {}, {165, 35, 50, 125}};
constexpr PresenceProfile kPresence{{123, CalibrationOrigin::Synthetic}, kProfile.size, 145, 185};
constexpr SortingPolicy kProdPolicy{1500, 2500, 500, 1000, 200, 250, 1200, 200, 2000, 200, 300};
constexpr const char* kVersion = "QA_SYNTHETIC_LABEL_ORACLE";
unsigned failures = 0;

void verify(bool matches, const char* detail) {
    std::printf("%s %s\n", matches ? "PASS" : "FAIL", detail);
    if (!matches) { ++failures; }
}

class LabelSource final : public IClassifier {
public:
    MaturityCategory maturity = MaturityCategory::Matang;
    bool isReady() const override { return true; }
    const char* modelVersion() const override { return kVersion; }
    ClassifierError classify(const FruitMeasurement&, ClassificationResult& out) const override {
        out = {maturity, SizeCategory::Sedang, TargetBin::None, BusinessGrade::Unknown, true, kVersion};
        return ClassifierError::Ok;
    }
};

struct Rig {
    FruitPresenceTracker tracker{kPresence, {3, 3, 1000, 300}};
    GateActuator gate;
    SortingActuator guide;
    LabelSource labels;
    ProductionApplication* app = nullptr;
    bool physicallyFruit = false, active = false;
    uint32_t pingId = 0, reservedAt = 0, doneAt = 0, lastPingAt = 0;
    uint32_t enteredReleasing = 0;
    OrangeSorter sorter;

    explicit Rig(SortingPolicy policy = kProdPolicy)
        : sorter(LocalSortingBinding{sensors(), tracker, gate, guide, labels, kProfile, policy,
                [](void* c) {
                    const auto* r = static_cast<Rig*>(c);
                    return r->app ? r->app->effectiveSorterPermission() :
                        SorterPermission{true, false, false, true, true, true};
                }, this}) {
        test_clock::virtualTime = true;
        test_clock::nowUs = 0;
        test_clock::waitedUs = 0;
        test_servo::reset();
    }

    SorterSensors sensors() {
        return {this,
                [](void* c) -> std::optional<PresenceSample> {
                    auto& r = *static_cast<Rig*>(c);
                    if (millis() - r.lastPingAt < 61) { return std::nullopt; }
                    r.lastPingAt = millis();
                    return PresenceSample{++r.pingId, millis(), SizeSensorError::Ok, r.physicallyFruit ? 100.0f : 165.0f};
                },
                [](void* c) { return !static_cast<Rig*>(c)->active; },
                [](void* c, const AcquisitionProfile&) -> std::optional<uint32_t> {
                    auto& r = *static_cast<Rig*>(c);
                    r.reservedAt = millis();
                    r.active = true;
                    return 1u;
                },
                [](void* c) -> std::optional<AcquisitionResult> {
                    auto& r = *static_cast<Rig*>(c);
                    if (!r.active || millis() - r.reservedAt < 335u) { return std::nullopt; }
                    r.doneAt = millis();
                    r.active = false;
                    float diameter = 0;
                    if (!estimateEc01DiameterMm(100.0f, kProfile.size, diameter)) { std::abort(); }
                    AcquisitionResult out{};
                    out.measurement = {1, {200, 300, 400, 500, true, r.doneAt - 310u},
                        {100.0f, diameter, true, r.doneAt}, true, kPresence.provenance};
                    out.calibratedColor = {.2f, .3f, .4f, .5f, true, r.doneAt - 310u};
                    out.error = AcquisitionError::Ok;
                    out.colorStatus = out.calibrationStatus = ColorSensorError::Ok;
                    out.sizeStatus = SizeSensorError::Ok;
                    out.startedAtMs = r.reservedAt;
                    out.finishedAtMs = r.doneAt;
                    return out;
                },
                [](void* c) { return static_cast<Rig*>(c)->active; },
                [](void*) { return false; },
                [](void* c) { static_cast<Rig*>(c)->active = false; }};
    }

    std::optional<CycleOutcome> run() {
        if (!sorter.begin()) { std::abort(); }
        for (unsigned i = 0; i < 7500; ++i) {
            test_clock::advance(1000);
            if (sorter.state() == SystemState::Idle && !reservedAt) {
                physicallyFruit = true;
            }
            if (gate.state() == GateState::Open) { physicallyFruit = false; }
            sorter.tick(millis());
            if (!enteredReleasing && sorter.state() == SystemState::ReleasingFruit) { enteredReleasing = millis(); }
            auto outcome = sorter.takeOutcome();
            if (outcome) { return outcome; }
        }
        return std::nullopt;
    }
};

void checkRoute(MaturityCategory label, TargetBin target, uint32_t freshness) {
    auto policy = kProdPolicy;
    policy.decisionAgeMs = freshness;
    Rig rig(policy);
    rig.labels.maturity = label;
    const auto out = rig.run();
    std::printf("OBS route=%u ageMs=%lu result=%d reason=%d openAccepted=%d commandedOpen=%d"
                " chamberExit=%d lastGateDeg=%.0f acquired=%lu firstRelease=%lu finished=%lu\n",
                static_cast<unsigned>(target), static_cast<unsigned long>(freshness),
                out ? static_cast<int>(out->disposition) : -1, out ? static_cast<int>(out->reason) : -1,
                out && out->openAccepted, out && out->commandedOpen, out && out->chamberExit,
                static_cast<double>(rig.gate.currentAngleDeg()), static_cast<unsigned long>(rig.doneAt),
                static_cast<unsigned long>(rig.enteredReleasing), static_cast<unsigned long>(out ? out->uptimeMs : 0));
    verify(out && out->disposition == CycleDisposition::Success && out->route &&
           out->route->targetBin == target && out->commandedOpen && out->chamberExit,
           "fresh measured fruit reaches commanded route and confirmed chamber exit");
}

struct AppFixture {
    Rig rig;
    ColorSensor color;
    UltrasonicSampler ultrasonic;
    CooperativeAcquisition acquisition{color, ultrasonic, [](void*) { return AcquisitionControl{}; }, nullptr};
    Display display;
    SortingOutcomePipeline pipe{{}};
    FaultSupervisor supervisor;
    cloud::NetworkWorkerBridge bridge;
    cloud::MonotonicClockPort clock{nullptr, [](void*) { return millis(); }, [](void*) { return micros(); }};
    cloud::NetworkTimeService time{clock, bridge.wifiPort(), bridge.ntpPort()};
    cloud::CloudClient cloudClient{clock, bridge.blynkPort()};
    cloud::OfflineRecordQueue queue;
    ProductionApplication app{{color, ultrasonic, acquisition, rig.tracker, rig.gate, rig.guide,
        display, rig.sorter, pipe, supervisor, bridge, time, cloudClient, queue, clock, {}}};

    static ProductionReadinessGates ready() {
        ProductionReadinessGates g{};
        g.productionTimingGateClosed = g.physicalCalibrationVerified = g.actualModelReady = true;
        g.colorSensorReady = g.sizeSensorReady = g.gatePathClear = g.downstreamClear = g.presenceDrained = true;
        return g;
    }

    AppFixture() { rig.app = &app; }
};

void checkColdArming() {
    AppFixture f;
    const auto gates = AppFixture::ready();
    verify(f.app.begin({}), "production orchestrator begins DISARMED");
    for (unsigned i = 0; i < 500; ++i) {
        test_clock::advance(1000);
        f.app.tick(gates);
    }
    std::printf("OBS locked pre-FSM observation samples=%lu live=%d\n",
                static_cast<unsigned long>(f.rig.pingId), f.rig.tracker.view(millis()).liveEvidence);
    verify(!f.app.requestArm(gates, true), "missing fresh empty evidence blocks early requestArm");
    for (unsigned i = 0; i < 3; ++i) {
        test_clock::advance(61'000);
        f.rig.lastPingAt = millis();
        f.rig.tracker.observe({++f.rig.pingId, millis(), SizeSensorError::Ok, 165.0f}, millis());
    }
    verify(f.app.requestArm(gates, true), "positive control: valid external empty evidence permits requestArm");
    for (unsigned i = 0; i < 20; ++i) {
        test_clock::advance(1000);
        f.app.tick(gates);
    }
    std::printf("OBS requestArm only: state=%u gate=%u guideReady=%d\n",
                static_cast<unsigned>(f.rig.sorter.state()), static_cast<unsigned>(f.rig.gate.state()),
                f.rig.guide.isReady());
    verify(f.rig.sorter.state() == SystemState::Uninitialized && f.rig.gate.state() == GateState::Detached,
           "observational control: requestArm grants permission, caller still needs sorter.begin");
    verify(f.rig.sorter.begin(), "synthetic fixture explicitly invokes sorter.begin and rehome notification");
    f.supervisor.notifyRehomeStarted();
    for (unsigned i = 0; i < 1800; ++i) {
        test_clock::advance(1000);
        f.app.tick(gates);
        if (f.app.status(gates).faultLatched) { break; }
    }
    const auto status = f.app.status(gates);
    std::printf("OBS cold rehome faultLatched=%d activeCode=%u routeLostCode=%u state=%u gate=%u guideReady=%d\n",
                status.faultLatched, static_cast<unsigned>(status.activeFailureCode),
                static_cast<unsigned>(FailureCode::ActuatorRouteLost), static_cast<unsigned>(status.sorterState),
                static_cast<unsigned>(f.rig.gate.state()), f.rig.guide.isReady());
    verify(!status.faultLatched && f.rig.sorter.state() == SystemState::Idle && f.rig.guide.isReady(),
           "cold rehome permits intentionally detached S2 until S1 closes and clears");
}

int main() {
    checkRoute(MaturityCategory::Mentah, TargetBin::W1_Mentah, 1000);
    checkRoute(MaturityCategory::SetengahMatang, TargetBin::W2_SetengahMatang, 1000);
    checkRoute(MaturityCategory::Matang, TargetBin::W3_Matang, 1000);
    checkRoute(MaturityCategory::Matang, TargetBin::W3_Matang, 2000);
    checkColdArming();
    RandomForestClassifier rf;
    ClassificationResult guessed{MaturityCategory::Matang, SizeCategory::Besar, TargetBin::W3_Matang,
                                  BusinessGrade::Premium, true, "PREFILLED"};
    verify(!rf.isReady() && rf.classify({}, guessed) == ClassifierError::ModelNotReady &&
           !guessed.valid && guessed.targetBin == TargetBin::None,
           "no-model RF clears caller labels without routing or fabricated inference");
    std::printf("FAILURES=%u\n", failures);
    return failures ? 1 : 0;
}
