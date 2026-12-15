#include "diagnostics/HardwareDiagnostics.hpp"

#include <cstdio>
#include <cstring>

#include "application/SortingOutcomePipeline.hpp"
#include "classification/SortingDecision.hpp"
#include "cloud/OfflineRecordQueue.hpp"
#include "config/HardwareConfig.hpp"
#include "config/SystemConfig.hpp"

namespace orange_sorter::diagnostics {
namespace {

using namespace orange_sorter::application;
using namespace orange_sorter::classification;
using namespace orange_sorter::cloud;
using namespace orange_sorter::hardware;
using namespace orange_sorter::models;

constexpr uint32_t kS1OpenSettleHoldMs = 500u;

void copyStr(char* dst, std::size_t cap, const char* src) {
    if (dst == nullptr || cap == 0u) {
        return;
    }
    if (src == nullptr) {
        dst[0] = '\0';
        return;
    }
    const std::size_t len = std::strlen(src);
    const std::size_t n = len < (cap - 1u) ? len : (cap - 1u);
    if (n > 0u) {
        std::memcpy(dst, src, n);
    }
    dst[n] = '\0';
}

bool eqIgnoreCase(const char* a, const char* b) {
    if (a == nullptr || b == nullptr) {
        return false;
    }
    while (*a != '\0' && *b != '\0') {
        char ca = *a++;
        char cb = *b++;
        if (ca >= 'a' && ca <= 'z') {
            ca = static_cast<char>(ca - 'a' + 'A');
        }
        if (cb >= 'a' && cb <= 'z') {
            cb = static_cast<char>(cb - 'a' + 'A');
        }
        if (ca != cb) {
            return false;
        }
    }
    return *a == '\0' && *b == '\0';
}

bool elapsedReached(uint32_t nowMs, uint32_t sinceMs, uint32_t windowMs) {
    return static_cast<uint32_t>(nowMs - sinceMs) >= windowMs;
}

void appendPipeSeparated(char* dst, std::size_t cap, const char* item) {
    if (dst == nullptr || cap == 0u || item == nullptr || item[0] == '\0') {
        return;
    }
    const std::size_t cur = std::strlen(dst);
    if (cur > 0u && cur + 1u < cap) {
        dst[cur] = '|';
        dst[cur + 1u] = '\0';
    }
    const std::size_t afterSep = std::strlen(dst);
    if (afterSep + 1u < cap) {
        copyStr(dst + afterSep, cap - afterSep, item);
    }
}

// Isolated diagnostic-only static scratch instances for Tests 13 & 14 (zero stack bloat on ESP32;
// zero contamination of production counters/logs/queue; strictly excluded from production ELF).
struct DiagSinkBuffer {
    char data[512]{};
    std::size_t len = 0u;
    void reset() {
        len = 0u;
        data[0] = '\0';
    }
    static bool ready(void*) { return true; }
    static std::size_t avail(void* ctx) {
        const auto& s = *static_cast<const DiagSinkBuffer*>(ctx);
        return s.len < (sizeof(s.data) - 1u) ? (sizeof(s.data) - 1u - s.len) : 0u;
    }
    static std::size_t write(void* ctx, const uint8_t* bytes, std::size_t n) {
        auto& s = *static_cast<DiagSinkBuffer*>(ctx);
        const std::size_t room = avail(ctx);
        const std::size_t take = n < room ? n : room;
        if (take > 0u) {
            std::memcpy(s.data + s.len, bytes, take);
            s.len += take;
            s.data[s.len] = '\0';
        }
        return take;
    }
};

DiagSinkBuffer gDiagSink{};
OfflineRecordQueue gDiagIsolatedQueue{};

}  // namespace

const char* diagnosticStatusToString(DiagnosticStatus status) {
    switch (status) {
        case DiagnosticStatus::NotRun: return "NOT_RUN";
        case DiagnosticStatus::Running: return "RUNNING";
        case DiagnosticStatus::Pass: return "PASS";
        case DiagnosticStatus::Fail: return "FAIL";
        case DiagnosticStatus::Skipped: return "SKIPPED";
        case DiagnosticStatus::Blocked: return "BLOCKED";
        case DiagnosticStatus::Aborted: return "ABORTED";
        default: return "UNKNOWN";
    }
}

const char* verificationDomainToString(VerificationDomain domain) {
    switch (domain) {
        case VerificationDomain::SoftwareCheck: return "Software check";
        case VerificationDomain::MeasuredHardwareObservation: return "Measured hardware observation";
        case VerificationDomain::OperatorConfirmedObservation: return "Operator-confirmed observation";
        case VerificationDomain::CloudDashboardConfirmation: return "Cloud dashboard confirmation";
        default: return "Unknown";
    }
}

const char* troubleshootingHintForReason(const char* failureReason) {
    if (failureReason == nullptr || failureReason[0] == '\0') {
        return "None";
    }
    if (std::strstr(failureReason, "Interlock") != nullptr) {
        return "Ensure S1 gate is closed/safe and no actuator is moving before commanding S2.";
    }
    if (std::strstr(failureReason, "ModelNotReady") != nullptr) {
        return "Await AI team Stage 8B RfModel.hpp + golden vectors; use 12S for software-only check.";
    }
    if (std::strstr(failureReason, "TimingGateOpen") != nullptr) {
        return "Run [env:timing_10a] and [env:timing_14_blynk] empirical checks before closing gate.";
    }
    if (std::strstr(failureReason, "Credentials") != nullptr ||
        std::strstr(failureReason, "WifiNotConnected") != nullptr) {
        return "Copy Secrets.hpp.example -> Secrets.hpp (gitignored) with isolated test WiFi/Blynk.";
    }
    if (std::strstr(failureReason, "DeviceNotFound") != nullptr ||
        std::strstr(failureReason, "I2C") != nullptr) {
        return "Check GPIO 21 (SDA) / GPIO 22 (SCL), 3.3 V supply, and common GND.";
    }
    if (std::strstr(failureReason, "EchoTimeout") != nullptr) {
        return "Verify HC-SR04 5 V Rail B, TRIG=GPIO5, and ECHO 1.2k/2k divider to GPIO18.";
    }
    if (std::strstr(failureReason, "OperatorObservedMismatch") != nullptr) {
        return "Inspect 5 V Rail B PSU under load (>=4.75 V), horn alignment, and mechanical stops.";
    }
    if (std::strstr(failureReason, "ConfirmationTimeout") != nullptr) {
        return "Respond Y/N/S within confirmation timeout or enter 00 to abort safely.";
    }
    if (std::strstr(failureReason, "OledDeferred") != nullptr) {
        return "Physical SSD1306 OLED is deferred in MVP v1 BOM; connect 0x3C module to test.";
    }
    if (std::strstr(failureReason, "ActuatorFault") != nullptr) {
        return "Actuator entered Fault or lost readiness mid-motion; inspect 5V Rail B PSU & horn/wiring.";
    }
    if (std::strstr(failureReason, "BlynkAuthFailed") != nullptr) {
        return "Verify isolated test device BLYNK_AUTH_TOKEN & BLYNK_TEMPLATE_ID in local Secrets.hpp.";
    }
    return "Inspect wiring, power rails, Serial diagnostics log, and operator recovery runbook.";
}

void applyDiagnosticActuatorContainment(GateActuator& gate,
                                        SortingActuator& guide,
                                        const StateContainmentPlan& plan) {
    // State-specific safe containment (C-01):
    // Freeze any actively slewing ramp immediately via holdCommand() so targets are cancelled
    // and actuators stop moving without unconditional detach or blind close.
    if (gate.isReady() && gate.isMoving()) {
        gate.holdCommand();
    } else if (plan.gateS1Action == ActuatorContainmentAction::HoldClosedCommand &&
               gate.isReady() && gate.state() == GateState::Closed) {
        (void)gate.commandClose();
    }
    if (guide.isReady() && guide.isMoving()) {
        guide.holdCommand();
    }
}

HardwareDiagnostics::HardwareDiagnostics(DiagIoPort io, DiagHardwarePort hw) : io_(io), hw_(hw) {
    initRecordMetadata();
}

void HardwareDiagnostics::initRecordMetadata() {
    auto initSlot = [&](DiagnosticTestSlot slot, const char* id, const char* comp,
                        const char* expected, VerificationDomain domain) {
        auto& r = records_[static_cast<std::size_t>(slot)];
        r = DiagnosticRecord{};
        r.testId = id;
        r.component = comp;
        r.expectedBehavior = expected;
        r.domain = domain;
        r.status = DiagnosticStatus::NotRun;
    };

    initSlot(DiagnosticTestSlot::T01_S1Gate, "01", "S1_SG90_Gate",
             "Smooth ramp open->settle->close confirmed by operator",
             VerificationDomain::OperatorConfirmedObservation);
    initSlot(DiagnosticTestSlot::T02_S2MentahW1, "02", "S2_MG996R_W1_Mentah",
             "S1 safe + smooth ramp to W1 Mentah confirmed by operator",
             VerificationDomain::OperatorConfirmedObservation);
    initSlot(DiagnosticTestSlot::T03_S2SetengahMatangW2, "03", "S2_MG996R_W2_SetMatang",
             "S1 safe + smooth ramp to W2 Set.Matang confirmed by operator",
             VerificationDomain::OperatorConfirmedObservation);
    initSlot(DiagnosticTestSlot::T04_S2MatangW3, "04", "S2_MG996R_W3_Matang",
             "S1 safe + smooth ramp to W3 Matang confirmed by operator",
             VerificationDomain::OperatorConfirmedObservation);
    initSlot(DiagnosticTestSlot::T05_S2Standby, "05", "S2_MG996R_Standby",
             "S1 safe + smooth ramp to standby confirmed by operator",
             VerificationDomain::OperatorConfirmedObservation);
    initSlot(DiagnosticTestSlot::T06_Tcs34725Rgbc, "06", "TCS34725_Color",
             "Valid non-saturated raw RGBC + 10x avg (calibrated accuracy requires Stage 5B)",
             VerificationDomain::MeasuredHardwareObservation);
    initSlot(DiagnosticTestSlot::T07_HcSr04Distance, "07", "HCSR04_Ultrasonic",
             "Valid non-timeout raw distance mm (EC-01 diameter accuracy requires Stage 5B)",
             VerificationDomain::MeasuredHardwareObservation);
    initSlot(DiagnosticTestSlot::T08_OledDisplay, "08", "SSD1306_OLED",
             "Diagnostic frame visible + TCS34725 I2C coexistence confirmed by operator",
             VerificationDomain::OperatorConfirmedObservation);
    initSlot(DiagnosticTestSlot::T09_WifiConnect, "09", "WiFi_STA",
             "Non-blocking STA connect with valid non-zero IPv4 via Core-0 worker",
             VerificationDomain::MeasuredHardwareObservation);
    initSlot(DiagnosticTestSlot::T10_NtpSync, "10", "NTP_UTC_WIB",
             "Valid UTC/WIB sync via Core-0 worker (honest UPTIME_MS fallback if unsynced)",
             VerificationDomain::MeasuredHardwareObservation);
    initSlot(DiagnosticTestSlot::T11_BlynkCloud, "11", "Blynk_Cloud_Isolated",
             "Probe submitted to isolated test device + dashboard update confirmed by operator",
             VerificationDomain::CloudDashboardConfirmation);
    initSlot(DiagnosticTestSlot::T12_AiActualModel, "12", "AI_RandomForest_Actual",
             "Actual Stage 8B RF model ready & verified (BLOCKED until RF integrated)",
             VerificationDomain::SoftwareCheck);
    initSlot(DiagnosticTestSlot::T12S_AiSyntheticSoftware, "12S", "AI_Synthetic_Software",
             "Deterministic 9-combo routing & Unknown fail-closed check (SYNTHETIC_SOFTWARE_ONLY)",
             VerificationDomain::SoftwareCheck);
    initSlot(DiagnosticTestSlot::T13_LoggerCounterIsolated, "13", "Logger_Counter_Isolated",
             "Isolated CSV + confirmed-exit counter parity with zero production contamination",
             VerificationDomain::SoftwareCheck);
    initSlot(DiagnosticTestSlot::T14_OfflineQueueIsolated, "14", "OfflineQueue_Isolated",
             "Isolated FIFO ordering, RejectNewest overflow & timestamp preservation",
             VerificationDomain::SoftwareCheck);
    initSlot(DiagnosticTestSlot::T15_IntegratedSortingCycle, "15", "Integrated_FSM_Cycle",
             "Controlled single sorting cycle via actual OrangeSorter FSM + all readiness gates",
             VerificationDomain::OperatorConfirmedObservation);
    initSlot(DiagnosticTestSlot::T16_DiagnosticSummary, "16", "Diagnostic_Summary_CSV",
             "Emit session summary table and 9-column RFC-4180 CSV report",
             VerificationDomain::SoftwareCheck);
    initSlot(DiagnosticTestSlot::T17_BootBusSelfCheck, "17", "Boot_Bus_SelfCheck",
             "Passive I2C scan, DISARMED boot check, and heap telemetry (zero actuator motion)",
             VerificationDomain::MeasuredHardwareObservation);
    initSlot(DiagnosticTestSlot::T18_SafeFaultContainment, "18", "FaultSupervisor_Containment",
             "State-specific containment & remote V4=1 recovery bypass rejection verified",
             VerificationDomain::SoftwareCheck);
}

void HardwareDiagnostics::stampVersion(DiagnosticRecord& rec) {
    if (!hw_.bound()) {
        copyStr(rec.versionInfo, sizeof(rec.versionInfo), "UNBOUND");
        return;
    }
    const auto rd = hw_.readReadiness(hw_.context);
    std::snprintf(rec.versionInfo, sizeof(rec.versionInfo), "%s|%s|%s",
                  rd.firmwareVersion ? rd.firmwareVersion : "FW",
                  rd.calibrationOrigin ? rd.calibrationOrigin : "PROVISIONAL",
                  rd.modelVersion ? rd.modelVersion : "UNINITIALIZED");
}

bool HardwareDiagnostics::begin(uint32_t nowMs, const DiagConfig& config) {
    if (!io_.bound() || !hw_.bound()) {
        initialized_ = false;
        return false;
    }
    config_ = config;
    initRecordMetadata();
    activeState_ = ActiveState::Idle;
    autoSortingDisarmed_ = true;  // Strictly DISARMED at startup (zero automatic actuator motion)
    s1ClosedOperatorConfirmed_ = false;  // Requires Menu 01 cycle + operator Y confirmation before S2
    lineLen_ = 0u;
    lineOverflow_ = false;
    invalidCommandCount_ = 0u;
    duplicateRejectedCount_ = 0u;
    abortCount_ = 0u;
    initialized_ = true;
    (void)nowMs;
    printMenu();
    return true;
}

void HardwareDiagnostics::printMenu() {
    if (!io_.bound()) {
        return;
    }
    io_.writeText(io_.context,
                  "\n=== ORANGE SORTER INTERACTIVE HARDWARE DIAGNOSTICS (STD-DIAG-01) ===\n"
                  "AUTO-SORTING: DISARMED | STARTUP MOTION: NONE | NO RAW PWM BYPASS\n"
                  " 00 - ABORT (Immediate State-Specific Safe Containment)\n"
                  " 01 - S1 Gate Open/Close (SG90, requires operator pre-check & Y/N/S)\n"
                  " 02 - S2 Mentah / W1     (MG996R, S1 interlock + pre-check & Y/N/S)\n"
                  " 03 - S2 Set.Matang / W2 (MG996R, S1 interlock + pre-check & Y/N/S)\n"
                  " 04 - S2 Matang / W3     (MG996R, S1 interlock + pre-check & Y/N/S)\n"
                  " 05 - S2 Standby         (MG996R, S1 interlock + pre-check & Y/N/S)\n"
                  " 06 - TCS34725 RGBC      (Raw + 10x avg; RAW_ONLY before Stage 5B)\n"
                  " 07 - HC-SR04 Distance   (Raw mm; EC-01 accuracy requires Stage 5B)\n"
                  " 08 - OLED SSD1306       (Isolated frame + TCS34725 coexistence + Y/N/S)\n"
                  " 09 - WiFi STA           (Non-blocking Core-0 worker connectivity)\n"
                  " 10 - NTP UTC/WIB        (Core-0 sync + honest UPTIME_MS fallback)\n"
                  " 11 - Blynk Cloud        (Isolated test device + dashboard Y/N/S)\n"
                  " 12 - AI Actual Model    (BLOCKED until Stage 8B RF model ready)\n"
                  " 12S- AI Synthetic Check (Software-only 9-combo deterministic fixture)\n"
                  " 13 - Logger & Counter   (Isolated diagnostic check, 0 prod impact)\n"
                  " 14 - Offline Queue      (Isolated FIFO/overflow check, 0 prod impact)\n"
                  " 15 - Controlled Cycle   (Actual OrangeSorter FSM + all readiness gates)\n"
                  " 16 - Summary & CSV      (Session counts + 9-col machine-readable CSV)\n"
                  " 17 - Boot/Bus SelfCheck (Passive I2C/GPIO/heap check, 0 motion)\n"
                  " 18 - Safe Fault Check   (Containment & remote V4=1 bypass rejection)\n"
                  "Enter menu code (or ? for menu):\n");
}

void HardwareDiagnostics::pollSerial(uint32_t nowMs) {
    // Bounded read: process at most kDiagLineBufferCap bytes per tick so loop never stalls.
    for (std::size_t n = 0u; n < kDiagLineBufferCap; ++n) {
        const int ch = io_.readChar(io_.context);
        if (ch < 0) {
            break;
        }
        if (ch == '\r' || ch == '\n') {
            if (lineOverflow_) {
                ++invalidCommandCount_;
                io_.writeText(io_.context, "WARN: Input too long (>63 chars); discarded.\n");
            } else if (lineLen_ > 0u) {
                lineBuf_[lineLen_] = '\0';
                submitLine(lineBuf_, nowMs);
            }
            lineLen_ = 0u;
            lineOverflow_ = false;
        } else if (lineLen_ + 1u < kDiagLineBufferCap && ch >= ' ' && ch <= '~') {
            lineBuf_[lineLen_++] = static_cast<char>(ch);
        } else {
            lineOverflow_ = true;
        }
    }
}

void HardwareDiagnostics::finishTest(DiagnosticTestSlot slot,
                                     DiagnosticStatus status,
                                     const char* actualObs,
                                     const char* failureReason,
                                     uint32_t nowMs) {
    auto& rec = records_[static_cast<std::size_t>(slot)];
    rec.status = status;
    copyStr(rec.actualObservation, sizeof(rec.actualObservation), actualObs);
    copyStr(rec.failureReason, sizeof(rec.failureReason), failureReason);
    rec.timestampUptimeMs = nowMs;
    stampVersion(rec);

    char msg[256]{};
    std::snprintf(msg, sizeof(msg), "[TEST %s | %s] %s | obs=%s | reason=%s\n",
                  rec.testId, rec.component, diagnosticStatusToString(rec.status),
                  rec.actualObservation, rec.failureReason[0] ? rec.failureReason : "None");
    io_.writeText(io_.context, msg);
    if (rec.failureReason[0] != '\0') {
        std::snprintf(msg, sizeof(msg), "  HINT: %s\n", troubleshootingHintForReason(rec.failureReason));
        io_.writeText(io_.context, msg);
    }
}

void HardwareDiagnostics::invalidateS1ConfirmationIfNeeded(const DiagServoSnapshot& srv) {
    if (!srv.gateReady || srv.gateState != GateState::Closed || srv.gateMoving) {
        s1ClosedOperatorConfirmed_ = false;
    }
}

bool HardwareDiagnostics::isS1SafeForS2(const DiagServoSnapshot& srv) const {
    return s1ClosedOperatorConfirmed_ &&
           srv.gateReady &&
           srv.gateState == GateState::Closed &&
           !srv.gateMoving;
}

void HardwareDiagnostics::handleAbort(uint32_t nowMs, const char* reason) {
    ++abortCount_;
    // Any abort invalidates prior S1 operator-confirmed closed prerequisite until re-verified!
    s1ClosedOperatorConfirmed_ = false;
    if (activeState_ == ActiveState::PollingBlynk ||
        activeState_ == ActiveState::ConfirmIsolatedBlynkDevice ||
        (activeState_ == ActiveState::AwaitOperatorVerdict &&
         activeSlot_ == DiagnosticTestSlot::T11_BlynkCloud)) {
        hw_.stopBlynkDiag(hw_.context);
    }
    if (activeState_ == ActiveState::RunningControlledCycle) {
        hw_.abortControlledIntegratedCycle(hw_.context);
    }

    const auto srv = hw_.readServos(hw_.context);
    SystemState approxState = SystemState::Hold;
    if (activeState_ == ActiveState::S1Opening) {
        approxState = SystemState::ReleasingFruit;
    } else if (activeState_ == ActiveState::S1SettlingOpen) {
        approxState = SystemState::WaitingSettle;
    } else if (activeState_ == ActiveState::S1Closing) {
        approxState = SystemState::ClosingGate;
    } else if (activeState_ == ActiveState::S2Moving) {
        approxState = SystemState::PositioningGuide;
    }
    const bool cmdOpen = (srv.gateState == GateState::Open || srv.gateState == GateState::Opening);
    lastAbortContainment_ = evaluateStateContainment(
        approxState,
        FailureClass::RecoverableOperational,
        FailureCode::LocalStopRequested,
        srv.gateState,
        srv.gateReady,
        srv.guideReady,
        cmdOpen,
        false,
        false
    );
    // Apply state-specific safe containment (NEVER unconditional detach or blind close!).
    hw_.applyContainment(hw_.context, lastAbortContainment_);

    if (activeState_ != ActiveState::Idle) {
        finishTest(activeSlot_, DiagnosticStatus::Aborted, "ABORTED_WITH_STATE_CONTAINMENT", reason, nowMs);
        activeState_ = ActiveState::Idle;
    } else {
        io_.writeText(io_.context, "[ABORT 00] Safe containment applied (no test active).\n");
    }
}

void HardwareDiagnostics::startServoTest(DiagnosticTestSlot slot, uint32_t nowMs) {
    const auto srv = hw_.readServos(hw_.context);
    invalidateS1ConfirmationIfNeeded(srv);
    const bool isS2 = (slot == DiagnosticTestSlot::T02_S2MentahW1 ||
                       slot == DiagnosticTestSlot::T03_S2SetengahMatangW2 ||
                       slot == DiagnosticTestSlot::T04_S2MatangW3 ||
                       slot == DiagnosticTestSlot::T05_S2Standby);
    // Strict fail-closed mechanical interlock (I-07): S2 requires gateReady && Closed && !moving
    // AND prior Menu 01 operator confirmation. NEVER auto-moves S1 to satisfy prerequisites!
    if (isS2 && !isS1SafeForS2(srv)) {
        const char* obs = (!srv.gateReady || srv.gateState != GateState::Closed || srv.gateMoving)
                              ? "S2_DENIED_BY_S1_INTERLOCK"
                              : "S2_DENIED_S1_NOT_CONFIRMED_CLOSED";
        finishTest(slot, DiagnosticStatus::Blocked, obs, "InterlockS1NotClosed", nowMs);
        return;
    }
    // Single authorized actuator motion at a time: reject if other servo already moving.
    if (srv.gateMoving || srv.guideMoving) {
        finishTest(slot, DiagnosticStatus::Blocked, "ACTUATOR_ALREADY_MOVING",
                   "InterlockSimultaneousMotion", nowMs);
        return;
    }

    if (slot == DiagnosticTestSlot::T01_S1Gate) {
        s1ClosedOperatorConfirmed_ = false;
    }

    activeSlot_ = slot;
    activeState_ = ActiveState::ConfirmElectrical;
    phaseStartedAtMs_ = nowMs;
    records_[static_cast<std::size_t>(slot)].status = DiagnosticStatus::Running;
    io_.writeText(io_.context,
                  "[SAFETY 1/3] Confirm 5V Rail B PSU, common GND & wiring verified? (Y/N or 00=Abort):\n");
}

void HardwareDiagnostics::executeAuthorizedServoCommand(uint32_t nowMs) {
    const auto srv = hw_.readServos(hw_.context);
    invalidateS1ConfirmationIfNeeded(srv);
    if (activeSlot_ == DiagnosticTestSlot::T01_S1Gate) {
        s1ClosedOperatorConfirmed_ = false;
        if (srv.guideMoving) {
            finishTest(activeSlot_, DiagnosticStatus::Blocked, "S1_DENIED_S2_MOVING",
                       "InterlockSimultaneousMotion", nowMs);
            activeState_ = ActiveState::Idle;
            return;
        }
        const auto err = hw_.s1EnsureAndCommand(hw_.context, true);
        if (err != ActuatorError::Ok) {
            finishTest(activeSlot_, DiagnosticStatus::Fail, "S1_OPEN_COMMAND_REFUSED",
                       "ActuatorCommandFailed", nowMs);
            activeState_ = ActiveState::Idle;
            return;
        }
        activeState_ = ActiveState::S1Opening;
        phaseStartedAtMs_ = nowMs;
        io_.writeText(io_.context, "[S1] Opening via production GateActuator ramp...\n");
        return;
    }

    // Re-check S1 interlock right before issuing S2 command (defense-in-depth).
    if (!isS1SafeForS2(srv)) {
        finishTest(activeSlot_, DiagnosticStatus::Blocked, "S2_DENIED_BY_S1_INTERLOCK",
                   "InterlockS1NotClosed", nowMs);
        activeState_ = ActiveState::Idle;
        return;
    }

    TargetBin target = TargetBin::W2_SetengahMatang;
    if (activeSlot_ == DiagnosticTestSlot::T02_S2MentahW1) {
        target = TargetBin::W1_Mentah;
    } else if (activeSlot_ == DiagnosticTestSlot::T04_S2MatangW3) {
        target = TargetBin::W3_Matang;
    }
    const auto err = hw_.s2EnsureAndCommandBin(hw_.context, target);
    if (err != ActuatorError::Ok) {
        finishTest(activeSlot_, DiagnosticStatus::Fail, "S2_COMMAND_REFUSED",
                   "ActuatorCommandFailed", nowMs);
        activeState_ = ActiveState::Idle;
        return;
    }
    activeState_ = ActiveState::S2Moving;
    phaseStartedAtMs_ = nowMs;
    io_.writeText(io_.context, "[S2] Moving via production SortingActuator ramp...\n");
}

void HardwareDiagnostics::handleConfirmationReply(const char* token, uint32_t nowMs) {
    if (activeState_ == ActiveState::ConfirmElectrical) {
        if (eqIgnoreCase(token, "Y")) {
            activeState_ = ActiveState::ConfirmClearPath;
            phaseStartedAtMs_ = nowMs;
            io_.writeText(io_.context,
                          "[SAFETY 2/3] Confirm chamber & sweep path completely empty? (Y/N or 00=Abort):\n");
        } else if (eqIgnoreCase(token, "N") || eqIgnoreCase(token, "S")) {
            finishTest(activeSlot_, DiagnosticStatus::Skipped, "CANCELLED_AT_ELECTRICAL_CHECK",
                       "OperatorCancelledPreCheck", nowMs);
            activeState_ = ActiveState::Idle;
        } else {
            ++duplicateRejectedCount_;
            io_.writeText(io_.context, "Reply Y, N, or 00 to abort.\n");
        }
        return;
    }
    if (activeState_ == ActiveState::ConfirmClearPath) {
        if (eqIgnoreCase(token, "Y")) {
            activeState_ = ActiveState::ConfirmEndpointReady;
            phaseStartedAtMs_ = nowMs;
            io_.writeText(io_.context,
                          "[SAFETY 3/3] Confirm unloaded/horn-removed endpoint calibration or safe limits verified? (Y/N or 00=Abort):\n");
        } else if (eqIgnoreCase(token, "N") || eqIgnoreCase(token, "S")) {
            finishTest(activeSlot_, DiagnosticStatus::Skipped, "CANCELLED_AT_CLEAR_PATH_CHECK",
                       "OperatorCancelledPreCheck", nowMs);
            activeState_ = ActiveState::Idle;
        } else {
            ++duplicateRejectedCount_;
            io_.writeText(io_.context, "Reply Y, N, or 00 to abort.\n");
        }
        return;
    }
    if (activeState_ == ActiveState::ConfirmEndpointReady) {
        if (eqIgnoreCase(token, "Y")) {
            executeAuthorizedServoCommand(nowMs);
        } else if (eqIgnoreCase(token, "N") || eqIgnoreCase(token, "S")) {
            finishTest(activeSlot_, DiagnosticStatus::Skipped, "CANCELLED_AT_ENDPOINT_CHECK",
                       "OperatorCancelledPreCheck", nowMs);
            activeState_ = ActiveState::Idle;
        } else {
            ++duplicateRejectedCount_;
            io_.writeText(io_.context, "Reply Y, N, or 00 to abort.\n");
        }
        return;
    }
    if (activeState_ == ActiveState::ConfirmIsolatedBlynkDevice) {
        if (eqIgnoreCase(token, "Y")) {
            if (!hw_.startBlynkDiagProbe(hw_.context)) {
                hw_.stopBlynkDiag(hw_.context);
                finishTest(DiagnosticTestSlot::T11_BlynkCloud, DiagnosticStatus::Fail,
                           "BLYNK_PROBE_START_FAILED", "BlynkNotConnectedOrFailed", nowMs);
                activeState_ = ActiveState::Idle;
                return;
            }
            activeState_ = ActiveState::PollingBlynk;
            phaseStartedAtMs_ = nowMs;
            io_.writeText(io_.context,
                          "[BLYNK] Connecting isolated test device & transmitting rate-limited probe pins...\n");
        } else if (eqIgnoreCase(token, "N") || eqIgnoreCase(token, "S")) {
            hw_.stopBlynkDiag(hw_.context);
            finishTest(DiagnosticTestSlot::T11_BlynkCloud, DiagnosticStatus::Skipped,
                       "CANCELLED_NON_ISOLATED_DEVICE", "OperatorCancelledPreCheck", nowMs);
            activeState_ = ActiveState::Idle;
        } else {
            ++duplicateRejectedCount_;
            io_.writeText(io_.context, "Reply Y, N, or 00 to abort.\n");
        }
        return;
    }
    if (activeState_ == ActiveState::AwaitOperatorVerdict) {
        if (eqIgnoreCase(token, "Y")) {
            if (activeSlot_ == DiagnosticTestSlot::T01_S1Gate) {
                const auto srv = hw_.readServos(hw_.context);
                if (!srv.gateReady || srv.gateState != GateState::Closed || srv.gateMoving) {
                    s1ClosedOperatorConfirmed_ = false;
                    finishTest(activeSlot_, DiagnosticStatus::Fail, "S1_STATE_CHANGED_BEFORE_CONFIRM",
                               "ActuatorFault", nowMs);
                    activeState_ = ActiveState::Idle;
                    return;
                }
                s1ClosedOperatorConfirmed_ = true;
            } else if (activeSlot_ == DiagnosticTestSlot::T11_BlynkCloud) {
                hw_.stopBlynkDiag(hw_.context);
            }
            const char* obs = (activeSlot_ == DiagnosticTestSlot::T11_BlynkCloud)
                                  ? "OPERATOR_CONFIRMED_CLOUD_DASHBOARD"
                                  : "OPERATOR_CONFIRMED_PHYSICAL_OBSERVATION";
            finishTest(activeSlot_, DiagnosticStatus::Pass, obs, "", nowMs);
            activeState_ = ActiveState::Idle;
        } else if (eqIgnoreCase(token, "N")) {
            if (activeSlot_ == DiagnosticTestSlot::T01_S1Gate) {
                s1ClosedOperatorConfirmed_ = false;
            } else if (activeSlot_ == DiagnosticTestSlot::T11_BlynkCloud) {
                hw_.stopBlynkDiag(hw_.context);
            }
            finishTest(activeSlot_, DiagnosticStatus::Fail, "OPERATOR_REPORTED_MISMATCH",
                       "OperatorObservedMismatch", nowMs);
            activeState_ = ActiveState::Idle;
        } else if (eqIgnoreCase(token, "S")) {
            if (activeSlot_ == DiagnosticTestSlot::T01_S1Gate) {
                s1ClosedOperatorConfirmed_ = false;
            } else if (activeSlot_ == DiagnosticTestSlot::T11_BlynkCloud) {
                hw_.stopBlynkDiag(hw_.context);
            }
            finishTest(activeSlot_, DiagnosticStatus::Skipped, "OPERATOR_SKIPPED_VERDICT",
                       "OperatorSkipped", nowMs);
            activeState_ = ActiveState::Idle;
        } else {
            ++duplicateRejectedCount_;
            io_.writeText(io_.context, "Reply Y (Pass), N (Fail), S (Skip), or 00 (Abort).\n");
        }
        return;
    }

    // Active motion or network polling: reject competing commands without interrupting!
    ++duplicateRejectedCount_;
    io_.writeText(io_.context, "BUSY: Test running. Wait for completion or enter 00 to abort.\n");
}

void HardwareDiagnostics::runSensorColor(uint32_t nowMs) {
    const auto s = hw_.runColorCheck(hw_.context);
    char obs[kDiagTextCap]{};
    if (s.colorError != ColorSensorError::Ok || !s.colorRaw.valid) {
        std::snprintf(obs, sizeof(obs), "TCS34725_ERR=%u", static_cast<unsigned>(s.colorError));
        const char* reason = (s.colorError == ColorSensorError::DeviceNotFound) ? "I2CDeviceNotFound"
                           : (s.colorError == ColorSensorError::Saturated)      ? "ColorSaturated"
                                                                                : "ColorReadFailed";
        finishTest(DiagnosticTestSlot::T06_Tcs34725Rgbc, DiagnosticStatus::Fail, obs, reason, nowMs);
        return;
    }
    if (!s.colorPhysicallyCalibrated) {
        std::snprintf(obs, sizeof(obs), "RAW_ONLY_UNCALIBRATED R=%u G=%u B=%u C=%u AVG_C=%u",
                      static_cast<unsigned>(s.colorRaw.red), static_cast<unsigned>(s.colorRaw.green),
                      static_cast<unsigned>(s.colorRaw.blue), static_cast<unsigned>(s.colorRaw.clear),
                      static_cast<unsigned>(s.colorAvg.clear));
    } else {
        std::snprintf(obs, sizeof(obs), "CALIBRATED R=%u G=%u B=%u C=%u AVG_C=%u",
                      static_cast<unsigned>(s.colorRaw.red), static_cast<unsigned>(s.colorRaw.green),
                      static_cast<unsigned>(s.colorRaw.blue), static_cast<unsigned>(s.colorRaw.clear),
                      static_cast<unsigned>(s.colorAvg.clear));
    }
    finishTest(DiagnosticTestSlot::T06_Tcs34725Rgbc, DiagnosticStatus::Pass, obs, "", nowMs);
}

void HardwareDiagnostics::runSensorSize(uint32_t nowMs) {
    const auto s = hw_.runSizeCheck(hw_.context);
    char obs[kDiagTextCap]{};
    if (s.sizeError != SizeSensorError::Ok) {
        std::snprintf(obs, sizeof(obs), "HCSR04_ERR=%u", static_cast<unsigned>(s.sizeError));
        const char* reason = (s.sizeError == SizeSensorError::EchoTimeout) ? "EchoTimeout"
                                                                           : "SizeReadFailed";
        finishTest(DiagnosticTestSlot::T07_HcSr04Distance, DiagnosticStatus::Fail, obs, reason, nowMs);
        return;
    }
    if (!s.sizePhysicallyCalibrated) {
        std::snprintf(obs, sizeof(obs), "RAW_ONLY_UNCALIBRATED dist=%.1fmm",
                      static_cast<double>(s.rawDistanceMm));
    } else {
        std::snprintf(obs, sizeof(obs), "CALIBRATED dist=%.1fmm diam=%.1fmm",
                      static_cast<double>(s.rawDistanceMm),
                      static_cast<double>(s.calibratedSize.estimatedDiameterMm));
    }
    finishTest(DiagnosticTestSlot::T07_HcSr04Distance, DiagnosticStatus::Pass, obs, "", nowMs);
}

void HardwareDiagnostics::runOled(uint32_t nowMs) {
    const auto o = hw_.runOledCheck(hw_.context);
    if (o.displayError == DisplayError::DeviceNotFound) {
        finishTest(DiagnosticTestSlot::T08_OledDisplay, DiagnosticStatus::Skipped,
                   "OLED_0x3C_NOT_PRESENT", "OledDeferredOrNotPresent", nowMs);
        return;
    }
    if (o.displayError != DisplayError::Ok || !o.colorCoexistenceOk) {
        finishTest(DiagnosticTestSlot::T08_OledDisplay, DiagnosticStatus::Fail,
                   o.colorCoexistenceOk ? "OLED_RENDER_FAILED" : "I2C_COEXISTENCE_FAILED",
                   "OledOrI2cFailure", nowMs);
        return;
    }
    activeSlot_ = DiagnosticTestSlot::T08_OledDisplay;
    activeState_ = ActiveState::AwaitOperatorVerdict;
    phaseStartedAtMs_ = nowMs;
    records_[static_cast<std::size_t>(activeSlot_)].status = DiagnosticStatus::Running;
    io_.writeText(io_.context,
                  "[OLED] Frame submitted + TCS34725 ACK OK. Confirm text legible on OLED? (Y/N/S):\n");
}

void HardwareDiagnostics::runAiActualModel(uint32_t nowMs) {
    const auto rd = hw_.readReadiness(hw_.context);
    if (!rd.actualRfModelReady) {
        finishTest(DiagnosticTestSlot::T12_AiActualModel, DiagnosticStatus::Blocked,
                   "ACTUAL_RF_MODEL_NOT_INTEGRATED", "ModelNotReady", nowMs);
        return;
    }
    finishTest(DiagnosticTestSlot::T12_AiActualModel, DiagnosticStatus::Pass,
               "ACTUAL_RF_MODEL_READY", "", nowMs);
}

void HardwareDiagnostics::runAiSyntheticSoftware(uint32_t nowMs) {
    // Deterministic software-only verification of all 9 (Maturity x Size) combinations + Unknown guard.
    const MeasurementProvenance prov{1u, CalibrationOrigin::Synthetic};
    bool ok = true;
    const MaturityCategory mats[3] = {
        MaturityCategory::Mentah, MaturityCategory::SetengahMatang, MaturityCategory::Matang};
    const SizeCategory sizes[3] = {
        SizeCategory::Kecil, SizeCategory::Sedang, SizeCategory::Besar};
    for (MaturityCategory m : mats) {
        for (SizeCategory sz : sizes) {
            ClassificationResult c{m, sz, TargetBin::None, BusinessGrade::Unknown, true, "SYNTHETIC_DIAG"};
            const auto d = mapSortingDecision(c, prov);
            ok = ok && d.isRoutable();
            if (m == MaturityCategory::Matang && sz == SizeCategory::Kecil) {
                ok = ok && (d.targetBin == TargetBin::W3_Matang) &&
                     (d.businessGrade == BusinessGrade::Ekonomis);
            }
        }
    }
    ClassificationResult unk{MaturityCategory::Unknown, SizeCategory::Sedang,
                             TargetBin::None, BusinessGrade::Unknown, false, "SYNTHETIC_DIAG"};
    const auto du = mapSortingDecision(unk, prov);
    ok = ok && (!du.isRoutable()) && (du.targetBin == TargetBin::None);

    finishTest(DiagnosticTestSlot::T12S_AiSyntheticSoftware,
               ok ? DiagnosticStatus::Pass : DiagnosticStatus::Fail,
               ok ? "SYNTHETIC_SOFTWARE_ONLY 9/9+Unknown OK" : "SYNTHETIC_ROUTING_FAILED",
               ok ? "" : "SyntheticMappingMismatch", nowMs);
}

void HardwareDiagnostics::runLoggerCounterIsolated(uint32_t nowMs) {
    gDiagSink.reset();
    SerialOutputPort sink{&gDiagSink, &DiagSinkBuffer::ready, &DiagSinkBuffer::avail, &DiagSinkBuffer::write};
    SortingOutcomePipeline isoPipe(sink, EventLoggerConfig{EventLogFormat::CsvRow, 256u, false});

    const MeasurementProvenance prov{1u, CalibrationOrigin::Synthetic};
    CycleOutcome out{};
    out.cycleId = 1u;
    out.uptimeMs = nowMs;
    out.disposition = CycleDisposition::Success;
    out.reason = CycleReason::None;
    out.attemptId = 1u;
    out.measurement = FruitMeasurement{
        1u, {400u, 220u, 110u, 800u, true, nowMs}, {95.0f, 70.0f, true, nowMs}, true, prov};
    out.labels = ClassificationResult{MaturityCategory::Matang, SizeCategory::Sedang,
                                      TargetBin::None, BusinessGrade::Unknown, true, "SYNTHETIC_DIAG"};
    out.route = RoutingDecision{TargetBin::W3_Matang, BusinessGrade::Standar, "SYNTHETIC_DIAG", prov};
    out.guideCommandDeg = 35.0f;
    out.openAccepted = true;
    out.commandedOpen = true;
    out.chamberExit = true;

    const auto r1 = isoPipe.ingest(out);
    const auto dup = isoPipe.ingest(out);  // Duplicate cycle MUST be rejected!
    const auto cnt = isoPipe.countersSnapshot();
    const bool ok = r1.logAccepted && !dup.logAccepted && (cnt.matangCount == 1u) && (gDiagSink.len > 20u);

    finishTest(DiagnosticTestSlot::T13_LoggerCounterIsolated,
               ok ? DiagnosticStatus::Pass : DiagnosticStatus::Fail,
               ok ? "ISOLATED_PIPELINE_CSV_AND_COUNTER_OK (0 prod impact)" : "ISOLATED_PIPELINE_FAILED",
               ok ? "" : "IsolatedPipelineFailed", nowMs);
}

void HardwareDiagnostics::runOfflineQueueIsolated(uint32_t nowMs) {
    gDiagIsolatedQueue.reset();
    OfflineQueueConfig qCfg{};
    qCfg.capacity = 2u;
    bool ok = (gDiagIsolatedQueue.begin(qCfg) == QueueError::Ok);

    auto makeEv = [&](uint32_t cid) {
        StampedEventRecord st{};
        const MeasurementProvenance prov{1u, CalibrationOrigin::Synthetic};
        CycleOutcome out{};
        out.cycleId = cid;
        out.uptimeMs = nowMs + cid;
        out.disposition = CycleDisposition::Success;
        out.reason = CycleReason::None;
        out.attemptId = cid;
        out.measurement = FruitMeasurement{
            cid, {400u, 220u, 110u, 800u, true, out.uptimeMs},
            {95.0f, 70.0f, true, out.uptimeMs}, true, prov};
        out.labels = ClassificationResult{MaturityCategory::Mentah, SizeCategory::Kecil,
                                          TargetBin::None, BusinessGrade::Unknown, true, "SYNTHETIC_DIAG"};
        out.route = RoutingDecision{TargetBin::W1_Mentah, BusinessGrade::NotApplicable, "SYNTHETIC_DIAG", prov};
        out.guideCommandDeg = -35.0f;
        out.openAccepted = true;
        out.commandedOpen = true;
        out.chamberExit = true;
        (void)mapOutcomeToEventRecord(out, st.stage11Event);
        st.stampedRecord = st.stage11Event.record;
        st.timestamp.source = TimestampSource::UptimeOnly;
        st.timestamp.eventUptimeMs = out.uptimeMs;
        return st;
    };

    ok = ok && (gDiagIsolatedQueue.enqueue(makeEv(1u)) == QueueError::Ok);
    ok = ok && (gDiagIsolatedQueue.enqueue(makeEv(2u)) == QueueError::Ok);
    ok = ok && (gDiagIsolatedQueue.enqueue(makeEv(3u)) == QueueError::QueueFull);  // RejectNewest
    StampedEventRecord oldest{};
    ok = ok && gDiagIsolatedQueue.peekOldest(oldest) && (oldest.stage11Event.record.sequenceId == 1u);
    ok = ok && (gDiagIsolatedQueue.status().droppedOverflowCount == 1u);
    gDiagIsolatedQueue.reset();

    finishTest(DiagnosticTestSlot::T14_OfflineQueueIsolated,
               ok ? DiagnosticStatus::Pass : DiagnosticStatus::Fail,
               ok ? "ISOLATED_FIFO_REJECT_NEWEST_OK (0 prod impact)" : "ISOLATED_QUEUE_FAILED",
               ok ? "" : "IsolatedQueueFailed", nowMs);
}

void HardwareDiagnostics::runIntegratedSortingCycle(uint32_t nowMs) {
    const auto rd = hw_.readReadiness(hw_.context);
    if (!rd.productionTimingGateClosed || !rd.physicalCalibrationVerified ||
        !rd.actualRfModelReady || !rd.sensorsReady || !rd.actuatorsReady) {
        char reason[kDiagTextCap]{};
        if (!rd.productionTimingGateClosed) { appendPipeSeparated(reason, sizeof(reason), "TimingGateOpen"); }
        if (!rd.physicalCalibrationVerified) { appendPipeSeparated(reason, sizeof(reason), "CalibrationUnverified"); }
        if (!rd.actualRfModelReady) { appendPipeSeparated(reason, sizeof(reason), "ModelNotReady"); }
        if (!rd.sensorsReady) { appendPipeSeparated(reason, sizeof(reason), "SensorsNotReady"); }
        if (!rd.actuatorsReady) { appendPipeSeparated(reason, sizeof(reason), "ActuatorsNotReady"); }
        finishTest(DiagnosticTestSlot::T15_IntegratedSortingCycle, DiagnosticStatus::Blocked,
                   "INTEGRATED_CYCLE_BLOCKED_BY_READINESS_GATES", reason, nowMs);
        return;
    }

    char reason[kDiagTextCap]{};
    if (!hw_.startControlledIntegratedCycle(hw_.context, reason, sizeof(reason))) {
        finishTest(DiagnosticTestSlot::T15_IntegratedSortingCycle, DiagnosticStatus::Fail,
                   "ACTUAL_FSM_REFUSED_BEGIN",
                   reason[0] ? reason : "ReadinessGatesUnmet", nowMs);
        return;
    }
    activeSlot_ = DiagnosticTestSlot::T15_IntegratedSortingCycle;
    activeState_ = ActiveState::RunningControlledCycle;
    phaseStartedAtMs_ = nowMs;
    records_[static_cast<std::size_t>(activeSlot_)].status = DiagnosticStatus::Running;
    io_.writeText(io_.context,
                  "[CYCLE 15] Controlled OrangeSorter FSM cycle running (enter 00 anytime to abort)...\n");
}

void HardwareDiagnostics::runBootSelfCheck(uint32_t nowMs) {
    const auto sc = hw_.runSelfCheck(hw_.context);
    char obs[kDiagTextCap]{};
    std::snprintf(obs, sizeof(obs), "I2C=%u TCS=%u OLED=%u DISARMED=%u HEAP=%lu/%lu",
                  sc.i2cBusOk ? 1u : 0u, sc.tcs34725Ack ? 1u : 0u,
                  sc.oledAck ? 1u : 0u, sc.servosDisarmedAtBoot ? 1u : 0u,
                  static_cast<unsigned long>(sc.freeHeapBytes),
                  static_cast<unsigned long>(sc.minFreeHeapBytes));
    const bool ok = sc.i2cBusOk && sc.servosDisarmedAtBoot;
    finishTest(DiagnosticTestSlot::T17_BootBusSelfCheck,
               ok ? DiagnosticStatus::Pass : DiagnosticStatus::Fail,
               obs, ok ? "" : "SelfCheckFailed", nowMs);
}

void HardwareDiagnostics::runSafeFaultDiagnostics(uint32_t nowMs) {
    // Verify anti-pinch containment (no HoldClosedCommand when gate Opening) & remote V4=1 bypass block.
    const auto openPlan = evaluateStateContainment(
        SystemState::ReleasingFruit, FailureClass::SafetyFault, FailureCode::InterlockViolation,
        GateState::Opening, true, true, true, false, false);
    FaultSupervisor fs;
    bool ok = (fs.begin({}) == FaultSupervisorError::Ok);
    ok = ok && openPlan.unconditionalDetachBothForbidden &&
         !openPlan.allowAutoClearCycling &&
         (openPlan.gateS1Action != ActuatorContainmentAction::HoldClosedCommand);

    RecoveryRequestInput req{};
    req.remoteAutoEnableRequested = true;
    req.localOperatorRecoveryAck = false;
    const auto rep = fs.attemptRecovery(req);
    ok = ok && !rep.allowed && rep.remoteBypassAttempted;

    finishTest(DiagnosticTestSlot::T18_SafeFaultContainment,
               ok ? DiagnosticStatus::Pass : DiagnosticStatus::Fail,
               ok ? "CONTAINMENT_AND_REMOTE_BYPASS_GUARD_OK" : "CONTAINMENT_CHECK_FAILED",
               ok ? "" : "ContainmentInvariantFailed", nowMs);
}

void HardwareDiagnostics::handleMenuCommand(const char* token, uint32_t nowMs) {
    if (eqIgnoreCase(token, "?") || eqIgnoreCase(token, "MENU")) {
        printMenu();
        return;
    }
    if (eqIgnoreCase(token, "01")) { startServoTest(DiagnosticTestSlot::T01_S1Gate, nowMs); return; }
    if (eqIgnoreCase(token, "02")) { startServoTest(DiagnosticTestSlot::T02_S2MentahW1, nowMs); return; }
    if (eqIgnoreCase(token, "03")) { startServoTest(DiagnosticTestSlot::T03_S2SetengahMatangW2, nowMs); return; }
    if (eqIgnoreCase(token, "04")) { startServoTest(DiagnosticTestSlot::T04_S2MatangW3, nowMs); return; }
    if (eqIgnoreCase(token, "05")) { startServoTest(DiagnosticTestSlot::T05_S2Standby, nowMs); return; }
    if (eqIgnoreCase(token, "06")) { runSensorColor(nowMs); return; }
    if (eqIgnoreCase(token, "07")) { runSensorSize(nowMs); return; }
    if (eqIgnoreCase(token, "08")) { runOled(nowMs); return; }
    if (eqIgnoreCase(token, "09")) {
        const auto net = hw_.pollNetworkDiag(hw_.context);
        if (!net.credentialsConfigured || !hw_.startWifiDiag(hw_.context)) {
            finishTest(DiagnosticTestSlot::T09_WifiConnect, DiagnosticStatus::Blocked,
                       "WIFI_NOT_CONFIGURED", "MissingOrPlaceholderCredentials", nowMs);
            return;
        }
        activeSlot_ = DiagnosticTestSlot::T09_WifiConnect;
        activeState_ = ActiveState::PollingWifi;
        phaseStartedAtMs_ = nowMs;
        records_[static_cast<std::size_t>(activeSlot_)].status = DiagnosticStatus::Running;
        io_.writeText(io_.context, "[WIFI] Polling Core-0 WiFi STA connection...\n");
        return;
    }
    if (eqIgnoreCase(token, "10")) {
        const auto net = hw_.pollNetworkDiag(hw_.context);
        if (!net.wifiConnected || !hw_.startNtpDiag(hw_.context)) {
            finishTest(DiagnosticTestSlot::T10_NtpSync, DiagnosticStatus::Blocked,
                       "NTP_BLOCKED_WIFI_OFFLINE (UPTIME_MS fallback)", "WifiNotConnected", nowMs);
            return;
        }
        activeSlot_ = DiagnosticTestSlot::T10_NtpSync;
        activeState_ = ActiveState::PollingNtp;
        phaseStartedAtMs_ = nowMs;
        records_[static_cast<std::size_t>(activeSlot_)].status = DiagnosticStatus::Running;
        io_.writeText(io_.context, "[NTP] Polling Core-0 UTC/WIB time sync...\n");
        return;
    }
    if (eqIgnoreCase(token, "11")) {
        const auto net = hw_.pollNetworkDiag(hw_.context);
        if (!net.blynkCredentialsConfigured) {
            finishTest(DiagnosticTestSlot::T11_BlynkCloud, DiagnosticStatus::Blocked,
                       "BLYNK_BLOCKED_MISSING_CREDENTIALS", "MissingOrPlaceholderCredentials", nowMs);
            return;
        }
        if (!net.wifiConnected) {
            finishTest(DiagnosticTestSlot::T11_BlynkCloud, DiagnosticStatus::Blocked,
                       "BLYNK_BLOCKED_WIFI_OFFLINE", "WifiNotConnected", nowMs);
            return;
        }
        activeSlot_ = DiagnosticTestSlot::T11_BlynkCloud;
        activeState_ = ActiveState::ConfirmIsolatedBlynkDevice;
        phaseStartedAtMs_ = nowMs;
        records_[static_cast<std::size_t>(activeSlot_)].status = DiagnosticStatus::Running;
        io_.writeText(io_.context,
                      "[BLYNK] Confirm target is an ISOLATED test device (not production)? (Y/N or 00=Abort):\n");
        return;
    }
    if (eqIgnoreCase(token, "12")) { runAiActualModel(nowMs); return; }
    if (eqIgnoreCase(token, "12S")) { runAiSyntheticSoftware(nowMs); return; }
    if (eqIgnoreCase(token, "13")) { runLoggerCounterIsolated(nowMs); return; }
    if (eqIgnoreCase(token, "14")) { runOfflineQueueIsolated(nowMs); return; }
    if (eqIgnoreCase(token, "15")) { runIntegratedSortingCycle(nowMs); return; }
    if (eqIgnoreCase(token, "16")) { emitSummaryAndCsv(nowMs); return; }
    if (eqIgnoreCase(token, "17")) { runBootSelfCheck(nowMs); return; }
    if (eqIgnoreCase(token, "18")) { runSafeFaultDiagnostics(nowMs); return; }

    ++invalidCommandCount_;
    io_.writeText(io_.context, "WARN: Unknown menu code. Enter 00..18, 12S, or ? for menu.\n");
}

void HardwareDiagnostics::submitLine(const char* line, uint32_t nowMs) {
    if (!initialized_ || line == nullptr) {
        return;
    }
    // Trim leading/trailing whitespace deterministically.
    while (*line == ' ' || *line == '\t') {
        ++line;
    }
    char trimmed[kDiagLineBufferCap]{};
    copyStr(trimmed, sizeof(trimmed), line);
    std::size_t len = std::strlen(trimmed);
    while (len > 0u && (trimmed[len - 1u] == ' ' || trimmed[len - 1u] == '\t')) {
        trimmed[--len] = '\0';
    }
    if (len == 0u) {
        return;
    }

    // 00 / ABORT ALWAYS preempts any running test or confirmation prompt!
    if (eqIgnoreCase(trimmed, "00") || eqIgnoreCase(trimmed, "ABORT")) {
        handleAbort(nowMs, "OperatorAbortCommand");
        return;
    }

    if (activeState_ != ActiveState::Idle) {
        handleConfirmationReply(trimmed, nowMs);
        return;
    }

    handleMenuCommand(trimmed, nowMs);
}

void HardwareDiagnostics::tick(uint32_t nowMs) {
    if (!initialized_) {
        return;
    }
    pollSerial(nowMs);

    // Continuously invalidate prior S1 confirmation if gate lost readiness, faulted, or moved.
    invalidateS1ConfirmationIfNeeded(hw_.readServos(hw_.context));

    if (activeState_ == ActiveState::Idle) {
        return;
    }

    // Confirmation timeout guard
    if (activeState_ == ActiveState::ConfirmElectrical ||
        activeState_ == ActiveState::ConfirmClearPath ||
        activeState_ == ActiveState::ConfirmEndpointReady ||
        activeState_ == ActiveState::ConfirmIsolatedBlynkDevice ||
        activeState_ == ActiveState::AwaitOperatorVerdict) {
        if (elapsedReached(nowMs, phaseStartedAtMs_, config_.confirmationTimeoutMs)) {
            handleAbort(nowMs, "ConfirmationTimeout");
        }
        return;
    }

    // Servo non-blocking motion progression (with mid-motion actuator fault detection, I-07)
    if (activeState_ == ActiveState::S1Opening ||
        activeState_ == ActiveState::S1SettlingOpen ||
        activeState_ == ActiveState::S1Closing ||
        activeState_ == ActiveState::S2Moving) {
        hw_.tickServos(hw_.context, nowMs);
        const auto srv = hw_.readServos(hw_.context);
        if (activeState_ == ActiveState::S1Opening ||
            activeState_ == ActiveState::S1SettlingOpen ||
            activeState_ == ActiveState::S1Closing) {
            if (!srv.gateReady || srv.gateState == GateState::Fault) {
                s1ClosedOperatorConfirmed_ = false;
                finishTest(activeSlot_, DiagnosticStatus::Fail, "S1_ACTUATOR_FAULT_MID_MOTION",
                           "ActuatorFault", nowMs);
                activeState_ = ActiveState::Idle;
                return;
            }
        } else if (activeState_ == ActiveState::S2Moving) {
            if (!srv.guideReady) {
                finishTest(activeSlot_, DiagnosticStatus::Fail, "S2_ACTUATOR_FAULT_MID_MOTION",
                           "ActuatorFault", nowMs);
                activeState_ = ActiveState::Idle;
                return;
            }
        }
        if (elapsedReached(nowMs, phaseStartedAtMs_, config_.motionTimeoutMs)) {
            handleAbort(nowMs, "ServoMotionTimeout");
            return;
        }
        if (activeState_ == ActiveState::S1Opening && !srv.gateMoving) {
            activeState_ = ActiveState::S1SettlingOpen;
            phaseStartedAtMs_ = nowMs;
            return;
        }
        if (activeState_ == ActiveState::S1SettlingOpen &&
            elapsedReached(nowMs, phaseStartedAtMs_, kS1OpenSettleHoldMs)) {
            if (hw_.s1EnsureAndCommand(hw_.context, false) != ActuatorError::Ok) {
                finishTest(activeSlot_, DiagnosticStatus::Fail, "S1_CLOSE_COMMAND_REFUSED",
                           "ActuatorCommandFailed", nowMs);
                activeState_ = ActiveState::Idle;
                return;
            }
            activeState_ = ActiveState::S1Closing;
            phaseStartedAtMs_ = nowMs;
            return;
        }
        if (activeState_ == ActiveState::S1Closing && !srv.gateMoving) {
            if (srv.gateState != GateState::Closed) {
                s1ClosedOperatorConfirmed_ = false;
                finishTest(activeSlot_, DiagnosticStatus::Fail, "S1_NOT_CLOSED_AFTER_CYCLE",
                           "ActuatorFault", nowMs);
                activeState_ = ActiveState::Idle;
                return;
            }
            activeState_ = ActiveState::AwaitOperatorVerdict;
            phaseStartedAtMs_ = nowMs;
            io_.writeText(io_.context,
                          "[ACTUATOR] Commanded endpoint reached (NOT physical proof). Confirm physical motion? (Y/N/S):\n");
            return;
        }
        if (activeState_ == ActiveState::S2Moving && !srv.guideMoving) {
            activeState_ = ActiveState::AwaitOperatorVerdict;
            phaseStartedAtMs_ = nowMs;
            io_.writeText(io_.context,
                          "[ACTUATOR] Commanded endpoint reached (NOT physical proof). Confirm physical motion? (Y/N/S):\n");
            return;
        }
        return;
    }

    // Non-blocking Core-0 WiFi/NTP/Blynk polling
    if (activeState_ == ActiveState::PollingWifi) {
        const auto net = hw_.pollNetworkDiag(hw_.context);
        if (net.wifiConnected && net.ipv4 != 0u) {
            char obs[kDiagTextCap]{};
            std::snprintf(obs, sizeof(obs), "WIFI_CONNECTED ip=%u.%u.%u.%u",
                          static_cast<unsigned>((net.ipv4 >> 24) & 0xFFu),
                          static_cast<unsigned>((net.ipv4 >> 16) & 0xFFu),
                          static_cast<unsigned>((net.ipv4 >> 8) & 0xFFu),
                          static_cast<unsigned>(net.ipv4 & 0xFFu));
            finishTest(DiagnosticTestSlot::T09_WifiConnect, DiagnosticStatus::Pass, obs, "", nowMs);
            activeState_ = ActiveState::Idle;
        } else if (elapsedReached(nowMs, phaseStartedAtMs_, config_.networkTimeoutMs)) {
            finishTest(DiagnosticTestSlot::T09_WifiConnect, DiagnosticStatus::Fail,
                       "WIFI_CONNECT_TIMEOUT", "WifiConnectTimeout", nowMs);
            activeState_ = ActiveState::Idle;
        }
        return;
    }
    if (activeState_ == ActiveState::PollingNtp) {
        const auto net = hw_.pollNetworkDiag(hw_.context);
        if (net.ntpSynchronized && net.wallClockValid) {
            char obs[kDiagTextCap]{};
            std::snprintf(obs, sizeof(obs), "NTP_SYNCED local=%s", net.localIso);
            finishTest(DiagnosticTestSlot::T10_NtpSync, DiagnosticStatus::Pass, obs, "", nowMs);
            activeState_ = ActiveState::Idle;
        } else if (elapsedReached(nowMs, phaseStartedAtMs_, config_.networkTimeoutMs)) {
            finishTest(DiagnosticTestSlot::T10_NtpSync, DiagnosticStatus::Fail,
                       "NTP_SYNC_TIMEOUT (UPTIME_MS fallback)", "NtpTimeout", nowMs);
            activeState_ = ActiveState::Idle;
        }
        return;
    }
    if (activeState_ == ActiveState::PollingBlynk) {
        const auto net = hw_.pollNetworkDiag(hw_.context);
        if (net.blynkAuthFailed) {
            hw_.stopBlynkDiag(hw_.context);
            finishTest(DiagnosticTestSlot::T11_BlynkCloud, DiagnosticStatus::Fail,
                       "BLYNK_AUTH_INVALID_TOKEN", "BlynkAuthFailed", nowMs);
            activeState_ = ActiveState::Idle;
            return;
        }
        if (net.blynkConnected && net.blynkProbeSubmitted) {
            activeState_ = ActiveState::AwaitOperatorVerdict;
            phaseStartedAtMs_ = nowMs;
            io_.writeText(io_.context,
                          "[BLYNK] LOCAL_SUBMITTED_NOT_CLOUD_CONFIRMED (probe pins pushed to Core-0). Confirm dashboard updated? (Y/N/S):\n");
            return;
        }
        if (elapsedReached(nowMs, phaseStartedAtMs_, config_.networkTimeoutMs)) {
            hw_.stopBlynkDiag(hw_.context);
            finishTest(DiagnosticTestSlot::T11_BlynkCloud, DiagnosticStatus::Fail,
                       "BLYNK_PROBE_TIMEOUT", "BlynkNotConnectedOrFailed", nowMs);
            activeState_ = ActiveState::Idle;
            return;
        }
        return;
    }
    if (activeState_ == ActiveState::RunningControlledCycle) {
        if (elapsedReached(nowMs, phaseStartedAtMs_, config_.motionTimeoutMs)) {
            s1ClosedOperatorConfirmed_ = false;
            hw_.abortControlledIntegratedCycle(hw_.context);
            const auto srv = hw_.readServos(hw_.context);
            const bool cmdOpen = (srv.gateState == GateState::Open || srv.gateState == GateState::Opening);
            lastAbortContainment_ = evaluateStateContainment(
                SystemState::Hold,
                FailureClass::RecoverableOperational,
                FailureCode::LocalStopRequested,
                srv.gateState,
                srv.gateReady,
                srv.guideReady,
                cmdOpen,
                false,
                false
            );
            hw_.applyContainment(hw_.context, lastAbortContainment_);
            finishTest(DiagnosticTestSlot::T15_IntegratedSortingCycle, DiagnosticStatus::Fail,
                       "FSM_CYCLE_TIMEOUT", "CycleTimeout", nowMs);
            activeState_ = ActiveState::Idle;
            return;
        }
        bool done = false;
        bool success = false;
        char obs[kDiagTextCap]{};
        char reason[kDiagTextCap]{};
        (void)hw_.stepControlledIntegratedCycle(hw_.context, nowMs, done, success,
                                                obs, sizeof(obs), reason, sizeof(reason));
        if (done) {
            if (!success) {
                finishTest(DiagnosticTestSlot::T15_IntegratedSortingCycle, DiagnosticStatus::Fail,
                           obs[0] ? obs : "INTEGRATED_CYCLE_FAILED",
                           reason[0] ? reason : "CycleFailed", nowMs);
                activeState_ = ActiveState::Idle;
            } else {
                activeState_ = ActiveState::AwaitOperatorVerdict;
                phaseStartedAtMs_ = nowMs;
                io_.writeText(io_.context,
                              "[CYCLE 15] FSM cycle finished. Confirm physical routing matched? (Y/N/S):\n");
            }
        }
        return;
    }
}

DiagSessionCounts HardwareDiagnostics::sessionCounts() const {
    DiagSessionCounts c{};
    for (std::size_t i = 0u; i < kDiagTestCount; ++i) {
        switch (records_[i].status) {
            case DiagnosticStatus::NotRun: ++c.notRun; break;
            case DiagnosticStatus::Running: ++c.running; break;
            case DiagnosticStatus::Pass: ++c.pass; break;
            case DiagnosticStatus::Fail: ++c.fail; break;
            case DiagnosticStatus::Skipped: ++c.skipped; break;
            case DiagnosticStatus::Blocked: ++c.blocked; break;
            case DiagnosticStatus::Aborted: ++c.aborted; break;
            default: break;
        }
    }
    return c;
}

void HardwareDiagnostics::writeCsvEscapedField(const char* text) {
    if (text == nullptr || text[0] == '\0') {
        return;
    }
    bool needsQuote = false;
    for (const char* p = text; *p != '\0'; ++p) {
        if (*p == ',' || *p == '"' || *p == '\r' || *p == '\n') {
            needsQuote = true;
            break;
        }
    }
    if (!needsQuote) {
        io_.writeText(io_.context, text);
        return;
    }
    io_.writeText(io_.context, "\"");
    char chBuf[3]{};
    for (const char* p = text; *p != '\0'; ++p) {
        if (*p == '"') {
            io_.writeText(io_.context, "\"\"");
        } else {
            chBuf[0] = *p;
            chBuf[1] = '\0';
            io_.writeText(io_.context, chBuf);
        }
    }
    io_.writeText(io_.context, "\"");
}

void HardwareDiagnostics::emitSummaryAndCsv(uint32_t nowMs) {
    auto& r16 = records_[static_cast<std::size_t>(DiagnosticTestSlot::T16_DiagnosticSummary)];
    r16.status = DiagnosticStatus::Pass;
    copyStr(r16.actualObservation, sizeof(r16.actualObservation), "SUMMARY_AND_CSV_EMITTED");
    r16.failureReason[0] = '\0';
    r16.timestampUptimeMs = nowMs;
    stampVersion(r16);

    const auto c = sessionCounts();
    char line[192]{};
    std::snprintf(line, sizeof(line),
                  "\n=== DIAGNOSTIC SUMMARY ===\n"
                  "PASS=%u FAIL=%u BLOCKED=%u SKIPPED=%u ABORTED=%u RUNNING=%u NOT_RUN=%u\n",
                  c.pass, c.fail, c.blocked, c.skipped, c.aborted, c.running, c.notRun);
    io_.writeText(io_.context, line);

    io_.writeText(io_.context, "BEGIN_DIAG_CSV\n");
    io_.writeText(io_.context, kDiagCsvHeader);
    io_.writeText(io_.context, "\n");
    for (std::size_t i = 0u; i < kDiagTestCount; ++i) {
        const auto& rec = records_[i];
        writeCsvEscapedField(rec.testId);
        io_.writeText(io_.context, ",");
        writeCsvEscapedField(rec.component);
        io_.writeText(io_.context, ",");
        writeCsvEscapedField(rec.expectedBehavior);
        io_.writeText(io_.context, ",");
        writeCsvEscapedField(rec.actualObservation);
        io_.writeText(io_.context, ",");
        writeCsvEscapedField(verificationDomainToString(rec.domain));
        io_.writeText(io_.context, ",");
        writeCsvEscapedField(diagnosticStatusToString(rec.status));
        io_.writeText(io_.context, ",");
        writeCsvEscapedField(rec.failureReason);
        io_.writeText(io_.context, ",");
        std::snprintf(line, sizeof(line), "%lu", static_cast<unsigned long>(rec.timestampUptimeMs));
        io_.writeText(io_.context, line);
        io_.writeText(io_.context, ",");
        writeCsvEscapedField(rec.versionInfo);
        io_.writeText(io_.context, "\n");
    }
    io_.writeText(io_.context, "END_DIAG_CSV\n");
}

}  // namespace orange_sorter::diagnostics
