#!/usr/bin/env python3
"""Deterministic Xtensa ESP32 integrity, resource, stack & archive audit script.

Documented invocations (run from repository root):
  1. Full read-only Xtensa integrity audit (unbuffered, bounded timeout):
       timeout 180 python3 -u -B code_hardware/scripts/check_xtensa_integrity.py

  2. Full audit with custom environment or timeouts:
       timeout 180 python3 -u -B code_hardware/scripts/check_xtensa_integrity.py \
         --env esp32doit-devkit-v1 --cmd-timeout 60 --total-timeout 150

  3. Standalone deterministic sizeof assembly parser check:
       python3 -u -B code_hardware/scripts/check_xtensa_integrity.py \
         --parse-asm /path/to/sizeof_probe.s --expect sz_FaultSupervisor sz_CloudClient

  4. Parser regression tests:
       timeout 30 python3 -u -B -m unittest -v code_hardware/scripts/test_check_xtensa_integrity.py

Design guarantees:
  - Deterministic O(N) line-by-line assembly parser (zero nested regex repetition;
    immune to catastrophic backtracking on large compiler-generated .s files).
  - Explicit ValueError/RuntimeError checks (never disabled under python -O).
  - Enforces both per-subprocess timeout and total audit wall-clock deadline.
  - Strictly read-only on repository source and historical evidence directories;
    all compiler scratch artifacts live in an ephemeral TemporaryDirectory.
"""

from __future__ import annotations

import argparse
import json
import pathlib
import re
import subprocess
import sys
import tempfile
import time
from typing import Sequence

EXPECTED_SIZEOF_SYMBOLS: tuple[str, ...] = (
    "sz_StackType",
    "sz_FaultSupervisor",
    "sz_FaultDiagnosticSnapshot",
    "sz_FaultObservationInput",
    "sz_RecoveryRequestInput",
    "sz_StateContainmentPlan",
    "sz_SortingOutcomePipeline",
    "sz_NetworkTimeService",
    "sz_CloudClient",
    "sz_OfflineRecordQueue",
    "sz_CombinedStage11To16",
    "sz_NetworkWorkerBridge",
    "sz_ProductionApplication",
    "sz_Display",
    "sz_HardwareDiagnostics",
)

ZERO_HEAP_PROD_OBJECTS: tuple[str, ...] = (
    "src/application/SortingEventLogger.cpp.o",
    "src/application/SortingCounters.cpp.o",
    "src/application/SortingOutcomePipeline.cpp.o",
    "src/application/FaultSupervisor.cpp.o",
    "src/application/ProductionApplication.cpp.o",
    "src/cloud/NetworkTimeService.cpp.o",
    "src/cloud/CloudClient.cpp.o",
    "src/cloud/OfflineRecordQueue.cpp.o",
    "src/cloud/NetworkWorkerBridge.cpp.o",
)

REQUIRED_INTEGRATED_ELF_SYMBOLS: tuple[str, ...] = (
    "OrangeSorter",
    "FaultSupervisor",
    "SortingOutcomePipeline",
    "SortingEventLogger",
    "SortingCounters",
    "NetworkTimeService",
    "CloudClient",
    "OfflineRecordQueue",
    "NetworkWorkerBridge",
    "Esp32NetworkWorker",
    "ProductionApplication",
)

FORBIDDEN_DIAGNOSTIC_ELF_SYMBOLS: tuple[str, ...] = (
    "HardwareDiagnostics",
    "ServoSmoke",
    "timing_14_blynk",
    "timing_integrated",
    "gDiagSink",
    "gDiagIsolatedQueue",
    "runControlledIntegratedCycle",
    "manualServo_",
)


def log(msg: str) -> None:
    print(msg, flush=True)


def remaining_timeout(deadline: float, cmd_timeout_s: int) -> float:
    rem = deadline - time.monotonic()
    if rem <= 0:
        raise TimeoutError("Total Xtensa integrity audit timeout exceeded.")
    return min(float(cmd_timeout_s), rem)


def run_cmd(
    cmd: Sequence[str],
    *,
    cwd: pathlib.Path | None = None,
    timeout_s: float = 60.0,
) -> str:
    proc = subprocess.run(
        list(cmd),
        cwd=cwd,
        capture_output=True,
        text=True,
        check=False,
        timeout=timeout_s,
    )
    if proc.returncode != 0:
        raise RuntimeError(
            f"Command failed (rc={proc.returncode}): {' '.join(cmd)}\n"
            f"stdout:\n{proc.stdout}\nstderr:\n{proc.stderr}"
        )
    return proc.stdout


def parse_xtensa_sizeof_assembly(asm_text: str, expected: Sequence[str]) -> dict[str, int]:
    """Deterministic O(N) line-by-line parser for Xtensa assembly sizeof symbols.

    Rejects empty/duplicate expected lists, missing symbols, duplicate symbol labels,
    duplicate data directives under one symbol, non-integer directives, and values <= 0.
    """
    if not expected:
        raise ValueError("expected symbols must not be empty")

    expected_set: set[str] = set()
    dup_expected: list[str] = []
    for sym in expected:
        if sym in expected_set:
            dup_expected.append(sym)
        expected_set.add(sym)
    if dup_expected:
        raise ValueError(f"Duplicate entries in expected symbols: {dup_expected}")

    results: dict[str, int] = {}
    duplicates: list[str] = []
    active_sym: str | None = None

    for raw_line in asm_text.splitlines():
        line = raw_line.strip()
        if not line:
            continue
        if "#" in line:
            line = line.split("#", 1)[0].strip()
        if not line:
            continue

        if line.endswith(":") and " " not in line and "\t" not in line:
            label = line[:-1]
            if label in expected_set:
                if label in results:
                    duplicates.append(label)
                active_sym = label
            else:
                active_sym = None
            continue

        if active_sym is None:
            continue

        if line.startswith((".section", ".text", ".bss", ".rodata", ".file", ".size")):
            active_sym = None
            continue

        parts = line.split()
        if len(parts) >= 2 and parts[0] in (".long", ".word", ".4byte"):
            val_tok = parts[1].rstrip(",")
            try:
                val = int(val_tok, 0)
            except ValueError as exc:
                raise ValueError(f"Non-integer directive for {active_sym}: {line}") from exc
            if val <= 0:
                raise ValueError(f"Invalid non-positive sizeof for {active_sym}: {val}")
            if active_sym in results:
                duplicates.append(active_sym)
            else:
                results[active_sym] = val

    if duplicates:
        raise ValueError(f"Duplicate sizeof symbols in assembly: {duplicates}")
    missing = [s for s in expected if s not in results]
    if missing:
        raise ValueError(f"Missing sizeof symbols in assembly: {missing}")
    return results


def parse_stack_usage_file(su_text: str) -> tuple[list[tuple[str, int, str]], int, str]:
    """Deterministic line-by-line parser for GCC -fstack-usage (.su) files."""
    frames: list[tuple[str, int, str]] = []
    max_bytes = 0
    max_fn = ""

    for raw_line in sorted(su_text.splitlines()):
        line = raw_line.strip()
        if not line:
            continue
        parts = line.split("\t")
        if len(parts) < 3:
            raise ValueError(f"Malformed stack-usage line: {line}")
        try:
            frame_bytes = int(parts[1])
        except ValueError as exc:
            raise ValueError(f"Invalid stack size in line: {line}") from exc
        kind = parts[2].strip()
        if kind != "static":
            raise ValueError(f"Non-static stack frame detected: {line}")
        fn_name = parts[0].split(":", 3)[-1]
        frames.append((fn_name, frame_bytes, kind))
        if frame_bytes > max_bytes:
            max_bytes = frame_bytes
            max_fn = fn_name

    if not frames:
        raise ValueError("No stack-usage entries found in .su output")
    return frames, max_bytes, max_fn


def check_worker_stack_call(disassembly: str, stack_address: int, stack_size: int) -> None:
    """Check the outgoing depth (a12) and buffer (a15) in the Xtensa call8 ABI."""
    if stack_size != 6144 or stack_address % 16 != 0:
        raise ValueError(f"Worker stack must be 6144 bytes and 16-byte aligned: {stack_size} at {stack_address:#x}")
    depth = None
    buffer = None
    depth_start = buffer_start = 0
    call_sites = []
    branch_targets = []
    for line in disassembly.splitlines():
        instruction = re.fullmatch(r"\s*([0-9a-f]+):\s+[0-9a-f]+\s+([\w.]+)(?:\s+(.*))?", line)
        if instruction is None:
            continue
        address, opcode, operands = instruction.groups()
        pc = int(address, 16)
        operands = operands or ""
        if opcode.startswith("call"):
            if opcode == "call8" and "<xTaskCreateStaticPinnedToCore>" in operands:
                if depth != stack_size or buffer != stack_address:
                    raise ValueError(f"Worker task depth/buffer mismatch: depth={depth}, buffer={buffer}")
                call_sites.append((min(depth_start, buffer_start), pc))
            depth = buffer = None
        elif opcode.startswith(("b", "loop")) or opcode in ("j", "jx"):
            target = re.search(r"(?:^|,\s*)([0-9a-f]+)\s+<[^>]+>\s*$", operands)
            if target is None:
                raise ValueError(f"Cannot verify worker branch target: {line.strip()}")
            branch_targets.append(int(target[1], 16))
            depth = buffer = None
        elif opcode.startswith("ret"):
            depth = buffer = None
        elif operands.startswith("a12, "):
            if opcode in ("movi", "movi.n"):
                depth = int(operands.split(", ")[1], 0)
                depth_start = pc
            elif opcode == "slli" and depth is not None and operands.startswith("a12, a12, "):
                depth <<= int(operands.rsplit(", ", 1)[1], 0)
            elif opcode == "l32r":
                literal = re.search(r"\(([0-9a-f]+)(?:\s|\))", operands)
                depth = int(literal[1], 16) if literal else None
                depth_start = pc
            else:
                depth = None
        elif operands.startswith("a15, "):
            address = re.search(r"\(([0-9a-f]+) <[^>]+::gWorkerStack>\)", operands)
            buffer = int(address[1], 16) if opcode == "l32r" and address else None
            buffer_start = pc
    if len(call_sites) != 1:
        raise ValueError(f"Expected one linked xTaskCreateStaticPinnedToCore call in worker start, found {len(call_sites)}")
    setup_start, call_pc = call_sites[0]
    if any(setup_start < target <= call_pc for target in branch_targets):
        raise ValueError("Branch enters worker task argument setup after its first definition")


def audit_worker_stack(
    elf: pathlib.Path, nm_bin: pathlib.Path, objdump_bin: pathlib.Path,
    deadline: float, cmd_timeout_s: int,
) -> None:
    symbols = run_cmd(
        [str(nm_bin), "-S", "-C", "--defined-only", str(elf)],
        timeout_s=remaining_timeout(deadline, cmd_timeout_s),
    )
    stacks = re.findall(r"^([0-9a-f]+) ([0-9a-f]+) [bB] .*::gWorkerStack$", symbols, re.M)
    functions = re.findall(
        r"^([0-9a-f]+) ([0-9a-f]+) [tT] orange_sorter::cloud::Esp32NetworkWorker::start\(.*\)$",
        symbols, re.M,
    )
    if len(stacks) != 1 or len(functions) != 1:
        raise ValueError(f"Expected one worker stack symbol and one start function in {elf}")
    stack_address, stack_size = (int(value, 16) for value in stacks[0])
    start, length = (int(value, 16) for value in functions[0])
    disassembly = run_cmd(
        [str(objdump_bin), "-dC", f"--start-address={start:#x}",
         f"--stop-address={start + length:#x}", str(elf)],
        timeout_s=remaining_timeout(deadline, cmd_timeout_s),
    )
    check_worker_stack_call(disassembly, stack_address, stack_size)
    log(f"WORKER_STACK_ABI_OK {elf.parent.name}: storage and task depth {stack_size} bytes, aligned to 16")


def audit_production_elf_symbols(elf: pathlib.Path, nm_bin: pathlib.Path, timeout_s: float) -> None:
    """Require a readable linked production image and reject diagnostic symbols."""
    if not elf.is_file():
        raise FileNotFoundError(f"Missing production ELF: {elf}")
    symbols = run_cmd([str(nm_bin), "-C", "--defined-only", str(elf)], timeout_s=timeout_s)
    missing = [name for name in REQUIRED_INTEGRATED_ELF_SYMBOLS if name not in symbols]
    if missing:
        raise RuntimeError(f"Production ELF missing required integrated modules: {missing}")
    forbidden = [name for name in FORBIDDEN_DIAGNOSTIC_ELF_SYMBOLS if name in symbols]
    if forbidden:
        raise RuntimeError(f"Production ELF leaked diagnostic/manual symbols: {forbidden}")
    log(f"INTEGRATED_PRODUCTION_ELF_COMPOSITION_OK ({len(REQUIRED_INTEGRATED_ELF_SYMBOLS)}/{len(REQUIRED_INTEGRATED_ELF_SYMBOLS)} present)")
    log(f"DIAGNOSTIC_EXCLUSION_FROM_PRODUCTION_ELF_OK (0/{len(FORBIDDEN_DIAGNOSTIC_ELF_SYMBOLS)} leaked)")


def run_full_audit(
    *,
    repo_root: pathlib.Path,
    env_name: str,
    cmd_timeout_s: int,
    total_timeout_s: int,
    skip_archives: bool,
) -> int:
    deadline = time.monotonic() + float(total_timeout_s)
    code_hw = repo_root / "code_hardware"
    build_dir = code_hw / ".pio" / "build" / env_name
    diag_build_dir = code_hw / ".pio" / "build" / "hardware_diagnostics"

    log("=== 1. SOURCE HYGIENE CHECKS (ZERO-HEAP APPLICATION & DIAGNOSTIC MODULES) ===")
    checked_sources = (
        "include/application/FaultSupervisor.hpp",
        "src/application/FaultSupervisor.cpp",
        "include/application/ProductionApplication.hpp",
        "src/application/ProductionApplication.cpp",
        "include/cloud/SpscRingBuffer.hpp",
        "include/cloud/NetworkWorkerBridge.hpp",
        "src/cloud/NetworkWorkerBridge.cpp",
        "include/diagnostics/HardwareDiagnostics.hpp",
        "src/diagnostics/HardwareDiagnostics.cpp",
    )
    forbidden_tokens = (
        r"\bmalloc\b",
        r"\bcalloc\b",
        r"\brealloc\b",
        r"\bfree\b",
        r"\bnew\b",
        r"(?<!=\s)\bdelete\b",
        r"\bstd::vector\b",
        r"\bstd::string\b",
        r"\bString\b",
        r"\bthrow\b",
        r"\btry\b",
        r"\bcatch\b",
        r"\bdelay\s*\(",
        r"\bdetach\s*\(",
    )
    hits: list[tuple[str, str]] = []
    for rel in checked_sources:
        txt = (code_hw / rel).read_text(encoding="utf-8")
        stripped = re.sub(r"//.*", "", txt)
        stripped = re.sub(r"/\*.*?\*/", "", stripped, flags=re.S)
        for pat in forbidden_tokens:
            if re.search(pat, stripped):
                hits.append((rel, pat))
    if hits:
        raise RuntimeError(f"FORBIDDEN_SOURCE_TOKENS: {hits}")
    log(f"ZERO_HEAP_BLOCKING_DETACH_SOURCE_OK ({len(checked_sources)}/{len(checked_sources)})")

    log("\n=== 2. SECRETS CHECK ===")
    tracked = run_cmd(
        ["git", "ls-files"],
        cwd=repo_root,
        timeout_s=remaining_timeout(deadline, cmd_timeout_s),
    )
    if any(pathlib.PurePosixPath(p).name == "Secrets.hpp" for p in tracked.splitlines()):
        raise RuntimeError("Secrets.hpp is git-tracked!")
    if (code_hw / "include/config/Secrets.hpp").exists():
        raise RuntimeError("Secrets.hpp exists on disk!")
    log("NO_SECRETS_TRACKED_OR_PRESENT_OK")

    log("\n=== 3. ZERO-HEAP / ZERO-EXCEPTION / INLINE-ATOMIC ESP32 OBJECT AUDIT ===")
    meta_raw = run_cmd(
        ["pio", "project", "metadata", "-d", str(code_hw), "-e", env_name, "--json-output"],
        cwd=repo_root,
        timeout_s=remaining_timeout(deadline, cmd_timeout_s),
    )
    meta = json.loads(meta_raw)[env_name]
    cxx = pathlib.Path(meta["cxx_path"])
    nm_bin = cxx.parent / "xtensa-esp32-elf-nm"
    objdump_bin = cxx.parent / "xtensa-esp32-elf-objdump"
    size_bin = cxx.parent / "xtensa-esp32-elf-size"

    bad_undef = re.compile(
        r"\bU\s+(_Znw|_Zna|_Zdl|_Zda|malloc|calloc|realloc|free|"
        r"__cxa_throw|__cxa_begin_catch|__gxx_personality_v0)\b"
    )
    bad_atomic = re.compile(r"\bU\s+__atomic_")

    for rel_obj in ZERO_HEAP_PROD_OBJECTS:
        obj = build_dir / rel_obj
        if not obj.exists():
            raise RuntimeError(f"Missing ESP32 object: {obj} (run pio run -e {env_name} first)")
        nm_out = run_cmd(
            [str(nm_bin), str(obj)],
            cwd=repo_root,
            timeout_s=remaining_timeout(deadline, cmd_timeout_s),
        )
        bad = [ln.strip() for ln in nm_out.splitlines() if bad_undef.search(ln)]
        if bad:
            raise RuntimeError(f"Heap/exception undefined symbol in {obj}: {bad}")
        if obj.name == "NetworkWorkerBridge.cpp.o":
            atom_bad = [ln.strip() for ln in nm_out.splitlines() if bad_atomic.search(ln)]
            if atom_bad:
                raise RuntimeError(f"Non-inline __atomic_* helper in {obj}: {atom_bad}")
        defined_t = sum(1 for ln in nm_out.splitlines() if re.search(r"\s[TW]\s", ln))
        sz_out = run_cmd(
            [str(size_bin), str(obj)],
            cwd=repo_root,
            timeout_s=remaining_timeout(deadline, cmd_timeout_s),
        ).splitlines()[-1].strip()
        log(f"OBJ_OK {obj.name}: defined_T={defined_t} | size: {sz_out}")

    diag_obj = diag_build_dir / "src/diagnostics/HardwareDiagnostics.cpp.o"
    if diag_obj.exists():
        nm_out = run_cmd(
            [str(nm_bin), str(diag_obj)],
            cwd=repo_root,
            timeout_s=remaining_timeout(deadline, cmd_timeout_s),
        )
        bad = [ln.strip() for ln in nm_out.splitlines() if bad_undef.search(ln)]
        if bad:
            raise RuntimeError(f"Heap/exception undefined symbol in {diag_obj}: {bad}")
        sz_out = run_cmd(
            [str(size_bin), str(diag_obj)],
            cwd=repo_root,
            timeout_s=remaining_timeout(deadline, cmd_timeout_s),
        ).splitlines()[-1].strip()
        log(f"OBJ_OK {diag_obj.name} [hardware_diagnostics]: size: {sz_out}")
    log(f"ZERO_HEAP_ZERO_EXCEPTIONS_AND_INLINE_ATOMICS_OBJ_OK ({len(ZERO_HEAP_PROD_OBJECTS)}/{len(ZERO_HEAP_PROD_OBJECTS)})")

    # Verify bounded TLS + TCP socket timeouts in Core-0 worker & timing fixture (I2-01 / C-04):
    # NetworkClient::setConnectionTimeout (not only Stream::setTimeout) MUST be directly called in .text!
    tls_obj_targets = [
        ("esp32doit-devkit-v1", build_dir / "src/cloud/Esp32NetworkWorker.cpp.o"),
    ]
    timing14_obj = code_hw / ".pio" / "build" / "timing_14_blynk" / "test/hardware/timing_14_blynk.cpp.o"
    if timing14_obj.exists():
        tls_obj_targets.append(("timing_14_blynk", timing14_obj))
    for tgt_env, tls_obj in tls_obj_targets:
        if not tls_obj.exists():
            raise RuntimeError(f"Missing TLS adapter object for relocation audit: {tls_obj}")
        relocs = run_cmd(
            [str(objdump_bin), "-r", "-C", str(tls_obj)],
            cwd=repo_root,
            timeout_s=remaining_timeout(deadline, cmd_timeout_s),
        )
        in_text_section = False
        has_conn_timeout_call = False
        has_hs_timeout_call = False
        for ln in relocs.splitlines():
            if ln.startswith("RELOCATION RECORDS FOR ["):
                in_text_section = ".text." in ln or "[.text]" in ln
                continue
            if not in_text_section:
                continue
            if "NetworkClient::setConnectionTimeout" in ln:
                has_conn_timeout_call = True
            if "NetworkClientSecure::setHandshakeTimeout" in ln:
                has_hs_timeout_call = True
        if not has_conn_timeout_call or not has_hs_timeout_call:
            raise RuntimeError(
                f"Bounded TLS/socket timeout relocation missing in {tgt_env}/{tls_obj.name}: "
                f"setConnectionTimeout={has_conn_timeout_call}, setHandshakeTimeout={has_hs_timeout_call}"
            )
        log(f"TLS_TIMEOUT_RELOC_OK {tgt_env}/{tls_obj.name} (setConnectionTimeout + setHandshakeTimeout)")
    log(f"BOUNDED_TLS_SOCKET_TIMEOUT_RELOC_OK ({len(tls_obj_targets)}/{len(tls_obj_targets)})")

    log("\n=== 4. INTEGRATED PRODUCTION ELF COMPOSITION & DIAGNOSTIC EXCLUSION AUDIT ===")
    elf = build_dir / "firmware.elf"
    audit_production_elf_symbols(elf, nm_bin, remaining_timeout(deadline, cmd_timeout_s))
    elf_size = run_cmd(
        [str(size_bin), str(elf)],
        cwd=repo_root,
        timeout_s=remaining_timeout(deadline, cmd_timeout_s),
    ).splitlines()[-1].strip()
    log(f"PROD_ELF_SIZE: {elf_size}")
    audit_worker_stack(elf, nm_bin, objdump_bin, deadline, cmd_timeout_s)

    if (diag_build_dir / "firmware.elf").exists():
        diag_elf_syms = run_cmd(
            [str(nm_bin), str(diag_build_dir / "firmware.elf")],
            cwd=repo_root,
            timeout_s=remaining_timeout(deadline, cmd_timeout_s),
        )
        if "HardwareDiagnostics" not in diag_elf_syms or "OrangeSorter" not in diag_elf_syms:
            raise RuntimeError("hardware_diagnostics ELF missing HardwareDiagnostics or OrangeSorter!")
        diag_size = run_cmd(
            [str(size_bin), str(diag_build_dir / "firmware.elf")],
            cwd=repo_root,
            timeout_s=remaining_timeout(deadline, cmd_timeout_s),
        ).splitlines()[-1].strip()
        log(f"DIAG_ELF_SIZE: {diag_size}")
        log("HARDWARE_DIAGNOSTICS_ELF_VERIFIED_OK")
        audit_worker_stack(diag_build_dir / "firmware.elf", nm_bin, objdump_bin, deadline, cmd_timeout_s)

    ti_build_dir = code_hw / ".pio" / "build" / "timing_integrated"
    if (ti_build_dir / "firmware.elf").exists():
        ti_elf_syms = run_cmd(
            [str(nm_bin), "-C", "--defined-only", str(ti_build_dir / "firmware.elf")],
            cwd=repo_root,
            timeout_s=remaining_timeout(deadline, cmd_timeout_s),
        )
        missing_ti = [name for name in REQUIRED_INTEGRATED_ELF_SYMBOLS if name not in ti_elf_syms]
        if missing_ti:
            raise RuntimeError(f"timing_integrated ELF missing integrated modules: {missing_ti}")
        ti_size = run_cmd(
            [str(size_bin), str(ti_build_dir / "firmware.elf")],
            cwd=repo_root,
            timeout_s=remaining_timeout(deadline, cmd_timeout_s),
        ).splitlines()[-1].strip()
        log(f"TIMING_INTEGRATED_ELF_SIZE: {ti_size}")
        log("TIMING_INTEGRATED_ELF_VERIFIED_OK")
        audit_worker_stack(ti_build_dir / "firmware.elf", nm_bin, objdump_bin, deadline, cmd_timeout_s)

    log("\n=== 5. XTENSA SIZEOF & STACK USAGE AUDIT ===")
    inc_flags: list[str] = []
    for key in ("build", "compatlib"):
        for p in meta["includes"].get(key, []):
            inc_flags.append(f"-I{p}")
    def_flags = [f"-D{d}" for d in meta.get("defines", [])]
    raw_flags = (
        meta["cxx_flags"].split()
        if isinstance(meta["cxx_flags"], str)
        else list(meta["cxx_flags"])
    )
    base_flags = [f for f in raw_flags if f != "-c"]

    with tempfile.TemporaryDirectory(prefix="orange_sorter_xtensa_") as td:
        td_path = pathlib.Path(td)
        su_targets = (
            ("FaultSupervisor", "src/application/FaultSupervisor.cpp"),
            ("NetworkWorkerBridge", "src/cloud/NetworkWorkerBridge.cpp"),
            ("ProductionApplication", "src/application/ProductionApplication.cpp"),
            ("Display", "src/hardware/Display.cpp"),
            ("HardwareDiagnostics", "src/diagnostics/HardwareDiagnostics.cpp"),
        )
        for label, rel_src in su_targets:
            su_obj = td_path / f"{label}.o"
            su_file = td_path / f"{label}.su"
            run_cmd(
                [
                    str(cxx),
                    *base_flags,
                    *def_flags,
                    *inc_flags,
                    "-fstack-usage",
                    "-c",
                    str(code_hw / rel_src),
                    "-o",
                    str(su_obj),
                ],
                cwd=repo_root,
                timeout_s=remaining_timeout(deadline, cmd_timeout_s),
            )
            _, max_frame, max_fn = parse_stack_usage_file(su_file.read_text(encoding="utf-8"))
            log(f"MAX_XTENSA_STACK_FRAME_{label}={max_frame} B ({max_fn})")

        probe_cpp = td_path / "sizeof_probe.cpp"
        probe_s = td_path / "sizeof_probe.s"
        probe_cpp.write_text(
            """
#include <cstddef>
#include <freertos/FreeRTOS.h>
#include "application/FaultSupervisor.hpp"
#include "application/ProductionApplication.hpp"
#include "application/SortingCounters.hpp"
#include "application/SortingEventLogger.hpp"
#include "application/SortingOutcomePipeline.hpp"
#include "cloud/CloudClient.hpp"
#include "cloud/NetworkTimeService.hpp"
#include "cloud/NetworkWorkerBridge.hpp"
#include "cloud/OfflineRecordQueue.hpp"
#include "diagnostics/HardwareDiagnostics.hpp"
#include "hardware/Display.hpp"

extern "C" {
volatile std::size_t sz_StackType = sizeof(StackType_t);
volatile std::size_t sz_FaultSupervisor = sizeof(orange_sorter::application::FaultSupervisor);
volatile std::size_t sz_FaultDiagnosticSnapshot = sizeof(orange_sorter::application::FaultDiagnosticSnapshot);
volatile std::size_t sz_FaultObservationInput = sizeof(orange_sorter::application::FaultObservationInput);
volatile std::size_t sz_RecoveryRequestInput = sizeof(orange_sorter::application::RecoveryRequestInput);
volatile std::size_t sz_StateContainmentPlan = sizeof(orange_sorter::application::StateContainmentPlan);
volatile std::size_t sz_SortingOutcomePipeline = sizeof(orange_sorter::application::SortingOutcomePipeline);
volatile std::size_t sz_NetworkTimeService = sizeof(orange_sorter::cloud::NetworkTimeService);
volatile std::size_t sz_CloudClient = sizeof(orange_sorter::cloud::CloudClient);
volatile std::size_t sz_OfflineRecordQueue = sizeof(orange_sorter::cloud::OfflineRecordQueue);
volatile std::size_t sz_CombinedStage11To16 =
    sizeof(orange_sorter::application::SortingOutcomePipeline) +
    sizeof(orange_sorter::cloud::NetworkTimeService) +
    sizeof(orange_sorter::cloud::CloudClient) +
    sizeof(orange_sorter::cloud::OfflineRecordQueue) +
    sizeof(orange_sorter::application::FaultSupervisor);
volatile std::size_t sz_NetworkWorkerBridge = sizeof(orange_sorter::cloud::NetworkWorkerBridge);
volatile std::size_t sz_ProductionApplication = sizeof(orange_sorter::application::ProductionApplication);
volatile std::size_t sz_Display = sizeof(orange_sorter::hardware::Display);
volatile std::size_t sz_HardwareDiagnostics = sizeof(orange_sorter::diagnostics::HardwareDiagnostics);
}
""",
            encoding="utf-8",
        )
        run_cmd(
            [str(cxx), *base_flags, "-g0", *def_flags, *inc_flags, "-S", str(probe_cpp), "-o", str(probe_s)],
            cwd=repo_root,
            timeout_s=remaining_timeout(deadline, cmd_timeout_s),
        )
        parsed_sizes = parse_xtensa_sizeof_assembly(
            probe_s.read_text(encoding="utf-8"), EXPECTED_SIZEOF_SYMBOLS
        )
        if parsed_sizes["sz_StackType"] != 1:
            raise ValueError("Expected the locked ESP-IDF Xtensa port's one-byte StackType_t")
        for sym in EXPECTED_SIZEOF_SYMBOLS:
            log(f"XTENSA_{sym}={parsed_sizes[sym]}")
        expected_sum = (
            parsed_sizes["sz_SortingOutcomePipeline"]
            + parsed_sizes["sz_NetworkTimeService"]
            + parsed_sizes["sz_CloudClient"]
            + parsed_sizes["sz_OfflineRecordQueue"]
            + parsed_sizes["sz_FaultSupervisor"]
        )
        if parsed_sizes["sz_CombinedStage11To16"] != expected_sum:
            raise RuntimeError(
                f"CombinedStage11To16 mismatch: {parsed_sizes['sz_CombinedStage11To16']} != {expected_sum}"
            )
        log(f"XTENSA_SIZEOF_ALL_OK ({len(parsed_sizes)}/{len(EXPECTED_SIZEOF_SYMBOLS)})")

    if not skip_archives:
        log("\n=== 6. ACCEPTED FINAL ARCHIVES INTEGRITY ===")
        archives = sorted(repo_root.glob("artifact/**/final/SHA256SUMS"))
        if not archives:
            raise RuntimeError("No final/SHA256SUMS archives found under artifact/")
        for arch in archives:
            run_cmd(
                ["sha256sum", "-c", "--quiet", "SHA256SUMS"],
                cwd=arch.parent,
                timeout_s=remaining_timeout(deadline, cmd_timeout_s),
            )
            log(f"ARCHIVE_OK {arch.relative_to(repo_root).as_posix()}")
        log(f"ALL_FINAL_ARCHIVES_OK ({len(archives)}/{len(archives)})")

    return 0


def build_arg_parser() -> argparse.ArgumentParser:
    parser = argparse.ArgumentParser(
        description="Deterministic Xtensa ESP32 integrity, resource, stack, and archive audit."
    )
    parser.add_argument(
        "--repo-root",
        type=pathlib.Path,
        default=pathlib.Path(__file__).resolve().parents[2],
        help="Path to Orange Sorter repository root (default: inferred from script location).",
    )
    parser.add_argument(
        "--env",
        default="esp32doit-devkit-v1",
        help="PlatformIO ESP32 environment to audit (default: esp32doit-devkit-v1).",
    )
    parser.add_argument(
        "--cmd-timeout",
        type=int,
        default=60,
        help="Per-subprocess timeout in seconds (default: 60).",
    )
    parser.add_argument(
        "--total-timeout",
        type=int,
        default=180,
        help="Overall audit deadline in seconds (default: 180).",
    )
    parser.add_argument(
        "--skip-archives",
        action="store_true",
        help="Skip verifying artifact/**/final/SHA256SUMS.",
    )
    parser.add_argument(
        "--parse-asm",
        type=pathlib.Path,
        default=None,
        help="Standalone mode: parse a pre-generated Xtensa .s file for --expect symbols.",
    )
    parser.add_argument(
        "--expect",
        nargs="+",
        default=None,
        help="Expected sizeof symbol names for --parse-asm mode.",
    )
    parser.add_argument("--check-production-elf", type=pathlib.Path,
                        help="Standalone symbol inspection of a built production ELF.")
    parser.add_argument("--nm-bin", type=pathlib.Path,
                        help="Path to xtensa-esp32-elf-nm for standalone ELF inspection.")
    return parser


def main(argv: Sequence[str] | None = None) -> int:
    if hasattr(sys.stdout, "reconfigure"):
        sys.stdout.reconfigure(line_buffering=True)
    args = build_arg_parser().parse_args(argv)
    try:
        if args.check_production_elf is not None:
            if args.parse_asm is not None or args.nm_bin is None:
                raise ValueError("Use --check-production-elf with --nm-bin as a separate audit mode")
            audit_production_elf_symbols(args.check_production_elf, args.nm_bin.resolve(), args.cmd_timeout)
            return 0
        if args.nm_bin is not None:
            raise ValueError("--nm-bin is only used with --check-production-elf")
        if args.parse_asm is not None:
            expected = tuple(args.expect) if args.expect else EXPECTED_SIZEOF_SYMBOLS
            parsed = parse_xtensa_sizeof_assembly(
                args.parse_asm.read_text(encoding="utf-8"), expected
            )
            for sym in expected:
                log(f"XTENSA_{sym}={parsed[sym]}")
            log(f"XTENSA_SIZEOF_ALL_OK ({len(parsed)}/{len(expected)})")
            return 0

        return run_full_audit(
            repo_root=args.repo_root.resolve(),
            env_name=args.env,
            cmd_timeout_s=args.cmd_timeout,
            total_timeout_s=args.total_timeout,
            skip_archives=args.skip_archives,
        )
    except Exception as exc:  # noqa: BLE001
        print(f"ERROR: {exc}", file=sys.stderr, flush=True)
        return 1


if __name__ == "__main__":
    sys.exit(main())
