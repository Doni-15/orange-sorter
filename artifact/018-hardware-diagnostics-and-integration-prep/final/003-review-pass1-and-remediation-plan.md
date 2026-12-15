# Pass 1 Independent Review Record & Remediation Plan (`018` — Full Software Integration & `STD-DIAG-01`)

## 1. Metadata, Status & Baseline

- **Waktu penyusunan:** `2026-12-14T13:05:00+07:00` (WIB)
- **Agent / Runtime:** Antigravity CLI (`agy`) · Mode `/plan` (read-only terhadap source/config)
- **Stage / Jenis Pekerjaan:** Rekonsiliasi Sesi Terputus (`99eab3cb-430b-4129-912e-8b6bce904c37`), Pencatatan Hasil Independent Adversarial Review Pass 1 (`323cf121-b50d-449f-a333-c674dc871525`), dan Rencana Remediasi TDD + Penuntasan Milestone F
- **Status:** **`AWAITING_APPROVAL`** *(menunggu persetujuan Doni atas rencana remediasi sebelum memodifikasi source/test/doc)*
- **Baseline Aktual:**
  - Repository: `Doni-15/orange-sorter` · Branch: `master` · HEAD: `89e05c1a25a2f7be879b9d2321c39224c37d5be2`
  - Working tree: Memuat seluruh implementasi Stage 1–16 + Milestones A–E + sebagian Milestone F dari sesi `99eab3cb-430b-4129-912e-8b6bce904c37` (serta dua file user `watch_20261214-082912` & `watch_20261214-082913` yang dipertahankan utuh).
  - Verifikasi checksum read-only (`sha256sum -c`) pada sesi ini:
    - `evidence/18-source.sha256`: **163/163 MATCH**
    - `evidence/18-binaries.sha256`: **6/6 MATCH**
    - `evidence/18-evidence.sha256`: **29/29 MATCH**
  - Gates terkunci: Production timing gate **`OPEN`** · Production firmware **`DISARMED`** · `Secrets.hpp` tidak ada & tidak ter-track.
- **Skill yang Digunakan:** `using-superpowers` (manual), `receiving-code-review` (manual), `writing-plans` (manual), `conversations` (manual untuk melacak sesi sebelumnya).

---

## 2. Rekonsiliasi Titik Terputus Sesi Sebelumnya

Pemeriksaan transkrip sesi [`99eab3cb-430b-4129-912e-8b6bce904c37`](conversation://99eab3cb-430b-4129-912e-8b6bce904c37) mengonfirmasi urutan kejadian aktual:
1. Sesi tersebut menerima otorisasi Doni (`APPROVE` Opsi 1B `Alt-B3 + Alt-B2`, Opsi 2A `Alt-O1`, `[env:timing_14_blynk]`, `[env:hardware_diagnostics]`) dan menuntaskan implementasi serta bukti pra-review Milestones **A–F** hingga `09:54:50 WIB`:
   - `343/343` native regression (`evidence/18-native.txt`) & `343/343` ASan/UBSan (`evidence/18-sanitizer.txt`)
   - `12/12` ESP32 builds (`evidence/18-build.txt`)
   - Audit Xtensa & `15/15` historical final archives OK (`evidence/18-integrity.txt`)
   - `30/30` targeted mutations detected (`evidence/18-mutations.txt`)
   - `22/22` Python script unit tests standar & `-O` (`evidence/18f-scripts-tests.txt`) & `28/28` `.ino` unit compile-check (`evidence/18f-ino-compile-check.txt`)
2. Pada `09:55:12 WIB`, sesi meluncurkan independent read-only `research` subagent (`323cf121-b50d-449f-a333-c674dc871525`).
3. Pada `10:02:39 WIB`, reviewer mengembalikan verdict **`NEEDS REMEDIATION`** dengan **4 Critical (`C-01`–`C-04`)**, **8 Important (`I-01`–`I-08`)**, dan **7 Minor (`M-01`–`M-07`)**.
4. Pada `10:02:40–10:03:10 WIB`, sesi baru mulai memverifikasi temuan terhadap source & header vendor (`BlynkSimpleEsp32_SSL.h`, `BlynkProtocol.h`, `BlynkArduinoClient.h`), lalu terputus sebelum sempat menjalankan remediasi, verifikasi ulang, Independent Review Pass 2, laporan final, dan pembaruan `artifact/README.md`.

---

## 3. Verifikasi Independen Seluruh 19 Temuan Pass 1 Terhadap Source Aktual

Seluruh 19 temuan dari reviewer Pass 1 telah diverifikasi langsung pada file aktual di disk pada sesi ini (`19/19 CONFIRMED`):

### A. Critical Findings (4/4 Confirmed — Blocking)

| ID | Lokasi Terverifikasi | Akar Masalah Terkonfirmasi | Rencana Remediasi |
|---|---|---|---|
| **C-01** | `test/hardware/hardware_diagnostics.cpp:203-213` | `hwApplyContainment()` tidak pernah memanggil `gGate.holdCommand()` / `gGuide.holdCommand()`, sehingga `00` Abort saat ramp meninggalkan `isMoving() == true` + target aktif (deadlock permanen `InterlockSimultaneousMotion` & risiko gerak mendadak). | Ekstrak `applyDiagnosticActuatorContainment(GateActuator&, SortingActuator&, StateContainmentPlan)` di `HardwareDiagnostics.{hpp,cpp}` (memanggil `holdCommand()` pada aktuator bergerak tanpa `detach()`/blind close); delegasikan dari `hwApplyContainment()`; uji native dengan `GateActuator` & `SortingActuator` nyata. |
| **C-02** | `test/hardware/hardware_diagnostics.cpp:278-297, 419-426`, `src/diagnostics/HardwareDiagnostics.cpp:504-525, 851-865, 921-931` | (1) `gCloud.begin()` di `setup()` auto-connect & menulis `V7/V14/V8/V9/V3` saat Menu `09`/`10` sebelum konfirmasi isolated test device di Menu `11`; (2) `ActiveState::PollingBlynk` dead code & Menu `11` langsung ke `AwaitOperatorVerdict` dengan **0** tulis pin ke Core-0. | Panggil `gCloud.requestDisconnect()` segera setelah `gCloud.begin()` di `setup()`; aktifkan `gCloud` hanya di `hwStartBlynkProbe()` pasca konfirmasi `Y` Menu `11`; implementasikan `ActiveState::PollingBlynk` di `HardwareDiagnostics::tick()` hingga connect & tulis pin terkuras ke Core-0 (`submittedWriteCount` & `workerWritesSubmitted` bertambah, `!statusSyncPending`) sebelum `AwaitOperatorVerdict`; uji native dengan `NetworkTimeService` + `CloudClient` + `NetworkWorkerBridge` nyata. |
| **C-03** | `002-deployment-readiness-and-operator-guide.md:45` | Tertulis `GPIO 13` (`S1`) dan `GPIO 14` (`S2`), bertentangan dengan SSOT terkunci `Pins.hpp:35-36` (`GPIO 23` = S1, `GPIO 19` = S2). | Perbaiki baris 45 menjadi `GPIO 23` (`S1 SG90` PWM) dan `GPIO 19` (`S2 MG996R` PWM); audit ulang seluruh referensi pin di `002-deployment-readiness-and-operator-guide.md`. |
| **C-04** | `src/cloud/Esp32NetworkWorker.cpp:193-209, 315, 330-348` (vs `BlynkSimpleEsp32_SSL.h:40-41`, `BlynkProtocol.h:50-60, 220-231`, `BlynkHelpers.h:57-67`, `NetworkClientSecure.cpp:148, 455-457`) | (1) `BlynkProtocol::connect(2500)` busy-spin via `BLYNK_RUN_YIELD() -> delay(0) -> vTaskDelay(0)` di prio 1 tidak pernah yield ke `IDLE0` (prio 0) → risiko reset TWDT Core 0; (2) `BlynkArduinoClientSecure::connect()` meng-hardcode `setHandshakeTimeout(30)` (30 s freeze); (3) `blynkConnectedAtMs` diisi setelah `Blynk.connect()` kembali sehingga `BLYNK_WRITE(V4)` saat handshake lolos sebagai non-retained. | Definisikan `BLYNK_TIMEOUT_MS 2000UL`, `BLYNK_RUN_YIELD() vTaskDelay(pdMS_TO_TICKS(1))`, `NO_GLOBAL_BLYNK`; buat `BoundedWiFiClientSecure` (`setHandshakeTimeout(2)` + `setTimeout(2000)`) dan `BoundedBlynkWifi::connectBounded()` (early exit pada `TOKEN_INVALID`/WiFi putus/transport gagal + `vTaskDelay(1)`); tambahkan `BLYNK_CONNECTED()` + flag `blynkConnecting` + sticky `retainedWindowElapsed` latch (terapkan juga di `timing_14_blynk.cpp`). |

### B. Important Findings (8/8 Confirmed — Blocking)

| ID | Lokasi Terverifikasi | Akar Masalah Terkonfirmasi | Rencana Remediasi |
|---|---|---|---|
| **I-01** | `ProductionApplication.cpp:62-79, 151` vs `FaultSupervisor.cpp:1241-1293, 1369-1372` | `requestArm()` tidak memanggil `FaultSupervisor::attemptRecovery()`, sehingga `FaultSupervisor::snapshot_.disarmed` tetap `true` dan `effectiveSorterPermission().enabled` terkunci `false` selamanya. | Hubungkan `ProductionApplication::requestArm()` ke `deps_.faultSupervisor.attemptRecovery(...)` (validasi seluruh gate lokal atomik) dan tambah `FaultSupervisor::disarm()` (4 baris, tanpa hapus fault latch) untuk `ProductionApplication::disarm()`. |
| **I-02** | `src/main.cpp:333-336`, `src/hardware/Display.cpp:233, 400-421` | `src/main.cpp` tidak memanggil `Wire.setTimeOut(...)`, menyisakan timeout default ESP32 `50 ms` (melanggar Option A `4/8 ms`). Hasil audit tambahan: `Display::begin()` saat cold boot butuh `~11,5 ms` (`128 B` chunk) sedangkan `Alt-O1` `18 B` chunk butuh `1,62 ms` (`pdMS_TO_TICKS(2)` berisiko false timeout pada tick `1 ms`). | Biarkan default `50 ms` selama cold init `Display::begin()` di `setup()`, kunci `Wire.setTimeOut(SystemConfig::kTimingFixtureWireTimeoutMs)` (`2 ms`) tepat setelah init di `setup()`, dan naikkan sementara `Wire.setTimeOut(3u)` di dalam `Display::stepIncrementalFlush()` (pulihkan saat keluar/error, worst-case `< 4.000 us` Option A). |
| **I-03** | `NetworkWorkerBridge.cpp:48-55, 172, 179, 220, 266` | `port*Poll()` menguras `statusToCore1_` dengan `optionalCore1NowMs = nullptr`, sehingga `drainWorkerStatus()` melihat ring kosong dan tidak memperbarui `lastHeartbeatObservedMs_`. | Pindahkan pembaruan `lastObservedHeartbeat_` / `lastHeartbeatObservedMs_` keluar dari loop `tryPop` dalam `drainWorkerStatus()` (dijaga `cachedStatus_.heartbeat != 0u`). |
| **I-04** | `NetworkWorkerBridge.cpp:318` | `pushIncomingRemoteCommand()` menandai `pkt.generation = generation_.load(...)` (generasi baru Core 1) alih-alih `workerGeneration_` (generasi sesi aktif Core 0). | Ubah ke `pkt.generation = workerGeneration_;` + uji race `requestWorkerReset()` vs `pushIncomingRemoteCommand()`. |
| **I-05** | `SortingOutcomePipeline.cpp:144-161`, `ProductionApplication.cpp:201-244` | Setelah layar `FAULT:` atau `Display::begin()` ulang, `stagedSnapshotVersion_` masih sama dengan `snapshotVersion_` sehingga OLED tidak me-re-stage summary live. | Tambahkan `invalidateDisplayStage()` + pelacakan `lastStagedDisplayFrameSeq_` terhadap `display.incrementalStats().frameSequence` (dan inkremen `frameSequence_` di `Display::begin()`); panggil `invalidateDisplayStage()` saat meninggalkan fault di `ProductionApplication::tick()`. |
| **I-06** | `test/hardware/hardware_diagnostics.cpp:227, 248-262` | (1) `hwRunOled` meloloskan `colorCoexistenceOk = true` saat `TCS34725` tidak terdeteksi; (2) `hwRunColor` membuang error `readAveraged(10)`; (3) shadow flag `gOledInitialized` menghalangi re-init setelah bus error. | Syaratkan `gColorInitialized && gColorSensor.readRaw(...) == Ok`; propagasikan error `readAveraged(10)` ke `out.colorError`; hapus shadow `gOledInitialized` dan gunakan `gDisplay.isInitialized()` langsung. |
| **I-07** | `HardwareDiagnostics.cpp:63-69, 390, 944, 961-962`, `hardware_diagnostics.cpp:339, 355-367` | (1) Actuator `Fault` mid-motion (`isMoving()==false`) dikira "endpoint reached"; (2) `GateState::Detached`/`!gateReady` tidak memblokir S2; (3) Menu `17` mengevaluasi `servosDisarmedAtBoot` secara dinamis sehingga `FAIL` pasca `01`–`05`; (4) Menu `15` memakai `while + delay(2)` 5 detik blocking. | Cek `!gateReady || gateState==Fault` / `!guideReady` di `tick()` → langsung `FAIL` (`ActuatorFault`); syaratkan `gateReady && gateState==Closed && !gateMoving` untuk S2; latch `gServosDisarmedAtBoot` sekali di `setup()`; ubah Menu `15` ke `ActiveState::RunningControlledCycle` non-blocking agar `00` Abort aktif setiap tick. |
| **I-08** | `ProductionApplication.cpp:102, 159, 172`, `Esp32NetworkWorker.cpp:144-164, 172`, `src/main.cpp:311, 377` | (1) `buildLiveStatus(obs)` memakai `obs.sorterState` pra-tick; (2) `useTls == false` diabaikan diam-diam; (3) `backendNtpPollEpoch` bisa meloloskan RTC hangat tanpa `SNTP_SYNC_STATUS_COMPLETED`; (4) `gReadiness` di `main.cpp` statis. | Refresh field post-tick `obs` sebelum `buildLiveStatus()`; tolak `useTls == false` fail-closed di `Esp32NetworkWorker`; wajibkan `ntpSyncedThisSession` dari `SNTP_SYNC_STATUS_COMPLETED`; tambah `refreshReadinessGates()` non-I²C-probing di `main.cpp::loop()`. |

### C. Minor Findings (7/7 Confirmed — Included in Remediation Scope)

- **M-01:** Sinkronkan seluruh kunci `Failure Reason` di `002-deployment-readiness-and-operator-guide.md:115-125` terhadap string aktual `HardwareDiagnostics.cpp`.
- **M-02:** Sinkronkan panduan pra-gerak servo dari 2 langkah menjadi 3 langkah aktual (`1/3 Electrical`, `2/3 ClearPath`, `3/3 EndpointReady`).
- **M-03:** Perbarui angka RAM/Flash di `002-deployment-readiness-and-operator-guide.md:218` persis sesuai output `18-build.txt` segar pasca-remediasi.
- **M-04:** Perbaiki komentar `NetworkWorkerBridge.cpp:438` (`drops newest snapshot if full`).
- **M-05:** Pastikan `nextV4Seq` melompati `0u` dan `retainedWindowElapsed` anti-rollover 49,7 hari di `Esp32NetworkWorker.cpp`.
- **M-06:** Konsistenkan cek kredensial placeholder (termasuk password non-kosong) di `timing_14_blynk.cpp`, `Esp32NetworkWorker.cpp`, dan `src/main.cpp`.
- **M-07:** Hilangkan trailing `|` di `HardwareDiagnostics.cpp:745-750` dan klarifikasi cakupan per-unit `-c` `18f-ino-compile-check.txt` di `002-deployment-readiness-and-operator-guide.md`.

---

## 4. Acceptance Criteria Gate Penutupan Remediasi & Milestone F

1. Seluruh `4` Critical (`C-01`–`C-04`), `8` Important (`I-01`–`I-08`), dan `7` Minor (`M-01`–`M-07`) diremediasi via TDD RED–GREEN dan diverifikasi pada source + test.
2. Full native regression (`>= 343` + seluruh test TDD baru) **100% PASS** (`pio test -d code_hardware -e native`).
3. Full ASan/UBSan (`>= 343` + seluruh test TDD baru) **100% PASS** (`verify_native_sanitizers.sh`).
4. Targeted mutation testing (`30` lama + `8` baru = **`38/38` detected, `0` survivors, `0` errors**).
5. Seluruh `12/12` ESP32 builds **SUCCESS** (`0` project warnings), termasuk `esp32doit-devkit-v1`, `hardware_diagnostics`, `timing_14_blynk`, `timing_10a`, dan `smoke_01`..`08`.
6. Audit Xtensa permanen (`check_xtensa_integrity.py`) **EXIT 0**: `ZERO_HEAP_ZERO_EXCEPTIONS_AND_INLINE_ATOMICS_OBJ_OK`, `INTEGRATED_PRODUCTION_ELF_COMPOSITION_OK (11/11)`, `DIAGNOSTIC_EXCLUSION_FROM_PRODUCTION_ELF_OK (0/7)`, `HARDWARE_DIAGNOSTICS_ELF_VERIFIED_OK`, `14/14` `XTENSA_SIZEOF_ALL_OK`, `15/15` `ALL_FINAL_ARCHIVES_OK`, `NO_SECRETS_TRACKED_OR_PRESENT_OK`.
7. Skrip Python `15/15` (`test_check_xtensa_integrity.py`) + `7/7` (`test_export_arduino_ino.py`) **PASS** standar & `-O`, dan ekspor `.ino` segar lulus compile-check `28/28` unit (`0` error, `0` warning).
8. **Independent Read-Only Review Pass 2** (fresh `research` subagent) atas revisi final menghasilkan **0 Critical / 0 Important**.
9. Seluruh manifest SHA-256 (`18-source.sha256`, `18-binaries.sha256`, `18-evidence.sha256`), `000-checkpoint.md`, laporan final `004-local-implementation-and-review.md`, dan `artifact/README.md` diperbarui konsisten; production firmware tetap `DISARMED` dan timing gate tetap `OPEN`.

---

## 5. Non-Goals, Risiko & Rollback

- **Non-Goals:** Tidak ada flashing, arming, physical bench, commit, push, branch, worktree baru, perubahan BOM/GPIO/wiring/OpenGL/vendor library, maupun klaim physical/academic acceptance.
- **Rollback Aman:** Seluruh perubahan remediasi terlokalisasi pada file integrasi/diagnostik Milestones A–F; baseline `18-source.sha256` (pra-remediasi) dan seluruh `15/15` arsip historis Stage 0–16 tetap tersimpan utuh tanpa modifikasi.

---

## 6. Handoff & Persetujuan

- **Status saat ini:** **`AWAITING_APPROVAL`** (sesuai mode `/plan` dan `AGENTS.md §5B`).
- **Tepat satu langkah berikutnya setelah persetujuan Doni:** Eksekusi rencana remediasi Tasks 1–7 (TDD RED–GREEN → full verification gates → expanded 38/38 mutations → Independent Review Pass 2 → laporan final & pembaruan indeks `artifact/README.md`).
