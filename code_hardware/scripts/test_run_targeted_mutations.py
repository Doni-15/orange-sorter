#!/usr/bin/env python3
"""Unit tests for Q-01 verified failure classification in run_targeted_mutations.py."""

from __future__ import annotations

import pathlib
import sys
import unittest

SCRIPT_DIR = pathlib.Path(__file__).resolve().parent
if str(SCRIPT_DIR) not in sys.path:
    sys.path.insert(0, str(SCRIPT_DIR))

import run_targeted_mutations as mut  # noqa: E402


class MutationFailureClassificationTests(unittest.TestCase):
    def test_classifies_clean_unity_assertion_failure_as_detected_assertion(self) -> None:
        out = "test_main.cpp:42:test_case:FAIL: Expected TRUE Was FALSE\n\n-----------------------\n12 Tests 1 Failures 0 Ignored \nFAIL\n"
        verdict, _ = mut.classify_mutation_run(compile_rc=0, run_rc=1, stdout=out, stderr="")
        self.assertEqual(verdict, mut.MutationVerdict.DETECTED_ASSERTION)

    def test_classifies_zero_failure_unity_summary_as_survived(self) -> None:
        out = "-----------------------\n12 Tests 0 Failures 0 Ignored \nOK\n"
        verdict, _ = mut.classify_mutation_run(compile_rc=0, run_rc=0, stdout=out, stderr="")
        self.assertEqual(verdict, mut.MutationVerdict.SURVIVED)

    def test_classifies_compile_failure_distinct_from_assertion(self) -> None:
        verdict, _ = mut.classify_mutation_run(compile_rc=1, run_rc=None, stdout="", stderr="error: expected ';'")
        self.assertEqual(verdict, mut.MutationVerdict.COMPILE_ERROR)

    def test_classifies_signal_and_sanitizer_crashes_never_as_assertion(self) -> None:
        for rc, err in (
            (-11, ""),
            (139, "Segmentation fault"),
            (134, "Aborted"),
            (1, "ERROR: AddressSanitizer: heap-buffer-overflow"),
            (1, "runtime error: UndefinedBehaviorSanitizer: signed integer overflow"),
        ):
            with self.subTest(rc=rc, err=err):
                verdict, _ = mut.classify_mutation_run(compile_rc=0, run_rc=rc, stdout="", stderr=err)
                self.assertEqual(verdict, mut.MutationVerdict.CRASH_OR_SIGNAL)

    def test_classifies_empty_nonzero_exit_never_as_assertion(self) -> None:
        verdict, _ = mut.classify_mutation_run(compile_rc=0, run_rc=1, stdout="", stderr="")
        self.assertEqual(verdict, mut.MutationVerdict.EMPTY_EXIT)

    def test_classifies_timeout_or_inconsistent_summary_as_harness_error(self) -> None:
        v_to, _ = mut.classify_mutation_run(compile_rc=0, run_rc=None, stdout="", stderr="", timed_out=True)
        self.assertEqual(v_to, mut.MutationVerdict.HARNESS_ERROR)

        v_inc, _ = mut.classify_mutation_run(
            compile_rc=0,
            run_rc=1,
            stdout="10 Tests 0 Failures 0 Ignored\nOK\n",
            stderr="",
        )
        self.assertEqual(v_inc, mut.MutationVerdict.HARNESS_ERROR)

        v_zero, _ = mut.classify_mutation_run(compile_rc=0, run_rc=0, stdout="", stderr="")
        self.assertEqual(v_zero, mut.MutationVerdict.HARNESS_ERROR)


if __name__ == "__main__":
    unittest.main()
