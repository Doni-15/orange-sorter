# Stage 15 — Offline Operation & Local Queue Buffering: Accepted Local Snapshot (`final/`)

**Status:** `LOCAL ACCEPTED AND ARCHIVED` (`PARTIAL` — Wokwi runtime `NOT RUN`; pengujian ESP32 fisik, `AT-05` router shutoff, dan live Blynk Cloud `PENDING_PHYSICAL_VALIDATION` per `002-empirical-protocol.md`; kebijakan diterima: `QueueOverflowPolicy::RejectNewest`, kapasitas `64` record, RAM volatil; production timing gate `OPEN`; firmware produksi `DISARMED`)  
**Waktu Pengarsipan:** `2026-12-14T07:15:00+07:00` (WIB)  
**Baseline Git:** `Doni-15/orange-sorter`, branch `master`, HEAD `89e05c1a25a2f7be879b9d2321c39224c37d5be2`  
**Standar Arsip:** `STD-ARTIFACT-01` (`PROJECT_BASELINE.md` §10)

---

## Indeks Deliverable

### Laporan, Protokol & Catatan
- [000-checkpoint.md](000-checkpoint.md) — Checkpoint persisten Stage 15
- [001-plan.md](001-plan.md) — Targeted implementation plan & analisis memori/ownership Stage 15
- [002-empirical-protocol.md](002-empirical-protocol.md) — Protokol kualifikasi empiris `AT-05` offline queue, reconnect replay & timing ESP32 (`E15-01`–`E15-05`)
- [003-local-implementation-and-review.md](003-local-implementation-and-review.md) — Laporan implementasi lokal, remediasi Pass-1 (2C/5I/4M), matriks 22 tes, 768 exhaustive small-capacity, 4.000-step FIFO oracle, 44/44 mutasi, Xtensa resource/stack/ELF audit, independent review Pass 1–2 (0C/0I/2 non-blocking Minor) & residual risks
- [004-final-acceptance.md](004-final-acceptance.md) — Catatan penerimaan lokal Doni, verifikasi 2 catatan Minor non-blocking, & rekonsiliasi pre-arsip

### Source Snapshot (`source/`)
- [source/OfflineRecordQueue.hpp](source/OfflineRecordQueue.hpp)
- [source/OfflineRecordQueue.cpp](source/OfflineRecordQueue.cpp)
- [source/platformio.ini](source/platformio.ini)
- [source/test_offline_queue/Oracle.hpp](source/test_offline_queue/Oracle.hpp)
- [source/test_offline_queue/Behavior.hpp](source/test_offline_queue/Behavior.hpp)
- [source/test_offline_queue/Integration.hpp](source/test_offline_queue/Integration.hpp)
- [source/test_offline_queue/test_main.cpp](source/test_offline_queue/test_main.cpp)

### Verification Evidence (`evidence/`)
- [evidence/15-tdd-red.txt](evidence/15-tdd-red.txt) — 16/16 initial behavioral TDD RED failures
- [evidence/15-review-red.txt](evidence/15-review-red.txt) — 6/6 Pass-1 review-remediation TDD RED failures (`C-01`, `C-02`, `I-01`–`I-05`, `M-01`)
- [evidence/15-tdd-green.txt](evidence/15-tdd-green.txt) — 22/22 Stage 15 TDD GREEN PASS
- [evidence/15-native.txt](evidence/15-native.txt) — 291/291 full native regression PASS
- [evidence/15-sanitizer.txt](evidence/15-sanitizer.txt) — 291/291 full ASan/UBSan PASS
- [evidence/15-mutations.txt](evidence/15-mutations.txt) — 44/44 non-equivalent mutations detected
- [evidence/check-15-mutations.py](evidence/check-15-mutations.py) — Isolated mutation verification runner
- [evidence/15-build.txt](evidence/15-build.txt) — 10/10 ESP32 builds SUCCESS, 0 project warnings
- [evidence/15-integrity.txt](evidence/15-integrity.txt) — Xtensa RAM/stack audit (`sizeof=13,568 B`, max frame `592 B`, peak chain `1,376 B`), 6/6 Stage 11–15 `.o` zero-heap/zero-exception, disarmed ELF isolation, secret check, 13/13 prior archive checksum checks
- [evidence/15-source-before.sha256](evidence/15-source-before.sha256) — Pre-Stage 15 manifest (130 files)
- [evidence/15-source.sha256](evidence/15-source.sha256) — Post-Stage 15 manifest (136 files)
- [evidence/15-evidence.sha256](evidence/15-evidence.sha256) — Evidence checksum manifest (11 files, basename-relative)

### Archive Integrity
- [SHA256SUMS](SHA256SUMS) — Checksum SHA-256 seluruh file di dalam `final/`
