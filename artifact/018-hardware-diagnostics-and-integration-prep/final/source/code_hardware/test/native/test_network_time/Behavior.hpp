#pragma once

#include <cstring>
#include <limits>
#include <unity.h>

#include "Oracle.hpp"

namespace network_time_test {

inline void test_config_validation_rejects_missing_placeholders_invalid_ranges_and_accepts_open_network() {
    // 1. Valid normal config and open Wokwi-GUEST config pass.
    const auto base = makeValidConfig();
    TEST_ASSERT_TRUE(validateNetworkTimeConfig(base));

    auto wokwi = makeValidConfig("Wokwi-GUEST", "");
    wokwi.credentials.channel = 6u;
    TEST_ASSERT_TRUE(validateNetworkTimeConfig(wokwi));

    auto nullPass = makeValidConfig("OpenAP", nullptr);
    TEST_ASSERT_TRUE(validateNetworkTimeConfig(nullPass));

    // 2. Reject missing/placeholder/overlong/control-char credentials.
    {
        auto c = base; c.credentials.ssid = nullptr;
        TEST_ASSERT_FALSE(validateNetworkTimeConfig(c));
    }
    {
        auto c = base; c.credentials.ssid = "";
        TEST_ASSERT_FALSE(validateNetworkTimeConfig(c));
    }
    {
        auto c = base; c.credentials.ssid = "REPLACE_WITH_WIFI_SSID";
        TEST_ASSERT_FALSE(validateNetworkTimeConfig(c));
    }
    {
        auto c = base; c.credentials.password = "REPLACE_WITH_WIFI_PASSWORD";
        TEST_ASSERT_FALSE(validateNetworkTimeConfig(c));
    }
    {
        auto c = base; c.credentials.ssid = "123456789012345678901234567890123";  // 33 chars > 32
        TEST_ASSERT_FALSE(validateNetworkTimeConfig(c));
    }
    {
        auto c = base;
        c.credentials.password = "12345678901234567890123456789012345678901234567890123456789012345";  // 65 > 64
        TEST_ASSERT_FALSE(validateNetworkTimeConfig(c));
    }
    {
        auto c = base; c.credentials.ssid = "bad\nssid";
        TEST_ASSERT_FALSE(validateNetworkTimeConfig(c));
    }
    {
        auto c = base; c.credentials.channel = 14u;
        TEST_ASSERT_FALSE(validateNetworkTimeConfig(c));
    }

    // 3. Reject invalid retry / Option A timing budget (> 4,000 us forbidden!).
    {
        auto c = base; c.retry.connectTimeoutMs = 0u;
        TEST_ASSERT_FALSE(validateNetworkTimeConfig(c));
    }
    {
        auto c = base; c.retry.initialBackoffMs = 0u;
        TEST_ASSERT_FALSE(validateNetworkTimeConfig(c));
    }
    {
        auto c = base; c.retry.maxBackoffMs = c.retry.initialBackoffMs - 1u;
        TEST_ASSERT_FALSE(validateNetworkTimeConfig(c));
    }
    {
        auto c = base; c.retry.maxTickDurationUs = 0u;
        TEST_ASSERT_FALSE(validateNetworkTimeConfig(c));
    }
    {
        // Network operations MUST NOT claim 8,000 us acquisition fault allowance!
        auto c = base; c.retry.maxTickDurationUs = 4'001u;
        TEST_ASSERT_FALSE(validateNetworkTimeConfig(c));
    }

    // 4. Reject invalid NTP & timezone configs.
    {
        auto c = base; c.ntp.primaryServer = nullptr;
        TEST_ASSERT_FALSE(validateNetworkTimeConfig(c));
    }
    {
        auto c = base; c.ntp.primaryServer = "";
        TEST_ASSERT_FALSE(validateNetworkTimeConfig(c));
    }
    {
        auto c = base; c.ntp.syncTimeoutMs = 0u;
        TEST_ASSERT_FALSE(validateNetworkTimeConfig(c));
    }
    {
        auto c = base; c.ntp.resyncIntervalMs = 0u;
        TEST_ASSERT_FALSE(validateNetworkTimeConfig(c));
    }
    {
        auto c = base; c.ntp.maxSyncAgeMs = c.ntp.resyncIntervalMs - 1u;
        TEST_ASSERT_FALSE(validateNetworkTimeConfig(c));
    }
    {
        auto c = base; c.timezone.utcOffsetSec = 15 * 3600;
        TEST_ASSERT_FALSE(validateNetworkTimeConfig(c));
    }
    {
        auto c = base; c.timezone.utcOffsetSec = -13 * 3600;
        TEST_ASSERT_FALSE(validateNetworkTimeConfig(c));
    }

    // 5. Unbound ports & invalid config on begin() fail closed.
    VirtualClock clk;
    FakeWifiTransport wifi{&clk};
    FakeNtpTransport ntp{&clk};

    NetworkTimeService unboundClock(MonotonicClockPort{}, wifi.port(), ntp.port());
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(NetworkError::TransportUnbound),
                            static_cast<uint8_t>(unboundClock.begin(base)));
    NetworkTimeService unboundWifi(clk.port(), WifiTransportPort{}, ntp.port());
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(NetworkError::TransportUnbound),
                            static_cast<uint8_t>(unboundWifi.begin(base)));
    NetworkTimeService unboundNtp(clk.port(), wifi.port(), NtpTransportPort{});
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(NetworkError::TransportUnbound),
                            static_cast<uint8_t>(unboundNtp.begin(base)));

    NetworkTimeService svc(clk.port(), wifi.port(), ntp.port());
    auto bad = base;
    bad.credentials.ssid = "REPLACE_WITH_WIFI_SSID";
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(NetworkError::InvalidConfig),
                            static_cast<uint8_t>(svc.begin(bad)));
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(WifiState::ConfigInvalid),
                            static_cast<uint8_t>(svc.status().wifiState));
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(WifiFailureReason::MissingOrInvalidConfig),
                            static_cast<uint8_t>(svc.status().lastWifiFailure));
    TEST_ASSERT_EQUAL_UINT(0u, wifi.beginCalls);
    assertSnapshotInvariants(svc.status());
}

inline void test_calendar_formatting_utc_and_wib_against_posix_oracle() {
    // Reject invalid epochs.
    TEST_ASSERT_FALSE(isValidEpochUtcSec(0));
    TEST_ASSERT_FALSE(isValidEpochUtcSec(-100));
    TEST_ASSERT_FALSE(isValidEpochUtcSec(kMinValidEpochUtcSec - 1));
    TEST_ASSERT_FALSE(isValidEpochUtcSec(kMaxValidEpochUtcSec));

    char buf[24];
    std::strcpy(buf, "STALE_TIME");
    TEST_ASSERT_FALSE(formatUtcIso8601(0, buf));
    TEST_ASSERT_EQUAL_CHAR('\0', buf[0]);

    const TimezoneConfig wib{7 * 3600, 0};
    const TimezoneConfig est{-5 * 3600, 0};
    const int64_t epochs[] = {
        1704067200LL,  // 2024-01-01T00:00:00Z (min boundary)
        1709249400LL,  // 2024-02-29T23:30:00Z -> 2024-03-01 06:30:00 WIB (leap year!)
        1740762000LL,  // 2025-02-28T17:00:00Z -> 2025-03-01 00:00:00 WIB (non-leap!)
        1798740930LL,  // 2026-12-31T18:15:30Z -> 2027-01-01 01:15:30 WIB (year rollover!)
        1835481599LL,  // 2028-02-29T23:59:59Z (leap year!)
        4102444799LL,  // 2099-12-31T23:59:59Z (max boundary!)
    };

    for (int64_t ep : epochs) {
        TEST_ASSERT_TRUE(isValidEpochUtcSec(ep));
        TEST_ASSERT_TRUE(formatUtcIso8601(ep, buf));
        TEST_ASSERT_EQUAL_STRING(referenceFormatUtc(ep).c_str(), buf);

        TEST_ASSERT_TRUE(formatLocalIso(ep, wib, buf));
        TEST_ASSERT_EQUAL_STRING(referenceFormatLocal(ep, 7 * 3600).c_str(), buf);

        TEST_ASSERT_TRUE(formatLocalIso(ep, est, buf));
        TEST_ASSERT_EQUAL_STRING(referenceFormatLocal(ep, -5 * 3600).c_str(), buf);
    }
}

inline void test_wifi_initial_connect_ip_requirement_timeout_and_bounded_backoff() {
    VirtualClock clk;
    clk.setMs(1'000u);
    FakeWifiTransport wifi{&clk};
    FakeNtpTransport ntp{&clk};
    NetworkTimeService svc(clk.port(), wifi.port(), ntp.port());
    const auto cfg = makeValidConfig();

    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(NetworkError::Ok),
                            static_cast<uint8_t>(svc.begin(cfg)));
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(WifiState::Disconnected),
                            static_cast<uint8_t>(svc.status().wifiState));
    TEST_ASSERT_EQUAL_UINT(0u, wifi.beginCalls);

    // Tick 1: starts initial connection (attempt 1).
    auto t = svc.tick(true);
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(NetworkError::Ok), static_cast<uint8_t>(t.error));
    TEST_ASSERT_TRUE(t.wifiTransitioned);
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(WifiState::Connecting),
                            static_cast<uint8_t>(svc.status().wifiState));
    TEST_ASSERT_EQUAL_UINT(1u, wifi.beginCalls);

    // Stale attempt callback (wrong attemptId) MUST be ignored!
    wifi.status = WifiTransportStatus::AuthFailed;
    wifi.overrideAttemptId = 999u;
    clk.advanceMs(500u);
    svc.tick(true);
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(WifiState::Connecting),
                            static_cast<uint8_t>(svc.status().wifiState));
    TEST_ASSERT_EQUAL_UINT32(1u, svc.status().staleCallbackCount);
    wifi.overrideAttemptId.reset();

    // Connected WITHOUT valid IP (ipv4 == 0) MUST stay Connecting!
    wifi.status = WifiTransportStatus::Connected;
    wifi.ipv4 = 0u;
    clk.advanceMs(500u);
    svc.tick(true);
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(WifiState::Connecting),
                            static_cast<uint8_t>(svc.status().wifiState));
    TEST_ASSERT_FALSE(svc.isWifiConnected());

    // Just before connectTimeoutMs (9,999 ms elapsed) -> still Connecting.
    clk.setMs(1'000u + 9'999u);
    svc.tick(true);
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(WifiState::Connecting),
                            static_cast<uint8_t>(svc.status().wifiState));

    // Exact connectTimeoutMs -> aborts attempt and enters BackoffWait (15 s).
    clk.advanceMs(1u);
    t = svc.tick(true);
    TEST_ASSERT_TRUE(t.wifiTransitioned);
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(WifiState::BackoffWait),
                            static_cast<uint8_t>(svc.status().wifiState));
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(WifiFailureReason::ConnectTimeout),
                            static_cast<uint8_t>(svc.status().lastWifiFailure));
    TEST_ASSERT_EQUAL_UINT(1u, wifi.abortCalls);
    TEST_ASSERT_EQUAL_UINT32(referenceExpectedBackoffMs(15'000u, 60'000u, 1u), svc.status().currentBackoffMs);

    // Polling 100 times during backoff MUST NOT issue any reconnect!
    for (unsigned i = 0; i < 100u; ++i) {
        clk.advanceMs(100u);
        svc.tick(true);
    }
    TEST_ASSERT_EQUAL_UINT(1u, wifi.beginCalls);  // Still 1! Zero busy reconnect!

    // Advance to exact end of 15 s backoff -> attempt 2 starts, then AuthFailed -> 30 s backoff.
    clk.advanceMs(5'000u);
    wifi.status = WifiTransportStatus::InProgress;
    svc.tick(true);
    TEST_ASSERT_EQUAL_UINT(2u, wifi.beginCalls);
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(WifiState::Connecting),
                            static_cast<uint8_t>(svc.status().wifiState));

    wifi.status = WifiTransportStatus::AuthFailed;
    clk.advanceMs(200u);
    svc.tick(true);
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(WifiState::BackoffWait),
                            static_cast<uint8_t>(svc.status().wifiState));
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(WifiFailureReason::AuthFailed),
                            static_cast<uint8_t>(svc.status().lastWifiFailure));
    TEST_ASSERT_EQUAL_UINT32(referenceExpectedBackoffMs(15'000u, 60'000u, 2u), svc.status().currentBackoffMs);

    // Attempt 3 after 30 s -> NoApFound -> 60 s backoff (capped).
    clk.advanceMs(30'000u);
    wifi.status = WifiTransportStatus::InProgress;
    svc.tick(true);
    TEST_ASSERT_EQUAL_UINT(3u, wifi.beginCalls);
    wifi.status = WifiTransportStatus::NoApFound;
    clk.advanceMs(200u);
    svc.tick(true);
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(WifiFailureReason::NoApFound),
                            static_cast<uint8_t>(svc.status().lastWifiFailure));
    TEST_ASSERT_EQUAL_UINT32(referenceExpectedBackoffMs(15'000u, 60'000u, 3u), svc.status().currentBackoffMs);

    // Attempt 4 after 60 s -> beginConnect returns false -> stays capped at 60 s.
    clk.advanceMs(60'000u);
    wifi.acceptBegin = false;
    svc.tick(true);
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(WifiState::BackoffWait),
                            static_cast<uint8_t>(svc.status().wifiState));
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(WifiFailureReason::TransportError),
                            static_cast<uint8_t>(svc.status().lastWifiFailure));
    TEST_ASSERT_EQUAL_UINT32(60'000u, svc.status().currentBackoffMs);

    // Attempt 5 after 60 s -> succeeds with valid IP -> Connected, consecutive failures reset to 0!
    clk.advanceMs(60'000u);
    wifi.acceptBegin = true;
    wifi.status = WifiTransportStatus::InProgress;
    svc.tick(true);
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(WifiState::Connecting),
                            static_cast<uint8_t>(svc.status().wifiState));

    wifi.status = WifiTransportStatus::Connected;
    wifi.ipv4 = 0xC0A80164u;  // 192.168.1.100
    clk.advanceMs(300u);
    svc.tick(true);
    const auto st = svc.status();
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(WifiState::Connected), static_cast<uint8_t>(st.wifiState));
    TEST_ASSERT_TRUE(st.wifiConnected);
    TEST_ASSERT_TRUE(st.hasValidIp);
    TEST_ASSERT_EQUAL_UINT32(0xC0A80164u, st.ipv4);
    TEST_ASSERT_EQUAL_UINT32(0u, st.consecutiveWifiFailures);
    TEST_ASSERT_EQUAL_UINT32(0u, st.currentBackoffMs);
    // WiFi connected != Internet reachable / NTP synchronized / Blynk connected!
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(InternetReachability::Unknown),
                            static_cast<uint8_t>(st.internetStatus));
    TEST_ASSERT_FALSE(st.ntpSynchronized);
    TEST_ASSERT_FALSE(st.blynkConnected);
    assertSnapshotInvariants(st);
}

inline void test_ntp_unavailable_invalid_epoch_valid_sync_resync_and_clock_corrections() {
    VirtualClock clk;
    clk.setMs(1'000u);
    FakeWifiTransport wifi{&clk};
    FakeNtpTransport ntp{&clk};
    NetworkTimeService svc(clk.port(), wifi.port(), ntp.port());
    const auto cfg = makeValidConfig();

    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(NetworkError::Ok), static_cast<uint8_t>(svc.begin(cfg)));
    // Connect WiFi.
    svc.tick(true);
    wifi.status = WifiTransportStatus::Connected;
    wifi.ipv4 = 0x0A000002u;
    clk.advanceMs(100u);
    svc.tick(true);
    TEST_ASSERT_TRUE(svc.isWifiConnected());

    // Next tick starts NTP sync request.
    clk.advanceMs(50u);
    svc.tick(true);
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(TimeSyncState::SyncRequested),
                            static_cast<uint8_t>(svc.status().timeState));
    TEST_ASSERT_EQUAL_UINT(1u, ntp.startCalls);

    // WiFi connected but NTP unavailable -> times out after syncTimeoutMs (5 s).
    clk.advanceMs(5'000u);
    svc.tick(true);
    TEST_ASSERT_TRUE(svc.isWifiConnected());
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(InternetReachability::NtpUnreachable),
                            static_cast<uint8_t>(svc.status().internetStatus));
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(TimeSyncState::Unsynchronized),
                            static_cast<uint8_t>(svc.status().timeState));
    TEST_ASSERT_FALSE(svc.isWallClockValid());
    TEST_ASSERT_EQUAL_UINT(1u, ntp.stopCalls);

    // Bounded NTP retry backoff (10 s): zero retries before 10 s elapse.
    clk.advanceMs(9'000u);
    svc.tick(true);
    TEST_ASSERT_EQUAL_UINT(1u, ntp.startCalls);

    // After 10 s backoff -> NTP request #2 starts.
    clk.advanceMs(1'000u);
    svc.tick(true);
    TEST_ASSERT_EQUAL_UINT(2u, ntp.startCalls);

    // Invalid epoch (0 and 2020) rejected without making wall-clock valid.
    ntp.hasResponse = true;
    ntp.responseEpochUtcSec = 0;
    ntp.responseSyncSeq = 1u;
    clk.advanceMs(100u);
    svc.tick(true);
    TEST_ASSERT_FALSE(svc.isWallClockValid());
    TEST_ASSERT_EQUAL_UINT32(1u, svc.status().invalidEpochCount);

    ntp.responseEpochUtcSec = 1577836800LL;  // 2020-01-01 (< 2024)
    ntp.responseSyncSeq = 2u;
    clk.advanceMs(100u);
    svc.tick(true);
    TEST_ASSERT_FALSE(svc.isWallClockValid());
    TEST_ASSERT_EQUAL_UINT32(2u, svc.status().invalidEpochCount);

    // Valid epoch arrives (2026-12-13T12:00:00Z = 1797163200).
    constexpr int64_t kSync1Epoch = 1797163200LL;
    ntp.responseEpochUtcSec = kSync1Epoch;
    ntp.responseSyncSeq = 3u;
    clk.advanceMs(100u);
    const auto syncedTick = svc.tick(true);
    TEST_ASSERT_TRUE(syncedTick.timeSyncedThisTick);
    TEST_ASSERT_TRUE(svc.isWallClockValid());
    TEST_ASSERT_TRUE(svc.isNtpSynchronized());
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(InternetReachability::NtpReachable),
                            static_cast<uint8_t>(svc.status().internetStatus));
    TEST_ASSERT_EQUAL_UINT32(1u, svc.status().syncCount);
    TEST_ASSERT_EQUAL_INT64(0, svc.status().lastClockCorrectionSec);

    // Capture event A at +10 s after sync #1, and stamp it immediately (immutable snapshot).
    clk.advanceMs(10'000u);
    const uint32_t eventATimeMs = clk.nowMs();
    SortingEventRecord rawA{};
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(EventLogError::Ok),
                            static_cast<uint8_t>(mapOutcomeToEventRecord(
                                event_log_test::makeValidSuccessOutcome(1u, 1u, eventATimeMs), rawA)));
    StampedEventRecord stampedA{};
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(NetworkError::Ok),
                            static_cast<uint8_t>(svc.stampEventRecord(rawA, stampedA)));
    TEST_ASSERT_EQUAL_STRING(referenceFormatUtc(kSync1Epoch + 10).c_str(), stampedA.timestamp.utcIso8601);
    TEST_ASSERT_EQUAL_STRING(referenceFormatLocal(kSync1Epoch + 10, 7 * 3600).c_str(),
                             stampedA.stampedRecord.timestampIso);
    // Stage 11 compatibility: stage11Event still passes Stage 11 validateEventRecord!
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(EventLogError::Ok),
                            static_cast<uint8_t>(validateEventRecord(stampedA.stage11Event)));

    // Record an unstamped event B at +55 s (5 s before periodic resync at +60 s).
    clk.advanceMs(45'000u);
    const uint32_t eventBTimeMs = clk.nowMs();

    // Advance 5 s -> resync interval (60 s) reached -> NTP request #3 starts.
    clk.advanceMs(5'000u);
    ntp.hasResponse = false;
    svc.tick(true);
    TEST_ASSERT_EQUAL_UINT(3u, ntp.startCalls);

    // Stale syncSeq (replaying 3u) is ignored!
    ntp.hasResponse = true;
    ntp.responseSyncSeq = 3u;
    ntp.responseEpochUtcSec = kSync1Epoch + 500;
    clk.advanceMs(50u);
    svc.tick(true);
    TEST_ASSERT_EQUAL_UINT32(1u, svc.status().syncCount);
    TEST_ASSERT_EQUAL_UINT32(1u, svc.status().staleCallbackCount);

    // Forward wall-clock correction (+45 s ahead of projected kSync1Epoch + 60 s).
    ntp.responseSyncSeq = 4u;
    ntp.responseEpochUtcSec = kSync1Epoch + 60 + 45;
    clk.advanceMs(50u);  // total +60,100 ms -> projected +60 s
    svc.tick(true);
    TEST_ASSERT_EQUAL_UINT32(2u, svc.status().syncCount);
    TEST_ASSERT_EQUAL_INT64(45, svc.status().lastClockCorrectionSec);
    TEST_ASSERT_EQUAL_UINT32(1u, svc.status().clockAdjustmentCount);

    // Event B (which occurred at +55 s BEFORE the +45 s forward jump) resolves via prevAnchor -> kSync1Epoch + 55!
    ResolvedTimestamp tsB{};
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(NetworkError::Ok),
                            static_cast<uint8_t>(svc.resolveEventTimestamp(eventBTimeMs, tsB)));
    TEST_ASSERT_EQUAL_INT64(kSync1Epoch + 55, tsB.utcEpochSec);

    // Next resync (+60 s later): backward wall-clock correction (-30 s).
    clk.advanceMs(60'000u);
    ntp.hasResponse = false;
    svc.tick(true);
    TEST_ASSERT_EQUAL_UINT(4u, ntp.startCalls);

    ntp.hasResponse = true;
    ntp.responseSyncSeq = 5u;
    ntp.responseEpochUtcSec = (kSync1Epoch + 105) + 60 - 30;
    clk.advanceMs(100u);
    svc.tick(true);
    TEST_ASSERT_EQUAL_UINT32(3u, svc.status().syncCount);
    TEST_ASSERT_EQUAL_INT64(-30, svc.status().lastClockCorrectionSec);
    TEST_ASSERT_EQUAL_UINT32(2u, svc.status().clockAdjustmentCount);
    // Already-stamped Event A remains 100% immutable!
    TEST_ASSERT_EQUAL_STRING(referenceFormatUtc(kSync1Epoch + 10).c_str(), stampedA.timestamp.utcIso8601);
    assertSnapshotInvariants(svc.status());
}

inline void test_disconnect_holdover_sync_stale_uptime_fallback_and_anti_backfill() {
    VirtualClock clk;
    clk.setMs(1'000u);
    FakeWifiTransport wifi{&clk};
    FakeNtpTransport ntp{&clk};
    NetworkTimeService svc(clk.port(), wifi.port(), ntp.port());
    auto cfg = makeValidConfig();
    cfg.ntp.resyncIntervalMs = 60'000u;
    cfg.ntp.maxSyncAgeMs = 120'000u;

    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(NetworkError::Ok), static_cast<uint8_t>(svc.begin(cfg)));

    // 1. Pre-sync offline event at t=5,000 ms -> UptimeOnly fallback.
    clk.setMs(5'000u);
    const uint32_t preSyncEventMs = clk.nowMs();
    ResolvedTimestamp tsPre{};
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(NetworkError::Ok),
                            static_cast<uint8_t>(svc.resolveEventTimestamp(preSyncEventMs, tsPre)));
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(TimestampSource::UptimeOnly), static_cast<uint8_t>(tsPre.source));
    TEST_ASSERT_EQUAL_CHAR('\0', tsPre.utcIso8601[0]);
    TEST_ASSERT_EQUAL_CHAR('\0', tsPre.localIso[0]);

    // 2. Connect & sync NTP at t=20,000 ms.
    clk.setMs(19'000u);
    svc.tick(true);
    wifi.status = WifiTransportStatus::Connected;
    wifi.ipv4 = 0xC0A80010u;
    clk.advanceMs(500u);
    svc.tick(true);
    clk.advanceMs(250u);
    svc.tick(true);
    ntp.hasResponse = true;
    ntp.responseEpochUtcSec = 1797163200LL;
    ntp.responseSyncSeq = 1u;
    clk.advanceMs(250u);
    svc.tick(true);
    TEST_ASSERT_TRUE(svc.isNtpSynchronized());

    // Anti-backfill: preSyncEventMs (5,000 ms < firstSync 20,000 ms) MUST STILL be UptimeOnly!
    ResolvedTimestamp tsPreAfterSync{};
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(NetworkError::Ok),
                            static_cast<uint8_t>(svc.resolveEventTimestamp(preSyncEventMs, tsPreAfterSync)));
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(TimestampSource::UptimeOnly),
                            static_cast<uint8_t>(tsPreAfterSync.source));
    TEST_ASSERT_EQUAL_CHAR('\0', tsPreAfterSync.localIso[0]);

    // 3. WiFi disconnects at t=30,000 ms: wall-clock MUST remain valid in Holdover!
    clk.setMs(30'000u);
    wifi.status = WifiTransportStatus::Disconnected;
    wifi.ipv4 = 0u;
    svc.tick(true);
    TEST_ASSERT_FALSE(svc.isWifiConnected());
    TEST_ASSERT_TRUE(svc.isWallClockValid());
    TEST_ASSERT_TRUE(svc.isNtpSynchronized());  // Not stale yet (age = 10 s <= 120 s)
    TEST_ASSERT_EQUAL_UINT32(1u, svc.status().disconnectCount);

    // Event at t=90,000 ms while offline -> WallClockHoldover (+70 s from sync).
    clk.setMs(90'000u);
    ResolvedTimestamp tsHoldover{};
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(NetworkError::Ok),
                            static_cast<uint8_t>(svc.resolveEventTimestamp(90'000u, tsHoldover)));
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(TimestampSource::WallClockHoldover),
                            static_cast<uint8_t>(tsHoldover.source));
    TEST_ASSERT_FALSE(tsHoldover.wifiConnected);
    TEST_ASSERT_FALSE(tsHoldover.syncStale);
    TEST_ASSERT_EQUAL_INT64(1797163270LL, tsHoldover.utcEpochSec);

    // 4. Long offline beyond maxSyncAgeMs (120 s): becomes SyncStale (wallClockValid still true, ntpSynchronized false!).
    clk.setMs(141'000u);  // 121 s since sync at 20,000 ms
    svc.tick(false);
    TEST_ASSERT_FALSE(svc.isNtpSynchronized());
    const auto stStale = svc.status();
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(TimeSyncState::SyncStale), static_cast<uint8_t>(stStale.timeState));
    TEST_ASSERT_TRUE(stStale.wallClockValid);
    TEST_ASSERT_TRUE(stStale.syncStale);
    TEST_ASSERT_FALSE(stStale.ntpSynchronized);

    ResolvedTimestamp tsStale{};
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(NetworkError::Ok),
                            static_cast<uint8_t>(svc.resolveEventTimestamp(141'000u, tsStale)));
    TEST_ASSERT_TRUE(tsStale.syncStale);
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(TimestampSource::WallClockHoldover),
                            static_cast<uint8_t>(tsStale.source));

    // Future event timestamp rejected; invalid SortingEventRecord rejected.
    ResolvedTimestamp tsBad{};
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(NetworkError::InvalidEventTime),
                            static_cast<uint8_t>(svc.resolveEventTimestamp(clk.nowMs() + 100u, tsBad)));
    StampedEventRecord badStamped{};
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(NetworkError::InvalidEventRecord),
                            static_cast<uint8_t>(svc.stampEventRecord(SortingEventRecord{}, badStamped)));

    // 5. Reconnect, drop WiFi mid-SyncRequested (verifies stopSync called!), then reconnect & resync cleanly.
    clk.advanceMs(15'000u);
    wifi.status = WifiTransportStatus::InProgress;
    svc.tick(true);
    wifi.status = WifiTransportStatus::Connected;
    wifi.ipv4 = 0xC0A80010u;
    clk.advanceMs(200u);
    svc.tick(true);
    ntp.hasResponse = false;
    clk.advanceMs(100u);
    svc.tick(true);
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(TimeSyncState::SyncRequested),
                            static_cast<uint8_t>(svc.status().timeState));
    const unsigned stopsBeforeDrop = ntp.stopCalls;
    wifi.status = WifiTransportStatus::Disconnected;
    wifi.ipv4 = 0u;
    clk.advanceMs(100u);
    svc.tick(true);
    TEST_ASSERT_EQUAL_UINT(stopsBeforeDrop + 1u, ntp.stopCalls);
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(TimeSyncState::SyncStale),
                            static_cast<uint8_t>(svc.status().timeState));

    // Reconnect again after 15 s backoff and complete fresh NTP sync -> clears SyncStale.
    clk.advanceMs(15'000u);
    wifi.status = WifiTransportStatus::InProgress;
    svc.tick(true);
    wifi.status = WifiTransportStatus::Connected;
    wifi.ipv4 = 0xC0A80010u;
    clk.advanceMs(200u);
    svc.tick(true);
    ntp.hasResponse = false;
    clk.advanceMs(100u);
    svc.tick(true);
    ntp.hasResponse = true;
    ntp.responseEpochUtcSec = 1797163355LL;
    ntp.responseSyncSeq = 2u;
    clk.advanceMs(100u);
    svc.tick(true);
    TEST_ASSERT_TRUE(svc.isNtpSynchronized());
    TEST_ASSERT_FALSE(svc.status().syncStale);
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(TimeSyncState::Synchronized),
                            static_cast<uint8_t>(svc.status().timeState));
    assertSnapshotInvariants(svc.status());
}

inline void test_monotonic_uint32_rollover_preserves_backoff_timeouts_and_wall_clock() {
    VirtualClock clk;
    constexpr uint32_t kStart = std::numeric_limits<uint32_t>::max() - 5'000u;
    clk.setMs(kStart);
    FakeWifiTransport wifi{&clk};
    FakeNtpTransport ntp{&clk};
    NetworkTimeService svc(clk.port(), wifi.port(), ntp.port());
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(NetworkError::Ok),
                            static_cast<uint8_t>(svc.begin(makeValidConfig())));

    // Connect and sync 2 seconds BEFORE uint32_t rollover.
    svc.tick(true);
    wifi.status = WifiTransportStatus::Connected;
    wifi.ipv4 = 0xC0A80105u;
    clk.advanceMs(1'000u);
    svc.tick(true);
    clk.advanceMs(1'000u);
    svc.tick(true);
    ntp.hasResponse = true;
    ntp.responseEpochUtcSec = 1797163200LL;
    ntp.responseSyncSeq = 1u;
    clk.advanceMs(1'000u);  // kStart + 3,000 ms (2 s before rollover)
    svc.tick(true);
    TEST_ASSERT_TRUE(svc.isNtpSynchronized());

    // WiFi drops 1 s before rollover -> enters 15 s backoff across 0xFFFFFFFF -> 0x00000000!
    clk.advanceMs(1'000u);
    wifi.status = WifiTransportStatus::Disconnected;
    wifi.ipv4 = 0u;
    svc.tick(true);
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(WifiState::BackoffWait),
                            static_cast<uint8_t>(svc.status().wifiState));

    // Advance 14 s across rollover (now past 0): still in BackoffWait, 0 reconnect calls!
    const unsigned beginsBefore = wifi.beginCalls;
    clk.advanceMs(14'000u);
    svc.tick(true);
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(WifiState::BackoffWait),
                            static_cast<uint8_t>(svc.status().wifiState));
    TEST_ASSERT_EQUAL_UINT(beginsBefore, wifi.beginCalls);

    // Advance 1 s (total 15 s backoff elapsed across rollover) -> reconnect starts!
    clk.advanceMs(1'000u);
    wifi.status = WifiTransportStatus::InProgress;
    svc.tick(true);
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(WifiState::Connecting),
                            static_cast<uint8_t>(svc.status().wifiState));
    TEST_ASSERT_EQUAL_UINT(beginsBefore + 1u, wifi.beginCalls);

    // Holdover timestamp after rollover (16 s after sync) is exact!
    ResolvedTimestamp tsPostRoll{};
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(NetworkError::Ok),
                            static_cast<uint8_t>(svc.resolveEventTimestamp(clk.nowMs(), tsPostRoll)));
    TEST_ASSERT_EQUAL_INT64(1797163216LL, tsPostRoll.utcEpochSec);
    assertSnapshotInvariants(svc.status());
}

inline void test_timing_overrun_detection_and_allow_network_io_gating() {
    VirtualClock clk;
    clk.setMs(1'000u);
    FakeWifiTransport wifi{&clk};
    FakeNtpTransport ntp{&clk};
    NetworkTimeService svc(clk.port(), wifi.port(), ntp.port());
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(NetworkError::Ok),
                            static_cast<uint8_t>(svc.begin(makeValidConfig())));

    // 1. When allowNetworkIo == false: zero transport calls issued!
    clk.advanceMs(500u);
    auto rNoIo = svc.tick(false);
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(NetworkError::Ok), static_cast<uint8_t>(rNoIo.error));
    TEST_ASSERT_EQUAL_UINT(0u, wifi.beginCalls);
    TEST_ASSERT_EQUAL_UINT(0u, wifi.pollCalls);
    TEST_ASSERT_EQUAL_UINT(0u, ntp.startCalls);
    TEST_ASSERT_EQUAL_UINT(0u, ntp.pollCalls);

    // 2. Inject timing overrun (4,001 us > Option A healthy 4,000 us) on beginConnect!
    wifi.beginCostUs = 4'001u;
    auto rOv1 = svc.tick(true);
    TEST_ASSERT_TRUE(rOv1.timingOverrun);
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(NetworkError::TimingOverrun), static_cast<uint8_t>(rOv1.error));
    TEST_ASSERT_TRUE(rOv1.elapsedUs > 4'000u);
    TEST_ASSERT_EQUAL_UINT32(1u, svc.status().timingOverrunCount);
    TEST_ASSERT_TRUE(svc.status().lastTickOverrun);

    // 3. Normal tick clears lastTickOverrun while retaining cumulative timingOverrunCount.
    wifi.beginCostUs = 50u;
    wifi.status = WifiTransportStatus::Connected;
    wifi.ipv4 = 0xC0A80109u;
    clk.advanceMs(100u);
    auto rOk = svc.tick(true);
    TEST_ASSERT_FALSE(rOk.timingOverrun);
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(NetworkError::Ok), static_cast<uint8_t>(rOk.error));
    TEST_ASSERT_FALSE(svc.status().lastTickOverrun);
    TEST_ASSERT_EQUAL_UINT32(1u, svc.status().timingOverrunCount);

    // 4. Inject timing overrun on NTP startSync (4,500 us).
    ntp.startCostUs = 4'500u;
    clk.advanceMs(50u);
    auto rOv2 = svc.tick(true);
    TEST_ASSERT_TRUE(rOv2.timingOverrun);
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(NetworkError::TimingOverrun), static_cast<uint8_t>(rOv2.error));
    TEST_ASSERT_EQUAL_UINT32(2u, svc.status().timingOverrunCount);

    // 5. Explicit requestDisconnect stops active NTP and keeps service cleanly Disconnected.
    ntp.startCostUs = 50u;
    svc.requestDisconnect();
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(WifiState::Disconnected),
                            static_cast<uint8_t>(svc.status().wifiState));
    TEST_ASSERT_EQUAL_UINT(1u, ntp.stopCalls);
    TEST_ASSERT_FALSE(svc.isWifiConnected());

    // 6. Reset returns cleanly to Uninitialized.
    svc.reset();
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(WifiState::Uninitialized),
                            static_cast<uint8_t>(svc.status().wifiState));
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(NetworkError::NotInitialized),
                            static_cast<uint8_t>(svc.tick(true).error));
}

inline void test_fixed_seed_2000_step_randomized_fault_injection_against_reference_oracle() {
    uint32_t rng = 0xEC010013u;
    auto nextRand = [&]() -> uint32_t {
        rng ^= rng << 13;
        rng ^= rng >> 17;
        rng ^= rng << 5;
        return rng;
    };

    VirtualClock clk;
    clk.setMs(std::numeric_limits<uint32_t>::max() - 10'000u);  // Cross rollover early
    FakeWifiTransport wifi{&clk};
    FakeNtpTransport ntp{&clk};
    NetworkTimeService svc(clk.port(), wifi.port(), ntp.port());
    auto cfg = makeValidConfig();
    cfg.retry.connectTimeoutMs = 2'000u;
    cfg.retry.initialBackoffMs = 3'000u;
    cfg.retry.maxBackoffMs = 12'000u;
    cfg.ntp.syncTimeoutMs = 1'500u;
    cfg.ntp.resyncIntervalMs = 10'000u;
    cfg.ntp.retryBackoffMs = 2'000u;
    cfg.ntp.maxRetryBackoffMs = 8'000u;
    cfg.ntp.maxSyncAgeMs = 30'000u;

    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(NetworkError::Ok), static_cast<uint8_t>(svc.begin(cfg)));
    ReferenceNetworkTimeOracle oracle;
    oracle.init(cfg, clk.nowMs());

    int64_t simEpoch = 1797163200LL;
    uint32_t syncSeq = 1u;
    uint32_t cycleSeq = 1u;

    for (unsigned step = 0; step < 2'000u; ++step) {
        const uint32_t dtMs = 100u + (nextRand() % 2'000u);
        clk.advanceMs(dtMs);
        simEpoch += static_cast<int64_t>(dtMs / 1000u);

        const uint32_t r = nextRand() % 100u;
        wifi.acceptBegin = (nextRand() % 15u) != 0u;
        wifi.beginCostUs = (nextRand() % 40u == 0u) ? 4'200u : 50u;
        wifi.pollCostUs = (nextRand() % 60u == 0u) ? 4'050u : 10u;
        ntp.acceptStart = (nextRand() % 15u) != 0u;
        ntp.startCostUs = (nextRand() % 40u == 0u) ? 4'200u : 60u;

        if (r < 35u) {
            wifi.status = WifiTransportStatus::Connected;
            wifi.ipv4 = (nextRand() % 6u == 0u) ? 0u : 0xC0A8012Au;
        } else if (r < 50u) {
            wifi.status = WifiTransportStatus::InProgress;
        } else if (r < 65u) {
            wifi.status = WifiTransportStatus::Disconnected;
            wifi.ipv4 = 0u;
        } else if (r < 78u) {
            wifi.status = WifiTransportStatus::NoApFound;
            wifi.ipv4 = 0u;
        } else if (r < 90u) {
            wifi.status = WifiTransportStatus::AuthFailed;
            wifi.ipv4 = 0u;
        } else {
            wifi.status = WifiTransportStatus::ConnectFailed;
            wifi.ipv4 = 0u;
        }
        wifi.overrideAttemptId = (nextRand() % 20u == 0u) ? std::optional<uint32_t>(999'999u) : std::nullopt;

        const uint32_t nr = nextRand() % 100u;
        ntp.overrideRequestId = (nextRand() % 25u == 0u) ? std::optional<uint32_t>(888'888u) : std::nullopt;
        if (nr < 45u) {
            ntp.hasResponse = true;
            if (nr < 30u) {
                ntp.responseEpochUtcSec = simEpoch + static_cast<int64_t>(static_cast<int32_t>(nextRand() % 21u) - 10);
                ntp.responseSyncSeq = ++syncSeq;
            } else if (nr < 38u) {
                ntp.responseEpochUtcSec = 1000LL;  // Invalid epoch
                ntp.responseSyncSeq = ++syncSeq;
            } else if (nr < 42u) {
                // Replayed stale syncSeq
                ntp.responseEpochUtcSec = simEpoch;
            } else {
                // Older reordered syncSeq (smaller than syncSeq)
                ntp.responseEpochUtcSec = simEpoch - 120;
                ntp.responseSyncSeq = syncSeq > 2u ? (syncSeq - 1u) : 1u;
            }
        } else {
            ntp.hasResponse = false;
        }

        const bool allowIo = (nextRand() % 5u) != 0u;
        const uint32_t tickNowMs = clk.nowMs();
        const FakeWifiTransport wifiSnap = wifi;
        const FakeNtpTransport ntpSnap = ntp;

        const auto tickRes = svc.tick(allowIo);
        oracle.step(tickNowMs, allowIo, wifiSnap, ntpSnap, tickRes.elapsedUs);

        const auto st = svc.status();
        assertSnapshotInvariants(st);
        oracle.assertMatches(st);
        TEST_ASSERT_EQUAL(st.ntpSynchronized, svc.isNtpSynchronized());
        if (tickRes.timingOverrun) {
            TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(NetworkError::TimingOverrun),
                                    static_cast<uint8_t>(tickRes.error));
        }

        // Periodically stamp an event and verify exact oracle match + Stage 11 compatibility.
        if (step % 7u == 0u) {
            const uint32_t id = cycleSeq++;
            const uint32_t evMs = clk.nowMs();
            SortingEventRecord ev{};
            TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(EventLogError::Ok),
                                    static_cast<uint8_t>(mapOutcomeToEventRecord(
                                        event_log_test::makeValidSuccessOutcome(id, id, evMs), ev)));
            StampedEventRecord stamped{};
            TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(NetworkError::Ok),
                                    static_cast<uint8_t>(svc.stampEventRecord(ev, stamped)));
            TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(EventLogError::Ok),
                                    static_cast<uint8_t>(validateEventRecord(stamped.stage11Event)));
            oracle.assertTimestampMatches(evMs, evMs, stamped.timestamp);
            TEST_ASSERT_EQUAL_STRING(stamped.timestamp.localIso, stamped.stampedRecord.timestampIso);
        }

        if (step % 250u == 240u) {
            svc.requestDisconnect();
            oracle.onDisconnectRequest();
            oracle.assertMatches(svc.status());
            assertSnapshotInvariants(svc.status());
        } else if (step % 250u == 249u) {
            svc.requestReconnect();
            oracle.onReconnectRequest();
            oracle.assertMatches(svc.status());
        }
    }
}

inline void test_exhaustive_small_domain_wifi_and_ntp_transition_matrices() {
    // Part A: Exhaustive WiFi Cartesian transition matrix (4 states x 6 transport statuses x 2 IP x 2 allowIo x 2 boundary x 2 stale = 384 cases).
    const WifiState states[] = {
        WifiState::Disconnected, WifiState::BackoffWait, WifiState::Connecting, WifiState::Connected
    };
    const WifiTransportStatus statuses[] = {
        WifiTransportStatus::Disconnected, WifiTransportStatus::InProgress, WifiTransportStatus::Connected,
        WifiTransportStatus::AuthFailed, WifiTransportStatus::NoApFound, WifiTransportStatus::ConnectFailed
    };

    unsigned wifiCases = 0u;
    for (WifiState initState : states) {
        for (WifiTransportStatus tst : statuses) {
            for (int hasIp = 0; hasIp <= 1; ++hasIp) {
                for (int allowIo = 0; allowIo <= 1; ++allowIo) {
                    for (int atBoundary = 0; atBoundary <= 1; ++atBoundary) {
                        for (int stale = 0; stale <= 1; ++stale) {
                            VirtualClock clk;
                            clk.setMs(1'000u);
                            FakeWifiTransport wifi{&clk};
                            FakeNtpTransport ntp{&clk};
                            NetworkTimeService svc(clk.port(), wifi.port(), ntp.port());
                            auto cfg = makeValidConfig();
                            cfg.retry.connectTimeoutMs = 1'000u;
                            cfg.retry.initialBackoffMs = 2'000u;
                            TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(NetworkError::Ok),
                                                    static_cast<uint8_t>(svc.begin(cfg)));
                            ReferenceNetworkTimeOracle oracle;
                            oracle.init(cfg, clk.nowMs());

                            auto driveTick = [&](bool io) {
                                const uint32_t tms = clk.nowMs();
                                const auto wSnap = wifi;
                                const auto nSnap = ntp;
                                const auto tr = svc.tick(io);
                                oracle.step(tms, io, wSnap, nSnap, tr.elapsedUs);
                                oracle.assertMatches(svc.status());
                            };

                            // Seed target initial WiFi state cleanly.
                            if (initState == WifiState::Connecting) {
                                wifi.status = WifiTransportStatus::InProgress;
                                driveTick(true);
                                clk.advanceMs(atBoundary ? 1'000u : 500u);
                            } else if (initState == WifiState::BackoffWait) {
                                wifi.acceptBegin = false;
                                driveTick(true);
                                wifi.acceptBegin = true;
                                clk.advanceMs(atBoundary ? 2'000u : 1'000u);
                            } else if (initState == WifiState::Connected) {
                                wifi.status = WifiTransportStatus::InProgress;
                                driveTick(true);
                                wifi.status = WifiTransportStatus::Connected;
                                wifi.ipv4 = 0xC0A80101u;
                                clk.advanceMs(100u);
                                driveTick(true);
                                clk.advanceMs(atBoundary ? 1'000u : 100u);
                            } else {
                                clk.advanceMs(atBoundary ? 1'000u : 100u);
                            }
                            TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(initState),
                                                    static_cast<uint8_t>(svc.status().wifiState));

                            // Apply Cartesian input tuple and assert exact oracle transition.
                            wifi.status = tst;
                            wifi.ipv4 = hasIp ? 0xC0A8010Au : 0u;
                            wifi.overrideAttemptId = stale ? std::optional<uint32_t>(555'555u) : std::nullopt;
                            ntp.acceptStart = true;
                            ntp.hasResponse = false;
                            driveTick(allowIo != 0);
                            assertSnapshotInvariants(svc.status());
                            ++wifiCases;
                        }
                    }
                }
            }
        }
    }
    TEST_ASSERT_EQUAL_UINT(384u, wifiCases);

    // Part B: Exhaustive NTP Cartesian transition matrix (4 TimeSyncStates x 2 wifiConnected x 2 allowIo x 7 outcomes = 112 cases).
    const TimeSyncState timeStates[] = {
        TimeSyncState::Unsynchronized, TimeSyncState::SyncRequested,
        TimeSyncState::Synchronized, TimeSyncState::SyncStale
    };
    unsigned ntpCases = 0u;
    for (TimeSyncState initTime : timeStates) {
        for (int wifiConn = 0; wifiConn <= 1; ++wifiConn) {
            for (int allowIo = 0; allowIo <= 1; ++allowIo) {
                for (int outcome = 0; outcome < 7; ++outcome) {
                    VirtualClock clk;
                    clk.setMs(1'000u);
                    FakeWifiTransport wifi{&clk};
                    FakeNtpTransport ntp{&clk};
                    NetworkTimeService svc(clk.port(), wifi.port(), ntp.port());
                    auto cfg = makeValidConfig();
                    cfg.ntp.syncTimeoutMs = 2'000u;
                    cfg.ntp.resyncIntervalMs = 10'000u;
                    cfg.ntp.maxSyncAgeMs = 20'000u;
                    cfg.retry.initialBackoffMs = 30'000u;
                    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(NetworkError::Ok),
                                            static_cast<uint8_t>(svc.begin(cfg)));
                    ReferenceNetworkTimeOracle oracle;
                    oracle.init(cfg, clk.nowMs());

                    auto driveTick = [&](bool io) {
                        const uint32_t tms = clk.nowMs();
                        const auto wSnap = wifi;
                        const auto nSnap = ntp;
                        const auto tr = svc.tick(io);
                        oracle.step(tms, io, wSnap, nSnap, tr.elapsedUs);
                        oracle.assertMatches(svc.status());
                    };

                    // Connect WiFi first to seed NTP states cleanly.
                    wifi.status = WifiTransportStatus::InProgress;
                    driveTick(true);
                    wifi.status = WifiTransportStatus::Connected;
                    wifi.ipv4 = 0xC0A8010Bu;
                    clk.advanceMs(100u);
                    driveTick(true);

                    if (initTime == TimeSyncState::SyncRequested) {
                        ntp.hasResponse = false;
                        clk.advanceMs(100u);
                        driveTick(true);
                    } else if (initTime == TimeSyncState::Synchronized || initTime == TimeSyncState::SyncStale) {
                        ntp.hasResponse = false;
                        clk.advanceMs(100u);
                        driveTick(true);
                        ntp.hasResponse = true;
                        ntp.responseEpochUtcSec = 1797163200LL;
                        ntp.responseSyncSeq = 5u;
                        clk.advanceMs(100u);
                        driveTick(true);
                        if (initTime == TimeSyncState::SyncStale) {
                            clk.advanceMs(25'000u);
                            driveTick(false);
                        }
                    }

                    if (!wifiConn) {
                        wifi.status = WifiTransportStatus::Disconnected;
                        wifi.ipv4 = 0u;
                        clk.advanceMs(100u);
                        driveTick(true);
                        if (initTime == TimeSyncState::SyncRequested) {
                            // SyncRequested cannot coexist with !wifiConn; verify stopActiveNtp transitioned it cleanly.
                            TEST_ASSERT_FALSE(svc.isWifiConnected());
                            ++ntpCases;
                            continue;
                        }
                    }
                    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(initTime),
                                            static_cast<uint8_t>(svc.status().timeState));

                    // Apply outcome 0..6: none, valid, invalidEpoch, staleReqId, staleSeq, startFail, timeout.
                    ntp.acceptStart = (outcome != 5);
                    ntp.overrideRequestId.reset();
                    ntp.hasResponse = false;
                    if (outcome == 1) {
                        ntp.hasResponse = true;
                        ntp.responseEpochUtcSec = 1797163500LL;
                        ntp.responseSyncSeq = 6u;
                    } else if (outcome == 2) {
                        ntp.hasResponse = true;
                        ntp.responseEpochUtcSec = 100LL;
                        ntp.responseSyncSeq = 6u;
                    } else if (outcome == 3) {
                        ntp.hasResponse = true;
                        ntp.responseEpochUtcSec = 1797163500LL;
                        ntp.responseSyncSeq = 6u;
                        ntp.overrideRequestId = 777'777u;
                    } else if (outcome == 4) {
                        ntp.hasResponse = true;
                        ntp.responseEpochUtcSec = 1797163500LL;
                        ntp.responseSyncSeq = 5u;
                    }
                    clk.advanceMs(outcome == 6 ? 2'000u : 100u);
                    driveTick(allowIo != 0);
                    assertSnapshotInvariants(svc.status());
                    ++ntpCases;
                }
            }
        }
    }
    TEST_ASSERT_EQUAL_UINT(112u, ntpCases);
}

// --- TDD RED regression tests for Pass-1 independent review findings ---

inline void test_remediation_c01_owned_config_strings_and_null_normalization() {
    VirtualClock clk;
    clk.setMs(1'000u);
    FakeWifiTransport wifi{&clk};
    FakeNtpTransport ntp{&clk};
    NetworkTimeService svc(clk.port(), wifi.port(), ntp.port());

    // 1. Live caller-buffer mutation after begin() (cannot be DSE'd at -O1/-O2): proves deep copy & TOCTOU immunity.
    char callerSsid[33] = "StackLab_24G";
    char callerPass[65] = "stack-secret";
    char callerPrimary[65] = "id.pool.ntp.org";
    char callerBackup[65] = "time.cloudflare.com";
    {
        auto cfg = makeValidConfig(callerSsid, callerPass);
        cfg.ntp.primaryServer = callerPrimary;
        cfg.ntp.backupServer = callerBackup;
        TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(NetworkError::Ok), static_cast<uint8_t>(svc.begin(cfg)));
    }
    std::strcpy(callerSsid, "CORRUPTED_SSID");
    std::strcpy(callerPass, "CORRUPTED_PASS");
    std::strcpy(callerPrimary, "corrupted.invalid");
    std::strcpy(callerBackup, "corrupted2.invalid");

    svc.tick(true);
    TEST_ASSERT_EQUAL_STRING("StackLab_24G", wifi.lastSsid.c_str());
    TEST_ASSERT_EQUAL_STRING("stack-secret", wifi.lastPassword.c_str());

    wifi.status = WifiTransportStatus::Connected;
    wifi.ipv4 = 0xC0A80102u;
    clk.advanceMs(100u);
    svc.tick(true);
    clk.advanceMs(100u);
    svc.tick(true);
    TEST_ASSERT_EQUAL_STRING("id.pool.ntp.org", ntp.lastPrimaryServer.c_str());
    TEST_ASSERT_EQUAL_STRING("time.cloudflare.com", ntp.lastBackupServer.c_str());
    // Keep caller buffers observable after ticks so optimizer cannot eliminate the overwrite.
    TEST_ASSERT_EQUAL_STRING("CORRUPTED_SSID", callerSsid);
    TEST_ASSERT_EQUAL_STRING("CORRUPTED_PASS", callerPass);
    TEST_ASSERT_EQUAL_STRING("corrupted.invalid", callerPrimary);
    TEST_ASSERT_EQUAL_STRING("corrupted2.invalid", callerBackup);

    // 2. Out-of-scope stack frame (tested under ASan/UBSan): helper returns before tick() runs.
    auto beginFromStackFrame = [&]() {
        char ephemeralSsid[33] = "Ephemeral_AP";
        char ephemeralPass[65] = "ephemeral-pw";
        auto cfg = makeValidConfig(ephemeralSsid, ephemeralPass);
        TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(NetworkError::Ok), static_cast<uint8_t>(svc.begin(cfg)));
    };
    beginFromStackFrame();
    wifi.status = WifiTransportStatus::Disconnected;
    svc.tick(true);
    TEST_ASSERT_EQUAL_STRING("Ephemeral_AP", wifi.lastSsid.c_str());
    TEST_ASSERT_EQUAL_STRING("ephemeral-pw", wifi.lastPassword.c_str());

    // 3. nullptr optional password / backupServer must be normalized to non-null "".
    auto openCfg = makeValidConfig("OpenAP", nullptr);
    openCfg.ntp.backupServer = nullptr;
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(NetworkError::Ok), static_cast<uint8_t>(svc.begin(openCfg)));
    wifi.status = WifiTransportStatus::Disconnected;
    svc.tick(true);
    TEST_ASSERT_TRUE(wifi.lastPasswordNonNull);
    TEST_ASSERT_EQUAL_STRING("", wifi.lastPassword.c_str());
    wifi.status = WifiTransportStatus::Connected;
    wifi.ipv4 = 0xC0A80103u;
    clk.advanceMs(100u);
    svc.tick(true);
    clk.advanceMs(100u);
    svc.tick(true);
    TEST_ASSERT_TRUE(ntp.lastBackupServerNonNull);
    TEST_ASSERT_EQUAL_STRING("", ntp.lastBackupServer.c_str());
}

inline void test_remediation_i01_i02_live_sync_status_and_holdover_when_stale_or_unreachable() {
    VirtualClock clk;
    clk.setMs(1'000u);
    FakeWifiTransport wifi{&clk};
    FakeNtpTransport ntp{&clk};
    NetworkTimeService svc(clk.port(), wifi.port(), ntp.port());
    auto cfg = makeValidConfig();
    cfg.ntp.resyncIntervalMs = 60'000u;
    cfg.ntp.maxSyncAgeMs = 120'000u;

    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(NetworkError::Ok), static_cast<uint8_t>(svc.begin(cfg)));
    svc.tick(true);
    wifi.status = WifiTransportStatus::Connected;
    wifi.ipv4 = 0xC0A80104u;
    clk.advanceMs(100u);
    svc.tick(true);
    clk.advanceMs(100u);
    svc.tick(true);
    ntp.hasResponse = true;
    ntp.responseEpochUtcSec = 1797163200LL;
    ntp.responseSyncSeq = 1u;
    clk.advanceMs(100u);
    svc.tick(true);
    TEST_ASSERT_TRUE(svc.isNtpSynchronized());

    // Advance past maxSyncAgeMs WITHOUT calling tick(): I-01 requires isNtpSynchronized() == status().ntpSynchronized!
    clk.advanceMs(121'000u);
    TEST_ASSERT_FALSE(svc.status().ntpSynchronized);
    TEST_ASSERT_FALSE(svc.isNtpSynchronized());

    // I-02: Even with WiFi still connected, stale sync MUST stamp WallClockHoldover, NEVER WallClockUtcSynced!
    ResolvedTimestamp tsStale{};
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(NetworkError::Ok),
                            static_cast<uint8_t>(svc.resolveEventTimestamp(clk.nowMs(), tsStale)));
    TEST_ASSERT_TRUE(tsStale.syncStale);
    TEST_ASSERT_TRUE(tsStale.wifiConnected);
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(TimestampSource::WallClockHoldover),
                            static_cast<uint8_t>(tsStale.source));
}

inline void test_remediation_i03_request_disconnect_holds_disconnected_across_ticks() {
    VirtualClock clk;
    clk.setMs(1'000u);
    FakeWifiTransport wifi{&clk};
    FakeNtpTransport ntp{&clk};
    NetworkTimeService svc(clk.port(), wifi.port(), ntp.port());
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(NetworkError::Ok), static_cast<uint8_t>(svc.begin(makeValidConfig())));

    // Fail once so consecutiveWifiFailures == 1.
    svc.tick(true);
    wifi.status = WifiTransportStatus::AuthFailed;
    clk.advanceMs(100u);
    svc.tick(true);
    TEST_ASSERT_EQUAL_UINT32(1u, svc.status().consecutiveWifiFailures);

    const unsigned beginsBefore = wifi.beginCalls;
    svc.requestDisconnect();
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(WifiState::Disconnected), static_cast<uint8_t>(svc.status().wifiState));
    TEST_ASSERT_EQUAL_UINT32(0u, svc.status().consecutiveWifiFailures);

    // Subsequent tick(true) calls MUST remain Disconnected and issue zero reconnect attempts!
    for (unsigned i = 0; i < 5u; ++i) {
        clk.advanceMs(20'000u);
        svc.tick(true);
        TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(WifiState::Disconnected), static_cast<uint8_t>(svc.status().wifiState));
    }
    TEST_ASSERT_EQUAL_UINT(beginsBefore, wifi.beginCalls);

    // Explicit requestReconnect() re-enables connection on next tick(true).
    svc.requestReconnect();
    wifi.status = WifiTransportStatus::InProgress;
    clk.advanceMs(100u);
    svc.tick(true);
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(WifiState::Connecting), static_cast<uint8_t>(svc.status().wifiState));
    TEST_ASSERT_EQUAL_UINT(beginsBefore + 1u, wifi.beginCalls);
}

inline void test_remediation_i04_transport_teardown_on_missing_ip_ntp_success_and_reset() {
    VirtualClock clk;
    clk.setMs(1'000u);
    FakeWifiTransport wifi{&clk};
    FakeNtpTransport ntp{&clk};
    NetworkTimeService svc(clk.port(), wifi.port(), ntp.port());
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(NetworkError::Ok), static_cast<uint8_t>(svc.begin(makeValidConfig())));

    // 1. Connect and complete NTP sync -> stopSync MUST be called on completion.
    svc.tick(true);
    wifi.status = WifiTransportStatus::Connected;
    wifi.ipv4 = 0xC0A80105u;
    clk.advanceMs(100u);
    svc.tick(true);
    clk.advanceMs(100u);
    svc.tick(true);
    TEST_ASSERT_EQUAL_UINT(1u, ntp.startCalls);
    ntp.hasResponse = true;
    ntp.responseEpochUtcSec = 1797163200LL;
    ntp.responseSyncSeq = 1u;
    clk.advanceMs(100u);
    svc.tick(true);
    TEST_ASSERT_EQUAL_UINT(1u, ntp.stopCalls);

    // 2. Connected -> MissingIp (ipv4 becomes 0 while status==Connected) MUST call wifi.abortAttempt!
    const unsigned abortsBefore = wifi.abortCalls;
    wifi.ipv4 = 0u;
    clk.advanceMs(100u);
    svc.tick(true);
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(WifiFailureReason::MissingIp),
                            static_cast<uint8_t>(svc.status().lastWifiFailure));
    TEST_ASSERT_EQUAL_UINT(abortsBefore + 1u, wifi.abortCalls);

    // 3. Reconnect, enter SyncRequested, then call reset() -> MUST stop NTP and abort WiFi cleanly!
    clk.advanceMs(15'000u);
    wifi.status = WifiTransportStatus::InProgress;
    svc.tick(true);
    wifi.status = WifiTransportStatus::Connected;
    wifi.ipv4 = 0xC0A80106u;
    clk.advanceMs(100u);
    svc.tick(true);
    clk.advanceMs(60'000u);
    ntp.hasResponse = false;
    svc.tick(true);
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(TimeSyncState::SyncRequested),
                            static_cast<uint8_t>(svc.status().timeState));

    const unsigned stopsBeforeReset = ntp.stopCalls;
    const unsigned abortsBeforeReset = wifi.abortCalls;
    svc.reset();
    TEST_ASSERT_EQUAL_UINT(stopsBeforeReset + 1u, ntp.stopCalls);
    TEST_ASSERT_EQUAL_UINT(abortsBeforeReset + 1u, wifi.abortCalls);
}

inline void test_remediation_i05_i06_reordered_ntp_seq_and_stale_connected_poll_skip_ntp() {
    VirtualClock clk;
    clk.setMs(1'000u);
    FakeWifiTransport wifi{&clk};
    FakeNtpTransport ntp{&clk};
    NetworkTimeService svc(clk.port(), wifi.port(), ntp.port());
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(NetworkError::Ok), static_cast<uint8_t>(svc.begin(makeValidConfig())));

    // Connect WiFi.
    svc.tick(true);
    wifi.status = WifiTransportStatus::Connected;
    wifi.ipv4 = 0xC0A80107u;
    clk.advanceMs(100u);
    svc.tick(true);

    // I-06: Stale pollStatus in Connected MUST NOT execute stepNtp() on that tick!
    wifi.overrideAttemptId = 777u;
    clk.advanceMs(100u);
    svc.tick(true);
    TEST_ASSERT_EQUAL_UINT32(1u, svc.status().staleCallbackCount);
    TEST_ASSERT_EQUAL_UINT(0u, ntp.startCalls);
    wifi.overrideAttemptId.reset();

    // Sync #1 with syncSeq = 0xFFFFFFFD, then resync with older reordered syncSeq = 0xFFFFFFFC -> MUST reject!
    clk.advanceMs(100u);
    svc.tick(true);
    ntp.hasResponse = true;
    ntp.responseEpochUtcSec = 1797163200LL;
    ntp.responseSyncSeq = 0xFFFFFFFDu;
    clk.advanceMs(100u);
    svc.tick(true);
    TEST_ASSERT_EQUAL_UINT32(1u, svc.status().syncCount);

    clk.advanceMs(60'000u);
    ntp.hasResponse = false;
    svc.tick(true);
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(TimeSyncState::SyncRequested),
                            static_cast<uint8_t>(svc.status().timeState));

    // Inject older reordered syncSeq = 0xFFFFFFFC with old epoch!
    ntp.hasResponse = true;
    ntp.responseEpochUtcSec = 1797160000LL;
    ntp.responseSyncSeq = 0xFFFFFFFCu;
    clk.advanceMs(100u);
    svc.tick(true);
    TEST_ASSERT_EQUAL_UINT32(1u, svc.status().syncCount);
    TEST_ASSERT_EQUAL_UINT32(2u, svc.status().staleCallbackCount);

    // Inject mismatched NTP requestId with newer syncSeq -> MUST reject!
    ntp.overrideRequestId = 999'999u;
    ntp.responseSyncSeq = 0xFFFFFFFEu;
    ntp.responseEpochUtcSec = 1797163260LL;
    clk.advanceMs(100u);
    svc.tick(true);
    TEST_ASSERT_EQUAL_UINT32(1u, svc.status().syncCount);
    TEST_ASSERT_EQUAL_UINT32(3u, svc.status().staleCallbackCount);
    ntp.overrideRequestId.reset();

    // Forward uint32_t syncSeq progression & wraparound (0xFFFFFFFD -> 0xFFFFFFFE -> 1) MUST be accepted!
    ntp.responseSyncSeq = 0xFFFFFFFEu;
    ntp.responseEpochUtcSec = 1797163260LL;
    clk.advanceMs(100u);
    svc.tick(true);
    TEST_ASSERT_EQUAL_UINT32(2u, svc.status().syncCount);

    clk.advanceMs(60'000u);
    ntp.hasResponse = false;
    svc.tick(true);
    ntp.hasResponse = true;
    ntp.responseSyncSeq = 1u;  // Wrapped forward past 0xFFFFFFFF & 0!
    ntp.responseEpochUtcSec = 1797163320LL;
    clk.advanceMs(100u);
    svc.tick(true);
    TEST_ASSERT_EQUAL_UINT32(3u, svc.status().syncCount);
}

inline void test_remediation_i07_clock_regression_does_not_underflow_timeout_or_backoff() {
    VirtualClock clk;
    clk.setMs(10'000u);
    FakeWifiTransport wifi{&clk};
    FakeNtpTransport ntp{&clk};
    NetworkTimeService svc(clk.port(), wifi.port(), ntp.port());
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(NetworkError::Ok), static_cast<uint8_t>(svc.begin(makeValidConfig())));

    // 1. Connecting: 1 ms backward clock regression MUST NOT trigger spurious timeout!
    svc.tick(true);
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(WifiState::Connecting), static_cast<uint8_t>(svc.status().wifiState));
    clk.setMs(9'999u);
    svc.tick(true);
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(WifiState::Connecting), static_cast<uint8_t>(svc.status().wifiState));
    TEST_ASSERT_EQUAL_UINT(0u, wifi.abortCalls);

    // 2. BackoffWait: 1 ms backward clock regression MUST NOT bypass backoff!
    clk.setMs(10'000u);
    wifi.status = WifiTransportStatus::NoApFound;
    clk.advanceMs(100u);
    svc.tick(true);
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(WifiState::BackoffWait), static_cast<uint8_t>(svc.status().wifiState));
    const unsigned beginsBefore = wifi.beginCalls;
    clk.setMs(10'099u);
    svc.tick(true);
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(WifiState::BackoffWait), static_cast<uint8_t>(svc.status().wifiState));
    TEST_ASSERT_EQUAL_UINT(beginsBefore, wifi.beginCalls);

    // 3. NTP SyncRequested & NTP backoff: backward regression MUST NOT spuriously time out or bypass!
    clk.setMs(10'100u + 15'000u);
    wifi.status = WifiTransportStatus::InProgress;
    svc.tick(true);
    wifi.status = WifiTransportStatus::Connected;
    wifi.ipv4 = 0xC0A8010Cu;
    clk.advanceMs(100u);
    svc.tick(true);
    clk.advanceMs(100u);
    svc.tick(true);  // Starts NTP request
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(TimeSyncState::SyncRequested),
                            static_cast<uint8_t>(svc.status().timeState));
    const uint32_t ntpStartMs = clk.nowMs();
    clk.setMs(ntpStartMs - 1u);
    svc.tick(true);
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(TimeSyncState::SyncRequested),
                            static_cast<uint8_t>(svc.status().timeState));
    // 4. Stale wall-clock cached by tick() remains SyncStale even if clock glitches backward before status().
    clk.setMs(ntpStartMs);
    ntp.hasResponse = true;
    ntp.responseEpochUtcSec = 1797163200LL;
    ntp.responseSyncSeq = 1u;
    clk.advanceMs(100u);
    svc.tick(true);
    clk.advanceMs(301'000u);
    svc.tick(false);  // Caches status_.syncStale = true
    const uint32_t staleNow = clk.nowMs();
    clk.setMs(staleNow - 10u);  // Backward glitch -> status() relies on cached status_.syncStale
    TEST_ASSERT_TRUE(svc.status().syncStale);
    TEST_ASSERT_FALSE(svc.isNtpSynchronized());
}

inline void test_remediation_m01_m02_m03_ntp_failure_reset_timezone_and_hostname_whitespace() {
    // M-02: formatLocalIso rejects invalid negative DST.
    char buf[24];
    TEST_ASSERT_FALSE(formatLocalIso(kMinValidEpochUtcSec, TimezoneConfig{0, -3600}, buf));

    // M-03: NTP server hostname rejects spaces.
    auto badHost = makeValidConfig();
    badHost.ntp.primaryServer = "pool.ntp.org bad";
    TEST_ASSERT_FALSE(validateNetworkTimeConfig(badHost));
    auto badBackup = makeValidConfig();
    badBackup.ntp.backupServer = "   ";
    TEST_ASSERT_FALSE(validateNetworkTimeConfig(badBackup));

    // M-01: Reconnecting WiFi resets consecutiveNtpFailures.
    VirtualClock clk;
    clk.setMs(1'000u);
    FakeWifiTransport wifi{&clk};
    FakeNtpTransport ntp{&clk};
    NetworkTimeService svc(clk.port(), wifi.port(), ntp.port());
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(NetworkError::Ok), static_cast<uint8_t>(svc.begin(makeValidConfig())));
    svc.tick(true);
    wifi.status = WifiTransportStatus::Connected;
    wifi.ipv4 = 0xC0A80108u;
    clk.advanceMs(100u);
    svc.tick(true);
    clk.advanceMs(100u);
    svc.tick(true);
    clk.advanceMs(5'000u);  // NTP timeout -> consecutiveNtpFailures = 1
    svc.tick(true);
    TEST_ASSERT_EQUAL_UINT32(1u, svc.status().consecutiveNtpFailures);

    // Drop WiFi and reconnect.
    wifi.status = WifiTransportStatus::Disconnected;
    wifi.ipv4 = 0u;
    clk.advanceMs(100u);
    svc.tick(true);
    clk.advanceMs(15'000u);
    wifi.status = WifiTransportStatus::InProgress;
    svc.tick(true);
    wifi.status = WifiTransportStatus::Connected;
    wifi.ipv4 = 0xC0A80108u;
    clk.advanceMs(100u);
    svc.tick(true);
    TEST_ASSERT_EQUAL_UINT32(0u, svc.status().consecutiveNtpFailures);
}

inline void test_branch_coverage_defaults_dst_mid_tick_budget_multi_ntp_backoff_and_timestamp_edges() {
    // 1. SSOT defaults from NetworkTimeConfig{} (BlynkRuntimeConfig + SystemConfig).
    NetworkTimeConfig ssot{};
    ssot.credentials.ssid = "SSOT_Lab";
    ssot.credentials.password = "ssot-pass";
    TEST_ASSERT_TRUE(validateNetworkTimeConfig(ssot));
    TEST_ASSERT_EQUAL_UINT32(config::BlynkRuntimeConfig::kWifiReconnectIntervalMs, ssot.retry.initialBackoffMs);
    TEST_ASSERT_EQUAL_UINT32(config::SystemConfig::kHealthyTickUs, ssot.retry.maxTickDurationUs);
    TEST_ASSERT_EQUAL_STRING(config::BlynkRuntimeConfig::kNtpServerPrimary, ssot.ntp.primaryServer);
    TEST_ASSERT_EQUAL_STRING(config::BlynkRuntimeConfig::kNtpServerBackup, ssot.ntp.backupServer);
    TEST_ASSERT_EQUAL_INT32(config::BlynkRuntimeConfig::kNtpGmtOffsetSec, ssot.timezone.utcOffsetSec);
    TEST_ASSERT_EQUAL_INT32(config::BlynkRuntimeConfig::kNtpDaylightOffsetSec, ssot.timezone.daylightOffsetSec);

    // 2. Backoff golden table including saturation / large failure counts (M-05).
    TEST_ASSERT_EQUAL_UINT32(0u, referenceExpectedBackoffMs(15'000u, 60'000u, 0u));
    TEST_ASSERT_EQUAL_UINT32(15'000u, referenceExpectedBackoffMs(15'000u, 60'000u, 1u));
    TEST_ASSERT_EQUAL_UINT32(30'000u, referenceExpectedBackoffMs(15'000u, 60'000u, 2u));
    TEST_ASSERT_EQUAL_UINT32(60'000u, referenceExpectedBackoffMs(15'000u, 60'000u, 3u));
    TEST_ASSERT_EQUAL_UINT32(60'000u, referenceExpectedBackoffMs(15'000u, 60'000u, 17u));
    TEST_ASSERT_EQUAL_UINT32(60'000u, referenceExpectedBackoffMs(15'000u, 60'000u, 100u));
    TEST_ASSERT_EQUAL_UINT32(60'000u, referenceExpectedBackoffMs(15'000u, 60'000u, std::numeric_limits<uint32_t>::max()));

    // 3. DST, backupServer, and password control-char validation edges.
    {
        auto c = makeValidConfig();
        c.timezone.utcOffsetSec = -5 * 3600;
        c.timezone.daylightOffsetSec = 3600;  // Valid EDT (-4h)
        TEST_ASSERT_TRUE(validateNetworkTimeConfig(c));
        char buf[24];
        TEST_ASSERT_TRUE(formatLocalIso(1797163200LL, c.timezone, buf));
        TEST_ASSERT_EQUAL_STRING(referenceFormatLocal(1797163200LL, -4 * 3600).c_str(), buf);
    }
    {
        auto c = makeValidConfig();
        c.timezone.daylightOffsetSec = -1;
        TEST_ASSERT_FALSE(validateNetworkTimeConfig(c));
    }
    {
        auto c = makeValidConfig();
        c.timezone.daylightOffsetSec = 3601;
        TEST_ASSERT_FALSE(validateNetworkTimeConfig(c));
    }
    {
        auto c = makeValidConfig();
        c.timezone.utcOffsetSec = kMaxUtcOffsetSec;
        c.timezone.daylightOffsetSec = 3600;  // totalOffset > kMaxUtcOffsetSec
        TEST_ASSERT_FALSE(validateNetworkTimeConfig(c));
        char buf[24];
        TEST_ASSERT_FALSE(formatLocalIso(1797163200LL, c.timezone, buf));
    }
    {
        auto c = makeValidConfig();
        c.ntp.backupServer = "";  // Empty backupServer allowed
        TEST_ASSERT_TRUE(validateNetworkTimeConfig(c));
        c.ntp.backupServer = nullptr;  // Null backupServer allowed
        TEST_ASSERT_TRUE(validateNetworkTimeConfig(c));
        c.ntp.backupServer = "bad\tserver";
        TEST_ASSERT_FALSE(validateNetworkTimeConfig(c));
        c.ntp.backupServer = "12345678901234567890123456789012345678901234567890123456789012345";  // 65 > 64
        TEST_ASSERT_FALSE(validateNetworkTimeConfig(c));
    }
    {
        auto c = makeValidConfig();
        c.credentials.password = "bad\npass";
        TEST_ASSERT_FALSE(validateNetworkTimeConfig(c));
    }

    // 4. Uninitialized resolveEventTimestamp / stampEventRecord fail closed.
    VirtualClock clk;
    clk.setMs(5'000u);
    FakeWifiTransport wifi{&clk};
    FakeNtpTransport ntp{&clk};
    NetworkTimeService svc(clk.port(), wifi.port(), ntp.port());
    ResolvedTimestamp tsUninit{};
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(NetworkError::NotInitialized),
                            static_cast<uint8_t>(svc.resolveEventTimestamp(5'000u, tsUninit)));
    StampedEventRecord stUninit{};
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(NetworkError::NotInitialized),
                            static_cast<uint8_t>(svc.stampEventRecord(SortingEventRecord{}, stUninit)));

    // 5. Connecting -> Disconnected (LinkLost) and ConnectFailed, plus re-entrant begin() teardown.
    auto cfg = makeValidConfig();
    cfg.retry.initialBackoffMs = 1'000u;
    cfg.retry.maxBackoffMs = 4'000u;
    cfg.ntp.retryBackoffMs = 2'000u;
    cfg.ntp.maxRetryBackoffMs = 8'000u;
    cfg.ntp.resyncIntervalMs = 10'000u;
    cfg.ntp.maxSyncAgeMs = 30'000u;
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(NetworkError::Ok), static_cast<uint8_t>(svc.begin(cfg)));

    svc.tick(true);
    wifi.status = WifiTransportStatus::Disconnected;
    clk.advanceMs(100u);
    svc.tick(true);
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(WifiFailureReason::LinkLost),
                            static_cast<uint8_t>(svc.status().lastWifiFailure));

    clk.advanceMs(1'000u);
    wifi.status = WifiTransportStatus::InProgress;
    svc.tick(true);
    wifi.status = WifiTransportStatus::ConnectFailed;
    clk.advanceMs(100u);
    svc.tick(true);
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(WifiFailureReason::ConnectFailed),
                            static_cast<uint8_t>(svc.status().lastWifiFailure));

    // 6. Connect WiFi, then verify midElapsedUs > maxTickDurationUs skips stepNtp() on that tick!
    clk.advanceMs(2'000u);
    wifi.status = WifiTransportStatus::InProgress;
    svc.tick(true);
    wifi.status = WifiTransportStatus::Connected;
    wifi.ipv4 = 0xC0A80120u;
    clk.advanceMs(100u);
    svc.tick(true);
    TEST_ASSERT_TRUE(svc.isWifiConnected());

    wifi.pollCostUs = 4'050u;  // Forces midElapsedUs > 4,000 us
    clk.advanceMs(100u);
    const auto midOv = svc.tick(true);
    TEST_ASSERT_TRUE(midOv.timingOverrun);
    TEST_ASSERT_EQUAL_UINT(0u, ntp.startCalls);  // stepNtp skipped!
    wifi.pollCostUs = 10u;

    // 7. ntp.startSync() == false -> NtpUnreachable + multi-failure exponential NTP backoff (2s, 4s, 8s, capped 8s).
    ntp.acceptStart = false;
    clk.advanceMs(100u);
    svc.tick(true);  // Failure #1 -> 2 s backoff
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(InternetReachability::NtpUnreachable),
                            static_cast<uint8_t>(svc.status().internetStatus));
    TEST_ASSERT_EQUAL_UINT32(1u, svc.status().consecutiveNtpFailures);
    TEST_ASSERT_EQUAL_UINT(1u, ntp.startCalls);

    clk.advanceMs(1'999u);
    svc.tick(true);
    TEST_ASSERT_EQUAL_UINT(1u, ntp.startCalls);  // Still in 2 s backoff
    clk.advanceMs(1u);
    svc.tick(true);  // Failure #2 -> 4 s backoff
    TEST_ASSERT_EQUAL_UINT32(2u, svc.status().consecutiveNtpFailures);
    TEST_ASSERT_EQUAL_UINT(2u, ntp.startCalls);

    clk.advanceMs(3'999u);
    svc.tick(true);
    TEST_ASSERT_EQUAL_UINT(2u, ntp.startCalls);  // Still in 4 s backoff
    clk.advanceMs(1u);
    svc.tick(true);  // Failure #3 -> 8 s backoff (cap)
    TEST_ASSERT_EQUAL_UINT32(3u, svc.status().consecutiveNtpFailures);
    TEST_ASSERT_EQUAL_UINT(3u, ntp.startCalls);

    clk.advanceMs(7'999u);
    svc.tick(true);
    TEST_ASSERT_EQUAL_UINT(3u, ntp.startCalls);
    clk.advanceMs(1u);
    svc.tick(true);  // Failure #4 -> stays capped at 8 s
    TEST_ASSERT_EQUAL_UINT32(4u, svc.status().consecutiveNtpFailures);
    TEST_ASSERT_EQUAL_UINT(4u, ntp.startCalls);

    // 8. Sync 3 times to test: (a) event predating begin(), (b) event predating prevAnchor across 2+ resyncs,
    // (c) WiFi connected + NtpUnreachable -> WallClockHoldover, (d) epoch >= kMaxValidEpochUtcSec -> UptimeOnly,
    // (e) backward clock glitch in resolveEventTimestamp, (f) stampEventRecord future uptimeMs, (g) re-entrant begin().
    ntp.acceptStart = true;
    clk.advanceMs(8'000u);
    svc.tick(true);  // Start sync #1
    ntp.hasResponse = true;
    ntp.responseEpochUtcSec = 1797163200LL;
    ntp.responseSyncSeq = 1u;
    clk.advanceMs(100u);
    svc.tick(true);  // Sync #1 accepted at t_s1
    const uint32_t evAfterSync1Ms = clk.nowMs() + 1'000u;

    // Event predating begin() (at t = 1,000 ms < begin t = 5,000 ms) -> UptimeOnly.
    ResolvedTimestamp tsBeforeBegin{};
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(NetworkError::Ok),
                            static_cast<uint8_t>(svc.resolveEventTimestamp(1'000u, tsBeforeBegin)));
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(TimestampSource::UptimeOnly),
                            static_cast<uint8_t>(tsBeforeBegin.source));

    // Sync #2 (+10 s) then Sync #3 (+10 s): evAfterSync1Ms now predates prevAnchor -> UptimeOnly!
    clk.advanceMs(10'000u);
    ntp.hasResponse = false;
    svc.tick(true);
    ntp.hasResponse = true;
    ntp.responseEpochUtcSec = 1797163210LL;
    ntp.responseSyncSeq = 2u;
    clk.advanceMs(100u);
    svc.tick(true);

    clk.advanceMs(10'000u);
    ntp.hasResponse = false;
    svc.tick(true);
    ntp.hasResponse = true;
    ntp.responseEpochUtcSec = 1797163220LL;
    ntp.responseSyncSeq = 3u;
    clk.advanceMs(100u);
    svc.tick(true);

    ResolvedTimestamp tsPrePrev{};
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(NetworkError::Ok),
                            static_cast<uint8_t>(svc.resolveEventTimestamp(evAfterSync1Ms, tsPrePrev)));
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(TimestampSource::UptimeOnly),
                            static_cast<uint8_t>(tsPrePrev.source));

    // Trigger next resync failure while WiFi stays connected -> NtpUnreachable -> WallClockHoldover (I-02)!
    clk.advanceMs(10'000u);
    ntp.acceptStart = false;
    svc.tick(true);
    TEST_ASSERT_TRUE(svc.isWifiConnected());
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(InternetReachability::NtpUnreachable),
                            static_cast<uint8_t>(svc.status().internetStatus));
    ResolvedTimestamp tsUnreachable{};
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(NetworkError::Ok),
                            static_cast<uint8_t>(svc.resolveEventTimestamp(clk.nowMs(), tsUnreachable)));
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(TimestampSource::WallClockHoldover),
                            static_cast<uint8_t>(tsUnreachable.source));

    // Epoch exceeding kMaxValidEpochUtcSec via elapsed time -> honest UptimeOnly.
    ntp.acceptStart = true;
    clk.advanceMs(2'000u);
    ntp.hasResponse = false;
    svc.tick(true);
    ntp.hasResponse = true;
    ntp.responseEpochUtcSec = kMaxValidEpochUtcSec - 1;  // 2099-12-31T23:59:59Z
    ntp.responseSyncSeq = 4u;
    clk.advanceMs(100u);
    svc.tick(true);
    clk.advanceMs(2'000u);  // Now 2100-01-01T00:00:01Z (>= kMaxValidEpochUtcSec)
    ResolvedTimestamp tsOverflowEpoch{};
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(NetworkError::Ok),
                            static_cast<uint8_t>(svc.resolveEventTimestamp(clk.nowMs(), tsOverflowEpoch)));
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(TimestampSource::UptimeOnly),
                            static_cast<uint8_t>(tsOverflowEpoch.source));

    // stampEventRecord rejects valid Stage 11 record with future uptimeMs.
    SortingEventRecord futureEv{};
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(EventLogError::Ok),
                            static_cast<uint8_t>(mapOutcomeToEventRecord(
                                event_log_test::makeValidSuccessOutcome(1u, 1u, clk.nowMs() + 500u), futureEv)));
    StampedEventRecord futureStamped{};
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(NetworkError::InvalidEventTime),
                            static_cast<uint8_t>(svc.stampEventRecord(futureEv, futureStamped)));

    // Backward clock glitch (sinceLastTick > kHalfU32) in resolveEventTimestamp -> InvalidEventTime.
    const uint32_t savedNow = clk.nowMs();
    clk.setMs(savedNow - 5'000u);
    ResolvedTimestamp tsBack{};
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(NetworkError::InvalidEventTime),
                            static_cast<uint8_t>(svc.resolveEventTimestamp(savedNow - 5'000u, tsBack)));
    clk.setMs(savedNow);

    // Re-entrant begin() while Connected aborts existing WiFi session cleanly.
    const unsigned abortsBeforeRebegin = wifi.abortCalls;
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(NetworkError::Ok), static_cast<uint8_t>(svc.begin(cfg)));
    TEST_ASSERT_EQUAL_UINT(abortsBeforeRebegin + 1u, wifi.abortCalls);
}

}  // namespace network_time_test
