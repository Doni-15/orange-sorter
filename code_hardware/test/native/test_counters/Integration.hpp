#pragma once

#include <limits>
#include <string>
#include <vector>
#include <unity.h>

#include "../test_sorting_fsm/Fixture.hpp"
#include "Behavior.hpp"

namespace counter_test {

inline std::vector<std::string> splitCsvLines(const std::string& s) {
    std::vector<std::string> lines;
    std::size_t start = 0;
    while (start < s.size()) {
        const std::size_t nl = s.find('\n', start);
        if (nl == std::string::npos) {
            lines.push_back(s.substr(start));
            break;
        }
        lines.push_back(s.substr(start, nl - start + 1u));
        start = nl + 1u;
    }
    return lines;
}

inline void test_integration_single_consumer_backpressure_and_oled_sync_with_real_sorter() {
    Wire = {};
    test_oled::state = {};

    Display display;
    expectOledProbe();
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(DisplayError::Ok), static_cast<uint8_t>(display.begin()));

    fsm_test::Fixture f;
    f.boot();
    f.classifier.maturity = MaturityCategory::Matang;
    f.classifier.size = SizeCategory::Sedang;
    f.echo = fsm_test::Fixture::Echo::Fruit;
    f.until(SystemState::LoggingAndReset);
    f.step();  // Publish Cycle 1 outcome into OrangeSorter::outcome_

    event_log_test::FakeSerialSink sink;
    SortingOutcomePipeline pipe(sink.port(), {EventLogFormat::CsvRow, 24u, true});

    // 1. Sink unavailable -> poll() must NOT take outcome or increment counter.
    sink.isReady = false;
    auto r = pipe.poll(f.sorter);
    TEST_ASSERT_FALSE(r.consumedOutcome);
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(EventLogError::SinkUnavailable), static_cast<uint8_t>(r.logError));
    TEST_ASSERT_EQUAL_UINT32(0u, pipe.countersSnapshot().matangCount);
    f.step();
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(SystemState::LoggingAndReset), static_cast<uint8_t>(f.sorter.state()));

    // 2. Sink ready, TX full before header -> still holds backpressure, counter remains 0.
    sink.isReady = true;
    sink.txSpace = 0u;
    r = pipe.poll(f.sorter);
    TEST_ASSERT_FALSE(r.consumedOutcome);
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(EventLogError::PartialWrite), static_cast<uint8_t>(r.logError));
    TEST_ASSERT_EQUAL_UINT32(0u, pipe.countersSnapshot().matangCount);
    f.step();
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(SystemState::LoggingAndReset), static_cast<uint8_t>(f.sorter.state()));

    // 3. Flush CSV header in bounded chunks while outcome stays in OrangeSorter.
    sink.forceWriteCap = 12u;
    unsigned guard = 0;
    while (!pipe.logger().headerEmitted() && guard < 64u) {
        sink.txSpace = 32u;
        r = pipe.poll(f.sorter);
        TEST_ASSERT_FALSE(r.consumedOutcome);
        TEST_ASSERT_EQUAL_UINT32(0u, pipe.countersSnapshot().matangCount);
        f.step();
        TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(SystemState::LoggingAndReset), static_cast<uint8_t>(f.sorter.state()));
        ++guard;
    }
    TEST_ASSERT_TRUE(pipe.logger().headerEmitted());

    // 4. Post-header TX full (txSpace == 0) STILL preserves backpressure (no premature takeOutcome!).
    sink.txSpace = 0u;
    r = pipe.poll(f.sorter);
    TEST_ASSERT_FALSE(r.consumedOutcome);
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(EventLogError::PartialWrite), static_cast<uint8_t>(r.logError));
    TEST_ASSERT_EQUAL_UINT32(0u, pipe.countersSnapshot().matangCount);
    f.step();
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(SystemState::LoggingAndReset), static_cast<uint8_t>(f.sorter.state()));

    // 5. Open TX space: single poll() consumes Cycle 1, increments matangCount ONCE, begins partial write.
    sink.txSpace = 32u;
    r = pipe.poll(f.sorter);
    TEST_ASSERT_TRUE(r.consumedOutcome);
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(CounterError::Ok), static_cast<uint8_t>(r.counterError));
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(EventLogError::PartialWrite), static_cast<uint8_t>(r.logError));
    TEST_ASSERT_TRUE(pipe.hasPendingLog());
    TEST_ASSERT_EQUAL_UINT32(1u, pipe.countersSnapshot().matangCount);
    TEST_ASSERT_TRUE(r.displayDirty);

    // OLED sync MUST be deferred while OrangeSorter is still in LoggingAndReset!
    bool flushed = true;
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(DisplayError::Ok),
                            static_cast<uint8_t>(pipe.syncDisplayIfAllowed(display, f.sorter.state(), !f.active, false, flushed)));
    TEST_ASSERT_FALSE(flushed);

    // OrangeSorter transitions to Idle while Cycle 1 log is still draining.
    f.step();
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(SystemState::Idle), static_cast<uint8_t>(f.sorter.state()));

    // Option A (C-01): Armed Idle MUST ALSO defer full ~92 ms OLED flush!
    // If a mutation permits flushing in Idle, advancing test_clock by 92,000 us immediately triggers
    // an OrangeSorter Timing fault on the next step().
    flushed = false;
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(DisplayError::Ok),
                            static_cast<uint8_t>(pipe.syncDisplayIfAllowed(display, f.sorter.state(), !f.active, false, flushed)));
    TEST_ASSERT_FALSE(flushed);
    if (flushed) {
        test_clock::advance(92'000u);
    }
    f.step();
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(SystemState::Idle), static_cast<uint8_t>(f.sorter.state()));

    // Start & finish Cycle 2 (Mentah) while Cycle 1 log is STILL pending -> Cycle 2 stays in LoggingAndReset!
    f.classifier.maturity = MaturityCategory::Mentah;
    f.classifier.size = SizeCategory::Kecil;
    f.echo = fsm_test::Fixture::Echo::Fruit;
    f.until(SystemState::LoggingAndReset);
    f.step();  // Publish Cycle 2 outcome

    // Inject transient SinkError during Cycle 1 retry -> counter MUST stay (0, 0, 1, 0) and Cycle 2 stays in sorter!
    sink.txSpace = 32u;
    sink.failNextWriteZero = true;
    r = pipe.poll(f.sorter);
    TEST_ASSERT_FALSE(r.consumedOutcome);
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(EventLogError::SinkError), static_cast<uint8_t>(r.logError));
    TEST_ASSERT_EQUAL_UINT32(0u, pipe.countersSnapshot().mentahCount);
    TEST_ASSERT_EQUAL_UINT32(1u, pipe.countersSnapshot().matangCount);
    f.step();
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(SystemState::LoggingAndReset), static_cast<uint8_t>(f.sorter.state()));

    // Finish draining Cycle 1 -> every retry keeps Cycle 2 in OrangeSorter and counters at (0, 0, 1, 0).
    guard = 0;
    while (pipe.hasPendingLog() && guard < 64u) {
        sink.txSpace = 32u;
        r = pipe.poll(f.sorter);
        TEST_ASSERT_FALSE(r.consumedOutcome);
        TEST_ASSERT_EQUAL_UINT32(0u, pipe.countersSnapshot().mentahCount);
        TEST_ASSERT_EQUAL_UINT32(1u, pipe.countersSnapshot().matangCount);
        f.step();
        TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(SystemState::LoggingAndReset), static_cast<uint8_t>(f.sorter.state()));
        ++guard;
    }
    TEST_ASSERT_EQUAL_UINT32(1u, pipe.logger().emittedCount());

    // Now poll() consumes Cycle 2 (Mentah), increments mentahCount=1, drains log, and returns sorter to Idle.
    sink.forceWriteCap.reset();
    guard = 0;
    do {
        sink.txSpace = 512u;
        r = pipe.poll(f.sorter);
        ++guard;
    } while (pipe.hasPendingLog() && guard < 32u);
    f.step();
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(SystemState::Idle), static_cast<uint8_t>(f.sorter.state()));

    // In armed Idle, full ~92 ms OLED flush stays deferred (Option A) and OrangeSorter remains healthy.
    flushed = false;
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(DisplayError::Ok),
                            static_cast<uint8_t>(pipe.syncDisplayIfAllowed(display, f.sorter.state(), !f.active, false, flushed)));
    TEST_ASSERT_FALSE(flushed);
    if (flushed) {
        test_clock::advance(92'000u);
    }
    f.step();
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(SystemState::Idle), static_cast<uint8_t>(f.sorter.state()));

    // Enter quiescent Hold state (sensorBusIdle=true): full OLED flush now succeeds and shows (W1=1, W2=0, W3=1, INV=0).
    expectOledProbe();
    flushed = false;
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(DisplayError::Ok),
                            static_cast<uint8_t>(pipe.syncDisplayIfAllowed(display, SystemState::Hold, !f.active, false, flushed)));
    TEST_ASSERT_TRUE(flushed);
    assertOledRow(6, "1 0");
    assertOledRow(7, "1 0");

    // Verify exact CSV lines (1 header + 2 rows).
    const auto lines = splitCsvLines(sink.written);
    TEST_ASSERT_EQUAL_UINT(3u, lines.size());
    TEST_ASSERT_EQUAL_STRING((std::string(kEventCsvHeader) + "\n").c_str(), lines[0].c_str());
    const auto p1 = event_log_test::parseSingleCsvRow(lines[1].c_str(), lines[1].size());
    const auto p2 = event_log_test::parseSingleCsvRow(lines[2].c_str(), lines[2].size());
    TEST_ASSERT_TRUE(p1.ok && p2.ok);
    TEST_ASSERT_EQUAL_STRING("W3_MATANG", p1.fields[16].c_str());
    TEST_ASSERT_EQUAL_STRING("W1_MENTAH", p2.fields[16].c_str());
}

inline void test_integration_18_mixed_consecutive_fruits_including_fault_after_exit_and_rejected() {
    Wire = {};
    test_oled::state = {};

    Display display;
    expectOledProbe();
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(DisplayError::Ok), static_cast<uint8_t>(display.begin()));

    fsm_test::Fixture f;
    f.boot();

    event_log_test::FakeSerialSink sink;
    SortingOutcomePipeline pipe(sink.port(), {EventLogFormat::CsvRow, 64u, false});

    auto drainCycle = [&]() -> PipelineStepResult {
        PipelineStepResult first{};
        bool capturedFirst = false;
        unsigned guard = 0;
        do {
            sink.txSpace = 512u;
            const auto step = pipe.poll(f.sorter);
            if (!capturedFirst && step.consumedOutcome) {
                first = step;
                capturedFirst = true;
            }
            ++guard;
        } while (pipe.hasPendingLog() && guard < 32u);
        TEST_ASSERT_TRUE(capturedFirst);
        return first;
    };

    // 1..15: 15 consecutive successful oranges (5 Mentah, 5 SetengahMatang, 5 Matang across sizes).
    const MaturityCategory mats[3] = {
        MaturityCategory::Mentah, MaturityCategory::SetengahMatang, MaturityCategory::Matang
    };
    const SizeCategory sizes[3] = {
        SizeCategory::Kecil, SizeCategory::Sedang, SizeCategory::Besar
    };
    for (unsigned i = 0; i < 15u; ++i) {
        f.classifier.maturity = mats[i % 3u];
        f.classifier.size = sizes[(i / 3u) % 3u];
        f.echo = fsm_test::Fixture::Echo::Fruit;
        f.until(SystemState::LoggingAndReset);
        f.step();  // Publish outcome
        const auto res = drainCycle();
        TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(CounterError::Ok), static_cast<uint8_t>(res.counterError));
        TEST_ASSERT_TRUE(res.counterUpdate.completedCycle);
        TEST_ASSERT_FALSE(res.counterUpdate.faultAfterExit);
        TEST_ASSERT_FALSE(res.counterUpdate.physicalArrivalConfirmed);
        f.step();  // LoggingAndReset -> Idle
        TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(SystemState::Idle), static_cast<uint8_t>(f.sorter.state()));
    }
    TEST_ASSERT_EQUAL_UINT32(5u, pipe.countersSnapshot().mentahCount);
    TEST_ASSERT_EQUAL_UINT32(5u, pipe.countersSnapshot().setengahMatangCount);
    TEST_ASSERT_EQUAL_UINT32(5u, pipe.countersSnapshot().matangCount);
    TEST_ASSERT_EQUAL_UINT32(0u, pipe.countersSnapshot().invalidCount);

    // 16: Rejected cycle (Unknown maturity -> Hold) -> invalidCount = 1.
    f.classifier.maturity = MaturityCategory::Unknown;
    f.classifier.size = SizeCategory::Sedang;
    f.echo = fsm_test::Fixture::Echo::Fruit;
    f.until(SystemState::Hold);
    {
        const auto res = drainCycle();
        TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(CounterBucket::Invalid),
                                static_cast<uint8_t>(res.counterUpdate.bucket));
        TEST_ASSERT_FALSE(res.counterUpdate.confirmedExit);
    }
    f.echo = fsm_test::Fixture::Echo::Empty;
    TEST_ASSERT_TRUE(f.sorter.begin());
    f.until(SystemState::Idle);

    // 17: Fault BEFORE confirmed exit (operator Stop during PositioningGuide) -> invalidCount = 2.
    f.classifier.maturity = MaturityCategory::Mentah;
    f.classifier.size = SizeCategory::Besar;
    f.echo = fsm_test::Fixture::Echo::Fruit;
    f.until(SystemState::PositioningGuide);
    f.step();
    f.permission.stop = true;
    f.step();
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(SystemState::Fault), static_cast<uint8_t>(f.sorter.state()));
    {
        const auto res = drainCycle();
        TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(CounterBucket::Invalid),
                                static_cast<uint8_t>(res.counterUpdate.bucket));
        TEST_ASSERT_FALSE(res.counterUpdate.confirmedExit);
        TEST_ASSERT_FALSE(res.counterUpdate.faultAfterExit);
    }
    f.permission.stop = false;
    f.echo = fsm_test::Fixture::Echo::Empty;
    TEST_ASSERT_TRUE(f.sorter.begin());
    f.until(SystemState::Idle);

    // 18: Fault AFTER confirmed exit (operator Stop during WaitingClearance after Matang/Besar exited)!
    // Must increment matangCount to 6 (NO lost count!), record faultAfterExit=true, completedCycle=false,
    // and NOT increment invalidCount!
    f.classifier.maturity = MaturityCategory::Matang;
    f.classifier.size = SizeCategory::Besar;
    f.echo = fsm_test::Fixture::Echo::Fruit;
    f.until(SystemState::WaitingClearance);  // chamberExit is already confirmed in WaitingSettle!
    f.permission.stop = true;
    f.step();
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(SystemState::Fault), static_cast<uint8_t>(f.sorter.state()));
    {
        const auto res = drainCycle();
        TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(CounterError::Ok), static_cast<uint8_t>(res.counterError));
        TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(CounterBucket::Matang),
                                static_cast<uint8_t>(res.counterUpdate.bucket));
        TEST_ASSERT_TRUE(res.counterUpdate.confirmedExit);
        TEST_ASSERT_TRUE(res.counterUpdate.faultAfterExit);
        TEST_ASSERT_FALSE(res.counterUpdate.completedCycle);
        TEST_ASSERT_FALSE(res.counterUpdate.physicalArrivalConfirmed);
    }

    // Final exact verification across counters, diagnostics, CSV log, and OLED frame in Fault state!
    const auto snap = pipe.countersSnapshot();
    const auto diag = pipe.counterDiagnostics();
    TEST_ASSERT_EQUAL_UINT32(5u, snap.mentahCount);
    TEST_ASSERT_EQUAL_UINT32(5u, snap.setengahMatangCount);
    TEST_ASSERT_EQUAL_UINT32(6u, snap.matangCount);
    TEST_ASSERT_EQUAL_UINT32(2u, snap.invalidCount);
    TEST_ASSERT_EQUAL_UINT32(18u, diag.totalAccountedCycles);
    TEST_ASSERT_EQUAL_UINT32(16u, diag.confirmedExitCycles);
    TEST_ASSERT_EQUAL_UINT32(15u, diag.completedSuccessCycles);
    TEST_ASSERT_EQUAL_UINT32(1u, diag.faultAfterExitCycles);
    TEST_ASSERT_EQUAL_UINT32(2u, diag.rejectedOrFaultBeforeExitCycles);
    TEST_ASSERT_EQUAL_UINT32(18u, pipe.logger().emittedCount());

    const auto lines = splitCsvLines(sink.written);
    TEST_ASSERT_EQUAL_UINT(18u, lines.size());
    const auto lastRow = event_log_test::parseSingleCsvRow(lines[17].c_str(), lines[17].size());
    TEST_ASSERT_TRUE(lastRow.ok);
    TEST_ASSERT_EQUAL_STRING("FAULT", lastRow.fields[4].c_str());
    TEST_ASSERT_EQUAL_STRING("STOP", lastRow.fields[5].c_str());
    TEST_ASSERT_EQUAL_STRING("W3_MATANG", lastRow.fields[16].c_str());
    TEST_ASSERT_EQUAL_STRING("1", lastRow.fields[20].c_str());  // chamber_exit=1

    expectOledProbe();
    bool flushed = false;
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(DisplayError::Ok),
                            static_cast<uint8_t>(pipe.syncDisplayIfAllowed(display, f.sorter.state(), !f.active, false, flushed)));
    TEST_ASSERT_TRUE(flushed);
    assertOledRow(6, "5 5");
    assertOledRow(7, "6 2");
}

inline void test_integration_sequence_rollover_and_session_restart_with_real_sorter() {
    event_log_test::FakeSerialSink sink;
    SortingOutcomePipeline pipe(sink.port(), {EventLogFormat::CsvRow, 64u, false});

    // Session 1: OrangeSorter starts at UINT32_MAX -> 1 -> 2 (3 fruits across rollover).
    {
        fsm_test::Fixture f(0, fsm_test::kProfile, fsm_test::kPolicy, std::numeric_limits<uint32_t>::max());
        f.boot();
        for (unsigned n = 0; n < 3u; ++n) {
            f.classifier.maturity = MaturityCategory::SetengahMatang;
            f.classifier.size = SizeCategory::Sedang;
            f.echo = fsm_test::Fixture::Echo::Fruit;
            f.until(SystemState::LoggingAndReset);
            f.step();
            unsigned guard = 0;
            do {
                sink.txSpace = 512u;
                pipe.poll(f.sorter);
                ++guard;
            } while (pipe.hasPendingLog() && guard < 32u);
            f.step();
            TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(SystemState::Idle), static_cast<uint8_t>(f.sorter.state()));
        }
        TEST_ASSERT_EQUAL_UINT32(3u, pipe.countersSnapshot().setengahMatangCount);
        TEST_ASSERT_EQUAL_UINT32(2u, pipe.counters().lastSeenCycleId());
        TEST_ASSERT_EQUAL_UINT32(3u, pipe.logger().emittedCount());
    }

    // Session 2: Explicit resetSession() + fresh OrangeSorter starting at cycleId=1.
    pipe.resetSession();
    sink.written.clear();
    {
        fsm_test::Fixture f2(0, fsm_test::kProfile, fsm_test::kPolicy, 1u);
        f2.boot();
        f2.classifier.maturity = MaturityCategory::Mentah;
        f2.classifier.size = SizeCategory::Kecil;
        f2.echo = fsm_test::Fixture::Echo::Fruit;
        f2.until(SystemState::LoggingAndReset);
        f2.step();
        unsigned guard = 0;
        do {
            sink.txSpace = 512u;
            pipe.poll(f2.sorter);
            ++guard;
        } while (pipe.hasPendingLog() && guard < 32u);
        f2.step();
        TEST_ASSERT_EQUAL_UINT32(1u, pipe.countersSnapshot().mentahCount);
        TEST_ASSERT_EQUAL_UINT32(0u, pipe.countersSnapshot().setengahMatangCount);
        TEST_ASSERT_EQUAL_UINT32(1u, pipe.logger().emittedCount());
    }
}

inline void test_integration_option_a_fault_drain_defers_oled_until_sensor_bus_idle() {
    Wire = {};
    test_oled::state = {};

    Display display;
    expectOledProbe();
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(DisplayError::Ok), static_cast<uint8_t>(display.begin()));

    fsm_test::Fixture f;
    f.boot();
    f.readyAfterMs = 100u;
    f.admit();  // Now in Measuring with f.active == true!
    TEST_ASSERT_TRUE(f.active);

    // Stop mid-Measuring: OrangeSorter enters Fault while sensor acquisition is still active (needs bounded Wire drain).
    f.permission.stop = true;
    f.step();
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(SystemState::Fault), static_cast<uint8_t>(f.sorter.state()));
    TEST_ASSERT_TRUE(f.active);
    TEST_ASSERT_EQUAL_UINT(0u, f.abandons);

    event_log_test::FakeSerialSink sink;
    sink.txSpace = 512u;
    SortingOutcomePipeline pipe(sink.port(), {EventLogFormat::CsvRow, 128u, false});
    const auto r = pipe.poll(f.sorter);
    TEST_ASSERT_TRUE(r.consumedOutcome);
    TEST_ASSERT_EQUAL_UINT32(1u, pipe.countersSnapshot().invalidCount);
    TEST_ASSERT_TRUE(pipe.displayView().dirty);

    // Option A (C-01b): While f.active == true (sensorBusIdle == false), full ~92 ms OLED flush MUST be deferred!
    // If flushed prematurely, the 92 ms stall forces OrangeSorter Fault-drain to abandon the sensor!
    bool flushed = false;
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(DisplayError::Ok),
                            static_cast<uint8_t>(pipe.syncDisplayIfAllowed(display, f.sorter.state(), !f.active, false, flushed)));
    TEST_ASSERT_FALSE(flushed);
    if (flushed) {
        test_clock::advance(92'000u);
    }

    // Bounded Fault-drain completes cleanly on the next tick without abandon().
    f.step();
    TEST_ASSERT_FALSE(f.active);
    TEST_ASSERT_EQUAL_UINT(0u, f.abandons);

    // Now sensorBusIdle == true in Fault: full OLED flush succeeds cleanly!
    expectOledProbe();
    flushed = false;
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(DisplayError::Ok),
                            static_cast<uint8_t>(pipe.syncDisplayIfAllowed(display, f.sorter.state(), !f.active, false, flushed)));
    TEST_ASSERT_TRUE(flushed);
    assertOledRow(6, "0 0");
    assertOledRow(7, "0 1");
}

inline void test_integration_poll_edge_cases_1byte_eventline_overflow_duplicate_and_guards() {
    // 1. poll() when Idle (no outcome), InvalidConfig, and unbound SerialOutputPort{}.
    {
        fsm_test::Fixture f;
        f.boot();
        event_log_test::FakeSerialSink sink;
        sink.txSpace = 512u;

        SortingOutcomePipeline idlePipe(sink.port(), {EventLogFormat::CsvRow, 32u, false});
        const auto idleRes = idlePipe.poll(f.sorter);
        TEST_ASSERT_FALSE(idleRes.consumedOutcome);
        TEST_ASSERT_FALSE(idleRes.logAccepted);
        TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(EventLogError::Ok), static_cast<uint8_t>(idleRes.logError));
        TEST_ASSERT_EQUAL_UINT(0u, sink.writeCalls);

        // Produce a real outcome and verify InvalidConfig and Unbound sink preserve it in OrangeSorter.
        f.echo = fsm_test::Fixture::Echo::Fruit;
        f.until(SystemState::LoggingAndReset);
        f.step();

        SortingOutcomePipeline badCfg(sink.port(), {EventLogFormat::CsvRow, 0u, false});
        const auto badRes = badCfg.poll(f.sorter);
        TEST_ASSERT_FALSE(badRes.consumedOutcome);
        TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(EventLogError::InvalidConfig), static_cast<uint8_t>(badRes.logError));
        f.step();
        TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(SystemState::LoggingAndReset), static_cast<uint8_t>(f.sorter.state()));

        SortingOutcomePipeline unbound(SerialOutputPort{}, {EventLogFormat::CsvRow, 32u, false});
        const auto unbRes = unbound.poll(f.sorter);
        TEST_ASSERT_FALSE(unbRes.consumedOutcome);
        TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(EventLogError::SinkUnavailable), static_cast<uint8_t>(unbRes.logError));
        f.step();
        TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(SystemState::LoggingAndReset), static_cast<uint8_t>(f.sorter.state()));

        // 2. 1-byte-at-a-time partial write via poll(): zero counter re-increment across every single byte!
        sink.forceWriteCap = 1u;
        SortingOutcomePipeline oneBytePipe(sink.port(), {EventLogFormat::CsvRow, 1u, false});
        unsigned byteSteps = 0;
        do {
            sink.txSpace = 1u;
            const auto st = oneBytePipe.poll(f.sorter);
            TEST_ASSERT_TRUE(st.logError == EventLogError::PartialWrite || st.logError == EventLogError::Ok);
            TEST_ASSERT_EQUAL_UINT32(1u, oneBytePipe.countersSnapshot().matangCount);
            ++byteSteps;
        } while (oneBytePipe.hasPendingLog() && byteSteps < 512u);
        TEST_ASSERT_TRUE(byteSteps > 100u);
        TEST_ASSERT_EQUAL_UINT32(1u, oneBytePipe.logger().emittedCount());
        const auto parsed = event_log_test::parseSingleCsvRow(sink.written.c_str(), sink.written.size());
        TEST_ASSERT_TRUE(parsed.ok);
        TEST_ASSERT_EQUAL_UINT(kEventCsvColumnCount, parsed.fields.size());
    }

    // 3. EventLine mode with emitCsvHeaderFirst=true suppresses CSV header and matches golden EventLine.
    {
        fsm_test::Fixture f;
        f.boot();
        f.classifier.maturity = MaturityCategory::SetengahMatang;
        f.classifier.size = SizeCategory::Sedang;
        f.echo = fsm_test::Fixture::Echo::Fruit;
        f.until(SystemState::LoggingAndReset);
        f.step();

        event_log_test::FakeSerialSink sink;
        SortingOutcomePipeline linePipe(sink.port(), {EventLogFormat::EventLine, 64u, true});
        unsigned guard = 0;
        do {
            sink.txSpace = 512u;
            linePipe.poll(f.sorter);
            ++guard;
        } while (linePipe.hasPendingLog() && guard < 32u);
        TEST_ASSERT_FALSE(linePipe.logger().headerEmitted());
        TEST_ASSERT_EQUAL_UINT32(1u, linePipe.countersSnapshot().setengahMatangCount);
        TEST_ASSERT_EQUAL_UINT32(1u, linePipe.logger().emittedCount());
        const auto ev = linePipe.displayView().lastEvent;
        TEST_ASSERT_TRUE(ev.has_value());
        const std::string expectedLine = event_log_test::buildExpectedGoldenEventLine(
            ev->record.sequenceId, ev->attemptId, ev->record.uptimeMs,
            "SUCCESS", "NONE", ev->record.measurement.color, ev->record.measurement.size,
            "SEDANG", "SETENGAH_MATANG", "NOT_APPLICABLE", "W2_SETENGAH_MATANG", 0.0f,
            true, true, true, 42u, "SYNTHETIC", "test-model-v1");
        TEST_ASSERT_EQUAL_STRING(expectedLine.c_str(), sink.written.c_str());
    }

    // 4. CounterOverflow via poll(OrangeSorter&) + subsequent non-saturated bucket succeeds.
    {
        constexpr uint32_t kMax = std::numeric_limits<uint32_t>::max();
        fsm_test::Fixture f;
        f.boot();

        event_log_test::FakeSerialSink sink;
        sink.txSpace = 512u;
        SortingOutcomePipeline ovPipe(sink.port(), {EventLogFormat::CsvRow, 128u, false}, {kMax, 0u, 0u, 0u});

        // Cycle 1: Mentah hits CounterOverflow -> saturated at kMax, logAccepted=false, 0 bytes emitted.
        f.classifier.maturity = MaturityCategory::Mentah;
        f.classifier.size = SizeCategory::Kecil;
        f.echo = fsm_test::Fixture::Echo::Fruit;
        f.until(SystemState::LoggingAndReset);
        f.step();
        const auto ovStep = ovPipe.poll(f.sorter);
        TEST_ASSERT_TRUE(ovStep.consumedOutcome);
        TEST_ASSERT_FALSE(ovStep.logAccepted);
        TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(CounterError::CounterOverflow),
                                static_cast<uint8_t>(ovStep.counterError));
        TEST_ASSERT_EQUAL_UINT32(kMax, ovPipe.countersSnapshot().mentahCount);
        TEST_ASSERT_TRUE(ovPipe.counterDiagnostics().overflowDetected);
        TEST_ASSERT_EQUAL_UINT32(0u, ovPipe.logger().emittedCount());
        f.step();  // Sorter returns to Idle after outcome was drained
        TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(SystemState::Idle), static_cast<uint8_t>(f.sorter.state()));

        // Cycle 2: Matang (non-saturated bucket) succeeds cleanly!
        f.classifier.maturity = MaturityCategory::Matang;
        f.classifier.size = SizeCategory::Besar;
        f.echo = fsm_test::Fixture::Echo::Fruit;
        f.until(SystemState::LoggingAndReset);
        f.step();
        unsigned guard = 0;
        do {
            sink.txSpace = 512u;
            ovPipe.poll(f.sorter);
            ++guard;
        } while (ovPipe.hasPendingLog() && guard < 32u);
        TEST_ASSERT_EQUAL_UINT32(kMax, ovPipe.countersSnapshot().mentahCount);
        TEST_ASSERT_EQUAL_UINT32(1u, ovPipe.countersSnapshot().matangCount);
        TEST_ASSERT_EQUAL_UINT32(1u, ovPipe.logger().emittedCount());
    }

    // 5. DuplicateCycle via poll() when a reconstructed OrangeSorter restarts at cycleId=1 without resetSession().
    {
        event_log_test::FakeSerialSink sink;
        SortingOutcomePipeline dupPipe(sink.port(), {EventLogFormat::CsvRow, 128u, false});
        {
            fsm_test::Fixture f1(0, fsm_test::kProfile, fsm_test::kPolicy, 1u);
            f1.boot();
            f1.echo = fsm_test::Fixture::Echo::Fruit;
            f1.until(SystemState::LoggingAndReset);
            f1.step();
            do {
                sink.txSpace = 512u;
                dupPipe.poll(f1.sorter);
            } while (dupPipe.hasPendingLog());
            TEST_ASSERT_EQUAL_UINT32(1u, dupPipe.countersSnapshot().matangCount);
        }
        {
            fsm_test::Fixture f2(0, fsm_test::kProfile, fsm_test::kPolicy, 1u);
            f2.boot();
            f2.echo = fsm_test::Fixture::Echo::Fruit;
            f2.until(SystemState::LoggingAndReset);
            f2.step();
            sink.txSpace = 512u;
            const auto dupRes = dupPipe.poll(f2.sorter);
            TEST_ASSERT_TRUE(dupRes.consumedOutcome);
            TEST_ASSERT_FALSE(dupRes.logAccepted);
            TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(CounterError::DuplicateCycle),
                                    static_cast<uint8_t>(dupRes.counterError));
            TEST_ASSERT_EQUAL_UINT32(1u, dupPipe.countersSnapshot().matangCount);
            TEST_ASSERT_EQUAL_UINT32(1u, dupPipe.logger().emittedCount());
        }
    }
}

}  // namespace counter_test
