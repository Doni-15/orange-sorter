#include "application/OrangeSorter.hpp"

#include <Arduino.h>
#include <cstring>
#include <limits>
#include <utility>

#include "detail/AcquisitionChecks.hpp"

namespace orange_sorter::application {
namespace {

using config::SystemConfig;
using hardware::ActuatorError;
using hardware::GateState;
using models::TargetBin;
constexpr auto kStandby = TargetBin::W2_SetengahMatang;
constexpr uint32_t kComparableMs = std::numeric_limits<int32_t>::max();
constexpr uint32_t kDrainWindowMs = (2 * SystemConfig::kHeldColorFaultGapUs +
                                     SystemConfig::kHeldColorFaultTickUs) / 1000;

bool reached(uint32_t now, uint32_t start, uint32_t interval) {
    return now - start >= interval;
}

bool sameProfile(models::MeasurementProvenance a, models::MeasurementProvenance b) {
    return a.profileId == b.profileId && a.origin == b.origin;
}

bool validPolicy(const SortingPolicy& p) {
    for (const uint32_t value : {p.motionTimeoutMs, p.acquisitionTimeoutMs, p.admissionAgeMs,
         p.decisionAgeMs, p.guideSettleMs, p.openAllowanceMs, p.holdMs, p.gateClearanceMs,
         p.releaseTimeoutMs, p.closedAllowanceMs, p.downstreamClearanceMs}) {
        if (value == 0 || value > kComparableMs) {
            return false;
        }
    }
    return p.acquisitionTimeoutMs == SystemConfig::kMeasurementPublicationDeadlineMs &&
           p.holdMs >= SystemConfig::kServoSettleHoldMinMs &&
           p.holdMs <= SystemConfig::kServoSettleHoldMaxMs &&
           p.openAllowanceMs < p.releaseTimeoutMs &&
           p.holdMs < p.releaseTimeoutMs - p.openAllowanceMs &&
           p.gateClearanceMs < p.releaseTimeoutMs &&
           p.guideSettleMs < p.motionTimeoutMs && p.guideSettleMs < p.decisionAgeMs &&
           p.closedAllowanceMs < p.motionTimeoutMs &&
           p.downstreamClearanceMs < p.motionTimeoutMs - p.closedAllowanceMs;
}

CycleReason classifyFaultReason(SorterPermission permission, bool timedOut,
                                bool timingFault, bool interlockLost) {
    if (permission.hardwareFault) {
        return CycleReason::Actuator;
    }
    if (!permission.enabled || permission.stop) {
        return CycleReason::Stop;
    }
    if (timedOut) {
        return CycleReason::Timeout;
    }
    if (timingFault) {
        return CycleReason::Timing;
    }
    return interlockLost ? CycleReason::Interlock : CycleReason::None;
}

}  // namespace

OrangeSorter::OrangeSorter(hardware::ColorSensor&, hardware::SizeSensor&, hardware::GateActuator&,
                           hardware::SortingActuator&, hardware::Display&, classification::IClassifier&,
                           cloud::CloudClient&) {}

OrangeSorter::OrangeSorter(ProductionBindingTag, ProductionSortingBinding binding)
    : io_(LocalSortingBinding{
          binding.sensors,
          binding.tracker,
          binding.gate,
          binding.guide,
          binding.classifier,
          binding.profile,
          binding.policy,
          binding.permission,
          binding.permissionContext,
      }),
      productionBinding_(true),
      productionTimingGateClosed_(binding.productionTimingGateClosed) {}

#if defined(ORANGE_SORTER_NATIVE_FSM_TEST)
OrangeSorter::OrangeSorter(LocalSortingBinding binding) : io_(binding) {}
#endif

bool OrangeSorter::inputsValid() const {
    if (!io_ || !io_->permission) {
        return false;
    }
    const auto& p = io_->sensors;
    const auto& profile = io_->profile;
    const bool originAllowed = productionBinding_
        ? (profile.origin == models::CalibrationOrigin::Physical &&
           productionTimingGateClosed_ && io_->classifier.isReady())
        : (profile.origin == models::CalibrationOrigin::Synthetic);
    return p.context && p.presence && p.drainPresence && p.start && p.poll && p.active && p.heldColorPhase &&
           p.abandon && originAllowed && validPolicy(io_->policy) &&
           io_->tracker.matchesProfile({profile.profileId, profile.origin}, profile.size);
}

bool OrangeSorter::begin() {
    if (running_ || outcome_ || !inputsValid()) {
        return false;
    }
    const auto permission = io_->permission(io_->permissionContext);
    const auto& p = io_->sensors;
    if (!permission.enabled || permission.stop || permission.hardwareFault || !permission.rehome ||
        !permission.gatePathClear || !permission.downstreamClear ||
        p.active(p.context) || !p.drainPresence(p.context)) {
        return false;
    }
    const uint32_t now = millis();
    io_->tracker.reset(now);
    rehome_ = Rehome::Gate;
    cycle_ = {};
    attempt_.reset();
    exitAtMs_.reset();
    standbySinceMs_.reset();
    timing_.reset();
    running_ = true;
    transition(SystemState::Uninitialized, now);
    return true;
}

std::optional<CycleOutcome> OrangeSorter::takeOutcome() {
    return std::exchange(outcome_, std::nullopt);
}

bool OrangeSorter::gateClosed() const {
    return io_->gate.isReady() && io_->gate.state() == GateState::Closed;
}

bool OrangeSorter::guideAt(TargetBin bin) const {
    const auto expected = hardware::SortingActuator::angleForBin(bin);
    return expected && io_->guide.isReady() && !io_->guide.isMoving() &&
           io_->guide.currentAngleDeg() == *expected;
}

bool OrangeSorter::measurementStopRequested() const {
    if (!io_ || state_ != SystemState::Measuring || !running_) {
        return true;
    }
    const auto permission = io_->permission(io_->permissionContext);
    return !permission.enabled || permission.stop || permission.hardwareFault;
}

MeasurementHold OrangeSorter::measurementHold() const {
    if (!io_) {
        return {};
    }
    const bool permitsCleanup = (state_ == SystemState::Measuring || state_ == SystemState::Fault) &&
                                !io_->permission(io_->permissionContext).hardwareFault;
    return {permitsCleanup, gateClosed(), io_->guide.isReady() && !io_->guide.isMoving()};
}

bool OrangeSorter::fruitLive(uint32_t now) const {
    const auto view = io_->tracker.view(now);
    return view.liveEvidence && view.lastEcho == PresenceEcho::FruitRange &&
           view.state == PresenceState::Occupied && view.cycleId == cycle_.cycleId;
}

bool OrangeSorter::emptyLive(uint32_t now) const {
    const auto view = io_->tracker.view(now);
    return view.liveEvidence && view.lastEcho == PresenceEcho::EmptyRange && view.state == PresenceState::Empty;
}

bool OrangeSorter::decisionMatchesBinding() const {
    if (!cycle_.route || !cycle_.route->isRoutable() || !cycle_.route->modelVersion ||
        !attempt_ || !attempt_->finishedAtMs || !io_->classifier.isReady()) {
        return false;
    }
    const char* version = io_->classifier.modelVersion();
    return version && std::strcmp(version, cycle_.route->modelVersion) == 0 &&
           sameProfile(cycle_.route->provenance, {io_->profile.profileId, io_->profile.origin});
}

bool OrangeSorter::decisionFresh(uint32_t nowMs) const {
    return attempt_ && attempt_->finishedAtMs && nowMs - *attempt_->finishedAtMs < io_->policy.decisionAgeMs;
}

bool OrangeSorter::rehomeCanHold() const {
    const auto standby = hardware::SortingActuator::angleForBin(kStandby);
    const bool gateSafe = io_->gate.state() == GateState::Detached || gateClosed();
    const bool guideSafe = guideAt(kStandby) ||
                           (!io_->guide.isReady() && standby && io_->guide.currentAngleDeg() == *standby);
    return rehome_ == Rehome::Gate && gateSafe && guideSafe;
}

void OrangeSorter::transition(SystemState state, uint32_t now) {
    state_ = state;
    stateSinceMs_ = now;
}

bool OrangeSorter::stateDeadlineReached(uint32_t now) const {
    switch (state_) {
        case SystemState::Idle:
        case SystemState::LoggingAndReset:
        case SystemState::Fault:
        case SystemState::Hold:
            return false;
        case SystemState::Measuring:
            return reached(now, stateSinceMs_, io_->policy.acquisitionTimeoutMs);
        case SystemState::WaitingSettle:
            return reached(now, stateSinceMs_, io_->policy.releaseTimeoutMs);
        default:
            return reached(now, stateSinceMs_, io_->policy.motionTimeoutMs);
    }
}

bool OrangeSorter::checkMotionWindow() {
    const auto permission = io_->permission(io_->permissionContext);
    const uint32_t now = millis();
    const bool rehoming = state_ == SystemState::Uninitialized;
    const bool needsGateClear = rehoming || state_ == SystemState::GuideSettling ||
        state_ == SystemState::ReleasingFruit || state_ == SystemState::WaitingSettle ||
        state_ == SystemState::ClosingGate;
    const bool needsDownstreamClear = rehoming || state_ == SystemState::Classifying ||
        state_ == SystemState::PositioningGuide || state_ == SystemState::WaitingClearance ||
        state_ == SystemState::ReturningGuide;
    const bool interlockLost = (rehoming && !permission.rehome) ||
                               (needsGateClear && !permission.gatePathClear) ||
                               (needsDownstreamClear && !permission.downstreamClear);
    const CycleReason reason = classifyFaultReason(
        permission, stateDeadlineReached(now),
        timing_.finish(micros(), false, {}) != TickTiming::Healthy, interlockLost);
    if (reason == CycleReason::None) {
        return true;
    }
    finish(CycleDisposition::Fault, reason, now);
    return false;
}

bool OrangeSorter::standbyStable(uint32_t now) {
    if (!guideAt(kStandby)) {
        standbySinceMs_.reset();
        return false;
    }
    if (!standbySinceMs_) {
        standbySinceMs_ = now;
    }
    return reached(now, *standbySinceMs_, io_->policy.guideSettleMs);
}

void OrangeSorter::finish(CycleDisposition disposition, CycleReason reason, uint32_t now) {
    if (disposition != CycleDisposition::Success) {
        io_->gate.holdCommand();
        io_->guide.holdCommand();
        io_->tracker.reset(now);
        const auto& p = io_->sensors;
        if (!p.active(p.context) && !p.drainPresence(p.context)) {
            if (disposition != CycleDisposition::Fault) {
                reason = CycleReason::Sensor;
            }
            disposition = CycleDisposition::Fault;
        }
        running_ = false;
        transition(disposition == CycleDisposition::Fault ? SystemState::Fault : SystemState::Hold, now);
    }
    if (cycle_.cycleId && !outcome_) {
        cycle_.uptimeMs = now;
        cycle_.disposition = disposition;
        cycle_.reason = reason;
        outcome_ = cycle_;
    }
    cycle_ = {};
    attempt_.reset();
    exitAtMs_.reset();
}

// During rehome the gate is confirmed in the closed command state before the
// guide is attached or moved. Fresh clear evidence is required on each dispatch.
void OrangeSorter::rehome(uint32_t now, SorterPermission permission) {
    if (!permission.rehome || !permission.gatePathClear || !permission.downstreamClear) {
        finish(rehomeCanHold() ? CycleDisposition::Rejected : CycleDisposition::Fault,
               CycleReason::Interlock, now);
        return;
    }
    if (reached(now, stateSinceMs_, io_->policy.motionTimeoutMs)) {
        finish(CycleDisposition::Fault, CycleReason::Timeout, now);
        return;
    }
    if (!emptyLive(now)) {
        if (rehome_ != Rehome::Gate) {
            finish(CycleDisposition::Fault, CycleReason::Presence, now);
        }
        return;
    }
    const bool classifierReady = io_->classifier.isReady();
    if (!checkMotionWindow()) {
        return;
    }
    now = millis();
    if (!classifierReady || !emptyLive(now)) {
        finish(rehomeCanHold() ? CycleDisposition::Rejected : CycleDisposition::Fault,
               classifierReady ? CycleReason::Presence : CycleReason::Classification, now);
        return;
    }
    auto& gate = io_->gate;
    auto& guide = io_->guide;
    switch (rehome_) {
        case Rehome::Gate: {
            if (guide.isMoving()) {
                finish(CycleDisposition::Fault, CycleReason::Interlock, now);
                return;
            }
            const auto attached = gate.begin();
            if (!checkMotionWindow()) {
                return;
            }
            const auto status = attached == ActuatorError::Ok ? gate.commandClose() : attached;
            if (!checkMotionWindow()) {
                return;
            }
            if (status != ActuatorError::Ok) {
                finish(CycleDisposition::Fault, CycleReason::Actuator, millis());
                return;
            }
            rehome_ = Rehome::GateClosing;
            stateSinceMs_ = millis();
            break;
        }
        case Rehome::GateClosing:
            gate.tick(now);
            if (!checkMotionWindow()) {
                return;
            }
            if (!gate.isReady()) {
                finish(CycleDisposition::Fault, CycleReason::Actuator, millis());
            } else if (gateClosed()) {
                rehome_ = Rehome::Guide;
                stateSinceMs_ = millis();
            } else if (!gate.isMoving()) {
                finish(CycleDisposition::Fault, CycleReason::Actuator, millis());
            }
            break;
        case Rehome::Guide:
            // Additive allowance starts at S1 commanded-closed (not physical closed feedback):
            // [stateSinceMs_, +closedAllowanceMs] then [+closedAllowanceMs, +closedAllowanceMs + downstreamClearanceMs].
            if (!gateClosed()) {
                finish(CycleDisposition::Fault, CycleReason::Interlock, now);
            } else if (reached(now, stateSinceMs_,
                               io_->policy.closedAllowanceMs + io_->policy.downstreamClearanceMs)) {
                const auto attached = guide.begin();
                if (!checkMotionWindow()) {
                    return;
                }
                const auto status = attached == ActuatorError::Ok ? guide.commandStandby() : attached;
                if (!checkMotionWindow()) {
                    return;
                }
                if (status != ActuatorError::Ok) {
                    finish(CycleDisposition::Fault, CycleReason::Actuator, millis());
                } else {
                    rehome_ = Rehome::GuideReturning;
                    stateSinceMs_ = millis();
                }
            }
            break;
        case Rehome::GuideReturning:
            if (!gateClosed()) {
                finish(CycleDisposition::Fault, CycleReason::Interlock, now);
                return;
            }
            guide.tick(now);
            if (!checkMotionWindow()) {
                return;
            }
            if (!guide.isReady()) {
                finish(CycleDisposition::Fault, CycleReason::Actuator, millis());
            } else if (standbyStable(millis())) {
                transition(SystemState::Idle, millis());
            } else if (!guideAt(kStandby) && !guide.isMoving()) {
                finish(CycleDisposition::Fault, CycleReason::Actuator, millis());
            }
            break;
    }
}

void OrangeSorter::processPresence(const PresenceUpdate& update, uint32_t now) {
    if (update.view.unexpectedEmpty && cycle_.cycleId && !cycle_.openAccepted) {
        const bool holdSafe = gateClosed() && io_->guide.isReady();
        finish(holdSafe ? CycleDisposition::Rejected : CycleDisposition::Fault,
               holdSafe ? CycleReason::Presence : CycleReason::Interlock, now);
        return;
    }
    if (!update.event) {
        return;
    }
    const auto& event = *update.event;
    if (event.kind == PresenceEventKind::Exit) {
        if (cycle_.openAccepted && cycle_.cycleId == event.cycleId && !exitAtMs_ &&
            (state_ == SystemState::ReleasingFruit || state_ == SystemState::WaitingSettle)) {
            exitAtMs_ = event.capturedAtMs;
            cycle_.chamberExit = true;
        }
        return;
    }
    if (state_ == SystemState::Uninitialized) {
        finish(rehomeCanHold() ? CycleDisposition::Rejected : CycleDisposition::Fault,
               rehomeCanHold() ? CycleReason::StartupOccupied : CycleReason::Presence, now);
    } else if (state_ == SystemState::Idle && !outcome_ && event.cycleId && gateClosed() && guideAt(kStandby)) {
        cycle_.cycleId = event.cycleId;
        transition(SystemState::FruitDetected, now);
    } else {
        finish(CycleDisposition::Fault, CycleReason::Presence, now);
    }
}

void OrangeSorter::classify(uint32_t now) {
    models::ClassificationResult labels{};
    const auto status = classifyCurrentAttempt(*attempt_, *cycle_.attemptId, now, io_->policy.admissionAgeMs,
                                               io_->classifier, labels);
    const auto permission = io_->permission(io_->permissionContext);
    const uint32_t returnedAt = millis();
    const bool late = timing_.finish(micros(), false, {}) != TickTiming::Healthy;
    const CycleReason fault = classifyFaultReason(permission, stateDeadlineReached(returnedAt), late, false);
    if (fault != CycleReason::None) {
        finish(CycleDisposition::Fault, fault, returnedAt);
        return;
    }
    if (status != classification::ClassifierError::Ok) {
        finish(CycleDisposition::Rejected, CycleReason::Classification, millis());
        return;
    }
    cycle_.labels = labels;
    cycle_.route = classification::mapSortingDecision(labels, cycle_.measurement->provenance);
    if (!cycle_.route->isRoutable()) {
        finish(CycleDisposition::Rejected, CycleReason::Classification, millis());
    }
}

void OrangeSorter::advanceGuide(bool returning) {
    const auto bin = returning ? kStandby : cycle_.route->targetBin;
    if (!checkMotionWindow()) {
        return;
    }
    io_->guide.tick(millis());
    if (!returning && io_->guide.isReady()) {
        cycle_.guideCommandDeg = io_->guide.currentAngleDeg();
    }
    if (!checkMotionWindow()) {
        return;
    }
    const uint32_t now = millis();
    if (!io_->guide.isReady()) {
        finish(CycleDisposition::Fault, CycleReason::Actuator, now);
    } else if (guideAt(bin)) {
        if (!returning) {
            cycle_.guideCommandDeg = io_->guide.currentAngleDeg();
            transition(SystemState::GuideSettling, millis());
        } else if (standbyStable(millis())) {
            transition(SystemState::LoggingAndReset, millis());
        }
    } else if (!io_->guide.isMoving()) {
        finish(CycleDisposition::Fault, CycleReason::Actuator, now);
    }
}

void OrangeSorter::advanceGate(bool closing) {
    if (!checkMotionWindow()) {
        return;
    }
    io_->gate.tick(millis());
    const bool opened = !closing && io_->gate.isReady() && io_->gate.state() == GateState::Open;
    cycle_.commandedOpen |= opened;
    if (!checkMotionWindow()) {
        return;
    }
    const uint32_t now = millis();
    if (!io_->gate.isReady()) {
        finish(CycleDisposition::Fault, CycleReason::Actuator, now);
    } else if (closing && gateClosed()) {
        transition(SystemState::WaitingClearance, millis());
    } else if (opened) {
        transition(SystemState::WaitingSettle, millis());
    } else if (!io_->gate.isMoving()) {
        finish(CycleDisposition::Fault, CycleReason::Actuator, now);
    }
}

void OrangeSorter::advance(uint32_t now, SorterPermission permission) {
    const auto& p = io_->sensors;
    const auto& policy = io_->policy;
    const bool stateExpired = reached(now, stateSinceMs_, policy.motionTimeoutMs);
    switch (state_) {
        case SystemState::Uninitialized:
            rehome(now, permission);
            break;
        case SystemState::Idle:
            if (!gateClosed() || !guideAt(kStandby)) {
                finish(CycleDisposition::Fault, CycleReason::Actuator, now);
            }
            break;
        case SystemState::FruitDetected: {
            if (!gateClosed() || !guideAt(kStandby)) {
                finish(CycleDisposition::Fault, CycleReason::Interlock, now);
                break;
            }
            if (!fruitLive(now)) {
                finish(CycleDisposition::Rejected, CycleReason::Presence, now);
                break;
            }
            if (!p.drainPresence(p.context)) {
                finish(CycleDisposition::Fault, CycleReason::Sensor, now);
                break;
            }
            io_->tracker.invalidateEvidence(now);
            attemptBeganAtMs_ = millis();
            transition(SystemState::Measuring, attemptBeganAtMs_);
            cycle_.attemptId = p.start(p.context, io_->profile);
            attemptAdmittedAtMs_ = millis();
            if (!cycle_.attemptId || *cycle_.attemptId == 0 ||
                (lastAttemptId_ && (*cycle_.attemptId == lastAttemptId_ ||
                                   *cycle_.attemptId - lastAttemptId_ > kComparableMs))) {
                cycle_.attemptId.reset();
                finish(CycleDisposition::Fault, CycleReason::Sensor, millis());
            } else {
                lastAttemptId_ = *cycle_.attemptId;
            }
            break;
        }
        case SystemState::Measuring: {
            if (!gateClosed() || !guideAt(kStandby)) {
                finish(CycleDisposition::Fault, CycleReason::Interlock, now);
                break;
            }
            if (reached(now, stateSinceMs_, policy.acquisitionTimeoutMs)) {
                finish(CycleDisposition::Fault, CycleReason::Timeout, now);
                break;
            }
            const bool heldColor = p.heldColorPhase(p.context);
            const auto result = p.poll(p.context);
            const auto currentPermission = io_->permission(io_->permissionContext);
            const uint32_t returnedAt = millis();
            const TickTiming pollTiming = timing_.finish(micros(), heldColor, measurementHold());
            const CycleReason fault = classifyFaultReason(
                currentPermission, stateDeadlineReached(returnedAt), pollTiming != TickTiming::Healthy, false);
            if (fault != CycleReason::None) {
                finish(CycleDisposition::Fault, fault, returnedAt);
                if (pollTiming == TickTiming::Overrun && p.active(p.context)) {
                    p.abandon(p.context);
                }
                break;
            }
            if (!result) {
                break;
            }
            const auto& m = result->measurement;
            const bool current = result->startedAtMs && result->finishedAtMs &&
                *result->startedAtMs - attemptBeganAtMs_ <= attemptAdmittedAtMs_ - attemptBeganAtMs_ &&
                *result->finishedAtMs - *result->startedAtMs < policy.acquisitionTimeoutMs &&
                *result->finishedAtMs - *result->startedAtMs <= returnedAt - *result->startedAtMs &&
                !reached(returnedAt, stateSinceMs_, policy.acquisitionTimeoutMs);
            if (p.active(p.context) || !current || !m.complete || !m.color.valid || !m.size.valid ||
                result->error != AcquisitionError::Ok || m.sequenceId != *cycle_.attemptId ||
                !sameProfile(m.provenance, {io_->profile.profileId, io_->profile.origin}) ||
                !admitsCurrentAttempt(*result, *cycle_.attemptId, returnedAt, policy.admissionAgeMs) ||
                detail::validateSize(*result->sizeStatus, m.size, true, io_->profile) != AcquisitionError::Ok) {
                finish(CycleDisposition::Fault, CycleReason::Sensor, returnedAt);
                break;
            }
            attempt_ = result;
            cycle_.measurement = m;
            transition(SystemState::Classifying, returnedAt);
            break;
        }
        case SystemState::Classifying:
            if (stateExpired || !gateClosed() || !guideAt(kStandby) || !permission.downstreamClear) {
                finish(CycleDisposition::Fault, stateExpired ? CycleReason::Timeout : CycleReason::Interlock, now);
            } else if (!cycle_.route) {
                classify(now);
            } else {
                const bool ready = decisionMatchesBinding() && decisionFresh(millis());
                if (!checkMotionWindow()) {
                    break;
                }
                if (!ready) {
                    finish(CycleDisposition::Rejected, CycleReason::Classification, millis());
                } else {
                    const auto status = io_->guide.commandBin(cycle_.route->targetBin);
                    if (!checkMotionWindow()) {
                        break;
                    }
                    if (status != ActuatorError::Ok) {
                        finish(CycleDisposition::Fault, CycleReason::Actuator, millis());
                    } else {
                        transition(SystemState::PositioningGuide, millis());
                    }
                }
            }
            break;
        case SystemState::PositioningGuide:
            if (stateExpired || !gateClosed() || !permission.downstreamClear) {
                finish(CycleDisposition::Fault, stateExpired ? CycleReason::Timeout : CycleReason::Interlock, now);
            } else {
                const bool ready = decisionMatchesBinding() && decisionFresh(millis());
                if (!checkMotionWindow()) {
                    break;
                }
                if (!ready) {
                    finish(CycleDisposition::Fault, CycleReason::Interlock, millis());
                } else {
                    advanceGuide(false);
                }
            }
            break;
        case SystemState::GuideSettling:
            if (stateExpired || !gateClosed() || !guideAt(cycle_.route->targetBin)) {
                finish(CycleDisposition::Fault, stateExpired ? CycleReason::Timeout : CycleReason::Interlock, now);
            } else {
                const bool ready = decisionMatchesBinding() && decisionFresh(millis());
                if (!ready) {
                    if (!checkMotionWindow()) {
                        break;
                    }
                    finish(CycleDisposition::Fault, CycleReason::Interlock, millis());
                    break;
                }
                const uint32_t readyAt = millis();
                const CycleReason readyFault = classifyFaultReason(
                    io_->permission(io_->permissionContext), stateDeadlineReached(readyAt),
                    timing_.finish(micros(), false, {}) != TickTiming::Healthy, false);
                if (readyFault != CycleReason::None) {
                    finish(CycleDisposition::Fault, readyFault, readyAt);
                    break;
                }
                if (permission.gatePathClear && reached(millis(), stateSinceMs_, policy.guideSettleMs) &&
                    fruitLive(millis()) && checkMotionWindow()) {
                    if (!io_->tracker.authorizeExit(cycle_.cycleId, millis())) {
                        finish(CycleDisposition::Fault, CycleReason::Actuator, millis());
                        break;
                    }
                    if (!checkMotionWindow()) {
                        break;
                    }
                    // Commit a fresh decision at the last timestamp before dispatch. The ramp
                    // that follows is governed by the existing motion deadline and interlocks.
                    const uint32_t dispatchAt = millis();
                    if (!decisionFresh(dispatchAt)) {
                        finish(CycleDisposition::Fault, CycleReason::Interlock, dispatchAt);
                        break;
                    }
                    cycle_.openAccepted = io_->gate.commandOpen() == ActuatorError::Ok;
                    if (checkMotionWindow() && cycle_.openAccepted) {
                        transition(SystemState::ReleasingFruit, millis());
                    } else if (running_) {
                        finish(CycleDisposition::Fault, CycleReason::Actuator, millis());
                    }
                }
            }
            break;
        case SystemState::ReleasingFruit:
            if (stateExpired || !permission.gatePathClear || !guideAt(cycle_.route->targetBin)) {
                finish(CycleDisposition::Fault, stateExpired ? CycleReason::Timeout : CycleReason::Interlock, now);
            } else {
                const bool ready = decisionMatchesBinding();
                if (!checkMotionWindow()) {
                    break;
                }
                if (!ready) {
                    finish(CycleDisposition::Fault, CycleReason::Interlock, millis());
                } else {
                    advanceGate(false);
                }
            }
            break;
        case SystemState::WaitingSettle:
            if (!guideAt(cycle_.route->targetBin) || !io_->gate.isReady() || io_->gate.state() != GateState::Open) {
                finish(CycleDisposition::Fault, CycleReason::Actuator, now);
            } else if (reached(now, stateSinceMs_, policy.releaseTimeoutMs)) {
                finish(CycleDisposition::Fault, CycleReason::Timeout, now);
            } else if (exitAtMs_ && emptyLive(now) && permission.gatePathClear &&
                       reached(now, stateSinceMs_, policy.openAllowanceMs + policy.holdMs) &&
                       reached(now, *exitAtMs_, policy.gateClearanceMs)) {
                if (!checkMotionWindow()) {
                    break;
                }
                const auto status = io_->gate.commandClose();
                if (!checkMotionWindow()) {
                    break;
                }
                if (status != ActuatorError::Ok) {
                    finish(CycleDisposition::Fault, CycleReason::Actuator, millis());
                } else {
                    transition(SystemState::ClosingGate, millis());
                }
            }
            break;
        case SystemState::ClosingGate:
            if (stateExpired || !permission.gatePathClear || !emptyLive(now) || !guideAt(cycle_.route->targetBin)) {
                finish(CycleDisposition::Fault, stateExpired ? CycleReason::Timeout : CycleReason::Interlock, now);
            } else {
                advanceGate(true);
            }
            break;
        case SystemState::WaitingClearance:
            // Additive clearance starts at S1 commanded-closed (not physical closed feedback):
            // closedAllowanceMs must elapse first, followed by downstreamClearanceMs.
            if (stateExpired || !gateClosed() || !guideAt(cycle_.route->targetBin)) {
                finish(CycleDisposition::Fault, stateExpired ? CycleReason::Timeout : CycleReason::Interlock, now);
            } else if (permission.downstreamClear && emptyLive(now) &&
                       reached(now, stateSinceMs_, policy.closedAllowanceMs + policy.downstreamClearanceMs)) {
                if (!checkMotionWindow()) {
                    break;
                }
                const auto status = io_->guide.commandStandby();
                if (!checkMotionWindow()) {
                    break;
                }
                if (status != ActuatorError::Ok) {
                    finish(CycleDisposition::Fault, CycleReason::Actuator, millis());
                } else {
                    standbySinceMs_.reset();
                    transition(SystemState::ReturningGuide, millis());
                }
            }
            break;
        case SystemState::ReturningGuide:
            if (stateExpired || !gateClosed() || !permission.downstreamClear || !emptyLive(now)) {
                finish(CycleDisposition::Fault, stateExpired ? CycleReason::Timeout : CycleReason::Interlock, now);
            } else {
                advanceGuide(true);
            }
            break;
        case SystemState::LoggingAndReset:
            if (!gateClosed() || !guideAt(kStandby) || !permission.downstreamClear || !emptyLive(now)) {
                finish(CycleDisposition::Fault, CycleReason::Interlock, now);
            } else if (!cycle_.cycleId && !outcome_) {
                transition(SystemState::Idle, now);
            }
            break;
        case SystemState::Fault:
        case SystemState::Hold:
            break;
    }
}

void OrangeSorter::tick(uint32_t) {
    if (!io_) {
        return;
    }

    const uint32_t startedUs = micros();
    const uint32_t entryNow = millis();
    const auto& p = io_->sensors;
    const bool heldColor = p.active(p.context) && p.heldColorPhase(p.context);
    const auto hold = measurementHold();
    const auto gap = timing_.begin(startedUs, heldColor, hold);
    if (!running_) {
        // In a terminal state the only remaining work is bounded sensor cleanup.
        // An active undrained attempt prevents recovery through begin().
        // Option A: Wire cleanup is forbidden whenever validated hold preconditions fail.
        if (state_ == SystemState::Fault && p.active(p.context)) {
            if (!hold.allowsWire() || gap == TickTiming::Overrun ||
                reached(entryNow, stateSinceMs_, kDrainWindowMs)) {
                p.abandon(p.context);
            } else {
                p.poll(p.context);
                if (p.active(p.context) &&
                    timing_.finish(micros(), heldColor, measurementHold()) == TickTiming::Overrun) {
                    p.abandon(p.context);
                }
            }
        }
        return;
    }

    const auto before = io_->permission(io_->permissionContext);
    const CycleReason entryFault = classifyFaultReason(
        before, stateDeadlineReached(entryNow), gap != TickTiming::Healthy, false);
    if (entryFault != CycleReason::None) {
        finish(CycleDisposition::Fault, entryFault, entryNow);
        if (gap == TickTiming::Overrun && p.active(p.context)) {
            p.abandon(p.context);
        }
        return;
    }

    const auto startingState = state_;
    std::optional<PresenceSample> sample;
    if (state_ != SystemState::Measuring && state_ != SystemState::FruitDetected) {
        sample = p.presence(p.context);
    }
    const auto afterSample = io_->permission(io_->permissionContext);
    const uint32_t freshNow = millis();
    const TickTiming sampleTiming = timing_.finish(micros(), heldColor, measurementHold());
    const CycleReason sampleFault = classifyFaultReason(
        afterSample, stateDeadlineReached(freshNow), sampleTiming != TickTiming::Healthy, false);
    if (sampleFault != CycleReason::None) {
        finish(CycleDisposition::Fault, sampleFault, freshNow);
        if (sampleTiming == TickTiming::Overrun && p.active(p.context)) {
            p.abandon(p.context);
        }
        return;
    }
    if (sample) {
        if (sample->status == hardware::SizeSensorError::NotInitialized) {
            finish(CycleDisposition::Fault, CycleReason::Sensor, freshNow);
            return;
        }
        const auto observed = io_->tracker.observe(*sample, freshNow);
        const uint32_t observedAt = millis();
        if (stateDeadlineReached(observedAt)) {
            finish(CycleDisposition::Fault, CycleReason::Timeout, observedAt);
            return;
        }
        processPresence(observed, observedAt);
    }
    if (running_ && state_ == startingState) {
        advance(millis(), afterSample);
    }
    if (!running_) {
        return;
    }

    const auto after = io_->permission(io_->permissionContext);
    // Use the held permission captured before a measurement starts or finishes
    // changing state. A non-healthy color slot can contain faults only.
    const uint32_t returnedAt = millis();
    const auto duration = timing_.finish(micros(), heldColor, measurementHold());
    const CycleReason postFault = classifyFaultReason(after, false, duration != TickTiming::Healthy, false);
    if (postFault != CycleReason::None) {
        finish(CycleDisposition::Fault, postFault, returnedAt);
        if (duration == TickTiming::Overrun && p.active(p.context)) {
            p.abandon(p.context);
        }
    } else if (startingState == SystemState::LoggingAndReset && state_ == startingState && cycle_.cycleId &&
               cycle_.openAccepted && cycle_.commandedOpen && cycle_.chamberExit) {
        finish(CycleDisposition::Success, CycleReason::None, returnedAt);
    }
}

}  // namespace orange_sorter::application
