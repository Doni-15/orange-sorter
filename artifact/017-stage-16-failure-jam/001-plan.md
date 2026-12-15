# Stage 16 — Failure & Jam Handling: Targeted Implementation Plan & Failure-Response Matrix

**Waktu:** `2026-12-14T07:25:00+07:00` (WIB)  
**Agent / Runtime:** Antigravity CLI (`agy`) · Native inline execution  
**Baseline:** `Doni-15/orange-sorter`, branch `master`, HEAD `89e05c1a25a2f7be879b9d2321c39224c37d5be2`  
**Prasyarat Terpenuhi:** Stage 0–15 (`14/14` accepted `final/` archives ber-`SHA256SUMS` OK; Stage 15 `LOCAL ACCEPTED AND ARCHIVED`)  
**Status Rencana:** `APPROVED_LOCAL_IMPLEMENTATION` (berdasarkan `APPROVE STAGE 16 — FAILURE & JAM HANDLING`, `STD-DEV-01`, `STD-CAL-01`, `STD-DEPLOY-01`, `STD-TEST-01`–`08`, `STD-ARTIFACT-01`)  
**Gate Proyek:** Production timing gate **`OPEN`** · Production firmware **`DISARMED`**

---

## 1. Skills yang Digunakan

1. `using-superpowers` (`superpowers-main/skills/using-superpowers/SKILL.md` — native/manual routing)
2. `writing-plans` (penyusunan rencana terfokus & matriks kegagalan sebelum menulis kode)
3. `test-driven-development` (TDD RED–GREEN–Refactor untuk seluruh perilaku Stage 16 & remediasi review)
4. `systematic-debugging` (bila ada kegagalan tes atau temuan review)
5. `requesting-code-review` & `receiving-code-review` (independent read-only `research` subagent)
6. `verification-before-completion` (fresh evidence sebelum klaim status apa pun)

---

## 2. Audit Arsitektur Keselamatan Existing (Stage 10A–15) & Rekonsiliasi Kontrak

### A. Yang Sudah Tersedia dan Dipertahankan Utuh
- **`OrangeSorter` (Stage 10B, `OrangeSorter.{hpp,cpp}`):** Pemilik tunggal FSM sortir (`15` state), pemilik tunggal perintah aktuator (`GateActuator`, `SortingActuator`), dan pemilik tunggal outlet `CycleOutcome` (`takeOutcome()`). Sudah menerapkan interlock mekanis S1/S2, penolakan `Unknown` tanpa membuka S1, containment melalui `holdCommand()` (bukan unconditional detach kedua servo), bounded Option A Wire cleanup pada `Fault` hanya bila `hold.allowsWire() == true`, immediate `abandon()` saat hold hilang/overrun, serta pending-outcome backpressure pada `begin()`/`Idle`/`LoggingAndReset`.
- **`CooperativeAcquisition` & `AcquisitionTiming` (Stage 10A):** Mengawal Option A (`<= 4.000 us` healthy tick / `<= 5.000 us` gap; `<= 8.000 us` / `<= 10.000 us` hanya pada held color phase saat `hold.allowsWire()`), stop lokal `<= 18.000 us`, publikasi `< 2.500 ms`, dan ping interval `>= 61.000 us`.
- **`SortingOutcomePipeline` (Stage 12):** Konsumen tunggal `takeOutcome()`, atomik untuk `SortingCounters` (termasuk fault setelah confirmed exit dihitung 1× tanpa hilang/ganda) dan `SortingEventLogger`, plus guard `canFlushFullDisplay(state, sensorBusIdle)` (hanya `Hold`/`Fault` saat `sensorBusIdle == true`).
- **`NetworkTimeService` (Stage 13), `CloudClient` (Stage 14), `OfflineRecordQueue` (Stage 15):** Non-blocking WiFi/NTP/Blynk/64-slot RAM FIFO; `CloudClient::computeSorterPermission()` menjaga remote `V4=1` tidak melewati `LocalSafetyGates`.

### B. Rekonsiliasi Konflik Dokumen Roadmap vs Aturan Keselamatan Proyek
- `code_hardware/docs/10-development-roadmap.md` (Stage 16 baris 164, ditulis di Phase 0) menyebut *"Immediately detaches servo PWM to prevent stall burnout"*.
- **Resolusi terkunci (`AGENTS.md §6`, Stage 10B accepted, Stage 16 §6):** Unconditional `detach()` pada kedua servo **TIDAK** aman sebagai respons universal karena pada ramp gravitasi `14°`, melepas PWM S1 ketika buah tertahan di depan gate dapat menyebabkan buah meluncur tanpa kendali. Oleh karena itu Stage 16 mempertahankan `holdCommand()` sebagai aksi default penahanan mekanis dan melaporkan `ReportRouteLost_ManualInspect` secara jujur ketika rute PWM servo terlepas atau fault (bukan mengklaim detach menahan mekanisme), disertai peringatan eksplisit bahwa `softwareStopIsNotHardwareEstop = true` dan `powerLossSafetyNotGuaranteedByFirmware = true`.

### C. Gap Lintas Komponen yang Ditutup oleh Stage 16 (`FaultSupervisor`)
Tanpa membuat FSM keselamatan kedua, duplicate fault state, competing actuator controller, atau generic event bus, Stage 16 menambahkan satu komponen kohesif zero-heap & zero-exception: **`orange_sorter::application::FaultSupervisor`** (`include/application/FaultSupervisor.hpp`, `src/application/FaultSupervisor.cpp`):
1. **Klasifikasi Kegagalan Terpadu (5 kelas + 21 mode kegagalan §4)** dengan prioritas deterministik (`SafetyFault > SuspectedObstruction > InvalidFruitOrMeasurement > RecoverableOperational > CommunicationFailure`).
2. **Deteksi Dugaan Jam Berbatas & Calibration-Ready (§5)** murni dari sensor & state BOM terkunci (`HC-SR04`/`FruitPresenceTracker`, `SystemState`, `GateState`, deadlines), memisahkan tegas observasi aktual dari dugaan jam (`inferredJam`), melarang automatic servo cycling (`automaticClearCyclingAllowed == false`), dan menyatakan batas observabilitas BOM (`canMeasureShaftPosition=false`, `canMeasureTorque=false`, `canMeasureStallCurrent=false`, `canConfirmPhysicalBinArrival=false`, `canSenseDownstreamBeyondChamber=false`).
3. **Kebijakan Containment Aktuator Spesifik per-State (15 state, §6)** yang menentukan aksi aman S1, S2, dan Wire cleanup tanpa pernah memerintahkan PWM secara langsung.
4. **Gerbang Kesiapan Recovery & Restart 8-Prasyarat (§7)** yang menyaring setiap precondition secara independen, memblokir remote `V4=1` agar tidak menghapus fault atau melewati kesiapan, mencabut otorisasi rehome setelah dipakai atau saat fault baru muncul, serta menjamin `reset()`/`resetSession()` selalu kembali **`DISARMED`**.
5. **Proyeksi Diagnostik Konsisten (§8 & §13):** proyeksi aman ke `Display::showStatus()` (terjaga guard Option A `canFlushFullDisplay`), `cloud::SystemLiveStatus` / `cloud::LocalSafetyGates` (`V7` & `V14`), kombinasi `SorterPermission` dengan `CloudClient` (menjaga `hardwareFault` vs `stop` agar kontrak Option A `MeasurementHold::allowsWire()` tetap utuh), pelacakan fault pasca confirmed exit tanpa memodifikasi counter, serta deteksi pelanggaran ordering snapshot `SortingOutcomePipeline::displayView()` (`missedPipelineSnapshotCount`).

---

## 3. Matriks Respons Kegagalan Lengkap (21 Mode Kegagalan §4)

| # | Mode Kegagalan (§4) | `FailureClass` | `FailureCode` | Hentikan Sorting Lokal? | Latched Fault? | Aksi Containment & Recovery |
|---|---|---|---|---|---|---|
| 1 | Sensor initialization failure (TCS34725 / HC-SR04 `NotInitialized`) | `SafetyFault` | `SensorInitFailed` | **Ya** (`hardwareFault=true`) | **Ya** | Hold S1/S2; larang Wire cleanup; wajib sensor ready + local recovery + rehome |
| 2 | I²C NACK, timeout, invalid exposure, cleanup failure | `SafetyFault` | `ColorSensorBusFault` / `CleanupFailed` | **Ya** (`hardwareFault=true`) | **Ya** | Hold S1/S2; Wire cleanup hanya bila `hold.allowsWire()`; abandon bila overrun/hold hilang |
| 3 | Ultrasonic timeout, invalid/stale echo, ambiguous presence | `SafetyFault` (streak/fault) / `InvalidFruitOrMeasurement` (single) | `UltrasonicEchoFault` / `AmbiguousPresence` | Ya bila melampaui batas/di fase kritis | Ya bila fault/streak | Tolak admission/exit palsu; tidak pernah anggap timeout = empty/exit |
| 4 | Invalid calibration / profile mismatch | `SafetyFault` | `InvalidCalibration` | **Ya** | **Ya** | Blokir `begin()` & recovery (`UnmetCalibration`); wajib profil valid (`STD-CAL-01`) |
| 5 | Invalid / incomplete measurement | `InvalidFruitOrMeasurement` | `InvalidMeasurement` | Hold/tolak siklus (bukan jam) | Tidak (kecuali fault sensor) | Pertahankan S1 tertutup; tidak pernah otorisasi release; counter masuk `invalidCount` |
| 6 | Classification failure / `Unknown` | `InvalidFruitOrMeasurement` | `ClassificationRejected` | Hold aman S1 tertutup | Tidak | Tahan S1 tertutup (`Hold`), `openAccepted=false`, `invalidCount++`, operator periksa buah |
| 7 | `ModelNotReady` (RF belum terintegrasi) | `InvalidFruitOrMeasurement` + Recovery block | `ModelNotReady` | **Ya** (blokir arming/rehome) | Ya bila muncul saat operasi | Tolak release & blokir recovery (`UnmetModel`); tidak pernah fallback ke bin arbitrer |
| 8 | Actuator attach / command failure | `SafetyFault` | `ActuatorCommandFailed` | **Ya** (`hardwareFault=true`) | **Ya** | Hold/stop slew; larang gerak servo lain; inspeksi fisik + local recovery + rehome |
| 9 | Actuator readiness atau route loss | `SafetyFault` | `ActuatorRouteLost` | **Ya** (`hardwareFault=true`) | **Ya** | Larang Wire cleanup (`!allowsWire()`); larang gerak lanjutan; wajib re-init + local recovery |
| 10 | Option A timing overrun (`>4 ms` healthy / `>8 ms` held fault) | `SafetyFault` | `TimingOverrun` | **Ya** (`hardwareFault=true`) | **Ya** | Immediate `abandon()` bila acquisition aktif; hold S1/S2; blokir recovery hingga timing latch di-ack |
| 11 | Acquisition deadline (`>= 2.500 ms`) | `SafetyFault` | `AcquisitionDeadlineExceeded` | **Ya** | **Ya** | Hold S1 tertutup & S2 standby; bounded cleanup hanya bila `allowsWire()`; bukan jam |
| 12 | Motion deadline (`PositioningGuide`, `ReleasingFruit`, `ClosingGate`, `ReturningGuide`, `Uninitialized`) | **`SuspectedObstruction`** (`inferredJam=true`) | `MotionDeadlineStagnation` | **Ya** | **Ya** | Hold S1/S2 sesuai state; **nol auto-cycling**; inspeksi mekanis + local recovery + rehome |
| 13 | Release timeout / missing confirmed exit (`WaitingSettle`, `commandedOpen=true`, `!chamberExit`) | **`SuspectedObstruction`** (`inferredJam=true`) | `MissingConfirmedExitJam` | **Ya** | **Ya** | Hold S1 terbuka (jangan auto-close menjepit buah), tahan S2; **nol auto-cycling**; `invalidCount++` |
| 14 | Gate path clearance failure / buah terdeteksi saat `ClosingGate` | **`SuspectedObstruction`** / `SafetyFault` | `GateClosureObstructionJam` / `GateClearanceLost` | **Ya** | **Ya** | Abort slew penutupan S1 (`holdCommand`); tahan S2; **nol gerak S2** sampai S1 tertutup & clearance valid |
| 15 | Downstream clearance failure / `WaitingClearance` timeout | **`SuspectedObstruction`** / `SafetyFault` | `PostExitClearanceObstructionJam` / `DownstreamClearanceLost` | **Ya** | **Ya** | Tahan S1 tertutup & S2 diam; bila `chamberExit=true`, event exit & counter kategori tetap dipertahankan 1× |
| 16 | Unexpected chamber arrival / unexpected empty / startup occupied | **`SuspectedObstruction`** (persistent/closing) / `InvalidFruitOrMeasurement` (pre-open empty) / `RecoverableOperational` (`StartupOccupied`) | `PersistentChamberOccupancyJam` / `UnexpectedChamberArrival` / `UnexpectedChamberEmpty` / `StartupChamberOccupied` | Ya (`Hold`/`Fault`) | Ya bila persistent/fault | Tahan S1 sesuai state; konfirmasi ruang kosong live sebelum rehome |
| 17 | Local stop / Remote stop (`V4=0`) | `RecoverableOperational` | `LocalStopRequested` / `RemoteStopRequested` | Ya (stop aman teratur) | Tidak (stop latch terpisah) | Hold S1/S2 aman; Wire cleanup tetap patuh `allowsWire()`; remote `V4=1` tidak bisa melangkahi local stop/fault |
| 18 | Network failure (WiFi/NTP/Blynk disconnect/auth/timeout) | **`CommunicationFailure`** | `NetworkUnavailable` | **TIDAK** | **TIDAK** | Sorting lokal, counter, Serial CSV, & RAM queue tetap berjalan 100%; OLED tampil `[OFFLINE]` |
| 19 | Serial output unavailable / full / partial write | **`CommunicationFailure`** | `SerialOutputUnavailable` | **TIDAK** (hanya backpressure outcome Stage 11–12) | **TIDAK** | Pertahankan pending outcome tanpa hilang/ganda; `begin()` menunggu bila outcome belum dikonsumsi |
| 20 | Offline queue overflow (`>64` buah offline) | **`CommunicationFailure`** | `OfflineQueueOverflow` | **TIDAK** | **TIDAK** | `RejectNewest` + exact 64-bit accounting; sorting lokal, counter & Serial CSV tetap jalan |
| 21 | Reset / restart (`reset()` / `resetSession()` / cold boot) | `None` (state `DISARMED`) | `None` | Mulai **DISARMED** | Reset ke disarmed | Cabut semua stale cycle/measurement/remote-enable; wajib seluruh prasyarat recovery + local authorization sebelum arming |

---

## 4. Kebijakan Containment Aktuator Spesifik per-State (15 `SystemState`, §6)

Fungsi murni `evaluateStateContainment(...)` menjamin tidak pernah ada unconditional detach kedua servo (`allowAutoClearCycling == false`, `softwareStopIsNotHardwareEstop == true`, `powerLossSafetyNotGuaranteedByFirmware == true`):

| `SystemState` | Aksi S1 (Gate) | Aksi S2 (Guide) | Wire Cleanup Diizinkan? | Alasan Mekanis (`14°` ramp) |
|---|---|---|---|---|
| `Uninitialized` | `HoldClosedCommand` (atau `ReportRouteLost_ManualInspect` bila `Detached`/`Fault`) | `HoldCommand` | **Tidak** | Rehome belum selesai; jaga gate aman sebelum guide bergerak |
| `Idle`, `FruitDetected`, `Classifying` | `HoldClosedCommand` (kecuali route hilang -> `ReportRouteLost_ManualInspect`) | `HoldCommand` | **Tidak** | Buah mungkin diam di hulu S1; tahan PWM tutup agar tidak jatuh |
| `Measuring` | `HoldClosedCommand` (kecuali route hilang) | `HoldCommand` | **Hanya jika `holdAllowsWire && !hardwareBusOrActuatorFault`** | Option A mengizinkan bounded color cleanup hanya saat holding tervalidasi |
| `PositioningGuide`, `GuideSettling` | `HoldClosedCommand` (kecuali route hilang) | `HoldCommand` (henti slew segera) | **Tidak** | S1 masih menahan buah; hentikan slew S2 tanpa melepas S1 |
| `ReleasingFruit`, `WaitingSettle` | `HoldOpen_DoNotAutoClose` (kecuali route hilang) | `HoldTarget_InterlockLocked` | **Tidak** | Buah mungkin berada di celah S1; jangan auto-close menjepit buah dan jangan gerakkan S2 |
| `ClosingGate` | `HoldCommand_AbortClose` (kecuali route hilang) | `HoldTarget_InterlockLocked` | **Tidak** | Hentikan penutupan segera agar tidak menjepit obstruksi; S2 tetap terkunci |
| `WaitingClearance`, `ReturningGuide`, `LoggingAndReset` | `HoldClosedCommand` (kecuali route hilang) | `HoldCommand` (henti slew segera) | **Tidak** | S1 sudah diperintahkan tertutup pasca exit; hentikan gerak S2 hingga clearance terkonfirmasi |
| `Hold` | `HoldClosedCommand` (kecuali route hilang) | `HoldCommand` | **Tidak** | Mode aman non-running; siap inspeksi operator |
| `Fault` | Pertahankan `HoldCommand` sesuai status terakhir (atau `ReportRouteLost_ManualInspect` bila route hilang) | `HoldCommand` (atau `ReportRouteLost_ManualInspect` bila `!guideReady`) | **Hanya jika `holdAllowsWire && !hardwareBusOrActuatorFault`** | Mengikuti `OrangeSorter::tick()` Option A fault drain; nol auto-recovery |

---

## 5. Rencana File Terdampak & File Sengaja Tidak Diubah

### File Baru / Dimodifikasi (7 file: 6 baru, 1 modifikasi 1 token)
1. `code_hardware/include/application/FaultSupervisor.hpp` — Kontrak publik Stage 16 (`FailureClass`, `FailureCode`, `JamInferenceKind`, `ActuatorContainmentAction`, `StateContainmentPlan`, `RecoveryUnmetFlags`, `RecoveryReadinessReport`, `JamDetectionPolicy`, `FaultSupervisorConfig`, `SubsystemHealthInput`, `FaultObservationInput`, `FaultDiagnosticSnapshot`, `FaultStepResult`, `FaultSupervisor`).
2. `code_hardware/src/application/FaultSupervisor.cpp` — Implementasi zero-heap, zero-exception, O(1) berbatas ketat.
3. `code_hardware/test/native/test_fault_handling/Oracle.hpp` — Independent `ReferenceSafetyOracle` & helper injeksi kegagalan/jam/recovery.
4. `code_hardware/test/native/test_fault_handling/Behavior.hpp` — Tes matriks 21 mode kegagalan, 15-state containment, 5 mode jam, 1.024 kombinasi recovery (`2^10` exhaustive), 4.000-step randomized safety oracle, rollover, timing overrun, prioritas simultan, dan OLED/Blynk projection.
5. `code_hardware/test/native/test_fault_handling/Integration.hpp` — Tes integrasi nyata lintas Stage 10A (`CooperativeAcquisition`), Stage 10B (`OrangeSorter`), Stage 11 (`SortingEventLogger`), Stage 12 (`SortingCounters` + `SortingOutcomePipeline`), Stage 13 (`NetworkTimeService`), Stage 14 (`CloudClient`), dan Stage 15 (`OfflineRecordQueue`), termasuk pengujian ordering invariant `displayView()`.
6. `code_hardware/test/native/test_fault_handling/test_main.cpp` — Unity runner Stage 16.
7. `code_hardware/platformio.ini` (baris 95 `[env:native]` saja) — Menambahkan `+<application/FaultSupervisor.cpp>`. Baris `1–90` tetap **identik byte-per-byte** dengan Stage 15 final.

### File Sengaja Tidak Diubah
Seluruh **135/135** file source/test/script pre-Stage-16 non-`platformio.ini` (termasuk `OrangeSorter.{hpp,cpp}`, `CooperativeAcquisition.{hpp,cpp}`, `SortingOutcomePipeline.{hpp,cpp}`, `CloudClient.{hpp,cpp}`, `OfflineRecordQueue.{hpp,cpp}`, `main.cpp`), seluruh **14/14** arsip final ber-`SHA256SUMS`, BOM 19/19, GPIO/wiring, `simulasi_opengl/`, dependency terkunci, dan `Secrets.hpp` (tidak ada/tidak ter-track).

---

## 6. Kriteria Penerimaan & Gate Verifikasi

- **TDD RED:** Suite `test_fault_handling` gagal secara behavioral pada stub awal dengan 0 compile error/warning (`evidence/16-tdd-red.txt`).
- **TDD GREEN:** 100% suite `test_fault_handling` PASS (`evidence/16-tdd-green.txt`).
- **Full Native & ASan/UBSan Regression:** `291 + N` PASS, 0 warning, 0 leak, 0 UB (`evidence/16-native.txt`, `evidence/16-sanitizer.txt`).
- **Targeted Mutation Testing:** Mencakup seluruh 14+ mutasi §11 (baik pada `FaultSupervisor.cpp` maupun mutasi lintas batas pada salinan scratch `OrangeSorter.cpp`/`CloudClient.cpp`/`OfflineRecordQueue.cpp`), 0 non-equivalent survivors (`evidence/16-mutations.txt`).
- **ESP32 Compilation & Xtensa Resource Audit:** 10/10 ESP32 builds SUCCESS, 0 project warnings, 7/7 `.o` Stage 11–16 terkompilasi zero-heap/zero-exception, laporan `sizeof`, max Xtensa stack frame (`-fstack-usage`), call-chain stack, combined Stage 11–16 RAM, `DISARMED_ELF_ISOLATION_OK`, `NO_SECRETS_TRACKED_OR_PRESENT_OK`, `14/14` prior archives OK (`evidence/16-build.txt`, `evidence/16-integrity.txt`).
- **Independent Read-Only Review (`research` subagent):** Audit adversarial atas source, tes, mutasi, resource, dan gap inventory -> remediasi TDD bila ada -> Pass 2 mencapai **0 Critical, 0 Important**.
- **Rollback Aman:** Terisolasi penuh pada `FaultSupervisor.{hpp,cpp}`, `test_fault_handling/*`, dan 1 token di `platformio.ini:95`.
