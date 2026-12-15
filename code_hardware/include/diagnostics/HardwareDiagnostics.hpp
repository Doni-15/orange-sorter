#pragma once

#include <cstddef>
#include <cstdint>

#include "application/FaultSupervisor.hpp"
#include "application/OrangeSorter.hpp"
#include "hardware/ColorSensor.hpp"
#include "hardware/Display.hpp"
#include "hardware/GateActuator.hpp"
#include "hardware/SizeSensor.hpp"
#include "hardware/SortingActuator.hpp"
#include "models/ColorReading.hpp"
#include "models/FruitMeasurement.hpp"
#include "models/SizeReading.hpp"

namespace orange_sorter::diagnostics {

inline constexpr std::size_t kDiagTestCount = 19u;  // 01..18 + 12S
inline constexpr std::size_t kDiagLineBufferCap = 64u;
inline constexpr std::size_t kDiagTextCap = 96u;
inline constexpr uint32_t kDefaultConfirmationTimeoutMs = 30'000u;
inline constexpr uint32_t kDefaultMotionTimeoutMs = 5'000u;
inline constexpr uint32_t kDefaultNetworkTimeoutMs = 10'000u;

// Mandatory 7 diagnostic verdicts (STD-DIAG-01).
enum class DiagnosticStatus : uint8_t {
    NotRun = 0,
    Running,
    Pass,
    Fail,
    Skipped,
    Blocked,
    Aborted
};

// Mandatory 4 verification domains (STD-DIAG-01).
enum class VerificationDomain : uint8_t {
    SoftwareCheck = 0,
    MeasuredHardwareObservation,
    OperatorConfirmedObservation,
    CloudDashboardConfirmation
};

// Stable index into the 19-entry session result table (01..18 + 12S).
enum class DiagnosticTestSlot : uint8_t {
    T01_S1Gate = 0,
    T02_S2MentahW1,
    T03_S2SetengahMatangW2,
    T04_S2MatangW3,
    T05_S2Standby,
    T06_Tcs34725Rgbc,
    T07_HcSr04Distance,
    T08_OledDisplay,
    T09_WifiConnect,
    T10_NtpSync,
    T11_BlynkCloud,
    T12_AiActualModel,
    T12S_AiSyntheticSoftware,
    T13_LoggerCounterIsolated,
    T14_OfflineQueueIsolated,
    T15_IntegratedSortingCycle,
    T16_DiagnosticSummary,
    T17_BootBusSelfCheck,
    T18_SafeFaultContainment
};

// 9-field machine-readable diagnostic result record (STD-DIAG-01).
struct DiagnosticRecord {
    const char* testId = "";
    const char* component = "";
    const char* expectedBehavior = "";
    char actualObservation[kDiagTextCap] = "";
    VerificationDomain domain = VerificationDomain::SoftwareCheck;
    DiagnosticStatus status = DiagnosticStatus::NotRun;
    char failureReason[kDiagTextCap] = "";
    uint32_t timestampUptimeMs = 0u;
    char versionInfo[64] = "";
};

struct DiagIoPort {
    void* context = nullptr;
    int (*readChar)(void*) = nullptr;          // Returns -1 when no byte available
    void (*writeText)(void*, const char*) = nullptr;
    uint32_t (*nowMs)(void*) = nullptr;        // Fresh monotonic uptime for predispatch deadlines.
    bool (*hasPendingRx)(void*) = nullptr;     // Non-consuming check immediately before motion.

    bool bound() const {
#if defined(ESP_PLATFORM)
        return readChar && writeText && nowMs && hasPendingRx;
#else
        return readChar && writeText;
#endif
    }
};

struct DiagServoSnapshot {
    bool gateReady = false;
    hardware::GateState gateState = hardware::GateState::Detached;
    bool gateMoving = false;
    float gateAngleDeg = 0.0f;
    bool guideReady = false;
    bool guideMoving = false;
    float guideAngleDeg = 0.0f;
};

struct DiagSensorSnapshot {
    hardware::ColorSensorError colorError = hardware::ColorSensorError::NotInitialized;
    models::ColorReading colorRaw{};
    models::ColorReading colorAvg{};
    bool colorPhysicallyCalibrated = false;

    hardware::SizeSensorError sizeError = hardware::SizeSensorError::NotInitialized;
    float rawDistanceMm = 0.0f;
    models::SizeReading calibratedSize{};
    bool sizePhysicallyCalibrated = false;
};

struct DiagOledSnapshot {
    hardware::DisplayError displayError = hardware::DisplayError::NotInitialized;
    bool colorCoexistenceOk = false;
};

struct DiagNetworkSnapshot {
    bool credentialsConfigured = false;
    bool blynkCredentialsConfigured = false;
    bool wifiConnected = false;
    uint32_t ipv4 = 0u;
    bool ntpSynchronized = false;
    bool wallClockValid = false;
    char localIso[24] = "";
    bool blynkConnected = false;
    bool blynkAuthFailed = false;
    bool blynkProbeSubmitted = false;
    uint32_t blynkSubmittedWriteCount = 0u;
    bool blynkStatusSyncPending = false;
    const char* lastErrorText = "";
};

struct DiagReadinessSnapshot {
    bool productionTimingGateClosed = false;
    bool physicalCalibrationVerified = false;
    bool actualRfModelReady = false;
    bool sensorsReady = false;
    bool actuatorsReady = false;
    const char* firmwareVersion = "OrangeSorter-STD-DIAG-01";
    const char* modelVersion = "UNINITIALIZED";
    const char* calibrationOrigin = "PROVISIONAL";
};

struct DiagSelfCheckSnapshot {
    bool i2cBusOk = false;
    bool tcs34725Ack = false;
    bool oledAck = false;
    bool servosDisarmedAtBoot = true;
    uint32_t freeHeapBytes = 0u;
    uint32_t minFreeHeapBytes = 0u;
};

// Hardware/driver binding port used by HardwareDiagnostics.
// In [env:hardware_diagnostics], every callback binds directly to the actual production
// drivers, OrangeSorter FSM, FaultSupervisor, NetworkTimeService, and CloudClient —
// with ZERO raw PWM bypass and ZERO mutation of production counters/logs/dashboard.
struct DiagHardwarePort {
    void* context = nullptr;

    DiagServoSnapshot (*readServos)(void*) = nullptr;
    hardware::ActuatorError (*s1EnsureAndCommand)(void*, bool open) = nullptr;
    hardware::ActuatorError (*s2EnsureAndCommandBin)(void*, models::TargetBin bin) = nullptr;
    void (*tickServos)(void*, uint32_t nowMs) = nullptr;
    void (*applyContainment)(void*, const application::StateContainmentPlan&) = nullptr;

    DiagSensorSnapshot (*runColorCheck)(void*) = nullptr;
    DiagSensorSnapshot (*runSizeCheck)(void*) = nullptr;
    DiagOledSnapshot (*runOledCheck)(void*) = nullptr;

    bool (*startWifiDiag)(void*) = nullptr;
    bool (*startNtpDiag)(void*) = nullptr;
    bool (*startBlynkDiagProbe)(void*) = nullptr;
    void (*stopBlynkDiag)(void*) = nullptr;
    DiagNetworkSnapshot (*pollNetworkDiag)(void*) = nullptr;

    DiagReadinessSnapshot (*readReadiness)(void*) = nullptr;
    DiagSelfCheckSnapshot (*runSelfCheck)(void*) = nullptr;
    bool (*startControlledIntegratedCycle)(void*, char* outReason, std::size_t reasonCap) = nullptr;
    bool (*stepControlledIntegratedCycle)(void*, uint32_t nowMs, bool& outDone, bool& outSuccess,
                                          char* outObs, std::size_t obsCap,
                                          char* outReason, std::size_t reasonCap) = nullptr;
    void (*abortControlledIntegratedCycle)(void*) = nullptr;

    bool bound() const {
        return readServos && s1EnsureAndCommand && s2EnsureAndCommandBin && tickServos &&
               applyContainment && runColorCheck && runSizeCheck && runOledCheck &&
               startWifiDiag && startNtpDiag && startBlynkDiagProbe && stopBlynkDiag &&
               pollNetworkDiag && readReadiness && runSelfCheck &&
               startControlledIntegratedCycle && stepControlledIntegratedCycle &&
               abortControlledIntegratedCycle;
    }
};

struct DiagConfig {
    uint32_t confirmationTimeoutMs = kDefaultConfirmationTimeoutMs;
    uint32_t motionTimeoutMs = kDefaultMotionTimeoutMs;
    uint32_t networkTimeoutMs = kDefaultNetworkTimeoutMs;
};

struct DiagSessionCounts {
    uint8_t notRun = 0u;
    uint8_t running = 0u;
    uint8_t pass = 0u;
    uint8_t fail = 0u;
    uint8_t skipped = 0u;
    uint8_t blocked = 0u;
    uint8_t aborted = 0u;
};

inline constexpr const char* kDiagCsvHeader =
    "Test ID,Component,Expected behavior,Actual observation,Verification domain,"
    "Status,Failure reason,Timestamp/uptime,Version";

const char* diagnosticStatusToString(DiagnosticStatus status);
const char* verificationDomainToString(VerificationDomain domain);
const char* troubleshootingHintForReason(const char* failureReason);

// Shared state-specific diagnostic actuator containment helper (C-01):
// Freezes any actively slewing S1/S2 ramp via holdCommand() without blind close or detach().
// Shared directly between [env:hardware_diagnostics] and native unit tests.
void applyDiagnosticActuatorContainment(hardware::GateActuator& gate,
                                        hardware::SortingActuator& guide,
                                        const application::StateContainmentPlan& plan);

// Pure-C++ zero-heap interactive hardware diagnostics & commissioning engine (STD-DIAG-01).
// Strictly excluded from production ELF [env:esp32doit-devkit-v1].
class HardwareDiagnostics {
public:
    HardwareDiagnostics(DiagIoPort io, DiagHardwarePort hw);
    HardwareDiagnostics(const HardwareDiagnostics&) = delete;
    HardwareDiagnostics& operator=(const HardwareDiagnostics&) = delete;

    bool begin(uint32_t nowMs, const DiagConfig& config = {});
    void tick(uint32_t nowMs);

    // Direct non-blocking line injection helper (also called internally by Serial reader).
    void submitLine(const char* line, uint32_t nowMs);

    void printMenu();
    void emitSummaryAndCsv(uint32_t nowMs);

    const DiagnosticRecord& record(DiagnosticTestSlot slot) const {
        return records_[static_cast<std::size_t>(slot)];
    }
    DiagSessionCounts sessionCounts() const;
    bool isRunningTest() const { return activeState_ != ActiveState::Idle; }
    bool isAutoSortingDisarmed() const { return autoSortingDisarmed_; }
    bool isS1ClosedConfirmed() const { return s1ClosedOperatorConfirmed_; }
    uint32_t invalidCommandCount() const { return invalidCommandCount_; }
    uint32_t duplicateRejectedCount() const { return duplicateRejectedCount_; }
    uint32_t abortCount() const { return abortCount_; }
    application::StateContainmentPlan lastAbortContainment() const { return lastAbortContainment_; }

private:
    enum class ActiveState : uint8_t {
        Idle = 0,
        ConfirmElectrical,
        ConfirmClearPath,
        ConfirmEndpointReady,
        S1Opening,
        S1SettlingOpen,
        S1Closing,
        S2Moving,
        AwaitOperatorVerdict,
        ConfirmIsolatedBlynkDevice,
        PollingWifi,
        PollingNtp,
        PollingBlynk,
        RunningControlledCycle
    };

    void initRecordMetadata();
    bool pollSerial(uint32_t nowMs);
    uint32_t freshNowMs(uint32_t fallbackMs) const;
    bool hasPendingSerialInput() const;
    bool servoPrecheckActive() const;
    bool confirmationExpired(uint32_t nowMs);
    void showServoPrompt(ActiveState phase, const char* question, uint32_t nowMs);
    bool revalidateServoPrecheck(const DiagServoSnapshot& srv, uint32_t nowMs);
    bool revalidateServoVerdict(const DiagServoSnapshot& srv, uint32_t nowMs);
    void invalidateS1ConfirmationIfNeeded(const DiagServoSnapshot& srv);
    bool isS1SafeForS2(const DiagServoSnapshot& srv) const;
    void handleMenuCommand(const char* token, uint32_t nowMs);
    void handleAbort(uint32_t nowMs, const char* reason);
    void handleConfirmationReply(const char* token, uint32_t nowMs);
    void startServoTest(DiagnosticTestSlot slot, uint32_t nowMs);
    void executeAuthorizedServoCommand(uint32_t nowMs);
    void finishTest(DiagnosticTestSlot slot,
                    DiagnosticStatus status,
                    const char* actualObs,
                    const char* failureReason,
                    uint32_t nowMs);
    void runSensorColor(uint32_t nowMs);
    void runSensorSize(uint32_t nowMs);
    void runOled(uint32_t nowMs);
    void runAiActualModel(uint32_t nowMs);
    void runAiSyntheticSoftware(uint32_t nowMs);
    void runLoggerCounterIsolated(uint32_t nowMs);
    void runOfflineQueueIsolated(uint32_t nowMs);
    void runIntegratedSortingCycle(uint32_t nowMs);
    void runBootSelfCheck(uint32_t nowMs);
    void runSafeFaultDiagnostics(uint32_t nowMs);
    void writeCsvEscapedField(const char* text);
    void stampVersion(DiagnosticRecord& rec);

    DiagIoPort io_{};
    DiagHardwarePort hw_{};
    DiagConfig config_{};
    bool initialized_ = false;
    bool autoSortingDisarmed_ = true;
    bool s1ClosedOperatorConfirmed_ = false;
    bool guideWasReady_ = false;

    DiagnosticRecord records_[kDiagTestCount]{};
    ActiveState activeState_ = ActiveState::Idle;
    DiagnosticTestSlot activeSlot_ = DiagnosticTestSlot::T01_S1Gate;
    uint32_t phaseStartedAtMs_ = 0u;

    char lineBuf_[kDiagLineBufferCap]{};
    std::size_t lineLen_ = 0u;
    bool lineOverflow_ = false;
    char pendingLine_[kDiagLineBufferCap]{};
    bool discardSerialBatch_ = false;

    uint32_t sessionId_ = 0u;
    uint32_t promptId_ = 0u;
    char promptCode_[17]{};
    DiagServoSnapshot observedServos_{};

    uint32_t invalidCommandCount_ = 0u;
    uint32_t duplicateRejectedCount_ = 0u;
    uint32_t abortCount_ = 0u;
    application::StateContainmentPlan lastAbortContainment_{};
};

}  // namespace orange_sorter::diagnostics
