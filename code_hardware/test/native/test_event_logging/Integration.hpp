#pragma once

#include <limits>
#include <sstream>
#include <string>
#include <vector>
#include <unity.h>

#include "../test_sorting_fsm/Fixture.hpp"
#include "Oracle.hpp"

namespace event_log_test {

inline std::vector<std::string> splitLinesWithNewline(const std::string& s) {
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

inline void test_integration_backpressure_partial_writes_and_header_first_with_real_sorter() {
    fsm_test::Fixture f;
    f.boot();
    f.classifier.maturity = MaturityCategory::Matang;
    f.classifier.size = SizeCategory::Sedang;
    f.echo = fsm_test::Fixture::Echo::Fruit;
    f.until(SystemState::LoggingAndReset);
    f.step();  // Publish CycleOutcome into OrangeSorter::outcome_

    FakeSerialSink sink;
    EventLoggerConfig cfg{};
    cfg.format = EventLogFormat::CsvRow;
    cfg.maxBytesPerPump = 24u;
    cfg.emitCsvHeaderFirst = true;
    SortingEventLogger logger(sink.port(), cfg);

    // 1. Sink unavailable -> pollFrom must NOT take outcome from OrangeSorter (backpressure preserved).
    sink.isReady = false;
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(EventLogError::SinkUnavailable),
                            static_cast<uint8_t>(logger.pollFrom(f.sorter)));
    f.step();
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(SystemState::LoggingAndReset),
                            static_cast<uint8_t>(f.sorter.state()));
    TEST_ASSERT_EQUAL_UINT(0u, sink.writeCalls);

    // 2. Sink ready but TX buffer full -> pollFrom must NOT take outcome from OrangeSorter.
    sink.isReady = true;
    sink.txSpace = 0u;
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(EventLogError::PartialWrite),
                            static_cast<uint8_t>(logger.pollFrom(f.sorter)));
    f.step();
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(SystemState::LoggingAndReset),
                            static_cast<uint8_t>(f.sorter.state()));
    TEST_ASSERT_EQUAL_UINT(0u, sink.writeCalls);

    // 3. Open small TX chunks: header flushes first while outcome stays safely in OrangeSorter.
    sink.forceWriteCap = 12u;
    unsigned headerPumps = 0;
    while (!logger.headerEmitted() && headerPumps < 64u) {
        sink.txSpace = 32u;
        const auto err = logger.pollFrom(f.sorter);
        TEST_ASSERT_TRUE(err == EventLogError::PartialWrite || err == EventLogError::Ok);
        f.step();
        // Outcome still held in OrangeSorter until header completes!
        TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(SystemState::LoggingAndReset),
                                static_cast<uint8_t>(f.sorter.state()));
        ++headerPumps;
    }
    TEST_ASSERT_TRUE(logger.headerEmitted());
    TEST_ASSERT_EQUAL_UINT32(0u, logger.emittedCount());

    // 3b. Even AFTER header is emitted, full TX buffer (txSpace == 0) must still preserve
    // OrangeSorter backpressure and MUST NOT call sorter.takeOutcome()!
    sink.txSpace = 0u;
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(EventLogError::PartialWrite),
                            static_cast<uint8_t>(logger.pollFrom(f.sorter)));
    TEST_ASSERT_FALSE(logger.hasPending());
    TEST_ASSERT_EQUAL_UINT32(0u, logger.lastAcceptedCycleId());
    f.step();
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(SystemState::LoggingAndReset),
                            static_cast<uint8_t>(f.sorter.state()));

    // 4. Next pollFrom takes the outcome and begins bounded chunked writes.
    sink.txSpace = 32u;
    const auto takeErr = logger.pollFrom(f.sorter);
    TEST_ASSERT_TRUE(takeErr == EventLogError::PartialWrite || takeErr == EventLogError::Ok);
    TEST_ASSERT_EQUAL_UINT32(1u, logger.lastAcceptedCycleId());

    // Now OrangeSorter is free to return to Idle while logger drains remaining bytes.
    f.step();
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(SystemState::Idle),
                            static_cast<uint8_t>(f.sorter.state()));

    unsigned rowPumps = 0;
    while (logger.hasPending() && rowPumps < 64u) {
        sink.txSpace = 32u;
        const auto err = logger.pollFrom(f.sorter);
        TEST_ASSERT_TRUE(err == EventLogError::PartialWrite || err == EventLogError::Ok);
        ++rowPumps;
    }
    TEST_ASSERT_FALSE(logger.hasPending());
    TEST_ASSERT_EQUAL_UINT32(1u, logger.emittedCount());
    TEST_ASSERT_EQUAL_UINT32(1u, logger.lastCompletedCycleId());

    // Verify bounded write invariant on every single Serial call.
    for (std::size_t req : sink.writeRequestSizes) {
        TEST_ASSERT_TRUE(req > 0u && req <= cfg.maxBytesPerPump);
    }

    // Verify exact 2 CSV lines: header + 24-column data row matching round-trip parser.
    const auto lines = splitLinesWithNewline(sink.written);
    TEST_ASSERT_EQUAL_UINT(2u, lines.size());
    TEST_ASSERT_EQUAL_STRING((std::string(kEventCsvHeader) + "\n").c_str(), lines[0].c_str());

    const auto parsed = parseSingleCsvRow(lines[1].c_str(), lines[1].size());
    TEST_ASSERT_TRUE(parsed.ok);
    TEST_ASSERT_EQUAL_UINT(kEventCsvColumnCount, parsed.fields.size());
    TEST_ASSERT_EQUAL_STRING("1", parsed.fields[0].c_str());
    TEST_ASSERT_EQUAL_STRING("1", parsed.fields[1].c_str());
    TEST_ASSERT_EQUAL_STRING("UPTIME_MS", parsed.fields[3].c_str());
    TEST_ASSERT_EQUAL_STRING("SUCCESS", parsed.fields[4].c_str());
    TEST_ASSERT_EQUAL_STRING("NONE", parsed.fields[5].c_str());
    TEST_ASSERT_EQUAL_STRING("200", parsed.fields[6].c_str());
    TEST_ASSERT_EQUAL_STRING("300", parsed.fields[7].c_str());
    TEST_ASSERT_EQUAL_STRING("400", parsed.fields[8].c_str());
    TEST_ASSERT_EQUAL_STRING("500", parsed.fields[9].c_str());
    TEST_ASSERT_EQUAL_STRING("100.00", parsed.fields[10].c_str());
    TEST_ASSERT_EQUAL_STRING("SEDANG", parsed.fields[13].c_str());
    TEST_ASSERT_EQUAL_STRING("MATANG", parsed.fields[14].c_str());
    TEST_ASSERT_EQUAL_STRING("STANDAR", parsed.fields[15].c_str());
    TEST_ASSERT_EQUAL_STRING("W3_MATANG", parsed.fields[16].c_str());
    TEST_ASSERT_EQUAL_STRING("35.0", parsed.fields[17].c_str());
    TEST_ASSERT_EQUAL_STRING("1", parsed.fields[18].c_str());
    TEST_ASSERT_EQUAL_STRING("1", parsed.fields[19].c_str());
    TEST_ASSERT_EQUAL_STRING("1", parsed.fields[20].c_str());
    TEST_ASSERT_EQUAL_STRING("42", parsed.fields[21].c_str());
    TEST_ASSERT_EQUAL_STRING("SYNTHETIC", parsed.fields[22].c_str());
    TEST_ASSERT_EQUAL_STRING("test-model-v1", parsed.fields[23].c_str());
}

inline void test_integration_multi_fruit_bins_rejected_fault_and_non_interference() {
    fsm_test::Fixture f;
    f.boot();

    FakeSerialSink sink;
    sink.txSpace = 512u;
    SortingEventLogger logger(sink.port(), {EventLogFormat::CsvRow, 32u, false});

    auto drainLogger = [&]() {
        unsigned guard = 0;
        EventLogError err = EventLogError::PartialWrite;
        do {
            sink.txSpace = 512u;
            const auto writesBefore = test_servo::writes.size();
            const auto clsCallsBefore = f.classifier.calls;
            const auto gateStateBefore = f.gate.state();
            const auto guideAngleBefore = f.guide.currentAngleDeg();
            const auto trackerBefore = f.tracker.view(millis());

            err = logger.pollFrom(f.sorter);

            // Invariant: logger MUST NEVER mutate classifier, actuators, or tracker.
            TEST_ASSERT_EQUAL_UINT(writesBefore, test_servo::writes.size());
            TEST_ASSERT_EQUAL_UINT(clsCallsBefore, f.classifier.calls);
            TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(gateStateBefore), static_cast<uint8_t>(f.gate.state()));
            TEST_ASSERT_FLOAT_WITHIN(0.001f, guideAngleBefore, f.guide.currentAngleDeg());
            TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(trackerBefore.state),
                                    static_cast<uint8_t>(f.tracker.view(millis()).state));
            TEST_ASSERT_EQUAL_UINT32(trackerBefore.cycleId, f.tracker.view(millis()).cycleId);
            ++guard;
        } while ((err == EventLogError::PartialWrite || logger.hasPending()) && guard < 64u);
        TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(EventLogError::Ok), static_cast<uint8_t>(err));
    };

    // Cycles 1..3: Nominal sorting across all 3 bins (W1, W2, W3).
    struct Case { MaturityCategory m; SizeCategory s; const char* bin; const char* grade; const char* deg; };
    const Case cases[3] = {
        {MaturityCategory::Mentah, SizeCategory::Kecil, "W1_MENTAH", "NOT_APPLICABLE", "-35.0"},
        {MaturityCategory::SetengahMatang, SizeCategory::Besar, "W2_SETENGAH_MATANG", "NOT_APPLICABLE", "0.0"},
        {MaturityCategory::Matang, SizeCategory::Besar, "W3_MATANG", "PREMIUM", "35.0"},
    };
    for (unsigned i = 0; i < 3u; ++i) {
        f.classifier.maturity = cases[i].m;
        f.classifier.size = cases[i].s;
        f.echo = fsm_test::Fixture::Echo::Fruit;
        f.until(SystemState::LoggingAndReset);
        f.step();  // Publish outcome
        drainLogger();
        f.step();  // Transition LoggingAndReset -> Idle
        TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(SystemState::Idle),
                                static_cast<uint8_t>(f.sorter.state()));
    }

    // Cycle 4: Rejected due to Unknown maturity -> Hold state; logger captures REJECTED without faking angle.
    f.classifier.maturity = MaturityCategory::Unknown;
    f.classifier.size = SizeCategory::Sedang;
    f.echo = fsm_test::Fixture::Echo::Fruit;
    f.until(SystemState::Hold);
    TEST_ASSERT_FALSE(f.sorter.begin());  // Backpressure: outcome still pending
    drainLogger();
    f.echo = fsm_test::Fixture::Echo::Empty;
    TEST_ASSERT_TRUE(f.sorter.begin());   // Recovery allowed once logger took outcome
    f.until(SystemState::Idle);

    // Cycle 5: Fault due to operator stop during PositioningGuide -> Fault state; logger captures FAULT/STOP.
    f.classifier.maturity = MaturityCategory::Matang;
    f.classifier.size = SizeCategory::Kecil;
    f.echo = fsm_test::Fixture::Echo::Fruit;
    f.until(SystemState::PositioningGuide);
    f.step();  // Advance guide slew slightly
    f.permission.stop = true;
    f.step();
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(SystemState::Fault),
                            static_cast<uint8_t>(f.sorter.state()));
    drainLogger();

    TEST_ASSERT_EQUAL_UINT32(5u, logger.emittedCount());
    const auto lines = splitLinesWithNewline(sink.written);
    TEST_ASSERT_EQUAL_UINT(5u, lines.size());

    for (unsigned i = 0; i < 3u; ++i) {
        const auto p = parseSingleCsvRow(lines[i].c_str(), lines[i].size());
        TEST_ASSERT_TRUE(p.ok);
        TEST_ASSERT_EQUAL_UINT(kEventCsvColumnCount, p.fields.size());
        TEST_ASSERT_EQUAL_STRING("SUCCESS", p.fields[4].c_str());
        TEST_ASSERT_EQUAL_STRING(cases[i].grade, p.fields[15].c_str());
        TEST_ASSERT_EQUAL_STRING(cases[i].bin, p.fields[16].c_str());
        TEST_ASSERT_EQUAL_STRING(cases[i].deg, p.fields[17].c_str());
        TEST_ASSERT_EQUAL_STRING("1", p.fields[20].c_str());
    }

    const auto pRej = parseSingleCsvRow(lines[3].c_str(), lines[3].size());
    TEST_ASSERT_TRUE(pRej.ok);
    TEST_ASSERT_EQUAL_STRING("REJECTED", pRej.fields[4].c_str());
    TEST_ASSERT_EQUAL_STRING("CLASSIFICATION", pRej.fields[5].c_str());
    // Measurement was captured before classification admission rejected Unknown maturity;
    // labels, route, and guide angle remain honestly empty (never fabricated).
    TEST_ASSERT_EQUAL_STRING("200", pRej.fields[6].c_str());
    TEST_ASSERT_EQUAL_STRING("100.00", pRej.fields[10].c_str());
    TEST_ASSERT_EQUAL_STRING("", pRej.fields[13].c_str());
    TEST_ASSERT_EQUAL_STRING("", pRej.fields[14].c_str());
    TEST_ASSERT_EQUAL_STRING("", pRej.fields[15].c_str());
    TEST_ASSERT_EQUAL_STRING("", pRej.fields[16].c_str());
    TEST_ASSERT_EQUAL_STRING("", pRej.fields[17].c_str());
    TEST_ASSERT_EQUAL_STRING("0", pRej.fields[20].c_str());

    const auto pFault = parseSingleCsvRow(lines[4].c_str(), lines[4].size());
    TEST_ASSERT_TRUE(pFault.ok);
    TEST_ASSERT_EQUAL_STRING("FAULT", pFault.fields[4].c_str());
    TEST_ASSERT_EQUAL_STRING("STOP", pFault.fields[5].c_str());
    TEST_ASSERT_EQUAL_STRING("W3_MATANG", pFault.fields[16].c_str());
    TEST_ASSERT_TRUE(!pFault.fields[17].empty());  // Commanded guide angle recorded mid-slew
    TEST_ASSERT_EQUAL_STRING("0", pFault.fields[20].c_str());
}

inline void test_integration_cycle_id_rollover_with_real_sorter() {
    fsm_test::Fixture f(0, fsm_test::kProfile, fsm_test::kPolicy, std::numeric_limits<uint32_t>::max());
    f.boot();

    FakeSerialSink sink;
    SortingEventLogger logger(sink.port(), {EventLogFormat::CsvRow, 64u, false});

    for (unsigned n = 0; n < 2u; ++n) {
        f.classifier.maturity = MaturityCategory::Matang;
        f.classifier.size = SizeCategory::Sedang;
        f.echo = fsm_test::Fixture::Echo::Fruit;
        f.until(SystemState::LoggingAndReset);
        f.step();  // Publish outcome
        unsigned guard = 0;
        do {
            sink.txSpace = 512u;
            const auto err = logger.pollFrom(f.sorter);
            TEST_ASSERT_TRUE(err == EventLogError::PartialWrite || err == EventLogError::Ok);
            ++guard;
        } while (logger.hasPending() && guard < 32u);
        f.step();
        TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(SystemState::Idle),
                                static_cast<uint8_t>(f.sorter.state()));
    }

    TEST_ASSERT_EQUAL_UINT32(2u, logger.emittedCount());
    const auto lines = splitLinesWithNewline(sink.written);
    TEST_ASSERT_EQUAL_UINT(2u, lines.size());
    const auto p1 = parseSingleCsvRow(lines[0].c_str(), lines[0].size());
    const auto p2 = parseSingleCsvRow(lines[1].c_str(), lines[1].size());
    TEST_ASSERT_TRUE(p1.ok && p2.ok);
    TEST_ASSERT_EQUAL_STRING("4294967295", p1.fields[0].c_str());
    TEST_ASSERT_EQUAL_STRING("1", p2.fields[0].c_str());
}

inline void test_integration_idle_poll_and_invalid_config_preserves_outcome() {
    fsm_test::Fixture f;
    f.boot();

    FakeSerialSink sink;
    sink.txSpace = 512u;
    SortingEventLogger okLogger(sink.port(), {EventLogFormat::CsvRow, 32u, false});
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(EventLogError::Ok),
                            static_cast<uint8_t>(okLogger.pollFrom(f.sorter)));
    TEST_ASSERT_EQUAL_UINT(0u, sink.writeCalls);
    TEST_ASSERT_EQUAL_UINT32(0u, okLogger.emittedCount());

    // Produce a real outcome and verify an invalid-config logger never consumes it.
    f.echo = fsm_test::Fixture::Echo::Fruit;
    f.until(SystemState::LoggingAndReset);
    f.step();
    SortingEventLogger badLogger(sink.port(), {EventLogFormat::CsvRow, 0u, false});
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(EventLogError::InvalidConfig),
                            static_cast<uint8_t>(badLogger.pollFrom(f.sorter)));
    f.step();
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(SystemState::LoggingAndReset),
                            static_cast<uint8_t>(f.sorter.state()));
}

inline void test_integration_two_cycle_pending_backpressure_sink_error_and_eventline_header_suppression() {
    // Part A: Two-cycle event-pending backpressure + SinkError recovery in pollFrom().
    {
        fsm_test::Fixture f;
        f.boot();

        FakeSerialSink sink;
        sink.forceWriteCap = 16u;
        SortingEventLogger logger(sink.port(), {EventLogFormat::CsvRow, 32u, false});

        // Cycle 1 completes and is accepted by logger, but only partially written (16 B).
        f.classifier.maturity = MaturityCategory::Mentah;
        f.classifier.size = SizeCategory::Kecil;
        f.echo = fsm_test::Fixture::Echo::Fruit;
        f.until(SystemState::LoggingAndReset);
        f.step();  // Publish Cycle 1 outcome

        sink.txSpace = 32u;
        TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(EventLogError::PartialWrite),
                                static_cast<uint8_t>(logger.pollFrom(f.sorter)));
        TEST_ASSERT_TRUE(logger.hasPendingRecord());
        TEST_ASSERT_EQUAL_UINT32(1u, logger.lastAcceptedCycleId());
        TEST_ASSERT_EQUAL_UINT32(0u, logger.emittedCount());

        // Sorter moves to Idle and completes Cycle 2 while Cycle 1 is STILL pending in logger!
        f.step();
        TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(SystemState::Idle),
                                static_cast<uint8_t>(f.sorter.state()));

        f.classifier.maturity = MaturityCategory::Matang;
        f.classifier.size = SizeCategory::Besar;
        f.echo = fsm_test::Fixture::Echo::Fruit;
        f.until(SystemState::LoggingAndReset);
        f.step();  // Publish Cycle 2 outcome into OrangeSorter::outcome_

        // Inject SinkError on pollFrom while Cycle 1 is pending: Cycle 1 remains pending AND
        // Cycle 2 remains safely inside OrangeSorter (backpressure preserved).
        sink.txSpace = 32u;
        sink.failNextWriteZero = true;
        TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(EventLogError::SinkError),
                                static_cast<uint8_t>(logger.pollFrom(f.sorter)));
        TEST_ASSERT_TRUE(logger.hasPendingRecord());
        TEST_ASSERT_EQUAL_UINT32(1u, logger.lastAcceptedCycleId());
        f.step();
        TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(SystemState::LoggingAndReset),
                                static_cast<uint8_t>(f.sorter.state()));

        // Continue pumping Cycle 1 until completion: during every partial step Cycle 2 stays in OrangeSorter.
        unsigned guard = 0;
        while (logger.hasPendingRecord() && guard < 64u) {
            sink.txSpace = 32u;
            const auto err = logger.pollFrom(f.sorter);
            TEST_ASSERT_TRUE(err == EventLogError::PartialWrite || err == EventLogError::Ok);
            f.step();
            TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(SystemState::LoggingAndReset),
                                    static_cast<uint8_t>(f.sorter.state()));
            ++guard;
        }
        TEST_ASSERT_EQUAL_UINT32(1u, logger.emittedCount());
        TEST_ASSERT_EQUAL_UINT32(1u, logger.lastCompletedCycleId());

        // Next pollFrom consumes Cycle 2 and drains it cleanly.
        sink.forceWriteCap.reset();
        sink.txSpace = 512u;
        guard = 0;
        do {
            sink.txSpace = 512u;
            const auto err = logger.pollFrom(f.sorter);
            TEST_ASSERT_TRUE(err == EventLogError::PartialWrite || err == EventLogError::Ok);
            ++guard;
        } while (logger.hasPending() && guard < 32u);
        f.step();
        TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(SystemState::Idle),
                                static_cast<uint8_t>(f.sorter.state()));
        TEST_ASSERT_EQUAL_UINT32(2u, logger.emittedCount());

        const auto lines = splitLinesWithNewline(sink.written);
        TEST_ASSERT_EQUAL_UINT(2u, lines.size());
        const auto p1 = parseSingleCsvRow(lines[0].c_str(), lines[0].size());
        const auto p2 = parseSingleCsvRow(lines[1].c_str(), lines[1].size());
        TEST_ASSERT_TRUE(p1.ok && p2.ok);
        TEST_ASSERT_EQUAL_STRING("1", p1.fields[0].c_str());
        TEST_ASSERT_EQUAL_STRING("W1_MENTAH", p1.fields[16].c_str());
        TEST_ASSERT_EQUAL_STRING("2", p2.fields[0].c_str());
        TEST_ASSERT_EQUAL_STRING("W3_MATANG", p2.fields[16].c_str());
    }

    // Part B: EventLine mode suppresses CSV header even when emitCsvHeaderFirst == true.
    {
        fsm_test::Fixture f;
        f.boot();
        f.classifier.maturity = MaturityCategory::SetengahMatang;
        f.classifier.size = SizeCategory::Sedang;
        f.echo = fsm_test::Fixture::Echo::Fruit;
        f.until(SystemState::LoggingAndReset);
        f.step();

        FakeSerialSink sink;
        SortingEventLogger logger(sink.port(), {EventLogFormat::EventLine, 64u, true});
        unsigned guard = 0;
        do {
            sink.txSpace = 512u;
            const auto err = logger.pollFrom(f.sorter);
            TEST_ASSERT_TRUE(err == EventLogError::PartialWrite || err == EventLogError::Ok);
            ++guard;
        } while (logger.hasPending() && guard < 32u);

        TEST_ASSERT_FALSE(logger.headerEmitted());
        TEST_ASSERT_EQUAL_UINT32(1u, logger.emittedCount());
        const auto lines = splitLinesWithNewline(sink.written);
        TEST_ASSERT_EQUAL_UINT(1u, lines.size());
        TEST_ASSERT_NOT_NULL(std::strstr(lines[0].c_str(), "EVT cycle=1 attempt=1 "));
        TEST_ASSERT_NOT_NULL(std::strstr(lines[0].c_str(), "bin=W2_SETENGAH_MATANG"));
        TEST_ASSERT_NOT_NULL(std::strstr(lines[0].c_str(), "s2_cmd=0.0deg"));
        TEST_ASSERT_NULL(std::strstr(lines[0].c_str(), "cycle_id,"));
    }
}

}  // namespace event_log_test
