#pragma once

#include <array>
#include <cstdio>
#include <vector>

namespace {
// The oracle uses labelled sample suffixes and a 64-bit timeline. It has
// no dependency on firmware timing, echo classification, or streak counters.
enum class Symbol : uint8_t { Fruit, Empty, Ambiguous, Invalid, Timeout, Replay, Arm, WrongArm, Reset, Pause };
constexpr char kSymbols[] = "FEAITSLWRP";
constexpr std::array<Echo, 6> kEchoes = {Echo::FruitRange, Echo::EmptyRange, Echo::Ambiguous,
                                       Echo::Invalid, Echo::Timeout, Echo::Stale};

struct ObservationOracle {
    std::vector<Symbol> sinceBarrier;
    State state = State::Unknown;
    bool unexpectedEmpty = false;
    uint32_t cycle = 0;
    uint32_t arrivals = 0;
    uint32_t exits = 0;
    uint64_t lastCapture = 0;

    bool suffix(Symbol kind) const {
        const auto size = sinceBarrier.size();
        return size >= 3 && sinceBarrier[size - 1] == kind &&
               sinceBarrier[size - 2] == kind && sinceBarrier[size - 3] == kind;
    }

    bool trusted(uint64_t now) const {
        return now - lastCapture <= 100 &&
               (state == State::Empty ? suffix(Symbol::Empty) :
                (state == State::Occupied || state == State::AwaitingExit) && suffix(Symbol::Fruit));
    }

    std::optional<Kind> record(Symbol symbol, uint64_t now) {
        if (now - lastCapture > 200) {
            sinceBarrier.clear();
        }
        if (symbol != Symbol::Replay) {
            lastCapture = now;
        }
        sinceBarrier.push_back(symbol);
        if (suffix(Symbol::Fruit)) {
            unexpectedEmpty = false;
            if (state == State::Unknown || state == State::Empty) {
                state = State::Occupied;
                cycle = ++arrivals;
                return Kind::Arrival;
            }
        }
        if (suffix(Symbol::Empty)) {
            switch (state) {
                case State::Occupied:
                    unexpectedEmpty = true;
                    break;
                case State::AwaitingExit:
                    TEST_ASSERT_NOT_EQUAL(0u, cycle);
                    state = State::Empty;
                    cycle = 0;
                    ++exits;
                    return Kind::Exit;
                default:
                    state = State::Empty;
                    break;
            }
        }
        return std::nullopt;
    }
};

struct SequenceRun {
    FruitPresenceTracker target{kProfile, kPolicy};
    ObservationOracle oracle{};
    uint64_t now;
    uint32_t ping = 0;
    std::vector<char> context;
    uint32_t steps = 0;

    explicit SequenceRun(uint64_t initialMs) : now(initialMs) {}

    void step(Symbol symbol, uint32_t advanceMs = 70) {
        now += advanceMs;
        ++steps;
        const auto index = static_cast<uint8_t>(symbol);
        context.push_back(kSymbols[index]);
        const auto time = static_cast<uint32_t>(now);
        char detail[160];
        const char* recent = context.data() + (context.size() > 32 ? context.size() - 32 : 0);
        const auto length = static_cast<int>(context.size() > 32 ? 32 : context.size());
        std::snprintf(detail, sizeof detail, "step=%u time=%llu gap=%u recent=%.*s",
                      steps, static_cast<unsigned long long>(now), advanceMs, length, recent);

        const uint32_t originalCycle = oracle.cycle;
        if (symbol == Symbol::Arm || symbol == Symbol::WrongArm) {
            const bool expected = symbol == Symbol::Arm && oracle.state == State::Occupied && oracle.trusted(now);
            const auto id = symbol == Symbol::Arm ? oracle.cycle : oracle.cycle + 1;
            TEST_ASSERT_EQUAL_MESSAGE(expected, target.authorizeExit(id, time), detail);
            if (expected) {
                oracle.state = State::AwaitingExit;
                oracle.sinceBarrier.clear();
            }
        } else if (symbol == Symbol::Reset || symbol == Symbol::Pause) {
            if (symbol == Symbol::Reset) {
                target.reset(time);
                oracle.state = State::Unknown;
                oracle.cycle = 0;
                oracle.unexpectedEmpty = false;
            } else {
                target.invalidateEvidence(time);
            }
            oracle.sinceBarrier.clear();
        } else {
            const auto expected = oracle.record(symbol, now);
            const PresenceSample vectors[] = {
                {ping + 1, time, SizeSensorError::Ok, 100},
                {ping + 1, time, SizeSensorError::Ok, 165},
                {ping + 1, time, SizeSensorError::Ok, 140},
                {ping + 1, time, SizeSensorError::NotInitialized, 165},
                {ping + 1, time, SizeSensorError::EchoTimeout, 165},
                {ping, time, SizeSensorError::Ok, 165},
            };
            const auto actual = target.observe(vectors[index], time);
            ping = vectors[index].pingId;
            TEST_ASSERT_TRUE_MESSAGE(actual.view.lastEcho == kEchoes[index], detail);
            TEST_ASSERT_EQUAL_MESSAGE(expected.has_value(), actual.event.has_value(), detail);
            if (actual.event) {
                TEST_ASSERT_TRUE_MESSAGE(actual.event->kind == *expected, detail);
                TEST_ASSERT_EQUAL_UINT32_MESSAGE(*expected == Kind::Arrival ? oracle.cycle : originalCycle,
                                                 actual.event->cycleId, detail);
                TEST_ASSERT_EQUAL_UINT32_MESSAGE(ping, actual.event->pingId, detail);
                TEST_ASSERT_EQUAL_UINT32_MESSAGE(time, actual.event->capturedAtMs, detail);
                TEST_ASSERT_EQUAL_UINT32_MESSAGE(7, actual.event->provenance.profileId, detail);
            }
        }
        const auto current = target.view(time);
        TEST_ASSERT_TRUE_MESSAGE(current.state == oracle.state, detail);
        TEST_ASSERT_EQUAL_UINT32_MESSAGE(oracle.cycle, current.cycleId, detail);
        TEST_ASSERT_EQUAL_MESSAGE(oracle.unexpectedEmpty, current.unexpectedEmpty, detail);
        TEST_ASSERT_EQUAL_MESSAGE(oracle.trusted(now), current.liveEvidence, detail);
    }
};

void test_exhaustive_short_traces_against_event_oracle() {
    unsigned histories = 0;
    unsigned transitions = 0;
    unsigned arrivals = 0;
    unsigned exits = 0;
    for (unsigned prefix = 0; prefix < 4; ++prefix) {
        unsigned combinations = 1;
        for (unsigned length = 0; length <= 5; ++length, combinations *= 6) {
            for (unsigned serial = 0; serial < combinations; ++serial) {
                SequenceRun trace(0);
                if (prefix != 0) {
                    const auto echo = prefix == 1 ? Symbol::Empty : Symbol::Fruit;
                    for (unsigned i = 0; i < 3; ++i) {
                        trace.step(echo);
                    }
                    if (prefix == 3) {
                        trace.step(Symbol::Arm);
                    }
                }
                auto sequence = serial;
                for (unsigned i = 0; i < length; ++i, sequence /= 6) {
                    trace.step(static_cast<Symbol>(sequence % 6));
                }
                ++histories;
                transitions += trace.steps;
                arrivals += trace.oracle.arrivals;
                exits += trace.oracle.exits;
            }
        }
    }
    TEST_ASSERT_EQUAL_UINT(37324, histories);
    TEST_ASSERT_TRUE(arrivals > 0 && exits > 0);
    std::printf("PRESENCE_ORACLE exhaustive histories=%u steps=%u arrivals=%u exits=%u alphabet=6 max_length=5 prefixes=4\n",
                histories, transitions, arrivals, exits);
}

void test_seeded_long_traces_against_event_oracle() {
    uint32_t rng = 0xEC010007u;
    const auto draw = [&rng]() {
        rng ^= rng << 13;
        rng ^= rng >> 17;
        rng ^= rng << 5;
        return rng;
    };
    unsigned arrivals = 0;
    unsigned exits = 0;
    constexpr unsigned kHistories = 20;
    constexpr unsigned kSteps = 500;
    constexpr std::array<Symbol, 16> actions{
        Symbol::Fruit, Symbol::Fruit, Symbol::Fruit, Symbol::Fruit, Symbol::Fruit,
        Symbol::Empty, Symbol::Empty, Symbol::Empty, Symbol::Empty, Symbol::Empty,
        Symbol::Ambiguous, Symbol::Timeout, Symbol::Invalid, Symbol::Replay, Symbol::Arm, Symbol::WrongArm
    };
    constexpr uint32_t gaps[] = {61, 70, 99, 100, 101, 199, 200, 201, 1000};
    for (unsigned history = 0; history < kHistories; ++history) {
        SequenceRun trace(uint64_t{UINT32_MAX} - 500);
        for (unsigned step = 0; step < kSteps; ++step) {
            const auto action = draw();
            auto kind = actions[(action >> 12) % actions.size()];
            if (action % 127 == 0) {
                kind = Symbol::Reset;
            } else if (action % 53 == 0) {
                kind = Symbol::Pause;
            }
            const auto roll = draw();
            trace.step(kind, roll % 7 == 0 ? gaps[(roll >> 16) % 9] : 70);
        }
        arrivals += trace.oracle.arrivals;
        exits += trace.oracle.exits;
    }
    TEST_ASSERT_TRUE(arrivals > 0 && exits > 0);
    std::printf("PRESENCE_ORACLE seed=0xEC010007 histories=%u steps=%u arrivals=%u exits=%u\n",
                kHistories, kHistories * kSteps, arrivals, exits);
}
}  // namespace
