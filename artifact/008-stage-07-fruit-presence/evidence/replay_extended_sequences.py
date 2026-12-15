#!/usr/bin/env python3
"""Replay Stage 7 with 20 × 10,000 random steps in a temporary host build."""

from hashlib import sha256
import importlib.util
from pathlib import Path
import re
import shlex
import subprocess
import sys
from tempfile import TemporaryDirectory
import os

replay = Path(__file__).with_name("replay_mutations.py")
sys.dont_write_bytecode = True
spec = importlib.util.spec_from_file_location("stage7_mutations", replay)
stage7 = importlib.util.module_from_spec(spec)
spec.loader.exec_module(stage7)

ROOT = stage7.PROJECT.parent
TEST = stage7.TEST
MANIFEST = Path(__file__).with_name("source.sha256")

def verify_source():
    entries = [line.split("  ", 1) for line in MANIFEST.read_text().splitlines()]
    for expected, name in entries:
        actual = sha256((ROOT / name).read_bytes()).hexdigest()
        if actual != expected:
            raise AssertionError(f"Source checksum mismatch: {name}")
    print(f"{len(entries)} source/test/config checksums match")

def run(command, **kwargs):
    print(shlex.join(str(arg) for arg in command))
    return subprocess.run(command, check=True, **kwargs)

verify_source()
flags = ["-O1", "-g", "-fsanitize=address,undefined", "-fno-omit-frame-pointer", "-no-pie"]
env = dict(os.environ, ASAN_OPTIONS="detect_leaks=1:halt_on_error=1",
           UBSAN_OPTIONS="halt_on_error=1:print_stacktrace=1")
with TemporaryDirectory(prefix="orange-stage7-200k-") as name:
    tmp = Path(name)
    for file in TEST.parent.iterdir():
        (tmp / file.name).write_bytes(file.read_bytes())
    sequence = tmp / "SequenceChecks.hpp"
    original = sequence.read_text()
    original_steps = "constexpr unsigned kSteps = 500;"
    assert original.count(original_steps) == 1
    sequence.write_text(original.replace(original_steps, "constexpr unsigned kSteps = 10000;"))
    print("Temporary test delta: kSteps 500 → 10000; histories 20; seed 0xEC010007")
    unity_obj = tmp / "unity.o"
    run(["gcc", *flags, "-I", stage7.UNITY, "-c", stage7.UNITY / "unity.c", "-o", unity_obj])
    binary = tmp / "stage7_extended"
    run(["g++", "-std=c++17", "-Wall", "-Wextra", "-Werror", "-Wshadow", *flags,
         "-I", stage7.PROJECT / "include", "-I", stage7.PROJECT / "test/native/support",
         "-I", stage7.UNITY, tmp / TEST.name, stage7.TRACKER, stage7.SAMPLER,
         *stage7.DEPENDENCIES, unity_obj, "-o", binary])
    output = run([binary], capture_output=True, text=True, env=env, timeout=60).stdout
    print(output, end="")
    assert re.search(r"PRESENCE_ORACLE seed=0xEC010007 histories=20 steps=200000\b", output)
    assert "18 Tests 0 Failures 0 Ignored" in output
verify_source()
