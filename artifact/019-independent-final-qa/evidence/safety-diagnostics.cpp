#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>

#include "diagnostics/HardwareDiagnostics.hpp"

using namespace orange_sorter::diagnostics;
using namespace orange_sorter::application;
using namespace orange_sorter::hardware;
using namespace orange_sorter::models;

struct Fixture {
    std::string rx, tx;
    std::size_t rxOffset = 0;
    unsigned gateOpen = 0, gateClose = 0, guide = 0, contain = 0, probes = 0, stops = 0;
    TargetBin lastBin = TargetBin::None;
    DiagServoSnapshot servos{};
    DiagSensorSnapshot color{}, size{};
    DiagOledSnapshot oled{};
    DiagNetworkSnapshot net{};
    DiagReadinessSnapshot readiness{};
    DiagSelfCheckSnapshot selfCheck{};
    HardwareDiagnostics diag{ioPort(), hardwarePort()};

    static Fixture& self(void* ctx) { return *static_cast<Fixture*>(ctx); }
    DiagIoPort ioPort() {
        return {this,
                [](void* c)->int { auto& f = self(c); return f.rxOffset < f.rx.size() ? f.rx[f.rxOffset++] : -1; },
                [](void* c, const char* t) { self(c).tx += t; }};
    }
    DiagHardwarePort hardwarePort() {
        DiagHardwarePort p{};
        p.context = this;
        p.readServos = [](void* c) { return self(c).servos; };
        p.s1EnsureAndCommand = [](void* c, bool open) {
            auto& f = self(c);
            open ? ++f.gateOpen : ++f.gateClose;
            f.servos.gateReady = true;
            f.servos.gateState = open ? GateState::Open : GateState::Closed;
            return ActuatorError::Ok;
        };
        p.s2EnsureAndCommandBin = [](void* c, TargetBin bin) {
            auto& f = self(c);
            ++f.guide;
            f.lastBin = bin;
            f.servos.guideReady = true;
            return ActuatorError::Ok;
        };
        p.tickServos = [](void*, uint32_t) {};
        p.applyContainment = [](void* c, const StateContainmentPlan&) { ++self(c).contain; };
        p.runColorCheck = [](void* c) { return self(c).color; };
        p.runSizeCheck = [](void* c) { return self(c).size; };
        p.runOledCheck = [](void* c) { return self(c).oled; };
        p.startWifiDiag = [](void*) { return true; };
        p.startNtpDiag = [](void*) { return true; };
        p.startBlynkDiagProbe = [](void* c) { ++self(c).probes; return true; };
        p.stopBlynkDiag = [](void* c) { ++self(c).stops; };
        p.pollNetworkDiag = [](void* c) { return self(c).net; };
        p.readReadiness = [](void* c) { return self(c).readiness; };
        p.runSelfCheck = [](void* c) { return self(c).selfCheck; };
        p.startControlledIntegratedCycle = [](void*, char*, std::size_t) { return true; };
        p.stepControlledIntegratedCycle =
            [](void*, uint32_t, bool&, bool&, char*, std::size_t, char*, std::size_t) { return false; };
        p.abortControlledIntegratedCycle = [](void*) {};
        return p;
    }
    bool begin(uint32_t now = 0) { return diag.begin(now, {10, 1000, 100}); }
    void input(const char* line, uint32_t now) { rx += line; diag.tick(now); }
    DiagnosticStatus status(DiagnosticTestSlot slot) const { return diag.record(slot).status; }
};

unsigned failures = 0;
void check(bool truth, const char* what) {
    std::printf("%s %s\n", truth ? "PASS" : "FAIL", what);
    if (!truth) { ++failures; }
}

int main() {
    using Slot = DiagnosticTestSlot;
    using Status = DiagnosticStatus;
    Fixture expired;
    check(expired.begin(), "diagnostic fixture starts disarmed");
    expired.input("01\n", 0);
    expired.input("Y\n", 1);
    expired.input("Y\n", 2);
    expired.input("Y\n", 12);
    std::printf("OBS S1 exact-deadline gateOpen=%u containment=%u status=%s\n",
                expired.gateOpen, expired.contain, diagnosticStatusToString(expired.status(Slot::T01_S1Gate)));
    check(expired.gateOpen == 0 && expired.contain == 1 && expired.status(Slot::T01_S1Gate) == Status::Aborted,
          "expired final Y does not authorize S1");

    Fixture wrapped;
    wrapped.begin(UINT32_MAX - 4u);
    wrapped.input("01\n", UINT32_MAX - 4u);
    wrapped.input("Y\n", UINT32_MAX - 3u);
    wrapped.input("Y\n", UINT32_MAX - 2u);
    wrapped.input("Y\n", 8);
    check(wrapped.gateOpen == 0 && wrapped.status(Slot::T01_S1Gate) == Status::Aborted,
          "expired final Y across uptime rollover does not authorize S1");

    Fixture burst;
    burst.begin();
    burst.input("01\nY\nY\nY\n", 20);
    std::printf("OBS single serial burst commanded %u S1 open(s)\n", burst.gateOpen);
    check(burst.gateOpen == 0, "buffered replies cannot authorize independent safety prompts in same serial poll");

    Fixture normal;
    normal.begin();
    normal.input("02\n", 1);
    check(normal.status(Slot::T02_S2MentahW1) == Status::Blocked && normal.guide == 0,
          "S2 blocked before confirmation of S1");
    normal.input("01\r\n", 2);
    normal.input("Y\n", 3);
    normal.input("Y\n", 4);
    normal.input("Y\n", 5);
    normal.diag.tick(505);
    normal.diag.tick(506);
    normal.input("Y\n", 507);
    check(normal.gateOpen == 1 && normal.gateClose == 1 && normal.diag.isS1ClosedConfirmed() &&
              normal.status(Slot::T01_S1Gate) == Status::Pass, "fresh staged S1 confirmation and cycle");
    normal.input("02\n", 508);
    normal.input("Y\n", 509);
    normal.input("Y\n", 510);
    normal.input("Y\n", 511);
    normal.input("Y\n", 512);
    check(normal.lastBin == TargetBin::W1_Mentah && normal.status(Slot::T02_S2MentahW1) == Status::Pass,
          "menu 02 requests W1 after S1 confirmation");
    normal.input("03\n", 513);
    normal.input("Y\n", 514);
    normal.input("Y\n", 515);
    normal.input("Y\n", 516);
    normal.input("S\n", 517);
    check(normal.lastBin == TargetBin::W2_SetengahMatang && normal.status(Slot::T03_S2SetengahMatangW2) == Status::Skipped,
          "menu 03 requests center and respects S verdict");
    normal.input("04\n", 518);
    normal.input("Y\n", 519);
    normal.input("Y\n", 520);
    normal.input("Y\n", 521);
    normal.input("N\n", 522);
    check(normal.lastBin == TargetBin::W3_Matang && normal.status(Slot::T04_S2MatangW3) == Status::Fail,
          "menu 04 requests W3 and respects N verdict");
    normal.input("05\n", 523);
    normal.input("Y\n", 524);
    normal.input("Y\n", 525);
    normal.input("Y\n", 526);
    normal.input("00\n", 527);
    check(normal.lastBin == TargetBin::W2_SetengahMatang && normal.status(Slot::T05_S2Standby) == Status::Aborted &&
              normal.contain == 1 && !normal.diag.isS1ClosedConfirmed(),
          "menu 00 clears S1 interlock confirmation and contains active menu 05");

    Fixture observations;
    observations.begin();
    observations.color.colorError = ColorSensorError::Ok;
    observations.color.colorRaw = {100, 200, 300, 400, true, 8};
    observations.input("06\n", 8);
    check(observations.status(Slot::T06_Tcs34725Rgbc) == Status::Fail,
          "menu 06 rejects missing 10-reading average even when raw is valid");
    observations.color.colorAvg = {120, 220, 320, 420, true, 9};
    observations.input("06\n", 9);
    check(observations.status(Slot::T06_Tcs34725Rgbc) == Status::Pass &&
              std::strstr(observations.diag.record(Slot::T06_Tcs34725Rgbc).actualObservation, "RAW_ONLY"),
          "menu 06 valid observation marks raw-only");
    observations.size.sizeError = SizeSensorError::EchoTimeout;
    observations.input("07\n", 10);
    check(observations.status(Slot::T07_HcSr04Distance) == Status::Fail, "menu 07 rejects timeout");
    observations.size.sizeError = SizeSensorError::Ok;
    observations.size.rawDistanceMm = 120;
    observations.input("07\n", 11);
    check(observations.status(Slot::T07_HcSr04Distance) == Status::Pass, "menu 07 reports raw valid distance");
    observations.oled.displayError = DisplayError::DeviceNotFound;
    observations.input("08\n", 12);
    check(observations.status(Slot::T08_OledDisplay) == Status::Skipped, "menu 08 skips deferred OLED");
    observations.oled = {DisplayError::Ok, true};
    observations.input("08\n", 13);
    check(observations.status(Slot::T08_OledDisplay) == Status::Running, "menu 08 waits for operator after I2C");
    observations.input("Y\n", 14);
    check(observations.status(Slot::T08_OledDisplay) == Status::Pass, "menu 08 records operator observation");

    Fixture network;
    network.begin();
    network.input("09\n", 0);
    check(network.status(Slot::T09_WifiConnect) == Status::Blocked, "menu 09 blocks unconfigured WiFi");
    network.net.credentialsConfigured = true;
    network.net.wifiConnected = true;
    network.net.ipv4 = 0xC0000201u;
    network.input("09\n", 1);
    check(network.status(Slot::T09_WifiConnect) == Status::Pass, "menu 09 requires connected IPv4");
    network.input("10\n", 2);
    network.diag.tick(102);
    check(network.status(Slot::T10_NtpSync) == Status::Fail &&
          std::strstr(network.diag.record(Slot::T10_NtpSync).actualObservation, "UPTIME_MS"),
          "menu 10 timeout retains uptime fallback");
    network.net.blynkCredentialsConfigured = true;
    network.input("11\n", 103);
    check(network.probes == 0, "menu 11 does not probe before isolated-device confirmation");
    network.input("Y\n", 104);
    network.net.blynkConnected = true;
    network.net.blynkProbeSubmitted = true;
    network.diag.tick(105);
    check(network.probes == 1 && network.status(Slot::T11_BlynkCloud) == Status::Running,
          "menu 11 does not claim cloud delivery on submission");
    network.input("Y\n", 106);
    check(network.stops == 1 && network.status(Slot::T11_BlynkCloud) == Status::Pass,
          "menu 11 records operator-confirmed dashboard and closes probe");

    Fixture software;
    software.begin();
    software.input("12\n12s\n13\n14\n15\n", 1);
    check(software.status(Slot::T12_AiActualModel) == Status::Blocked &&
              software.status(Slot::T12S_AiSyntheticSoftware) == Status::Pass,
          "menu 12/12S preserves honest separate actual and synthetic statuses");
    check(software.status(Slot::T13_LoggerCounterIsolated) == Status::Pass, "menu 13 software smoke returns PASS");
    check(software.status(Slot::T14_OfflineQueueIsolated) == Status::Pass, "menu 14 software smoke returns PASS");
    check(software.status(Slot::T15_IntegratedSortingCycle) == Status::Blocked, "menu 15 default gates block");
    software.selfCheck = {true, false, false, true, 10000, 8000};
    software.input("17\n", 2);
    std::printf("OBS no TCS ACK with I2C controller up: %s %s\n",
                diagnosticStatusToString(software.status(Slot::T17_BootBusSelfCheck)),
                software.diag.record(Slot::T17_BootBusSelfCheck).actualObservation);
    check(software.status(Slot::T17_BootBusSelfCheck) == Status::Fail,
          "menu 17 fails mandatory TCS34725 absence even when optional OLED is absent");
    software.input("18\n", 3);
    check(software.status(Slot::T18_SafeFaultContainment) == Status::Pass, "menu 18 software smoke returns PASS");
    software.input("16\n", 4);
    auto csvStart = software.tx.find("BEGIN_DIAG_CSV\n");
    auto csvEnd = software.tx.find("END_DIAG_CSV\n", csvStart);
    check(csvStart != std::string::npos && csvEnd != std::string::npos, "menu 16 emits delimited CSV block");
    if (csvStart != std::string::npos && csvEnd != std::string::npos) {
        std::printf("%s", software.tx.substr(csvStart, csvEnd + std::strlen("END_DIAG_CSV\n") - csvStart).c_str());
    }
    std::printf("FAILURES=%u\n", failures);
    return failures == 0 ? 0 : 1;
}
