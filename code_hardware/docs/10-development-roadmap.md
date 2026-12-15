# 10 — Core Firmware Development Roadmap (Stages 1–18)

This roadmap guides your incremental implementation of the Orange Sorter core firmware after Phase 0.
See the [progress index](../../artifact/README.md) for the current implementation and verification status.

Under [STD-DEV-01, STD-CAL-01 and STD-DEPLOY-01](../../PROJECT_BASELINE.md#12-pengembangan-software-kalibrasi-dan-deployment), the prerequisites below still govern full acceptance. A local checkpoint may proceed before a physical prerequisite when its implementation and acceptance evidence are independent. Use the accepted local contract and isolate all synthetic inputs from production authorization. Production composition and arming stay behind timing, runtime, calibration and model gates.

---

### Stage 1 — Low-Level Color Sensor Driver (`TCS34725`)
- **Objective**: Implement basic I²C initialization and raw 16-bit RGBC reads.
- **Prerequisite**: Phase 0 complete. Use smoke 02 for the bus and smoke 03 for driver verification.
- **Target Files**: `src/hardware/ColorSensor.cpp` (implementing `include/hardware/ColorSensor.hpp`).
- **Interfaces Used**: `Pins.hpp`, `HardwareConfig.hpp`, `ColorReading.hpp`, Arduino Wire.
- **Expected Behavior**: `begin()` checks device `0x29` and ID `0x44`. `readRaw()` checks AVALID and reads four RGBC words. Clear at or above `min(saturationGuard, ADCMax, (256 - ATIME) × 1024)` triggers digital clipping.
- **Acceptance Criteria**: Reliable raw RGBC reads in Wokwi and physical sensor; fails gracefully with `valid = false` if disconnected.
- **Boundary**: No calibration math or maturity classification yet.

### Stage 2 — Low-Level Size Sensor Driver (`HC-SR04`)
- **Objective**: Implement bounded-timeout ultrasonic distance acquisition in millimeters.
- **Prerequisite**: `smoke_04_hcsr04` verified; GPIO 5 startup checked.
- **Target Files**: `src/hardware/SizeSensor.cpp` (implementing `include/hardware/SizeSensor.hpp`).
- **Interfaces Used**: `Pins.hpp`, `HardwareConfig.hpp`, `SizeReading.hpp`.
- **Expected Behavior**: `begin()` initializes `TRIG` LOW and `ECHO` INPUT; `readDistanceMm()` enforces `kHcSr04EchoTimeoutUs` and rejects readings `< 20 mm`.
- **Acceptance Criteria**: Accurate raw distance (`mm`) with zero hang when ECHO is disconnected.
- **Boundary**: No diameter formula or size categorization yet.

### Stage 3 — Display Driver (`OLED SSD1306`)

Physical display is deferred from MVP v1 and remains a PAS requirement.
- **Objective**: Implement live status and sorting summary rendering on `128×64` OLED.
- **Prerequisite**: `smoke_05_oled` verified.
- **Target Files**: `src/hardware/Display.cpp` (implementing `include/hardware/Display.hpp`).
- **Interfaces Used**: `HardwareConfig.hpp`, `SortingRecord.hpp`, `SortingCountersSnapshot`.
- **Expected Behavior**: Cleanly displays RGB, diameter (`cm`), maturity/size/grade, servo status, counters (`W1/W2/W3`), and `[ONLINE]/[OFFLINE]`.
- **Acceptance Criteria**: No display corruption, zero dynamic `String` heap fragmentation, coexists cleanly on shared I²C with `ColorSensor`.
- **Boundary**: Read-only renderer; never polls sensors or mutates counters.

### Stage 4 — Non-Blocking Servo Control (`S1 SG90` & `S2 MG996R`)
- **Objective**: Implement safe, smooth non-blocking servo actuation for both actuators.
- **Prerequisite**: `smoke_06_servo_s1` & `smoke_07_servo_s2` verified (horns detached first on physical HW!).
- **Target Files**: `src/hardware/GateActuator.cpp`, `src/hardware/SortingActuator.cpp`.
- **Interfaces Used**: `GateActuator.hpp`, `SortingActuator.hpp`, `HardwareConfig.hpp`, `SystemConfig.hpp`.
- **Expected Behavior**: Smoke starts disarmed. Explicit initialization requests the provisional closed/standby setpoint. `tick(nowMs)` advances at most one bounded step. Commands outside the mechanical or PWM envelope are rejected. Detach requests immediate removal of the PWM route.
- **Acceptance Criteria**: Test route registration and cleanup, command limits and slew locally. Verify cold boot, initial pulses and smooth physical motion at the approved bench.
- **Boundary**: No automatic sorting triggers or sensor-driven sequencing yet.
- **Technical debt** — OpenGL GPIO-independent PWM references differ from the provisional firmware mapping for S2. Retain the documented comparison and review it with Stage 5 calibration evidence. [Stage 4 report](../../artifact/004-stage-04-actuators/002-implementation-report.md)

### Wokwi Assembly Reference — After Stage 4

- **Schedule** — Doni approved completion after Stage 4 and before either first physical assembly or the start of Stage 5, whichever comes first.
- **Deliverables** — Apply [STD-WOKWI-01 through STD-WOKWI-04](../../PROJECT_BASELINE.md#9-wokwi-assembly-reference--locked), with 19/19 BOM types represented and beginner pin-by-pin wiring. Include separate positive rails with common ground, capacitor polarity, the ECHO divider, servo connectors and power routing, and a physical-to-virtual map identifying simulated and visual-only parts.
- **Verification** — Check diagram coverage and pin parity, lint the diagram and record any Wokwi runtime result separately. Keep historical fixtures labeled and retain a single production firmware target. Full-system integration testing remains Stage 17.
- **Assembly reference** — The diagram and beginner wiring guide are available. [Main diagram](../diagram.json) · [Wiring](04-wiring.md) · [Implementation evidence](../../artifact/005-wokwi-assembly-reference/001-implementation-report.md)

### Stage 5 — Sensor & Mechanical Calibration
- **Objective**: Implement white/black color reference calibration, 10× RGBC averaging (Soal Tahap 2), EC-01 angled HC-SR04 caliper-calibrated diameter equation (Soal Tahap 3), and physical S1/S2 endpoint calibration (Soal Tahap 4).
- **Prerequisite**: Stages 1–4 complete; [Wokwi Assembly Reference](#wokwi-assembly-reference--after-stage-4) complete before first assembly or Stage 5, whichever comes first; physical hardware assembled with caliper and ≥ 9 sample oranges.
- **Target Files**: `src/hardware/ColorSensor.cpp`, `src/hardware/SizeSensor.cpp`, `include/config/HardwareConfig.hpp`.
- **Interfaces Used**: `ColorSensor::readAveraged()`, `SizeSensor::readSize()`.
- **Expected Behavior**: Produces repeatable calibrated RGB values and diameter (`mm`/`cm`) verified against Vernier caliper.
- **Acceptance Criteria**: Calibration tables documented for BAB 5 (`>= 9` color, `>= 9` size); Clear channel never saturates; S1/S2 align cleanly with `W1/W2/W3`.
- **Boundary**: Keep calibration data strictly isolated from final 30-orange test set.

### Stage 6 — Measurement Acquisition Pipeline
- **Objective**: Combine calibrated color (10× avg) and size (multi-sample median) into a validated `FruitMeasurement`.
- **Prerequisite**: Stage 5 complete.
- **Target Files**: New helper or methods inside `src/application/OrangeSorter.cpp`.
- **Interfaces Used**: `FruitMeasurement.hpp`, `ColorSensor`, `SizeSensor`.
- **Expected Behavior**: Rejects partial/corrupted readings (`complete = false`) without throwing or fabricating values.
- **Acceptance Criteria**: Repeatable `FruitMeasurement` snapshots logged cleanly to Serial.
- **Boundary**: Acquisition only — no sorting decision yet.

### Stage 7 — Fruit Presence Detection & Exit Confirmation
- **Objective**: Detect orange arrival in measurement chamber with debounce and confirm exit after gate release.
- **Prerequisite**: Stage 2 & Stage 5 complete.
- **Target Files**: `src/application/OrangeSorter.cpp`.
- **Interfaces Used**: `SizeSensor`, `SystemConfig.hpp`.
- **Expected Behavior**: Debounces arrival (e.g., 3 consecutive valid distance reads below empty-bore threshold) and detects empty chamber after release to prevent double-counting.
- **Acceptance Criteria**: Zero false triggers on empty tunnel; zero double-count on a single fruit.
- **Boundary**: Presence detection only; no classification yet.

### Stage 8 — Dual Classification Integration (Mandatory Threshold Baseline + Random Forest)
- **Objective**: Implement **both** required classifiers behind `IClassifier`:
  1. `RuleBaselineClassifier` (calibrated RGB thresholds per Soal Tahap 1–2 & Modul 14).
  2. `RandomForestClassifier` wrapping the AI sub-team's exported C/C++ model (`RfModel.hpp`).
- **Prerequisite**: Stage 5 calibration data + AI sub-team contract sign-off (`docs/07-model-integration.md`) + 5–10 golden test vectors.
- **Target Files**: `include/classification/RuleBaselineClassifier.hpp`, `src/classification/RuleBaselineClassifier.cpp`, `include/classification/RandomForestClassifier.hpp`, `src/classification/RandomForestClassifier.cpp`, `include/classification/RfModel.hpp` *(from AI team)*.
- **Interfaces Used**: `IClassifier`, `ClassificationResult.hpp`.
- **Expected Behavior**: Independent maturity (`Mentah/SetengahMatang/Matang/Unknown`) and size (`Kecil/Sedang/Besar/Unknown`) classification; invalid inputs always yield `Unknown (-1)` & `TargetBin::None`.
- **Acceptance Criteria**: `pio test -e native` confirms 100% golden-vector parity against Python RF; Rule Baseline documents threshold justification & misclassification analysis.
- **Boundary**: Never train models on ESP32; never leak final 30 test oranges into training/thresholds.

### Stage 9 — Classification & Business Grade Pipeline
- **Objective**: Map `MaturityCategory` → physical bin (`W1/W2/W3/None`) and `(MaturityCategory, SizeCategory)` → `BusinessGrade` (`Matang+Kecil=Ekonomis`, `Matang+Sedang=Standar`, `Matang+Besar=Premium`, all routed to `W3`).
- **Prerequisite**: Stage 8 complete.
- **Target Files**: `src/classification/` + unit tests in `test/native/`.
- **Interfaces Used**: `ClassificationResult.hpp`, `TargetBin`, `BusinessGrade`.
- **Expected Behavior**: All 9 `(Maturity × Size)` combinations map deterministically; `Matang + Kecil` maps to `TargetBin::W3_Matang` + `BusinessGrade::Ekonomis`.
- **Acceptance Criteria**: Native host unit tests pass for all 9 valid combinations + invalid/unknown guard cases.
- **Boundary**: Pure decision mapping; no hardware actuation.

### Stage 10 — Non-Blocking Sorting State Machine
- **Objective**: Implement `OrangeSorter::begin()` & `OrangeSorter::tick(nowMs)` coordinating the full sorting sequence.
- **Prerequisite**: Stages 3, 4, 6, 7, 9 complete.
- **Target Files**: `src/application/OrangeSorter.cpp`, `src/main.cpp`.
- **Interfaces Used**: `OrangeSorter.hpp`, all hardware contracts & `IClassifier`.
- **Expected Behavior**: Strictly sequential actuation — aim `S2` first → wait settle → open `S1` → hold `1–2 s` (`1200 ms` nominal) + exit confirm → close `S1` → return `S2` standby. On `Unknown`, hold `S1` CLOSED and flag operator.
- **Acceptance Criteria**: End-to-end automated cycles run smoothly with zero blocking `delay()` loops and zero simultaneous S1+S2 moves.
- **Boundary**: Local operation only before cloud integration.
- **Conditional local progression**: 10A covers cooperative acquisition, 10B covers the isolated local sorting FSM, and 10C covers actual ESP32 runtime and physical acceptance. A verified local 10A contract enables 10B without closing the production timing gate. Preserve Stage 5B, Stage 8B, actual golden-vector parity, Wokwi runtime and Stages 17–18 as acceptance gates.

### Stage 11 — Per-Fruit Event Logging
- **Objective**: Format and emit complete per-fruit `SortingRecord` logs (Serial CSV + formatted event string).
- **Prerequisite**: Stage 10 complete.
- **Target Files**: `src/application/OrangeSorter.cpp` (or dedicated `SortingLogger` helper).
- **Interfaces Used**: `SortingRecord.hpp`, `Logger.hpp`.
- **Expected Behavior**: Logs `seq_id, timestamp, R, G, B, C, diameter_cm, size_cat, maturity_cat, business_grade, servo_s2_deg, mode` for every sorted orange (Soal Bagian A).
- **Acceptance Criteria**: Clean CSV capture usable directly for BAB 5 tables and AI dataset export.
- **Boundary**: No dynamic memory leaks.
- **Local checkpoint**: Once Stage 10B exposes a verified outcome contract, Stage 11 can verify formatting and sink behavior using isolated local outcomes. Stages 12–16 can follow the same rule at their own checkpoint. Actual WiFi/NTP/Blynk services, unplugged operation, jam recovery and academic integration require their respective runtime or empirical evidence. Review bring-up, calibration, diagnostics, recovery and checklist readiness after Stage 16.

### Stage 12 — Category Counter Management
- **Objective**: Maintain tamper-safe cumulative counters (`mentahCount`, `setengahMatangCount`, `matangCount`, `invalidCount`).
- **Prerequisite**: Stage 10 & Stage 11 complete.
- **Target Files**: `src/application/OrangeSorter.cpp`.
- **Interfaces Used**: `SortingCountersSnapshot`.
- **Expected Behavior**: Increments strictly once per confirmed fruit exit (never on bounce/timeout).
- **Acceptance Criteria**: Counts match physical bin contents 1-to-1 across 15+ consecutive fruits.
- **Boundary**: Single source of truth shared by OLED and Blynk.

### Stage 13 — Non-Blocking WiFi & NTP Time Synchronization
- **Objective**: Implement WiFi station connection, non-blocking reconnect backoff, and NTP WIB (`UTC+7`) sync.
- **Prerequisite**: Stage 12 complete; local gitignored `include/config/Secrets.hpp` configured.
- **Target Files**: `src/cloud/CloudClient.cpp`.
- **Interfaces Used**: `CloudClient.hpp`, `BlynkConfig.hpp`, `Secrets.hpp`.
- **Expected Behavior**: Connects in background without stalling boot or sorting; populates ISO-8601 WIB timestamps once synced, falls back to `uptimeMs` if unsynced.
- **Acceptance Criteria**: Connects to `"Wokwi-GUEST"` in Wokwi and 2.4 GHz hotspot on hardware; boots normally even with router OFF.
- **Boundary**: No Blynk publish yet.

### Stage 14 — Blynk Cloud Telemetry & Remote Auto Mode (`V0–V14`)
- **Objective**: Implement publish-per-cycle to `V0–V14` and `BLYNK_WRITE(V4)` Auto Mode handler.
- **Prerequisite**: Stage 13 complete; Blynk.Console template & Mobile/Web dashboards created per `docs/08-blynk.md`.
- **Target Files**: `src/cloud/CloudClient.cpp`.
- **Interfaces Used**: `BlynkPins` (`V0–V14`), `SortingRecord.hpp`, `SortingCountersSnapshot`.
- **Expected Behavior**: Publishes all telemetry once per completed cycle; toggling `V4` pauses/resumes automatic sorting safely.
- **Acceptance Criteria**: 100% numeric parity across OLED, Blynk Mobile App, and Blynk Web Console on 15 consecutive fruits.
- **Boundary**: Never spam Blynk inside `loop()`; never commit `Secrets.hpp`.

### Stage 15 — Offline Operation & Local Queue Buffering
- **Objective**: Guarantee full local sorting while offline and flush buffered event records upon reconnection.
- **Prerequisite**: Stage 14 complete.
- **Target Files**: `src/cloud/CloudClient.cpp`, `src/application/OrangeSorter.cpp`.
- **Interfaces Used**: `CloudClient::enqueueOfflineRecord()`, `SystemConfig::kOfflineLogBufferCapacity`.
- **Expected Behavior**: Disconnecting WiFi mid-run flips OLED to `[OFFLINE]`, keeps sorting/counting/logging locally at 100% accuracy, buffers up to 64 records, and flushes on reconnect.
- **Acceptance Criteria**: Passes `AT-05` mid-run router shutoff test with zero stall or lost counts.
- **Boundary**: Fixed-size static ring buffer (zero heap allocation).

### Stage 16 — Failure & Jam Handling
- **Objective**: Detect sensor disconnects, I²C errors, fruit tunnel jams (blocked > timeout), and enter safe `SystemState::Fault`.
- **Prerequisite**: Stages 10–15 complete.
- **Target Files**: `include/application/FaultSupervisor.hpp`, `src/application/FaultSupervisor.cpp`, `test/native/test_fault_handling/`.
- **Interfaces Used**: `OrangeSorter`, `SortingOutcomePipeline`, `CloudClient`, `OfflineRecordQueue`, `Display`, `FaultSupervisor` (preserves single FSM, single actuator owner, single `takeOutcome()` consumer, and state-specific containment without universal unconditional detach or automatic clear cycling).
- **Expected Behavior**: Classifies 21 failure modes across 5 priority classes, detects bounded locked-BOM suspected jams, enforces 15-state safe actuator containment, gates recovery behind 10 preconditions (blocking remote `V4=1` bypass), projects Option A-safe OLED/Blynk diagnostics, and detects `displayView()` ordering violations.
- **Acceptance Criteria**: Local Stage 16 implementation accepted and archived (`artifact/017-stage-16-failure-jam/final/README.md`, 319/319 native & ASan/UBSan, 54/54 mutations, 10/10 ESP32 builds). Empirical fault/jam calibration (`E16-01`–`E16-06`) remains pending physical bench.
- **Boundary**: No silent failure suppression; no second safety FSM or competing actuator controller.

### Mandatory Pre-Integration Deliverable — Interactive Hardware Diagnostics & Commissioning Mode (`STD-DIAG-01`)
- **Schedule**: Mandatory deliverable after Stage 16 and **before** Full Software Integration & Deployment Readiness is declared complete. See [PROJECT_BASELINE.md §13](../../PROJECT_BASELINE.md#13-interactive-hardware-diagnostics--commissioning-mode-std-diag-01--locked).
- **Objective**: Provide one dedicated, interactive Serial commissioning firmware (`[env:hardware_diagnostics]`) so team members can test every hardware component and subsystem sequentially without editing source code or flashing separate per-component sketches when hardware arrives.
- **Reconciliation with `smoke_01`–`08`**: Reuses existing production drivers (`ColorSensor`, `SizeSensor`, `Display`, `GateActuator`, `SortingActuator`), `Pins.hpp`, `STD-CAL-01` contracts, `OrangeSorter`, `FaultSupervisor`, and future WiFi/NTP/Blynk adapters with zero driver duplication and **zero raw PWM bypass**. Existing `smoke_01`–`08` remain preserved as isolated minimal/legacy fixtures (with `smoke_06`/`smoke_07` `CAL ARM 0` reserved strictly for unloaded horn-detached endpoint calibration).
- **Menu & Safety Contract**: Numbered menu `00`–`16` plus boot/self-check (`17`) and safe fault diagnostics (`18`); zero automatic actuator motion at startup; explicit operator pre-motion confirmation (`clear chamber/path` + `verified PSU/wiring`); S1/S2 interlock & ramp enforcement; state-specific containment on `00` Abort; `Y/N/S` operator confirmation for servo/OLED; 7 explicit statuses (`NOT_RUN`, `RUNNING`, `PASS`, `FAIL`, `SKIPPED`, `BLOCKED`, `ABORTED`), 4 verification domains, 9-field machine-readable Serial CSV output, zero contamination of production counters/logs/Blynk, and strict exclusion from `[env:esp32doit-devkit-v1]` production ELF.
- **Verification**: Local TDD, independent oracle, targeted mutation tests, full native & ASan/UBSan (`>= 319` baseline), ESP32 target compile check, and independent code review now; actual operator-confirmed hardware commissioning runs when hardware arrives. Does **not** replace physical acceptance or academic tests (`AT-04`–`AT-06`).
- **Status (`2026-12-14`)**: **`LOCAL ACCEPTED AND ARCHIVED`** as part of Package `018` revision `18r3` (`test_hardware_diagnostics` 7/7 PASS, `DIAGNOSTIC_EXCLUSION_FROM_PRODUCTION_ELF_OK 0/7`, `HARDWARE_DIAGNOSTICS_ELF_VERIFIED_OK`, Independent Review Pass 3: 0 Critical / 0 Important). See [Final Snapshot](../../artifact/018-hardware-diagnostics-and-integration-prep/final/README.md) · [START-HERE.md](../../artifact/018-hardware-diagnostics-and-integration-prep/final/START-HERE.md).

### Full Software Integration & Deployment Readiness (Post-Stage 16 → Pre-Stage 17)
- **Objective**: Close integration gaps `G01`–`G17` (`artifact/018-hardware-diagnostics-and-integration-prep/001-diagnostics-and-integration-plan.md`), including isolated `[env:timing_14_blynk]` latency measurement, ESP32 WiFi/NTP & Blynk transport adapters, armed OLED refresh decision (`Alt-O1`–`O3`), Blynk blocking mitigation decision (`Alt-B1`–`B3`), full application composition (`src/main.cpp`, boot `DISARMED`), combined RAM/stack budget audit, and `STD-DIAG-01` completion.
- **Gate & Status (`2026-12-14`)**: **`LOCAL ACCEPTED AND ARCHIVED`** (software scope frozen on revision `18r3`: `Alt-B3 + Alt-B2` single static Core-0 TLS-only worker, `Alt-O1` 1-Wire-tx/slot incremental OLED, `[env:timing_14_blynk]`, `[env:hardware_diagnostics]`, complete boot-`DISARMED` production composition, `353/353` native & ASan/UBSan, `45/45` mutations, `12/12` ESP32 builds, `BOUNDED_TLS_SOCKET_TIMEOUT_RELOC_OK 2/2`, `11/11` prod ELF, `0/7` diag leak, `28/28` `.ino` per-unit + local Xtensa full-link PASS, Independent Review Pass 3: `0` Critical / `0` Important). Overall project remains **`PARTIAL / PENDING PHYSICAL VALIDATION`**: Production timing gate (`10C`) remains **`OPEN`**, production firmware remains **`DISARMED`**, Wokwi runtime `NOT RUN`, and `Stage 5B` physical calibration + `Stage 8B` RF model handover + `Stage 17–18` remain mandatory before physical arming or academic acceptance. [Final Snapshot](../../artifact/018-hardware-diagnostics-and-integration-prep/final/README.md) · [START-HERE.md](../../artifact/018-hardware-diagnostics-and-integration-prep/final/START-HERE.md) · [Acceptance Record](../../artifact/018-hardware-diagnostics-and-integration-prep/005-final-acceptance.md).

### Stage 17 — Full System Integration Testing (Wokwi + Bench)
- **Objective**: Verify end-to-end 15-fruit consecutive run, OLED↔Blynk consistency, offline failover, and both classifiers.
- **Prerequisite**: Stages 1–16 complete.
- **Assembly reference** — Use the [approved pre-Stage 5 assembly reference](#wokwi-assembly-reference--after-stage-4) as the baseline for the full system.
- **Target Files**: Main Wokwi diagram and config, wiring and Wokwi documentation, `test/`, and report evidence captures.
- **Expected Behavior**: Reproducible 15-fruit integration run with synchronized OLED + Blynk Mobile + Blynk Web screenshots.
- **Acceptance Criteria**: Assembly diagram passes lint and firmware runtime is verified where available, with each result recorded separately. Keep `AT-04` and `AT-05` as academic system tests.
- **Boundary**: Document Wokwi results separately from physical hardware results.

### Stage 18 — Physical Hardware Acceptance & Final Academic Evaluation
- **Objective**: Execute the official 30-orange independent physical test (`AT-06`), compile the honest 3×3 confusion matrix, analyze ≥ 3 error sources, and package the `.ino` submission bundle.
- **Prerequisite**: Stage 17 complete; 30 brand-new unseen oranges (10 per class).
- **Target Files**: Final BAB 4–5 report artifacts + exported Arduino IDE submission package (`docs/01-getting-started.md`).
- **Expected Behavior**: Full live hardware demo ready for class/Zoom presentation.
- **Acceptance Criteria**: Honest 3×3 confusion matrix completed, ≥ 3 error sources analyzed with mitigations, code & report packaged cleanly per Soal Bagian E.
- **Boundary**: Zero fabricated data, zero training/test leakage.
