# Orange Sorter — ESP32 Firmware

> [!CAUTION]
> Putusan QA saat ini NO-GO untuk commissioning fisik. Firmware 018 dan instruksi kelistrikan/fault-injection yang berkonflik dalam arsip 018 tidak layak digunakan untuk commissioning. Produksi tetap DISARMED. [Status remediasi](../artifact/020-independent-qa-remediation/000-checkpoint.md)

Firmware project foundation and Wokwi hardware simulation setup for the **Cloud-Based Orange Sorter** final semester project (**S1 Ilmu Komputer, FASILKOMTI USU — Cloud Computing**).

> **Status Integrasi Aktual (`020` QA Remediation Candidate):** Komposisi penuh Stage 1–16 (driver sensor/aktuator/OLED Alt-O1, kalibrasi, klasifikasi, FSM, pipeline/counter, supervisor, Core-0 TLS network worker, offline queue) sudah terintegrasi dalam `[env:esp32doit-devkit-v1]` dan tetap **boot strictly `DISARMED`** dengan physical timing gate **`OPEN`**, profil **`Provisional`**, dan **`RandomForestClassifier = ModelNotReady`**. Catatan Phase 0 historis tersimpan pada arsip `artifact/`. Lihat [indeks progres](../artifact/README.md) dan [PROJECT_BASELINE.md](../PROJECT_BASELINE.md).

## Technology Stack

- **MCU**: ESP32 DOIT DevKit V1 (30-pin)
- **Framework**: Arduino Framework (`espressif32@8.0.0`)
- **Language & Build**: C++17 / PlatformIO Core
- **Hardware Simulation**: Wokwi (`wokwi.toml` + `diagram.json` + custom WASM chip `TCS34725`)
- **Sensors & Peripherals**: TCS34725 (I²C `0x29`), HC-SR04 (`GPIO 5/18` via the approved divider), Servo S1 SG90 (`GPIO 23`), Servo S2 MG996R (`GPIO 19`). See [PROJECT_BASELINE.md](../PROJECT_BASELINE.md) for approved procurement and power. The local OLED/LCD is deferred from MVP v1 and remains a PAS requirement.
- **Cloud Telemetry Contract**: Blynk Cloud (`V0–V14` unified mapping, TLS-only via Core-0 worker; inactive without local `Secrets.hpp`)
- **Development OS**: Arch Linux + VS Code

## Quick Start

```bash
# 1. Clean build production firmware (same binary for Wokwi & physical ESP32)
pio run -t clean -e esp32doit-devkit-v1
pio run -e esp32doit-devkit-v1

# 2. Build all 8 isolated smoke tests + run native contract checks
bash scripts/verify_all_builds.sh

# 3. Open serial monitor (after explicit approval to flash physical board)
pio device monitor -b 115200
```

## Wokwi Simulation (Quick Guide)

1. Open `code_hardware/` in VS Code with **PlatformIO IDE** and **Wokwi for VS Code**.
2. Build `esp32doit-devkit-v1` for the main MVP assembly diagram.
3. Start the Wokwi simulator (`F1` → `Wokwi: Start Simulator`).
4. Follow the physical wiring guide for assembly. Use separate smoke fixture folders for historical I²C or academic OLED checks. [Wiring guide](docs/04-wiring.md) · [Wokwi documentation](docs/05-wokwi.md)

## Directory Overview

```text
code_hardware/
├── platformio.ini                # Production + 8 smoke + 3 timing + diagnostics + native envs
├── wokwi.toml                    # Wokwi firmware & custom chip wiring (relative paths)
├── diagram.json                  # MVP Wokwi assembly reference
├── include/
│   ├── config/                   # Pins, HardwareConfig, SystemConfig, BlynkConfig, Secrets template
│   ├── models/                   # ColorReading, SizeReading, FruitMeasurement, ClassificationResult, SortingRecord
│   ├── hardware/                 # Color, Size, Display (Alt-O1), Gate/Sorting actuators & ESP32 echo port
│   ├── calibration/              # Color reference normalization & EC-01 angled-sphere diameter math
│   ├── classification/           # Pluggable IClassifier (RuleBaseline & fail-closed RF stub) + SortingDecision
│   ├── cloud/                    # NetworkTimeService, CloudClient, OfflineRecordQueue, SPSC bridge & Core-0 worker
│   ├── application/              # OrangeSorter FSM, Acquisition, Presence, Pipeline, FaultSupervisor, ProductionApplication
│   ├── diagnostics/              # STD-DIAG-01 interactive CLI & TimingHistogram (excluded from production ELF)
│   └── utils/                    # Zero-heap structured Logger foundation
├── src/                          # Integrated DISARMED production firmware & module implementations
├── simulation/wokwi/chips/        # Custom TCS34725 chip (.c, .json, .wasm, wokwi-api.h)
├── simulation/wokwi/fixtures/     # Historical I²C and academic OLED fixtures
├── test/
│   ├── hardware/                 # 8 smoke tests, 3 timing fixtures & interactive hardware_diagnostics (excluded from prod)
│   └── native/                   # 23 host C++ Unity regression suites (models, drivers, FSM, cloud, OLED, diagnostics)
├── scripts/                      # Verification & WASM chip rebuild helper scripts
├── archive/                      # Preserved initial Wokwi prototype + SHA-256 checksums
└── docs/                         # Modular engineering & academic documentation
```

## Documentation Index

| Document | Purpose |
|---|---|
| [01 — Getting Started](docs/01-getting-started.md) | PlatformIO setup on Arch Linux, build/test commands, `.ino` submission packaging guide |
| [02 — Architecture](docs/02-architecture.md) | Modular architecture diagram, separation of concerns, BAB 4 report mapping |
| [03 — Hardware Baseline](docs/03-hardware.md) | Approved BOM reference, `REV D-S v1.2 (EC-01)` geometry, power protection and dependencies |
| [04 — Wiring & Power](docs/04-wiring.md) | Physical assembly master reference: GPIO table, I²C bus, ECHO divider tolerance math, dual-rail power & Star GND |
| [05 — Wokwi Simulation](docs/05-wokwi.md) | `diagram.json`, `wokwi.toml`, TCS34725 custom chip register reference, simulation vs physical boundaries |
| [06 — Firmware Contracts](docs/06-firmware-contracts.md) | Data models, hardware/cloud interfaces, Size × Maturity business rule (`Matang–Ekonomis`) |
| [07 — Model Integration](docs/07-model-integration.md) | Dual classification path (Threshold Baseline + Random Forest), provisional RF contract, AI team checklist |
| [08 — Blynk Cloud](docs/08-blynk.md) | Unified `V0–V14` contract, dashboard wireframes (HP & Laptop), Free plan limits, offline mode, Change Register |
| [09 — Testing & Calibration](docs/09-testing.md) | 8 smoke tests, servo horn safety, official academic testing protocol (9/9/15/30 fruits, 3×3 matrix, anti-leakage) |
| [10 — Development Roadmap](docs/10-development-roadmap.md) | 18-stage step-by-step guide to implement the core firmware yourself |
| [11 — Requirements Traceability](docs/11-requirements-traceability.md) | Traceability Matrix (Soal Resmi + Modul 14 & 15) + Cross-Document Change Register |
