#pragma once

#include <atomic>
#include <cstddef>
#include <cstdint>

#include "cloud/CloudClient.hpp"
#include "cloud/NetworkTimeService.hpp"
#include "cloud/SpscRingBuffer.hpp"

namespace orange_sorter::cloud {

inline constexpr std::size_t kControlQueueCapacity = 8u;
inline constexpr std::size_t kTelemetryQueueCapacity = 16u;
inline constexpr std::size_t kStatusQueueCapacity = 8u;
inline constexpr std::size_t kRemoteCmdQueueCapacity = 8u;

enum class WorkerControlKind : uint8_t {
    None = 0,
    WifiBegin,
    WifiAbort,
    NtpStart,
    NtpStop,
    BlynkConnect,
    BlynkAbort,
    ResetSession
};

struct WorkerControlCmd {
    WorkerControlKind kind = WorkerControlKind::None;
    uint32_t generation = 0u;
    uint32_t id = 0u;  // attemptId or requestId
    uint8_t wifiChannel = 0u;
    uint16_t blynkPort = kDefaultBlynkPort;
    bool blynkUseTls = true;
    int32_t tzUtcOffsetSec = config::BlynkRuntimeConfig::kNtpGmtOffsetSec;
    int32_t tzDaylightOffsetSec = config::BlynkRuntimeConfig::kNtpDaylightOffsetSec;
    char textA[kMaxWifiPasswordLen + 1u] = {};     // ssid / ntpPrimary / blynkAuthToken
    char textB[kMaxWifiPasswordLen + 1u] = {};     // password / ntpBackup / blynkHost
    char textC[kMaxBlynkTemplateIdLen + 1u] = {};  // blynkTemplateId
};

struct WorkerTelemetryCmd {
    uint32_t generation = 0u;
    uint32_t blynkAttemptId = 0u;
    uint32_t sessionId = 0u;
    uint32_t writeToken = 0u;
    BlynkPinWrite pinWrite{};
};

struct WorkerWriteResult {
    uint32_t generation = 0u;
    uint32_t blynkAttemptId = 0u;
    uint32_t sessionId = 0u;
    uint32_t writeToken = 0u;
    TransportWriteOutcome outcome = TransportWriteOutcome::Pending;
};

struct WorkerStatusSnapshot {
    uint32_t generation = 0u;
    uint32_t wifiAttemptId = 0u;
    WifiTransportStatus wifiStatus = WifiTransportStatus::Disconnected;
    uint32_t ipv4 = 0u;

    uint32_t ntpRequestId = 0u;
    bool ntpHasEpoch = false;
    int64_t ntpEpochUtcSec = 0;
    uint32_t ntpSyncSeq = 0u;
    uint32_t ntpCapturedAtMs = 0u;
    uint16_t ntpEpochFractionMs = 0u;

    uint32_t blynkAttemptId = 0u;
    BlynkTransportStatus blynkStatus = BlynkTransportStatus::Disconnected;

    uint32_t heartbeat = 0u;
    uint32_t workerNowMs = 0u;
    uint32_t lastOpDurationUs = 0u;
    uint32_t maxOpDurationUs = 0u;
    uint32_t freeHeapBytes = 0u;
    uint32_t minFreeHeapBytes = 0u;
    uint32_t stackHighWaterBytes = 0u;
};

struct WorkerRemoteCmdPacket {
    uint32_t generation = 0u;
    uint32_t blynkAttemptId = 0u;
    BlynkIncomingCommand command{};
};

struct WorkerBackendPort {
    void* context = nullptr;
    bool (*wifiBegin)(void*, const char* ssid, const char* pass, uint8_t channel) = nullptr;
    void (*wifiAbort)(void*) = nullptr;
    WifiTransportStatus (*wifiPoll)(void*, uint32_t& outIpv4) = nullptr;

    bool (*ntpStart)(void*, const char* primary, const char* backup,
                     int32_t utcOffsetSec, int32_t daylightOffsetSec) = nullptr;
    void (*ntpStop)(void*) = nullptr;
    bool (*ntpPollEpoch)(void*, int64_t& outEpochUtcSec, uint32_t& outSyncSeq) = nullptr;

    bool (*blynkConnect)(void*, const char* templateId, const char* authToken,
                         const char* host, uint16_t port, bool useTls) = nullptr;
    void (*blynkAbort)(void*) = nullptr;
    BlynkTransportStatus (*blynkPoll)(void*) = nullptr;
    bool (*blynkWritePin)(void*, const BlynkPinWrite& write) = nullptr;

    void (*sampleMetrics)(void*,
                          uint32_t& outFreeHeap,
                          uint32_t& outMinFreeHeap,
                          uint32_t& outStackHwmBytes) = nullptr;
    bool (*ntpPollCapturedEpoch)(void*, NtpEpochSample&, uint32_t& outSyncSeq) = nullptr;

    bool bound() const {
        return wifiBegin && wifiAbort && wifiPoll &&
               ntpStart && ntpStop && (ntpPollEpoch || ntpPollCapturedEpoch) &&
               blynkConnect && blynkAbort && blynkPoll && blynkWritePin;
    }
};

struct BridgeDiagnostics {
    uint32_t generation = 1u;
    uint32_t controlDropFullCount = 0u;
    uint32_t telemetryDropFullCount = 0u;
    uint32_t remoteCmdDropFullCount = 0u;
    uint32_t staleStatusDiscardCount = 0u;
    uint32_t staleWriteDiscardCount = 0u;
    uint32_t staleRemoteCmdDiscardCount = 0u;
    uint32_t workerWritesSubmitted = 0u;
    uint32_t workerWritesFailed = 0u;
    uint32_t workerHeartbeat = 0u;
    uint32_t lastHeartbeatObservedMs = 0u;
    uint32_t lastWorkerOpUs = 0u;
    uint32_t maxWorkerOpUs = 0u;
    uint32_t freeHeapBytes = 0u;
    uint32_t minFreeHeapBytes = 0u;
    uint32_t stackHighWaterBytes = 0u;
};

// Bounded, lock-free, zero-heap cross-core bridge connecting Core-1 NetworkTimeService & CloudClient
// to the single dedicated Core-0 static network worker (Alt-B3 + Alt-B2).
// Core-1 port calls are strictly O(1) non-blocking without mutexes or dynamic allocation.
class NetworkWorkerBridge {
public:
    NetworkWorkerBridge() = default;
    NetworkWorkerBridge(const NetworkWorkerBridge&) = delete;
    NetworkWorkerBridge& operator=(const NetworkWorkerBridge&) = delete;

    // Core-1 non-blocking transport ports (< 50 us, zero mutex, zero heap).
    WifiTransportPort wifiPort();
    NtpTransportPort ntpPort();
    BlynkTransportPort blynkPort();

    // Core-1 lifecycle & monitoring helpers.
    void drainWorkerStatus(uint32_t core1NowMs);
    bool requestWorkerReset();
    void resetQuiescent();
    bool isWorkerStalled(uint32_t core1NowMs, uint32_t stallTimeoutMs) const;
    uint32_t currentGeneration() const { return generation_.load(std::memory_order_acquire); }
    BridgeDiagnostics diagnostics() const;

    // Core-0 worker loop step (executes ONLY on Core-0 task or native worker thread).
    void stepWorker(WorkerBackendPort& backend, uint32_t workerNowMs, uint32_t opDurationUs = 0u);

    // Core-0 callback ingress (called from Core-0 BLYNK_WRITE(V4) context only).
    bool pushIncomingRemoteCommand(const BlynkIncomingCommand& cmd);

    // Core-0 helper to query current active Blynk session attempt id safely.
    uint32_t workerActiveBlynkAttemptId() const { return workerBlynkAttemptId_; }

private:
    static void copyBounded(char* dst, std::size_t dstSize, const char* src);
    void drainStatusQueueInternal(const uint32_t* optionalCore1NowMs);

    // Static port trampolines (Core 1 only).
    static bool portWifiBegin(void* ctx, const WifiCredentials& creds, uint32_t attemptId);
    static void portWifiAbort(void* ctx, uint32_t attemptId);
    static WifiTransportStatus portWifiPoll(void* ctx, uint32_t expectedAttemptId, uint32_t& outAttemptId);
    static uint32_t portWifiReadIp(void* ctx);

    static bool portNtpStart(void* ctx, const NtpConfig& ntp, const TimezoneConfig& tz, uint32_t requestId);
    static void portNtpStop(void* ctx, uint32_t requestId);
    static bool portNtpPoll(void* ctx, uint32_t expectedRequestId, uint32_t& outRequestId,
                            int64_t& outEpochUtcSec, uint32_t& outSyncSeq);
    static bool portNtpPollCaptured(void* ctx, uint32_t expectedRequestId, uint32_t& outRequestId,
                                    NtpEpochSample& outSample, uint32_t& outSyncSeq);

    static bool portBlynkBegin(void* ctx, const BlynkCredentials& creds,
                               const BlynkServerConfig& server, uint32_t attemptId);
    static void portBlynkAbort(void* ctx, uint32_t attemptId);
    static BlynkTransportStatus portBlynkPoll(void* ctx, uint32_t expectedAttemptId, uint32_t& outAttemptId);
    static bool portBlynkWritePin(void* ctx, uint32_t sessionId,
                                  const BlynkPinWrite& write, bool& outDeliveryConfirmed);
    static bool portBlynkWritePinAsync(void* ctx, uint32_t sessionId, uint32_t writeToken,
                                       const BlynkPinWrite& write, bool& outDeliveryConfirmed);
    static TransportWriteOutcome portBlynkPollWriteOutcome(void* ctx, uint32_t sessionId,
                                                           uint32_t writeToken);
    static bool portBlynkPollCommand(void* ctx, uint32_t expectedSessionId, BlynkIncomingCommand& outCmd);
    static bool portBlynkPollUrgentPause(void* ctx, uint32_t expectedAttemptId, uint32_t expectedSessionId,
                                        BlynkIncomingCommand& outCmd);
    void publishUrgentPause(const BlynkIncomingCommand& cmd);

    // Cross-core lock-free SPSC rings (strict single-producer / single-consumer ownership).
    SpscRingBuffer<WorkerControlCmd, kControlQueueCapacity> controlToWorker_{};
    SpscRingBuffer<WorkerTelemetryCmd, kTelemetryQueueCapacity> telemetryToWorker_{};
    SpscRingBuffer<WorkerStatusSnapshot, kStatusQueueCapacity> statusToCore1_{};
    SpscRingBuffer<WorkerRemoteCmdPacket, kRemoteCmdQueueCapacity> remoteCmdToCore1_{};
    SpscRingBuffer<WorkerWriteResult, kTelemetryQueueCapacity> writeResultToCore1_{};

    // Core 0 publishes the latest pause for its session. Atomic fields allow a bounded,
    // coherent Core-1 read even if a burst replaces the previous unread pause.
    std::atomic<uint32_t> pauseVersion_{0u};
    std::atomic<uint32_t> pauseGeneration_{0u};
    std::atomic<uint32_t> pauseAttemptId_{0u};
    std::atomic<uint32_t> pauseSessionId_{0u};
    std::atomic<uint32_t> pauseCommandSeq_{0u};
    std::atomic<uint32_t> pauseRetained_{0u};

    // Shared atomic generation & worker-written diagnostic counters.
    std::atomic<uint32_t> generation_{1u};
    std::atomic<uint32_t> workerRemoteCmdDropCount_{0u};
    std::atomic<uint32_t> workerStaleWriteDiscardCount_{0u};
    std::atomic<uint32_t> workerWritesSubmitted_{0u};
    std::atomic<uint32_t> workerWritesFailed_{0u};

    // Core-1-owned cached status & counters (never written by Core 0).
    WorkerStatusSnapshot cachedStatus_{};
    bool hasHeartbeatBaseline_ = false;
    uint32_t lastObservedHeartbeat_ = 0u;
    uint32_t lastHeartbeatObservedMs_ = 0u;
    uint32_t controlDropFullCount_ = 0u;
    uint32_t telemetryDropFullCount_ = 0u;
    uint32_t staleStatusDiscardCount_ = 0u;
    uint32_t staleRemoteCmdDiscardCount_ = 0u;
    uint32_t lastConsumedPauseVersion_ = 0u;
    WorkerWriteResult lastWriteResult_{};
    uint32_t lastPushedWriteGen_ = 0u;
    uint32_t lastPushedWriteToken_ = 0u;

    // Core-0-owned worker state (never written by Core 1).
    uint32_t workerGeneration_ = 1u;
    uint32_t workerWifiAttemptId_ = 0u;
    uint32_t workerNtpRequestId_ = 0u;
    uint32_t workerBlynkAttemptId_ = 0u;
    uint32_t workerHeartbeat_ = 0u;
    uint32_t workerMaxOpUs_ = 0u;
};

}  // namespace orange_sorter::cloud
