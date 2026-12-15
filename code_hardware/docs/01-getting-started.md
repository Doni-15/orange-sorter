# 01 — Getting Started & Build Guide

## 1. Prerequisites (Arch Linux)

- **Python 3** & **PlatformIO Core** (`pio >= 6.2`)
- **Git**
- **VS Code** with recommended extensions (`platformio.platformio-ide`, `wokwi.wokwi-vscode`)
- Optional for serial flashing on physical hardware: ensure your Linux user belongs to the `uucp` group (`sudo usermod -aG uucp "$USER"`, then re-login) so `/dev/ttyUSB0` or `/dev/ttyACM0` is accessible.

### Installing PlatformIO Core on Arch Linux

Option A — Official PlatformIO installer script (isolated virtual environment at `~/.platformio/penv`, recommended):
```bash
python3 -c "$(curl -fsSL https://raw.githubusercontent.com/platformio/platformio-core/master/scripts/get-platformio.py)"
export PATH="$HOME/.platformio/penv/bin:$PATH"
pio --version
```

Option B — Arch / `pipx`:
```bash
sudo pacman -S --needed python-pipx
pipx install platformio
```

## 2. PlatformIO Environments

All firmware code is shared between Wokwi simulation and physical ESP32 hardware (`esp32doit-devkit-v1`) — never duplicate firmware trees.

| Environment | Purpose | Compiled Sources |
|---|---|---|
| `esp32doit-devkit-v1` *(default)* | Integrated production firmware — strictly `DISARMED` at boot (`timing=OPEN`, `cal=Provisional`, `RF=ModelNotReady`) | `src/` excluding `diagnostics/` (`test/hardware/` & `archive/` excluded) |
| `hardware_diagnostics` | Interactive Serial commissioning & hardware diagnostics (`STD-DIAG-01`, Menu `00–18`, `12S`) | `src/` minus `main.cpp` + `test/hardware/hardware_diagnostics.cpp` |
| `timing_10a` | Isolated Option A sensor acquisition timing fixture | `ColorSensor`, `SizeSensor`, `calibration/`, `CooperativeAcquisition`, `UltrasonicSampler` + `timing_10a.cpp` |
| `timing_14_blynk` | Isolated WiFi / NTP / TLS Blynk vendor-call timing fixture | `test/hardware/timing_14_blynk.cpp` |
| `timing_integrated` | Isolated full-composition integrated timing & HWM fixture (`ProductionApplication` + Core-0 worker + Alt-O1 OLED + sensor bus, strictly `DISARMED`) | `src/` minus `main.cpp` & `diagnostics/` + `test/hardware/timing_integrated.cpp` |
| `smoke_01_esp32` | Smoke Test 1 — ESP32 startup & Serial | `test/hardware/smoke_01_esp32.cpp` |
| `smoke_02_i2c_scan` | Smoke Test 2 — Shared I²C bus scan (`0x29`, `0x3C`) | `test/hardware/smoke_02_i2c_scan.cpp` |
| `smoke_03_tcs34725` | Smoke Test 3 — TCS34725 raw RGBC & register check | `test/hardware/smoke_03_tcs34725.cpp` |
| `smoke_04_hcsr04` | Smoke Test 4 — HC-SR04 raw trigger/echo distance | `test/hardware/smoke_04_hcsr04.cpp` |
| `smoke_05_oled` | Smoke Test 5 — OLED SSD1306 static display check | `test/hardware/smoke_05_oled.cpp` |
| `smoke_06_servo_s1` | Smoke Test 6 — Servo S1 manual PWM (disarmed at boot) | `test/hardware/smoke_06_servo_s1.cpp` |
| `smoke_07_servo_s2` | Smoke Test 7 — Servo S2 manual PWM (disarmed at boot) | `test/hardware/smoke_07_servo_s2.cpp` |
| `smoke_08_integrated` | Smoke Test 8 — Pin/bus coexistence check | `test/hardware/smoke_08_integrated.cpp` |
| `native` | Host C++17 Unity regression suites (23 suites across models, drivers, FSM, cloud, OLED, diagnostics) | `test/native/*` |

## 3. Standard Commands

Run all commands inside `code_hardware/`:

```bash
# Build default production environment
pio run

# Build a specific environment explicitly
pio run -e esp32doit-devkit-v1
pio run -e smoke_02_i2c_scan

# Clean build artifacts
pio run -t clean -e esp32doit-devkit-v1

# Build production + all 8 smoke tests + native checks in one command
bash scripts/verify_all_builds.sh

# Run host native contract tests
pio test -e native

# Open Serial Monitor (115200 baud with ESP32 backtrace decoder)
pio device monitor -b 115200

# Upload firmware to physical ESP32 (ONLY after explicit user/team authorization & wiring check!)
pio run -t upload -e esp32doit-devkit-v1 --upload-port /dev/ttyUSB0
```

> [!CAUTION]
> Never upload firmware to a connected physical ESP32 without explicit permission and without first verifying wiring (approved [ECHO divider and separate Rail B feed](04-wiring.md), Star GND, and detached servo horns during initial actuator bring-up).

## 4. Academic Submission Compatibility (`.ino` Format Requirement)

The official assignment (*Bagian E — Ketentuan Pengumpulan*) specifies submitting `Kode Program (.ino)` inside `PAS_PenyortirJeruk_NamaKelompok_NIM`.

### Single Source of Truth Packaging Policy
- **Do NOT maintain two separate firmware implementations** (one for PlatformIO and one for Arduino IDE).
- Perform all development, testing, and version control cleanly inside this PlatformIO project (`code_hardware/`).
- When preparing the final UAS submission zip after Phase 18 is complete, export an Arduino IDE-compatible sketch folder directly from the same source tree:

```text
OrangeSorter/                         # Folder name MUST match .ino filename for Arduino IDE
├── OrangeSorter.ino                  # Thin wrapper containing setup() & loop() (copied from src/main.cpp)
├── src/                              # Copied verbatim from include/ & src/ sub-modules
│   ├── config/
│   ├── models/
│   ├── hardware/
│   ├── classification/
│   ├── cloud/
│   ├── application/
│   └── utils/
└── LIBRARIES_REQUIRED.txt            # Exact pinned library names & versions from platformio.ini
```

Notes for Arduino IDE export:
1. Arduino IDE automatically compiles `.cpp` files located recursively inside the sketch's `src/` subdirectory while keeping `#include "src/..."` or relative header paths resolvable.
2. Never include `include/config/Secrets.hpp` with real credentials in the submitted archive — ship `Secrets.hpp.example` instead.
3. Include a short `README_COMPILE.txt` listing the Board (`DOIT ESP32 DEVKIT V1`), core version (`esp32` Arduino 3.x), and exact Library Manager versions.

### Open Administrative Question
- **Pending Lecturer Confirmation**: Confirm with **Prof. Poltak Sihombing, Ph.D** whether submitting the full PlatformIO project folder alongside a generated Arduino IDE-compatible `OrangeSorter.ino` sketch bundle is accepted as-is for grading.
