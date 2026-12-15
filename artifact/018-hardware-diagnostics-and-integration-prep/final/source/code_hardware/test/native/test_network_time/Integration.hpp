#pragma once

#include <cstring>
#include <string>
#include <vector>
#include <unity.h>

#include "../test_sorting_fsm/Fixture.hpp"
#include "Oracle.hpp"
#include "application/SortingOutcomePipeline.hpp"

namespace network_time_test {

inline MonotonicClockPort testClockPort() {
    return {
        nullptr,
        [](void*) { return millis(); },
        [](void*) { return micros(); }
    };
}

inline std::vector<std::string> splitCsvRows(const std::string& s) {
    std::vector<std::string> rows;
    std::size_t start = 0;
    while (start < s.size()) {
        const std::size_t nl = s.find('\n', start);
        if (nl == std::string::npos) {
            rows.push_back(s.substr(start));
            break;
        }
        rows.push_back(s.substr(start, nl - start + 1u));
        start = nl + 1u;
    }
    return rows;
}

inline void test_integration_offline_sync_disconnect_reconnect_with_real_sorter_and_pipeline() {
    fsm_test::Fixture f;
    f.boot();

    event_log_test::FakeSerialSink serialSink;
    SortingOutcomePipeline pipe(serialSink.port(), {EventLogFormat::CsvRow, 32u, false});

    // Attach FakeWifiTransport & FakeNtpTransport to shared test_clock via lambdas.
    struct SharedClockWifi {
        bool acceptBegin = true;
        WifiTransportStatus status = WifiTransportStatus::NoApFound;
        uint32_t ipv4 = 0u;
        uint32_t costUs = 50u;
        unsigned beginCalls = 0u;
    } wifiCtx;

    WifiTransportPort wifiPort{
        &wifiCtx,
        [](void* ctx, const WifiCredentials&, uint32_t) {
            auto& w = *static_cast<SharedClockWifi*>(ctx);
            ++w.beginCalls;
            test_clock::advance(w.costUs);
            return w.acceptBegin;
        },
        [](void* ctx, uint32_t) {
            auto& w = *static_cast<SharedClockWifi*>(ctx);
            test_clock::advance(20u);
            if (w.status == WifiTransportStatus::Connected) {
                w.status = WifiTransportStatus::Disconnected;
                w.ipv4 = 0u;
            }
        },
        [](void* ctx, uint32_t expected, uint32_t& outAttempt) {
            auto& w = *static_cast<SharedClockWifi*>(ctx);
            test_clock::advance(10u);
            outAttempt = expected;
            return w.status;
        },
        [](void* ctx) {
            auto& w = *static_cast<SharedClockWifi*>(ctx);
            test_clock::advance(10u);
            return w.ipv4;
        }
    };

    struct SharedClockNtp {
        bool hasResponse = false;
        int64_t epochUtc = 0;
        uint32_t seq = 0u;
        uint32_t costUs = 60u;
    } ntpCtx;

    NtpTransportPort ntpPort{
        &ntpCtx,
        [](void* ctx, const NtpConfig&, const TimezoneConfig&, uint32_t) {
            auto& n = *static_cast<SharedClockNtp*>(ctx);
            test_clock::advance(n.costUs);
            return true;
        },
        [](void*, uint32_t) { test_clock::advance(20u); },
        [](void* ctx, uint32_t expectedReqId, uint32_t& outReqId, int64_t& outEpoch, uint32_t& outSeq) {
            auto& n = *static_cast<SharedClockNtp*>(ctx);
            test_clock::advance(15u);
            if (!n.hasResponse) return false;
            outReqId = expectedReqId;
            outEpoch = n.epochUtc;
            outSeq = n.seq;
            return true;
        }
    };

    NetworkTimeService net(testClockPort(), wifiPort, ntpPort);
    auto cfg = makeValidConfig("Wokwi-GUEST", "");
    cfg.credentials.channel = 6u;
    cfg.retry.connectTimeoutMs = 2'000u;
    cfg.retry.initialBackoffMs = 15'000u;
    cfg.ntp.resyncIntervalMs = 20'000u;
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(NetworkError::Ok), static_cast<uint8_t>(net.begin(cfg)));

    auto tickNetworkNonInterfering = [&](bool allowIo) {
        const auto writesBefore = test_servo::writes.size();
        const auto clsBefore = f.classifier.calls;
        const auto gateBefore = f.gate.state();
        const auto guideBefore = f.guide.currentAngleDeg();
        const auto cntBefore = pipe.countersSnapshot();

        const auto res = net.tick(allowIo);
        TEST_ASSERT_FALSE(res.timingOverrun);

        // Strict non-interference invariant: network service NEVER mutates sorter/actuators/classifier/counters!
        TEST_ASSERT_EQUAL_UINT(writesBefore, test_servo::writes.size());
        TEST_ASSERT_EQUAL_UINT(clsBefore, f.classifier.calls);
        TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(gateBefore), static_cast<uint8_t>(f.gate.state()));
        TEST_ASSERT_FLOAT_WITHIN(0.001f, guideBefore, f.guide.currentAngleDeg());
        const auto cntAfter = pipe.countersSnapshot();
        TEST_ASSERT_EQUAL_MEMORY(&cntBefore, &cntAfter, sizeof(cntBefore));
    };

    auto runCycleAndDrain = [&](MaturityCategory m, SizeCategory s, bool simulateDisconnectMidCycle) -> SortingEventRecord {
        f.classifier.maturity = m;
        f.classifier.size = s;
        f.echo = fsm_test::Fixture::Echo::Fruit;
        bool droppedMidCycle = false;
        for (unsigned i = 0; i < 2'000u && f.sorter.state() != SystemState::LoggingAndReset; ++i) {
            if (f.sorter.state() == SystemState::ReleasingFruit) {
                f.echo = fsm_test::Fixture::Echo::Empty;
            }
            if (simulateDisconnectMidCycle && !droppedMidCycle && f.sorter.state() == SystemState::PositioningGuide) {
                wifiCtx.status = WifiTransportStatus::Disconnected;
                wifiCtx.ipv4 = 0u;
                droppedMidCycle = true;
            }
            f.step(4'000u);
            // Allow network I/O ONLY outside active sensing/motion states (never disturbs Option A).
            tickNetworkNonInterfering(f.sorter.state() == SystemState::Idle);
        }
        TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(SystemState::LoggingAndReset),
                                static_cast<uint8_t>(f.sorter.state()));
        f.step(4'000u);  // Publish CycleOutcome

        unsigned guard = 0;
        do {
            serialSink.txSpace = 512u;
            pipe.poll(f.sorter);
            ++guard;
        } while (pipe.hasPendingLog() && guard < 32u);

        f.step(4'000u);  // LoggingAndReset -> Idle
        TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(SystemState::Idle), static_cast<uint8_t>(f.sorter.state()));
        const auto view = pipe.displayView();
        TEST_ASSERT_TRUE(view.lastEvent.has_value());
        return *view.lastEvent;
    };

    // Cycles 1 & 2: Long offline startup (AP unavailable) -> sorting & logging work 100%, UptimeOnly timestamps.
    const auto ev1 = runCycleAndDrain(MaturityCategory::Mentah, SizeCategory::Kecil, false);
    const auto ev2 = runCycleAndDrain(MaturityCategory::SetengahMatang, SizeCategory::Sedang, false);
    StampedEventRecord st1{}, st2{};
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(NetworkError::Ok), static_cast<uint8_t>(net.stampEventRecord(ev1, st1)));
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(NetworkError::Ok), static_cast<uint8_t>(net.stampEventRecord(ev2, st2)));
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(TimestampSource::UptimeOnly), static_cast<uint8_t>(st1.timestamp.source));
    TEST_ASSERT_EQUAL_CHAR('\0', st1.stampedRecord.timestampIso[0]);

    // Bring AP & NTP online while Idle (advance past 15 s backoff in safe 4 ms ticks).
    wifiCtx.status = WifiTransportStatus::Connected;
    wifiCtx.ipv4 = 0xC0A80164u;
    constexpr int64_t kBaseEpoch = 1797163200LL;  // 2026-12-13T12:00:00Z -> 2026-12-13 19:00:00 WIB
    ntpCtx.hasResponse = true;
    ntpCtx.epochUtc = kBaseEpoch;
    ntpCtx.seq = 1u;
    for (unsigned i = 0; i < 4'000u && !net.isNtpSynchronized(); ++i) {
        f.step(4'000u);
        tickNetworkNonInterfering(true);
    }
    TEST_ASSERT_TRUE(net.isWifiConnected());
    TEST_ASSERT_TRUE(net.isNtpSynchronized());
    TEST_ASSERT_FALSE(net.isBlynkConnected());
    const uint32_t syncMs = millis();

    // Anti-backfill check: pre-sync Cycle 1 event MUST STILL resolve as UptimeOnly after NTP sync!
    ResolvedTimestamp recheckEv1{};
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(NetworkError::Ok),
                            static_cast<uint8_t>(net.resolveEventTimestamp(ev1.record.uptimeMs, recheckEv1)));
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(TimestampSource::UptimeOnly),
                            static_cast<uint8_t>(recheckEv1.source));

    // Cycle 3: Online + synced, with delayed Serial TX retry -> timestamp MUST reflect CycleOutcome::uptimeMs,
    // NOT the later retry completion time!
    f.classifier.maturity = MaturityCategory::Matang;
    f.classifier.size = SizeCategory::Besar;
    f.echo = fsm_test::Fixture::Echo::Fruit;
    f.until(SystemState::LoggingAndReset);
    f.step(4'000u);  // Publish Cycle 3 outcome at T3

    // Hold Serial TX full for 2,000 ms (500 x 4 ms ticks) before draining!
    for (unsigned i = 0; i < 500u; ++i) {
        serialSink.txSpace = 0u;
        pipe.poll(f.sorter);
        f.step(4'000u);
    }
    unsigned guard = 0;
    do {
        serialSink.txSpace = 512u;
        pipe.poll(f.sorter);
        ++guard;
    } while (pipe.hasPendingLog() && guard < 32u);
    f.step(4'000u);  // Back to Idle

    const auto ev3 = *pipe.displayView().lastEvent;
    const uint32_t resolvedNowMs = millis();
    TEST_ASSERT_TRUE(resolvedNowMs - ev3.record.uptimeMs >= 2'000u);  // Delayed by >= 2 s
    StampedEventRecord st3{};
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(NetworkError::Ok), static_cast<uint8_t>(net.stampEventRecord(ev3, st3)));
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(TimestampSource::WallClockUtcSynced),
                            static_cast<uint8_t>(st3.timestamp.source));
    const int64_t expectedEv3Epoch = kBaseEpoch + static_cast<int64_t>((ev3.record.uptimeMs - syncMs) / 1000u);
    TEST_ASSERT_EQUAL_INT64(expectedEv3Epoch, st3.timestamp.utcEpochSec);
    TEST_ASSERT_EQUAL_STRING(referenceFormatLocal(expectedEv3Epoch, 7 * 3600).c_str(), st3.stampedRecord.timestampIso);

    // Cycle 4: WiFi disconnects mid-sorting (PositioningGuide)! Sorting succeeds undisturbed; event 4 stamps Holdover.
    const auto ev4 = runCycleAndDrain(MaturityCategory::Matang, SizeCategory::Kecil, true);
    tickNetworkNonInterfering(true);  // Detect link loss cleanly in Idle
    TEST_ASSERT_FALSE(net.isWifiConnected());
    TEST_ASSERT_TRUE(net.isWallClockValid());

    StampedEventRecord st4{};
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(NetworkError::Ok), static_cast<uint8_t>(net.stampEventRecord(ev4, st4)));
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(TimestampSource::WallClockHoldover),
                            static_cast<uint8_t>(st4.timestamp.source));
    TEST_ASSERT_FALSE(st4.timestamp.wifiConnected);
    TEST_ASSERT_TRUE(std::strlen(st4.stampedRecord.timestampIso) == 19u);

    // Reconnect after 15 s backoff with +20 s forward NTP clock correction -> Cycle 5 succeeds, 0 duplicate outcomes!
    wifiCtx.status = WifiTransportStatus::Connected;
    wifiCtx.ipv4 = 0xC0A80164u;
    ntpCtx.seq = 2u;
    ntpCtx.epochUtc = kBaseEpoch + 120;  // Forward correction
    for (unsigned i = 0; i < 4'500u && net.status().syncCount < 2u; ++i) {
        f.step(4'000u);
        tickNetworkNonInterfering(true);
    }
    TEST_ASSERT_TRUE(net.isWifiConnected());
    TEST_ASSERT_EQUAL_UINT32(2u, net.status().syncCount);

    const auto ev5 = runCycleAndDrain(MaturityCategory::Mentah, SizeCategory::Sedang, false);
    StampedEventRecord st5{};
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(NetworkError::Ok), static_cast<uint8_t>(net.stampEventRecord(ev5, st5)));
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(TimestampSource::WallClockUtcSynced),
                            static_cast<uint8_t>(st5.timestamp.source));

    // Final exact verification: 5 fruits, 0 duplicates, 5 valid 24-column Stage 11 CSV rows, st3/st4 immutable.
    const auto snap = pipe.countersSnapshot();
    TEST_ASSERT_EQUAL_UINT32(2u, snap.mentahCount);
    TEST_ASSERT_EQUAL_UINT32(1u, snap.setengahMatangCount);
    TEST_ASSERT_EQUAL_UINT32(2u, snap.matangCount);
    TEST_ASSERT_EQUAL_UINT32(0u, snap.invalidCount);
    TEST_ASSERT_EQUAL_UINT32(5u, pipe.logger().emittedCount());

    const auto rows = splitCsvRows(serialSink.written);
    TEST_ASSERT_EQUAL_UINT(5u, rows.size());
    for (const auto& row : rows) {
        const auto parsed = event_log_test::parseSingleCsvRow(row.c_str(), row.size());
        TEST_ASSERT_TRUE(parsed.ok);
        TEST_ASSERT_EQUAL_UINT(kEventCsvColumnCount, parsed.fields.size());
    }
    TEST_ASSERT_EQUAL_INT64(expectedEv3Epoch, st3.timestamp.utcEpochSec);
}

inline void test_integration_network_timing_overrun_preserves_pipeline_and_counters() {
    VirtualClock clk;
    clk.setMs(1'000u);
    FakeWifiTransport wifi{&clk};
    FakeNtpTransport ntp{&clk};
    wifi.beginCostUs = 5'500u;  // Exceeds Option A 4,000 us

    NetworkTimeService net(clk.port(), wifi.port(), ntp.port());
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(NetworkError::Ok),
                            static_cast<uint8_t>(net.begin(makeValidConfig())));

    event_log_test::FakeSerialSink sink;
    sink.txSpace = 512u;
    SortingOutcomePipeline pipe(sink.port(), {EventLogFormat::CsvRow, 128u, false});
    pipe.ingest(event_log_test::makeValidSuccessOutcome(1u, 1u, 1'000u, MaturityCategory::Matang, SizeCategory::Sedang));
    while (pipe.hasPendingLog()) {
        sink.txSpace = 512u;
        pipe.pumpLogger();
    }

    const auto tickRes = net.tick(true);
    TEST_ASSERT_TRUE(tickRes.timingOverrun);
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(NetworkError::TimingOverrun), static_cast<uint8_t>(tickRes.error));
    TEST_ASSERT_EQUAL_UINT32(1u, pipe.countersSnapshot().matangCount);
    TEST_ASSERT_EQUAL_UINT32(1u, pipe.logger().emittedCount());
}

}  // namespace network_time_test
