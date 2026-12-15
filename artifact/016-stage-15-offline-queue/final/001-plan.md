# Stage 15 — Offline Operation & Local Queue Buffering: Targeted Implementation Plan

**Waktu:** `2026-12-13T23:24:00+07:00` (WIB)  
**Status:** `APPROVED_FOR_LOCAL_IMPLEMENTATION` (berdasarkan otorisasi eksplisit Doni `APPROVE STAGE 15 — OFFLINE OPERATION & LOCAL QUEUE BUFFERING.` sesuai `STD-DEV-01`, `STD-CAL-01`, `STD-DEPLOY-01`, `STD-TEST-01`–`08`, `STD-ARTIFACT-01`)  
**Baseline:** `Doni-15/orange-sorter`, branch `master`, HEAD `89e05c1a25a2f7be879b9d2321c39224c37d5be2` · Stage 0–14 seluruhnya `LOCAL ACCEPTED AND ARCHIVED` (`269/269` native & ASan/UBSan, `10/10` ESP32 builds)  
**Gate Proyek:** Production timing gate **`OPEN`** · Production firmware **`DISARMED`**

---

## 1. Pemahaman & Hasil Audit Pre-Implementasi

### A. Rekonsiliasi SSOT & Kontrak Aktual
1. **Kapasitas SSOT:** `code_hardware/include/config/SystemConfig.hpp:65` mendefinisikan `SystemConfig::kOfflineLogBufferCapacity = 64u`, cocok 100% dengan roadmap Stage 15 (`64 record`). Tidak ada duplikasi konstanta kapasitas.
2. **Audit `CloudClient::lastSubmittedCycleId` terhadap rollover `UINT32_MAX -> 1` (§5):**
   - `CloudClient.cpp:1239-1246` (`submitHandoverReplayEvent`) memakai aritmatika modular unsigned 32-bit: `(cid == lastSubmittedCycleId) || ((cid - lastSubmittedCycleId) > kHalfU32)` dengan `kHalfU32 = 0x7FFFFFFFu`.
   - Untuk `lastSubmittedCycleId = 0xFFFFFFFFu` dan `cid = 1u`: `uint32_t(1u - 0xFFFFFFFFu) = 2u <= 0x7FFFFFFFu` → **diterima sebagai lebih baru**. Untuk `last = 1u`, `cid = 0xFFFFFFFFu`: `delta = 0xFFFFFFFEu > 0x7FFFFFFFu` → **ditolak sebagai duplikat/lama**.
   - `SortingCounters.cpp:77-84` menggunakan konvensi wraparound identik. Stage 15 wajib menggunakan fungsi helper wraparound yang identik (`isStrictlyNewerCycleId`) — **dilarang** memakai perbandingan `<` / `>` numerik naif.
3. **Audit Non-Modifikasi Stage 14 `CloudClient`:**
   - `CloudClient` sudah menyediakan `submitHandoverReplayEvent()`, `takePendingEventForStage15Handover()`, `updateLiveStatus()`, `refreshLivePinIfNeeded()`, dan `enqueueOfflineRecord()` (diuji oleh `test_cloud_client/Integration.hpp:283` untuk backward compatibility Phase 0).
   - `CloudClient` mempertahankan `pendingEvent_` dan `eventBatchCursor_` saat disconnect/partial write failure, serta mengutamakan `pollCommand()` (`V4=0`) → `statusSync` (`V7/V14/V8/V9/V3`) → `eventBatch_` (1 write/tick, `>= 100 ms`).
   - Karena `CloudClient.{hpp,cpp}` sudah bebas defect dan memenuhi seluruh prasyarat handover Stage 15, implementasi Stage 15 ditempatkan secara terisolasi (SRP) di modul baru **`OfflineRecordQueue.{hpp,cpp}`** tanpa menyentuh Stage 0–14.

### B. Keputusan Desain Kunci
1. **Penyimpanan Kompak Zero-Heap (`OfflineQueuedRecord`):**
   - Setiap slot menyimpan `{ application::SortingEventRecord event; ResolvedTimestamp timestamp; }`.
   - **Tidak menduplikasi** `StampedEventRecord::stampedRecord` (direkonstruksi deterministik 100% identik dengan `NetworkTimeService::stampEventRecord` pada saat handover) dan **tidak menyimpan** `counters` / `liveStatus` historis sehingga secara struktural mencegah replay historis menimpa latest-state telemetry dan menghemat ~45% DRAM (~16–18 KB vs ~31 KB untuk 64 slot).
   - Kapasitas runtime terkonfigurasi `1 .. SystemConfig::kOfflineLogBufferCapacity` (`64`), default `64`, disimpan dalam array statis tetap `OfflineQueuedRecord slots_[64]` (nol `new`/`malloc`/`std::vector`/`std::string`, nol exception).
2. **Overflow Policy Eksplisit (`QueueOverflowPolicy::RejectNewest`):**
   - **Pilihan & alasan:** Ketika ring buffer mencapai kapasitas penuh (`occupancy == capacity`), record baru yang valid & bukan duplikat ditolak secara O(1) dengan `QueueError::QueueFull`, `droppedOverflowCount++`, `lastDroppedCycleId = cid`, `overflowOccurred = true`, dan `lastSeenIntakeCycleId = cid` (agar retry intake yang tidak disengaja tidak menggandakan hitungan overflow).
   - **Mengapa `RejectNewest` (bukan silent overwrite / drop-oldest):**
     1. Menjaga sorting lokal, `SortingCounters`, dan `SortingEventLogger` (Serial CSV permanen BAB 5) tetap berjalan 100% tanpa stall.
     2. Melindungi integritas record yang sudah diterima (`admitted`) termasuk slot `head` yang mungkin sedang `inFlight` di `CloudClient` — nol silent overwrite.
     3. Menghasilkan conservation accounting 100% eksak tanpa anomali celah di tengah ring.
   - **Konsekuensi terdokumentasi:** Bila offline melampaui 64 buah berturut-turut, buah ke-65+ tidak dikirim sebagai baris Terminal `V11` historis ke cloud; latest counters (`V3/V8/V9`) dan latest status (`V7/V14`) tetap sinkron 100%, sementara catatan per-buah lengkap tetap tersedia di Serial CSV lokal. Penyimpanan bersifat RAM volatil (hilang saat reboot/power loss; tidak ada flash persistence).
3. **Titik Dequeue & Ownership Transfer (`Peek-Until-Locally-Submitted`):**
   - Record tetap di `head` ring buffer (`inFlight = true`, `RecordDeliveryState::HandoverAccepted`) selama `CloudClient` memproses batch `V0–V14` rate-limited-nya.
   - Dequeue O(1) terjadi **hanya** ketika:
     - `CloudClient` menyelesaikan local submission (`!cStatus.hasPendingEvent && cStatus.lastSubmittedCycleId == inFlightCycleId && cStatus.submittedEventCount != baseline`) → `locallySubmittedCount++`, dan karena `Blynk.virtualWrite()` tidak mendukung cloud ACK (`!deliveryConfirmationSupported`), `deliveryUnknownCount++` (`RecordDeliveryState::DeliveryUnknown`, `confirmedDeliveryCount == 0`).
     - Atau bila `CloudClient::submitHandoverReplayEvent()` mengembalikan `DuplicateEvent` karena `cycleId` tersebut sudah disubmit di luar antrean → `deduplicatedAtHandoverCount++` (mencegah deadlock tanpa mengklaim newly submitted).
   - **Proteksi terhadap disconnect, partial failure, dan unexpected `CloudClient::reset()` / `discardPendingEvent()`:**
     - Pada disconnect / `TransportWriteFailed` normal: `CloudClient` mempertahankan `pendingEvent_` dan `eventBatchCursor_`, queue mencatat `partialTransmissionCount++` & `inFlightPartialWriteSeen = true`, dan tidak melakukan re-handover ganda.
     - Bila `CloudClient::reset()` / `resetSession()` / `discardPendingEvent()` menghapus `pendingEvent_` sebelum selesai: queue mendeteksi `!cStatus.hasPendingEvent && lastSubmittedCycleId != inFlightCycleId`, melepas `inFlight = false`, menaikkan `requeuedAfterLossCount++` (dan `ambiguousSubmissionCount++` bila `inFlightPartialWriteSeen == true`), sehingga **record tidak pernah hilang diam-diam**! Kemungkinan duplikasi pin idempoten (`V0–V10`) atau hilangnya delivery pada ambiguous partial transmission dicatat eksplisit.
4. **Anti-Starvation & Single Outcome Ownership:**
   - `OfflineRecordQueue::observePipeline()` hanya membaca `SortingOutcomePipeline::displayView()` (const) — **0 panggilan `OrangeSorter::takeOutcome()`**.
   - `stepSync()` memanggil `cloud.updateLiveStatus(view.counters, liveStatus)` **hanya ketika counter atau `liveStatus` benar-benar berubah** (bukan setiap tick), sehingga status/counter terbaru dan remote `V4=0` selalu diprioritaskan `CloudClient` tanpa pernah membuat backlog replay kelaparan.
   - Handover baru dari `head` dilakukan hanya ketika `blynkConnected && !hasPendingEvent && !statusSyncPending`, memastikan reconnect storm tidak menumpuk in-flight semu dan `statusSync` selalu menang saat baru reconnect.
   - `stepSync()` mengukur durasi eksekusi bila `MonotonicClockPort*` diberikan terhadap budget ketat Option A `<= 4,000 µs` (tanpa klaim fault allowance `8,000 µs`).

### C. Conservation Accounting Invariants (Diverifikasi Setiap Langkah)
1. **Intake conservation:** `totalObservedCount == totalAdmittedCount + droppedOverflowCount + rejectedInvalidCount + rejectedDuplicateOrStaleCount`
2. **Admitted conservation:** `totalAdmittedCount == occupancy + locallySubmittedCount + deduplicatedAtHandoverCount + clearedOnResetCount`
3. **Delivery honesty:** `locallySubmittedCount == deliveryUnknownCount + confirmedDeliveryCount` (`confirmedDeliveryCount == 0` untuk `Blynk.virtualWrite()`)
4. **Ring geometry:** `occupancy <= capacity`, `headIndex < capacity`, `tailIndex < capacity`, `(headIndex + occupancy) % capacity == tailIndex`, `hasInFlight => occupancy >= 1`.

---

## 2. File Terdampak & Batas Scope

### File Baru / Diubah (7 file: 1 diubah, 6 baru)
1. `code_hardware/include/cloud/OfflineRecordQueue.hpp` *(Baru)* — Kontrak publik, enum status/error/delivery, struct record & status, class `OfflineRecordQueue`.
2. `code_hardware/src/cloud/OfflineRecordQueue.cpp` *(Baru)* — Implementasi zero-heap, zero-exception, bounded O(1) FIFO ring buffer + `stepSync` coordinator.
3. `code_hardware/test/native/test_offline_queue/Oracle.hpp` *(Baru)* — `ReferenceFifoOracle` independen (menggunakan `std::deque` host-only), helper skenario, & verifikator invariant konservasi menyeluruh.
4. `code_hardware/test/native/test_offline_queue/Behavior.hpp` *(Baru)* — Seluruh test perilaku, boundary (`0, 1, cap-1, cap, cap+1`), overflow, wraparound, rollover `UINT32_MAX -> 1`, partial/ambiguous/reset loss, reconnect storm, anti-starvation, exhaustive small-capacity (`cap = 1, 2, 3`), dan 2.000-step fixed-seed randomized fault injection.
5. `code_hardware/test/native/test_offline_queue/Integration.hpp` *(Baru)* — Integrasi penuh Stage 10B `OrangeSorter` + Stage 11 `SortingEventLogger` + Stage 12 `SortingOutcomePipeline` + Stage 13 `NetworkTimeService` + Stage 14 `CloudClient` + Stage 15 `OfflineRecordQueue` (termasuk `AT-05` mid-run offline, queue full tanpa menghentikan sorting, remote `V4=0` selama backlog replay, logging backpressure, dan rollover).
6. `code_hardware/test/native/test_offline_queue/test_main.cpp` *(Baru)* — Unity runner Stage 15.
7. `code_hardware/platformio.ini` *(Modifikasi baris 95 ONLY)* — Menambahkan `+<cloud/OfflineRecordQueue.cpp>` hanya pada `[env:native]` (`[env:esp32doit-devkit-v1]` sudah memakai `build_src_filter = +<*>` sehingga otomatis mengompilasi `OfflineRecordQueue.cpp` untuk target ESP32 tanpa menyentuh baris 1–90!).

### Non-Goals & File Sengaja Tidak Diubah
- Tidak mengubah `CloudClient.{hpp,cpp}`, `NetworkTimeService.{hpp,cpp}`, `SortingOutcomePipeline.{hpp,cpp}`, `SortingCounters.{hpp,cpp}`, `SortingEventLogger.{hpp,cpp}`, `OrangeSorter.{hpp,cpp}`, `main.cpp`, BOM 19/19, GPIO/wiring, `simulasi_opengl/`, dependency terkunci, maupun arsip final Stage 5–14.
- Tidak menambahkan flash/NVS/LittleFS persistence, Stage 16 jam/fault handling, atau vendor `BlynkSimpleEsp32*.h` live transport.
- Deferred integration requirements (production timing gate, WiFi/NTP & Blynk vendor adapter, `timing_14_blynk`, armed OLED refresh, full app composition, physical calibration & RF model) tetap dijadwalkan untuk fase Full Software Integration & Deployment Readiness pasca Stage 16.

---

## 3. Rencana Verifikasi & Acceptance Criteria
1. **TDD RED→GREEN:** Stub awal gagal secara behavioral (`evidence/15-tdd-red.txt`) lalu lulus penuh (`evidence/15-tdd-green.txt`).
2. **Full Native Regression & ASan/UBSan:** `>= 269` baseline + seluruh test Stage 15 (`0` warning, `0` leak/UB).
3. **Targeted Mutation Suite (`check-15-mutations.py`):** Mencakup seluruh 14+ target mutasi wajib (LIFO, head/tail, off-by-one, silent overwrite, missing overflow diagnostics, premature dequeue, duplicate enqueue/replay, live bypasses backlog, naive rollover comparison, timestamp diganti waktu replay, submission dianggap confirmed delivery, historical counters menimpa latest, queue full memblokir sorting, replay melewati rate limit).
4. **ESP32 Compilation, Resource & Isolation Audit:** 10/10 ESP32 builds SUCCESS, **6/6** objek `.o` Stage 11–15 terkompilasi, audit Xtensa `sizeof(OfflineQueuedRecord)`, `sizeof(OfflineRecordQueue)`, metadata overhead, max stack frame, call-chain stack usage, combined static resource Stage 11–15, zero-heap/zero-exception `.o`, `DISARMED_ELF_ISOLATION_OK`, 13/13 arsip final ber-`SHA256SUMS` `ARCHIVE_OK` (catatan: `005-wokwi-assembly-reference/final/` merupakan arsip statis tanpa `SHA256SUMS`).
5. **Independent Read-Only Review:** Fresh subagent `research` meninjau source, test, evidence, dan resource audit; remediasi TDD bila ada temuan material; reviewer memverifikasi revisi final.
