# Stage 15 — Offline Operation & Local Queue Buffering: Local Implementation, Remediation & Independent Review Report

## 1. Metadata & Status

- **Waktu selesai:** `2026-12-13T23:59:00+07:00` (WIB)
- **Agent / Runtime:** Antigravity CLI (`agy`) · Native inline execution + independent read-only `research` subagent (`e061dbcc-e0ad-4c84-9c22-12f5918c359d`)
- **Stage & Jenis Pekerjaan:** Stage 15 — Offline Operation & Local Queue Buffering (fixed-capacity 64-slot RAM FIFO ring buffer, single outcome ownership, rollover-safe replay via `CloudClient::submitHandoverReplayEvent()`, two-way anti-starvation, honest delivery & overflow accounting)
- **Status Lokal:** **`READY FOR LOCAL REVIEW`** (menunggu acceptance eksplisit Doni sebelum arsip `artifact/016-stage-15-offline-queue/final/` dibuat)
- **Status Stage 15 Keseluruhan:** `PARTIAL` (Wokwi runtime `NOT RUN`; pengujian ESP32 fisik, `AT-05` router shutoff, dan live Blynk Cloud tetap `PENDING_PHYSICAL_VALIDATION` sesuai [`002-empirical-protocol.md`](002-empirical-protocol.md))
- **Status Gate Proyek:** Production timing gate **`OPEN`** · Production firmware **`DISARMED`**

---

## 2. Baseline, Otorisasi & Skills

- **Repository:** `Doni-15/orange-sorter` · **Branch:** `master` · **HEAD:** `89e05c1a25a2f7be879b9d2321c39224c37d5be2`
- **Checkpoint Sebelum Stage 15:** Stage 0–9, 10A, 10B, 11, 12, 13, dan **Stage 14 (`artifact/015-stage-14-blynk/final/`, 26 file, `SHA256SUMS` OK)** seluruhnya **`LOCAL ACCEPTED AND ARCHIVED`**.
- **Otorisasi:** Otorisasi eksplisit Doni (`ACCEPT STAGE 14 LOCAL IMPLEMENTATION AND VERIFICATION.` & `APPROVE STAGE 15 — OFFLINE OPERATION & LOCAL QUEUE BUFFERING.`) berbasis `STD-DEV-01`, `STD-CAL-01`, `STD-DEPLOY-01`, `STD-TEST-01`–`08`, `STD-ARTIFACT-01`.
- **Skills digunakan:** `using-superpowers`, `writing-plans`, `test-driven-development`, `systematic-debugging`, `requesting-code-review`, `receiving-code-review`, `verification-before-completion`.

---

## 3. Arsitektur Queue, Kontrak Ownership & Kejujuran Delivery

1. **Kapasitas SSOT & Penyimpanan Zero-Heap:**
   - Memakai `kOfflineQueueMaxCapacity = config::SystemConfig::kOfflineLogBufferCapacity` (`64u`), array statis tetap `OfflineQueuedRecord slots_[64]`, nol heap (`malloc`/`free`/`new`/`delete`/`std::vector`/`String`), nol C++ exceptions, dan operasi O(1) berbatas ketat.
   - Setiap slot menyimpan `{ SortingEventRecord event; ResolvedTimestamp timestamp; }` (`208 B`): 100% lossless atas seluruh field PAS/Stage 11/Stage 13 tanpa menduplikasi `SortingRecord` (`stampedRecord` direkonstruksi deterministik saat handover) dan tanpa menyimpan counter/status historis sehingga secara struktural mencegah replay lama menimpa latest-state telemetry.
2. **Kebijakan Overflow Eksplisit (`QueueOverflowPolicy::RejectNewest`):**
   - **Alasan:** Menjaga sorting lokal, `SortingCounters`, dan Serial CSV tetap berjalan 100% non-blocking saat queue penuh; melindungi integritas seluruh record yang telah admitted termasuk slot `head` yang sedang `inFlight` (nol silent overwrite); serta memberikan exact 64-bit conservation accounting (`droppedOverflowCount`, `lastDroppedCycleId`, `overflowOccurred`).
   - **Konsekuensi terdokumentasi:** Bila offline melampaui 64 buah berturut-turut, buah ke-65+ tidak masuk antrean baris Terminal `V11` cloud (latest counters `V3/V8/V9` & latest status `V7/V14` tetap akurat 100% saat reconnect, dan Serial CSV lokal tetap merekam 100% buah). Penyimpanan bersifat **RAM volatil** (`volatileRamOnly == true`); reboot/power loss menghapus backlog RAM (tidak ada flash persistence).
3. **Single Outcome Ownership & Rollover `UINT32_MAX -> 1`:**
   - `OfflineRecordQueue::observePipeline()` / `stepSync()` hanya membaca `SortingOutcomePipeline::displayView()` (const read-only) — **0 panggilan `OrangeSorter::takeOutcome()`**.
   - `isStrictlyNewerCycleId()` dan audit `CloudClient::lastSubmittedCycleId` memakai aritmatika modular unsigned 32-bit `(candidate - reference) <= 0x7FFFFFFFu` (aman melintasi `0xFFFFFFFE -> 0xFFFFFFFF -> 1 -> 2` dan menolak stale `0xFFFFFFFF` pasca-rollover).
4. **Titik Dequeue, Ambiguous Partial Transmission & Kejujuran Delivery:**
   - Menggunakan model **`Peek-Until-Locally-Submitted`**: record tetap di `head` (`inFlight = true`, `HandoverAccepted`) hingga `CloudClient` menyelesaikan local batch write (`!hasPendingEvent && lastSubmittedCycleId == inFlightCycleId && submittedEventCount != baseline`).
   - Karena `Blynk.virtualWrite()` tidak menyediakan cloud ACK (`deliveryConfirmationSupported == false`), setiap record yang selesai dikirim secara lokal dicatat sebagai `locallySubmittedCount++` dan `deliveryUnknownCount++` (`RecordDeliveryState::DeliveryUnknown`, **`confirmedDeliveryCount == 0`**).
   - Bila koneksi putus / `TransportWriteFailed` di tengah batch: `CloudClient` mempertahankan `pendingEvent_` dan `eventBatchCursor_`, melanjutkan setelah reconnect tanpa duplikasi `V11` lokal. Bila `CloudClient::reset()` / `resetSession()` / `discardPendingEvent()` menghapus `pendingEvent_` secara eksternal sebelum selesai: record **tidak hilang diam-diam** (tetap di `head`, `requeuedAfterLossCount++`); jika `>= 1` pin event sudah sempat terkirim sebelum reset, `ambiguousSubmissionCount++` menandai secara jujur kemungkinan duplikasi pin idempoten (`V0–V10`) atau hilangnya delivery.
   - `projectLiveStatus()` memproyeksikan `SystemLiveStatus` hanya ke state yang benar-benar terlihat Blynk (`V7` group + `allowsAutoSorting()`), mencegah livelock `statusSyncCursor_` lintas 8 sub-state `"SORTING"` sambil tetap memprioritaskan transisi darurat (`Fault`/`Hold`/safety drop) dan remote `V4=0` tanpa starvation.

---

## 4. Audit Resource & Timing Xtensa ESP32 (§8)

Seluruh angka diukur langsung dengan `xtensa-esp32-elf-g++` (`-fstack-usage` & `-S`) dan `xtensa-esp32-elf-{nm,size}` menggunakan metadata & flags aktual `[env:esp32doit-devkit-v1]` ([`evidence/15-integrity.txt`](evidence/15-integrity.txt)):

| Metrik Resource (Target Xtensa ESP32) | Nilai Terukur | Catatan |
|---|---:|---|
| `sizeof(models::SortingRecord)` | `100 B` | Model dasar PAS |
| `sizeof(application::SortingEventRecord)` | `124 B` | Stage 11 |
| `sizeof(cloud::ResolvedTimestamp)` | `80 B` | Stage 13 |
| `sizeof(cloud::StampedEventRecord)` | `304 B` | Rekonstruksi on-the-fly saat handover |
| `sizeof(cloud::PendingCloudEvent)` | `336 B` | Handover payload ke `CloudClient` |
| **`sizeof(cloud::OfflineQueuedRecord)`** | **`208 B`** | Hemat `38%` vs `PendingCloudEvent` |
| **Total storage kapasitas 64 (`64 × 208 B`)** | **`13,312 B`** | `13.00 KiB` RAM statis tetap |
| **Queue metadata overhead** (`OfflineQueueStatus = 176 B` + state `80 B`) | **`256 B`** | `1.9%` overhead |
| **`sizeof(cloud::OfflineRecordQueue)`** | **`13,568 B`** | `13.25 KiB` |
| `sizeof(SortingOutcomePipeline)` (incl. Logger `628 B` + Counters `72 B`) | `872 B` | Stage 11–12 |
| `sizeof(NetworkTimeService)` | `560 B` | Stage 13 |
| `sizeof(CloudClient)` | `2,776 B` | Stage 14 |
| **Combined Static Resource Stage 11–15** | **`17,776 B`** | **`17.36 KiB`** (`5.4%` dari `320 KiB` DRAM ESP32) |
| **`OfflineRecordQueue.cpp.o` `.text` / `.data` / `.bss`** | `5,751 / 0 / 0 B` | `defined_T = 25`, 0 heap, 0 exceptions |
| **Max Xtensa Stack Frame (`OfflineRecordQueue`)** | **`592 B`** (static) | `tryHandoverOldest()` (0 dynamic stack) |
| **Peak Call-Chain Stack (`stepSync` → `tryHandoverOldest` → `CloudClient::submitHandoverReplayEvent` → `buildEventTelemetryBatch` → `formatBlynkEventLogLine` → `appendU32` → `appendChar`)** | **`1,376 B`** | `320 + 592 + 32 + 304 + 48 + 48 + 32` (`16.8%` dari `8 KiB` Arduino `loopTask`) |
| **Observe Call-Chain Stack (`stepSync` → `observeDisplayView` → `enqueueParts` → `validateOfflineQueuedRecord`)** | **`752 B`** | `320 + 128 + 272 + 32` |
| **Worst-case `enqueue` / `pop` / `stepSync` complexity** | **O(1)** | Nol loop atas backlog; maks 1 handover/step; Option A `<= 4,000 µs` (nol klaim fault allowance `8,000 µs`) |

---

## 5. Inventaris File Terdampak & Sengaja Tidak Diubah

### File Diubah / Baru (7 file: 1 diubah, 6 baru)
| Path | Jenis | Alasan |
|---|---|---|
| `code_hardware/include/cloud/OfflineRecordQueue.hpp` | Baru | Kontrak publik Stage 15 (`OfflineQueueConfig`, `OfflineQueuedRecord`, `OfflineQueueStatus`, `OfflineSyncStepResult`, `RecordDeliveryState`, `QueueOverflowPolicy`, `QueueError`, `OfflineRecordQueue`). |
| `code_hardware/src/cloud/OfflineRecordQueue.cpp` | Baru | Implementasi zero-heap, zero-exception, O(1) FIFO ring buffer & koordinator replay Stage 15 dengan seluruh remediasi Pass 1. |
| `code_hardware/test/native/test_offline_queue/Oracle.hpp` | Baru | `ReferenceFifoOracle` independen (`std::deque`), helper skenario rollover/fault/rejected, dan verifikator exact conservation & ring geometry invariants. |
| `code_hardware/test/native/test_offline_queue/Behavior.hpp` | Baru | 20 tes perilaku, boundary, overflow, wraparound, rollover `UINT32_MAX -> 1`, partial/ambiguous/reset, anti-starvation, 768 exhaustive small-capacity sequences (`cap = 1, 2, 3`), 4.000-step randomized oracle (`seed 0xEC010015`), dan 6 tes regresi Pass 1. |
| `code_hardware/test/native/test_offline_queue/Integration.hpp` | Baru | 2 tes integrasi penuh Stage 10B→15 (`AT-05` mid-run offline + logging backpressure + mid-replay live fruit; queue full tidak memblokir sorting lokal + remote `V4=0` selama replay). |
| `code_hardware/test/native/test_offline_queue/test_main.cpp` | Baru | Unity runner 22 tes Stage 15. |
| `code_hardware/platformio.ini` | Modifikasi (baris 95) | Menambahkan `+<cloud/OfflineRecordQueue.cpp>` hanya pada `[env:native]` `build_src_filter`. Baris `1–90` (seluruh target ESP32 & dependency) identik byte-per-byte dengan `artifact/015-stage-14-blynk/final/source/platformio.ini`. |

### File Sengaja Tidak Diubah
Seluruh **129/129** file source/test/script pre-Stage-15 non-`platformio.ini` (termasuk `CloudClient.{hpp,cpp}`, `NetworkTimeService.{hpp,cpp}`, `SortingOutcomePipeline.{hpp,cpp}`, `OrangeSorter.{hpp,cpp}`, `main.cpp` == `HEAD`), seluruh **13/13** arsip final ber-`SHA256SUMS`, BOM 19/19, GPIO/wiring, `simulasi_opengl/`, dependency terkunci, dan `Secrets.hpp` (tidak ada/tidak ter-track).

---

## 6. Matriks Verifikasi Aktual & Pemisahan Jenis Bukti

| Jenis Bukti | Command Aktual | Exit | Hasil Terverifikasi | File Bukti |
|---|---|---:|---|---|
| **TDD RED Awal** (Native) | `pio test -d code_hardware -e native -f native/test_offline_queue -v` (stub awal) | `1` | **16/16** behavioral FAIL (0 compile error/warning) | [`evidence/15-tdd-red.txt`](evidence/15-tdd-red.txt) |
| **TDD RED Remediasi** (Native) | `pio test -d code_hardware -e native -f native/test_offline_queue -v` (sebelum fix Pass-1) | `1` | **6/6** tes regresi Pass-1 FAIL secara behavioral (`C-01`, `C-02`, `I-01`–`I-05`, `M-01`), 0 compile warning/error | [`evidence/15-review-red.txt`](evidence/15-review-red.txt) |
| **Stage 15 TDD GREEN** (Native) | `pio test -d code_hardware -e native -f native/test_offline_queue -v` | `0` | **22/22 PASS** (768 exhaustive small-capacity + 4.000-step oracle + 2 full Stage 10B–15 integrations + 6 remediation tests), 0 warning | [`evidence/15-tdd-green.txt`](evidence/15-tdd-green.txt) |
| **Full Native Regression** | `pio test -d code_hardware -e native -v` | `0` | **291/291 PASS** lintas 17 suite (269 baseline + 22 Stage 15), 0 warning | [`evidence/15-native.txt`](evidence/15-native.txt) |
| **ASan + UBSan + `-Werror -Wshadow`** | `bash code_hardware/scripts/verify_native_sanitizers.sh -v` | `0` | **291/291 PASS**, 0 leak, 0 UB | [`evidence/15-sanitizer.txt`](evidence/15-sanitizer.txt) |
| **Targeted Mutation Testing** | `python3 -B artifact/016-stage-15-offline-queue/evidence/check-15-mutations.py` | `0` | **44/44** non-equivalent mutations detected (**0 survivors**, termasuk 2 mutasi lintas batas `CloudClient` untuk rate-limit & rollover) | [`evidence/15-mutations.txt`](evidence/15-mutations.txt) |
| **ESP32 Target Compilation (10/10)** | `pio run -d code_hardware -e <env>` (`esp32doit-devkit-v1`, `smoke_01`–`08`, `timing_10a`) | `0` | **10/10 SUCCESS**, 0 project warnings, **6/6** objek `.o` Stage 11–15 terkompilasi | [`evidence/15-build.txt`](evidence/15-build.txt) |
| **Xtensa Resource, Stack, ELF & Archives** | `xtensa-esp32-elf-{g++,nm,size}` + Python + `sha256sum -c` | `0` | `ZERO_PROJECT_WARNINGS`, `ZERO_HEAP_BLOCKING_AND_NO_TAKE_OUTCOME_SOURCE_OK`, `NO_SECRETS_TRACKED_OR_PRESENT_OK`, `ZERO_HEAP_AND_ZERO_EXCEPTIONS_OBJ_OK (6/6)`, `DISARMED_ELF_ISOLATION_OK`, `ESP32_SECTIONS_EQUAL_14_FINAL=True`, `PRE_STAGE15_SOURCES_UNMODIFIED_OK (129/129)`, **13/13** `SHA256SUMS` archives OK | [`evidence/15-integrity.txt`](evidence/15-integrity.txt) |
| **Manifest SHA-256** | `sha256sum -c --quiet` | `0` | `15-source.sha256` **136/136 OK** · `15-evidence.sha256` **11/11 OK** (basename-relative) | [`evidence/15-source.sha256`](evidence/15-source.sha256) · [`evidence/15-evidence.sha256`](evidence/15-evidence.sha256) |
| **Wokwi Runtime** | — | — | **`NOT RUN`** | — |
| **Physical ESP32 / Live Blynk (`AT-05`)** | — | — | **`PENDING_PHYSICAL_VALIDATION`** (`E15-01`–`E15-05`) | [`002-empirical-protocol.md`](002-empirical-protocol.md) |

---

## 7. Hasil Independent Code Review (Subagent Read-Only `e061dbcc-e0ad-4c84-9c22-12f5918c359d`)

- **Pass 1 (`NEEDS REMEDIATION`):** Menemukan **2 Critical** (`C-01` stale `CloudClient::latestCounters_` saat skip `firstPush`; `C-02` `statusSync` livelock & replay starvation melintasi 8 sub-state `"SORTING"` & non-Blynk gates), **5 Important** (`I-01` `hasPushedLiveStatus_` tidak diinvalidasi pada `cloud.resetSession()` / direct `cloud.begin()` & counter update diblokir saat offline `hasInFlight`; `I-02` `observePipeline()` tidak memajukan `snapshotVersion` pada `InvalidRecord` >150 mm; `I-03` false positive `inFlightPartialWriteSeen`/`partialTransmissionCount` pada pin ke-5 atau kegagalan Priority-1 `statusSync`; `I-04` `adoptPendingFromCloud()` dapat mencuri in-flight sendiri & destruktif saat ditolak; `I-05` gap cakupan tes & mutasi), serta **4 Minor** (`M-01`–`M-04`).
- **Remediasi TDD RED→GREEN:** Seluruh **11/11** temuan Pass 1 direproduksi lewat `evidence/15-review-red.txt` (6/6 FAIL), diperbaiki murni di `OfflineRecordQueue.{hpp,cpp}` dan `test_offline_queue/*`, serta diverifikasi melalui 22/22 TDD GREEN, 291/291 native & ASan/UBSan, 44/44 mutasi, dan 10/10 ESP32 builds.
- **Pass 2 (`READY FOR LOCAL REVIEW`):** Verifikasi independen langsung atas revisi final di disk, `.o`/`firmware.elf`, dan manifest SHA-256 → **0 Critical · 0 Important · 2 Minor informasional non-blocking**:
  1. `OfflineRecordQueue.cpp:507` (non-blocking / **retained**): hanya dapat terpicu pada pemanggil non-standar yang melewati satu `stepSync()` di antara dua tick `>= 100 ms` `cloud.tick()` tepat saat pin ke-5 `statusSync` selesai lalu pin 0 event langsung gagal di tick ke-2; tidak tercapai pada cadence standar 1:1 `stepSync` + `cloud.tick`.
  2. `Behavior.hpp:1677` (non-blocking / **retained**): guard `if (cloud.hasPendingEvent() && !cloud.status().statusSyncPending)` selalu dieksekusi deterministik pada Test 22 saat ini; dicatat untuk pengetatan opsional pada refactor mendatang.

---

## 8. Deferred Integration Requirements (§13), Risiko Residual & Rollback Aman

1. **Deferred Integration Requirements (Dijadwalkan pada Full Software Integration & Deployment Readiness pasca Stage 16):**
   - Production timing gate (`OPEN`; firmware produksi tetap `DISARMED`).
   - Actual WiFi/NTP adapter qualification pada ESP32 (`E13-01`–`E13-04`).
   - Actual Blynk vendor-header (`BlynkSimpleEsp32*.h`) compilation & transport adapter (`E14-01`–`E14-05`).
   - Proposed isolated `timing_14_blynk` compile-only / timing fixture.
   - Open integration requirement dari Stage 12: pembaruan OLED selama armed `Idle`/fase aktif tanpa melanggar Option A.
   - Full application composition (`main.cpp`) & physical calibration + actual RF model integration (Stage 5B, 8B, 10C, 17–18).
   - *Kompilasi modul 6/6 `.o` Stage 11–15 bukan bukti production firmware lengkap.*
2. **Risiko Residual Stage 15:**
   - RAM volatil (`64` record hilang pada reboot/power loss; tanpa flash persistence).
   - Tanpa cloud ACK pada `Blynk.virtualWrite()`, ambiguous partial transmission (`ambiguousSubmissionCount`) dapat mengakibatkan duplikasi pin idempoten (`V0–V10`) atau hilangnya delivery yang tidak terdeteksi otomatis.
   - Offline melebihi 64 buah berturut-turut menjatuhkan baris `V11` ke-65+ secara eksplisit (`droppedOverflowCount`); Serial CSV lokal tetap menjadi arsip primer lengkap untuk BAB 5.
3. **Rollback Aman:** Terisolasi penuh pada `OfflineRecordQueue.{hpp,cpp}`, `test_offline_queue/*`, dan 1 token pada `platformio.ini:95` (dapat dikembalikan tanpa menyentuh Stage 0–14 atas persetujuan Doni).

---

## 9. Handoff & Langkah Berikutnya

- **Status Saat Ini:**
  - Stage 14: **`LOCAL ACCEPTED AND ARCHIVED`** ([`015-stage-14-blynk/final/README.md`](../015-stage-14-blynk/final/README.md)).
  - Stage 15: **`READY FOR LOCAL REVIEW`** (arsip `artifact/016-stage-15-offline-queue/final/` **sengaja belum dibuat** menunggu acceptance eksplisit Doni).
- **Usulan Tepat Satu Langkah Berikutnya:**
  - Menunggu review & keputusan eksplisit Doni atas Stage 15 (`ACCEPT STAGE 15 LOCAL IMPLEMENTATION AND VERIFICATION`), dilanjutkan pengarsipan `artifact/016-stage-15-offline-queue/final/` sesuai `STD-ARTIFACT-01`, lalu **Stage 16 — Failure & Jam Handling**.
- **File Wajib Dibaca Agent Penerus:**
  - [`artifact/README.md`](../README.md)
  - [`artifact/016-stage-15-offline-queue/000-checkpoint.md`](000-checkpoint.md)
  - [`artifact/016-stage-15-offline-queue/001-plan.md`](001-plan.md)
  - [`artifact/016-stage-15-offline-queue/002-empirical-protocol.md`](002-empirical-protocol.md)
  - [`artifact/016-stage-15-offline-queue/003-local-implementation-and-review.md`](003-local-implementation-and-review.md)
  - [`code_hardware/include/cloud/OfflineRecordQueue.hpp`](../../code_hardware/include/cloud/OfflineRecordQueue.hpp)
  - [`code_hardware/src/cloud/OfflineRecordQueue.cpp`](../../code_hardware/src/cloud/OfflineRecordQueue.cpp)
