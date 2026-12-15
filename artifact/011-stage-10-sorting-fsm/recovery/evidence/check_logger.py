#!/usr/bin/env python3
"""Reproduce the host Logger compile regression and verify both format branches."""

from pathlib import Path
import os
import shlex
import subprocess
from tempfile import TemporaryDirectory

ROOT = Path(__file__).resolve().parents[4]
EVIDENCE = Path(__file__).resolve().parent
CXX = os.environ.get("CXX", "g++")

PROBE = r'''
#include <cstdint>
#include "utils/Logger.hpp"

int main() {
    using orange_sorter::utils::LogLevel;
    using orange_sorter::utils::Logger;
    Logger::logf(LogLevel::None, "HIDDEN", "none");
    OS_LOG_DEBUG("HIDDEN", "%s", "debug");
    OS_LOG_ERROR(nullptr, "error=%d", 7);
    OS_LOG_WARN("BOOT", "%s", "warn");
    OS_LOG_INFO("BOOT", "info=%s", "ready");
}
'''
SHIM = r'''
#pragma once
#include <cstdio>
inline unsigned long millis() { return 321; }
struct SerialProbe {
    template <typename... Args>
    int printf(const char* format, Args... args) const {
        return std::printf(format, args...);
    }
};
inline const SerialProbe Serial{};
'''
EXPECTED_HOST = b"[ERR][SYS] error=7\n[WRN][BOOT] warn\n[INF][BOOT] info=ready\n"
EXPECTED_ARDUINO = b"[     321][ERR][SYS] error=7\r\n[     321][WRN][BOOT] warn\r\n[     321][INF][BOOT] info=ready\r\n"

with TemporaryDirectory(prefix="orange-logger-probe-") as directory:
    tmp = Path(directory)
    probe = tmp / "probe.cpp"
    probe.write_text(PROBE)
    (tmp / "Arduino.h").write_text(SHIM)
    bad = tmp / "before" / "utils" / "Logger.hpp"
    bad.parent.mkdir(parents=True)
    bad.write_bytes((EVIDENCE / "Logger.before.hpp.txt").read_bytes())
    cmd = [CXX, "-std=gnu++17", "-Wall", "-Wextra", "-Werror",
           "-DORANGE_SORTER_LOG_LEVEL=3", f"-I{ROOT / 'code_hardware/include'}"]
    red = [CXX, f"-I{tmp / 'before'}", *cmd[1:], "-fsyntax-only", probe]
    print(shlex.join(map(str, red)))
    result = subprocess.run(red, capture_output=True, text=True)
    assert result.returncode != 0 and "zlevelLabel" in result.stderr, result.stderr
    print(f"RED: original host compile rejected (exit={result.returncode})")
    print(result.stderr)
    for name, args, expected in (
        ("native", [], EXPECTED_HOST),
        ("host Arduino format shim", ["-DARDUINO=1", f"-I{tmp}"], EXPECTED_ARDUINO),
    ):
        executable = tmp / "probe"
        build = [*cmd, *args, probe, "-o", executable]
        print(shlex.join(map(str, build)))
        subprocess.run(build, check=True)
        result = subprocess.run([executable], capture_output=True, check=True)
        assert result.stdout == expected, (name, result.stdout, expected)
        print(f"GREEN {name}: exact stdout={result.stdout!r}; None/Debug filtered (exit=0)")
