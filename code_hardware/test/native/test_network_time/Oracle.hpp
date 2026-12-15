#pragma once

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <optional>
#include <string>
#include <unity.h>

#include "../test_event_logging/Oracle.hpp"
#include "cloud/NetworkTimeService.hpp"

namespace network_time_test {

using namespace orange_sorter;
using namespace orange_sorter::application;
using namespace orange_sorter::cloud;
using namespace orange_sorter::models;

struct VirtualClock {
    uint64_t nowUsVal = 0u;

    void setMs(uint32_t ms) { nowUsVal = static_cast<uint64_t>(ms) * 1000ULL; }
    void advanceMs(uint32_t ms) { nowUsVal += static_cast<uint64_t>(ms) * 1000ULL; }
    void advanceUs(uint32_t us) { nowUsVal += static_cast<uint64_t>(us); }

    uint32_t nowMs() const { return static_cast<uint32_t>(nowUsVal / 1000ULL); }
    uint32_t nowUs() const { return static_cast<uint32_t>(nowUsVal); }

    MonotonicClockPort port() {
        return {
            this,
            [](void* ctx) { return static_cast<VirtualClock*>(ctx)->nowMs(); },
            [](void* ctx) { return static_cast<VirtualClock*>(ctx)->nowUs(); }
        };
    }
};

struct FakeWifiTransport {
    explicit FakeWifiTransport(VirtualClock* c = nullptr) : clock(c) {}
    VirtualClock* clock = nullptr;
    bool acceptBegin = true;
    WifiTransportStatus status = WifiTransportStatus::Disconnected;
    uint32_t ipv4 = 0u;
    std::optional<uint32_t> overrideAttemptId{};
    uint32_t beginCostUs = 50u;
    uint32_t abortCostUs = 20u;
    uint32_t pollCostUs = 10u;
    uint32_t ipCostUs = 10u;

    unsigned beginCalls = 0u;
    unsigned abortCalls = 0u;
    unsigned pollCalls = 0u;
    unsigned ipCalls = 0u;
    uint32_t lastAttemptId = 0u;
    uint32_t lastAbortedAttemptId = 0u;
    std::string lastSsid;
    std::string lastPassword;
    bool lastPasswordNonNull = false;
    uint8_t lastChannel = 0u;

    WifiTransportPort port() {
        return {
            this,
            [](void* ctx, const WifiCredentials& creds, uint32_t attemptId) {
                auto& w = *static_cast<FakeWifiTransport*>(ctx);
                ++w.beginCalls;
                w.lastAttemptId = attemptId;
                w.lastSsid = creds.ssid ? creds.ssid : "";
                w.lastPasswordNonNull = (creds.password != nullptr);
                w.lastPassword = creds.password ? creds.password : "";
                w.lastChannel = creds.channel;
                if (w.clock) w.clock->advanceUs(w.beginCostUs);
                if (!w.acceptBegin) {
                    return false;
                }
                if (w.status == WifiTransportStatus::Disconnected) {
                    w.status = WifiTransportStatus::InProgress;
                }
                return true;
            },
            [](void* ctx, uint32_t attemptId) {
                auto& w = *static_cast<FakeWifiTransport*>(ctx);
                ++w.abortCalls;
                w.lastAbortedAttemptId = attemptId;
                if (w.clock) w.clock->advanceUs(w.abortCostUs);
                w.status = WifiTransportStatus::Disconnected;
                w.ipv4 = 0u;
            },
            [](void* ctx, uint32_t expectedAttemptId, uint32_t& outAttemptId) {
                auto& w = *static_cast<FakeWifiTransport*>(ctx);
                ++w.pollCalls;
                if (w.clock) w.clock->advanceUs(w.pollCostUs);
                outAttemptId = w.overrideAttemptId ? *w.overrideAttemptId : expectedAttemptId;
                return w.status;
            },
            [](void* ctx) {
                auto& w = *static_cast<FakeWifiTransport*>(ctx);
                ++w.ipCalls;
                if (w.clock) w.clock->advanceUs(w.ipCostUs);
                return w.ipv4;
            }
        };
    }
};

struct FakeNtpTransport {
    explicit FakeNtpTransport(VirtualClock* c = nullptr) : clock(c) {}
    VirtualClock* clock = nullptr;
    bool acceptStart = true;
    bool hasResponse = false;
    int64_t responseEpochUtcSec = 0;
    uint32_t responseSyncSeq = 0u;
    std::optional<uint32_t> overrideRequestId{};
    uint32_t startCostUs = 80u;
    uint32_t stopCostUs = 20u;
    uint32_t pollCostUs = 15u;

    unsigned startCalls = 0u;
    unsigned stopCalls = 0u;
    unsigned pollCalls = 0u;
    uint32_t lastRequestId = 0u;
    uint32_t lastStoppedRequestId = 0u;
    std::string lastPrimaryServer;
    std::string lastBackupServer;
    bool lastBackupServerNonNull = false;

    NtpTransportPort port() {
        return {
            this,
            [](void* ctx, const NtpConfig& ntpCfg, const TimezoneConfig&, uint32_t requestId) {
                auto& n = *static_cast<FakeNtpTransport*>(ctx);
                ++n.startCalls;
                n.lastRequestId = requestId;
                n.lastPrimaryServer = ntpCfg.primaryServer ? ntpCfg.primaryServer : "";
                n.lastBackupServerNonNull = (ntpCfg.backupServer != nullptr);
                n.lastBackupServer = ntpCfg.backupServer ? ntpCfg.backupServer : "";
                if (n.clock) n.clock->advanceUs(n.startCostUs);
                return n.acceptStart;
            },
            [](void* ctx, uint32_t requestId) {
                auto& n = *static_cast<FakeNtpTransport*>(ctx);
                ++n.stopCalls;
                n.lastStoppedRequestId = requestId;
                if (n.clock) n.clock->advanceUs(n.stopCostUs);
            },
            [](void* ctx,
               uint32_t expectedRequestId,
               uint32_t& outRequestId,
               int64_t& outEpochUtcSec,
               uint32_t& outSyncSeq) {
                auto& n = *static_cast<FakeNtpTransport*>(ctx);
                ++n.pollCalls;
                if (n.clock) n.clock->advanceUs(n.pollCostUs);
                if (!n.hasResponse) {
                    return false;
                }
                outRequestId = n.overrideRequestId ? *n.overrideRequestId : expectedRequestId;
                outEpochUtcSec = n.responseEpochUtcSec;
                outSyncSeq = n.responseSyncSeq;
                return true;
            }
        };
    }
};

// Independent POSIX gmtime_r calendar oracle (zero shared code with production Howard Hinnant algorithm).
inline std::string referenceFormatUtc(int64_t epochUtcSec) {
    const std::time_t t = static_cast<std::time_t>(epochUtcSec);
    std::tm tmUtc{};
    gmtime_r(&t, &tmUtc);
    char buf[80];
    std::snprintf(buf, sizeof(buf), "%04d-%02d-%02dT%02d:%02d:%02dZ",
                  tmUtc.tm_year + 1900, tmUtc.tm_mon + 1, tmUtc.tm_mday,
                  tmUtc.tm_hour, tmUtc.tm_min, tmUtc.tm_sec);
    return buf;
}

inline std::string referenceFormatLocal(int64_t epochUtcSec, int32_t offsetSec) {
    const std::time_t t = static_cast<std::time_t>(epochUtcSec + static_cast<int64_t>(offsetSec));
    std::tm tmLoc{};
    gmtime_r(&t, &tmLoc);
    char buf[80];
    std::snprintf(buf, sizeof(buf), "%04d-%02d-%02d %02d:%02d:%02d",
                  tmLoc.tm_year + 1900, tmLoc.tm_mon + 1, tmLoc.tm_mday,
                  tmLoc.tm_hour, tmLoc.tm_min, tmLoc.tm_sec);
    return buf;
}

// Independent iterative doubling backoff oracle (no bit-shift formula shared with production).
inline uint32_t referenceExpectedBackoffMs(uint32_t initialMs, uint32_t maxMs, uint32_t consecutiveFailures) {
    if (consecutiveFailures == 0u) {
        return 0u;
    }
    uint64_t val = initialMs;
    for (uint32_t i = 1u; i < consecutiveFailures && val < static_cast<uint64_t>(maxMs); ++i) {
        val *= 2ULL;
    }
    return val > static_cast<uint64_t>(maxMs) ? maxMs : static_cast<uint32_t>(val);
}

// Independent step-by-step reference FSM & wall-clock oracle for Stage 13 randomized validation.
struct ReferenceNetworkTimeOracle {
    NetworkTimeConfig cfg{};
    uint32_t lastMs = 0u;
    uint64_t accumMs = 0u;
    bool autoConnect = true;

    WifiState wifiState = WifiState::Disconnected;
    WifiFailureReason lastWifiFailure = WifiFailureReason::None;
    InternetReachability internetStatus = InternetReachability::Unknown;
    TimeSyncState timeState = TimeSyncState::Unsynchronized;
    bool wifiConnected = false;
    uint32_t ipv4 = 0u;
    uint32_t consecutiveWifiFailures = 0u;
    uint32_t currentBackoffMs = 0u;
    uint32_t disconnectCount = 0u;
    uint64_t wifiTimerStartMs = 0u;

    uint32_t consecutiveNtpFailures = 0u;
    uint32_t currentNtpBackoffMs = 0u;
    bool ntpBackoffActive = false;
    uint64_t ntpTimerStartMs = 0u;
    uint32_t lastAcceptedSyncSeq = 0u;
    uint32_t syncCount = 0u;
    uint32_t staleCallbackCount = 0u;
    uint32_t invalidEpochCount = 0u;
    uint32_t timingOverrunCount = 0u;

    std::optional<int64_t> curAnchorEpoch{};
    uint64_t curAnchorAccumMs = 0u;
    std::optional<int64_t> prevAnchorEpoch{};
    uint64_t prevAnchorAccumMs = 0u;
    uint64_t prevAnchorEndAccumMs = 0u;

    void init(const NetworkTimeConfig& c, uint32_t startMs) {
        *this = ReferenceNetworkTimeOracle{};
        cfg = c;
        lastMs = startMs;
        autoConnect = true;
    }

    void updateStale() {
        if (!curAnchorEpoch.has_value()) {
            return;
        }
        const bool stale = (accumMs - curAnchorAccumMs) > static_cast<uint64_t>(cfg.ntp.maxSyncAgeMs);
        if (timeState != TimeSyncState::SyncRequested) {
            timeState = stale ? TimeSyncState::SyncStale : TimeSyncState::Synchronized;
        }
    }

    void stopNtp() {
        if (timeState == TimeSyncState::SyncRequested) {
            if (!curAnchorEpoch.has_value()) {
                timeState = TimeSyncState::Unsynchronized;
            } else {
                const bool stale = (accumMs - curAnchorAccumMs) > static_cast<uint64_t>(cfg.ntp.maxSyncAgeMs);
                timeState = stale ? TimeSyncState::SyncStale : TimeSyncState::Synchronized;
            }
        }
    }

    void failWifi(WifiFailureReason reason) {
        stopNtp();
        wifiConnected = false;
        ipv4 = 0u;
        internetStatus = InternetReachability::Unknown;
        lastWifiFailure = reason;
        ++consecutiveWifiFailures;
        currentBackoffMs = referenceExpectedBackoffMs(
            cfg.retry.initialBackoffMs, cfg.retry.maxBackoffMs, consecutiveWifiFailures);
        wifiTimerStartMs = accumMs;
        wifiState = WifiState::BackoffWait;
    }

    void failNtp() {
        internetStatus = InternetReachability::NtpUnreachable;
        ++consecutiveNtpFailures;
        currentNtpBackoffMs = referenceExpectedBackoffMs(
            cfg.ntp.retryBackoffMs, cfg.ntp.maxRetryBackoffMs, consecutiveNtpFailures);
        ntpTimerStartMs = accumMs;
        ntpBackoffActive = true;
    }

    void onDisconnectRequest() {
        stopNtp();
        autoConnect = false;
        wifiConnected = false;
        ipv4 = 0u;
        internetStatus = InternetReachability::Unknown;
        consecutiveWifiFailures = 0u;
        currentBackoffMs = 0u;
        consecutiveNtpFailures = 0u;
        currentNtpBackoffMs = 0u;
        ntpBackoffActive = false;
        wifiState = WifiState::Disconnected;
    }

    void onReconnectRequest() { autoConnect = true; }

    void step(uint32_t nowMs,
              bool allowIo,
              const FakeWifiTransport& wifiBefore,
              const FakeNtpTransport& ntpBefore,
              uint32_t actualElapsedUs) {
        const uint32_t d = nowMs - lastMs;
        if (d <= static_cast<uint32_t>(0x7FFFFFFFu)) {
            accumMs += d;
            lastMs = nowMs;
        }
        updateStale();

        if (allowIo) {
            if (wifiState == WifiState::Disconnected) {
                if (autoConnect) {
                    if (wifiBefore.acceptBegin) {
                        wifiTimerStartMs = accumMs;
                        wifiState = WifiState::Connecting;
                    } else {
                        failWifi(WifiFailureReason::TransportError);
                    }
                }
            } else if (wifiState == WifiState::BackoffWait) {
                if ((accumMs - wifiTimerStartMs) >= currentBackoffMs) {
                    if (wifiBefore.acceptBegin) {
                        wifiTimerStartMs = accumMs;
                        wifiState = WifiState::Connecting;
                    } else {
                        failWifi(WifiFailureReason::TransportError);
                    }
                }
            } else if (wifiState == WifiState::Connecting) {
                bool finished = false;
                if (wifiBefore.overrideAttemptId.has_value()) {
                    ++staleCallbackCount;
                } else if (wifiBefore.status == WifiTransportStatus::Connected) {
                    if (wifiBefore.ipv4 != 0u) {
                        wifiState = WifiState::Connected;
                        wifiConnected = true;
                        ipv4 = wifiBefore.ipv4;
                        consecutiveWifiFailures = 0u;
                        currentBackoffMs = 0u;
                        lastWifiFailure = WifiFailureReason::None;
                        internetStatus = InternetReachability::Unknown;
                        consecutiveNtpFailures = 0u;
                        currentNtpBackoffMs = 0u;
                        ntpBackoffActive = false;
                        finished = true;
                    }
                } else if (wifiBefore.status != WifiTransportStatus::InProgress) {
                    WifiFailureReason r = WifiFailureReason::TransportError;
                    if (wifiBefore.status == WifiTransportStatus::AuthFailed) r = WifiFailureReason::AuthFailed;
                    else if (wifiBefore.status == WifiTransportStatus::NoApFound) r = WifiFailureReason::NoApFound;
                    else if (wifiBefore.status == WifiTransportStatus::ConnectFailed) r = WifiFailureReason::ConnectFailed;
                    else if (wifiBefore.status == WifiTransportStatus::Disconnected) r = WifiFailureReason::LinkLost;
                    failWifi(r);
                    finished = true;
                }
                if (!finished && (accumMs - wifiTimerStartMs) >= cfg.retry.connectTimeoutMs) {
                    failWifi(WifiFailureReason::ConnectTimeout);
                }
            } else if (wifiState == WifiState::Connected) {
                if (wifiBefore.overrideAttemptId.has_value()) {
                    ++staleCallbackCount;
                } else if (wifiBefore.status != WifiTransportStatus::Connected || wifiBefore.ipv4 == 0u) {
                    ++disconnectCount;
                    failWifi(wifiBefore.status != WifiTransportStatus::Connected
                                 ? WifiFailureReason::LinkLost
                                 : WifiFailureReason::MissingIp);
                } else {
                    ipv4 = wifiBefore.ipv4;
                    const uint32_t midUs = wifiBefore.pollCostUs + wifiBefore.ipCostUs;
                    if (midUs <= cfg.retry.maxTickDurationUs) {
                        if (timeState == TimeSyncState::SyncRequested) {
                            bool synced = false;
                            if (ntpBefore.hasResponse) {
                                const bool staleReq = ntpBefore.overrideRequestId.has_value();
                                const uint32_t s = ntpBefore.responseSyncSeq;
                                const bool staleSeq = (s == 0u) ||
                                    (lastAcceptedSyncSeq != 0u &&
                                     (s == lastAcceptedSyncSeq || (s - lastAcceptedSyncSeq) > 0x7FFFFFFFu));
                                if (staleReq || staleSeq) {
                                    ++staleCallbackCount;
                                } else if (!isValidEpochUtcSec(ntpBefore.responseEpochUtcSec)) {
                                    ++invalidEpochCount;
                                } else {
                                    if (curAnchorEpoch.has_value()) {
                                        prevAnchorEpoch = curAnchorEpoch;
                                        prevAnchorAccumMs = curAnchorAccumMs;
                                        prevAnchorEndAccumMs = accumMs;
                                    }
                                    curAnchorEpoch = ntpBefore.responseEpochUtcSec;
                                    curAnchorAccumMs = accumMs;
                                    lastAcceptedSyncSeq = s;
                                    ++syncCount;
                                    consecutiveNtpFailures = 0u;
                                    ntpBackoffActive = false;
                                    currentNtpBackoffMs = 0u;
                                    timeState = TimeSyncState::Synchronized;
                                    internetStatus = InternetReachability::NtpReachable;
                                    synced = true;
                                }
                            }
                            if (!synced && (accumMs - ntpTimerStartMs) >= cfg.ntp.syncTimeoutMs) {
                                stopNtp();
                                failNtp();
                            }
                        } else {
                            bool ready = true;
                            if (ntpBackoffActive) {
                                if ((accumMs - ntpTimerStartMs) < currentNtpBackoffMs) {
                                    ready = false;
                                } else {
                                    ntpBackoffActive = false;
                                }
                            }
                            if (ready) {
                                const bool needInit = !curAnchorEpoch.has_value();
                                const bool needResync = curAnchorEpoch.has_value() &&
                                    (accumMs - curAnchorAccumMs) >= cfg.ntp.resyncIntervalMs;
                                if (needInit || needResync) {
                                    if (ntpBefore.acceptStart) {
                                        ntpTimerStartMs = accumMs;
                                        timeState = TimeSyncState::SyncRequested;
                                    } else {
                                        failNtp();
                                    }
                                }
                            }
                        }
                    }
                }
            }
        }

        updateStale();
        if (actualElapsedUs > cfg.retry.maxTickDurationUs) {
            ++timingOverrunCount;
        }
    }

    void assertMatches(const NetworkStatusSnapshot& s) const {
        TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(wifiState), static_cast<uint8_t>(s.wifiState));
        TEST_ASSERT_EQUAL(wifiConnected, s.wifiConnected);
        TEST_ASSERT_EQUAL_UINT32(ipv4, s.ipv4);
        TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(lastWifiFailure), static_cast<uint8_t>(s.lastWifiFailure));
        TEST_ASSERT_EQUAL_UINT32(consecutiveWifiFailures, s.consecutiveWifiFailures);
        TEST_ASSERT_EQUAL_UINT32(currentBackoffMs, s.currentBackoffMs);
        TEST_ASSERT_EQUAL_UINT32(disconnectCount, s.disconnectCount);
        TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(internetStatus), static_cast<uint8_t>(s.internetStatus));
        TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(timeState), static_cast<uint8_t>(s.timeState));
        TEST_ASSERT_EQUAL(curAnchorEpoch.has_value(), s.wallClockValid);
        TEST_ASSERT_EQUAL_UINT32(consecutiveNtpFailures, s.consecutiveNtpFailures);
        TEST_ASSERT_EQUAL_UINT32(syncCount, s.syncCount);
        TEST_ASSERT_EQUAL_UINT32(staleCallbackCount, s.staleCallbackCount);
        TEST_ASSERT_EQUAL_UINT32(invalidEpochCount, s.invalidEpochCount);
        TEST_ASSERT_EQUAL_UINT32(timingOverrunCount, s.timingOverrunCount);
        TEST_ASSERT_FALSE(s.blynkConnected);
    }

    void assertTimestampMatches(uint32_t nowMs, uint32_t eventMs, const ResolvedTimestamp& ts) const {
        const uint32_t since = nowMs - lastMs;
        const uint64_t curAcc = accumMs + since;
        const uint32_t age = nowMs - eventMs;
        if (!curAnchorEpoch.has_value() || age > curAcc) {
            TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(TimestampSource::UptimeOnly), static_cast<uint8_t>(ts.source));
            TEST_ASSERT_EQUAL_CHAR('\0', ts.utcIso8601[0]);
            TEST_ASSERT_EQUAL_CHAR('\0', ts.localIso[0]);
            return;
        }
        const uint64_t evAcc = curAcc - age;
        int64_t expectedEpoch = 0;
        uint64_t expectedAge = 0u;
        if (evAcc >= curAnchorAccumMs) {
            expectedEpoch = *curAnchorEpoch + static_cast<int64_t>((evAcc - curAnchorAccumMs) / 1000ULL);
            expectedAge = evAcc - curAnchorAccumMs;
        } else if (prevAnchorEpoch.has_value() && evAcc >= prevAnchorAccumMs && evAcc < prevAnchorEndAccumMs) {
            expectedEpoch = *prevAnchorEpoch + static_cast<int64_t>((evAcc - prevAnchorAccumMs) / 1000ULL);
            expectedAge = evAcc - prevAnchorAccumMs;
        } else {
            TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(TimestampSource::UptimeOnly), static_cast<uint8_t>(ts.source));
            return;
        }
        const bool expectedStale = expectedAge > cfg.ntp.maxSyncAgeMs;
        const TimestampSource expectedSrc =
            (wifiConnected && !expectedStale && internetStatus == InternetReachability::NtpReachable)
                ? TimestampSource::WallClockUtcSynced
                : TimestampSource::WallClockHoldover;
        TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(expectedSrc), static_cast<uint8_t>(ts.source));
        TEST_ASSERT_EQUAL_INT64(expectedEpoch, ts.utcEpochSec);
        TEST_ASSERT_EQUAL(expectedStale, ts.syncStale);
        TEST_ASSERT_EQUAL_STRING(referenceFormatUtc(expectedEpoch).c_str(), ts.utcIso8601);
        TEST_ASSERT_EQUAL_STRING(
            referenceFormatLocal(expectedEpoch, cfg.timezone.utcOffsetSec + cfg.timezone.daylightOffsetSec).c_str(),
            ts.localIso);
    }
};

inline NetworkTimeConfig makeValidConfig(const char* ssid = "TestLab_24G", const char* pass = "test-pass-1234") {
    NetworkTimeConfig cfg{};
    cfg.credentials.ssid = ssid;
    cfg.credentials.password = pass;
    cfg.credentials.channel = 0u;
    cfg.retry.connectTimeoutMs = 10'000u;
    cfg.retry.initialBackoffMs = 15'000u;
    cfg.retry.maxBackoffMs = 60'000u;
    cfg.retry.maxTickDurationUs = 4'000u;
    cfg.ntp.primaryServer = "pool.ntp.org";
    cfg.ntp.backupServer = "time.nist.gov";
    cfg.ntp.syncTimeoutMs = 5'000u;
    cfg.ntp.resyncIntervalMs = 60'000u;
    cfg.ntp.retryBackoffMs = 10'000u;
    cfg.ntp.maxRetryBackoffMs = 40'000u;
    cfg.ntp.maxSyncAgeMs = 300'000u;
    cfg.timezone.utcOffsetSec = 7 * 3600;
    cfg.timezone.daylightOffsetSec = 0;
    return cfg;
}

inline void assertSnapshotInvariants(const NetworkStatusSnapshot& s) {
    // Stage 13 NEVER claims Blynk connected.
    TEST_ASSERT_FALSE(s.blynkConnected);
    // WiFi connected strictly requires WifiState::Connected AND a valid non-zero IP.
    TEST_ASSERT_EQUAL(s.wifiState == WifiState::Connected, s.wifiConnected);
    if (s.wifiConnected) {
        TEST_ASSERT_TRUE(s.hasValidIp);
        TEST_ASSERT_TRUE(s.ipv4 != 0u);
    } else {
        TEST_ASSERT_FALSE(s.hasValidIp);
        TEST_ASSERT_EQUAL_UINT32(0u, s.ipv4);
    }
    // NTP synchronized strictly equals wallClockValid && !syncStale.
    TEST_ASSERT_EQUAL(s.wallClockValid && !s.syncStale, s.ntpSynchronized);
    if (!s.wallClockValid) {
        TEST_ASSERT_FALSE(s.syncStale);
        TEST_ASSERT_EQUAL_UINT32(0u, s.syncCount);
    } else {
        TEST_ASSERT_TRUE(s.syncCount >= 1u);
    }
    if (s.timeState == TimeSyncState::SyncStale) {
        TEST_ASSERT_TRUE(s.wallClockValid);
        TEST_ASSERT_TRUE(s.syncStale);
        TEST_ASSERT_FALSE(s.ntpSynchronized);
    }
}

}  // namespace network_time_test
