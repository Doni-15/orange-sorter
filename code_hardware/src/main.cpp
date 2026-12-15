// Orange Sorter — Complete Integrated Production Firmware (Locked DISARMED)
//
// Composition status:
// - Integrates ALL Stage 1..16 + Milestone B (Core-0 static network worker) +
//   Milestone C (Alt-O1 16-byte incremental OLED refresh) modules cleanly.
// - Boots strictly DISARMED: servo PWM pins held INPUT (zero unintended pulses),
//   ProductionTimingGate=OPEN, PhysicalCalibration=PROVISIONAL, AIModel=ModelNotReady.
// - Diagnostic & manual actuator commands (STD-DIAG-01) are STRICTLY EXCLUDED from this ELF.
// - Use [env:hardware_diagnostics] for interactive Serial commissioning and
//   [env:timing_10a] / [env:timing_14_blynk] for empirical ESP32 timing qualification.

#include <Arduino.h>
#include <Wire.h>
#include <cctype>
#include <cstring>

#if __has_include("config/Secrets.hpp")
#include "config/Secrets.hpp"
#define ORANGE_SORTER_MAIN_HAS_SECRETS 1
#else
#include "config/Secrets.hpp.example"
#define ORANGE_SORTER_MAIN_HAS_SECRETS 0
#endif

#include "application/CooperativeAcquisition.hpp"
#include "application/FaultSupervisor.hpp"
#include "application/FruitPresenceTracker.hpp"
#include "application/OrangeSorter.hpp"
#include "application/ProductionApplication.hpp"
#include "application/SortingOutcomePipeline.hpp"
#include "application/UltrasonicSampler.hpp"
#include "classification/RandomForestClassifier.hpp"
#include "cloud/CloudClient.hpp"
#include "cloud/Esp32NetworkWorker.hpp"
#include "cloud/NetworkTimeService.hpp"
#include "cloud/NetworkWorkerBridge.hpp"
#include "cloud/OfflineRecordQueue.hpp"
#include "config/BlynkConfig.hpp"
#include "config/HardwareConfig.hpp"
#include "config/Pins.hpp"
#include "config/SystemConfig.hpp"
#include "hardware/ColorSensor.hpp"
#include "hardware/Display.hpp"
#include "hardware/Esp32EchoPort.hpp"
#include "hardware/GateActuator.hpp"
#include "hardware/SortingActuator.hpp"
#include "utils/Logger.hpp"

using namespace orange_sorter;
using namespace orange_sorter::application;
using namespace orange_sorter::calibration;
using namespace orange_sorter::classification;
using namespace orange_sorter::cloud;
using namespace orange_sorter::config;
using namespace orange_sorter::hardware;
using namespace orange_sorter::models;

namespace {

constexpr const char* kTag = "PROD";

// Bounded non-blocking HardwareSerial output port for Stage 11/12 SortingOutcomePipeline.
bool serialReady(void*) { return static_cast<bool>(Serial); }
std::size_t serialAvail(void*) {
    const int avail = Serial.availableForWrite();
    return avail > 0 ? static_cast<std::size_t>(avail) : 0u;
}
std::size_t serialWrite(void*, const uint8_t* data, std::size_t len) {
    return Serial.write(data, len);
}

uint32_t espNowMs(void*) { return millis(); }
uint32_t espNowUs(void*) { return micros(); }

// Provisional design profiles (CalibrationOrigin::Provisional -> fail-closed until Stage 5B).
AcquisitionProfile provisionalAcquisitionProfile() {
    constexpr auto atime = HardwareConfig::kTcs34725NominalAtime;
    constexpr auto gainX = HardwareConfig::kTcs34725NominalGainX;
    const ColorReference black{{0, 0, 0, 0, true, 0}, atime, gainX};
    const ColorReference white{{1000, 1000, 1000, 1000, true, 0}, atime, gainX};
    return {
        1u,
        CalibrationOrigin::Provisional,  // Never fabricated as Physical
        black,
        white,
        {HardwareConfig::kHcSr04BaselineDistanceMm,
         HardwareConfig::kHcSr04AngleFromRampNormalDeg,
         SystemConfig::kFruitMinDiameterMm,
         125.0f},
    };
}

PresenceProfile provisionalPresenceProfile() {
    return {
        {1u, CalibrationOrigin::Provisional},
        {HardwareConfig::kHcSr04BaselineDistanceMm,
         HardwareConfig::kHcSr04AngleFromRampNormalDeg,
         SystemConfig::kFruitMinDiameterMm,
         125.0f},
        145.0f,
        185.0f,
    };
}

PresencePolicy provisionalPresencePolicy() {
    return {3u, 3u, 1000u, 300u};
}

SortingPolicy provisionalSortingPolicy() {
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

// Static production objects (zero application heap allocation).
Esp32EchoPort gEchoPort;
ColorSensor gColorSensor;
UltrasonicSampler gUltrasonicSampler(gEchoPort.port());
// Production constructors authorize only CalibrationOrigin::Physical; provisional profiles below
// stay fail-closed until Stage 5B physical calibration replaces them.
FruitPresenceTracker gPresenceTracker(provisionalPresenceProfile(), provisionalPresencePolicy(), 1u,
                                      CalibrationOrigin::Physical);
GateActuator gGateActuator;
SortingActuator gSortingActuator;
Display gDisplay;
RandomForestClassifier gClassifier;  // Fail-closed ModelNotReady until Stage 8B RF export
NetworkWorkerBridge gNetworkBridge;
Esp32NetworkWorker gNetworkWorker;

MonotonicClockPort gClockPort{nullptr, &espNowMs, &espNowUs};
DisplayClockPort gDisplayClockPort{nullptr, &espNowUs};
SerialOutputPort gSerialPort{nullptr, &serialReady, &serialAvail, &serialWrite};

NetworkTimeService gNetTime(gClockPort, gNetworkBridge.wifiPort(), gNetworkBridge.ntpPort());
CloudClient gCloudClient(gClockPort, gNetworkBridge.blynkPort());
OfflineRecordQueue gOfflineQueue;
SortingOutcomePipeline gPipeline(gSerialPort, EventLoggerConfig{EventLogFormat::CsvRow, 32u, true});
FaultSupervisor gFaultSupervisor;

// Forward reference wired cleanly through static pointers.
OrangeSorter* gSorterPtr = nullptr;
ProductionApplication* gAppPtr = nullptr;

AcquisitionControl readAcquisitionControl(void*) {
    if (gSorterPtr == nullptr) {
        return {};
    }
    return {gSorterPtr->measurementHold(), gSorterPtr->measurementStopRequested()};
}

CooperativeAcquisition gAcquisition(gColorSensor, gUltrasonicSampler, &readAcquisitionControl, nullptr,
                                    CalibrationOrigin::Physical);

SorterPermission readProductionPermission(void*) {
    if (gAppPtr == nullptr) {
        return {};
    }
    return gAppPtr->effectiveSorterPermission();
}

OrangeSorter gSorter(ProductionBindingTag{}, ProductionSortingBinding{
    buildSorterSensors(gUltrasonicSampler, gAcquisition),
    gPresenceTracker,
    gGateActuator,
    gSortingActuator,
    gClassifier,
    provisionalAcquisitionProfile(),
    provisionalSortingPolicy(),
    &readProductionPermission,
    nullptr,
    false,  // productionTimingGateClosed = OPEN (fail-closed)
});

ProductionApplication gApp({
    gColorSensor,
    gUltrasonicSampler,
    gAcquisition,
    gPresenceTracker,
    gGateActuator,
    gSortingActuator,
    gDisplay,
    gSorter,
    gPipeline,
    gFaultSupervisor,
    gNetworkBridge,
    gNetTime,
    gCloudClient,
    gOfflineQueue,
    gClockPort,
    gDisplayClockPort,
});

ProductionReadinessGates gReadiness{};
bool gColorBeginOk = false;
bool gEchoBeginOk = false;
bool gLocalStopLatched = false;
bool gLocalClearanceConfirmed = false;
char gOperatorCmdBuf[48]{};
std::size_t gOperatorCmdLen = 0u;

// Refresh dynamic runtime readiness fields without hidden I2C bus probes (never calls
// ColorSensor::isReady() inside loop() so STD-I2C-01 single ownership & Option A stay intact).
void refreshReadinessGates() {
    gReadiness.productionTimingGateClosed = false;   // Locked OPEN pending empirical timing acceptance
    gReadiness.physicalCalibrationVerified = false;  // Locked pending Stage 5B physical bench
    gReadiness.actualModelReady = gClassifier.isReady();
    const auto colorBatchFault = gColorSensor.batchFault();
    gReadiness.lastColorError =
        colorBatchFault.value_or(gColorBeginOk ? ColorSensorError::Ok : ColorSensorError::NotInitialized);
    gReadiness.colorSensorReady =
        gColorBeginOk && gColorSensor.initializedWithoutProbe() && !colorBatchFault.has_value();
    gReadiness.sizeSensorReady = gEchoBeginOk && gUltrasonicSampler.captureReady();
    gReadiness.displayReady = gDisplay.isInitialized();
    gReadiness.presenceDrained = gUltrasonicSampler.idle();
    gReadiness.cleanupFailed =
        gColorSensor.batchCleanupFailed() || gUltrasonicSampler.captureCleanupFailed();
    gReadiness.timingOverrunObserved = (gAcquisition.lastTiming() == TickTiming::Overrun);
    gReadiness.localStopRequested = gLocalStopLatched;
    gReadiness.gatePathClear = gLocalClearanceConfirmed && !gLocalStopLatched;
    gReadiness.downstreamClear = gLocalClearanceConfirmed && !gLocalStopLatched;
    gReadiness.presencePingId = 0u;
    gReadiness.presenceSampleUpdated = false;
    gReadiness.lastSizeError = SizeSensorError::Ok;
    gReadiness.lastAcquisitionError = AcquisitionError::Ok;
}

bool equalsIgnoreCase(const char* a, const char* b) {
    while (*a != '\0' && *b != '\0') {
        if (std::toupper(static_cast<unsigned char>(*a)) !=
            std::toupper(static_cast<unsigned char>(*b))) {
            return false;
        }
        ++a;
        ++b;
    }
    return *a == '\0' && *b == '\0';
}

void printOperatorStatus() {
    const auto st = gApp.status(gReadiness);
    const auto pv = gPresenceTracker.view(millis());
    OS_LOG_INFO(kTag,
                "STATUS mode=%s state=%u fault=%u(%s) timing=%u cal=%u model=%u color=%u size=%u "
                "emptyLive=%u q=%u cnt=%lu/%lu/%lu",
                st.disarmed ? "DISARMED" : "ARMED",
                static_cast<unsigned>(st.sorterState),
                st.faultLatched ? 1u : 0u,
                failureCodeToString(st.activeFailureCode),
                gReadiness.productionTimingGateClosed ? 1u : 0u,
                gReadiness.physicalCalibrationVerified ? 1u : 0u,
                gReadiness.actualModelReady ? 1u : 0u,
                gReadiness.colorSensorReady ? 1u : 0u,
                gReadiness.sizeSensorReady ? 1u : 0u,
                (pv.liveEvidence && pv.state == PresenceState::Empty) ? 1u : 0u,
                static_cast<unsigned>(st.offlineQueueOccupancy),
                static_cast<unsigned long>(st.counters.mentahCount),
                static_cast<unsigned long>(st.counters.setengahMatangCount),
                static_cast<unsigned long>(st.counters.matangCount));
}

void handleOperatorCommand(const char* cmd) {
    if (cmd[0] == '\0') {
        return;
    }
    if (equalsIgnoreCase(cmd, "STATUS")) {
        printOperatorStatus();
        return;
    }
    if (equalsIgnoreCase(cmd, "STOP")) {
        gLocalStopLatched = true;
        gLocalClearanceConfirmed = false;
        gApp.disarm();
        refreshReadinessGates();
        OS_LOG_INFO(kTag, "LOCAL STOP ACCEPTED -> DISARMED");
        return;
    }
    const bool isStart = equalsIgnoreCase(cmd, "START CLEAR");
    const bool isRecover = equalsIgnoreCase(cmd, "RECOVER CLEAR");
    if (isStart || isRecover) {
        if (isRecover && gApp.isDisarmed() && !gSorter.running() && !gAcquisition.active()) {
            if (!gColorBeginOk || !gColorSensor.initializedWithoutProbe() ||
                gColorSensor.batchCleanupFailed()) {
                Wire.setTimeOut(50u);
                gColorBeginOk = (gColorSensor.begin() == ColorSensorError::Ok);
                Wire.setTimeOut(SystemConfig::kTimingFixtureWireTimeoutMs);
            }
            if (!gEchoBeginOk || !gUltrasonicSampler.captureReady() ||
                gUltrasonicSampler.captureCleanupFailed()) {
                gEchoBeginOk = gEchoPort.begin() &&
                               (gUltrasonicSampler.begin() == SizeSensorError::Ok);
            }
        }
        gLocalStopLatched = false;
        gLocalClearanceConfirmed = true;
        (void)gUltrasonicSampler.cancelCapture();
        refreshReadinessGates();
        const bool started = gApp.requestLocalStart(gReadiness, true, isRecover);
        if (!started) {
            gLocalClearanceConfirmed = false;
            refreshReadinessGates();
            OS_LOG_INFO(kTag, "%s REJECTED (fail-closed gates/preconditions unmet)",
                        isRecover ? "RECOVER" : "START");
            printOperatorStatus();
        } else {
            OS_LOG_INFO(kTag, "%s ACCEPTED -> REHOME STARTED",
                        isRecover ? "RECOVER" : "START");
        }
        return;
    }
    OS_LOG_INFO(kTag, "Unknown local command. Valid: STATUS | START CLEAR | RECOVER CLEAR | STOP");
}

// Strictly bounded O(1) Serial command reader (<= 16 bytes/tick, zero heap, zero blocking).
void pollLocalOperatorSerial() {
    for (uint8_t i = 0u; i < 16u && Serial.available() > 0; ++i) {
        const int ch = Serial.read();
        if (ch < 0) {
            break;
        }
        if (ch == '\r' || ch == '\n') {
            if (gOperatorCmdLen > 0u) {
                gOperatorCmdBuf[gOperatorCmdLen] = '\0';
                handleOperatorCommand(gOperatorCmdBuf);
                gOperatorCmdLen = 0u;
            }
            continue;
        }
        if (gOperatorCmdLen + 1u < sizeof(gOperatorCmdBuf)) {
            gOperatorCmdBuf[gOperatorCmdLen++] = static_cast<char>(ch);
        } else {
            // Bounded line overflow resets buffer cleanly without allocation.
            gOperatorCmdLen = 0u;
        }
    }
}

}  // namespace

void setup() {
    // SAFETY FIRST: Keep both servo PWM pins high-impedance inputs on boot (zero pulses).
    pinMode(Pins::kServoGateS1Pwm, INPUT);
    pinMode(Pins::kServoGuideS2Pwm, INPUT);
    pinMode(Pins::kUltrasonicTrig, OUTPUT);
    digitalWrite(Pins::kUltrasonicTrig, LOW);
    pinMode(Pins::kUltrasonicEcho, INPUT);

    Serial.begin(SystemConfig::kSerialBaudRate);
    delay(150);

    gSorterPtr = &gSorter;
    gAppPtr = &gApp;

    // Initialize Core-1 sensors & optional OLED safely without arming actuators.
    // Cold init keeps ESP32 default 50 ms Wire timeout so Adafruit_SSD1306::display()
    // initial 128-byte clear (~11.5 ms @ 100 kHz) succeeds cleanly during DISARMED boot.
    gReadiness.productionTimingGateClosed = false;   // OPEN pending timing_10a + timing_14_blynk
    gReadiness.physicalCalibrationVerified = false;  // Pending Stage 5B physical bench
    gReadiness.actualModelReady = gClassifier.isReady();
    gColorBeginOk = (gColorSensor.begin() == ColorSensorError::Ok);
    gReadiness.colorSensorReady = gColorBeginOk;
    gEchoBeginOk = gEchoPort.begin() &&
                   (gUltrasonicSampler.begin() == SizeSensorError::Ok);
    gReadiness.sizeSensorReady = gEchoBeginOk;
    gReadiness.displayReady = (gDisplay.begin() == DisplayError::Ok);

    // Lock Option-A runtime I2C timeout (provisional 2 ms matching timing_10a) for Core-1 loop().
    // Display::stepIncrementalFlush() scopes 2 ms (addr) / temporary 3 ms (16 B data) via RAII.
    Wire.setTimeOut(SystemConfig::kTimingFixtureWireTimeoutMs);

    // Start single dedicated static Core-0 network worker (Alt-B3 + Alt-B2).
    gReadiness.networkWorkerStarted = gNetworkWorker.start(gNetworkBridge);

    ProductionAppConfig appCfg{};
    if (ORANGE_SORTER_MAIN_HAS_SECRETS != 0 &&
        !isPlaceholderNetworkSecret(orange_sorter::secrets::kWifiSsid, false) &&
        !isPlaceholderNetworkSecret(orange_sorter::secrets::kWifiPassword, true)) {
        appCfg.network.credentials.ssid = orange_sorter::secrets::kWifiSsid;
        appCfg.network.credentials.password = orange_sorter::secrets::kWifiPassword;
        if (!isPlaceholderNetworkSecret(BLYNK_TEMPLATE_ID, false) &&
            !isPlaceholderNetworkSecret(BLYNK_AUTH_TOKEN, false)) {
            appCfg.cloud.credentials.templateId = BLYNK_TEMPLATE_ID;
            appCfg.cloud.credentials.templateName = BLYNK_TEMPLATE_NAME;
            appCfg.cloud.credentials.authToken = BLYNK_AUTH_TOKEN;
        }
    }
    const bool appOk = gApp.begin(appCfg);

    OS_LOG_INFO(kTag, "====================================================");
    OS_LOG_INFO(kTag, "%s — Integrated Production Composition (%s)",
                SystemConfig::kFirmwareName, SystemConfig::kHardwareRevision);
    OS_LOG_INFO(kTag, "COMPOSITION=COMPLETE_STAGES_1_TO_16 | MODE=DISARMED");
    OS_LOG_INFO(kTag, "GATES: timing=OPEN cal=PROVISIONAL model=%s secrets=%s",
                gClassifier.isReady() ? "READY" : "ModelNotReady",
                ORANGE_SORTER_MAIN_HAS_SECRETS ? "LOCAL_PRESENT" : "PLACEHOLDER_DISABLED");
    OS_LOG_INFO(kTag, "HW: color=%s size=%s oled=%s net_worker_c0=%s app=%s",
                gReadiness.colorSensorReady ? "OK" : "UNAVAILABLE",
                gReadiness.sizeSensorReady ? "OK" : "UNAVAILABLE",
                gReadiness.displayReady ? "OK" : "DEFERRED/NA",
                gReadiness.networkWorkerStarted ? "STARTED" : "FAILED",
                appOk ? "OK" : "FAILED");
    OS_LOG_INFO(kTag, "GPIO: SDA=%u SCL=%u TRIG=%u ECHO=%u S1=%u(INPUT) S2=%u(INPUT)",
                Pins::kI2cSda, Pins::kI2cScl, Pins::kUltrasonicTrig, Pins::kUltrasonicEcho,
                Pins::kServoGateS1Pwm, Pins::kServoGuideS2Pwm);
    OS_LOG_INFO(kTag, "Blynk: V%u..V%u | Diagnostics CLI: EXCLUDED from production ELF",
                BlynkPins::kRed, BlynkPins::kSystemReadyIndicator);
    OS_LOG_INFO(kTag, "====================================================");

    if (gReadiness.displayReady) {
        (void)gDisplay.stageStatusFrame("DISARMED", "TIMING/CAL/RF GATE", false);
    }
}

void loop() {
    pollLocalOperatorSerial();
    refreshReadinessGates();
    (void)gApp.tick(gReadiness);
    if (gApp.isDisarmed()) {
        gLocalClearanceConfirmed = false;
        // Gentle yield only while DISARMED & idle (never used during active sorting).
        delay(2);
    }
}
