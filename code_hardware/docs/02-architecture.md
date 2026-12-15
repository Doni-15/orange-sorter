# 02 — Firmware Architecture

## 1. Design Philosophy

The firmware follows a pragmatic modular embedded C++ architecture suited for an ESP32 student engineering project:
- **Single Source of Truth**: One codebase for both Wokwi and physical hardware; one GPIO table (`Pins.hpp`); one unified Blynk contract (`BlynkConfig.hpp`).
- **Separation of Concerns**: Sensors only measure; classifiers only classify; actuators only move within safe limits; display & cloud only render/publish from the same `SortingRecord` snapshot.
- **Non-Blocking Foundation**: Production sorting workflows (Phase 10+) must use monotonic `millis()` ticks (`tick(nowMs)`) — never long `delay()` state machines that freeze OLED, WiFi/Blynk, or jam detection.
- **No Overengineering**: Concrete lightweight hardware drivers + one pluggable `IClassifier` interface (justified because the project requires both a calibrated Threshold Baseline and an AI Random Forest classifier).

## 2. System Module Diagram

```mermaid
flowchart LR
    subgraph SENSORS["Input Sensors (include/hardware)"]
        CS["ColorSensor (TCS34725 I2C 0x29)"]
        SS["SizeSensor (HC-SR04 GPIO 5/18)"]
    end

    subgraph CORE["Application Coordinator (include/application)"]
        APP["OrangeSorter (Non-Blocking FSM)"]
        CLS["IClassifier (Threshold Baseline / Random Forest)"]
    end

    subgraph ACTUATORS["Actuators (include/hardware)"]
        S1["GateActuator (S1 SG90 GPIO 23)"]
        S2["SortingActuator (S2 MG996R GPIO 19)"]
    end

    subgraph OUTPUTS["Local UI & Cloud (Same SortingRecord Snapshot)"]
        OLED["Display (SSD1306 I2C 0x3C)"]
        CLOUD["CloudClient (WiFi + Blynk V0-V14 + Offline Queue)"]
    end

    CS -->|"ColorReading"| APP
    SS -->|"SizeReading"| APP
    APP -->|"FruitMeasurement"| CLS
    CLS -->|"ClassificationResult"| APP
    APP -->|"TargetBin (W1/W2/W3)"| S2
    APP -->|"Open/Close (Hold on Unknown)"| S1
    APP -->|"SortingRecord + Counters"| OLED
    APP -->|"SortingRecord + Counters"| CLOUD
```

## 3. Namespace & Directory Structure

> [!NOTE]
> Kolom `Phase 0 (Historis)` di bawah dipertahankan sebagai catatan baseline awal. Status integrasi perangkat lunak terkini mengacu pada `src/main.cpp`, [PROJECT_BASELINE.md](../../PROJECT_BASELINE.md), dan [checkpoint remediasi QA 020](../../artifact/020-independent-qa-remediation/000-checkpoint.md). Firmware produksi lengkap tetap **boot strictly `DISARMED`** hingga physical timing gate, kalibrasi fisik (Stage 5B), dan integrasi model RF aktual (Stage 8B) terpenuhi.

| Namespace | Directory | Responsibility | Phase 0 (Historis) | Status Integrasi Aktual |
|---|---|---|---|---|
| `orange_sorter::config` | `include/config/` | GPIO, hardware limits, provisional timing, unified Blynk V0–V14, secrets template | `CONFIGURATION VERIFIED` | `INTEGRATED (LOCKED CONTRACTS)` |
| `orange_sorter::models` | `include/models/` | Pure C++ data structs & independent enums (`MaturityCategory`, `SizeCategory`, `TargetBin`, `BusinessGrade`) | `BUILD VERIFIED` | `INTEGRATED` |
| `orange_sorter::hardware` | `include/hardware/`, `src/hardware/` | TCS34725, HC-SR04 + `Esp32EchoPort`, SSD1306 Alt-O1 incremental OLED + bounded recovery, S1/S2 slew actuators | `CONTRACT ONLY` | `IMPLEMENTED & INTEGRATED (DISARMED; physical cal pending)` |
| `orange_sorter::calibration` | `include/calibration/`, `src/calibration/` | White/black color calibration & EC-01 inverse angled-sphere diameter | *(Added Stage 5A)* | `IMPLEMENTED & INTEGRATED (Provisional profile; Stage 5B pending)` |
| `orange_sorter::classification` | `include/classification/`, `src/classification/` | `IClassifier`, `RuleBaselineClassifier`, fail-closed `RandomForestClassifier`, `SortingDecision` | `CONTRACT ONLY` | `IMPLEMENTED (RF ModelNotReady until Stage 8B)` |
| `orange_sorter::cloud` | `include/cloud/`, `src/cloud/` | `NetworkTimeService`, `CloudClient`, `OfflineRecordQueue` (64-slot FIFO), lock-free SPSC `NetworkWorkerBridge`, Core-0 TLS-only `Esp32NetworkWorker` (6,144 B static stack) | `CONTRACT ONLY` | `IMPLEMENTED & INTEGRATED (Live Blynk/timing pending)` |
| `orange_sorter::application` | `include/application/`, `src/application/` | `OrangeSorter` FSM, `CooperativeAcquisition`, `UltrasonicSampler`, `FruitPresenceTracker`, `SortingOutcomePipeline`, `FaultSupervisor`, `ProductionApplication` | `CONTRACT ONLY` | `IMPLEMENTED & INTEGRATED (DISARMED; timing gate OPEN)` |
| `orange_sorter::diagnostics` | `include/diagnostics/`, `src/diagnostics/` | Interactive Serial commissioning CLI (`STD-DIAG-01`) & `TimingHistogram` | *(Added Stage 17 prep)* | `IMPLEMENTED IN [env:hardware_diagnostics] (EXCLUDED FROM PROD ELF)` |
| `orange_sorter::utils` | `include/utils/` | Zero-heap `Logger` foundation | `BUILD VERIFIED` | `INTEGRATED` |

## 4. Mapping to Official Report (BAB 4 — Implementasi)

The official assignment (*Bagian D — BAB 4*) requests explaining program implementation by core functional units. Our modular C++ classes map 1-to-1 to the expected report sections:

| Official Report Section (BAB 4) | Modular Firmware Unit | Target Files (Phase 1–16) |
|---|---|---|
| `setup()` & `loop()` | Minimal boot + non-blocking `OrangeSorter::tick()` | `src/main.cpp`, `include/application/OrangeSorter.hpp` |
| `bacaWarna` | `ColorSensor` (10× read & average + white/black cal) | `include/hardware/ColorSensor.hpp`, `src/hardware/ColorSensor.cpp` |
| `bacaUkuran` | `SizeSensor` (bounded echo + median + calibrated EC-01 diameter) | `include/hardware/SizeSensor.hpp`, `src/hardware/SizeSensor.cpp` |
| `klasifikasi` | `IClassifier` (`RuleBaselineClassifier` & `RandomForestClassifier`) | `include/classification/Classifier.hpp`, `src/classification/*.cpp` |
| `gerakServo` | `SortingActuator` (S2 W1/W2/W3 smooth slew) + `GateActuator` (S1 release + 1–2 s settle) | `include/hardware/SortingActuator.hpp`, `include/hardware/GateActuator.hpp` |
| `tampilOLED` | `Display` (SSD1306 synchronized snapshot) | `include/hardware/Display.hpp`, `src/hardware/Display.cpp` |
| `kirimBlynk` & Offline Mode | `CloudClient` (V0–V14 publish-per-cycle + offline ring buffer) | `include/cloud/CloudClient.hpp`, `src/cloud/CloudClient.cpp` |
