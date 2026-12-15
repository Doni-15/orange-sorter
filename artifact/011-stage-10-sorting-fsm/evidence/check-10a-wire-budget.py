#!/usr/bin/env python3
"""Analytical replay of the installed ESP-IDF I2C synchronous wait paths."""

from math import ceil


TICK_US = 1_000
TICK_BUDGET_US = 4_000
BUS_HZ = 100_000
WORD_READ_CLOCKS = 5 * 9
WORD_READ_MIN_US = ceil(WORD_READ_CLOCKS * 1_000_000 / BUS_HZ)


def ticks_since_boot(time_us):
    return time_us // TICK_US


def timeout_boundary(start_us, wait_ticks):
    return (ticks_since_boot(start_us) + wait_ticks) * TICK_US


def nack_busy_reset_start(nack_us, wait_ticks):
    # The linked BUS_BUSY comparison repeats while elapsed_ticks <= wait_ticks.
    return timeout_boundary(nack_us, wait_ticks + 1)


def main():
    launch_us = 1
    queue_wait_us = 20
    nack_us = 1_200
    wait_ticks = 2
    reset_delay_us = 2 * 5
    queue_deadline_us = timeout_boundary(queue_wait_us, wait_ticks)
    assert queue_wait_us < nack_us < queue_deadline_us
    earliest_reset_us = nack_busy_reset_start(nack_us, wait_ticks)
    lower_bound_us = earliest_reset_us + reset_delay_us - launch_us
    assert lower_bound_us > TICK_BUDGET_US
    print("Counterexample from the linked NACK/BUS_BUSY branch, model only")
    print(f"  launch={launch_us} us, queue wait begins={queue_wait_us} us, "
          f"queue expiry={queue_deadline_us} us, NACK={nack_us} us")
    print(f"  BUS_BUSY held through {earliest_reset_us} us; reset begins no earlier than that")
    print(f"  transfer has already used >= {lower_bound_us} us after two 5 us delays")

    # Pick a queue wait that starts close to the next FreeRTOS tick. The word
    # transfer needs the clock time of the complete repeated-start transaction.
    launch_us = 910
    queue_wait_us = 920
    earliest_healthy_done_us = launch_us + WORD_READ_MIN_US
    assert timeout_boundary(queue_wait_us, 1) < earliest_healthy_done_us
    print("1 ms substitution, normal bus at an unfavorable tick phase")
    print(f"  earliest word completion={earliest_healthy_done_us} us, "
          f"queue expiry={timeout_boundary(queue_wait_us, 1)} us")
    print("Scope: an analytical witness; no invocation of Wire, ESP32, or physical hardware.")


if __name__ == "__main__":
    main()
