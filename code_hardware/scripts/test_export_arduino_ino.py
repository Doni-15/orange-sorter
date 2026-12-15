#!/usr/bin/env python3
"""Regression and contract unit tests for export_arduino_ino.py.

Run with:
  python3 -u -B -m unittest -v code_hardware/scripts/test_export_arduino_ino.py
  python3 -O -u -B -m unittest -v code_hardware/scripts/test_export_arduino_ino.py
"""

from __future__ import annotations

import pathlib
import sys
import tempfile
import unittest

SCRIPT_DIR = pathlib.Path(__file__).resolve().parent
REPO_ROOT = SCRIPT_DIR.parents[1]
if str(SCRIPT_DIR) not in sys.path:
    sys.path.insert(0, str(SCRIPT_DIR))

import export_arduino_ino as exporter  # noqa: E402


class ExportArduinoInoTests(unittest.TestCase):
    def test_parse_platformio_metadata_extracts_locked_deps(self) -> None:
        pio_ini = REPO_ROOT / "code_hardware" / "platformio.ini"
        meta = exporter.parse_platformio_metadata(pio_ini)
        self.assertEqual(meta["platform"], "espressif32@8.0.0")
        self.assertEqual(meta["board"], "esp32doit-devkit-v1")
        self.assertEqual(meta["monitor_speed"], "115200")
        self.assertEqual(len(meta["lib_deps"]), 6)
        self.assertIn("adafruit/Adafruit TCS34725@1.4.4", meta["lib_deps"])
        self.assertIn("madhephaestus/ESP32Servo@6.0.0", meta["lib_deps"])
        self.assertIn("blynkkk/Blynk@1.4.0", meta["lib_deps"])

    def test_rewrite_includes_computes_exact_relative_paths_for_arduino_ide(self) -> None:
        known = {
            "config/Pins.hpp",
            "config/Secrets.hpp.example",
            "models/SortingRecord.hpp",
            "application/OrangeSorter.hpp",
        }
        ino_src = (
            '#include <Arduino.h>\n'
            '#if __has_include("config/Secrets.hpp")\n'
            '#include "config/Secrets.hpp"\n'
            '#else\n'
            '#include "config/Secrets.hpp.example"\n'
            '#endif\n'
            '#include "application/OrangeSorter.hpp"\n'
        )
        rewritten_ino, unresolved = exporter.rewrite_project_includes(
            ino_src,
            file_rel_to_sketch=pathlib.PurePosixPath("OrangeSorter.ino"),
            known_headers=known,
        )
        self.assertEqual(unresolved, [])
        self.assertIn('#include <Arduino.h>', rewritten_ino)
        self.assertIn('#if __has_include("src/config/Secrets.hpp")', rewritten_ino)
        self.assertIn('#include "src/config/Secrets.hpp"', rewritten_ino)
        self.assertIn('#include "src/config/Secrets.hpp.example"', rewritten_ino)
        self.assertIn('#include "src/application/OrangeSorter.hpp"', rewritten_ino)

        cpp_src = (
            '#include "application/OrangeSorter.hpp"\n'
            '#include "config/Pins.hpp"\n'
            '#include "models/SortingRecord.hpp"\n'
        )
        rewritten_cpp, unresolved_cpp = exporter.rewrite_project_includes(
            cpp_src,
            file_rel_to_sketch=pathlib.PurePosixPath("src/application/OrangeSorter.cpp"),
            known_headers=known,
        )
        self.assertEqual(unresolved_cpp, [])
        self.assertIn('#include "OrangeSorter.hpp"', rewritten_cpp)
        self.assertIn('#include "../config/Pins.hpp"', rewritten_cpp)
        self.assertIn('#include "../models/SortingRecord.hpp"', rewritten_cpp)

    def test_rewrite_includes_reports_unresolved_project_header(self) -> None:
        known = {"config/Pins.hpp"}
        bad_src = '#include "config/DoesNotExist.hpp"\n#include "diagnostics/TimingHistogram.hpp"\n'
        _, unresolved = exporter.rewrite_project_includes(
            bad_src,
            file_rel_to_sketch=pathlib.PurePosixPath("src/application/Foo.cpp"),
            known_headers=known,
        )
        self.assertEqual(
            unresolved,
            ["config/DoesNotExist.hpp", "diagnostics/TimingHistogram.hpp"],
        )

    def test_export_real_repo_produces_complete_clean_arduino_bundle(self) -> None:
        with tempfile.TemporaryDirectory(prefix="orange_ino_test_") as td:
            out_parent = pathlib.Path(td)
            result = exporter.export_arduino_sketch(
                code_hardware_dir=REPO_ROOT / "code_hardware",
                output_parent_dir=out_parent,
                sketch_name="OrangeSorter",
            )
            sketch_dir = out_parent / "OrangeSorter"
            self.assertEqual(result.sketch_dir, sketch_dir)
            self.assertTrue((sketch_dir / "OrangeSorter.ino").is_file())
            self.assertTrue((sketch_dir / "LIBRARIES_REQUIRED.txt").is_file())
            self.assertTrue((sketch_dir / "README_COMPILE.txt").is_file())
            self.assertTrue((sketch_dir / "EXPORT_SHA256SUMS.txt").is_file())
            self.assertTrue((sketch_dir / "src/config/Secrets.hpp.example").is_file())

            # Diagnostics (STD-DIAG-01) and Secrets.hpp must NEVER appear in production .ino bundle.
            all_rel = {p.relative_to(sketch_dir).as_posix() for p in sketch_dir.rglob("*") if p.is_file()}
            self.assertFalse(any("diagnostics" in rel for rel in all_rel))
            self.assertFalse(any(rel.endswith("/Secrets.hpp") or rel == "Secrets.hpp" for rel in all_rel))
            self.assertIn("src/main.cpp", all_rel)
            self.assertIn("src/application/OrangeSorter.cpp", all_rel)
            self.assertIn("src/application/ProductionApplication.cpp", all_rel)
            self.assertIn("src/cloud/Esp32NetworkWorker.cpp", all_rel)
            self.assertIn("src/hardware/Display.cpp", all_rel)

            # Arduino's automatic prototype pass should see only the sketch entry points.
            ino_text = (sketch_dir / "OrangeSorter.ino").read_text(encoding="utf-8")
            self.assertIn("void setup() { orangeSorterSetup(); }", ino_text)
            self.assertIn("void loop() { orangeSorterLoop(); }", ino_text)
            self.assertNotIn("__has_include", ino_text)
            self.assertNotIn("namespace {", ino_text)
            cpp_text = (sketch_dir / "src/main.cpp").read_text(encoding="utf-8")
            self.assertIn("void orangeSorterSetup() {", cpp_text)
            self.assertIn("void orangeSorterLoop() {", cpp_text)
            self.assertIn('#include "application/ProductionApplication.hpp"', cpp_text)
            self.assertIn('#if __has_include("config/Secrets.hpp")', cpp_text)

            # Verify LIBRARIES_REQUIRED.txt lists all 6 locked libraries.
            libs_text = (sketch_dir / "LIBRARIES_REQUIRED.txt").read_text(encoding="utf-8")
            self.assertIn("blynkkk/Blynk@1.4.0", libs_text)
            self.assertIn("madhephaestus/ESP32Servo@6.0.0", libs_text)
            self.assertIn("adafruit/Adafruit TCS34725@1.4.4", libs_text)

            # Verify checksum manifest verifies cleanly.
            verified_count = exporter.verify_export_checksums(sketch_dir)
            self.assertEqual(verified_count, result.exported_file_count)
            self.assertGreater(verified_count, 50)

    def test_export_strictly_excludes_real_secrets_even_if_present_in_staging_source(self) -> None:
        with tempfile.TemporaryDirectory(prefix="orange_ino_secret_") as td:
            root = pathlib.Path(td)
            fake_hw = root / "code_hardware"
            (fake_hw / "include" / "config").mkdir(parents=True)
            (fake_hw / "include" / "diagnostics").mkdir(parents=True)
            (fake_hw / "src" / "diagnostics").mkdir(parents=True)

            (fake_hw / "platformio.ini").write_text(
                "[common_esp32]\nplatform = espressif32@8.0.0\nboard = esp32doit-devkit-v1\n"
                "monitor_speed = 115200\nlib_deps =\n    blynkkk/Blynk@1.4.0\n",
                encoding="utf-8",
            )
            (fake_hw / "include/config/Secrets.hpp.example").write_text(
                '#define BLYNK_AUTH_TOKEN "REPLACE_WITH_BLYNK_AUTH_TOKEN"\n', encoding="utf-8"
            )
            (fake_hw / "include/config/Secrets.hpp").write_text(
                '#define BLYNK_AUTH_TOKEN "SUPER_SECRET_LIVE_TOKEN_12345"\n', encoding="utf-8"
            )
            (fake_hw / "include/diagnostics/HardwareDiagnostics.hpp").write_text(
                "// should never be exported\n", encoding="utf-8"
            )
            (fake_hw / "src/diagnostics/HardwareDiagnostics.cpp").write_text(
                "// should never be exported\n", encoding="utf-8"
            )
            (fake_hw / "src/main.cpp").write_text(
                '#if __has_include("config/Secrets.hpp")\n'
                '#include "config/Secrets.hpp"\n'
                '#else\n'
                '#include "config/Secrets.hpp.example"\n'
                '#endif\n'
                'void setup() {}\nvoid loop() {}\n',
                encoding="utf-8",
            )

            out_parent = root / "out"
            result = exporter.export_arduino_sketch(
                code_hardware_dir=fake_hw,
                output_parent_dir=out_parent,
                sketch_name="OrangeSorter",
            )
            self.assertFalse((result.sketch_dir / "src/config/Secrets.hpp").exists())
            self.assertTrue((result.sketch_dir / "src/config/Secrets.hpp.example").is_file())
            self.assertFalse((result.sketch_dir / "src/diagnostics").exists())
            for p in result.sketch_dir.rglob("*"):
                if p.is_file():
                    self.assertNotIn("SUPER_SECRET_LIVE_TOKEN_12345", p.read_text(encoding="utf-8"))

    def test_export_refuses_writing_inside_code_hardware_tree(self) -> None:
        with self.assertRaises(ValueError):
            exporter.export_arduino_sketch(
                code_hardware_dir=REPO_ROOT / "code_hardware",
                output_parent_dir=REPO_ROOT / "code_hardware" / "src",
                sketch_name="OrangeSorter",
            )

    def test_export_rejects_invalid_sketch_name(self) -> None:
        with tempfile.TemporaryDirectory(prefix="orange_ino_badname_") as td:
            with self.assertRaises(ValueError):
                exporter.export_arduino_sketch(
                    code_hardware_dir=REPO_ROOT / "code_hardware",
                    output_parent_dir=pathlib.Path(td),
                    sketch_name="../escape",
                )


if __name__ == "__main__":
    unittest.main()
