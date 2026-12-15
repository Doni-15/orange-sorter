#include <Arduino.h>
#include <Wire.h>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include "config/Pins.hpp"
#include "config/SystemConfig.hpp"
#include "diagnostics/HardwareDiagnostics.hpp"
#include "hardware/ColorSensor.hpp"
#include "hardware/Display.hpp"
#include "hardware/SizeSensor.hpp"

using namespace orange_sorter;
using namespace orange_sorter::diagnostics;
using namespace orange_sorter::application;
using namespace orange_sorter::hardware;
using namespace orange_sorter::models;

namespace {

unsigned failures = 0u;
void check(bool truth, const char* what) {
    std::printf("%s %s\n", truth ? "PASS" : "FAIL", what);
    if (!truth) { ++failures; }
}

std::string latestReply(const std::string& tx, const char* ans) {
    const auto last = tx.find_last_not_of('\n');
    if (last != std::string::npos) {
        const auto start = tx.rfind('\n', last);
        const auto pos = tx.find("CODE=", start == std::string::npos ? 0u : start + 1u);
        if (pos != std::string::npos) {
            return std::string(ans) + " " + tx.substr(pos + 5u, last - pos - 4u) + "\n";
        }
    }
    return std::string(ans) + "\n";
}

struct Fixture {
    std::string rx, tx;
    std::size_t rxOffset = 0u;
    unsigned gateOpen = 0u, gateClose = 0u, guide = 0u, contain = 0u, probes = 0u, stops = 0u;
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
                [](void* c) -> int {
                    auto& f = self(c);
                    return f.rxOffset < f.rx.size() ? static_cast<unsigned char>(f.rx[f.rxOffset++]) : -1;
                },
                [](void* c, const char* t) { self(c).tx += t; },
                nullptr,
                [](void* c) { auto& f = self(c); return f.rxOffset < f.rx.size(); }};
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
            f.servos.gateAngleDeg = open ? 90.0f : 0.0f;
            return ActuatorError::Ok;
        };
        p.s2EnsureAndCommandBin = [](void* c, TargetBin bin) {
            auto& f = self(c);
            ++f.guide;
            f.lastBin = bin;
            f.servos.guideReady = true;
            f.servos.guideAngleDeg = (bin == TargetBin::W1_Mentah) ? -35.0f
                                   : (bin == TargetBin::W3_Matang) ? 35.0f : 0.0f;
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
    bool begin(uint32_t now = 0u) { return diag.begin(now, {10u, 1000u, 100u}); }
    void input(const char* line, uint32_t now) { rx += line; diag.tick(now); }
    void reply(const char* ans, uint32_t now) {
        const auto s = latestReply(tx, ans);
        input(s.c_str(), now);
    }
    DiagnosticStatus status(DiagnosticTestSlot slot) const { return diag.record(slot).status; }
};

struct ColdTcsDevice {
    uint8_t enable = 0u, atime = 0u, gain = 0u;
    uint32_t enabledAt = 0u;
    unsigned cycle = 0u, aenWrites = 0u;
    static ColdTcsDevice* active;

    void reset() {
        *this = {};
        active = this;
        Wire = {};
        Wire.peripheral = &handle;
        test_clock::virtualTime = true;
        test_clock::nowUs = 0u;
        test_clock::waitedUs = 0u;
    }

    static TwoWire::Exchange handle(const TwoWire::Exchange& req) {
        auto& d = *active;
        auto answer = req;
        if (req.address == 0x3Cu) {
            return answer;
        }
        if (req.address != 0x29u || req.tx.empty()) { return answer; }
        test_clock::advance(420u);
        const uint8_t reg = req.tx.front() & 0x1Fu;
        if (req.tx.size() == 2u) {
            switch (reg) {
                case 0u:
                    d.enable = req.tx[1];
                    if ((d.enable & 2u) != 0u) {
                        d.enabledAt = micros();
                        ++d.cycle;
                        ++d.aenWrites;
                    }
                    break;
                case 1u: d.atime = req.tx[1]; break;
                case 0x0Fu: d.gain = req.tx[1]; break;
                default: break;
            }
            return answer;
        }
        if (req.requestedBytes == 1u) {
            uint8_t val = 0u;
            switch (reg) {
                case 0u: val = d.enable; break;
                case 1u: val = d.atime; break;
                case 0x0Fu: val = d.gain; break;
                case 0x12u: val = 0x44u; break;
                case 0x13u: val = ((d.enable & 2u) && (micros() - d.enabledAt >= 50'400u)) ? 1u : 0u; break;
                default: break;
            }
            answer.rx.push_back(val);
        } else if (req.requestedBytes == 2u) {
            const unsigned idx = (reg - 0x14u) / 2u;
            constexpr unsigned base[]{1000u, 100u, 200u, 300u};
            const unsigned counts = base[idx] + d.cycle;
            answer.rx = {static_cast<uint8_t>(counts & 255u), static_cast<uint8_t>(counts >> 8u)};
        }
        return answer;
    }
};
ColdTcsDevice* ColdTcsDevice::active = nullptr;

}  // namespace

int main() {
    using Slot = DiagnosticTestSlot;
    using Status = DiagnosticStatus;

    // 1. S-01 + Menu 01..05 full route and interlock checks with prompt-code replies
    Fixture normal;
    check(normal.begin(), "diagnostic fixture starts disarmed");
    normal.input("02\n", 1u);
    check(normal.status(Slot::T02_S2MentahW1) == Status::Blocked && normal.guide == 0u,
          "S2 blocked before confirmation of S1");
    normal.input("01\r\n", 2u);
    normal.reply("Y", 3u);
    normal.reply("Y", 4u);
    normal.reply("Y", 5u);
    normal.diag.tick(505u);
    normal.diag.tick(506u);
    normal.reply("Y", 507u);
    check(normal.gateOpen == 1u && normal.gateClose == 1u && normal.diag.isS1ClosedConfirmed() &&
          normal.status(Slot::T01_S1Gate) == Status::Pass, "fresh staged S1 confirmation and cycle");
    normal.input("02\n", 508u);
    normal.reply("Y", 509u); normal.reply("Y", 510u); normal.reply("Y", 511u); normal.reply("Y", 512u);
    check(normal.lastBin == TargetBin::W1_Mentah && normal.status(Slot::T02_S2MentahW1) == Status::Pass,
          "menu 02 requests W1 after S1 confirmation");
    normal.input("03\n", 513u);
    normal.reply("Y", 514u); normal.reply("Y", 515u); normal.reply("Y", 516u); normal.reply("S", 517u);
    check(normal.lastBin == TargetBin::W2_SetengahMatang && normal.status(Slot::T03_S2SetengahMatangW2) == Status::Skipped,
          "menu 03 requests center and respects S verdict");
    normal.input("04\n", 518u);
    normal.reply("Y", 519u); normal.reply("Y", 520u); normal.reply("Y", 521u); normal.reply("N", 522u);
    check(normal.lastBin == TargetBin::W3_Matang && normal.status(Slot::T04_S2MatangW3) == Status::Fail,
          "menu 04 requests W3 and respects N verdict");
    normal.input("05\n", 523u);
    normal.reply("Y", 524u); normal.reply("Y", 525u); normal.reply("Y", 526u);
    normal.input("00\n", 527u);
    check(normal.lastBin == TargetBin::W2_SetengahMatang && normal.status(Slot::T05_S2Standby) == Status::Aborted &&
          normal.contain == 1u && !normal.diag.isS1ClosedConfirmed(),
          "menu 00 clears S1 interlock confirmation and contains active menu 05");

    // 2. S-06: Cold TCS34725 on Menu 06 and OLED+TCS coexistence on Menu 08 (zero unnecessary AEN restarts!)
    ColdTcsDevice tcsDev;
    tcsDev.reset();
    ColorSensor realColor;
    Display realDisplay;
    check(realDisplay.begin() == DisplayError::Ok &&
          realDisplay.showStatus("STD-DIAG-01", "OLED + I2C CHECK", false) == DisplayError::Ok,
          "cold OLED frame renders before TCS cold init");
    check(realColor.begin() == ColorSensorError::Ok, "cold TCS begin succeeds");
    ColorReading coldRaw{}, coldAvg{};
    check(realColor.waitReadyAndReadRaw(coldRaw) == ColorSensorError::Ok && coldRaw.valid && tcsDev.aenWrites == 1u,
          "S-06 cold Menu 06/08 waits for initial AVALID without restarting AEN");
    check(realColor.readAveraged(config::SystemConfig::kColorSampleCount, coldAvg) == ColorSensorError::Ok && coldAvg.valid,
          "S-06 cold Menu 06 10-reading average succeeds immediately after initial exposure");

    // 3. S-09: Repeated Menu 07 guarded reads enforce >= 61,000 us trigger spacing
    SizeSensor realSize;
    test_gpio::state = {};
    test_clock::virtualTime = true;
    test_clock::nowUs = 1000u;
    test_clock::waitedUs = 0u;
    check(realSize.begin() == SizeSensorError::Ok, "ultrasonic guarded mode initializes");
    test_gpio::state.echo = {0u, 100u, 700u};
    float d1 = 0.0f, d2 = 0.0f;
    check(realSize.readDistanceMmGuarded(d1) == SizeSensorError::Ok && std::abs(d1 - 120.05f) < 0.01f,
          "S-09 first guarded distance reading converts 700 us -> 120.05 mm");
    check(realSize.readDistanceMmGuarded(d2) == SizeSensorError::Ok && std::abs(d2 - 120.05f) < 0.01f,
          "S-09 immediate second guarded reading succeeds");
    std::vector<uint32_t> trigs;
    for (const auto& ev : test_gpio::state.calls) {
        if (ev.operation == test_gpio::Operation::Write && ev.pin == config::Pins::kUltrasonicTrig &&
            ev.value == HIGH) {
            trigs.push_back(ev.atUs);
        }
    }
    const uint32_t spacingUs = trigs.size() >= 2u ? (trigs[1] - trigs[0]) : 0u;
    std::printf("OBS S-09 guarded trigger interval=%lu us\n", static_cast<unsigned long>(spacingUs));
    check(trigs.size() == 2u && spacingUs >= 61'000u,
          "S-09 repeated menu 07 calls enforce >= 61,000 us ultrasonic guard");

    // 4. S-10, S-11, S-12, S-13 complete software/diagnostic checks + RFC-4180 CSV emission
    Fixture software;
    software.begin();
    software.color.colorError = ColorSensorError::Ok;
    software.color.colorRaw = {100u, 200u, 300u, 400u, true, 8u};
    software.input("06\n", 8u);
    check(software.status(Slot::T06_Tcs34725Rgbc) == Status::Fail,
          "S-13 menu 06 rejects missing 10-reading average even when raw is valid");
    software.color.colorAvg = {120u, 220u, 320u, 420u, true, 9u};
    software.input("06\n", 9u);
    check(software.status(Slot::T06_Tcs34725Rgbc) == Status::Pass &&
          std::strstr(software.diag.record(Slot::T06_Tcs34725Rgbc).actualObservation, "RAW_ONLY") != nullptr &&
          std::strstr(software.diag.record(Slot::T06_Tcs34725Rgbc).actualObservation, "AVG=120/220/320/420") != nullptr,
          "S-13 menu 06 reports RAW_ONLY and per-channel averages");

    software.input("12\n", 10u);
    software.input("12S\n", 11u);
    software.input("13\n", 12u);
    software.input("14\n", 13u);
    software.input("15\n", 14u);
    check(software.status(Slot::T12_AiActualModel) == Status::Blocked &&
          software.status(Slot::T12S_AiSyntheticSoftware) == Status::Pass,
          "S-13 menu 12/12S preserves separate actual and full 9-combo synthetic checks");
    check(software.status(Slot::T13_LoggerCounterIsolated) == Status::Pass,
          "S-13 menu 13 exact CSV payload and counter parity PASS");
    check(software.status(Slot::T14_OfflineQueueIsolated) == Status::Pass &&
          std::strstr(software.diag.record(Slot::T14_OfflineQueueIsolated).actualObservation, "REPLAY_ORDER_TS_OK") != nullptr,
          "S-10 menu 14 executes isolated FIFO replay and verifies order + original timestamps");
    check(software.status(Slot::T15_IntegratedSortingCycle) == Status::Blocked,
          "menu 15 default gates block");

    software.selfCheck = {true, false, false, true, 10000u, 8000u};
    software.input("17\n", 15u);
    check(software.status(Slot::T17_BootBusSelfCheck) == Status::Fail,
          "S-11 menu 17 fails mandatory TCS34725 absence even when optional OLED is absent");
    software.selfCheck = {true, true, false, true, 10000u, 8000u};
    software.input("17\n", 16u);
    check(software.status(Slot::T17_BootBusSelfCheck) == Status::Pass,
          "S-11 menu 17 passes when mandatory TCS34725 ACKs and optional OLED is absent");

    software.input("18\n", 17u);
    check(software.status(Slot::T18_SafeFaultContainment) == Status::Pass, "menu 18 containment check PASS");

    software.input("16\n", 18u);
    auto csvStart = software.tx.find("BEGIN_DIAG_CSV\n");
    auto csvEnd = software.tx.find("END_DIAG_CSV\n", csvStart);
    check(csvStart != std::string::npos && csvEnd != std::string::npos, "S-12 menu 16 emits delimited CSV block");
    if (csvStart != std::string::npos && csvEnd != std::string::npos) {
        std::printf("%s", software.tx.substr(csvStart, csvEnd + std::strlen("END_DIAG_CSV\n") - csvStart).c_str());
    }
    std::printf("FAILURES=%u\n", failures);
    return failures == 0u ? 0 : 1;
}
