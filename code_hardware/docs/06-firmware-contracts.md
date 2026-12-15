# 06 — Firmware Data & Interface Contracts

All contracts in `include/` define **types, responsibilities, units, and error handling** — never core sorting algorithms.

## 1. Data Model Contracts (`include/models/`)

| Struct / Enum | File | Key Fields & Explicit Units | Invariants |
|---|---|---|---|
| `ColorReading` | `models/ColorReading.hpp` | `uint16_t red, green, blue, clear`, `bool valid`, `uint32_t capturedAtMs` | Full 16-bit RGBC (`0..65535`); default `valid = false` |
| `SizeReading` | `models/SizeReading.hpp` | `float rawDistanceMm`, `float estimatedDiameterMm`, `bool valid`, `uint32_t capturedAtMs` | Explicit `mm` units; convert to `cm` (`mm / 10.0f`) only at display/cloud boundary |
| `FruitMeasurement` | `models/FruitMeasurement.hpp` | `uint32_t sequenceId`, `ColorReading color`, `SizeReading size`, `bool complete`, `MeasurementProvenance provenance` | Stage 6 publishes both validated readings and their profile provenance together. A complete snapshot describes one attempt in its declared domain. |
| `MaturityCategory` | `models/ClassificationResult.hpp` | `Unknown = -1`, `Mentah = 0`, `SetengahMatang = 1`, `Matang = 2` | `Unknown (-1)` must **never** be coerced to `Mentah (0)` |
| `SizeCategory` | `models/ClassificationResult.hpp` | `Unknown = -1`, `Kecil = 0`, `Sedang = 1`, `Besar = 2` | Strictly independent from `MaturityCategory` |
| `TargetBin` | `models/ClassificationResult.hpp` | `None = -1`, `W1_Mentah = 0`, `W2_SetengahMatang = 1`, `W3_Matang = 2` | `None` holds S1 Gate CLOSED (safe reject / operator re-check) |
| `BusinessGrade` | `models/ClassificationResult.hpp` | `Unknown = -1`, `NotApplicable = 0`, `Ekonomis = 1`, `Standar = 2`, `Premium = 3` | Commercial sub-grade applied strictly to `Matang` (`W3`); `W1`/`W2` map to `NotApplicable` (implemented in Stage 9 `SortingDecision.cpp`) |
| `ClassificationResult` | `models/ClassificationResult.hpp` | `maturity`, `size`, `targetBin`, `businessGrade`, `bool valid`, `const char* modelVersion` | **No `confidence` score** unless confirmed by AI sub-team |
| `SortingRecord` | `models/SortingRecord.hpp` | `sequenceId`, `uptimeMs`, `timestampIso[24]`, `measurement`, `classification`, `servoS2AngleDeg`, `gateReleased`, `syncedToCloud` | Satisfies Official Assignment Bagian A per-fruit audit logging |

## 2. Size × Maturity Business Rule Design Decision (Soal Tahap 3)

The official assignment (*Tahap 3*) explicitly asks: *"Apakah ukuran mengubah kategori warna? Beri contoh: jeruk matang tapi kecil → masuk wadah mana? Jelaskan alasan bisnisnya."*

### Locked Project Design Rule (Implemented in Stage 9 `SortingDecision.cpp` & Mirrored in OpenGL)
- **Independence**: `MaturityCategory` and `SizeCategory` are **two independent variables**.
- **Physical Bin Routing**: Determined by **Maturity** across three physical bins (`W1`: Mentah, `W2`: Setengah Matang, `W3`: Matang). Invalid/Unknown fruits keep `S1` closed (`TargetBin::None`).
- **Commercial Sub-Grade (`BusinessGrade`)**: Size determines the commercial selling grade without altering physical ripeness routing:

| Maturity (Physical Bin) | `Kecil` | `Sedang` | `Besar` |
|---|---|---|---|
| **Mentah (`W1`)** | `W1` (`NotApplicable` / penyimpanan) | `W1` (`NotApplicable` / penyimpanan) | `W1` (`NotApplicable` / penyimpanan) |
| **Setengah Matang (`W2`)** | `W2` (`NotApplicable` / distribusi singkat) | `W2` (`NotApplicable` / distribusi singkat) | `W2` (`NotApplicable` / distribusi singkat) |
| **Matang (`W3`)** | **`W3` — `Ekonomis`** *(NOT W1!)* | **`W3` — `Standar`** | **`W3` — `Premium`** |

- **Business Rationale (Example: Ripe but Small Orange)**: A ripe orange has a short shelf life (~3–5 days) and emits ethylene that accelerates ripening/spoilage if mixed with unripe stock in `W1`. Therefore it **must still enter `W3` (Matang)** while being logged as `SizeCategory::Kecil` + `BusinessGrade::Ekonomis` (Blynk `V12` & `V13`, OLED, Serial CSV) for wholesale/juice pricing.
- **Calibration Rule**: Final millimeter boundaries separating `Kecil`, `Sedang`, and `Besar` must be determined from actual calibration data (`>= 9` real oranges measured with caliper/ruler), not hardcoded guesses.

## 3. Hardware, Classification, Cloud & Application Contracts

| Module Header | Core Responsibilities | Error Contract | Status |
|---|---|---|---|
| `hardware/ColorSensor.hpp`, `calibration/ColorCalibration.hpp` | Init TCS34725 (`0x29`), read raw or averaged RGBC counts, apply explicit white/black references to a separate output | `ColorSensorError` (`Ok`, `NotInitialized`, `DeviceNotFound`, `ReadFailed`, `Saturated`, `InvalidCalibration`) | Stage 5A implemented. Physical AEN/AVALID timing and references remain pending. |
| `hardware/SizeSensor.hpp`, `calibration/Ec01Diameter.hpp` | Init HC-SR04 (`GPIO 5/18`), bounded raw distance, median of five and EC-01 diameter in mm with an explicit profile | `SizeSensorError` (`Ok`, `NotInitialized`, `EchoTimeout`, `OutOfRange`, `BelowDeadZone`) | Stage 5A implemented. Default `readSize(out)` returns `OutOfRange` after init without pinging until a physical profile is approved. |
| `hardware/GateActuator.hpp` | Bounded non-blocking SG90 S1 (`GPIO 23`) commands and explicit detach. The caller keeps the gate closed on `Unknown`. | `ActuatorError` + `GateState` | Stage 4 command driver implemented. Physical calibration pending. |
| `hardware/SortingActuator.hpp` | Bounded non-blocking MG996R S2 (`GPIO 19`) commands for `W1/W2/W3` and standby | `ActuatorError` | Stage 4 command driver implemented. Physical calibration pending. |
| `hardware/Display.hpp` | Render status, `SortingRecord`, `SortingCountersSnapshot`, `[ONLINE]/[OFFLINE]` on SSD1306 (`0x3C`) | `DisplayError` | Stage 3 renderer implemented for the academic fixture. Physical OLED remains deferred from MVP and required by PAS. |
| `classification/Classifier.hpp` | `IClassifier` Stage 8 categorizes maturity and size independently. `valid` means both labels are available. Bin stays `None` and business grade stays `Unknown` until Stage 9. | `ClassifierError` (`Ok`, `ModelNotReady`, `InvalidInput`, `OutOfDomain`). Each error clears output. | Stage 8A `LOCAL ACCEPTED` with native-only synthetic profiles/fixture. ESP32 RF remains unready. Physical profiles and actual RF await Stage 8B. |
| `cloud/CloudClient.hpp`, `cloud/NetworkTimeService.hpp`, `cloud/OfflineRecordQueue.hpp`, `cloud/NetworkWorkerBridge.hpp`, `cloud/Esp32NetworkWorker.hpp` | Core-0 TLS-only WiFi/NTP/Blynk worker (6,144 B static stack), lock-free SPSC bridge, urgent pause mailbox, 64-slot RAM FIFO offline queue (`RejectNewest`) with async submission disposition | `CloudError`, `NetworkError`, `QueueError`, `TransportWriteOutcome` | Implemented & integrated in `[env:esp32doit-devkit-v1]`. Live Blynk & target runtime HWM/timing remain `PENDING_PHYSICAL_VALIDATION`. |
| `application/OrangeSorter.hpp`, `application/FaultSupervisor.hpp`, `application/SortingOutcomePipeline.hpp`, `application/ProductionApplication.hpp` | Non-blocking `tick(nowMs)` FSM, sequential S2→S1 actuation, single outcome ownership, fail-closed `FaultSupervisor` & local operator lifecycle (`STATUS`/`START CLEAR`/`RECOVER CLEAR`/`STOP`) | `bool begin()`, `SystemState`, `FaultSupervisorError` | Implemented & integrated in `[env:esp32doit-devkit-v1]` (boots strictly `DISARMED`; physical timing, calibration & RF gates remain `OPEN`). |
| `utils/Logger.hpp` | Zero-heap fixed-buffer structured Serial/stdout logger (`OS_LOG_*`) | Compile-time `ORANGE_SORTER_LOG_LEVEL` | `BUILD VERIFIED` |

Stage 1 treats initialization plus I²C response as bus readiness. `readRaw()` checks AVALID separately. A low AVALID flag returns `ReadFailed` and permits retry. A read transfer failure returns `ReadFailed` and requires a successful `begin()` before another read. Every error clears the output. `Saturated` indicates Clear reached the computed digital limit. The four RGBC words can span conversion boundaries. `capturedAtMs` is ESP32 uptime when the transfer finishes.

Stage 2 returns the transducer-to-surface distance in mm on `Ok` and clears the output to zero on every error. A zero pulse is `EchoTimeout`. `OutOfRange` defensively rejects a nonzero duration returned by `pulseIn()` above the configured timeout. An echo that never completes normally yields `EchoTimeout`. Positive distances below the configured dead zone are `BelowDeadZone`. Read errors allow a later retry without reinitialization.

The timeout bounds software polling. Converting 30,000 µs at nominal sound speed gives a mathematical 5,145 mm equivalent. The HC-SR04 rated range is 20–4,000 mm under datasheet conditions. EC-01 design examples use about 85.7–120.2 mm transducer-to-fruit distances and a nominal d0 of 165 mm. The installed module, physical empty-chamber echo and geometry require Stage 5B evidence. [HC-SR04 datasheet](https://cdn.sparkfun.com/datasheets/Sensors/Proximity/HCSR04.pdf#page=1)

One synchronous read has a nominal budget of 30.012 ms from 2 µs LOW, 10 µs HIGH and one 30,000 µs wait covering all ECHO phases on Arduino-ESP32 3.3.12. GPIO overhead and task scheduling jitter can extend wall time. The caller owns the minimum start-to-start interval, including after errors, and must leave enough time for previous echoes to decay. Smoke 04 uses a 500 ms start-to-start schedule. Later acquisition and FSM code must validate its own interval for the installed sensor and chamber.

Stage 3 uses one SSD1306 instance on the task that owns Wire. First initialization uses `Pins.hpp` and `HardwareConfig.hpp`. Both Adafruit transfer clocks use the configured bus rate, and `periphBegin=false` keeps library initialization from reopening Wire. An address NACK during init is `DeviceNotFound`. A failed Wire init, another init probe error, a library init failure or a failed render probe returns `RenderFailed`. After a failed render probe, the caller must initialize again.

Rendering consumes const snapshots. A text frame uses at most 21 columns and eight rows, with ellipses for excess status text and placeholders for unavailable or unrepresentable values. The pinned library allocates its 1,024-byte framebuffer on first successful allocation and reuses it. It returns `void` from `display()` and discards individual I²C write results. `Ok` means the address ACKed and the frame was submitted. A single full payload uses about 92 ms of bus time at 100 kHz before overhead. Schedule rendering away from time-sensitive control.

Stage 4 uses separate, long-lived Servo instances with exclusive GPIO ownership and a single calling task. `begin()` requests closed or standby after checking the ESP32Servo result, library state, and Arduino Peripheral Manager LEDC registration. `Ok` records a submitted command. Pulse width at the pin and mechanical position require measurement. Detach cancels slew and removes the owned PWM route when the driver can confirm removal. The mechanism may move after PWM stops.

Slew uses uptime and makes at most one step per configured interval, including after rollover or a delayed tick. A repeated target preserves the schedule. A close command can reverse S1 opening. Other conflicting commands return `Busy`. S2 rejects `None` and invalid enum values. `currentAngleDeg()` reports the last commanded angle. `isMoving() == false` means the driver has no active slew. The caller owns the settling interval and gate interlock.

### Stage 5A acquisition and calibration

- `readAveraged(n, out)` accepts 1–10 samples and clears the output on failure. The standard path uses 10. It checks the active exposure registers, disables AEN and requires AVALID low before re-arming, then reads the four words inside the first-conversion window with AVALID high. The timing guards are based on ATIME and datasheet bounds under stated conditions. Physical verification is pending. The nominal digital clipping limit is 21,504 counts and applies to each channel of every averaged sample. The raw API retains its Clear-only guard. The average rounds to nearest count, ties upward, and records final sample uptime. [TCS3472 datasheet](https://look.ams-osram.com/m/7ec5bcc3e40679be/original/TCS3472-DS000390.pdf)
- `calibrateColor()` takes raw or averaged counts from the active exposure plus matching black and white references. It validates metadata, clip limits and positive span per channel. The result holds four unitless optical values in `[0, 1]` and the source uptime. Invalid profiles, input outside a reference bracket and digitally clipped samples produce distinct errors. Model-specific feature order and normalization remain under the AI contract.
- `readSize(profile, out)` requires five rated echoes, with 61 ms idle before the first ping and after each completed ping. A failed echo aborts without replacing it. At least three echoes must be inside the explicit chamber window. The result publishes median distance and diameter in mm with uptime of the final ping. Geometry outside the domain returns `OutOfRange` with cleared output. For any following standalone raw ping, the caller owns the interval. This includes transitions after a failed batch.
- Call both batch methods synchronously from a single owner. Software deadlines are 2,000 ms for color and 500 ms for size. The color deadline can be exceeded by at most an in-flight operation and one cleanup on the default Wire timeout, giving a 2,350 ms operational budget before overhead and scheduler jitter in the uncontended configuration. A failed color transport or cleanup requires a successful `begin()`. Size checks budget before each raw polling operation and publishes no late result. These bounds inform future acquisition scheduling. [Stage 5A verification](../../artifact/006-stage-05-calibration/005-verification-results.md)

### Stage 6 measurement acquisition

- `MeasurementAcquisition::acquire(profile)` runs the averaged color and profiled size calls in order. It copies the profile once at entry. It retains averaged RGBC as counts, median and diameter as mm, and optical correction in a separate `CalibratedColor`. Model-specific features still follow the AI contract.
- The pipeline checks native statuses, flags, capture windows and numeric consistency. Failure clears both payloads and provenance while preserving the attempt ID, observed statuses and uptime boundaries. An empty status means that phase was not called. Attempt IDs start at 1, consume an ID on failure and wrap from `UINT32_MAX` to 1. They identify an attempt within a session. Physical target identity requires separate evidence.
- The local entry point accepts a labeled synthetic profile for native verification. The profile ID and origin travel with every successful snapshot copy. Production boot and `OrangeSorter::tick()` stay isolated. Physical use requires an approved Stage 5B profile and separate integration.
- The publication deadline is strictly less than 2,500 ms elapsed at the final uptime check. New phases require time for their driver budget. A callback already in progress can extend the actual blocking duration. Stage 10 requires a separate scheduling and acquisition latency gate with single-owner I²C. [Stage 6 timing and results](../../artifact/007-stage-06-measurement-acquisition/003-implementation-report.md)

## 4. Single-Source OLED ↔ Blynk Consistency Contract

Both `Display::showSortingSummary(...)` and `CloudClient::publishRecord(...)` **must** consume the **exact same `SortingRecord` and `SortingCountersSnapshot`** generated at the end of a completed sorting cycle. Neither display nor cloud code may re-poll sensors or maintain independent counters.
