// Dedicated Interactive Hardware Diagnostics & Commissioning Firmware (STD-DIAG-01)
// Environment: [env:hardware_diagnostics] (strictly excluded from production ELF).
// Reuses actual production drivers, safety contracts, and Core-0 network worker —
// zero raw PWM bypass, zero automatic actuator movement at startup.

#include <Arduino.h>
#include <Wire.h>
#include <cstdio>
#include <cstring>

#if __has_include("config/Secrets.hpp")
#include "config/Secrets.hpp"
#define ORANGE_SORTER_DIAG_HAS_SECRETS 1
#else
#include "config/Secrets.hpp.example"
#define ORANGE_SORTER_DIAG_HAS_SECRETS 0
#endif

#include "application/CooperativeAcquisition.hpp"
#include "application/FaultSupervisor.hpp"
#include "application/FruitPresenceTracker.hpp"
#include "application/OrangeSorter.hpp"
#include "application/UltrasonicSampler.hpp"
#include "classification/RandomForestClassifier.hpp"
#include "cloud/CloudClient.hpp"
#include "cloud/Esp32NetworkWorker.hpp"
#include "cloud/NetworkTimeService.hpp"
#include "cloud/NetworkWorkerBridge.hpp"
#include "config/BlynkConfig.hpp"
#include "config/HardwareConfig.hpp"
#include "config/Pins.hpp"
#include "config/SystemConfig.hpp"
#include "diagnostics/HardwareDiagnostics.hpp"
#include "diagnostics/TimingHistogram.hpp"
#include "hardware/ColorSensor.hpp"
#include "hardware/Display.hpp"
#include "hardware/Esp32EchoPort.hpp"
#include "hardware/GateActuator.hpp"
#include "hardware/SizeSensor.hpp"
#include "hardware/SortingActuator.hpp"

using namespace orange_sorter;
using namespace orange_sorter::application;
using namespace orange_sorter::classification;
using namespace orange_sorter::cloud;
using namespace orange_sorter::config;
using namespace orange_sorter::diagnostics;
using namespace orange_sorter::hardware;
using namespace orange_sorter::models;

namespace {

// Actual production drivers & FSM reused without duplication.
Esp32EchoPort gEchoPort;
ColorSensor gColorSensor;
SizeSensor gSizeSensor;
UltrasonicSampler gUltrasonicSampler(gEchoPort.port());
FruitPresenceTracker gPresenceTracker(
    PresenceProfile{{1u, CalibrationOrigin::Provisional},
                    {HardwareConfig::kHcSr04BaselineDistanceMm,
                     HardwareConfig::kHcSr04AngleFromRampNormalDeg,
                     SystemConfig::kFruitMinDiameterMm, 125.0f},
                    145.0f, 185.0f},
    PresencePolicy{3u, 3u, 1000u, 300u},
    1u,
    CalibrationOrigin::Physical);
Display gDisplay;
GateActuator gGate;
SortingActuator gGuide;
RandomForestClassifier gRfClassifier;
FaultSupervisor gFaultSupervisor;

OrangeSorter* gControlledSorterPtr = nullptr;
bool gControlledCycleAuthorized = false;

AcquisitionControl diagAcqControl(void*) {
    if (gControlledSorterPtr == nullptr) {
        return {};
    }
    return {gControlledSorterPtr->measurementHold(),
            gControlledSorterPtr->measurementStopRequested()};
}
CooperativeAcquisition gAcquisition(gColorSensor, gUltrasonicSampler, &diagAcqControl, nullptr,
                                    CalibrationOrigin::Physical);

SorterPermission diagControlledPermission(void*) {
    if (!gControlledCycleAuthorized) {
        return {};
    }
    return SorterPermission{true, false, false, true, true, true};
}

AcquisitionProfile diagProvisionalProfile() {
    constexpr auto atime = HardwareConfig::kTcs34725NominalAtime;
    constexpr auto gainX = HardwareConfig::kTcs34725NominalGainX;
    const calibration::ColorReference black{{0, 0, 0, 0, true, 0}, atime, gainX};
    const calibration::ColorReference white{{1000, 1000, 1000, 1000, true, 0}, atime, gainX};
    return {1u, CalibrationOrigin::Provisional, black, white,
            {HardwareConfig::kHcSr04BaselineDistanceMm,
             HardwareConfig::kHcSr04AngleFromRampNormalDeg,
             SystemConfig::kFruitMinDiameterMm, 125.0f}};
}

SortingPolicy diagSortingPolicy() {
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

OrangeSorter gControlledSorter(ProductionBindingTag{}, ProductionSortingBinding{
    buildSorterSensors(gUltrasonicSampler, gAcquisition),
    gPresenceTracker,
    gGate,
    gGuide,
    gRfClassifier,
    diagProvisionalProfile(),
    diagSortingPolicy(),
    &diagControlledPermission,
    nullptr,
    false,  // productionTimingGateClosed = OPEN
});

// Actual Core-0 static network worker & lock-free bridge.
NetworkWorkerBridge gNetBridge;
Esp32NetworkWorker gNetWorker;

uint32_t espNowMs(void*) { return millis(); }
uint32_t espNowUs(void*) { return micros(); }
MonotonicClockPort gClockPort{nullptr, &espNowMs, &espNowUs};

NetworkTimeService gNetTime(gClockPort, gNetBridge.wifiPort(), gNetBridge.ntpPort());
CloudClient gCloud(gClockPort, gNetBridge.blynkPort());

bool gNetConfigured = false;
bool gBlynkCredsValid = false;
bool gCloudSessionInitialized = false;
bool gBlynkProbeActive = false;
uint32_t gBlynkBaselineClientWrites = 0u;
uint32_t gBlynkBaselineWorkerWrites = 0u;
bool gSizeInitialized = false;
bool gServosDisarmedAtBoot = false;
bool gControlledCycleActive = false;

int diagReadChar(void*) {
    return (Serial.available() > 0) ? Serial.read() : -1;
}

bool diagHasPendingRx(void*) {
    return Serial.available() > 0;
}

void diagWriteText(void*, const char* text) {
    if (text != nullptr) {
        Serial.print(text);
    }
}

DiagServoSnapshot hwReadServos(void*) {
    DiagServoSnapshot s{};
    s.gateReady = gGate.isReady();
    s.gateState = gGate.state();
    s.gateMoving = gGate.isMoving();
    s.gateAngleDeg = gGate.currentAngleDeg();
    s.guideReady = gGuide.isReady();
    s.guideMoving = gGuide.isMoving();
    s.guideAngleDeg = gGuide.currentAngleDeg();
    return s;
}

ActuatorError hwS1Command(void*, bool open) {
    if (!gGate.isReady()) {
        const auto initErr = gGate.begin();
        if (initErr != ActuatorError::Ok) {
            return initErr;
        }
    }
    return open ? gGate.commandOpen() : gGate.commandClose();
}

ActuatorError hwS2Command(void*, TargetBin bin) {
    if (!gGuide.isReady()) {
        const auto initErr = gGuide.begin();
        if (initErr != ActuatorError::Ok) {
            return initErr;
        }
    }
    if (bin == TargetBin::W2_SetengahMatang) {
        return gGuide.commandStandby();
    }
    return gGuide.commandBin(bin);
}

void hwTickServos(void*, uint32_t nowMs) {
    if (gGate.isReady()) {
        gGate.tick(nowMs);
    }
    if (gGuide.isReady()) {
        gGuide.tick(nowMs);
    }
}

void hwApplyContainment(void*, const StateContainmentPlan& plan) {
    // Shared state-specific containment helper (C-01): freezes active S1/S2 ramps via holdCommand()
    // without unconditional detach or blind close.
    applyDiagnosticActuatorContainment(gGate, gGuide, plan);
    if (plan.gateS1Action == ActuatorContainmentAction::ReportRouteLost_ManualInspect) {
        Serial.println("[CONTAINMENT] Route lost: inspect S1/S2 hardware manually before retry.");
    } else {
        Serial.println("[CONTAINMENT] Active ramps frozen via holdCommand (no blind close / no universal detach).");
    }
}

DiagSensorSnapshot hwRunColor(void*) {
    DiagSensorSnapshot out{};
    out.colorPhysicallyCalibrated = false;  // Honest until Stage 5B physical calibration
    if (!gColorSensor.initializedWithoutProbe()) {
        out.colorError = gColorSensor.begin();
        if (out.colorError != ColorSensorError::Ok) {
            return out;
        }
    }
    // S-06: Wait boundedly for initial/pending AVALID without restarting AEN on retest.
    // Bus errors clear initializedWithoutProbe() inside ColorSensor; pending AVALID preserves it.
    out.colorError = gColorSensor.waitReadyAndReadRaw(out.colorRaw);
    if (out.colorError == ColorSensorError::Ok) {
        const auto avgErr = gColorSensor.readAveraged(SystemConfig::kColorSampleCount, out.colorAvg);
        if (avgErr != ColorSensorError::Ok) {
            out.colorError = avgErr;
        }
    }
    return out;
}

DiagSensorSnapshot hwRunSize(void*) {
    DiagSensorSnapshot out{};
    out.sizePhysicallyCalibrated = false;  // Honest until Stage 5B physical calibration
    if (!gSizeInitialized) {
        out.sizeError = gSizeSensor.begin();
        gSizeInitialized = (out.sizeError == SizeSensorError::Ok);
        if (!gSizeInitialized) {
            return out;
        }
    }
    // S-09: Enforce >= 61,000 us ultrasonic reverberation guard across repeated Menu 07 calls.
    out.sizeError = gSizeSensor.readDistanceMmGuarded(out.rawDistanceMm);
    return out;
}

DiagOledSnapshot hwRunOled(void*) {
    DiagOledSnapshot out{};
    // Query gDisplay.isInitialized() directly (no stale shadow boolean) so retests after bus errors recover (I-06).
    if (!gDisplay.isInitialized()) {
        out.displayError = gDisplay.begin();
        if (out.displayError != DisplayError::Ok) {
            return out;
        }
    }
    out.displayError = gDisplay.showStatus("STD-DIAG-01", "OLED + I2C CHECK", false);
    if (out.displayError == DisplayError::Ok) {
        ColorReading probe{};
        if (!gColorSensor.initializedWithoutProbe()) {
            (void)gColorSensor.begin();
        }
        // S-06 + I-06: Honest coexistence check waiting for valid initial TCS34725 exposure
        // without restarting AEN on a healthy already-initialized sensor.
        out.colorCoexistenceOk =
            gColorSensor.initializedWithoutProbe() &&
            (gColorSensor.waitReadyAndReadRaw(probe) == ColorSensorError::Ok);
    }
    return out;
}

bool hwStartWifi(void*) {
    if (!gNetConfigured) {
        return false;
    }
    gNetTime.requestReconnect();
    return true;
}

bool hwStartNtp(void*) {
    return gNetConfigured && gNetTime.isWifiConnected();
}

bool hwStartBlynkProbe(void*) {
    // C-02 / STD-DIAG-01: Cloud session is NEVER initialized until operator explicitly authorizes
    // an isolated test device in Menu 11!
    if (!gBlynkCredsValid || !gNetTime.isWifiConnected()) {
        return false;
    }
    if (!gCloudSessionInitialized) {
        CloudClientConfig cCfg{};
        cCfg.credentials.templateId = BLYNK_TEMPLATE_ID;
        cCfg.credentials.templateName = BLYNK_TEMPLATE_NAME;
        cCfg.credentials.authToken = BLYNK_AUTH_TOKEN;
        if (gCloud.begin(cCfg) != CloudError::Ok) {
            return false;
        }
        gCloudSessionInitialized = true;
    } else {
        gCloud.requestReconnect();
    }
    gBlynkBaselineClientWrites = gCloud.status().submittedWriteCount;
    gBlynkBaselineWorkerWrites = gNetBridge.diagnostics().workerWritesSubmitted;
    gBlynkProbeActive = true;
    SystemLiveStatus live{SystemState::Hold, {}};
    (void)gCloud.updateLiveStatus({}, live);
    return true;
}

void hwStopBlynkDiag(void*) {
    gBlynkProbeActive = false;
    if (gCloudSessionInitialized) {
        gCloud.requestDisconnect();
    }
}

DiagNetworkSnapshot hwPollNet(void*) {
    const uint32_t nowMs = millis();
    gNetBridge.drainWorkerStatus(nowMs);
    if (gNetConfigured) {
        (void)gNetTime.tick(true);
    }
    // Strictly guard CloudClient::tick() behind Menu 11 isolated-device authorization (C-02)!
    if (gCloudSessionInitialized && gBlynkProbeActive) {
        SystemLiveStatus live{SystemState::Hold, {}};
        (void)gCloud.tick(gNetTime.status(), live, true);
    }
    const auto ns = gNetTime.status();
    const auto cs = gCloud.status();
    const auto bd = gNetBridge.diagnostics();
    DiagNetworkSnapshot out{};
    out.credentialsConfigured = gNetConfigured;
    out.blynkCredentialsConfigured = gBlynkCredsValid;
    out.wifiConnected = ns.wifiConnected;
    out.ipv4 = ns.ipv4;
    out.ntpSynchronized = ns.ntpSynchronized;
    out.wallClockValid = ns.wallClockValid;
    if (ns.wallClockValid) {
        ResolvedTimestamp ts{};
        if (gNetTime.resolveEventTimestamp(nowMs, ts) == NetworkError::Ok) {
            std::strncpy(out.localIso, ts.localIso, sizeof(out.localIso) - 1u);
        }
    }
    out.blynkConnected = gBlynkProbeActive && cs.blynkConnected;
    out.blynkAuthFailed = gBlynkProbeActive && (cs.blynkState == BlynkConnectionState::AuthFailed);
    out.blynkSubmittedWriteCount = cs.submittedWriteCount;
    out.blynkStatusSyncPending = cs.statusSyncPending;
    out.blynkProbeSubmitted = gBlynkProbeActive && cs.blynkConnected && !cs.statusSyncPending &&
                              (cs.submittedWriteCount > gBlynkBaselineClientWrites) &&
                              (bd.workerWritesSubmitted > gBlynkBaselineWorkerWrites);
    return out;
}

DiagReadinessSnapshot hwReadReadiness(void*) {
    DiagReadinessSnapshot r{};
    r.productionTimingGateClosed = false;   // OPEN until timing_10a + timing_14_blynk accepted
    r.physicalCalibrationVerified = false;  // Pending Stage 5B
    r.actualRfModelReady = gRfClassifier.isReady();
    r.sensorsReady = gColorSensor.initializedWithoutProbe() && gSizeInitialized;
    r.actuatorsReady = gGate.isReady() && gGuide.isReady();
    r.firmwareVersion = "OrangeSorter-STD-DIAG-01";
    r.modelVersion = gRfClassifier.modelVersion();
    r.calibrationOrigin = "PROVISIONAL";
    return r;
}

DiagSelfCheckSnapshot hwRunSelfCheck(void*) {
    DiagSelfCheckSnapshot sc{};
    sc.i2cBusOk = Wire.begin(Pins::kI2cSda, Pins::kI2cScl, HardwareConfig::kI2cClockHz);
    if (sc.i2cBusOk) {
        Wire.beginTransmission(HardwareConfig::kTcs34725I2cAddress);
        sc.tcs34725Ack = (Wire.endTransmission() == 0);
        Wire.beginTransmission(HardwareConfig::kOledI2cAddress);
        sc.oledAck = (Wire.endTransmission() == 0);
    }
    // Latched once at boot before any menu command so retests after 01..05 remain accurate (I-07).
    sc.servosDisarmedAtBoot = gServosDisarmedAtBoot;
    sc.freeHeapBytes = ESP.getFreeHeap();
    sc.minFreeHeapBytes = ESP.getMinFreeHeap();
    return sc;
}

bool hwStartControlledCycle(void*, char* outReason, std::size_t reasonCap) {
    // Invokes actual OrangeSorter FSM (enforces Physical calibration + closed timing gate
    // + ready RF model + drained echo capture fail-closed inside OrangeSorter::begin()).
    if (!gUltrasonicSampler.captureReady()) {
        (void)(gEchoPort.begin() && (gUltrasonicSampler.begin() == SizeSensorError::Ok));
    }
    gControlledCycleAuthorized = true;
    if (!gControlledSorter.begin()) {
        gControlledCycleAuthorized = false;
        std::strncpy(outReason, "ReadinessGatesUnmet", reasonCap - 1u);
        outReason[reasonCap - 1u] = '\0';
        gControlledCycleActive = false;
        return false;
    }
    gControlledCycleActive = true;
    return true;
}

bool hwStepControlledCycle(void*, uint32_t nowMs, bool& outDone, bool& outSuccess,
                           char* outObs, std::size_t obsCap, char* outReason, std::size_t reasonCap) {
    outDone = false;
    outSuccess = false;
    if (!gControlledCycleActive) {
        outDone = true;
        std::strncpy(outObs, "FSM_NOT_ACTIVE", obsCap - 1u);
        outObs[obsCap - 1u] = '\0';
        std::strncpy(outReason, "CycleNotStarted", reasonCap - 1u);
        outReason[reasonCap - 1u] = '\0';
        return true;
    }
    gControlledSorter.tick(nowMs);
    const auto outcome = gControlledSorter.takeOutcome();
    if (outcome.has_value()) {
        gControlledCycleActive = false;
        gControlledCycleAuthorized = false;
        gSizeSensor.noteExternalPingCompleted();
        outDone = true;
        outSuccess = (outcome->disposition == CycleDisposition::Success);
        std::snprintf(outObs, obsCap, "FSM_CYCLE_%lu_DISP=%u",
                      static_cast<unsigned long>(outcome->cycleId),
                      static_cast<unsigned>(outcome->disposition));
        outReason[0] = '\0';
        if (!outSuccess) {
            std::strncpy(outReason, "ControlledCycleFailed", reasonCap - 1u);
            outReason[reasonCap - 1u] = '\0';
        }
    }
    return true;
}

void hwAbortControlledCycle(void*) {
    gControlledCycleActive = false;
    gControlledCycleAuthorized = false;
    gAcquisition.abandon();
    gSizeSensor.noteExternalPingCompleted();
}

HardwareDiagnostics gDiag(
    DiagIoPort{nullptr, &diagReadChar, &diagWriteText, &espNowMs, &diagHasPendingRx},
    DiagHardwarePort{
        nullptr,
        &hwReadServos,
        &hwS1Command,
        &hwS2Command,
        &hwTickServos,
        &hwApplyContainment,
        &hwRunColor,
        &hwRunSize,
        &hwRunOled,
        &hwStartWifi,
        &hwStartNtp,
        &hwStartBlynkProbe,
        &hwStopBlynkDiag,
        &hwPollNet,
        &hwReadReadiness,
        &hwRunSelfCheck,
        &hwStartControlledCycle,
        &hwStepControlledCycle,
        &hwAbortControlledCycle,
    }
);

}  // namespace

void setup() {
    // SAFETY: Zero automatic actuator motion at startup; PWM pins held INPUT.
    pinMode(Pins::kServoGateS1Pwm, INPUT);
    pinMode(Pins::kServoGuideS2Pwm, INPUT);
    pinMode(Pins::kUltrasonicTrig, OUTPUT);
    digitalWrite(Pins::kUltrasonicTrig, LOW);
    pinMode(Pins::kUltrasonicEcho, INPUT);

    // Latch boot-time disarmed state ONCE before any diagnostic test runs (I-07).
    gServosDisarmedAtBoot = (!gGate.isReady() && !gGuide.isReady());
    gControlledSorterPtr = &gControlledSorter;

    Serial.begin(SystemConfig::kSerialBaudRate);
    delay(150);

    (void)gNetWorker.start(gNetBridge);

    if (ORANGE_SORTER_DIAG_HAS_SECRETS != 0 &&
        !isPlaceholderNetworkSecret(orange_sorter::secrets::kWifiSsid, false) &&
        !isPlaceholderNetworkSecret(orange_sorter::secrets::kWifiPassword, true)) {
        NetworkTimeConfig nCfg{};
        nCfg.credentials.ssid = orange_sorter::secrets::kWifiSsid;
        nCfg.credentials.password = orange_sorter::secrets::kWifiPassword;
        gNetConfigured = (gNetTime.begin(nCfg) == NetworkError::Ok);

        // Validate Blynk credentials read-only WITHOUT initializing gCloud (C-02):
        // diagnostic cloud session starts ONLY after operator confirms isolated test device in Menu 11!
        if (!isPlaceholderNetworkSecret(BLYNK_TEMPLATE_ID, false) &&
            !isPlaceholderNetworkSecret(BLYNK_AUTH_TOKEN, false)) {
            CloudClientConfig cCfg{};
            cCfg.credentials.templateId = BLYNK_TEMPLATE_ID;
            cCfg.credentials.templateName = BLYNK_TEMPLATE_NAME;
            cCfg.credentials.authToken = BLYNK_AUTH_TOKEN;
            gBlynkCredsValid = validateCloudClientConfig(cCfg);
        }
    }

    (void)gDiag.begin(millis());
}

void loop() {
    gDiag.tick(millis());
    delay(2);
}
