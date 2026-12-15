#!/usr/bin/env python3
"""Targeted mutation runner with verified failure classification (Q-01 / STD-TEST-06).

Strictly distinguishes:
  - DETECTED_ASSERTION : Clean Unity assertion failure (Failures >= 1, rc in 1..127,
                         zero signal/sanitizer crash markers).
  - SURVIVED           : Clean exit 0 with Unity 0 Failures (mutant NOT caught!).
  - COMPILE_ERROR      : Mutated source failed to compile.
  - CRASH_OR_SIGNAL    : Process died by signal (rc < 0 or rc >= 128) or emitted
                         ASan/UBSan/TSan/SIGSEGV/SIGABRT/abort markers.
  - EMPTY_EXIT         : Non-zero exit without a parseable Unity summary.
  - HARNESS_ERROR      : Timeout, missing executable, or inconsistent test output.

Never modifies repository files in place: all mutations compile & execute inside an
isolated ephemeral TemporaryDirectory.
"""

from __future__ import annotations

import argparse
from dataclasses import dataclass
from enum import Enum
import pathlib
import re
import shutil
import subprocess
import sys
import tempfile
from typing import Sequence


class MutationVerdict(str, Enum):
    DETECTED_ASSERTION = "DETECTED_ASSERTION"
    SURVIVED = "SURVIVED"
    COMPILE_ERROR = "COMPILE_ERROR"
    CRASH_OR_SIGNAL = "CRASH_OR_SIGNAL"
    EMPTY_EXIT = "EMPTY_EXIT"
    HARNESS_ERROR = "HARNESS_ERROR"


UNITY_SUMMARY_RE = re.compile(r"(\d+)\s+Tests\s+(\d+)\s+Failures\s+(\d+)\s+Ignored")
CRASH_MARKERS: tuple[str, ...] = (
    "AddressSanitizer",
    "UndefinedBehaviorSanitizer",
    "ThreadSanitizer",
    "LeakSanitizer",
    "Segmentation fault",
    "SIGSEGV",
    "SIGABRT",
    "SIGFPE",
    "SIGILL",
    "SIGBUS",
    "Aborted",
    "Assertion `",
    "terminate called",
    "stack smashing detected",
)


def classify_mutation_run(
    *,
    compile_rc: int,
    run_rc: int | None,
    stdout: str,
    stderr: str,
    timed_out: bool = False,
) -> tuple[MutationVerdict, str]:
    """Deterministically classify one mutation execution without conflating crashes and assertions."""
    if compile_rc != 0:
        return MutationVerdict.COMPILE_ERROR, f"compile_rc={compile_rc}"
    if timed_out or run_rc is None:
        return MutationVerdict.HARNESS_ERROR, "timeout_or_missing_run_rc"

    combined = f"{stdout}\n{stderr}"
    if run_rc < 0 or run_rc >= 128:
        return MutationVerdict.CRASH_OR_SIGNAL, f"signal_rc={run_rc}"
    for marker in CRASH_MARKERS:
        if marker in combined:
            return MutationVerdict.CRASH_OR_SIGNAL, f"marker={marker} rc={run_rc}"

    matches = list(UNITY_SUMMARY_RE.finditer(combined))
    if not matches:
        if run_rc != 0:
            return MutationVerdict.EMPTY_EXIT, f"no_unity_summary rc={run_rc}"
        return MutationVerdict.HARNESS_ERROR, "exit_zero_without_unity_summary"

    last = matches[-1]
    tests = int(last.group(1))
    failures = int(last.group(2))
    ignored = int(last.group(3))
    if tests <= 0:
        return MutationVerdict.HARNESS_ERROR, f"zero_tests_executed rc={run_rc}"

    if run_rc == 0 and failures == 0:
        return MutationVerdict.SURVIVED, f"tests={tests} failures=0 ignored={ignored}"
    if run_rc != 0 and failures >= 1:
        return MutationVerdict.DETECTED_ASSERTION, f"tests={tests} failures={failures} ignored={ignored} rc={run_rc}"
    return MutationVerdict.HARNESS_ERROR, f"inconsistent rc={run_rc} tests={tests} failures={failures}"


@dataclass(frozen=True)
class TargetedMutant:
    mutant_id: str
    finding_id: str
    rel_file: str
    target: str
    replacement: str
    suite: str
    description: str


COMMON_NATIVE_SRCS: tuple[str, ...] = (
    "src/hardware/ColorSensor.cpp",
    "src/hardware/SizeSensor.cpp",
    "src/hardware/Display.cpp",
    "src/hardware/GateActuator.cpp",
    "src/hardware/SortingActuator.cpp",
    "src/calibration/ColorCalibration.cpp",
    "src/calibration/Ec01Diameter.cpp",
    "src/application/MeasurementAcquisition.cpp",
    "src/application/CooperativeAcquisition.cpp",
    "src/application/OrangeSorter.cpp",
    "src/application/SortingEventLogger.cpp",
    "src/application/SortingCounters.cpp",
    "src/application/SortingOutcomePipeline.cpp",
    "src/application/FaultSupervisor.cpp",
    "src/application/ProductionApplication.cpp",
    "src/application/FruitPresenceTracker.cpp",
    "src/application/UltrasonicSampler.cpp",
    "src/application/ClassificationAdmission.cpp",
    "src/classification/MeasurementValidation.cpp",
    "src/classification/RuleBaselineClassifier.cpp",
    "src/classification/RandomForestClassifier.cpp",
    "src/classification/SortingDecision.cpp",
    "src/cloud/NetworkTimeService.cpp",
    "src/cloud/CloudClient.cpp",
    "src/cloud/OfflineRecordQueue.cpp",
    "src/cloud/NetworkWorkerBridge.cpp",
    "src/diagnostics/HardwareDiagnostics.cpp",
)

SUITE_TEST_MAIN: dict[str, str] = {
    "test_hardware_diagnostics": "test/native/test_hardware_diagnostics/test_main.cpp",
    "test_full_integration": "test/native/test_full_integration/test_main.cpp",
    "test_color_sensor": "test/native/test_color_sensor/test_main.cpp",
    "test_size_sensor": "test/native/test_size_sensor/test_main.cpp",
    "test_oled_incremental": "test/native/test_oled_incremental/test_main.cpp",
    "test_network_time": "test/native/test_network_time/test_main.cpp",
    "test_network_worker": "test/native/test_network_worker/test_main.cpp",
    "test_offline_queue": "test/native/test_offline_queue/test_main.cpp",
}


DEFAULT_MUTANTS: tuple[TargetedMutant, ...] = (
    TargetedMutant(
        "M01_S01_DISPATCH_EXPIRY",
        "S-01",
        "src/diagnostics/HardwareDiagnostics.cpp",
        "    if (confirmationExpired(nowMs)) {\n        return;\n    }\n    invalidateS1ConfirmationIfNeeded(srv);",
        "    if (false && confirmationExpired(nowMs)) {\n        return;\n    }\n    invalidateS1ConfirmationIfNeeded(srv);",
        "test_hardware_diagnostics",
        "Disable pre-dispatch confirmation expiry guard before servo actuation",
    ),
    TargetedMutant(
        "M02_S01_PENDING_RX_GUARD",
        "S-01",
        "src/diagnostics/HardwareDiagnostics.cpp",
        "    if (inputPending) {\n        handleAbort(nowMs, \"SerialInputPendingBeforeDispatch\");\n        return;\n    }",
        "    if (false && inputPending) {\n        handleAbort(nowMs, \"SerialInputPendingBeforeDispatch\");\n        return;\n    }",
        "test_hardware_diagnostics",
        "Disable buffered Serial input abort guard before servo actuation",
    ),
    TargetedMutant(
        "M03_S01_S1_INTERLOCK",
        "S-01/I-07",
        "src/diagnostics/HardwareDiagnostics.cpp",
        "    if (isS2 && !isS1SafeForS2(srv)) {",
        "    if (false && isS2 && !isS1SafeForS2(srv)) {",
        "test_hardware_diagnostics",
        "Bypass S1 closed/confirmed interlock prior to S2 motion",
    ),
    TargetedMutant(
        "M04_S05_DETACHED_GUIDE_COLD",
        "S-05",
        "src/application/ProductionApplication.cpp",
        "    obs.health.guideFaultActive = guideWasReady_ && !obs.guideReady;",
        "    obs.health.guideFaultActive = !obs.guideReady;",
        "test_full_integration",
        "Treat cold-start intentionally detached S2 guide as hardware fault",
    ),
    TargetedMutant(
        "M05_S08_UNIQUE_PING_DEDUP",
        "S-08",
        "src/application/ProductionApplication.cpp",
        "        sample.has_value() && sample->pingId != 0u && sample->pingId != lastObservedPresencePingId_) {",
        "        false && sample.has_value() && sample->pingId != 0u && sample->pingId != lastObservedPresencePingId_) {",
        "test_full_integration",
        "Drop propagation of ultrasonic ping identity and errors into FaultSupervisor",
    ),
    TargetedMutant(
        "M06_S08_CLEANUP_FAIL_PROP",
        "S-08",
        "src/application/ProductionApplication.cpp",
        "    obs.health.cleanupFailed = gates.cleanupFailed ||\n                               deps_.colorSensor.batchCleanupFailed() ||\n                               deps_.ultrasonicSampler.captureCleanupFailed();",
        "    obs.health.cleanupFailed = gates.cleanupFailed;",
        "test_full_integration",
        "Drop real sensor cleanupFailed observation in ProductionApplication",
    ),
    TargetedMutant(
        "M07_S06_WAIT_READY_AVALID",
        "S-06",
        "src/hardware/ColorSensor.cpp",
        "            if ((status & kAdcValid) != 0) {\n                return readRaw(outReading);\n            }",
        "            if (true || (status & kAdcValid) != 0) {\n                return readRaw(outReading);\n            }",
        "test_color_sensor",
        "Read raw RGBC immediately before AVALID asserts in waitReadyAndReadRaw",
    ),
    TargetedMutant(
        "M08_S09_ULTRASONIC_SPACING",
        "S-09",
        "src/hardware/SizeSensor.cpp",
        "            if (elapsed < SystemConfig::kSizePingIdleUs) {",
        "            if (false && elapsed < SystemConfig::kSizePingIdleUs) {",
        "test_size_sensor",
        "Skip >= 61,000 us ultrasonic inter-ping guard in readDistanceMmGuarded",
    ),
    TargetedMutant(
        "M09_S10_MENU14_REPLAY_CHECK",
        "S-10",
        "src/diagnostics/HardwareDiagnostics.cpp",
        "         (std::strncmp(gDiagReplayHarness.v11Logs[0], expectPrefix1, std::strlen(expectPrefix1)) == 0) &&",
        "         (std::strncmp(gDiagReplayHarness.v11Logs[0], expectPrefix1, std::strlen(expectPrefix1)) != 0) &&",
        "test_hardware_diagnostics",
        "Invert Menu 14 original timestamp preservation check",
    ),
    TargetedMutant(
        "M10_S11_MENU17_MANDATORY_TCS",
        "S-11",
        "src/diagnostics/HardwareDiagnostics.cpp",
        "    const bool ok = sc.i2cBusOk && sc.tcs34725Ack && sc.servosDisarmedAtBoot;",
        "    const bool ok = sc.i2cBusOk && sc.servosDisarmedAtBoot;",
        "test_hardware_diagnostics",
        "Allow Menu 17 self-check PASS when mandatory TCS34725 is absent",
    ),
    TargetedMutant(
        "M11_S12_CSV_CRLF_TERMINATOR",
        "S-12",
        "src/diagnostics/HardwareDiagnostics.cpp",
        "    io_.writeText(io_.context, \"\\r\\n\");",
        "    io_.writeText(io_.context, \"\\n\");",
        "test_hardware_diagnostics",
        "Revert diagnostic CSV header terminator from CRLF to LF",
    ),
    TargetedMutant(
        "M12_S07_RECOVERY_ABSENT_OLED",
        "S-07",
        "src/hardware/Display.cpp",
        "        if (!degraded_) {\n            return DisplayError::NotInitialized;\n        }",
        "        if (false && !degraded_) {\n            return DisplayError::NotInitialized;\n        }",
        "test_oled_incremental",
        "Emit recovery Wire traffic even when OLED was never initialized at boot",
    ),
    TargetedMutant(
        "M13_S07_RECOVERY_PREEMPT",
        "S-07",
        "src/hardware/Display.cpp",
        "        if (!sensorBusIdle) {\n            // Strict STD-I2C-01 / Option A preemption: ZERO Wire traffic while sensor bus is busy.",
        "        if (false && !sensorBusIdle) {\n            // Strict STD-I2C-01 / Option A preemption: ZERO Wire traffic while sensor bus is busy.",
        "test_oled_incremental",
        "Violate STD-I2C-01 bus preemption during OLED recovery",
    ),
    TargetedMutant(
        "M14_S07_RECOVERY_BACKOFF",
        "S-07",
        "src/hardware/Display.cpp",
        "        if (recoveryStep_ == 0u &&\n            static_cast<uint32_t>(nowMs - lastRecoveryAnchorMs_) < recoveryBackoffMs_) {",
        "        if (false && recoveryStep_ == 0u &&\n            static_cast<uint32_t>(nowMs - lastRecoveryAnchorMs_) < recoveryBackoffMs_) {",
        "test_oled_incremental",
        "Bypass exponential backoff cooldown in OLED stepRecovery",
    ),
    TargetedMutant(
        "M15_N03_URGENT_PAUSE_POLL",
        "N-03",
        "src/cloud/CloudClient.cpp",
        "    res.commandAcceptedThisTick = pollUrgentPause();",
        "    res.commandAcceptedThisTick = false;",
        "test_network_worker",
        "Disable urgent remote V4=0 pause mailbox polling",
    ),
    TargetedMutant(
        "M16_N05_OFFLINE_UPTIME_FALLBACK",
        "N-05",
        "src/cloud/OfflineRecordQueue.cpp",
        "    if (timeError == NetworkError::NotInitialized) {",
        "    if (false && timeError == NetworkError::NotInitialized) {",
        "test_offline_queue",
        "Reject local offline queue intake when network credentials are unconfigured",
    ),
    TargetedMutant(
        "M17_N06_NTP_CAPTURE_AGE",
        "N-06",
        "src/cloud/NetworkTimeService.cpp",
        "                    sampleAccumMs = monotonicAccumMs_ - ageMs;",
        "                    sampleAccumMs = monotonicAccumMs_;",
        "test_network_time",
        "Ignore NTP monotonic capture delay compensation on first sync",
    ),
    TargetedMutant(
        "M18_N07_ASYNC_WRITE_DISPOSITION",
        "N-07",
        "src/cloud/CloudClient.cpp",
        "        if (transport_.writePinAsync && transport_.pollWriteOutcome) {\n            const uint32_t token = allocateWriteToken();\n            if (transport_.writePinAsync(transport_.context, status_.activeSessionId, token, pin, confirmed)) {",
        "        if (false && transport_.writePinAsync && transport_.pollWriteOutcome) {\n            const uint32_t token = allocateWriteToken();\n            if (transport_.writePinAsync(transport_.context, status_.activeSessionId, token, pin, confirmed)) {",
        "test_network_worker",
        "Bypass async Core-0 write disposition tracking for event telemetry",
    ),
)


def find_unity_sources(code_hw: pathlib.Path) -> tuple[pathlib.Path, pathlib.Path]:
    candidates = [
        code_hw / ".pio" / "libdeps" / "native" / "Unity" / "src",
        pathlib.Path.home() / ".platformio" / "packages" / "tool-unity",
    ]
    for base in candidates:
        unity_c = base / "unity.c"
        if unity_c.is_file():
            return base, unity_c
    raise FileNotFoundError(f"Unity library not found in {candidates}")


def compile_cpp_obj(
    *,
    stage_hw: pathlib.Path,
    rel_src: str,
    unity_inc: pathlib.Path,
    out_obj: pathlib.Path,
    timeout_s: float,
) -> subprocess.CompletedProcess[str]:
    cmd = [
        "g++",
        "-std=c++17",
        "-O1",
        "-Wall",
        "-Wextra",
        "-pthread",
        "-DORANGE_SORTER_NATIVE_CLASSIFICATION_TEST=1",
        "-DORANGE_SORTER_NATIVE_FSM_TEST=1",
        f"-I{stage_hw / 'include'}",
        f"-I{stage_hw / 'test' / 'native' / 'support'}",
        f"-I{unity_inc}",
        "-c",
        str(stage_hw / rel_src),
        "-o",
        str(out_obj),
    ]
    return subprocess.run(cmd, capture_output=True, text=True, check=False, timeout=timeout_s)


def link_and_run_suite(
    *,
    objs: Sequence[pathlib.Path],
    out_bin: pathlib.Path,
    timeout_s: float,
) -> tuple[MutationVerdict, str]:
    link = subprocess.run(
        ["g++", "-pthread", *[str(o) for o in objs], "-o", str(out_bin)],
        capture_output=True,
        text=True,
        check=False,
        timeout=timeout_s,
    )
    if link.returncode != 0:
        return classify_mutation_run(
            compile_rc=link.returncode,
            run_rc=None,
            stdout=link.stdout,
            stderr=link.stderr,
        )
    try:
        run = subprocess.run(
            [str(out_bin)],
            capture_output=True,
            text=True,
            check=False,
            timeout=timeout_s,
        )
        return classify_mutation_run(
            compile_rc=0,
            run_rc=run.returncode,
            stdout=run.stdout,
            stderr=run.stderr,
            timed_out=False,
        )
    except subprocess.TimeoutExpired as exc:
        return classify_mutation_run(
            compile_rc=0,
            run_rc=None,
            stdout=str(exc.stdout or ""),
            stderr=str(exc.stderr or ""),
            timed_out=True,
        )


def run_all_mutants(code_hw: pathlib.Path, timeout_s: float) -> int:
    unity_inc, unity_c = find_unity_sources(code_hw)
    with tempfile.TemporaryDirectory(prefix="orange_mutations_") as td:
        td_path = pathlib.Path(td)
        stage_hw = td_path / "code_hardware"
        shutil.copytree(code_hw / "include", stage_hw / "include")
        shutil.copytree(code_hw / "src", stage_hw / "src")
        shutil.copytree(code_hw / "test", stage_hw / "test")

        obj_dir = td_path / "objs"
        obj_dir.mkdir()
        unity_obj = obj_dir / "unity.o"
        comp_u = subprocess.run(
            ["gcc", "-O1", f"-I{unity_inc}", "-c", str(unity_c), "-o", str(unity_obj)],
            capture_output=True,
            text=True,
            check=False,
            timeout=timeout_s,
        )
        if comp_u.returncode != 0:
            print(f"HARNESS_ERROR compiling unity.c: {comp_u.stderr}", file=sys.stderr, flush=True)
            return 2

        # Precompile all common native objects once for fast, exact incremental mutation runs.
        base_objs: dict[str, pathlib.Path] = {}
        for rel in COMMON_NATIVE_SRCS:
            o = obj_dir / (rel.replace("/", "_") + ".o")
            res = compile_cpp_obj(stage_hw=stage_hw, rel_src=rel, unity_inc=unity_inc, out_obj=o, timeout_s=timeout_s)
            if res.returncode != 0:
                print(f"HARNESS_ERROR compiling {rel}:\n{res.stderr}", file=sys.stderr, flush=True)
                return 2
            base_objs[rel] = o

        suites_needed = sorted({m.suite for m in DEFAULT_MUTANTS})
        suite_main_objs: dict[str, pathlib.Path] = {}
        for suite in suites_needed:
            rel_main = SUITE_TEST_MAIN[suite]
            o = obj_dir / f"main_{suite}.o"
            res = compile_cpp_obj(stage_hw=stage_hw, rel_src=rel_main, unity_inc=unity_inc, out_obj=o, timeout_s=timeout_s)
            if res.returncode != 0:
                print(f"HARNESS_ERROR compiling {rel_main}:\n{res.stderr}", file=sys.stderr, flush=True)
                return 2
            suite_main_objs[suite] = o

            verdict, detail = link_and_run_suite(
                objs=[o, unity_obj, *base_objs.values()],
                out_bin=td_path / f"base_{suite}",
                timeout_s=timeout_s,
            )
            print(f"BASELINE {suite}: {verdict.value} ({detail})", flush=True)
            if verdict != MutationVerdict.SURVIVED:
                print(f"ERROR: Baseline suite {suite} did not pass cleanly!", file=sys.stderr, flush=True)
                return 2

        counts: dict[MutationVerdict, int] = {v: 0 for v in MutationVerdict}
        for mutant in DEFAULT_MUTANTS:
            src_path = stage_hw / mutant.rel_file
            original = src_path.read_text(encoding="utf-8")
            occurrences = original.count(mutant.target)
            if occurrences != 1:
                verdict = MutationVerdict.HARNESS_ERROR
                detail = f"target_occurrences={occurrences}"
            else:
                mutated = original.replace(mutant.target, mutant.replacement, 1)
                src_path.write_text(mutated, encoding="utf-8")
                mut_obj = obj_dir / f"mut_{mutant.mutant_id}.o"
                try:
                    comp = compile_cpp_obj(
                        stage_hw=stage_hw,
                        rel_src=mutant.rel_file,
                        unity_inc=unity_inc,
                        out_obj=mut_obj,
                        timeout_s=timeout_s,
                    )
                    if comp.returncode != 0:
                        verdict, detail = classify_mutation_run(
                            compile_rc=comp.returncode,
                            run_rc=None,
                            stdout=comp.stdout,
                            stderr=comp.stderr,
                        )
                    else:
                        objs = [suite_main_objs[mutant.suite], unity_obj]
                        for rel, bo in base_objs.items():
                            objs.append(mut_obj if rel == mutant.rel_file else bo)
                        verdict, detail = link_and_run_suite(
                            objs=objs,
                            out_bin=td_path / f"mut_{mutant.mutant_id}",
                            timeout_s=timeout_s,
                        )
                finally:
                    src_path.write_text(original, encoding="utf-8")
            counts[verdict] += 1
            print(
                f"MUTANT {mutant.mutant_id} [{mutant.finding_id}] ({mutant.suite}): "
                f"{verdict.value} | {detail} | {mutant.description}",
                flush=True,
            )

        print(
            f"SUMMARY total={len(DEFAULT_MUTANTS)} "
            f"detected_assertion={counts[MutationVerdict.DETECTED_ASSERTION]} "
            f"survived={counts[MutationVerdict.SURVIVED]} "
            f"crash_or_signal={counts[MutationVerdict.CRASH_OR_SIGNAL]} "
            f"compile_error={counts[MutationVerdict.COMPILE_ERROR]} "
            f"empty_exit={counts[MutationVerdict.EMPTY_EXIT]} "
            f"harness_error={counts[MutationVerdict.HARNESS_ERROR]}",
            flush=True,
        )
        return 0 if counts[MutationVerdict.DETECTED_ASSERTION] == len(DEFAULT_MUTANTS) else 1


def main(argv: Sequence[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description="Verified-failure-classifying targeted mutation runner (Q-01).")
    parser.add_argument(
        "--code-hardware-dir",
        type=pathlib.Path,
        default=pathlib.Path(__file__).resolve().parents[1],
        help="Path to code_hardware/ directory.",
    )
    parser.add_argument("--timeout", type=float, default=45.0, help="Per-step timeout in seconds.")
    args = parser.parse_args(argv)
    return run_all_mutants(args.code_hardware_dir.resolve(), args.timeout)


if __name__ == "__main__":
    sys.exit(main())
