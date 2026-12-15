#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>

#include "application/OrangeSorter.hpp"
#include "application/SortingEventLogger.hpp"
#include "application/SortingOutcomePipeline.hpp"
#include "cloud/NetworkTimeService.hpp"
#include "config/BlynkConfig.hpp"
#include "config/SystemConfig.hpp"
#include "hardware/Display.hpp"
#include "models/SortingRecord.hpp"

namespace orange_sorter::cloud {

inline constexpr std::size_t kMaxBlynkTemplateIdLen = 32u;
inline constexpr std::size_t kMaxBlynkTemplateNameLen = 64u;
inline constexpr std::size_t kMaxBlynkAuthTokenLen = 64u;
inline constexpr std::size_t kMaxBlynkHostLen = 64u;
inline constexpr uint16_t kDefaultBlynkPort = 443u;
// Locked blynkkk/Blynk@1.4.0 has BLYNK_MSG_LIMIT=15 (~67 ms) and BLYNK_MAX_SENDBYTES=128.
// Enforcing >= 100 ms spacing and <= 116-byte string payloads prevents blocking spin-waits
// and silent truncation on the ESP32 adapter boundary.
inline constexpr uint32_t kMinBlynkWriteIntervalMs = 100u;
inline constexpr std::size_t kMaxBlynkStringPayloadLen = 116u;
inline constexpr std::size_t kMaxBlynkBatchWrites = 14u;  // V0..V3, V5..V14 (V4 is Cloud -> ESP only)
inline constexpr float kMaxBlynkDiameterMm = 150.0f;      // 15.0 cm upper bound matching docs/08-blynk.md

// Phase 0 public enums preserved for backward compatibility with main.cpp & test_models_compile.
enum class ConnectionState : uint8_t {
    Disconnected = 0,
    WifiConnecting,
    CloudConnecting,
    Connected
};

enum class CloudError : uint8_t {
    Ok = 0,
    NotConfigured,
    Offline,
    PublishFailed,
    QueueFull,
    InvalidConfig,
    TransportUnbound,
    InvalidPayload,
    PendingEventBusy,
    DuplicateEvent,
    RateLimited,
    TimingOverrun,
    DeferredToStage15
};

enum class BlynkConnectionState : uint8_t {
    Uninitialized = 0,
    ConfigInvalid,
    WaitingForWifi,
    Disconnected,
    Connecting,
    Connected,
    AuthFailed,
    BackoffWait
};

enum class BlynkFailureReason : uint8_t {
    None = 0,
    MissingOrInvalidConfig,
    WifiUnavailable,
    ConnectFailed,
    AuthInvalidToken,
    ConnectTimeout,
    ConnectionLost,
    TransportWriteFailed,
    TransportError
};

enum class BlynkTransportStatus : uint8_t {
    Disconnected = 0,
    Connecting,
    Connected,
    InvalidToken,
    ConnectFailed
};

enum class TransportWriteOutcome : uint8_t {
    Pending = 0,
    SubmittedLocally,  // Local worker/library accepted write; cloud delivery still unknown
    RejectedLocal,     // Worker rejected write (backend returned false / disconnected)
    AmbiguousReset     // Session/generation reset while write was in flight
};

enum class BlynkCommandRejectReason : uint8_t {
    None = 0,
    NotConnected,
    StaleCommand,
    InvalidPin,
    InvalidValue,
    DisarmedProduction,
    TimingGateOpen,
    CalibrationNotReady,
    ModelNotReady,
    HardwareFaultActive,
    RehomeNotAuthorized,
    ClearanceNotConfirmed,
    LocalGateBlocked
};

enum class BlynkValueKind : uint8_t {
    Int32 = 0,
    Double,
    String
};

struct BlynkCredentials {
    const char* templateId = nullptr;
    const char* templateName = nullptr;
    const char* authToken = nullptr;
};

struct BlynkServerConfig {
    const char* host = "blynk.cloud";
    uint16_t port = kDefaultBlynkPort;
    bool useTls = true;
};

struct BlynkPolicyConfig {
    uint32_t connectTimeoutMs = config::BlynkRuntimeConfig::kBlynkConnectTimeoutMs;
    uint32_t initialBackoffMs = config::BlynkRuntimeConfig::kWifiReconnectIntervalMs;
    uint32_t maxBackoffMs = 60'000u;
    uint32_t minWriteIntervalMs = kMinBlynkWriteIntervalMs;
    uint8_t maxWritesPerTick = 1u;
    // Option A strict healthy tick budget (<= 4,000 us); never claims 8,000 us fault allowance.
    uint32_t maxTickDurationUs = config::SystemConfig::kHealthyTickUs;
};

struct CloudClientConfig {
    BlynkCredentials credentials{};
    BlynkServerConfig server{};
    BlynkPolicyConfig policy{};
};

// Local safety prerequisites that remote V4 auto-enable MUST NEVER bypass.
// Defaults are strictly fail-closed (production disarmed, timing gate open).
struct LocalSafetyGates {
    bool productionArmed = false;
    bool timingGateClosed = false;
    bool calibrationReady = false;
    bool modelReady = false;
    bool hardwareFaultActive = false;
    bool rehomeAuthorized = false;
    bool gatePathClear = false;
    bool downstreamClear = false;
    bool staleCycleActive = false;
    bool localStopRequested = false;

    bool allowsAutoSorting() const {
        return productionArmed && timingGateClosed && calibrationReady && modelReady &&
               !hardwareFaultActive && !staleCycleActive && !localStopRequested;
    }
};

struct SystemLiveStatus {
    application::SystemState sorterState = application::SystemState::Uninitialized;
    LocalSafetyGates safetyGates{};
};

struct BlynkPinWrite {
    uint8_t vpin = 0u;
    BlynkValueKind kind = BlynkValueKind::Int32;
    int32_t intValue = 0;
    double doubleValue = 0.0;
    char stringValue[kMaxBlynkStringPayloadLen + 1u] = "";
};

struct BlynkWriteBatch {
    BlynkPinWrite items[kMaxBlynkBatchWrites]{};
    uint8_t count = 0u;
};

struct BlynkIncomingCommand {
    uint8_t vpin = 0u;
    int32_t intValue = 0;
    uint32_t sessionId = 0u;
    uint32_t commandSeq = 0u;
    bool retained = false;
};

struct BlynkTransportPort {
    void* context = nullptr;
    bool (*beginConnect)(void*,
                         const BlynkCredentials&,
                         const BlynkServerConfig&,
                         uint32_t attemptId) = nullptr;
    void (*abortConnect)(void*, uint32_t attemptId) = nullptr;
    BlynkTransportStatus (*pollStatus)(void*,
                                       uint32_t expectedAttemptId,
                                       uint32_t& outAttemptId) = nullptr;
    // Standard Blynk.virtualWrite() provides NO cloud ACK; adapter MUST set outDeliveryConfirmed=false.
    bool (*writePin)(void*,
                     uint32_t sessionId,
                     const BlynkPinWrite& write,
                     bool& outDeliveryConfirmed) = nullptr;
    bool (*pollCommand)(void*, uint32_t expectedSessionId, BlynkIncomingCommand& outCmd) = nullptr;
    // Optional Core-1-only mailbox read. It must perform no transport I/O.
    bool (*pollUrgentPause)(void*, uint32_t expectedAttemptId, uint32_t expectedSessionId,
                           BlynkIncomingCommand& outCmd) = nullptr;
    // Optional asynchronous worker submission confirmation (used by NetworkWorkerBridge for N-07).
    // When both are bound, CloudClient awaits worker local disposition before advancing batch
    // cursor or clearing pendingEvent_ so FIFO head is preserved on local worker rejection.
    bool (*writePinAsync)(void*,
                          uint32_t sessionId,
                          uint32_t writeToken,
                          const BlynkPinWrite& write,
                          bool& outDeliveryConfirmed) = nullptr;
    TransportWriteOutcome (*pollWriteOutcome)(void*,
                                              uint32_t sessionId,
                                              uint32_t writeToken) = nullptr;

    bool bound() const { return beginConnect && abortConnect && pollStatus && writePin && pollCommand; }
};

// Pending per-fruit event slot and Stage 15 handover payload (RAM-only single slot in Stage 14).
struct PendingCloudEvent {
    StampedEventRecord stamped{};
    hardware::SortingCountersSnapshot counters{};
    SystemLiveStatus liveStatus{};
};

// Explicit snapshot separating all 6 cloud/connectivity/delivery states (never exposes authToken).
struct BlynkStatusSnapshot {
    BlynkConnectionState blynkState = BlynkConnectionState::Uninitialized;
    BlynkFailureReason lastFailure = BlynkFailureReason::None;
    bool wifiConnected = false;
    InternetReachability internetStatus = InternetReachability::Unknown;
    bool ntpSynchronized = false;
    bool wallClockValid = false;
    bool blynkConnected = false;
    bool deliveryConfirmationSupported = false;

    bool remotePaused = false;
    BlynkCommandRejectReason lastCommandRejectReason = BlynkCommandRejectReason::None;
    uint32_t acceptedCommandCount = 0u;
    uint32_t rejectedCommandCount = 0u;

    uint32_t currentAttemptId = 0u;
    uint32_t activeSessionId = 0u;
    uint32_t currentBackoffMs = 0u;
    uint32_t consecutiveFailures = 0u;
    uint32_t disconnectCount = 0u;
    uint32_t authFailureCount = 0u;
    uint32_t staleCallbackCount = 0u;

    bool hasPendingEvent = false;
    bool statusSyncPending = false;
    uint32_t lastAcceptedCycleId = 0u;
    uint32_t lastSubmittedCycleId = 0u;
    uint32_t submittedWriteCount = 0u;
    uint32_t submittedEventCount = 0u;
    uint32_t confirmedDeliveryCount = 0u;
    uint32_t partialBatchFailureCount = 0u;
    uint32_t pendingBusyRejectCount = 0u;
    uint32_t duplicateEventRejectCount = 0u;

    uint32_t timingOverrunCount = 0u;
    uint32_t lastTickDurationUs = 0u;
    bool lastTickOverrun = false;
};

struct CloudTickResult {
    CloudError error = CloudError::Ok;
    uint32_t elapsedUs = 0u;
    bool stateTransitioned = false;
    uint8_t writesSubmittedThisTick = 0u;
    bool eventCompletedThisTick = false;
    bool commandReceivedThisTick = false;
    bool commandAcceptedThisTick = false;
    bool timingOverrun = false;
};

bool validateCloudClientConfig(const CloudClientConfig& config);
const char* systemStateToBlynkStatusText(application::SystemState state);
const char* sizeCategoryToBlynkText(models::SizeCategory size);
const char* businessGradeToBlynkText(models::BusinessGrade grade);
bool formatBlynkServoStatus(const application::SortingEventRecord& event,
                            char (&outBuf)[kMaxBlynkStringPayloadLen + 1u]);
bool formatBlynkEventLogLine(const StampedEventRecord& stamped,
                             char (&outBuf)[kMaxBlynkStringPayloadLen + 1u]);
CloudError buildEventTelemetryBatch(const StampedEventRecord& stamped,
                                    const hardware::SortingCountersSnapshot& counters,
                                    const SystemLiveStatus& liveStatus,
                                    bool remotePaused,
                                    BlynkWriteBatch& outBatch);
CloudError buildStatusSyncBatch(const hardware::SortingCountersSnapshot& counters,
                                const SystemLiveStatus& liveStatus,
                                bool remotePaused,
                                BlynkWriteBatch& outBatch);

/**
 * @brief Non-blocking, zero-heap Blynk Cloud integration client (Stage 14).
 *
 * Design guarantees:
 * - Strictly separates WiFi connected, Internet reachability, NTP sync, Blynk connected,
 *   local transport submission, and cloud delivery confirmation.
 * - Never calls OrangeSorter::takeOutcome() (preserves Stage 12 single outcome ownership).
 * - Never silently overwrites a pending per-fruit event with latest-state telemetry.
 * - Never fabricates 0 for missing/invalid measurements; distinguishes commanded servo
 *   positions from measured positions and target bins from physical landing confirmation.
 * - Remote V4 auto-enable cannot bypass local readiness, safety, clearance, fault, or disarmed gates.
 * - Stage 15 multi-record offline queue remains deferred (`enqueueOfflineRecord` returns DeferredToStage15).
 */
class CloudClient {
public:
    CloudClient() = default;
    CloudClient(MonotonicClockPort clock, BlynkTransportPort transport);
    CloudClient(const CloudClient&) = delete;
    CloudClient& operator=(const CloudClient&) = delete;

    // Stage 14 explicit configuration & lifecycle API.
    CloudError begin(const CloudClientConfig& config);
    CloudTickResult tick(const NetworkStatusSnapshot& network,
                         const SystemLiveStatus& liveStatus,
                         bool allowNetworkIo = true);
    bool pollUrgentPause();

    // Observe Stage 12 SortingOutcomePipeline (read-only) + Stage 13 NetworkTimeService
    // without competing on OrangeSorter::takeOutcome().
    CloudError observePipeline(const application::SortingOutcomePipeline& pipeline,
                               const NetworkTimeService& netTime,
                               const SystemLiveStatus& liveStatus);

    // Submit one validated, stamped per-fruit event + single-source counters snapshot.
    // Fails with PendingEventBusy if a prior per-fruit event has not finished submitting.
    CloudError submitCycleEvent(const StampedEventRecord& stamped,
                                const hardware::SortingCountersSnapshot& counters,
                                const SystemLiveStatus& liveStatus);

    // Update latest-state telemetry independently of the pending per-fruit event slot.
    CloudError updateLiveStatus(const hardware::SortingCountersSnapshot& counters,
                                const SystemLiveStatus& liveStatus);

    // Explicit Stage 15 handover & operator recovery helpers.
    bool hasPendingEvent() const { return pendingEvent_.has_value(); }
    std::optional<PendingCloudEvent> takePendingEventForStage15Handover();
    // Replay an unsubmitted event buffered by Stage 15's offline queue (still enforces
    // strict duplicate protection against lastSubmittedCycleId and PendingEventBusy).
    CloudError submitHandoverReplayEvent(const PendingCloudEvent& handedEvent);
    void discardPendingEvent();

    // Evaluate effective SorterPermission combining remote V4 pause state with local gates.
    // Never synthesizes rehome/clearance and always returns enabled=false when disarmed.
    application::SorterPermission computeSorterPermission(const LocalSafetyGates& gates) const;
    bool isRemotePaused() const { return remotePaused_; }
    BlynkCommandRejectReason lastCommandRejectReason() const { return status_.lastCommandRejectReason; }

    void requestDisconnect();
    void requestReconnect();
    void resetSession();
    void reset();

    BlynkStatusSnapshot status() const { return status_; }

    // --- Preserved Phase 0 compatibility API ---
    CloudError begin();
    void tick(uint32_t nowMs);
    CloudError publishRecord(
        const models::SortingRecord& record,
        const hardware::SortingCountersSnapshot& counters,
        const char* systemStatusText,
        const char* servoStatusText
    );
    CloudError enqueueOfflineRecord(const models::SortingRecord& record);
    bool isAutoModeEnabled() const;
    ConnectionState connectionState() const;
    bool isOnline() const;
    bool isTimeSynced() const;

private:
    void advanceMonotonicClock(uint32_t nowMs);
    void enterBackoff(BlynkFailureReason reason);
    void recordSubmittedWrite(bool confirmed, bool updateWriteTimestamp = true);
    void clearInFlightAsyncWrite();
    bool pollAsyncWriteCompletion(bool& eventCompleted);
    void processIncomingCommand(const BlynkIncomingCommand& cmd,
                                const LocalSafetyGates& gates,
                                bool& accepted);
    void stepOutboundWrites(const SystemLiveStatus& liveStatus,
                            uint32_t startedUs,
                            uint8_t& writesSubmitted,
                            bool& eventCompleted);

    MonotonicClockPort clock_{};
    BlynkTransportPort transport_{};
    CloudClientConfig config_{};
    char templateIdBuf_[kMaxBlynkTemplateIdLen + 1u] = {};
    char templateNameBuf_[kMaxBlynkTemplateNameLen + 1u] = {};
    char authTokenBuf_[kMaxBlynkAuthTokenLen + 1u] = {};
    char hostBuf_[kMaxBlynkHostLen + 1u] = {};

    BlynkStatusSnapshot status_{};
    bool initialized_ = false;
    bool autoConnectEnabled_ = false;
    bool remotePaused_ = false;
    bool hasAcceptedCycle_ = false;
    bool hasSubmittedCycle_ = false;
    bool hasAcceptedCommandSeq_ = false;
    uint32_t lastAcceptedCommandSeq_ = 0u;
    uint32_t lastObservedSnapshotVersion_ = 0u;

    uint32_t lastSampledMs_ = 0u;
    uint64_t monotonicAccumMs_ = 0u;
    uint32_t nextAttemptId_ = 1u;
    uint32_t nextSessionId_ = 1u;
    uint64_t attemptStartedAccumMs_ = 0u;
    uint64_t backoffStartedAccumMs_ = 0u;
    bool pendingAbort_ = false;
    uint32_t pendingAbortAttemptId_ = 0u;

    bool hasWrittenYet_ = false;
    uint64_t lastWriteAccumMs_ = 0u;

    uint32_t nextWriteToken_ = 1u;
    bool hasInFlightWrite_ = false;
    bool inFlightWriteIsStatusSync_ = false;
    uint32_t inFlightWriteToken_ = 0u;
    uint32_t inFlightWriteSessionId_ = 0u;
    uint64_t inFlightWriteStartedAccumMs_ = 0u;

    std::optional<PendingCloudEvent> pendingEvent_{};
    BlynkWriteBatch eventBatch_{};
    uint8_t eventBatchCursor_ = 0u;

    hardware::SortingCountersSnapshot latestCounters_{};
    SystemLiveStatus latestLiveStatus_{};
    bool hasLatestStatus_ = false;
    bool statusSyncPending_ = false;
    uint8_t statusSyncCursor_ = 0u;
};

}  // namespace orange_sorter::cloud
