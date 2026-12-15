#pragma once

#include <cstddef>
#include <cstdint>

#include "application/SortingEventLogger.hpp"
#include "config/BlynkConfig.hpp"
#include "config/SystemConfig.hpp"
#include "models/SortingRecord.hpp"

namespace orange_sorter::cloud {

inline constexpr int64_t kMinValidEpochUtcSec = 1704067200LL;  // 2024-01-01T00:00:00Z
inline constexpr int64_t kMaxValidEpochUtcSec = 4102444800LL;  // 2100-01-01T00:00:00Z (exclusive)
inline constexpr std::size_t kMaxWifiSsidLen = 32u;
inline constexpr std::size_t kMaxWifiPasswordLen = 64u;
inline constexpr std::size_t kMaxNtpServerLen = 64u;
inline constexpr int32_t kMinUtcOffsetSec = -12 * 3600;
inline constexpr int32_t kMaxUtcOffsetSec = 14 * 3600;

struct WifiCredentials {
    const char* ssid = nullptr;
    const char* password = "";  // Empty string valid for open networks (e.g., Wokwi-GUEST)
    uint8_t channel = 0u;       // 0 = auto channel, 1..13 = explicit 2.4 GHz channel
};

struct WifiRetryPolicy {
    uint32_t connectTimeoutMs = 10'000u;
    uint32_t initialBackoffMs = config::BlynkRuntimeConfig::kWifiReconnectIntervalMs;
    uint32_t maxBackoffMs = 60'000u;
    // Option A strict healthy tick budget: network work MUST NOT claim the 8,000 us
    // acquisition fault cleanup allowance.
    uint32_t maxTickDurationUs = config::SystemConfig::kHealthyTickUs;
};

struct NtpConfig {
    const char* primaryServer = config::BlynkRuntimeConfig::kNtpServerPrimary;
    const char* backupServer = config::BlynkRuntimeConfig::kNtpServerBackup;
    uint32_t syncTimeoutMs = 5'000u;
    uint32_t resyncIntervalMs = 3'600'000u;
    uint32_t retryBackoffMs = 15'000u;
    uint32_t maxRetryBackoffMs = 300'000u;
    uint32_t maxSyncAgeMs = 86'400'000u;
};

struct TimezoneConfig {
    int32_t utcOffsetSec = config::BlynkRuntimeConfig::kNtpGmtOffsetSec;          // WIB = +7h (25200 s)
    int32_t daylightOffsetSec = config::BlynkRuntimeConfig::kNtpDaylightOffsetSec;  // Indonesia: 0
};

struct NetworkTimeConfig {
    WifiCredentials credentials{};
    WifiRetryPolicy retry{};
    NtpConfig ntp{};
    TimezoneConfig timezone{};
};

enum class WifiState : uint8_t {
    Uninitialized = 0,
    ConfigInvalid,
    Disconnected,
    Connecting,
    Connected,
    BackoffWait
};

enum class WifiFailureReason : uint8_t {
    None = 0,
    MissingOrInvalidConfig,
    ConnectFailed,
    AuthFailed,
    NoApFound,
    ConnectTimeout,
    LinkLost,
    MissingIp,
    TransportError
};

enum class WifiTransportStatus : uint8_t {
    Disconnected = 0,
    InProgress,
    Connected,
    AuthFailed,
    NoApFound,
    ConnectFailed
};

enum class InternetReachability : uint8_t {
    Unknown = 0,
    NtpReachable,
    NtpUnreachable
};

enum class TimeSyncState : uint8_t {
    Unsynchronized = 0,
    SyncRequested,
    Synchronized,
    SyncStale
};

enum class TimestampSource : uint8_t {
    UptimeOnly = 0,
    WallClockUtcSynced,
    WallClockHoldover
};

enum class NetworkError : uint8_t {
    Ok = 0,
    NotInitialized,
    InvalidConfig,
    TransportUnbound,
    TimingOverrun,
    InvalidEventTime,
    InvalidEventRecord
};

struct MonotonicClockPort {
    void* context = nullptr;
    uint32_t (*nowMs)(void*) = nullptr;
    uint32_t (*nowUs)(void*) = nullptr;

    bool bound() const { return nowMs && nowUs; }
};

struct WifiTransportPort {
    void* context = nullptr;
    bool (*beginConnect)(void*, const WifiCredentials&, uint32_t attemptId) = nullptr;
    void (*abortAttempt)(void*, uint32_t attemptId) = nullptr;
    WifiTransportStatus (*pollStatus)(void*, uint32_t expectedAttemptId, uint32_t& outAttemptId) = nullptr;
    uint32_t (*readIpv4)(void*) = nullptr;

    bool bound() const { return beginConnect && abortAttempt && pollStatus && readIpv4; }
};

struct NtpEpochSample {
    int64_t utcEpochSec = 0;
    uint32_t capturedAtMs = 0u;
    uint16_t millisecondsInSecond = 0u;
};

struct NtpTransportPort {
    void* context = nullptr;
    bool (*startSync)(void*, const NtpConfig&, const TimezoneConfig&, uint32_t requestId) = nullptr;
    void (*stopSync)(void*, uint32_t requestId) = nullptr;
    bool (*pollUtcEpoch)(void*,
                         uint32_t expectedRequestId,
                         uint32_t& outRequestId,
                         int64_t& outEpochUtcSec,
                         uint32_t& outSyncSeq) = nullptr;
    bool (*pollCapturedEpoch)(void*, uint32_t expectedRequestId, uint32_t& outRequestId,
                              NtpEpochSample& outSample, uint32_t& outSyncSeq) = nullptr;

    bool bound() const { return startSync && stopSync && (pollUtcEpoch || pollCapturedEpoch); }
};

// Explicit network & time status snapshot (never exposes credentials).
// Strictly separates WiFi connected, Internet/NTP reachability, NTP synchronized,
// wall-clock holdover validity, and Blynk connected (always false in Stage 13).
struct NetworkStatusSnapshot {
    WifiState wifiState = WifiState::Uninitialized;
    WifiFailureReason lastWifiFailure = WifiFailureReason::None;
    InternetReachability internetStatus = InternetReachability::Unknown;
    TimeSyncState timeState = TimeSyncState::Unsynchronized;
    bool wifiConnected = false;
    bool hasValidIp = false;
    uint32_t ipv4 = 0u;
    bool wallClockValid = false;
    bool ntpSynchronized = false;
    bool syncStale = false;
    bool blynkConnected = false;
    uint32_t currentAttemptId = 0u;
    uint32_t currentBackoffMs = 0u;
    uint32_t consecutiveWifiFailures = 0u;
    uint32_t disconnectCount = 0u;
    uint32_t consecutiveNtpFailures = 0u;
    uint32_t syncCount = 0u;
    uint64_t syncAgeMs = 0u;
    int64_t lastClockCorrectionSec = 0;
    uint32_t clockAdjustmentCount = 0u;
    uint32_t staleCallbackCount = 0u;
    uint32_t invalidEpochCount = 0u;
    uint32_t timingOverrunCount = 0u;
    uint32_t lastTickDurationUs = 0u;
    bool lastTickOverrun = false;
};

struct ResolvedTimestamp {
    TimestampSource source = TimestampSource::UptimeOnly;
    uint32_t eventUptimeMs = 0u;
    int64_t utcEpochSec = 0;
    char utcIso8601[24] = "";  // "YYYY-MM-DDTHH:MM:SSZ" when valid, "" when UptimeOnly
    char localIso[24] = "";    // "YYYY-MM-DD HH:MM:SS" (default WIB UTC+7) when valid, "" when UptimeOnly
    uint64_t syncAgeMs = 0u;
    bool wifiConnected = false;
    bool syncStale = false;
};

// Immutable stamped event snapshot preserving Stage 11 SortingEventRecord verbatim
// while providing a wall-clock-annotated SortingRecord for OLED / Stage 14 Blynk.
struct StampedEventRecord {
    application::SortingEventRecord stage11Event{};
    models::SortingRecord stampedRecord{};
    ResolvedTimestamp timestamp{};
};

struct NetworkTickResult {
    NetworkError error = NetworkError::Ok;
    uint32_t elapsedUs = 0u;
    bool wifiTransitioned = false;
    bool timeSyncedThisTick = false;
    bool timingOverrun = false;
};

bool validateNetworkTimeConfig(const NetworkTimeConfig& config);
bool isValidEpochUtcSec(int64_t epochUtcSec);
bool formatUtcIso8601(int64_t epochUtcSec, char (&outBuf)[24]);
bool formatLocalIso(int64_t epochUtcSec, const TimezoneConfig& tz, char (&outBuf)[24]);

// Non-blocking, zero-heap WiFi & NTP time synchronization manager (Stage 13).
// - Zero blocking waits or delay() loops; bounded backoff without busy waiting.
// - Measures actual tick elapsed us against Option A strict healthy budget (<= 4,000 us).
// - Preserves wall-clock validity in holdover when WiFi disconnects after a valid sync.
// - Never backfills pre-sync events with fabricated wall-clock timestamps.
// - Does NOT connect to Blynk (Stage 14) or persist queues to flash (Stage 15).
class NetworkTimeService {
public:
    NetworkTimeService(MonotonicClockPort clock, WifiTransportPort wifi, NtpTransportPort ntp);
    NetworkTimeService(const NetworkTimeService&) = delete;
    NetworkTimeService& operator=(const NetworkTimeService&) = delete;

    NetworkError begin(const NetworkTimeConfig& config);

    // Advance WiFi & NTP state machines by at most one bounded non-blocking step.
    // Pass allowNetworkIo=false during critical sensing/actuation phases to inhibit
    // new connect/NTP start calls while keeping monotonic clock accumulation current.
    NetworkTickResult tick(bool allowNetworkIo = true);

    // Resolve the timestamp for a CycleOutcome/event that occurred at eventUptimeMs
    // (never substitutes retry/send time; never fabricates wall-clock for pre-sync events).
    NetworkError resolveEventTimestamp(uint32_t eventUptimeMs, ResolvedTimestamp& outTimestamp) const;

    // Produce an immutable StampedEventRecord while keeping Stage 11 SortingEventRecord intact.
    NetworkError stampEventRecord(const application::SortingEventRecord& event,
                                  StampedEventRecord& outStamped) const;

    void requestDisconnect();
    void requestReconnect();
    void reset();

    NetworkStatusSnapshot status() const;
    bool isWifiConnected() const { return status_.wifiConnected; }
    bool isWallClockValid() const { return hasValidWallClock_; }
    bool isNtpSynchronized() const;
    bool isBlynkConnected() const { return false; }

private:
    void advanceMonotonicClock(uint32_t nowMs);
    void enterWifiBackoff(WifiFailureReason reason);
    void stopActiveNtp();
    void enterNtpBackoff();
    void stepNtp(bool allowNetworkIo, bool& syncedThisTick);
    void updateStaleFlag();

    MonotonicClockPort clock_{};
    WifiTransportPort wifi_{};
    NtpTransportPort ntp_{};
    NetworkTimeConfig config_{};
    char ssidBuf_[kMaxWifiSsidLen + 1u] = {};
    char passwordBuf_[kMaxWifiPasswordLen + 1u] = {};
    char primaryServerBuf_[kMaxNtpServerLen + 1u] = {};
    char backupServerBuf_[kMaxNtpServerLen + 1u] = {};
    NetworkStatusSnapshot status_{};

    bool initialized_ = false;
    bool autoConnectEnabled_ = false;
    uint32_t lastSampledMs_ = 0u;
    uint64_t monotonicAccumMs_ = 0u;

    uint32_t nextAttemptId_ = 1u;
    uint64_t attemptStartedAccumMs_ = 0u;
    uint64_t backoffStartedAccumMs_ = 0u;

    uint32_t nextNtpRequestId_ = 1u;
    uint32_t activeNtpRequestId_ = 0u;
    uint64_t ntpAttemptStartedAccumMs_ = 0u;
    bool ntpBackoffActive_ = false;
    uint64_t ntpBackoffStartedAccumMs_ = 0u;
    uint32_t currentNtpBackoffMs_ = 0u;
    uint32_t lastAcceptedSyncSeq_ = 0u;

    bool hasValidWallClock_ = false;
    uint64_t anchorAccumMs_ = 0u;
    int64_t anchorEpochUtcSec_ = 0;
    uint16_t anchorEpochFractionMs_ = 0u;

    bool hasPrevAnchor_ = false;
    uint64_t prevAnchorAccumMs_ = 0u;
    uint64_t prevAnchorEndAccumMs_ = 0u;
    int64_t prevAnchorEpochUtcSec_ = 0;
    uint16_t prevAnchorEpochFractionMs_ = 0u;
};

}  // namespace orange_sorter::cloud
