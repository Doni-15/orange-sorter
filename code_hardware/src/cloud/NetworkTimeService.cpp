#include "cloud/NetworkTimeService.hpp"

#include <cstring>
#include <limits>

namespace orange_sorter::cloud {
namespace {

constexpr uint32_t kHalfU32 = static_cast<uint32_t>(std::numeric_limits<int32_t>::max());

bool isPrintableAscii(const char* s, std::size_t minLen, std::size_t maxLen) {
    if (!s) {
        return minLen == 0u;
    }
    std::size_t len = 0u;
    for (const char* p = s; *p != '\0'; ++p) {
        const unsigned char uc = static_cast<unsigned char>(*p);
        if (uc < 0x20u || uc > 0x7Eu) {
            return false;
        }
        if (++len > maxLen) {
            return false;
        }
    }
    return len >= minLen;
}

bool isValidHostnameAscii(const char* s, std::size_t minLen, std::size_t maxLen) {
    if (!s) {
        return minLen == 0u;
    }
    std::size_t len = 0u;
    for (const char* p = s; *p != '\0'; ++p) {
        const unsigned char uc = static_cast<unsigned char>(*p);
        if (uc <= 0x20u || uc > 0x7Eu) {
            return false;
        }
        if (++len > maxLen) {
            return false;
        }
    }
    return len >= minLen;
}

bool isValidTimezoneConfig(const TimezoneConfig& tz) {
    const int64_t totalOffset = static_cast<int64_t>(tz.utcOffsetSec) +
                                static_cast<int64_t>(tz.daylightOffsetSec);
    return tz.utcOffsetSec >= kMinUtcOffsetSec &&
           tz.utcOffsetSec <= kMaxUtcOffsetSec &&
           tz.daylightOffsetSec >= 0 &&
           tz.daylightOffsetSec <= 3600 &&
           totalOffset >= kMinUtcOffsetSec &&
           totalOffset <= kMaxUtcOffsetSec;
}

void copyBoundedString(char* dst, std::size_t dstSize, const char* src) {
    if (dstSize == 0u) {
        return;
    }
    if (!src) {
        dst[0] = '\0';
        return;
    }
    std::size_t i = 0u;
    while (i + 1u < dstSize && src[i] != '\0') {
        dst[i] = src[i];
        ++i;
    }
    dst[i] = '\0';
}

uint32_t computeExponentialBackoffMs(uint32_t initialMs, uint32_t maxMs, uint32_t consecutiveFailures) {
    if (consecutiveFailures == 0u) {
        return 0u;
    }
    const uint32_t shift = (consecutiveFailures - 1u) > 16u ? 16u : (consecutiveFailures - 1u);
    const uint64_t raw = static_cast<uint64_t>(initialMs) << shift;
    return raw > static_cast<uint64_t>(maxMs) ? maxMs : static_cast<uint32_t>(raw);
}

void write2(char* dst, unsigned v) {
    dst[0] = static_cast<char>('0' + ((v / 10u) % 10u));
    dst[1] = static_cast<char>('0' + (v % 10u));
}

void write4(char* dst, unsigned v) {
    write2(dst, v / 100u);
    write2(dst + 2, v % 100u);
}

struct CivilDateTime {
    unsigned year = 0u;
    unsigned month = 0u;
    unsigned day = 0u;
    unsigned hour = 0u;
    unsigned minute = 0u;
    unsigned second = 0u;
};

// Portable civil calendar conversion (Howard Hinnant algorithm, zero libc timezone state).
CivilDateTime splitCivilFromEpochSec(int64_t epochSec) {
    int64_t days = epochSec / 86400LL;
    int64_t rem = epochSec % 86400LL;
    if (rem < 0) {
        rem += 86400LL;
        --days;
    }
    const unsigned hour = static_cast<unsigned>(rem / 3600LL);
    const unsigned minute = static_cast<unsigned>((rem % 3600LL) / 60LL);
    const unsigned second = static_cast<unsigned>(rem % 60LL);

    const int64_t z = days + 719468LL;
    const int64_t era = (z >= 0 ? z : z - 146096LL) / 146097LL;
    const unsigned doe = static_cast<unsigned>(z - era * 146097LL);
    const unsigned yoe = (doe - doe / 1460u + doe / 36524u - doe / 146096u) / 365u;
    int64_t y = static_cast<int64_t>(yoe) + era * 400LL;
    const unsigned doy = doe - (365u * yoe + yoe / 4u - yoe / 100u);
    const unsigned mp = (5u * doy + 2u) / 153u;
    const unsigned d = doy - (153u * mp + 2u) / 5u + 1u;
    const unsigned m = mp < 10u ? (mp + 3u) : (mp - 9u);
    y += (m <= 2u ? 1LL : 0LL);

    return {static_cast<unsigned>(y), m, d, hour, minute, second};
}

WifiFailureReason mapTransportFailure(WifiTransportStatus st) {
    switch (st) {
        case WifiTransportStatus::AuthFailed: return WifiFailureReason::AuthFailed;
        case WifiTransportStatus::NoApFound: return WifiFailureReason::NoApFound;
        case WifiTransportStatus::ConnectFailed: return WifiFailureReason::ConnectFailed;
        case WifiTransportStatus::Disconnected: return WifiFailureReason::LinkLost;
        default: return WifiFailureReason::TransportError;
    }
}

uint32_t nextNonZeroId(uint32_t& counter) {
    uint32_t id = counter++;
    if (id == 0u) {
        id = counter++;
    }
    return id;
}

}  // namespace

bool validateNetworkTimeConfig(const NetworkTimeConfig& config) {
    // 1. Credentials (empty password allowed for open networks like Wokwi-GUEST).
    if (!isPrintableAscii(config.credentials.ssid, 1u, kMaxWifiSsidLen) ||
        std::strcmp(config.credentials.ssid, "REPLACE_WITH_WIFI_SSID") == 0) {
        return false;
    }
    if (config.credentials.password) {
        if (!isPrintableAscii(config.credentials.password, 0u, kMaxWifiPasswordLen) ||
            std::strcmp(config.credentials.password, "REPLACE_WITH_WIFI_PASSWORD") == 0) {
            return false;
        }
    }
    if (config.credentials.channel > 13u) {
        return false;
    }

    // 2. Retry policy & strict Option A healthy tick budget (<= 4,000 us).
    const auto& r = config.retry;
    if (r.connectTimeoutMs == 0u || r.connectTimeoutMs > kHalfU32 ||
        r.initialBackoffMs == 0u || r.initialBackoffMs > kHalfU32 ||
        r.maxBackoffMs < r.initialBackoffMs || r.maxBackoffMs > kHalfU32 ||
        r.maxTickDurationUs == 0u || r.maxTickDurationUs > config::SystemConfig::kHealthyTickUs) {
        return false;
    }

    // 3. NTP configuration.
    const auto& n = config.ntp;
    if (!isValidHostnameAscii(n.primaryServer, 1u, kMaxNtpServerLen)) {
        return false;
    }
    if (n.backupServer && n.backupServer[0] != '\0' &&
        !isValidHostnameAscii(n.backupServer, 1u, kMaxNtpServerLen)) {
        return false;
    }
    if (n.syncTimeoutMs == 0u || n.syncTimeoutMs > kHalfU32 ||
        n.resyncIntervalMs == 0u || n.resyncIntervalMs > kHalfU32 ||
        n.retryBackoffMs == 0u || n.retryBackoffMs > kHalfU32 ||
        n.maxRetryBackoffMs < n.retryBackoffMs || n.maxRetryBackoffMs > kHalfU32 ||
        n.maxSyncAgeMs < n.resyncIntervalMs || n.maxSyncAgeMs > kHalfU32) {
        return false;
    }

    // 4. Timezone bounds.
    if (!isValidTimezoneConfig(config.timezone)) {
        return false;
    }

    return true;
}

bool isValidEpochUtcSec(int64_t epochUtcSec) {
    return epochUtcSec >= kMinValidEpochUtcSec && epochUtcSec < kMaxValidEpochUtcSec;
}

bool formatUtcIso8601(int64_t epochUtcSec, char (&outBuf)[24]) {
    outBuf[0] = '\0';
    if (!isValidEpochUtcSec(epochUtcSec)) {
        return false;
    }
    const auto dt = splitCivilFromEpochSec(epochUtcSec);
    write4(outBuf + 0, dt.year);
    outBuf[4] = '-';
    write2(outBuf + 5, dt.month);
    outBuf[7] = '-';
    write2(outBuf + 8, dt.day);
    outBuf[10] = 'T';
    write2(outBuf + 11, dt.hour);
    outBuf[13] = ':';
    write2(outBuf + 14, dt.minute);
    outBuf[16] = ':';
    write2(outBuf + 17, dt.second);
    outBuf[19] = 'Z';
    outBuf[20] = '\0';
    return true;
}

bool formatLocalIso(int64_t epochUtcSec, const TimezoneConfig& tz, char (&outBuf)[24]) {
    outBuf[0] = '\0';
    if (!isValidEpochUtcSec(epochUtcSec) || !isValidTimezoneConfig(tz)) {
        return false;
    }
    const int64_t offsetSec = static_cast<int64_t>(tz.utcOffsetSec) +
                              static_cast<int64_t>(tz.daylightOffsetSec);
    const auto dt = splitCivilFromEpochSec(epochUtcSec + offsetSec);
    write4(outBuf + 0, dt.year);
    outBuf[4] = '-';
    write2(outBuf + 5, dt.month);
    outBuf[7] = '-';
    write2(outBuf + 8, dt.day);
    outBuf[10] = ' ';
    write2(outBuf + 11, dt.hour);
    outBuf[13] = ':';
    write2(outBuf + 14, dt.minute);
    outBuf[16] = ':';
    write2(outBuf + 17, dt.second);
    outBuf[19] = '\0';
    return true;
}

NetworkTimeService::NetworkTimeService(MonotonicClockPort clock, WifiTransportPort wifi, NtpTransportPort ntp)
    : clock_(clock), wifi_(wifi), ntp_(ntp) {}

void NetworkTimeService::reset() {
    if (initialized_) {
        stopActiveNtp();
        if (wifi_.bound() &&
            (status_.wifiState == WifiState::Connecting || status_.wifiState == WifiState::Connected)) {
            wifi_.abortAttempt(wifi_.context, status_.currentAttemptId);
        }
    }
    std::memset(ssidBuf_, 0, sizeof(ssidBuf_));
    std::memset(passwordBuf_, 0, sizeof(passwordBuf_));
    std::memset(primaryServerBuf_, 0, sizeof(primaryServerBuf_));
    std::memset(backupServerBuf_, 0, sizeof(backupServerBuf_));
    config_ = {};
    status_ = {};
    initialized_ = false;
    autoConnectEnabled_ = false;
    lastSampledMs_ = 0u;
    monotonicAccumMs_ = 0u;
    nextAttemptId_ = 1u;
    attemptStartedAccumMs_ = 0u;
    backoffStartedAccumMs_ = 0u;
    nextNtpRequestId_ = 1u;
    activeNtpRequestId_ = 0u;
    ntpAttemptStartedAccumMs_ = 0u;
    ntpBackoffActive_ = false;
    ntpBackoffStartedAccumMs_ = 0u;
    currentNtpBackoffMs_ = 0u;
    lastAcceptedSyncSeq_ = 0u;
    hasValidWallClock_ = false;
    anchorAccumMs_ = 0u;
    anchorEpochUtcSec_ = 0;
    anchorEpochFractionMs_ = 0u;
    hasPrevAnchor_ = false;
    prevAnchorAccumMs_ = 0u;
    prevAnchorEndAccumMs_ = 0u;
    prevAnchorEpochUtcSec_ = 0;
    prevAnchorEpochFractionMs_ = 0u;
}

NetworkError NetworkTimeService::begin(const NetworkTimeConfig& config) {
    reset();
    if (!clock_.bound() || !wifi_.bound() || !ntp_.bound()) {
        return NetworkError::TransportUnbound;
    }
    if (!validateNetworkTimeConfig(config)) {
        status_.wifiState = WifiState::ConfigInvalid;
        status_.lastWifiFailure = WifiFailureReason::MissingOrInvalidConfig;
        return NetworkError::InvalidConfig;
    }

    config_ = config;
    copyBoundedString(ssidBuf_, sizeof(ssidBuf_), config.credentials.ssid);
    copyBoundedString(passwordBuf_, sizeof(passwordBuf_), config.credentials.password);
    copyBoundedString(primaryServerBuf_, sizeof(primaryServerBuf_), config.ntp.primaryServer);
    copyBoundedString(backupServerBuf_, sizeof(backupServerBuf_), config.ntp.backupServer);
    config_.credentials.ssid = ssidBuf_;
    config_.credentials.password = passwordBuf_;
    config_.ntp.primaryServer = primaryServerBuf_;
    config_.ntp.backupServer = backupServerBuf_;

    initialized_ = true;
    autoConnectEnabled_ = true;
    lastSampledMs_ = clock_.nowMs(clock_.context);
    monotonicAccumMs_ = 0u;
    status_.wifiState = WifiState::Disconnected;
    status_.timeState = TimeSyncState::Unsynchronized;
    status_.internetStatus = InternetReachability::Unknown;
    status_.blynkConnected = false;
    return NetworkError::Ok;
}

void NetworkTimeService::advanceMonotonicClock(uint32_t nowMs) {
    const uint32_t delta = nowMs - lastSampledMs_;
    if (delta <= kHalfU32) {
        monotonicAccumMs_ += static_cast<uint64_t>(delta);
        lastSampledMs_ = nowMs;
    }
}

void NetworkTimeService::updateStaleFlag() {
    if (!hasValidWallClock_) {
        status_.wallClockValid = false;
        status_.syncAgeMs = 0u;
        status_.syncStale = false;
        status_.ntpSynchronized = false;
        return;
    }
    status_.wallClockValid = true;
    status_.syncAgeMs = monotonicAccumMs_ >= anchorAccumMs_
        ? (monotonicAccumMs_ - anchorAccumMs_)
        : 0u;
    status_.syncStale = status_.syncAgeMs > static_cast<uint64_t>(config_.ntp.maxSyncAgeMs);
    status_.ntpSynchronized = !status_.syncStale;
    if (status_.timeState != TimeSyncState::SyncRequested) {
        status_.timeState = status_.syncStale ? TimeSyncState::SyncStale : TimeSyncState::Synchronized;
    }
}

void NetworkTimeService::stopActiveNtp() {
    if (activeNtpRequestId_ != 0u && ntp_.bound()) {
        ntp_.stopSync(ntp_.context, activeNtpRequestId_);
        activeNtpRequestId_ = 0u;
    }
    if (status_.timeState == TimeSyncState::SyncRequested) {
        status_.timeState = hasValidWallClock_
            ? (status_.syncStale ? TimeSyncState::SyncStale : TimeSyncState::Synchronized)
            : TimeSyncState::Unsynchronized;
    }
}

void NetworkTimeService::enterNtpBackoff() {
    if (status_.consecutiveNtpFailures < std::numeric_limits<uint32_t>::max()) {
        ++status_.consecutiveNtpFailures;
    }
    currentNtpBackoffMs_ = computeExponentialBackoffMs(
        config_.ntp.retryBackoffMs, config_.ntp.maxRetryBackoffMs, status_.consecutiveNtpFailures);
    ntpBackoffStartedAccumMs_ = monotonicAccumMs_;
    ntpBackoffActive_ = true;
}

void NetworkTimeService::enterWifiBackoff(WifiFailureReason reason) {
    stopActiveNtp();
    status_.wifiConnected = false;
    status_.hasValidIp = false;
    status_.ipv4 = 0u;
    status_.internetStatus = InternetReachability::Unknown;
    status_.lastWifiFailure = reason;
    if (status_.consecutiveWifiFailures < std::numeric_limits<uint32_t>::max()) {
        ++status_.consecutiveWifiFailures;
    }
    status_.currentBackoffMs = computeExponentialBackoffMs(
        config_.retry.initialBackoffMs, config_.retry.maxBackoffMs, status_.consecutiveWifiFailures);
    backoffStartedAccumMs_ = monotonicAccumMs_;
    status_.wifiState = WifiState::BackoffWait;
}

void NetworkTimeService::stepNtp(bool allowNetworkIo, bool& syncedThisTick) {
    if (!allowNetworkIo || !status_.wifiConnected) {
        return;
    }

    if (status_.timeState == TimeSyncState::SyncRequested) {
        uint32_t reportedReqId = 0u;
        NtpEpochSample sample{};
        uint32_t syncSeq = 0u;
        const bool hasSample = ntp_.pollCapturedEpoch
            ? ntp_.pollCapturedEpoch(ntp_.context, activeNtpRequestId_, reportedReqId, sample, syncSeq)
            : ntp_.pollUtcEpoch(ntp_.context, activeNtpRequestId_, reportedReqId, sample.utcEpochSec, syncSeq);
        if (hasSample) {
            uint64_t sampleAccumMs = monotonicAccumMs_;
            bool staleCapture = false;
            if (ntp_.pollCapturedEpoch) {
                // Core 0 can publish a valid sample just after the Core-1 tick began.
                advanceMonotonicClock(clock_.nowMs(clock_.context));
                const uint32_t ageMs = lastSampledMs_ - sample.capturedAtMs;
                staleCapture = ageMs > config_.ntp.maxSyncAgeMs || ageMs > monotonicAccumMs_;
                if (!staleCapture) {
                    sampleAccumMs = monotonicAccumMs_ - ageMs;
                    staleCapture = sampleAccumMs < ntpAttemptStartedAccumMs_ ||
                                   sampleAccumMs - ntpAttemptStartedAccumMs_ >= config_.ntp.syncTimeoutMs;
                }
            }
            const bool staleReq = (reportedReqId != activeNtpRequestId_);
            const bool staleSeq = (syncSeq == 0u) ||
                (lastAcceptedSyncSeq_ != 0u &&
                 (syncSeq == lastAcceptedSyncSeq_ || (syncSeq - lastAcceptedSyncSeq_) > kHalfU32));
            if (staleReq || staleSeq || staleCapture) {
                ++status_.staleCallbackCount;
            } else if (!isValidEpochUtcSec(sample.utcEpochSec) || sample.millisecondsInSecond >= 1000u) {
                ++status_.invalidEpochCount;
            } else {
                if (hasValidWallClock_) {
                    const int64_t projectedSec = anchorEpochUtcSec_ +
                        static_cast<int64_t>((sampleAccumMs - anchorAccumMs_ + anchorEpochFractionMs_) / 1000ULL);
                    const int64_t correction = sample.utcEpochSec - projectedSec;
                    status_.lastClockCorrectionSec = correction;
                    if (correction != 0) {
                        ++status_.clockAdjustmentCount;
                    }
                    hasPrevAnchor_ = true;
                    prevAnchorAccumMs_ = anchorAccumMs_;
                    prevAnchorEndAccumMs_ = sampleAccumMs;
                    prevAnchorEpochUtcSec_ = anchorEpochUtcSec_;
                    prevAnchorEpochFractionMs_ = anchorEpochFractionMs_;
                } else {
                    hasValidWallClock_ = true;
                    status_.lastClockCorrectionSec = 0;
                }

                anchorAccumMs_ = sampleAccumMs;
                anchorEpochUtcSec_ = sample.utcEpochSec;
                anchorEpochFractionMs_ = sample.millisecondsInSecond;
                lastAcceptedSyncSeq_ = syncSeq;
                ++status_.syncCount;

                status_.consecutiveNtpFailures = 0u;
                ntpBackoffActive_ = false;
                currentNtpBackoffMs_ = 0u;
                if (activeNtpRequestId_ != 0u) {
                    ntp_.stopSync(ntp_.context, activeNtpRequestId_);
                    activeNtpRequestId_ = 0u;
                }
                status_.wallClockValid = true;
                status_.syncAgeMs = 0u;
                status_.syncStale = false;
                status_.ntpSynchronized = true;
                status_.timeState = TimeSyncState::Synchronized;
                status_.internetStatus = InternetReachability::NtpReachable;
                syncedThisTick = true;
                return;
            }
        }

        if ((monotonicAccumMs_ - ntpAttemptStartedAccumMs_) >= static_cast<uint64_t>(config_.ntp.syncTimeoutMs)) {
            stopActiveNtp();
            status_.internetStatus = InternetReachability::NtpUnreachable;
            enterNtpBackoff();
        }
        return;
    }

    if (ntpBackoffActive_) {
        if ((monotonicAccumMs_ - ntpBackoffStartedAccumMs_) < static_cast<uint64_t>(currentNtpBackoffMs_)) {
            return;
        }
        ntpBackoffActive_ = false;
    }

    const bool needInitial = !hasValidWallClock_;
    const bool needResync = hasValidWallClock_ &&
                            (monotonicAccumMs_ - anchorAccumMs_) >= static_cast<uint64_t>(config_.ntp.resyncIntervalMs);
    if (needInitial || needResync) {
        const uint32_t reqId = nextNonZeroId(nextNtpRequestId_);
        if (ntp_.startSync(ntp_.context, config_.ntp, config_.timezone, reqId)) {
            activeNtpRequestId_ = reqId;
            ntpAttemptStartedAccumMs_ = monotonicAccumMs_;
            status_.timeState = TimeSyncState::SyncRequested;
        } else {
            status_.internetStatus = InternetReachability::NtpUnreachable;
            enterNtpBackoff();
        }
    }
}

NetworkTickResult NetworkTimeService::tick(bool allowNetworkIo) {
    NetworkTickResult res{};
    if (!initialized_ || !clock_.bound() || !wifi_.bound() || !ntp_.bound()) {
        res.error = NetworkError::NotInitialized;
        return res;
    }

    const uint32_t startedUs = clock_.nowUs(clock_.context);
    const uint32_t nowMs = clock_.nowMs(clock_.context);
    advanceMonotonicClock(nowMs);
    updateStaleFlag();

    const WifiState priorWifi = status_.wifiState;

    if (allowNetworkIo) {
        switch (status_.wifiState) {
            case WifiState::Disconnected: {
                if (autoConnectEnabled_) {
                    const uint32_t attemptId = nextNonZeroId(nextAttemptId_);
                    status_.currentAttemptId = attemptId;
                    if (wifi_.beginConnect(wifi_.context, config_.credentials, attemptId)) {
                        attemptStartedAccumMs_ = monotonicAccumMs_;
                        status_.wifiState = WifiState::Connecting;
                    } else {
                        enterWifiBackoff(WifiFailureReason::TransportError);
                    }
                }
                break;
            }
            case WifiState::BackoffWait: {
                if ((monotonicAccumMs_ - backoffStartedAccumMs_) >= static_cast<uint64_t>(status_.currentBackoffMs)) {
                    const uint32_t attemptId = nextNonZeroId(nextAttemptId_);
                    status_.currentAttemptId = attemptId;
                    if (wifi_.beginConnect(wifi_.context, config_.credentials, attemptId)) {
                        attemptStartedAccumMs_ = monotonicAccumMs_;
                        status_.wifiState = WifiState::Connecting;
                    } else {
                        enterWifiBackoff(WifiFailureReason::TransportError);
                    }
                }
                break;
            }
            case WifiState::Connecting: {
                uint32_t reportedAttempt = 0u;
                const auto transportSt = wifi_.pollStatus(wifi_.context, status_.currentAttemptId, reportedAttempt);
                if (reportedAttempt != status_.currentAttemptId) {
                    ++status_.staleCallbackCount;
                } else if (transportSt == WifiTransportStatus::Connected) {
                    const uint32_t ip = wifi_.readIpv4(wifi_.context);
                    if (ip != 0u) {
                        status_.wifiState = WifiState::Connected;
                        status_.wifiConnected = true;
                        status_.hasValidIp = true;
                        status_.ipv4 = ip;
                        status_.consecutiveWifiFailures = 0u;
                        status_.currentBackoffMs = 0u;
                        status_.lastWifiFailure = WifiFailureReason::None;
                        status_.internetStatus = InternetReachability::Unknown;
                        status_.consecutiveNtpFailures = 0u;
                        currentNtpBackoffMs_ = 0u;
                        ntpBackoffActive_ = false;
                        break;
                    }
                } else if (transportSt != WifiTransportStatus::InProgress) {
                    wifi_.abortAttempt(wifi_.context, status_.currentAttemptId);
                    enterWifiBackoff(mapTransportFailure(transportSt));
                    break;
                }

                if ((monotonicAccumMs_ - attemptStartedAccumMs_) >= static_cast<uint64_t>(config_.retry.connectTimeoutMs)) {
                    wifi_.abortAttempt(wifi_.context, status_.currentAttemptId);
                    enterWifiBackoff(WifiFailureReason::ConnectTimeout);
                }
                break;
            }
            case WifiState::Connected: {
                uint32_t reportedAttempt = 0u;
                const auto transportSt = wifi_.pollStatus(wifi_.context, status_.currentAttemptId, reportedAttempt);
                if (reportedAttempt != status_.currentAttemptId) {
                    ++status_.staleCallbackCount;
                    break;
                }
                const uint32_t ip = (transportSt == WifiTransportStatus::Connected)
                    ? wifi_.readIpv4(wifi_.context)
                    : 0u;
                if (transportSt != WifiTransportStatus::Connected || ip == 0u) {
                    ++status_.disconnectCount;
                    wifi_.abortAttempt(wifi_.context, status_.currentAttemptId);
                    enterWifiBackoff(transportSt != WifiTransportStatus::Connected
                                         ? WifiFailureReason::LinkLost
                                         : WifiFailureReason::MissingIp);
                    break;
                }
                status_.ipv4 = ip;

                const uint32_t midElapsedUs = clock_.nowUs(clock_.context) - startedUs;
                if (midElapsedUs <= config_.retry.maxTickDurationUs) {
                    stepNtp(allowNetworkIo, res.timeSyncedThisTick);
                }
                break;
            }
            case WifiState::Uninitialized:
            case WifiState::ConfigInvalid:
                break;
        }
    }

    updateStaleFlag();
    status_.blynkConnected = false;

    const uint32_t elapsedUs = clock_.nowUs(clock_.context) - startedUs;
    status_.lastTickDurationUs = elapsedUs;
    status_.lastTickOverrun = (elapsedUs > config_.retry.maxTickDurationUs);
    res.elapsedUs = elapsedUs;
    res.wifiTransitioned = (status_.wifiState != priorWifi);
    res.timingOverrun = status_.lastTickOverrun;
    if (status_.lastTickOverrun) {
        ++status_.timingOverrunCount;
        res.error = NetworkError::TimingOverrun;
    }
    return res;
}

void NetworkTimeService::requestDisconnect() {
    if (!initialized_) {
        return;
    }
    stopActiveNtp();
    if (wifi_.bound() &&
        (status_.wifiState == WifiState::Connecting || status_.wifiState == WifiState::Connected)) {
        wifi_.abortAttempt(wifi_.context, status_.currentAttemptId);
    }
    autoConnectEnabled_ = false;
    status_.wifiConnected = false;
    status_.hasValidIp = false;
    status_.ipv4 = 0u;
    status_.internetStatus = InternetReachability::Unknown;
    status_.consecutiveWifiFailures = 0u;
    status_.currentBackoffMs = 0u;
    status_.consecutiveNtpFailures = 0u;
    currentNtpBackoffMs_ = 0u;
    ntpBackoffActive_ = false;
    status_.wifiState = WifiState::Disconnected;
}

void NetworkTimeService::requestReconnect() {
    if (!initialized_) {
        return;
    }
    autoConnectEnabled_ = true;
}

NetworkStatusSnapshot NetworkTimeService::status() const {
    NetworkStatusSnapshot snap = status_;
    if (initialized_ && hasValidWallClock_ && clock_.bound()) {
        const uint32_t since = clock_.nowMs(clock_.context) - lastSampledMs_;
        if (since <= kHalfU32) {
            const uint64_t curAccum = monotonicAccumMs_ + static_cast<uint64_t>(since);
            snap.syncAgeMs = curAccum >= anchorAccumMs_ ? (curAccum - anchorAccumMs_) : 0u;
            snap.syncStale = snap.syncAgeMs > static_cast<uint64_t>(config_.ntp.maxSyncAgeMs);
            snap.ntpSynchronized = snap.wallClockValid && !snap.syncStale;
            if (snap.timeState != TimeSyncState::SyncRequested) {
                snap.timeState = snap.syncStale ? TimeSyncState::SyncStale : TimeSyncState::Synchronized;
            }
        }
    }
    return snap;
}

bool NetworkTimeService::isNtpSynchronized() const {
    return status().ntpSynchronized;
}

NetworkError NetworkTimeService::resolveEventTimestamp(uint32_t eventUptimeMs,
                                                       ResolvedTimestamp& outTimestamp) const {
    outTimestamp = {};
    if (!initialized_ || !clock_.bound()) {
        return NetworkError::NotInitialized;
    }

    const uint32_t nowMs = clock_.nowMs(clock_.context);
    const uint32_t sinceLastTick = nowMs - lastSampledMs_;
    if (sinceLastTick > kHalfU32) {
        return NetworkError::InvalidEventTime;
    }
    const uint64_t currentAccumMs = monotonicAccumMs_ + static_cast<uint64_t>(sinceLastTick);

    const uint32_t eventAgeMs = nowMs - eventUptimeMs;
    if (eventAgeMs > kHalfU32) {
        return NetworkError::InvalidEventTime;
    }

    outTimestamp.eventUptimeMs = eventUptimeMs;
    outTimestamp.wifiConnected = status_.wifiConnected;

    // Event occurred before service begin() or before first valid NTP sync -> honest UptimeOnly.
    if (!hasValidWallClock_ || static_cast<uint64_t>(eventAgeMs) > currentAccumMs) {
        outTimestamp.source = TimestampSource::UptimeOnly;
        return NetworkError::Ok;
    }

    const uint64_t eventAccumMs = currentAccumMs - static_cast<uint64_t>(eventAgeMs);
    int64_t eventUtcSec = 0;
    uint64_t eventSyncAgeMs = 0u;
    if (eventAccumMs >= anchorAccumMs_) {
        eventSyncAgeMs = eventAccumMs - anchorAccumMs_;
        eventUtcSec = anchorEpochUtcSec_ + static_cast<int64_t>((eventSyncAgeMs + anchorEpochFractionMs_) / 1000ULL);
    } else if (hasPrevAnchor_ && eventAccumMs >= prevAnchorAccumMs_ && eventAccumMs < prevAnchorEndAccumMs_) {
        eventSyncAgeMs = eventAccumMs - prevAnchorAccumMs_;
        eventUtcSec = prevAnchorEpochUtcSec_ +
            static_cast<int64_t>((eventSyncAgeMs + prevAnchorEpochFractionMs_) / 1000ULL);
    } else {
        // Event predates first sync or retained anchor window: never backfill/fabricate wall-clock.
        outTimestamp.source = TimestampSource::UptimeOnly;
        return NetworkError::Ok;
    }

    if (!formatUtcIso8601(eventUtcSec, outTimestamp.utcIso8601) ||
        !formatLocalIso(eventUtcSec, config_.timezone, outTimestamp.localIso)) {
        outTimestamp.utcIso8601[0] = '\0';
        outTimestamp.localIso[0] = '\0';
        outTimestamp.source = TimestampSource::UptimeOnly;
        return NetworkError::Ok;
    }

    outTimestamp.utcEpochSec = eventUtcSec;
    outTimestamp.syncAgeMs = eventSyncAgeMs;
    outTimestamp.syncStale = eventSyncAgeMs > static_cast<uint64_t>(config_.ntp.maxSyncAgeMs);
    outTimestamp.source = (status_.wifiConnected &&
                           !outTimestamp.syncStale &&
                           status_.internetStatus == InternetReachability::NtpReachable)
        ? TimestampSource::WallClockUtcSynced
        : TimestampSource::WallClockHoldover;
    return NetworkError::Ok;
}

NetworkError NetworkTimeService::stampEventRecord(const application::SortingEventRecord& event,
                                                  StampedEventRecord& outStamped) const {
    static_assert(sizeof(models::SortingRecord::timestampIso) == sizeof(ResolvedTimestamp::localIso),
                  "SortingRecord::timestampIso and ResolvedTimestamp::localIso sizes must match");
    outStamped = {};
    if (!initialized_) {
        return NetworkError::NotInitialized;
    }
    if (application::validateEventRecord(event) != application::EventLogError::Ok) {
        return NetworkError::InvalidEventRecord;
    }

    ResolvedTimestamp ts{};
    const auto err = resolveEventTimestamp(event.record.uptimeMs, ts);
    if (err != NetworkError::Ok) {
        return err;
    }

    outStamped.stage11Event = event;
    outStamped.stampedRecord = event.record;
    std::memcpy(outStamped.stampedRecord.timestampIso, ts.localIso, sizeof(outStamped.stampedRecord.timestampIso));
    outStamped.timestamp = ts;
    return NetworkError::Ok;
}

}  // namespace orange_sorter::cloud
