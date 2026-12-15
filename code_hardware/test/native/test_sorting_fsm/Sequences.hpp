#pragma once

#include <cstdio>
#include <random>

#include "Fixture.hpp"

namespace fsm_test {

inline constexpr std::array<SystemState, 10> kPrefixes{
    SystemState::Idle, SystemState::FruitDetected, SystemState::Measuring,
    SystemState::Classifying, SystemState::PositioningGuide, SystemState::GuideSettling,
    SystemState::ReleasingFruit, SystemState::WaitingSettle, SystemState::ClosingGate,
    SystemState::WaitingClearance,
};

inline void reachPrefix(Fixture& fixture, SystemState phase) {
    fixture.boot();
    if (phase != SystemState::Idle) {
        fixture.echo = Fixture::Echo::Fruit;
        fixture.until(phase);
    }
}

inline void apply(Fixture& fixture, unsigned symbol) {
    uint32_t dt = 4'000;
    switch (symbol) {
        case 0: fixture.echo = Fixture::Echo::Fruit; break;
        case 1: fixture.echo = Fixture::Echo::Empty; break;
        case 2: fixture.echo = Fixture::Echo::Timeout; break;
        case 3: dt = 5'001; break;
        case 4: fixture.permission.stop = true; break;
        case 5: fixture.replay = PresenceSample{fixture.pingId, millis() - 200u, SizeSensorError::Ok, 165}; break;
        case 6: fixture.readyAfterMs = 0; break;
        case 7: dt = 1'000; break;
    }
    const auto before = fixture.sorter.state();
    const auto writeCount = test_servo::writes.size();
    fixture.step(dt);
    if (before == SystemState::Fault || before == SystemState::Hold ||
        fixture.permission.stop || fixture.permission.hardwareFault || dt > 5'000) {
        TEST_ASSERT_EQUAL_UINT(writeCount, test_servo::writes.size());
    }
}

inline void scheduler_sequences_with_seed_and_bounded_enum() {
    unsigned traces = 0;
    for (const auto initial : kPrefixes) {
        for (unsigned length = 0, count = 1; length <= 4; ++length, count *= 8) {
            for (unsigned encoded = 0; encoded < count; ++encoded) {
                Fixture f;
                reachPrefix(f, initial);
                unsigned sequence = encoded;
                for (unsigned i = 0; i < length; ++i) {
                    apply(f, sequence % 8);
                    sequence /= 8;
                }
                ++traces;
            }
        }
    }
    TEST_ASSERT_EQUAL_UINT(46'810, traces);

    constexpr uint32_t seed = 0xEC010010u;
    std::mt19937 random(seed);
    unsigned validatedOutcomes = 0;
    for (unsigned trial = 0; trial < 32; ++trial) {
        Fixture f{static_cast<uint64_t>(UINT32_MAX - 400u) * 1000u};
        reachPrefix(f, kPrefixes[trial % kPrefixes.size()]);
        uint32_t lastOutcomeCycleId = 0;
        for (unsigned i = 0; i < 1'000; ++i) {
            const unsigned symbol = random() % 8;
            if ((f.sorter.state() == SystemState::Fault || f.sorter.state() == SystemState::Hold) &&
                !f.active && i % 31 == 0) {
                if (const auto out = f.sorter.takeOutcome()) {
                    ++validatedOutcomes;
                    TEST_ASSERT_TRUE(out->cycleId != 0);
                    TEST_ASSERT_TRUE(out->cycleId != lastOutcomeCycleId);
                    lastOutcomeCycleId = out->cycleId;
                    if (out->disposition == CycleDisposition::Success) {
                        TEST_ASSERT_TRUE(out->reason == CycleReason::None);
                        TEST_ASSERT_TRUE(out->openAccepted && out->commandedOpen && out->chamberExit);
                        TEST_ASSERT_TRUE(out->measurement && out->labels && out->route && out->guideCommandDeg);
                    } else {
                        TEST_ASSERT_TRUE(out->reason != CycleReason::None);
                    }
                    TEST_ASSERT_FALSE(f.sorter.takeOutcome().has_value());
                }
                f.echo = Fixture::Echo::Empty;
                f.permission.stop = false;
                TEST_ASSERT_TRUE(f.sorter.begin());
            } else {
                apply(f, symbol);
            }
        }
    }
    TEST_ASSERT_TRUE(validatedOutcomes > 0);
    std::printf("FSM traces: %u exhaustive (8 symbols, length 0..4, 10 prefixes); "
                "32 x 1000 randomized steps (seed 0x%08lx, validated_outcomes=%u)\n",
                traces, static_cast<unsigned long>(seed), validatedOutcomes);
}

inline void timed_state_seeded_sequences_reach_all_cycle_phases() {
    // Timed sequences that actually step past the 61 ms presence idle window and debounce across all phases.
    constexpr std::array<SystemState, 12> kTimedSeeds{
        SystemState::Uninitialized, SystemState::Idle, SystemState::FruitDetected, SystemState::Measuring,
        SystemState::Classifying, SystemState::PositioningGuide, SystemState::GuideSettling,
        SystemState::ReleasingFruit, SystemState::WaitingSettle, SystemState::ClosingGate,
        SystemState::WaitingClearance, SystemState::ReturningGuide
    };
    unsigned verifiedCycles = 0;
    for (const auto seedState : kTimedSeeds) {
        for (const unsigned action : {0u, 1u, 2u}) {
            Fixture f;
            if (seedState == SystemState::Uninitialized) {
                TEST_ASSERT_TRUE(f.sorter.begin());
            } else {
                reachPrefix(f, seedState);
            }
            // Inject timed presence/permission disturbance that actually fires a debounced sample (>130 ms).
            if (action == 0u) {
                // Nominal completion from every seed state.
                if (seedState == SystemState::Uninitialized) {
                    f.until(SystemState::Idle);
                    f.echo = Fixture::Echo::Fruit;
                } else if (seedState == SystemState::Idle) {
                    f.echo = Fixture::Echo::Fruit;
                }
                f.until(SystemState::LoggingAndReset);
                f.step();
                const auto out = f.sorter.takeOutcome();
                TEST_ASSERT_TRUE(out && out->disposition == CycleDisposition::Success &&
                                 out->reason == CycleReason::None &&
                                 out->openAccepted && out->commandedOpen && out->chamberExit);
                TEST_ASSERT_FALSE(f.sorter.takeOutcome().has_value());
                f.step();
                TEST_ASSERT_TRUE(f.sorter.state() == SystemState::Idle);
                ++verifiedCycles;
            } else if (action == 1u) {
                // Timed opposite echo over >= 140 ms (35 x 4 ms ticks > 2 x 61 ms idle).
                f.echo = (seedState == SystemState::Uninitialized || seedState == SystemState::Idle ||
                          seedState == SystemState::ClosingGate || seedState == SystemState::WaitingClearance ||
                          seedState == SystemState::ReturningGuide)
                    ? Fixture::Echo::Fruit : Fixture::Echo::Empty;
                for (unsigned i = 0; i < 40 && f.sorter.state() != SystemState::Fault &&
                                     f.sorter.state() != SystemState::Hold; ++i) {
                    f.step();
                }
                if (f.sorter.state() == SystemState::Fault || f.sorter.state() == SystemState::Hold) {
                    const auto out = f.sorter.takeOutcome();
                    if (seedState == SystemState::Uninitialized || seedState == SystemState::Idle) {
                        TEST_ASSERT_FALSE(out.has_value());
                    } else {
                        TEST_ASSERT_TRUE(out.has_value());
                        TEST_ASSERT_TRUE(out->disposition != CycleDisposition::Success);
                        TEST_ASSERT_TRUE(out->reason != CycleReason::None);
                    }
                    TEST_ASSERT_FALSE(f.sorter.takeOutcome().has_value());
                }
                ++verifiedCycles;
            } else {
                // Stop + drain + explicit recovery to Idle from every seeded phase.
                f.permission.stop = true;
                f.step();
                TEST_ASSERT_TRUE(f.sorter.state() == SystemState::Fault);
                for (unsigned i = 0; i < 10 && f.active; ++i) f.step();
                const auto out = f.sorter.takeOutcome();
                if (seedState == SystemState::Uninitialized || seedState == SystemState::Idle) {
                    TEST_ASSERT_FALSE(out.has_value());
                } else {
                    TEST_ASSERT_TRUE(out && out->disposition == CycleDisposition::Fault &&
                                     out->reason == CycleReason::Stop);
                }
                TEST_ASSERT_FALSE(f.sorter.takeOutcome().has_value());
                f.permission.stop = false;
                f.echo = Fixture::Echo::Empty;
                TEST_ASSERT_TRUE(f.sorter.begin());
                f.until(SystemState::Idle);
                ++verifiedCycles;
            }
        }
    }
    TEST_ASSERT_EQUAL_UINT(36, verifiedCycles);
    std::printf("FSM timed state-seeded sequences: %u/36 verified across all 12 active phases.\n", verifiedCycles);
}

inline void faults_cut_every_live_state_and_stress_runtime_cycles() {
    for (const auto phase : {SystemState::Uninitialized, SystemState::Idle, SystemState::FruitDetected,
         SystemState::Measuring, SystemState::Classifying, SystemState::PositioningGuide,
         SystemState::GuideSettling, SystemState::ReleasingFruit, SystemState::WaitingSettle,
         SystemState::ClosingGate, SystemState::WaitingClearance, SystemState::ReturningGuide,
         SystemState::LoggingAndReset}) {
        Fixture f;
        if (phase == SystemState::Uninitialized) {
            TEST_ASSERT_TRUE(f.sorter.begin());
        } else {
            reachPrefix(f, phase);
        }
        const auto writes = test_servo::writes.size();
        f.permission.hardwareFault = true;
        f.step();
        TEST_ASSERT_TRUE(f.sorter.state() == SystemState::Fault);
        TEST_ASSERT_EQUAL_UINT(writes, test_servo::writes.size());
        const auto failure = f.sorter.takeOutcome();
        if (phase == SystemState::Uninitialized || phase == SystemState::Idle) {
            TEST_ASSERT_FALSE(failure.has_value());
        } else {
            TEST_ASSERT_TRUE(failure && failure->disposition == CycleDisposition::Fault);
        }
        TEST_ASSERT_FALSE(f.sorter.takeOutcome().has_value());
    }

    Fixture f;
    f.boot();
    for (unsigned i = 0; i < 1'000; ++i) {
        if (i % 2 == 0) {
            const auto result = f.success();
            TEST_ASSERT_EQUAL_UINT32(i + 1, result.cycleId);
        } else {
            f.admit();
            f.permission.stop = true;
            f.step();
            f.step();  // Consume cancellation, no second terminal publication.
            const auto result = f.sorter.takeOutcome();
            TEST_ASSERT_TRUE(result && result->disposition == CycleDisposition::Fault);
            TEST_ASSERT_EQUAL_UINT32(i + 1, result->cycleId);
            TEST_ASSERT_FALSE(f.sorter.takeOutcome().has_value());
            f.echo = Fixture::Echo::Empty;
            f.permission.stop = false;
            TEST_ASSERT_TRUE(f.sorter.begin());
            f.until(SystemState::Idle);
        }
    }
    std::printf("FSM stress: 500 successful and 500 stopped runtime cycles.\n");
}

inline void print_transition_coverage() {
    unsigned edges = 0;
    unsigned pairs = 0;
    for (unsigned a = 0; a < kStateCount; ++a) {
        for (unsigned b = 0; b < kStateCount; ++b) {
            edges += observedEdges[a][b];
            for (unsigned c = 0; c < kStateCount; ++c) {
                pairs += observedPairs[a][b][c];
            }
        }
    }
    std::printf("FSM observed tick-driven edges=%u, transition pairs=%u (excludes external begin()).\n",
                edges, pairs);
}

}  // namespace fsm_test
