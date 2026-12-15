#!/usr/bin/env python3
"""Single-source Arduino IDE (.ino) sketch exporter for Orange Sorter (G16).

Exports an Arduino IDE-compatible sketch folder directly from `code_hardware/`
without duplicating active firmware source inside the git repository.

Documented invocations (run from repository root):
  1. Export to an external staging directory (outside code_hardware/):
       python3 -u -B code_hardware/scripts/export_arduino_ino.py \
         --output-dir /tmp/PAS_PenyortirJeruk_Kelompok --sketch-name OrangeSorter

  2. Run regression tests:
       python3 -u -B -m unittest -v code_hardware/scripts/test_export_arduino_ino.py

Safety & integrity guarantees:
  - Refuses writing inside `code_hardware/` (no duplicate firmware trees in repo).
  - Strictly excludes `diagnostics/` (`STD-DIAG-01` excluded from production bundle).
  - Strictly excludes `Secrets.hpp` even if present locally; ships `Secrets.hpp.example`.
  - Deterministically rewrites project `#include` and `__has_include` directives to
    exact relative paths under `src/` so Arduino IDE resolves all headers with only
    `-I<sketch_dir>`.
  - Generates `LIBRARIES_REQUIRED.txt`, `README_COMPILE.txt`, and `EXPORT_SHA256SUMS.txt`
    parsed directly from locked `code_hardware/platformio.ini`.
"""

from __future__ import annotations

import argparse
import configparser
from dataclasses import dataclass
import hashlib
import posixpath
import pathlib
import re
import shutil
import sys
from typing import Any, Sequence

PROJECT_INCLUDE_ROOTS: tuple[str, ...] = (
    "application/",
    "calibration/",
    "classification/",
    "cloud/",
    "config/",
    "diagnostics/",
    "hardware/",
    "models/",
    "utils/",
)

OPTIONAL_UNEXPORTED_HEADERS: frozenset[str] = frozenset({"config/Secrets.hpp"})
EXCLUDED_TOP_DIRS: frozenset[str] = frozenset({"diagnostics"})
VALID_SKETCH_NAME_RE = re.compile(r"^[A-Za-z][A-Za-z0-9_]*$")
INCLUDE_LINE_RE = re.compile(r'^(\s*#\s*include\s*")([^"]+)(".*)$')
HAS_INCLUDE_RE = re.compile(r'(__has_include\s*\(\s*")([^"]+)("\s*\))')
SUPPORTED_EXTENSIONS: frozenset[str] = frozenset({".h", ".hpp", ".c", ".cpp", ".example"})
ARDUINO_ENTRY_POINTS = {"setup": "orangeSorterSetup", "loop": "orangeSorterLoop"}


@dataclass(frozen=True)
class ExportResult:
    sketch_dir: pathlib.Path
    exported_file_count: int


def parse_platformio_metadata(pio_ini: pathlib.Path) -> dict[str, Any]:
    """Parse locked platform, board, monitor_speed, and lib_deps from platformio.ini."""
    if not pio_ini.is_file():
        raise FileNotFoundError(f"platformio.ini not found: {pio_ini}")

    parser = configparser.ConfigParser(interpolation=None)
    parser.read(pio_ini, encoding="utf-8")
    if "common_esp32" not in parser:
        raise ValueError("Missing [common_esp32] section in platformio.ini")

    sec = parser["common_esp32"]
    raw_libs = sec.get("lib_deps", "")
    lib_deps = [line.strip() for line in raw_libs.splitlines() if line.strip()]
    raw_flags = sec.get("build_flags", "")
    build_flags = [line.strip() for line in raw_flags.splitlines() if line.strip()]

    return {
        "platform": sec.get("platform", "").strip(),
        "board": sec.get("board", "").strip(),
        "framework": sec.get("framework", "arduino").strip(),
        "monitor_speed": sec.get("monitor_speed", "115200").strip(),
        "upload_speed": sec.get("upload_speed", "921600").strip(),
        "lib_deps": lib_deps,
        "build_flags": build_flags,
    }


def _relative_posix(from_dir: str, to_file: str) -> str:
    start = "." if not from_dir or from_dir == "." else from_dir
    return posixpath.relpath(to_file, start=start)


def _resolve_include_target(
    raw_target: str,
    *,
    file_rel_to_sketch: pathlib.PurePosixPath,
    known_headers: set[str],
    unresolved: list[str],
) -> str:
    target = raw_target.replace("\\", "/")
    is_project_rooted = any(target.startswith(prefix) for prefix in PROJECT_INCLUDE_ROOTS)

    if target in known_headers or target in OPTIONAL_UNEXPORTED_HEADERS:
        parent_dir = file_rel_to_sketch.parent.as_posix()
        return _relative_posix(parent_dir, f"src/{target}")

    if is_project_rooted:
        unresolved.append(target)
        return raw_target

    # Check relative-to-current-file header inside src/ (e.g. "detail/EchoCapture.hpp")
    parent_posix = file_rel_to_sketch.parent.as_posix()
    if parent_posix.startswith("src/"):
        sub_parent = parent_posix[len("src/") :]
        candidate = posixpath.normpath(posixpath.join(sub_parent, target))
        if candidate in known_headers:
            return target

    # Non-project header (e.g., third-party library header) — leave untouched.
    return raw_target


def rewrite_project_includes(
    source_text: str,
    *,
    file_rel_to_sketch: pathlib.PurePosixPath,
    known_headers: set[str],
) -> tuple[str, list[str]]:
    """Deterministically rewrite `#include` and `__has_include` directives for Arduino IDE."""
    unresolved: list[str] = []
    out_lines: list[str] = []

    for line in source_text.splitlines(keepends=True):
        m_inc = INCLUDE_LINE_RE.match(line)
        if m_inc is not None:
            prefix, target, suffix = m_inc.group(1), m_inc.group(2), m_inc.group(3)
            new_target = _resolve_include_target(
                target,
                file_rel_to_sketch=file_rel_to_sketch,
                known_headers=known_headers,
                unresolved=unresolved,
            )
            ending = "\n" if line.endswith("\n") else ""
            out_lines.append(f"{prefix}{new_target}{suffix}{ending}")
            continue

        if "__has_include" in line:
            def _replace_has(match: re.Match[str]) -> str:
                new_target = _resolve_include_target(
                    match.group(2),
                    file_rel_to_sketch=file_rel_to_sketch,
                    known_headers=known_headers,
                    unresolved=unresolved,
                )
                return f"{match.group(1)}{new_target}{match.group(3)}"

            out_lines.append(HAS_INCLUDE_RE.sub(_replace_has, line))
            continue

        out_lines.append(line)

    return "".join(out_lines), unresolved


def _should_skip(rel_posix: pathlib.PurePosixPath) -> bool:
    if not rel_posix.parts:
        return True
    if rel_posix.parts[0] in EXCLUDED_TOP_DIRS:
        return True
    if rel_posix.name == "Secrets.hpp":
        return True
    if rel_posix.suffix not in SUPPORTED_EXTENSIONS:
        return True
    return False


def _sha256_file(path: pathlib.Path) -> str:
    h = hashlib.sha256()
    with path.open("rb") as fh:
        while True:
            chunk = fh.read(65536)
            if not chunk:
                break
            h.update(chunk)
    return h.hexdigest()


def verify_export_checksums(sketch_dir: pathlib.Path) -> int:
    """Verify every file listed in EXPORT_SHA256SUMS.txt matches its SHA-256 digest."""
    manifest = sketch_dir / "EXPORT_SHA256SUMS.txt"
    if not manifest.is_file():
        raise FileNotFoundError(f"Missing EXPORT_SHA256SUMS.txt in {sketch_dir}")

    count = 0
    for raw in manifest.read_text(encoding="utf-8").splitlines():
        line = raw.strip()
        if not line:
            continue
        parts = line.split("  ", 1)
        if len(parts) != 2:
            raise ValueError(f"Malformed manifest line: {line}")
        expected_hex, rel_path = parts
        target = sketch_dir / rel_path
        if not target.is_file():
            raise FileNotFoundError(f"Manifest target missing: {rel_path}")
        actual_hex = _sha256_file(target)
        if actual_hex != expected_hex:
            raise ValueError(f"Checksum mismatch for {rel_path}: {actual_hex} != {expected_hex}")
        count += 1
    return count


def export_arduino_sketch(
    *,
    code_hardware_dir: pathlib.Path,
    output_parent_dir: pathlib.Path,
    sketch_name: str = "OrangeSorter",
    overwrite: bool = False,
) -> ExportResult:
    """Export `code_hardware/` into an Arduino IDE sketch directory `<output_parent_dir>/<sketch_name>`."""
    if not VALID_SKETCH_NAME_RE.match(sketch_name):
        raise ValueError(f"Invalid Arduino sketch name: {sketch_name!r}")

    src_hw = code_hardware_dir.resolve()
    out_parent = output_parent_dir.resolve()
    try:
        out_parent.relative_to(src_hw)
        raise ValueError(
            f"Refusing to export inside code_hardware tree ({out_parent}) to prevent duplicate firmware sources."
        )
    except ValueError as exc:
        if "Refusing to export" in str(exc):
            raise

    include_root = src_hw / "include"
    src_root = src_hw / "src"
    main_cpp = src_root / "main.cpp"
    pio_ini = src_hw / "platformio.ini"

    if not main_cpp.is_file():
        raise FileNotFoundError(f"Missing production entry point: {main_cpp}")
    meta = parse_platformio_metadata(pio_ini)

    sketch_dir = out_parent / sketch_name
    if sketch_dir.exists():
        if not overwrite:
            raise FileExistsError(f"Target sketch directory already exists: {sketch_dir}")
        shutil.rmtree(sketch_dir)

    # Collect known exported headers from include/ (excluding diagnostics/ & Secrets.hpp).
    known_headers: set[str] = set()
    include_files: list[tuple[pathlib.Path, pathlib.PurePosixPath]] = []
    if include_root.is_dir():
        for path in sorted(include_root.rglob("*")):
            if not path.is_file():
                continue
            rel = pathlib.PurePosixPath(path.relative_to(include_root).as_posix())
            if _should_skip(rel):
                continue
            known_headers.add(rel.as_posix())
            include_files.append((path, rel))

    src_files: list[tuple[pathlib.Path, pathlib.PurePosixPath]] = []
    for path in sorted(src_root.rglob("*")):
        if not path.is_file():
            continue
        rel = pathlib.PurePosixPath(path.relative_to(src_root).as_posix())
        if rel.as_posix() == "main.cpp":
            continue
        if _should_skip(rel):
            continue
        src_files.append((path, rel))

    sketch_dir.mkdir(parents=True, exist_ok=True)
    exported_rel_paths: list[str] = []

    def _write_rewritten(src_path: pathlib.Path, dest_rel: pathlib.PurePosixPath) -> None:
        raw_text = src_path.read_text(encoding="utf-8")
        if src_path == main_cpp:
            for arduino_name, implementation_name in ARDUINO_ENTRY_POINTS.items():
                raw_text, definitions = re.subn(
                    rf"^([ \t]*void[ \t]+){arduino_name}([ \t]*\([ \t]*\)\s*\{{)",
                    rf"\g<1>{implementation_name}\g<2>", raw_text, flags=re.MULTILINE,
                )
                if definitions != 1:
                    raise ValueError(f"Expected one definition of {arduino_name}() in {main_cpp}")
        rewritten, unresolved = rewrite_project_includes(
            raw_text,
            file_rel_to_sketch=dest_rel,
            known_headers=known_headers,
        )
        if unresolved:
            raise RuntimeError(f"Unresolved project includes in {src_path}: {unresolved}")
        dest_path = sketch_dir / dest_rel.as_posix()
        dest_path.parent.mkdir(parents=True, exist_ok=True)
        dest_path.write_text(rewritten, encoding="utf-8")
        exported_rel_paths.append(dest_rel.as_posix())

    # Keep Arduino's automatic preprocessing away from the C++ implementation.
    ino_name = f"{sketch_name}.ino"
    ino_lines = ["// Orange Sorter — Arduino entry points generated from code_hardware/src/main.cpp.",
                 "// src/main.cpp contains the production implementation. Boot is DISARMED.",
                 "#include <Arduino.h>", ""]
    ino_lines.extend(f"void {name}();" for name in ARDUINO_ENTRY_POINTS.values())
    ino_lines.append("")
    ino_lines.extend(f"void {name}() {{ {implementation}(); }}"
                     for name, implementation in ARDUINO_ENTRY_POINTS.items())
    (sketch_dir / ino_name).write_text("\n".join(ino_lines) + "\n", encoding="utf-8")
    exported_rel_paths.append(ino_name)
    _write_rewritten(main_cpp, pathlib.PurePosixPath("src/main.cpp"))

    # 2. Export headers and implementation modules into src/
    for src_path, rel in include_files:
        _write_rewritten(src_path, pathlib.PurePosixPath("src") / rel)
    for src_path, rel in src_files:
        _write_rewritten(src_path, pathlib.PurePosixPath("src") / rel)

    # 3. Generate LIBRARIES_REQUIRED.txt from locked platformio.ini SSOT
    libs_lines = [
        "# Orange Sorter — Required Arduino IDE Libraries (SSOT: code_hardware/platformio.ini)",
        f"# PlatformIO Platform Baseline : {meta['platform']}",
        f"# Target Board                 : DOIT ESP32 DEVKIT V1 ({meta['board']})",
        f"# Framework                    : {meta['framework']} (esp32 Arduino Core 3.x)",
        "",
        "Install exact pinned versions via Arduino IDE Library Manager:",
    ]
    for dep in meta["lib_deps"]:
        libs_lines.append(f"  - {dep}")
    libs_lines.append("")
    libs_file = sketch_dir / "LIBRARIES_REQUIRED.txt"
    libs_file.write_text("\n".join(libs_lines), encoding="utf-8")
    exported_rel_paths.append("LIBRARIES_REQUIRED.txt")

    # 4. Generate README_COMPILE.txt
    readme_lines = [
        f"Orange Sorter — Arduino IDE Build Instructions ({sketch_name}.ino)",
        "==================================================================",
        "",
        "1. Open this folder in Arduino IDE 2.x (folder name matches .ino filename).",
        f"2. Board: Tools -> Board -> esp32 -> DOIT ESP32 DEVKIT V1 ({meta['board']}).",
        "   Core baseline: espressif/arduino-esp32 3.x (PlatformIO espressif32@8.0.0).",
        "3. Install every pinned library listed in LIBRARIES_REQUIRED.txt.",
        f"4. Serial Monitor baud rate: {meta['monitor_speed']} bps.",
        "5. Use an isolated, private copy for any credentialed build.",
        "   - Copy src/config/Secrets.hpp.example to src/config/Secrets.hpp there only.",
        "   - Keep all credentials outside the submission and sealed candidate.",
        "6. Safety notice:",
        "   - Production firmware boots strictly DISARMED (servo PWM pins held INPUT).",
        "   - Interactive diagnostics (STD-DIAG-01) are intentionally excluded from this",
        "     production bundle; use PlatformIO [env:hardware_diagnostics] for bench checks.",
        "",
    ]
    readme_file = sketch_dir / "README_COMPILE.txt"
    readme_file.write_text("\n".join(readme_lines), encoding="utf-8")
    exported_rel_paths.append("README_COMPILE.txt")

    # 5. Final hard hygiene verification before writing checksum manifest
    for p in sketch_dir.rglob("*"):
        if not p.is_file():
            continue
        rel_str = p.relative_to(sketch_dir).as_posix()
        if p.name == "Secrets.hpp":
            raise RuntimeError(f"SECURITY VIOLATION: Secrets.hpp leaked into export: {rel_str}")
        if "diagnostics" in pathlib.PurePosixPath(rel_str).parts:
            raise RuntimeError(f"ISOLATION VIOLATION: diagnostics file leaked into export: {rel_str}")

    # 6. Write deterministic EXPORT_SHA256SUMS.txt
    manifest_lines = []
    for rel_str in sorted(exported_rel_paths):
        digest = _sha256_file(sketch_dir / rel_str)
        manifest_lines.append(f"{digest}  {rel_str}")
    (sketch_dir / "EXPORT_SHA256SUMS.txt").write_text("\n".join(manifest_lines) + "\n", encoding="utf-8")

    return ExportResult(sketch_dir=sketch_dir, exported_file_count=len(exported_rel_paths))


def build_arg_parser() -> argparse.ArgumentParser:
    parser = argparse.ArgumentParser(
        description="Export Orange Sorter single-source PlatformIO project as an Arduino IDE (.ino) sketch bundle."
    )
    parser.add_argument(
        "--code-hardware-dir",
        type=pathlib.Path,
        default=pathlib.Path(__file__).resolve().parents[1],
        help="Path to code_hardware/ directory.",
    )
    parser.add_argument(
        "--output-dir",
        type=pathlib.Path,
        required=True,
        help="Parent directory outside code_hardware/ where <sketch-name>/ will be created.",
    )
    parser.add_argument(
        "--sketch-name",
        default="OrangeSorter",
        help="Sketch folder and .ino file base name (default: OrangeSorter).",
    )
    parser.add_argument(
        "--overwrite",
        action="store_true",
        help="Overwrite existing target sketch directory if present.",
    )
    return parser


def main(argv: Sequence[str] | None = None) -> int:
    args = build_arg_parser().parse_args(argv)
    try:
        res = export_arduino_sketch(
            code_hardware_dir=args.code_hardware_dir,
            output_parent_dir=args.output_dir,
            sketch_name=args.sketch_name,
            overwrite=args.overwrite,
        )
        verified = verify_export_checksums(res.sketch_dir)
        print(
            f"EXPORT_OK sketch={res.sketch_dir} files={res.exported_file_count} checksums_verified={verified}",
            flush=True,
        )
        return 0
    except Exception as exc:  # noqa: BLE001
        print(f"ERROR: {exc}", file=sys.stderr, flush=True)
        return 1


if __name__ == "__main__":
    sys.exit(main())
