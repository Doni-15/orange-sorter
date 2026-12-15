#include <unity.h>

#include <Arduino.h>
#include <ESP32Servo.h>

#include <cstdint>
#include <cstring>
#include <deque>
#include <string>
#include <vector>

#include "application/SortingCounters.hpp"
#include "cloud/CloudClient.hpp"
#include "cloud/NetworkTimeService.hpp"
#include "cloud/NetworkWorkerBridge.hpp"
#include "diagnostics/HardwareDiagnostics.hpp"

using namespace orange_sorter::application;
using namespace orange_sorter::cloud;
using namespace orange_sorter::diagnostics;
using namespace orange_sorter::hardware;
using namespace orange_sorter::models;

namespace {

struct FakeIo {
    std::deque<char> rx;
    std::string tx;

    DiagIoPort port() { return {this, &readChar, &writeText, nullptr, &hasPendingRx}; }

    void feedLine(const char* s) {
        for (const char* p = s; *p != '\0'; ++p) {
            rx.push_back(*p);
        }
        rx.push_back('\n');
    }

    static int readChar(void* ctx) {
        auto& self = *static_cast<FakeIo*>(ctx);
        if (self.rx.empty()) {
            return -1;
        }
        const int c = static_cast<unsigned char>(self.rx.front());
        self.rx.pop_front();
        return c;
    }

    static void writeText(void* ctx, const char* text) {
        if (text != nullptr) {
            static_cast<FakeIo*>(ctx)->tx.append(text);
        }
    }

    static bool hasPendingRx(void* ctx) { return !static_cast<FakeIo*>(ctx)->rx.empty(); }
};

std::string operatorReply(const FakeIo& io, const char* answer) {
    const auto last = io.tx.find_last_not_of('\n');
    if (last != std::string::npos) {
        const auto start = io.tx.rfind('\n', last);
        const auto challenge = io.tx.find("CODE=", start == std::string::npos ? 0 : start + 1);
        if (challenge != std::string::npos) {
            return std::string(answer) + " " + io.tx.substr(challenge + 5, last - challenge - 4);
        }
    }
    return answer;
}

void answerPrompt(HardwareDiagnostics& diag, const FakeIo& io, const char* answer, uint32_t nowMs) {
    diag.submitLine(operatorReply(io, answer).c_str(), nowMs);
}

struct FakeHw {
    DiagServoSnapshot servos{};
    uint32_t s1Commands = 0u;
    uint32_t s2Commands = 0u;
    bool lastS1Open = false;
    TargetBin lastS2Bin = TargetBin::None;
    uint32_t containmentCalls = 0u;
    StateContainmentPlan lastContainment{};
    bool autoFinishMotion = true;
    uint32_t* clockToAdvanceOnServoRead = nullptr;
    uint32_t advanceOnServoReadMs = 0u;
    FakeIo* abortDuringServoRead = nullptr;
    unsigned servoReadsUntilAbort = 0u;

    DiagSensorSnapshot colorSnap{};
    DiagSensorSnapshot sizeSnap{};
    DiagOledSnapshot oledSnap{};
    DiagNetworkSnapshot netSnap{};
    DiagReadinessSnapshot readiness{};
    DiagSelfCheckSnapshot selfCheck{};
    bool integratedCycleCalled = false;
    bool integratedCycleActive = false;
    bool integratedCycleAborted = false;
    uint32_t integratedCycleFinishAfterTicks = 2u;
    uint32_t integratedCycleTicks = 0u;
    uint32_t blynkStopCalls = 0u;

    // External production counter to verify ZERO contamination during diagnostics!
    SortingCountersSnapshot externalProdCounters{7u, 8u, 9u, 1u};

    FakeHw() {
        servos.gateReady = true;
        servos.gateState = GateState::Closed;
        servos.guideReady = true;

        colorSnap.colorError = ColorSensorError::Ok;
        colorSnap.colorRaw = {410u, 220u, 110u, 820u, true, 1000u};
        colorSnap.colorAvg = {412u, 222u, 109u, 825u, true, 1050u};
        colorSnap.colorPhysicallyCalibrated = false;

        sizeSnap.sizeError = SizeSensorError::Ok;
        sizeSnap.rawDistanceMm = 95.0f;
        sizeSnap.sizePhysicallyCalibrated = false;

        oledSnap.displayError = DisplayError::Ok;
        oledSnap.colorCoexistenceOk = true;

        selfCheck.i2cBusOk = true;
        selfCheck.tcs34725Ack = true;
        selfCheck.oledAck = false;
        selfCheck.servosDisarmedAtBoot = true;
        selfCheck.freeHeapBytes = 190000u;
        selfCheck.minFreeHeapBytes = 185000u;
    }

    DiagHardwarePort port() {
        return {this, &readServos, &s1Cmd, &s2Cmd, &tickServos, &applyContain,
                &runColor, &runSize, &runOled, &startWifi, &startNtp, &startBlynk, &stopBlynk,
                &pollNet, &readReadiness, &runSelfCheck,
                &startIntegrated, &stepIntegrated, &abortIntegrated};
    }

    static DiagServoSnapshot readServos(void* ctx) {
        auto& self = *static_cast<FakeHw*>(ctx);
        if (self.clockToAdvanceOnServoRead) {
            *self.clockToAdvanceOnServoRead += self.advanceOnServoReadMs;
        }
        if (self.abortDuringServoRead && self.servoReadsUntilAbort > 0u && --self.servoReadsUntilAbort == 0u) {
            self.abortDuringServoRead->feedLine("00");
        }
        return self.servos;
    }
    static ActuatorError s1Cmd(void* ctx, bool open) {
        auto& s = *static_cast<FakeHw*>(ctx);
        ++s.s1Commands;
        s.lastS1Open = open;
        s.servos.gateMoving = true;
        s.servos.gateState = open ? GateState::Opening : GateState::Closing;
        return ActuatorError::Ok;
    }
    static ActuatorError s2Cmd(void* ctx, TargetBin bin) {
        auto& s = *static_cast<FakeHw*>(ctx);
        ++s.s2Commands;
        s.lastS2Bin = bin;
        s.servos.guideMoving = true;
        return ActuatorError::Ok;
    }
    static void tickServos(void* ctx, uint32_t) {
        auto& s = *static_cast<FakeHw*>(ctx);
        if (s.autoFinishMotion) {
            if (s.servos.gateMoving) {
                s.servos.gateMoving = false;
                s.servos.gateState = s.lastS1Open ? GateState::Open : GateState::Closed;
                s.servos.gateAngleDeg = s.lastS1Open ? 90.0f : 0.0f;
            }
            if (s.servos.guideMoving) {
                s.servos.guideMoving = false;
                s.servos.guideAngleDeg = (s.lastS2Bin == TargetBin::W1_Mentah) ? -35.0f
                                       : (s.lastS2Bin == TargetBin::W3_Matang) ? 35.0f
                                                                               : 0.0f;
            }
        }
    }
    static void applyContain(void* ctx, const StateContainmentPlan& plan) {
        auto& s = *static_cast<FakeHw*>(ctx);
        ++s.containmentCalls;
        s.lastContainment = plan;
        s.servos.gateMoving = false;
        s.servos.guideMoving = false;
    }
    static DiagSensorSnapshot runColor(void* ctx) { return static_cast<FakeHw*>(ctx)->colorSnap; }
    static DiagSensorSnapshot runSize(void* ctx) { return static_cast<FakeHw*>(ctx)->sizeSnap; }
    static DiagOledSnapshot runOled(void* ctx) { return static_cast<FakeHw*>(ctx)->oledSnap; }
    static bool startWifi(void* ctx) { return static_cast<FakeHw*>(ctx)->netSnap.credentialsConfigured; }
    static bool startNtp(void* ctx) { return static_cast<FakeHw*>(ctx)->netSnap.wifiConnected; }
    static bool startBlynk(void* ctx) {
        auto& s = *static_cast<FakeHw*>(ctx);
        if (!s.netSnap.blynkCredentialsConfigured || !s.netSnap.wifiConnected) {
            return false;
        }
        s.netSnap.blynkProbeSubmitted = true;
        return true;
    }
    static void stopBlynk(void* ctx) {
        auto& s = *static_cast<FakeHw*>(ctx);
        ++s.blynkStopCalls;
        s.netSnap.blynkProbeSubmitted = false;
    }
    static DiagNetworkSnapshot pollNet(void* ctx) { return static_cast<FakeHw*>(ctx)->netSnap; }
    static DiagReadinessSnapshot readReadiness(void* ctx) { return static_cast<FakeHw*>(ctx)->readiness; }
    static DiagSelfCheckSnapshot runSelfCheck(void* ctx) { return static_cast<FakeHw*>(ctx)->selfCheck; }
    static bool startIntegrated(void* ctx, char*, std::size_t) {
        auto& s = *static_cast<FakeHw*>(ctx);
        s.integratedCycleCalled = true;
        s.integratedCycleActive = true;
        s.integratedCycleTicks = 0u;
        return true;
    }
    static bool stepIntegrated(void* ctx, uint32_t, bool& outDone, bool& outSuccess,
                               char* obs, std::size_t cap, char*, std::size_t) {
        auto& s = *static_cast<FakeHw*>(ctx);
        ++s.integratedCycleTicks;
        if (s.integratedCycleTicks >= s.integratedCycleFinishAfterTicks) {
            s.integratedCycleActive = false;
            outDone = true;
            outSuccess = true;
            std::strncpy(obs, "FSM_CYCLE_EXECUTED", cap - 1u);
            obs[cap - 1u] = '\0';
        } else {
            outDone = false;
            outSuccess = false;
        }
        return true;
    }
    static void abortIntegrated(void* ctx) {
        auto& s = *static_cast<FakeHw*>(ctx);
        s.integratedCycleActive = false;
        s.integratedCycleAborted = true;
    }
};

// Independent RFC-4180 CSV parser oracle for 9-field machine-readable diagnostic reports.
std::vector<std::string> parseCsvRowOracle(const std::string& line) {
    std::vector<std::string> cols;
    std::string cur;
    bool inQuotes = false;
    for (std::size_t i = 0u; i < line.size(); ++i) {
        const char ch = line[i];
        if (inQuotes) {
            if (ch == '"') {
                if (i + 1u < line.size() && line[i + 1u] == '"') {
                    cur.push_back('"');
                    ++i;
                } else {
                    inQuotes = false;
                }
            } else {
                cur.push_back(ch);
            }
        } else {
            if (ch == ',') {
                cols.push_back(cur);
                cur.clear();
            } else if (ch == '"') {
                inQuotes = true;
            } else {
                cur.push_back(ch);
            }
        }
    }
    cols.push_back(cur);
    return cols;
}

}  // namespace

void setUp() {}
void tearDown() {}

void test_startup_has_zero_actuator_motion_and_disarmed_sorting() {
    FakeIo io;
    FakeHw hw;
    HardwareDiagnostics diag(io.port(), hw.port());

    TEST_ASSERT_TRUE(diag.begin(1000u));
    TEST_ASSERT_TRUE(diag.isAutoSortingDisarmed());
    TEST_ASSERT_FALSE(diag.isRunningTest());
    diag.tick(1100u);
    diag.tick(2000u);

    TEST_ASSERT_EQUAL_UINT32(0u, hw.s1Commands);
    TEST_ASSERT_EQUAL_UINT32(0u, hw.s2Commands);
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(kDiagTestCount), diag.sessionCounts().notRun);
}

void test_menu_parsing_invalid_overflow_duplicate_and_timeout_handling() {
    FakeIo io;
    FakeHw hw;
    HardwareDiagnostics diag(io.port(), hw.port());
    TEST_ASSERT_TRUE(diag.begin(1000u));

    // Invalid command rejected
    io.feedLine("99");
    diag.tick(1050u);
    TEST_ASSERT_EQUAL_UINT32(1u, diag.invalidCommandCount());

    // Oversized line (120 B > 63 B) takes 2 bounded 64-byte Serial ticks to reach '\n' -> discarded cleanly!
    std::string giant(120u, 'A');
    io.feedLine(giant.c_str());
    diag.tick(1100u);
    diag.tick(1110u);
    TEST_ASSERT_EQUAL_UINT32(2u, diag.invalidCommandCount());
    TEST_ASSERT_EQUAL_UINT32(0u, hw.s1Commands);

    // Start 01 -> awaiting pre-motion electrical confirmation; sending duplicate "02" MUST be rejected!
    io.feedLine("01");
    diag.tick(1200u);
    TEST_ASSERT_TRUE(diag.isRunningTest());
    io.feedLine("02");
    diag.tick(1250u);
    TEST_ASSERT_EQUAL_UINT32(1u, diag.duplicateRejectedCount());
    TEST_ASSERT_EQUAL_UINT32(0u, hw.s1Commands);
    TEST_ASSERT_EQUAL_UINT32(0u, hw.s2Commands);

    // Confirmation timeout -> ABORTED with zero servo motion!
    diag.tick(1200u + kDefaultConfirmationTimeoutMs + 10u);
    TEST_ASSERT_FALSE(diag.isRunningTest());
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(DiagnosticStatus::Aborted),
                            static_cast<uint8_t>(diag.record(DiagnosticTestSlot::T01_S1Gate).status));
    TEST_ASSERT_EQUAL_UINT32(0u, hw.s1Commands);
}

void test_servo_interlock_pre_motion_checklist_operator_verdict_and_abort_containment() {
    FakeIo io;
    FakeHw hw;
    HardwareDiagnostics diag(io.port(), hw.port());
    TEST_ASSERT_TRUE(diag.begin(1000u));

    // 1. S2 MUST be BLOCKED when S1 is Open (interlock violation!)
    hw.servos.gateState = GateState::Open;
    diag.submitLine("02", 1100u);
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(DiagnosticStatus::Blocked),
                            static_cast<uint8_t>(diag.record(DiagnosticTestSlot::T02_S2MentahW1).status));
    TEST_ASSERT_EQUAL_UINT32(0u, hw.s2Commands);

    // 2. Restore S1 Closed -> first complete Menu 01 cycle + operator Y confirmation (I-07!)
    hw.servos.gateState = GateState::Closed;
    diag.submitLine("01", 1120u);
    answerPrompt(diag, io, "Y", 1130u);
    answerPrompt(diag, io, "Y", 1140u);
    answerPrompt(diag, io, "Y", 1150u);  // Opens S1
    diag.tick(1160u);             // Reaches Open -> S1SettlingOpen
    diag.tick(1700u);             // Past 500 ms open settle -> closes S1
    diag.tick(1750u);             // Reaches Closed -> AwaitOperatorVerdict
    answerPrompt(diag, io, "Y", 1780u);  // Operator confirms S1 closed -> unlocks S2!
    TEST_ASSERT_TRUE(diag.isS1ClosedConfirmed());
    hw.s1Commands = 0u;

    // Now test 02 with 3-step confirmation + Y physical confirmation
    diag.submitLine("02", 1800u);
    answerPrompt(diag, io, "Y", 1810u);  // Electrical verified
    answerPrompt(diag, io, "Y", 1820u);  // Chamber/path clear
    TEST_ASSERT_EQUAL_UINT32(0u, hw.s2Commands);  // Still 0 before 3rd confirmation!
    answerPrompt(diag, io, "Y", 1830u);  // Calibrated/unloaded endpoints confirmed
    TEST_ASSERT_EQUAL_UINT32(1u, hw.s2Commands);
    TEST_ASSERT_EQUAL_INT8(static_cast<int8_t>(TargetBin::W1_Mentah), static_cast<int8_t>(hw.lastS2Bin));
    diag.tick(1850u);
    // Commanded endpoint reached is NOT PASS yet — must still be RUNNING awaiting operator Y/N/S!
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(DiagnosticStatus::Running),
                            static_cast<uint8_t>(diag.record(DiagnosticTestSlot::T02_S2MentahW1).status));
    answerPrompt(diag, io, "Y", 1880u);
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(DiagnosticStatus::Pass),
                            static_cast<uint8_t>(diag.record(DiagnosticTestSlot::T02_S2MentahW1).status));
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(VerificationDomain::OperatorConfirmedObservation),
                            static_cast<uint8_t>(diag.record(DiagnosticTestSlot::T02_S2MentahW1).domain));

    // 3. Individual retest with operator answering N -> FAIL!
    diag.submitLine("02", 2000u);
    answerPrompt(diag, io, "Y", 2100u);
    answerPrompt(diag, io, "Y", 2200u);
    answerPrompt(diag, io, "Y", 2300u);
    diag.tick(2400u);
    answerPrompt(diag, io, "N", 2500u);
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(DiagnosticStatus::Fail),
                            static_cast<uint8_t>(diag.record(DiagnosticTestSlot::T02_S2MentahW1).status));

    // 4. Abort 00 during active S1 opening -> state-specific containment (NO unconditional detach, NO blind close!)
    hw.autoFinishMotion = false;
    diag.submitLine("01", 3000u);
    answerPrompt(diag, io, "Y", 3100u);
    answerPrompt(diag, io, "Y", 3200u);
    answerPrompt(diag, io, "Y", 3300u);
    TEST_ASSERT_EQUAL_UINT32(1u, hw.s1Commands);
    diag.submitLine("00", 3400u);
    TEST_ASSERT_FALSE(diag.isRunningTest());
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(DiagnosticStatus::Aborted),
                            static_cast<uint8_t>(diag.record(DiagnosticTestSlot::T01_S1Gate).status));
    TEST_ASSERT_EQUAL_UINT32(1u, hw.containmentCalls);
    TEST_ASSERT_TRUE(hw.lastContainment.unconditionalDetachBothForbidden);
    TEST_ASSERT_FALSE(hw.lastContainment.allowAutoClearCycling);
    // Gate was Opening -> containment MUST NOT issue HoldClosedCommand (anti-pinch)!
    TEST_ASSERT_NOT_EQUAL(static_cast<uint8_t>(ActuatorContainmentAction::HoldClosedCommand),
                          static_cast<uint8_t>(hw.lastContainment.gateS1Action));
}

void test_verdict_integrity_sensors_oled_blynk_ai_integrated_and_zero_prod_contamination() {
    FakeIo io;
    FakeHw hw;
    HardwareDiagnostics diag(io.port(), hw.port());
    TEST_ASSERT_TRUE(diag.begin(1000u));

    // 06 & 07 without physical calibration -> explicit RAW_ONLY_UNCALIBRATED observation (never calibrated accuracy PASS)
    diag.submitLine("06", 1100u);
    const auto& r06 = diag.record(DiagnosticTestSlot::T06_Tcs34725Rgbc);
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(DiagnosticStatus::Pass), static_cast<uint8_t>(r06.status));
    TEST_ASSERT_NOT_NULL(std::strstr(r06.actualObservation, "RAW_ONLY"));

    diag.submitLine("07", 1200u);
    const auto& r07 = diag.record(DiagnosticTestSlot::T07_HcSr04Distance);
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(DiagnosticStatus::Pass), static_cast<uint8_t>(r07.status));
    TEST_ASSERT_NOT_NULL(std::strstr(r07.actualObservation, "RAW_ONLY"));

    // 08 OLED deferred / DeviceNotFound -> SKIPPED (no fabricated PASS!)
    hw.oledSnap.displayError = DisplayError::DeviceNotFound;
    diag.submitLine("08", 1300u);
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(DiagnosticStatus::Skipped),
                            static_cast<uint8_t>(diag.record(DiagnosticTestSlot::T08_OledDisplay).status));

    // 09 WiFi without credentials -> BLOCKED; 10 NTP without WiFi -> BLOCKED
    diag.submitLine("09", 1400u);
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(DiagnosticStatus::Blocked),
                            static_cast<uint8_t>(diag.record(DiagnosticTestSlot::T09_WifiConnect).status));
    diag.submitLine("10", 1500u);
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(DiagnosticStatus::Blocked),
                            static_cast<uint8_t>(diag.record(DiagnosticTestSlot::T10_NtpSync).status));

    // 11 Blynk: submission != cloud PASS; requires isolated device confirm + PollingBlynk + dashboard Y/N/S!
    hw.netSnap.credentialsConfigured = true;
    hw.netSnap.blynkCredentialsConfigured = true;
    hw.netSnap.wifiConnected = true;
    hw.netSnap.blynkConnected = true;
    diag.submitLine("11", 1600u);
    diag.submitLine("Y", 1700u);  // Confirmed isolated test device -> enters PollingBlynk
    TEST_ASSERT_TRUE(hw.netSnap.blynkProbeSubmitted);
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(DiagnosticStatus::Running),
                            static_cast<uint8_t>(diag.record(DiagnosticTestSlot::T11_BlynkCloud).status));
    diag.tick(1750u);  // PollingBlynk observes blynkConnected && blynkProbeSubmitted -> AwaitOperatorVerdict
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(DiagnosticStatus::Running),
                            static_cast<uint8_t>(diag.record(DiagnosticTestSlot::T11_BlynkCloud).status));
    diag.submitLine("Y", 1800u);  // Operator confirmed dashboard updated!
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(DiagnosticStatus::Pass),
                            static_cast<uint8_t>(diag.record(DiagnosticTestSlot::T11_BlynkCloud).status));
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(VerificationDomain::CloudDashboardConfirmation),
                            static_cast<uint8_t>(diag.record(DiagnosticTestSlot::T11_BlynkCloud).domain));
    TEST_ASSERT_GREATER_OR_EQUAL_UINT32(1u, hw.blynkStopCalls);

    // 12 AI actual model without RF model ready -> strictly BLOCKED (NEVER PASS!)
    diag.submitLine("12", 1900u);
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(DiagnosticStatus::Blocked),
                            static_cast<uint8_t>(diag.record(DiagnosticTestSlot::T12_AiActualModel).status));

    // 12S Synthetic software check -> PASS under SoftwareCheck & clearly tagged SYNTHETIC_SOFTWARE_ONLY
    diag.submitLine("12S", 2000u);
    const auto& r12s = diag.record(DiagnosticTestSlot::T12S_AiSyntheticSoftware);
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(DiagnosticStatus::Pass), static_cast<uint8_t>(r12s.status));
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(VerificationDomain::SoftwareCheck),
                            static_cast<uint8_t>(r12s.domain));
    TEST_ASSERT_NOT_NULL(std::strstr(r12s.actualObservation, "SYNTHETIC_SOFTWARE_ONLY"));

    // 13 Logger/Counter isolated & 14 Offline Queue isolated -> PASS with ZERO production counter mutation!
    diag.submitLine("13", 2100u);
    diag.submitLine("14", 2200u);
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(DiagnosticStatus::Pass),
                            static_cast<uint8_t>(diag.record(DiagnosticTestSlot::T13_LoggerCounterIsolated).status));
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(DiagnosticStatus::Pass),
                            static_cast<uint8_t>(diag.record(DiagnosticTestSlot::T14_OfflineQueueIsolated).status));
    TEST_ASSERT_EQUAL_UINT32(7u, hw.externalProdCounters.mentahCount);
    TEST_ASSERT_EQUAL_UINT32(8u, hw.externalProdCounters.setengahMatangCount);
    TEST_ASSERT_EQUAL_UINT32(9u, hw.externalProdCounters.matangCount);
    TEST_ASSERT_EQUAL_UINT32(1u, hw.externalProdCounters.invalidCount);

    // 15 Controlled Integrated Sorting Cycle with timing gate OPEN / uncalibrated / ModelNotReady -> BLOCKED!
    diag.submitLine("15", 2300u);
    TEST_ASSERT_FALSE(hw.integratedCycleCalled);
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(DiagnosticStatus::Blocked),
                            static_cast<uint8_t>(diag.record(DiagnosticTestSlot::T15_IntegratedSortingCycle).status));

    // 17 Boot/Bus Self-Check & 18 Safe Fault Containment -> PASS with zero servo motion!
    diag.submitLine("17", 2400u);
    diag.submitLine("18", 2500u);
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(DiagnosticStatus::Pass),
                            static_cast<uint8_t>(diag.record(DiagnosticTestSlot::T17_BootBusSelfCheck).status));
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(DiagnosticStatus::Pass),
                            static_cast<uint8_t>(diag.record(DiagnosticTestSlot::T18_SafeFaultContainment).status));
    TEST_ASSERT_EQUAL_UINT32(0u, hw.s1Commands);
    TEST_ASSERT_EQUAL_UINT32(0u, hw.s2Commands);

    // 16 Diagnostic Summary & 9-field CSV round-trip oracle verification
    io.tx.clear();
    diag.submitLine("16", 2600u);
    const std::size_t beginPos = io.tx.find("BEGIN_DIAG_CSV\n");
    const std::size_t endPos = io.tx.find("END_DIAG_CSV\n");
    TEST_ASSERT_TRUE(beginPos != std::string::npos);
    TEST_ASSERT_TRUE(endPos != std::string::npos && endPos > beginPos);

    const std::string csvBlock = io.tx.substr(beginPos + 15u, endPos - (beginPos + 15u));
    std::vector<std::string> lines;
    std::size_t pos = 0u;
    while (pos < csvBlock.size()) {
        const std::size_t crlf = csvBlock.find("\r\n", pos);
        TEST_ASSERT_TRUE_MESSAGE(crlf != std::string::npos, "Every CSV row MUST use strict RFC-4180 CRLF");
        lines.push_back(csvBlock.substr(pos, crlf - pos));
        pos = crlf + 2u;
    }
    // 1 header row + 19 test rows
    TEST_ASSERT_EQUAL_UINT32(static_cast<uint32_t>(1u + kDiagTestCount), static_cast<uint32_t>(lines.size()));
    TEST_ASSERT_EQUAL_STRING(kDiagCsvHeader, lines[0].c_str());
    for (std::size_t i = 1u; i < lines.size(); ++i) {
        const auto cols = parseCsvRowOracle(lines[i]);
        TEST_ASSERT_EQUAL_UINT32(9u, static_cast<uint32_t>(cols.size()));
        TEST_ASSERT_TRUE(!cols[0].empty());  // Test ID
        TEST_ASSERT_TRUE(!cols[1].empty());  // Component
        TEST_ASSERT_TRUE(!cols[4].empty());  // Verification domain
        TEST_ASSERT_TRUE(!cols[5].empty());  // Status
    }
}

void test_remediation_s1_detached_unconfirmed_interlock_mid_motion_fault_and_trailing_pipe() {
    FakeIo io;
    FakeHw hw;
    HardwareDiagnostics diag(io.port(), hw.port());
    TEST_ASSERT_TRUE(diag.begin(1000u));

    // 1. I-07: Boot state GateState::Detached MUST block S2 (02..05) with 0 commands!
    hw.servos.gateReady = false;
    hw.servos.gateState = GateState::Detached;
    diag.submitLine("02", 1100u);
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(DiagnosticStatus::Blocked),
                            static_cast<uint8_t>(diag.record(DiagnosticTestSlot::T02_S2MentahW1).status));
    TEST_ASSERT_EQUAL_UINT32(0u, hw.s2Commands);

    // 2. I-07: Even if gateReady && Closed, S2 MUST stay BLOCKED until Menu 01 completes
    //    commanded close AND receives explicit operator Y confirmation!
    hw.servos.gateReady = true;
    hw.servos.gateState = GateState::Closed;
    diag.submitLine("03", 1200u);
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(DiagnosticStatus::Blocked),
                            static_cast<uint8_t>(diag.record(DiagnosticTestSlot::T03_S2SetengahMatangW2).status));
    TEST_ASSERT_EQUAL_UINT32(0u, hw.s2Commands);
    TEST_ASSERT_EQUAL_UINT32(0u, hw.s1Commands);  // NEVER auto-moves S1!

    // 3. I-07: Mid-motion actuator fault (!gateReady / GateState::Fault while isMoving()==false)
    //    MUST immediately FAIL with ActuatorFault (NOT prompt "Commanded endpoint reached"!)
    hw.autoFinishMotion = false;
    diag.submitLine("01", 1300u);
    answerPrompt(diag, io, "Y", 1310u);
    answerPrompt(diag, io, "Y", 1320u);
    answerPrompt(diag, io, "Y", 1330u);
    hw.servos.gateReady = false;
    hw.servos.gateState = GateState::Fault;
    hw.servos.gateMoving = false;
    diag.tick(1350u);
    TEST_ASSERT_FALSE(diag.isRunningTest());
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(DiagnosticStatus::Fail),
                            static_cast<uint8_t>(diag.record(DiagnosticTestSlot::T01_S1Gate).status));
    TEST_ASSERT_EQUAL_STRING("ActuatorFault", diag.record(DiagnosticTestSlot::T01_S1Gate).failureReason);

    // 4. M-07: Menu 15 blocked reason MUST NOT have trailing '|' when actuatorsReady == true!
    hw.readiness.actuatorsReady = true;
    hw.readiness.sensorsReady = false;
    diag.submitLine("15", 1400u);
    const char* r15Reason = diag.record(DiagnosticTestSlot::T15_IntegratedSortingCycle).failureReason;
    const std::size_t r15Len = std::strlen(r15Reason);
    TEST_ASSERT_GREATER_THAN_UINT32(0u, static_cast<uint32_t>(r15Len));
    TEST_ASSERT_NOT_EQUAL('|', r15Reason[r15Len - 1u]);

    // 5. I-07: Non-blocking Menu 15 MUST accept 00 Abort immediately mid-cycle!
    hw.readiness.productionTimingGateClosed = true;
    hw.readiness.physicalCalibrationVerified = true;
    hw.readiness.actualRfModelReady = true;
    hw.readiness.sensorsReady = true;
    hw.readiness.actuatorsReady = true;
    hw.integratedCycleFinishAfterTicks = 100u;
    diag.submitLine("15", 1500u);
    TEST_ASSERT_TRUE(diag.isRunningTest());
    diag.tick(1510u);
    TEST_ASSERT_TRUE(diag.isRunningTest());
    diag.submitLine("00", 1520u);
    TEST_ASSERT_FALSE(diag.isRunningTest());
    TEST_ASSERT_TRUE(hw.integratedCycleAborted);
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(DiagnosticStatus::Aborted),
                            static_cast<uint8_t>(diag.record(DiagnosticTestSlot::T15_IntegratedSortingCycle).status));

    // 6. I-07: S1 confirmation MUST be invalidated by position change, fault, or abort!
    hw.autoFinishMotion = true;
    hw.servos.gateReady = true;
    hw.servos.gateState = GateState::Closed;
    hw.servos.gateMoving = false;
    diag.submitLine("01", 2000u);
    answerPrompt(diag, io, "Y", 2010u);
    answerPrompt(diag, io, "Y", 2020u);
    answerPrompt(diag, io, "Y", 2030u);
    diag.tick(2040u);
    diag.tick(2600u);
    diag.tick(2650u);
    answerPrompt(diag, io, "Y", 2680u);
    TEST_ASSERT_TRUE(diag.isS1ClosedConfirmed());

    // Position drifts to Held -> next tick invalidates confirmation even if it later returns Closed!
    hw.servos.gateState = GateState::Held;
    diag.tick(2700u);
    TEST_ASSERT_FALSE(diag.isS1ClosedConfirmed());
    hw.servos.gateState = GateState::Closed;
    diag.submitLine("04", 2720u);
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(DiagnosticStatus::Blocked),
                            static_cast<uint8_t>(diag.record(DiagnosticTestSlot::T04_S2MatangW3).status));
    TEST_ASSERT_EQUAL_UINT32(0u, hw.s2Commands);

    // M2-03: Menu 15 RunningControlledCycle timeout MUST apply safe containment and invalidate S1 confirm!
    diag.submitLine("01", 2740u);
    answerPrompt(diag, io, "Y", 2750u);
    answerPrompt(diag, io, "Y", 2760u);
    answerPrompt(diag, io, "Y", 2770u);
    hw.servos.gateMoving = false;
    hw.servos.gateState = GateState::Open;
    hw.servos.gateAngleDeg = 90.0f;
    diag.tick(2780u);
    diag.tick(3400u);
    hw.servos.gateMoving = false;
    hw.servos.gateState = GateState::Closed;
    hw.servos.gateAngleDeg = 0.0f;
    diag.tick(3420u);
    answerPrompt(diag, io, "Y", 3430u);
    TEST_ASSERT_TRUE(diag.isS1ClosedConfirmed());

    hw.readiness.productionTimingGateClosed = true;
    hw.readiness.physicalCalibrationVerified = true;
    hw.readiness.actualRfModelReady = true;
    hw.readiness.sensorsReady = true;
    hw.readiness.actuatorsReady = true;
    const uint32_t priorContain = hw.containmentCalls;
    diag.submitLine("15", 3500u);
    TEST_ASSERT_TRUE(diag.isRunningTest());
    // Trigger motion timeout (default 5000 ms) without completing cycle
    diag.tick(8600u);
    TEST_ASSERT_FALSE(diag.isRunningTest());
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(DiagnosticStatus::Fail),
                            static_cast<uint8_t>(diag.record(DiagnosticTestSlot::T15_IntegratedSortingCycle).status));
    TEST_ASSERT_EQUAL_STRING("CycleTimeout",
                             diag.record(DiagnosticTestSlot::T15_IntegratedSortingCycle).failureReason);
    TEST_ASSERT_GREATER_THAN_UINT32(priorContain, hw.containmentCalls);
    TEST_ASSERT_FALSE(diag.isS1ClosedConfirmed());
}

void test_real_actuators_abort_containment_halts_ramps_without_deadlock_or_detach() {
    test_clock::uptimeMs = 1000u;
    test_clock::waitedUs = 1'000'000u;
    test_clock::virtualTime = false;

    struct RealActuatorHarness {
        GateActuator gate;
        SortingActuator guide;
        FakeHw fallback{};

        static DiagServoSnapshot readServos(void* ctx) {
            auto& h = *static_cast<RealActuatorHarness*>(ctx);
            return {h.gate.isReady(), h.gate.state(), h.gate.isMoving(), h.gate.currentAngleDeg(),
                    h.guide.isReady(), h.guide.isMoving(), h.guide.currentAngleDeg()};
        }
        static ActuatorError s1Cmd(void* ctx, bool open) {
            auto& h = *static_cast<RealActuatorHarness*>(ctx);
            if (!h.gate.isReady()) {
                const auto e = h.gate.begin();
                if (e != ActuatorError::Ok) return e;
            }
            return open ? h.gate.commandOpen() : h.gate.commandClose();
        }
        static ActuatorError s2Cmd(void* ctx, TargetBin bin) {
            auto& h = *static_cast<RealActuatorHarness*>(ctx);
            if (!h.guide.isReady()) {
                const auto e = h.guide.begin();
                if (e != ActuatorError::Ok) return e;
            }
            return (bin == TargetBin::W2_SetengahMatang) ? h.guide.commandStandby() : h.guide.commandBin(bin);
        }
        static void tickServos(void* ctx, uint32_t nowMs) {
            auto& h = *static_cast<RealActuatorHarness*>(ctx);
            if (h.gate.isReady()) h.gate.tick(nowMs);
            if (h.guide.isReady()) h.guide.tick(nowMs);
        }
        static void applyContain(void* ctx, const StateContainmentPlan& plan) {
            auto& h = *static_cast<RealActuatorHarness*>(ctx);
            applyDiagnosticActuatorContainment(h.gate, h.guide, plan);
        }
    } harness;

    FakeIo io;
    DiagHardwarePort port = harness.fallback.port();
    port.context = &harness;
    port.readServos = &RealActuatorHarness::readServos;
    port.s1EnsureAndCommand = &RealActuatorHarness::s1Cmd;
    port.s2EnsureAndCommandBin = &RealActuatorHarness::s2Cmd;
    port.tickServos = &RealActuatorHarness::tickServos;
    port.applyContainment = &RealActuatorHarness::applyContain;
    port.readReadiness = [](void*) { return DiagReadinessSnapshot{}; };

    HardwareDiagnostics diag(io.port(), port);
    TEST_ASSERT_TRUE(diag.begin(1000u));

    // Start Menu 01 -> advance partway through S1 open ramp -> issue 00 Abort!
    diag.submitLine("01", 1010u);
    answerPrompt(diag, io, "Y", 1020u);
    answerPrompt(diag, io, "Y", 1030u);
    answerPrompt(diag, io, "Y", 1040u);
    for (uint32_t t = 1060u; t <= 1160u; t += 20u) {
        diag.tick(t);
    }
    TEST_ASSERT_TRUE(harness.gate.isMoving());
    const float angleBeforeAbort = harness.gate.currentAngleDeg();
    TEST_ASSERT_GREATER_THAN_FLOAT(0.0f, angleBeforeAbort);

    diag.submitLine("00", 1180u);
    TEST_ASSERT_FALSE(diag.isRunningTest());
    // C-01 CRITICAL: holdCommand() MUST have halted ramp immediately without detach() or blind close!
    TEST_ASSERT_FALSE(harness.gate.isMoving());
    TEST_ASSERT_TRUE(harness.gate.isReady());
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(GateState::Held),
                            static_cast<uint8_t>(harness.gate.state()));
    TEST_ASSERT_FLOAT_WITHIN(0.01f, angleBeforeAbort, harness.gate.currentAngleDeg());

    // Subsequent tickServos MUST NOT surprise-resume cancelled ramp!
    RealActuatorHarness::tickServos(&harness, 1250u);
    TEST_ASSERT_FALSE(harness.gate.isMoving());
    TEST_ASSERT_FLOAT_WITHIN(0.01f, angleBeforeAbort, harness.gate.currentAngleDeg());

    // Subsequent Menu 01 MUST NOT be permanently deadlocked by InterlockSimultaneousMotion!
    diag.submitLine("01", 1300u);
    TEST_ASSERT_TRUE(diag.isRunningTest());
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(DiagnosticStatus::Running),
                            static_cast<uint8_t>(diag.record(DiagnosticTestSlot::T01_S1Gate).status));
    // Complete Menu 01 cycle + operator Y -> confirm S1 closed -> test S2 mid-ramp 00 Abort too!
    answerPrompt(diag, io, "Y", 1310u);
    answerPrompt(diag, io, "Y", 1320u);
    answerPrompt(diag, io, "Y", 1330u);
    uint32_t t = 1350u;
    for (int i = 0; i < 80 && harness.gate.isMoving(); ++i, t += 20u) { diag.tick(t); }
    diag.tick(t);  // Enter S1SettlingOpen
    t += 600u;
    diag.tick(t);  // Command close
    for (int i = 0; i < 80 && harness.gate.isMoving(); ++i, t += 20u) { diag.tick(t); }
    diag.tick(t);  // Enter AwaitOperatorVerdict
    answerPrompt(diag, io, "Y", t + 10u);
    TEST_ASSERT_TRUE(diag.isS1ClosedConfirmed());

    // Start Menu 02 (S2 W1 = -35 deg) -> abort mid-ramp -> guide.holdCommand() freezes S2 cleanly!
    t += 30u;
    diag.submitLine("02", t);
    t += 10u;
    answerPrompt(diag, io, "Y", t);
    t += 10u;
    answerPrompt(diag, io, "Y", t);
    t += 10u;
    answerPrompt(diag, io, "Y", t);
    for (int i = 0; i < 4; ++i) { t += 20u; diag.tick(t); }
    TEST_ASSERT_TRUE(harness.guide.isMoving());
    const float guideAngleBeforeAbort = harness.guide.currentAngleDeg();
    t += 10u;
    diag.submitLine("00", t);
    TEST_ASSERT_FALSE(harness.guide.isMoving());
    TEST_ASSERT_TRUE(harness.guide.isReady());
    TEST_ASSERT_FALSE(diag.isS1ClosedConfirmed());  // Abort invalidates S1 confirmation!
    RealActuatorHarness::tickServos(&harness, t + 100u);
    TEST_ASSERT_FLOAT_WITHIN(0.01f, guideAngleBeforeAbort, harness.guide.currentAngleDeg());
}

void test_real_blynk_menu_11_isolation_polling_transmission_and_no_premature_writes() {
    struct NetHarness {
        uint32_t nowMs = 1000u;
        uint32_t nowUs = 1'000'000u;
        WifiTransportStatus wifi = WifiTransportStatus::Disconnected;
        uint32_t ip = 0u;
        bool ntpReady = false;
        BlynkTransportStatus blynk = BlynkTransportStatus::Disconnected;
        uint32_t blynkConnectCalls = 0u;
        std::vector<BlynkPinWrite> blynkWrites;

        NetworkWorkerBridge bridge;
        MonotonicClockPort clk{this, &readMs, &readUs};
        NetworkTimeService netTime{clk, bridge.wifiPort(), bridge.ntpPort()};
        CloudClient cloud{clk, bridge.blynkPort()};
        bool cloudInitialized = false;
        bool probeActive = false;
        uint32_t baseClientWrites = 0u;
        uint32_t baseWorkerWrites = 0u;

        static uint32_t readMs(void* c) { return static_cast<NetHarness*>(c)->nowMs; }
        static uint32_t readUs(void* c) { return static_cast<NetHarness*>(c)->nowUs; }

        WorkerBackendPort backendPort() {
            return {this,
                    [](void* c, const char*, const char*, uint8_t) {
                        static_cast<NetHarness*>(c)->wifi = WifiTransportStatus::InProgress;
                        return true;
                    },
                    [](void* c) { static_cast<NetHarness*>(c)->wifi = WifiTransportStatus::Disconnected; },
                    [](void* c, uint32_t& outIp) {
                        auto& h = *static_cast<NetHarness*>(c);
                        outIp = h.ip;
                        return h.wifi;
                    },
                    [](void*, const char*, const char*, int32_t, int32_t) { return true; },
                    [](void* c) { static_cast<NetHarness*>(c)->ntpReady = false; },
                    [](void* c, int64_t& e, uint32_t& s) {
                        auto& h = *static_cast<NetHarness*>(c);
                        if (!h.ntpReady) return false;
                        e = 1765700000LL;
                        s = 1u;
                        return true;
                    },
                    [](void* c, const char*, const char*, const char*, uint16_t, bool) {
                        auto& h = *static_cast<NetHarness*>(c);
                        ++h.blynkConnectCalls;
                        h.blynk = BlynkTransportStatus::Connecting;
                        return true;
                    },
                    [](void* c) { static_cast<NetHarness*>(c)->blynk = BlynkTransportStatus::Disconnected; },
                    [](void* c) { return static_cast<NetHarness*>(c)->blynk; },
                    [](void* c, const BlynkPinWrite& w) {
                        static_cast<NetHarness*>(c)->blynkWrites.push_back(w);
                        return true;
                    },
                    nullptr};
        }
    } nh;

    NetworkTimeConfig nCfg{};
    nCfg.credentials.ssid = "TestAP";
    nCfg.credentials.password = "TestPass123";
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(NetworkError::Ok),
                            static_cast<uint8_t>(nh.netTime.begin(nCfg)));

    auto bport = nh.backendPort();
    FakeIo io;
    FakeHw fallback;
    DiagHardwarePort port = fallback.port();
    port.context = &nh;
    port.readServos = [](void*) { return DiagServoSnapshot{}; };
    port.readReadiness = [](void*) { return DiagReadinessSnapshot{}; };
    port.startWifiDiag = [](void* c) {
        static_cast<NetHarness*>(c)->netTime.requestReconnect();
        return true;
    };
    port.startNtpDiag = [](void* c) {
        return static_cast<NetHarness*>(c)->netTime.isWifiConnected();
    };
    port.startBlynkDiagProbe = [](void* c) {
        auto& h = *static_cast<NetHarness*>(c);
        if (!h.netTime.isWifiConnected()) return false;
        if (!h.cloudInitialized) {
            CloudClientConfig cCfg{};
            cCfg.credentials.templateId = "TMPL12345";
            cCfg.credentials.templateName = "Orange Sorter Test";
            cCfg.credentials.authToken = "IsolatedTestToken12345";
            if (h.cloud.begin(cCfg) != CloudError::Ok) return false;
            h.cloudInitialized = true;
        } else {
            h.cloud.requestReconnect();
        }
        h.baseClientWrites = h.cloud.status().submittedWriteCount;
        h.baseWorkerWrites = h.bridge.diagnostics().workerWritesSubmitted;
        h.probeActive = true;
        SystemLiveStatus live{SystemState::Hold, {}};
        (void)h.cloud.updateLiveStatus({}, live);
        return true;
    };
    port.stopBlynkDiag = [](void* c) {
        auto& h = *static_cast<NetHarness*>(c);
        h.probeActive = false;
        if (h.cloudInitialized) {
            h.cloud.requestDisconnect();
        }
    };
    port.pollNetworkDiag = [](void* c) {
        auto& h = *static_cast<NetHarness*>(c);
        h.bridge.drainWorkerStatus(h.nowMs);
        (void)h.netTime.tick(true);
        if (h.cloudInitialized && h.probeActive) {
            SystemLiveStatus live{SystemState::Hold, {}};
            (void)h.cloud.tick(h.netTime.status(), live, true);
        }
        const auto ns = h.netTime.status();
        const auto cs = h.cloud.status();
        const auto bd = h.bridge.diagnostics();
        DiagNetworkSnapshot out{};
        out.credentialsConfigured = true;
        out.blynkCredentialsConfigured = true;
        out.wifiConnected = ns.wifiConnected;
        out.ipv4 = ns.ipv4;
        out.ntpSynchronized = ns.ntpSynchronized;
        out.wallClockValid = ns.wallClockValid;
        if (ns.wallClockValid) {
            ResolvedTimestamp ts{};
            if (h.netTime.resolveEventTimestamp(h.nowMs, ts) == NetworkError::Ok) {
                std::strncpy(out.localIso, ts.localIso, sizeof(out.localIso) - 1u);
            }
        }
        out.blynkConnected = h.probeActive && cs.blynkConnected;
        out.blynkAuthFailed = h.probeActive && (cs.blynkState == BlynkConnectionState::AuthFailed);
        out.blynkSubmittedWriteCount = cs.submittedWriteCount;
        out.blynkStatusSyncPending = cs.statusSyncPending;
        out.blynkProbeSubmitted = h.probeActive && cs.blynkConnected && !cs.statusSyncPending &&
                                  (cs.submittedWriteCount > h.baseClientWrites) &&
                                  (bd.workerWritesSubmitted > h.baseWorkerWrites);
        return out;
    };

    HardwareDiagnostics diag(io.port(), port);
    TEST_ASSERT_TRUE(diag.begin(nh.nowMs));

    auto stepNet = [&](uint32_t deltaMs) {
        nh.nowMs += deltaMs;
        nh.nowUs += deltaMs * 1000u;
        nh.bridge.stepWorker(bport, nh.nowMs, 100u);
        diag.tick(nh.nowMs);
    };

    // Run Menu 09 (WiFi) & Menu 10 (NTP): ZERO Blynk init, ZERO Blynk connect, ZERO Blynk writes!
    diag.submitLine("09", nh.nowMs);
    stepNet(50u);
    nh.wifi = WifiTransportStatus::Connected;
    nh.ip = 0xC0A8010Bu;
    stepNet(50u);
    stepNet(50u);
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(DiagnosticStatus::Pass),
                            static_cast<uint8_t>(diag.record(DiagnosticTestSlot::T09_WifiConnect).status));

    diag.submitLine("10", nh.nowMs);
    stepNet(50u);
    nh.ntpReady = true;
    stepNet(50u);
    stepNet(50u);
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(DiagnosticStatus::Pass),
                            static_cast<uint8_t>(diag.record(DiagnosticTestSlot::T10_NtpSync).status));

    // C-02 CRITICAL: Before Menu 11 isolated-device Y authorization, ZERO cloud session or traffic!
    TEST_ASSERT_FALSE(nh.cloudInitialized);
    TEST_ASSERT_EQUAL_UINT32(0u, nh.blynkConnectCalls);
    TEST_ASSERT_EQUAL_UINT32(0u, static_cast<uint32_t>(nh.blynkWrites.size()));

    // Start Menu 11 -> confirm isolated test device Y -> PollingBlynk connects & transmits 5 probe pins!
    diag.submitLine("11", nh.nowMs);
    TEST_ASSERT_FALSE(nh.cloudInitialized);  // Still NOT initialized until operator replies Y!
    diag.submitLine("Y", nh.nowMs);
    TEST_ASSERT_TRUE(nh.cloudInitialized);
    stepNet(50u);
    stepNet(50u);
    TEST_ASSERT_EQUAL_UINT32(1u, nh.blynkConnectCalls);
    nh.blynk = BlynkTransportStatus::Connected;
    for (int i = 0; i < 15; ++i) {
        stepNet(120u);
    }
    // Actual probe pins MUST have reached Core-0 backend BEFORE operator verdict prompt!
    TEST_ASSERT_GREATER_OR_EQUAL_UINT32(5u, static_cast<uint32_t>(nh.blynkWrites.size()));
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(DiagnosticStatus::Running),
                            static_cast<uint8_t>(diag.record(DiagnosticTestSlot::T11_BlynkCloud).status));

    // Operator confirms dashboard updated -> PASS and diagnostic cloud session stops cleanly!
    diag.submitLine("Y", nh.nowMs);
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(DiagnosticStatus::Pass),
                            static_cast<uint8_t>(diag.record(DiagnosticTestSlot::T11_BlynkCloud).status));
    TEST_ASSERT_FALSE(nh.probeActive);

    // Retest Menu 11 with InvalidToken -> PollingBlynk MUST fail fast with BlynkAuthFailed & stop session!
    stepNet(50u);  // Drain prior BlynkDisconnect on Core-0 worker
    diag.submitLine("11", nh.nowMs);
    diag.submitLine("Y", nh.nowMs);
    stepNet(50u);  // CloudClient pushes BlynkConnect command to bridge
    stepNet(50u);  // Core-0 worker pops BlynkConnect and transitions transport to Connecting
    TEST_ASSERT_EQUAL_UINT32(2u, nh.blynkConnectCalls);
    nh.blynk = BlynkTransportStatus::InvalidToken;
    stepNet(50u);  // Worker publishes InvalidToken -> CloudClient enters AuthFailed -> PollingBlynk fails
    stepNet(50u);
    TEST_ASSERT_FALSE(diag.isRunningTest());
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(DiagnosticStatus::Fail),
                            static_cast<uint8_t>(diag.record(DiagnosticTestSlot::T11_BlynkCloud).status));
    TEST_ASSERT_EQUAL_STRING("BlynkAuthFailed", diag.record(DiagnosticTestSlot::T11_BlynkCloud).failureReason);
    TEST_ASSERT_FALSE(nh.probeActive);
}

void test_servo_reply_at_exact_deadline_does_not_dispatch_even_across_rollover() {
    for (const uint32_t start : {100u, UINT32_MAX - 8u}) {
        FakeIo io;
        FakeHw hw;
        HardwareDiagnostics diag(io.port(), hw.port());
        TEST_ASSERT_TRUE(diag.begin(start, {10u, 1000u, 100u}));
        diag.submitLine("01", start);
        answerPrompt(diag, io, "Y", start + 1);
        answerPrompt(diag, io, "Y", start + 2);
        io.feedLine(operatorReply(io, "Y").c_str());
        diag.tick(start + 12);
        TEST_ASSERT_EQUAL_UINT32(0u, hw.s1Commands);
        TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(DiagnosticStatus::Aborted),
                               static_cast<uint8_t>(diag.record(DiagnosticTestSlot::T01_S1Gate).status));
        TEST_ASSERT_EQUAL_STRING("ConfirmationTimeout", diag.record(DiagnosticTestSlot::T01_S1Gate).failureReason);
    }
}

void test_servo_burst_cannot_authorize_future_prompts() {
    FakeIo io;
    FakeHw hw;
    HardwareDiagnostics diag(io.port(), hw.port());
    TEST_ASSERT_TRUE(diag.begin(0u));
    for (const auto* line : {"01", "Y", "Y", "Y"}) {
        io.feedLine(line);
    }
    diag.tick(1u);
    TEST_ASSERT_EQUAL_UINT32(0u, hw.s1Commands);
    TEST_ASSERT_TRUE(diag.isRunningTest());
    const auto firstReply = operatorReply(io, "Y");
    io.feedLine(firstReply.c_str());
    io.feedLine(firstReply.c_str());
    diag.tick(2u);
    const auto secondReply = operatorReply(io, "Y");
    TEST_ASSERT_TRUE(firstReply != secondReply);
    io.feedLine(firstReply.c_str());
    diag.tick(3u);
    TEST_ASSERT_EQUAL_UINT32(0u, hw.s1Commands);
}

void test_abort_beyond_serial_slot_preempts_valid_final_reply() {
    FakeIo io;
    FakeHw hw;
    HardwareDiagnostics diag(io.port(), hw.port());
    TEST_ASSERT_TRUE(diag.begin(0u));
    diag.submitLine("01", 1u);
    answerPrompt(diag, io, "Y", 2u);
    answerPrompt(diag, io, "Y", 3u);
    const auto reply = operatorReply(io, "Y");
    io.feedLine(reply.c_str());
    io.feedLine(std::string(256u - reply.size() - 5u, 'X').c_str());
    io.feedLine("00");
    TEST_ASSERT_EQUAL_UINT32(256u, static_cast<uint32_t>(io.rx.size()));
    for (uint32_t t = 4u; t < 8u; ++t) {
        auto sizeBefore = io.rx.size();
        diag.tick(t);
        TEST_ASSERT_EQUAL_UINT32(64u, static_cast<uint32_t>(sizeBefore - io.rx.size()));
        TEST_ASSERT_EQUAL_UINT32(0u, hw.s1Commands);
    }
    TEST_ASSERT_EQUAL_UINT32(1u, diag.abortCount());
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(DiagnosticStatus::Aborted),
                           static_cast<uint8_t>(diag.record(DiagnosticTestSlot::T01_S1Gate).status));
}

void test_partial_reply_expires_and_replayed_code_cannot_cross_reset() {
    FakeIo io;
    FakeHw hw;
    HardwareDiagnostics diag(io.port(), hw.port());
    const DiagConfig config{10u, 1000u, 100u};
    TEST_ASSERT_TRUE(diag.begin(0u, config));
    diag.submitLine("01", 1u);
    answerPrompt(diag, io, "Y", 2u);
    answerPrompt(diag, io, "Y", 3u);
    const auto oldReply = operatorReply(io, "Y");
    for (char ch : oldReply) {
        io.rx.push_back(ch);
    }
    diag.tick(12u);
    TEST_ASSERT_EQUAL_UINT32(0u, hw.s1Commands);
    TEST_ASSERT_TRUE(diag.isRunningTest());
    diag.tick(13u);
    TEST_ASSERT_FALSE(diag.isRunningTest());
    io.rx.push_back('\n');
    diag.tick(14u);
    TEST_ASSERT_EQUAL_UINT32(0u, hw.s1Commands);

    diag.submitLine("01", 15u);
    const auto oldSessionReply = operatorReply(io, "Y");
    TEST_ASSERT_TRUE(diag.begin(16u, config));
    diag.tick(17u);
    diag.submitLine("01", 18u);
    const auto freshSessionReply = operatorReply(io, "Y");
    TEST_ASSERT_TRUE(oldSessionReply != freshSessionReply);
    diag.submitLine(oldSessionReply.c_str(), 19u);
    TEST_ASSERT_EQUAL_UINT32(1u, diag.duplicateRejectedCount());
    TEST_ASSERT_EQUAL_UINT32(0u, hw.s1Commands);
    answerPrompt(diag, io, "Y", 20u);
    answerPrompt(diag, io, "Y", 21u);
    answerPrompt(diag, io, "Y", 22u);
    TEST_ASSERT_EQUAL_UINT32(1u, hw.s1Commands);
}

void test_pending_uart_fragment_cannot_answer_new_prompt_or_release_motion() {
    FakeIo io;
    FakeHw hw;
    HardwareDiagnostics diag(io.port(), hw.port());
    TEST_ASSERT_TRUE(diag.begin(0u));
    io.feedLine("01");
    io.rx.push_back('Y');
    io.rx.push_back(' ');
    diag.tick(1u);
    TEST_ASSERT_FALSE(diag.isRunningTest());
    io.feedLine("0000000100000001");
    diag.tick(2u);
    TEST_ASSERT_TRUE(diag.isRunningTest());
    TEST_ASSERT_EQUAL_UINT32(0u, hw.s1Commands);
    answerPrompt(diag, io, "Y", 3u);
    answerPrompt(diag, io, "Y", 4u);
    answerPrompt(diag, io, "Y", 5u);
    TEST_ASSERT_EQUAL_UINT32(1u, hw.s1Commands);
    io.rx.push_back('A');
    diag.tick(6u);
    TEST_ASSERT_TRUE(hw.servos.gateMoving);
    io.feedLine("BORT");
    diag.tick(7u);
    TEST_ASSERT_FALSE(hw.servos.gateMoving);
    TEST_ASSERT_EQUAL_UINT32(1u, hw.containmentCalls);
    TEST_ASSERT_EQUAL_UINT32(1u, hw.s1Commands);
}

void test_servo_deadline_is_read_again_after_hardware_snapshot() {
    struct ClockedIo {
        FakeIo io;
        uint32_t nowMs = 0u;
    } port;
    FakeHw hw;
    HardwareDiagnostics diag({&port,
        [](void* c) { return FakeIo::readChar(&static_cast<ClockedIo*>(c)->io); },
        [](void* c, const char* text) { FakeIo::writeText(&static_cast<ClockedIo*>(c)->io, text); },
        [](void* c) { return static_cast<ClockedIo*>(c)->nowMs; }}, hw.port());
    TEST_ASSERT_TRUE(diag.begin(0u, {10u, 1000u, 100u}));
    port.nowMs = 1u;
    diag.submitLine("01", 1u);
    port.nowMs = 2u;
    answerPrompt(diag, port.io, "Y", 2u);
    port.nowMs = 3u;
    answerPrompt(diag, port.io, "Y", 3u);
    port.nowMs = 11u;
    hw.clockToAdvanceOnServoRead = &port.nowMs;
    hw.advanceOnServoReadMs = 1u;
    // The first authorization snapshot returns before the deadline. The final
    // predispatch snapshot returns at the deadline and must cancel the request.
    answerPrompt(diag, port.io, "Y", 11u);
    TEST_ASSERT_EQUAL_UINT32(0u, hw.s1Commands);
    TEST_ASSERT_EQUAL_STRING("ConfirmationTimeout", diag.record(DiagnosticTestSlot::T01_S1Gate).failureReason);
}

void test_each_guide_route_needs_fresh_valid_prechecks_and_closed_interlock() {
    const struct {
        const char* command;
        DiagnosticTestSlot slot;
        TargetBin bin;
    } routes[] = {{"02", DiagnosticTestSlot::T02_S2MentahW1, TargetBin::W1_Mentah},
                  {"03", DiagnosticTestSlot::T03_S2SetengahMatangW2, TargetBin::W2_SetengahMatang},
                  {"04", DiagnosticTestSlot::T04_S2MatangW3, TargetBin::W3_Matang},
                  {"05", DiagnosticTestSlot::T05_S2Standby, TargetBin::W2_SetengahMatang}};
    for (const auto& route : routes) {
        for (int fault = 0; fault < 3; ++fault) {
            FakeIo io;
            FakeHw hw;
            HardwareDiagnostics diag(io.port(), hw.port());
            TEST_ASSERT_TRUE(diag.begin(0u, {11u, 1000u, 100u}));
            diag.submitLine("01", 1u);
            answerPrompt(diag, io, "Y", 2u);
            answerPrompt(diag, io, "Y", 3u);
            answerPrompt(diag, io, "Y", 4u);
            diag.tick(5u);
            diag.tick(505u);
            diag.tick(506u);
            answerPrompt(diag, io, "Y", 507u);
            TEST_ASSERT_TRUE(diag.isS1ClosedConfirmed());

            diag.submitLine(route.command, 508u);
            answerPrompt(diag, io, "Y", 509u);
            answerPrompt(diag, io, "Y", 510u);
            const auto finalReply = operatorReply(io, "Y");
            if (fault == 1) {
                hw.servos.gateReady = false;
                hw.servos.gateState = GateState::Fault;
            }
            if (fault == 2) {
                // Movement/change away and back on separate ticks retires the code.
                hw.servos.gateAngleDeg = 1.0f;
                diag.tick(511u);
                hw.servos.gateAngleDeg = 0.0f;
            }
            diag.submitLine(finalReply.c_str(), 512u);
            if (fault != 0) {
                TEST_ASSERT_EQUAL_UINT32(0u, hw.s2Commands);
                TEST_ASSERT_FALSE(diag.isS1ClosedConfirmed());
                TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(DiagnosticStatus::Aborted),
                    static_cast<uint8_t>(diag.record(route.slot).status));
                continue;
            }
            TEST_ASSERT_EQUAL_UINT32(1u, hw.s2Commands);
            TEST_ASSERT_EQUAL_INT8(static_cast<int8_t>(route.bin), static_cast<int8_t>(hw.lastS2Bin));
            diag.tick(513u);
            answerPrompt(diag, io, "Y", 514u);
            TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(DiagnosticStatus::Pass),
                static_cast<uint8_t>(diag.record(route.slot).status));
        }
    }
}

void test_controlled_cycle_does_not_step_while_abort_batch_is_incomplete() {
    for (const bool deliverAbort : {false, true}) {
        FakeIo io;
        FakeHw hw;
        hw.readiness.productionTimingGateClosed = true;
        hw.readiness.physicalCalibrationVerified = true;
        hw.readiness.actualRfModelReady = true;
        hw.readiness.sensorsReady = true;
        hw.readiness.actuatorsReady = true;
        hw.integratedCycleFinishAfterTicks = 100u;
        HardwareDiagnostics diag(io.port(), hw.port());
        TEST_ASSERT_TRUE(diag.begin(0u, {10u, 10u, 100u}));
        diag.submitLine("15", 1u);
        TEST_ASSERT_TRUE(hw.integratedCycleCalled);
        if (deliverAbort) {
            io.feedLine(std::string(63u, 'X').c_str());
            io.feedLine("ABORT");
        } else {
            io.rx.push_back('\x01');
        }
        diag.tick(2u);
        TEST_ASSERT_EQUAL_UINT32(0u, hw.integratedCycleTicks);
        diag.tick(deliverAbort ? 3u : 11u);
        TEST_ASSERT_EQUAL_UINT32(0u, hw.integratedCycleTicks);
        TEST_ASSERT_TRUE(hw.integratedCycleAborted);
        TEST_ASSERT_EQUAL_UINT32(1u, hw.containmentCalls);
        TEST_ASSERT_EQUAL_STRING(deliverAbort ? "OperatorAbortCommand" : "CycleTimeout",
                                 diag.record(DiagnosticTestSlot::T15_IntegratedSortingCycle).failureReason);
    }
}

void test_abort_arriving_during_final_snapshot_preempts_actuator_dispatch() {
    FakeIo io;
    FakeHw hw;
    HardwareDiagnostics diag(io.port(), hw.port());
    TEST_ASSERT_TRUE(diag.begin(0u));
    diag.submitLine("01", 1u);
    answerPrompt(diag, io, "Y", 2u);
    answerPrompt(diag, io, "Y", 3u);
    io.feedLine(operatorReply(io, "Y").c_str());
    hw.abortDuringServoRead = &io;
    hw.servoReadsUntilAbort = 2u;
    diag.tick(4u);
    TEST_ASSERT_EQUAL_UINT32(0u, hw.s1Commands);
    TEST_ASSERT_EQUAL_UINT32(3u, static_cast<uint32_t>(io.rx.size()));
    diag.tick(5u);
    TEST_ASSERT_EQUAL_UINT32(0u, hw.s1Commands);
    TEST_ASSERT_GREATER_THAN_UINT32(0u, hw.containmentCalls);
    TEST_ASSERT_FALSE(diag.isRunningTest());
}

void test_late_abort_before_close_or_controlled_step_blocks_motion_progress() {
    for (const bool controlledCycle : {false, true}) {
        FakeIo io;
        FakeHw hw;
        HardwareDiagnostics diag(io.port(), hw.port());
        TEST_ASSERT_TRUE(diag.begin(0u));
        if (controlledCycle) {
            hw.readiness = {true, true, true, true, true};
            diag.submitLine("15", 1u);
            TEST_ASSERT_TRUE(hw.integratedCycleCalled);
            hw.servoReadsUntilAbort = 1u;
        } else {
            diag.submitLine("01", 1u);
            answerPrompt(diag, io, "Y", 2u);
            answerPrompt(diag, io, "Y", 3u);
            answerPrompt(diag, io, "Y", 4u);
            diag.tick(5u);
            TEST_ASSERT_TRUE(hw.lastS1Open);
            TEST_ASSERT_EQUAL_UINT32(1u, hw.s1Commands);
            hw.servoReadsUntilAbort = 2u;
        }
        hw.abortDuringServoRead = &io;
        diag.tick(505u);
        TEST_ASSERT_EQUAL_UINT32(controlledCycle ? 0u : 1u, hw.s1Commands);
        TEST_ASSERT_EQUAL_UINT32(0u, hw.integratedCycleTicks);
        diag.tick(506u);
        TEST_ASSERT_FALSE(diag.isRunningTest());
        TEST_ASSERT_EQUAL_UINT32(1u, hw.containmentCalls);
    }
}

void test_package_c_s10_s11_s12_s13_diagnostics_integrity() {
    FakeIo io;
    FakeHw hw;
    HardwareDiagnostics diag(io.port(), hw.port());
    TEST_ASSERT_TRUE(diag.begin(1000u));

    // S-13 Menu 06: invalid colorAvg MUST FAIL even when colorError==Ok && colorRaw.valid!
    hw.colorSnap.colorError = ColorSensorError::Ok;
    hw.colorSnap.colorRaw = {111u, 222u, 333u, 444u, true, 1000u};
    hw.colorSnap.colorAvg = {};  // valid == false
    diag.submitLine("06", 1010u);
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(DiagnosticStatus::Fail),
                            static_cast<uint8_t>(diag.record(DiagnosticTestSlot::T06_Tcs34725Rgbc).status));
    TEST_ASSERT_EQUAL_STRING("ColorAverageInvalid",
                             diag.record(DiagnosticTestSlot::T06_Tcs34725Rgbc).failureReason);

    // Valid colorAvg displays per-channel averages (R/G/B/C)
    hw.colorSnap.colorAvg = {120u, 230u, 340u, 450u, true, 1050u};
    diag.submitLine("06", 1060u);
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(DiagnosticStatus::Pass),
                            static_cast<uint8_t>(diag.record(DiagnosticTestSlot::T06_Tcs34725Rgbc).status));
    TEST_ASSERT_NOT_NULL(std::strstr(diag.record(DiagnosticTestSlot::T06_Tcs34725Rgbc).actualObservation,
                                     "AVG=120/230/340/450"));

    // S-11 Menu 17: Mandatory TCS34725 absence MUST FAIL even if I2C bus ok & disarmed;
    // optional OLED absence with TCS ACK MUST PASS!
    hw.selfCheck = {true, false, false, true, 100000u, 90000u};
    diag.submitLine("17", 1100u);
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(DiagnosticStatus::Fail),
                            static_cast<uint8_t>(diag.record(DiagnosticTestSlot::T17_BootBusSelfCheck).status));
    TEST_ASSERT_EQUAL_STRING("I2CDeviceNotFound_TCS34725",
                             diag.record(DiagnosticTestSlot::T17_BootBusSelfCheck).failureReason);

    hw.selfCheck = {true, true, false, true, 100000u, 90000u};
    diag.submitLine("17", 1110u);
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(DiagnosticStatus::Pass),
                            static_cast<uint8_t>(diag.record(DiagnosticTestSlot::T17_BootBusSelfCheck).status));

    hw.selfCheck = {true, true, true, true, 100000u, 90000u};
    diag.submitLine("17", 1120u);
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(DiagnosticStatus::Pass),
                            static_cast<uint8_t>(diag.record(DiagnosticTestSlot::T17_BootBusSelfCheck).status));

    hw.selfCheck = {false, false, false, true, 100000u, 90000u};
    diag.submitLine("17", 1130u);
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(DiagnosticStatus::Fail),
                            static_cast<uint8_t>(diag.record(DiagnosticTestSlot::T17_BootBusSelfCheck).status));

    // S-10 Menu 14: Isolated FIFO replay with order + original timestamps + empty queue
    diag.submitLine("14", 1200u);
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(DiagnosticStatus::Pass),
                            static_cast<uint8_t>(diag.record(DiagnosticTestSlot::T14_OfflineQueueIsolated).status));
    TEST_ASSERT_NOT_NULL(std::strstr(diag.record(DiagnosticTestSlot::T14_OfflineQueueIsolated).actualObservation,
                                     "REPLAY_ORDER_TS_OK"));

    // S-12 CSV RFC-4180 escaping: inject comma, quote, CR, LF into versionInfo field!
    hw.readiness.firmwareVersion = "FW,\"v1\"\r\nX";
    diag.submitLine("13", 1300u);
    io.tx.clear();
    diag.submitLine("16", 1310u);
    const std::size_t beginPos = io.tx.find("BEGIN_DIAG_CSV\n");
    const std::size_t endPos = io.tx.find("END_DIAG_CSV\n");
    TEST_ASSERT_TRUE(beginPos != std::string::npos && endPos != std::string::npos);
    const std::string csvBlock = io.tx.substr(beginPos + 15u, endPos - (beginPos + 15u));
    // Verify properly escaped quoted field with doubled quotes "" inside CSV block!
    TEST_ASSERT_NOT_NULL(std::strstr(csvBlock.c_str(), "\"FW,\"\"v1\"\"\r\nX|"));
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_startup_has_zero_actuator_motion_and_disarmed_sorting);
    RUN_TEST(test_menu_parsing_invalid_overflow_duplicate_and_timeout_handling);
    RUN_TEST(test_servo_interlock_pre_motion_checklist_operator_verdict_and_abort_containment);
    RUN_TEST(test_verdict_integrity_sensors_oled_blynk_ai_integrated_and_zero_prod_contamination);
    RUN_TEST(test_remediation_s1_detached_unconfirmed_interlock_mid_motion_fault_and_trailing_pipe);
    RUN_TEST(test_real_actuators_abort_containment_halts_ramps_without_deadlock_or_detach);
    RUN_TEST(test_real_blynk_menu_11_isolation_polling_transmission_and_no_premature_writes);
    RUN_TEST(test_servo_reply_at_exact_deadline_does_not_dispatch_even_across_rollover);
    RUN_TEST(test_servo_burst_cannot_authorize_future_prompts);
    RUN_TEST(test_abort_beyond_serial_slot_preempts_valid_final_reply);
    RUN_TEST(test_partial_reply_expires_and_replayed_code_cannot_cross_reset);
    RUN_TEST(test_pending_uart_fragment_cannot_answer_new_prompt_or_release_motion);
    RUN_TEST(test_servo_deadline_is_read_again_after_hardware_snapshot);
    RUN_TEST(test_each_guide_route_needs_fresh_valid_prechecks_and_closed_interlock);
    RUN_TEST(test_controlled_cycle_does_not_step_while_abort_batch_is_incomplete);
    RUN_TEST(test_abort_arriving_during_final_snapshot_preempts_actuator_dispatch);
    RUN_TEST(test_late_abort_before_close_or_controlled_step_blocks_motion_progress);
    RUN_TEST(test_package_c_s10_s11_s12_s13_diagnostics_integrity);
    return UNITY_END();
}
