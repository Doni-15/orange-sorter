#!/usr/bin/env python3
"""Regression unit tests for code_hardware/scripts/check_xtensa_integrity.py.

Covers:
- Deterministic O(N) Xtensa assembly sizeof parsing (.long, .word, .4byte, hex/dec, comments)
- Strict rejection of missing symbols, duplicate labels, duplicate directives, non-integer/zero/negative values
- Section boundary resets and non-expected label isolation
- Adversarial large assembly input (catastrophic-backtracking immunity < 0.5 s)
- GCC -fstack-usage (.su) parsing and non-static frame rejection
- CLI --parse-asm invocation and exit codes
"""

from __future__ import annotations

import pathlib
import subprocess
import sys
import tempfile
import time
import unittest

SCRIPT_DIR = pathlib.Path(__file__).resolve().parent
if str(SCRIPT_DIR) not in sys.path:
    sys.path.insert(0, str(SCRIPT_DIR))

import check_xtensa_integrity as audit  # noqa: E402


class ParseXtensaSizeofAssemblyTests(unittest.TestCase):
    def test_parses_standard_xtensa_directives_comments_and_hex(self) -> None:
        asm = """
\t.file\t"sizeof_probe.cpp"
\t.section\t.data.sz_Alpha,"aw"
\t.align\t4
\t.type\tsz_Alpha, @object
\t.size\tsz_Alpha, 4
sz_Alpha:
\t.long\t248\t# decimal sizeof
\t.section\t.data.sz_Beta,"aw"
sz_Beta:
\t.word\t0x100 # hex sizeof
\t.section\t.data.sz_Gamma,"aw"
sz_Gamma:
\t.4byte\t13568, # trailing comma & comment
\t.size\tsz_Gamma, 4
"""
        parsed = audit.parse_xtensa_sizeof_assembly(asm, ("sz_Alpha", "sz_Beta", "sz_Gamma"))
        self.assertEqual(parsed, {"sz_Alpha": 248, "sz_Beta": 256, "sz_Gamma": 13568})

    def test_ignores_unrelated_labels_and_debug_directives_before_target(self) -> None:
        asm = """
unrelated_label:
\t.long\t999
\t.global\tsz_Target
\t.type\tsz_Target, @object
sz_Target:
\t.loc 1 10 0
\t.align\t4
\t.long\t560
other_after:
\t.long\t123
"""
        parsed = audit.parse_xtensa_sizeof_assembly(asm, ("sz_Target",))
        self.assertEqual(parsed, {"sz_Target": 560})

    def test_rejects_missing_expected_symbol(self) -> None:
        asm = """
sz_Alpha:
\t.long\t64
"""
        with self.assertRaisesRegex(ValueError, "Missing sizeof symbols.*sz_Beta"):
            audit.parse_xtensa_sizeof_assembly(asm, ("sz_Alpha", "sz_Beta"))

    def test_rejects_duplicate_symbol_label(self) -> None:
        asm = """
sz_Alpha:
\t.long\t64
sz_Alpha:
\t.long\t64
"""
        with self.assertRaisesRegex(ValueError, "Duplicate sizeof symbols.*sz_Alpha"):
            audit.parse_xtensa_sizeof_assembly(asm, ("sz_Alpha",))

    def test_rejects_duplicate_data_directive_under_single_label(self) -> None:
        asm = """
sz_Alpha:
\t.long\t64
\t.long\t128
"""
        with self.assertRaisesRegex(ValueError, "Duplicate sizeof symbols.*sz_Alpha"):
            audit.parse_xtensa_sizeof_assembly(asm, ("sz_Alpha",))

    def test_rejects_section_change_before_value_directive(self) -> None:
        asm = """
sz_Alpha:
\t.section\t.rodata
\t.long\t64
"""
        with self.assertRaisesRegex(ValueError, "Missing sizeof symbols.*sz_Alpha"):
            audit.parse_xtensa_sizeof_assembly(asm, ("sz_Alpha",))

    def test_rejects_non_integer_directive_value(self) -> None:
        asm = """
sz_Alpha:
\t.long\tsome_external_symbol
"""
        with self.assertRaisesRegex(ValueError, "Non-integer directive for sz_Alpha"):
            audit.parse_xtensa_sizeof_assembly(asm, ("sz_Alpha",))

    def test_rejects_zero_or_negative_sizeof(self) -> None:
        for bad_val in ("0", "-4"):
            asm = f"sz_Alpha:\n\t.long\t{bad_val}\n"
            with self.subTest(bad_val=bad_val):
                with self.assertRaisesRegex(ValueError, "non-positive sizeof.*sz_Alpha"):
                    audit.parse_xtensa_sizeof_assembly(asm, ("sz_Alpha",))

    def test_rejects_empty_expected_list(self) -> None:
        with self.assertRaisesRegex(ValueError, "expected symbols must not be empty"):
            audit.parse_xtensa_sizeof_assembly("sz_Alpha:\n\t.long\t4\n", ())

    def test_rejects_duplicate_names_in_expected_list(self) -> None:
        with self.assertRaisesRegex(ValueError, "Duplicate entries in expected symbols"):
            audit.parse_xtensa_sizeof_assembly("sz_Alpha:\n\t.long\t4\n", ("sz_Alpha", "sz_Alpha"))

    def test_adversarial_large_assembly_has_zero_catastrophic_backtracking(self) -> None:
        # Mirrors the exact failure pattern that hung nested regex (?:\s*\.\w+.*\n)*?
        # on 567 KB debug-annotated .s output: thousands of directive lines after a label
        # without an immediate .long, followed by real target labels.
        filler = "\n".join(f"\t.loc 1 {i} 0\n\t.uleb128 0x{(i % 255):x}" for i in range(20000))
        asm = (
            "sz_Decoy:\n"
            + filler
            + "\n.section .data.real,\"aw\"\n"
            + "sz_RealA:\n\t.long\t248\n"
            + "sz_RealB:\n\t.long\t18024\n"
        )
        self.assertGreater(len(asm), 567_000)

        t0 = time.monotonic()
        parsed = audit.parse_xtensa_sizeof_assembly(asm, ("sz_RealA", "sz_RealB"))
        elapsed = time.monotonic() - t0

        self.assertEqual(parsed, {"sz_RealA": 248, "sz_RealB": 18024})
        self.assertLess(elapsed, 0.5, f"Parser too slow ({elapsed:.3f}s); suspected non-linear scan")


class ParseStackUsageTests(unittest.TestCase):
    def test_parses_static_frames_and_finds_maximum(self) -> None:
        su = (
            "FaultSupervisor.cpp:10:6:void foo()\t80\tstatic\n"
            "FaultSupervisor.cpp:42:6:void bar()\t224\tstatic\n"
            "FaultSupervisor.cpp:88:6:void baz()\t160\tstatic\n"
        )
        frames, max_bytes, max_fn = audit.parse_stack_usage_file(su)
        self.assertEqual(len(frames), 3)
        self.assertEqual(max_bytes, 224)
        self.assertEqual(max_fn, "void bar()")

    def test_rejects_dynamic_or_bounded_stack_frame(self) -> None:
        su = "FaultSupervisor.cpp:10:6:void vlaFn()\t128\tdynamic\n"
        with self.assertRaisesRegex(ValueError, "Non-static stack frame"):
            audit.parse_stack_usage_file(su)

    def test_rejects_empty_stack_usage(self) -> None:
        with self.assertRaisesRegex(ValueError, "No stack-usage entries"):
            audit.parse_stack_usage_file("\n  \n")


class CliParseAsmModeTests(unittest.TestCase):
    def test_cli_parse_asm_mode_succeeds_and_fails_cleanly(self) -> None:
        script_path = SCRIPT_DIR / "check_xtensa_integrity.py"
        with tempfile.TemporaryDirectory(prefix="xtensa_parser_test_") as td:
            asm_file = pathlib.Path(td) / "probe.s"
            asm_file.write_text("sz_One:\n\t.long\t42\n", encoding="utf-8")

            ok = subprocess.run(
                [sys.executable, "-u", "-B", str(script_path), "--parse-asm", str(asm_file), "--expect", "sz_One"],
                capture_output=True,
                text=True,
                timeout=15,
            )
            self.assertEqual(ok.returncode, 0, ok.stderr)
            self.assertIn("XTENSA_sz_One=42", ok.stdout)

            bad = subprocess.run(
                [sys.executable, "-u", "-B", str(script_path), "--parse-asm", str(asm_file), "--expect", "sz_Missing"],
                capture_output=True,
                text=True,
                timeout=15,
            )
            self.assertNotEqual(bad.returncode, 0)
            self.assertIn("Missing sizeof symbols", bad.stderr)


if __name__ == "__main__":
    unittest.main()
