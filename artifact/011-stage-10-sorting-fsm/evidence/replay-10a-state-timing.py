#!/usr/bin/env python3
"""Deterministic decision replay. This fixture does not call a driver or SDK."""

from dataclasses import dataclass
from itertools import product


FAST_US = 4_000
FAULT_SLOT_US = 8_000
DEADLINE_US = 2_500_000
PING_GUARD_US = 61_000


@dataclass
class Loop:
    phase: str = "color_closed"
    safe_hold: bool = True
    echo_in_flight: bool = False
    deadline: int = DEADLINE_US
    token: int = 6
    inflight: bool = False
    fault: bool = False
    bus_locked: bool = False

    def submit(self, now):
        if self.fault or now + FAULT_SLOT_US >= self.deadline:
            return "inhibited"
        if self.phase != "color_closed" or not self.safe_hold or self.echo_in_flight:
            return "no_slot"
        if self.inflight or self.bus_locked:
            return "busy"
        self.token = ((self.token + 1) & 0xFFFFFFFF) or 1
        self.inflight = self.bus_locked = True
        return "submitted"

    def complete(self, now, token, elapsed, status, *, stop=False, busy=False):
        if stop:
            self.fault = True
        if not self.inflight or token != self.token:
            return "ignored"
        self.inflight = False
        if self.fault or status != "ok" or busy or now >= self.deadline or elapsed > FAST_US:
            self.fault = True
            # A late logical result does not release a peripheral still in use.
            self.bus_locked = busy
            return "overrun" if elapsed > FAULT_SLOT_US else "abort"
        self.bus_locked = False
        return "accept_word"

    def cancel(self):
        self.fault = True
        # Async abort retires the logical token. Storage stays locked until drain.
        self.inflight = False

    def drain(self, *, quiescent):
        if quiescent and not self.inflight:
            self.bus_locked = False
        return not self.bus_locked


def verify_transfers():
    cases = 0
    for phase, hold, active_echo in product(
        ("color_closed", "size", "settling", "motion", "exit"),
        (False, True), (False, True),
    ):
        # Independent admission oracle enumerates the one allowed input tuple.
        expected = "submitted" if (phase, hold, active_echo) == ("color_closed", True, False) else "no_slot"
        assert Loop(phase, hold, active_echo).submit(0) == expected
        cases += 1

    # Truth table submitted independently of Micro/SDK wait behavior.
    rows = [
        ("healthy", 700, 700, 7, "ok", False, False, "accept_word", False),
        ("fast edge", 4_000, 4_000, 7, "ok", False, False, "accept_word", False),
        ("fast overrun", 4_001, 4_001, 7, "ok", False, False, "abort", False),
        ("late NACK and busy", 4_009, 4_009, 7, "nack", False, True, "abort", True),
        ("fault slot edge", 8_000, 8_000, 7, "timeout", False, True, "abort", True),
        ("fault slot overrun", 8_001, 8_001, 7, "timeout", False, True, "overrun", True),
        ("timeout also ACK_ERROR", 4_300, 4_300, 7, "timeout+nack", False, True, "abort", True),
        ("unexpected bus busy", 700, 700, 7, "ok", False, True, "abort", True),
        ("queue full", 100, 100, 7, "queue_full", False, False, "abort", False),
        ("stop at completion", 700, 700, 7, "ok", True, False, "abort", False),
        ("stop latched during busy reset", 4_020, 4_020, 7, "nack", True, True, "abort", True),
        ("deadline -1", 2_499_999, 1_000, 7, "ok", False, False, "accept_word", False),
        ("deadline exact", 2_500_000, 1_000, 7, "ok", False, False, "abort", False),
        ("deadline +1", 2_500_001, 1_000, 7, "ok", False, False, "abort", False),
        ("stop + deadline", 2_500_000, 1_000, 7, "ok", True, False, "abort", False),
        ("wrong generation", 400, 400, 6, "ok", False, False, "ignored", True),
    ]
    for name, now, elapsed, token, status, stop, busy, expected, locked in rows:
        loop = Loop()
        assert loop.submit(0) == "submitted"
        assert loop.submit(1) == "busy"
        actual = loop.complete(now, token, elapsed, status, stop=stop, busy=busy)
        assert (actual, loop.bus_locked) == (expected, locked), name
        if expected in {"abort", "overrun"}:
            assert loop.submit(now) == "inhibited", name
        if expected == "accept_word":
            assert loop.complete(now, token, elapsed, status) == "ignored", name
        cases += 1

    for now, expected in ((2_491_999, "submitted"), (2_492_000, "inhibited"), (2_492_001, "inhibited")):
        assert Loop().submit(now) == expected
        cases += 1

    loop = Loop()
    assert loop.submit(0) == "submitted"
    loop.cancel()
    assert loop.complete(3_000, 7, 3_000, "ok") == "ignored"
    assert not loop.drain(quiescent=False)
    assert loop.submit(3_001) == "inhibited"
    assert loop.drain(quiescent=True)
    assert loop.submit(4_000) == "inhibited"
    assert loop.complete(4_001, 7, 4_001, "ok") == "ignored"
    cases += 1

    loop = Loop()
    assert loop.submit(0) == "submitted"
    assert loop.complete(700, 7, 700, "ok") == "accept_word"
    assert loop.submit(5_000) == "submitted"
    assert not loop.drain(quiescent=True)
    assert loop.complete(5_001, 7, 700, "ok") == "ignored"
    assert loop.bus_locked
    assert loop.complete(5_700, 8, 700, "ok") == "accept_word"
    cases += 1
    print(f"Virtual-clock monitor: {cases}/{cases} cases matched the explicit oracle.")


def verify_budget():
    ready_us = 56_320
    second_earliest_us = 95_340
    # Each term is a path segment, with independent expected totals below.
    burst = lambda gap: FAST_US + ready_us + 5 * gap + FAST_US
    assert burst(5_000) == 89_320 < second_earliest_us
    assert burst(10_000) == 114_320 > second_earliest_us

    # Off and enable transactions plus integration guards, poll dispatches,
    # the final word transaction and slot transition to the next exposure.
    color_bound = 3 * 5_000 + 10 * (2 * ready_us + 3 * FAST_US + 9 * 5_000) + 2 * 5_000
    assert color_bound == 1_721_400 < 2_000_000
    # Includes five initial/remaining guards. Echo time here is from TRIG low,
    # not only pulse width. The 25 ms example is a conditional bench criterion.
    five_pings = lambda echo: 5 * (PING_GUARD_US + 5_000 + 12 + echo + 5_000)
    assert five_pings(25_000) == 480_060 < 500_000
    assert five_pings(30_000) == 505_060 > 500_000
    for base, offset in product((10_000, 0xFFFFFF00), (60_999, 61_000, 61_001)):
        now = (base + offset) & 0xFFFFFFFF
        allowed = ((now - base) & 0xFFFFFFFF) >= PING_GUARD_US
        assert allowed == {60_999: False, 61_000: True, 61_001: True}[offset]
    print("Analytical envelopes, in us: RGBC critical burst 89,320 vs 114,320; "
          "balanced color bound 1,721,400; size 480,060 vs 505,060.")
    print("Ping guard: 6/6 boundaries including uint32 rollover.")


if __name__ == "__main__":
    verify_transfers()
    verify_budget()
