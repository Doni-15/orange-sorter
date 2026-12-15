# Stage 16 — Failure & Jam Handling: Accepted Local Snapshot (`final/`)

**Status:** `LOCAL ACCEPTED AND ARCHIVED` (`PARTIAL` — Wokwi runtime `NOT RUN`; kalibrasi window jam & pengujian fault/jam fisik ESP32 tetap `PENDING_PHYSICAL_VALIDATION` per `002-empirical-protocol.md`; `M2-01` dikonfirmasi non-blocking fail-closed; production timing gate `OPEN`; firmware produksi `DISARMED`)  
**Waktu Pengarsipan:** `2026-12-14T09:08:00+07:00` (WIB)  
**Baseline Git:** `Doni-15/orange-sorter`, branch `master`, HEAD `89e05c1a25a2f7be879b9d2321c39224c37d5be2`  
**Standar Arsip:** `STD-ARTIFACT-01` (`PROJECT_BASELINE.md` §10)

---

## Indeks Deliverable

### Laporan, Protokol, Gap Inventory & Catatan
- [000-checkpoint.md](000-checkpoint.md) — Checkpoint persisten Stage 16
- [001-plan.md](001-plan.md) — Targeted implementation plan, 21-mode failure-response matrix, 5-mode locked-BOM jam policy & 15-state containment policy
- [002-empirical-protocol.md](002-empirical-protocol.md) — Protokol kualifikasi empiris fault & jam ESP32 (`E16-01`–`E16-06`)
- [003-full-software-integration-gap-inventory.md](003-full-software-integration-gap-inventory.md) — Snapshot Gap Inventory Full Software Integration & Deployment Readiness pasca Stage 16 (`G01`–`G16`, audit ordering `displayView()`, analisis awal `Alt-B1`–`B3` & `Alt-O1`–`O3`)
- [004-local-implementation-and-review.md](004-local-implementation-and-review.md) — Laporan implementasi lokal, remediasi Pass-1 (5C/8I/3M), matriks 28 tes, 16.800 containment, 1.024 recovery, 4.000-step safety oracle, 54/54 mutasi, Xtensa resource/stack/ELF audit, independent review Pass 1–2 (0C/0I/1 non-blocking fail-closed `M2-01`) & residual risks
- [005-final-acceptance.md](005-final-acceptance.md) — Catatan penerimaan lokal Doni, konfirmasi `M2-01` non-blocking & rekonsiliasi SHA-256 pre-arsip

### Source Snapshot (`source/`)
- [source/FaultSupervisor.hpp](source/FaultSupervisor.hpp)
- [source/FaultSupervisor.cpp](source/FaultSupervisor.cpp)
- [source/platformio.ini](source/platformio.ini)
- [source/test_fault_handling/Oracle.hpp](source/test_fault_handling/Oracle.hpp)
- [source/test_fault_handling/Behavior.hpp](source/test_fault_handling/Behavior.hpp)
- [source/test_fault_handling/Integration.hpp](source/test_fault_handling/Integration.hpp)
- [source/test_fault_handling/test_main.cpp](source/test_fault_handling/test_main.cpp)

### Verification Evidence (`evidence/`)
- [evidence/16-tdd-red.txt](evidence/16-tdd-red.txt) — 20/20 initial behavioral TDD RED failures
- [evidence/16-review-red.txt](evidence/16-review-red.txt) — 7/7 Pass-1 review-remediation TDD RED failures (`C-01`–`C-05`, `I-01`–`I-06`, `M-01`–`M-02`)
- [evidence/16-tdd-green.txt](evidence/16-tdd-green.txt) — 28/28 Stage 16 TDD GREEN PASS
- [evidence/16-native.txt](evidence/16-native.txt) — 319/319 full native regression PASS (18 suites)
- [evidence/16-sanitizer.txt](evidence/16-sanitizer.txt) — 319/319 full ASan/UBSan PASS (0 leaks, 0 UB)
- [evidence/16-mutations.txt](evidence/16-mutations.txt) — 54/54 non-equivalent mutations detected (0 survivors)
- [evidence/check-16-mutations.py](evidence/check-16-mutations.py) — Isolated mutation verification runner
- [evidence/16-build.txt](evidence/16-build.txt) — 10/10 ESP32 builds SUCCESS, 0 project warnings, 7/7 `.o` Stage 11–16
- [evidence/16-integrity.txt](evidence/16-integrity.txt) — Deterministic Xtensa RAM/stack/sizeof audit (`sizeof=248 B`, `CombinedStage11To16=18,024 B`, max frame `224 B`, `XTENSA_SIZEOF_ALL_OK (10/10)`), 7/7 `.o` zero-heap/zero-exception, disarmed ELF isolation, secret hygiene, `135/135` pre-Stage-16 unchanged, `14/14` prior archives OK
- [evidence/16-source-before.sha256](evidence/16-source-before.sha256) — Pre-Stage 16 manifest (136 files)
- [evidence/16-source.sha256](evidence/16-source.sha256) — Post-Stage 16 manifest (142 files)
- [evidence/16-evidence.sha256](evidence/16-evidence.sha256) — Evidence checksum manifest (11 files, basename-relative)

### Archive Integrity
- [SHA256SUMS](SHA256SUMS) — Checksum SHA-256 seluruh file di dalam `final/`
