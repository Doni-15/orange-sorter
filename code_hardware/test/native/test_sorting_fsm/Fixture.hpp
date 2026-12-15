#pragma once

#include <Arduino.h>
#include <algorithm>
#include <array>
#include <utility>
#include <unity.h>

#include "application/OrangeSorter.hpp"
#include "config/Pins.hpp"

namespace fsm_test {

using namespace orange_sorter;
using namespace orange_sorter::application;
using namespace orange_sorter::models;
using hardware::ColorSensorError;
using hardware::SizeSensorError;

inline const SortingPolicy kPolicy{1'000, 2'500, 700, 3'000, 100, 20, 1'200, 100, 1'900, 100, 300};
inline const AcquisitionProfile kProfile{42, CalibrationOrigin::Synthetic, {}, {}, {165, 35, 60, 125}};
inline const PresenceProfile kPresence{{42, CalibrationOrigin::Synthetic}, kProfile.size, 159, 170};
inline constexpr uint8_t kGatePin = config::Pins::kServoGateS1Pwm;
inline constexpr uint8_t kGuidePin = config::Pins::kServoGuideS2Pwm;
constexpr std::size_t kStateCount = 15;
inline bool observedEdges[kStateCount][kStateCount]{};
inline bool observedPairs[kStateCount][kStateCount][kStateCount]{};

class FixtureClassifier final : public classification::IClassifier {
public:
    bool ready = true;
    const char* version = "test-model-v1";
    MaturityCategory maturity = MaturityCategory::Matang;
    SizeCategory size = SizeCategory::Sedang;
    mutable unsigned calls = 0;
    uint32_t latencyUs = 0;
    uint32_t readinessLatencyUs = 0;
    bool* revokePermissionOnReadiness = nullptr;
    TargetBin smuggledRoute = TargetBin::None;

    bool isReady() const override {
        test_clock::advance(readinessLatencyUs);
        if (revokePermissionOnReadiness) *revokePermissionOnReadiness = false;
        return ready;
    }
    const char* modelVersion() const override { return version; }
    classification::ClassifierError classify(const FruitMeasurement&, ClassificationResult& out) const override {
        ++calls;
        test_clock::advance(latencyUs);
        out = {maturity, size, smuggledRoute, BusinessGrade::Unknown, true, version};
        return classification::ClassifierError::Ok;
    }
};

struct Fixture {
    explicit Fixture(uint64_t offsetUs = 0,
                     AcquisitionProfile profile = kProfile,
                     SortingPolicy policy = kPolicy,
                     uint32_t firstCycleId = 1,
                     uint8_t arrivalCount = 2)
        : tracker({{profile.profileId, profile.origin}, profile.size, 159, 170},
                  {arrivalCount, 2, 100, 200}, firstCycleId),
          sorter({ports(), tracker, gate, guide, classifier, profile, policy,
                  [](void* context) {
                      auto* f = static_cast<Fixture*>(context);
                      if (f->onPermissionRead) f->onPermissionRead(f);
                      return f->permission;
                  }, this}) {
        test_clock::virtualTime = true;
        test_clock::beforeMicros = nullptr;
        test_clock::nowUs = offsetUs;
        test_clock::waitedUs = 0;
        test_servo::reset();
        lastDrainUs = micros();
    }

    FruitPresenceTracker tracker;
    hardware::GateActuator gate;
    hardware::SortingActuator guide;
    FixtureClassifier classifier;
    OrangeSorter sorter;
    SorterPermission permission{true, false, false, true, true, true};
    void (*onPermissionRead)(Fixture*) = nullptr;
    enum class Echo { Fruit, Empty, Timeout, Ambiguous, Down };
    Echo echo = Echo::Empty;
    std::optional<PresenceSample> replay;
    bool active = false;
    bool colorPhase = true;
    bool badAttempt = false;
    bool injectStale = false;
    bool refuseDrain = false;
    bool refuseDrainOnce = false;
    bool ignoreCancel = false;
    uint32_t pollCostUs = 0;
    uint32_t returnCostUs = 0;
    uint32_t readyAfterMs = 40;
    uint32_t lastDrainUs = 0;
    uint32_t acquisitionStartMs = 0;
    uint32_t attemptId = 0;
    uint32_t pingId = 0;
    unsigned starts = 0;
    unsigned polls = 0;
    unsigned samples = 0;
    unsigned cancellations = 0;
    unsigned abandons = 0;
    uint32_t firstGateMotionMs = 0;
    uint32_t guideReadyMs = 0;
    uint32_t gateOpenMs = 0;
    uint32_t gateCloseStartMs = 0;
    uint32_t clearanceStartedMs = 0;
    uint32_t standbyStartMs = 0;
    uint32_t rehomeGateClosedMs = 0;
    uint32_t rehomeGuideAttachMs = 0;
    std::optional<SystemState> previousTransition;

    SorterSensors ports() {
        return {
            this,
            [](void* ctx) { return static_cast<Fixture*>(ctx)->presence(); },
            [](void* ctx) {
                auto& f = *static_cast<Fixture*>(ctx);
                if (f.refuseDrainOnce) {
                    f.refuseDrainOnce = false;
                    return false;
                }
                return !f.active && !f.refuseDrain;
            },
            [](void* ctx, const AcquisitionProfile& profile) { return static_cast<Fixture*>(ctx)->start(profile); },
            [](void* ctx) { return static_cast<Fixture*>(ctx)->poll(); },
            [](void* ctx) { return static_cast<Fixture*>(ctx)->active; },
            [](void* ctx) { return static_cast<Fixture*>(ctx)->colorPhase; },
            [](void* ctx) {
                auto& f = *static_cast<Fixture*>(ctx);
                f.active = false;
                f.lastDrainUs = micros();
                ++f.abandons;
            },
        };
    }

    std::optional<PresenceSample> presence() {
        TEST_ASSERT_FALSE(active);
        if (micros() - lastDrainUs < 61'000) {
            return std::nullopt;
        }
        lastDrainUs = micros();
        ++samples;
        if (replay) {
            return std::exchange(replay, std::nullopt);
        }
        const auto status = echo == Echo::Timeout ? SizeSensorError::EchoTimeout :
                            echo == Echo::Down ? SizeSensorError::NotInitialized : SizeSensorError::Ok;
        return PresenceSample{++pingId, millis(), status,
            echo == Echo::Fruit ? 100.0f : echo == Echo::Empty ? 165.0f : 145.0f};
    }

    std::optional<uint32_t> start(const AcquisitionProfile& profile) {
        TEST_ASSERT_FALSE(active);
        TEST_ASSERT_EQUAL_UINT32(kProfile.profileId, profile.profileId);
        ++starts;
        acquisitionStartMs = millis();
        active = true;
        return ++attemptId;
    }

    std::optional<AcquisitionResult> poll() {
        TEST_ASSERT_TRUE(active);
        ++polls;
        test_clock::advance(pollCostUs);
        if (sorter.measurementStopRequested()) {
            ++cancellations;
            if (ignoreCancel) {
                return std::nullopt;
            }
            active = false;
            lastDrainUs = micros();
            AcquisitionResult stopped{};
            stopped.error = AcquisitionError::Cancelled;
            return stopped;
        }
        if (millis() - acquisitionStartMs < readyAfterMs) {
            return std::nullopt;
        }
        test_clock::advance(returnCostUs);
        active = false;
        lastDrainUs = micros();
        AcquisitionResult result{};
        result.error = AcquisitionError::Ok;
        result.startedAtMs = injectStale ? acquisitionStartMs - 400 : acquisitionStartMs;
        result.finishedAtMs = millis();
        result.colorStatus = ColorSensorError::Ok;
        result.calibrationStatus = ColorSensorError::Ok;
        result.sizeStatus = SizeSensorError::Ok;
        result.calibratedColor = {.2f, .3f, .4f, .5f, true, acquisitionStartMs};
        float diameterMm = 0;
        TEST_ASSERT_TRUE(calibration::estimateEc01DiameterMm(100.0f, kProfile.size, diameterMm));
        result.measurement = {badAttempt ? attemptId + 1 : attemptId,
            {200, 300, 400, 500, true, acquisitionStartMs},
            {100.0f, diameterMm, true, millis()}, true, {42, CalibrationOrigin::Synthetic}};
        return result;
    }

    void step(uint32_t dtUs = 4'000) {
        test_clock::advance(dtUs);
        const uint32_t now = millis();
        const auto prior = sorter.state();
        const bool gateWasClosed = gate.isReady() && gate.state() == hardware::GateState::Closed;
        const auto attachesBefore = test_servo::attaches.size();
        const auto writes = test_servo::writes.size();
        sorter.tick(now);
        const auto state = sorter.state();
        if (prior == SystemState::Uninitialized) {
            if (!rehomeGateClosedMs && gate.isReady() && gate.state() == hardware::GateState::Closed &&
                (!gateWasClosed || test_servo::attaches.size() > attachesBefore)) {
                rehomeGateClosedMs = millis();
            }
            for (std::size_t i = attachesBefore; i < test_servo::attaches.size(); ++i) {
                if (test_servo::attaches[i].pin == kGuidePin) {
                    rehomeGuideAttachMs = millis();
                }
            }
        }
        bool wroteGate = false;
        bool wroteGuide = false;
        for (std::size_t i = writes; i < test_servo::writes.size(); ++i) {
            const auto& pwm = test_servo::writes[i];
            if (pwm.pin == kGatePin) {
                wroteGate = true;
                TEST_ASSERT_TRUE(prior == SystemState::Uninitialized ||
                                 prior == SystemState::ReleasingFruit ||
                                 prior == SystemState::ClosingGate);
                TEST_ASSERT_TRUE(permission.enabled && !permission.stop && !permission.hardwareFault);
                TEST_ASSERT_FALSE(guide.isMoving());
                if (prior == SystemState::Uninitialized) {
                    TEST_ASSERT_TRUE(permission.rehome && permission.gatePathClear && permission.downstreamClear);
                }
                if (prior == SystemState::ClosingGate) {
                    TEST_ASSERT_TRUE(permission.gatePathClear);
                }
                if (prior == SystemState::ReleasingFruit) {
                    if (!firstGateMotionMs) {
                        firstGateMotionMs = now;
                    }
                    // Independent ordered milestones, without an FSM transition oracle.
                    TEST_ASSERT_TRUE(classifier.calls > 0);
                    TEST_ASSERT_TRUE(firstGateMotionMs - guideReadyMs >= 100u);
                    TEST_ASSERT_TRUE(permission.gatePathClear);
                }
            }
            if (pwm.pin == kGuidePin) {
                wroteGuide = true;
                TEST_ASSERT_TRUE(prior == SystemState::Uninitialized ||
                                 prior == SystemState::PositioningGuide ||
                                 prior == SystemState::ReturningGuide);
                TEST_ASSERT_TRUE(permission.enabled && !permission.stop && !permission.hardwareFault);
                TEST_ASSERT_FALSE(gate.isMoving());
                TEST_ASSERT_EQUAL_INT(500, test_servo::pulseOn(kGatePin));
                TEST_ASSERT_TRUE(permission.downstreamClear);
                if (prior == SystemState::Uninitialized) {
                    TEST_ASSERT_TRUE(permission.rehome && permission.gatePathClear);
                }
            }
        }
        TEST_ASSERT_FALSE(wroteGate && wroteGuide);
        if (prior != state) {
            const auto from = static_cast<unsigned>(prior);
            const auto to = static_cast<unsigned>(state);
            observedEdges[from][to] = true;
            if (previousTransition) {
                observedPairs[static_cast<unsigned>(*previousTransition)][from][to] = true;
            }
            previousTransition = prior;
            if (state == SystemState::FruitDetected) firstGateMotionMs = 0;
            if (state == SystemState::GuideSettling) guideReadyMs = now;
            if (state == SystemState::WaitingSettle) gateOpenMs = now;
            if (state == SystemState::ClosingGate) gateCloseStartMs = now;
            if (state == SystemState::WaitingClearance) clearanceStartedMs = now;
            if (state == SystemState::ReturningGuide) standbyStartMs = now;
        }
    }

    void until(SystemState expected, bool releaseFruit = true, unsigned limit = 1750) {
        for (unsigned i = 0; i < limit && sorter.state() != expected; ++i) {
            if (releaseFruit && sorter.state() == SystemState::ReleasingFruit) {
                echo = Echo::Empty;
            }
            step();
        }
        TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(expected), static_cast<uint8_t>(sorter.state()));
    }

    void boot() {
        TEST_ASSERT_TRUE(sorter.begin());
        until(SystemState::Idle);
        TEST_ASSERT_EQUAL_UINT(2, test_servo::attaches.size());
        TEST_ASSERT_EQUAL_UINT8(kGatePin, test_servo::attaches[0].pin);
        TEST_ASSERT_EQUAL_UINT8(kGuidePin, test_servo::attaches[1].pin);
    }

    void admit() {
        echo = Echo::Fruit;
        until(SystemState::Measuring);
    }

    CycleOutcome success() {
        echo = Echo::Fruit;
        until(SystemState::LoggingAndReset);
        TEST_ASSERT_FALSE(sorter.takeOutcome().has_value());
        step();
        const auto outcome = sorter.takeOutcome();
        TEST_ASSERT_TRUE(outcome.has_value());
        TEST_ASSERT_TRUE(outcome->disposition == CycleDisposition::Success);
        TEST_ASSERT_TRUE(outcome->chamberExit && outcome->commandedOpen && outcome->openAccepted);
        TEST_ASSERT_TRUE(gateCloseStartMs - gateOpenMs >= 1'220u);
        TEST_ASSERT_TRUE(standbyStartMs - clearanceStartedMs >=
                         kPolicy.closedAllowanceMs + kPolicy.downstreamClearanceMs);
        TEST_ASSERT_FALSE(sorter.takeOutcome().has_value());
        step();
        TEST_ASSERT_TRUE(sorter.state() == SystemState::Idle);
        return *outcome;
    }
};

}  // namespace fsm_test
