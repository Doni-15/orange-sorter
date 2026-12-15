# Final — Stage 10B Local Software Acceptance Snapshot

**LOCAL ACCEPTED AND ARCHIVED · 13 Desember 2026 WIB.** Doni memberikan conditional acceptance Stage 10B dan focused independent review Pass 2 (`1d32a9d2-0211-47c4-98fd-fadf15623d18`) memverifikasi kecocokan 101/101 source manifest serta 0 material defects. REV D-S v1.2 EC-01, BOM 19/19, GPIO/wiring, dan dependency ESP32 tetap terkunci.

| Isi | Fungsi |
|---|---|
| [013-10b-final-acceptance.md](013-10b-final-acceptance.md) | Catatan acceptance lokal, verifikasi focused review Pass 2, dan disposisi 3 Minor (`FIXED`) |
| [012-10b-remediation-and-review.md](012-10b-remediation-and-review.md) | Laporan final remediasi, actual test matrix (`R01–R08`), bukti gate, dan residual risks |
| [011-10b-independent-review-and-remediation-plan.md](011-10b-independent-review-and-remediation-plan.md) | Independent review awal (`C1–C3`, `I1–I5`, `M1–M5`) dan rencana remediasi disetujui (Opsi 1 Aditif) |
| [010-10b-local-implementation.md](010-10b-local-implementation.md) | Laporan implementasi awal Codex (dipertahankan sebagai riwayat) |
| [009-10b-local-plan.md](009-10b-local-plan.md) | Rencana lokal awal Stage 10B |
| [evidence/](evidence/) | RED–GREEN (Pass 1 & Pass 2), 203/203 native & ASan/UBSan, 37/37 mutasi non-ekuivalen, 10/10 ESP32 builds, integritas & ELF disarmed isolation, source & evidence SHA-256 manifests |
| [source/](source/) | Snapshot source, driver observer, test suite `test_sorting_fsm`, shim `ESP32Servo.h`, dan `platformio.ini` yang diterima |
| [SHA256SUMS](SHA256SUMS) | Verifikasi integritas seluruh file arsip ini (`sha256sum -c SHA256SUMS`) |

## Ringkasan Bukti Diterima

- **Native & ASan/UBSan:** masing-masing **203/203 PASS** (167 baseline + 36 Stage 10B).
- **Sequences & Stress:** `46.810` exhaustive traces, `32×1.000` randomized steps (seed `0xEC010010`, 28 validated outcomes), `36/36` timed state-seeded sequences across 12 phases, `1.000` stress cycles (500 sukses + 500 stopped/recovered), `edges=30`, `transition pairs=50`.
- **Mutation Testing:** **37/37 non-equivalent mutations detected** (0 survivors).
- **ESP32 Builds & Isolation:** **10/10 SUCCESS** (`esp32doit-devkit-v1`, `smoke_01..08`, `timing_10a`); `main.cpp` identik Git HEAD; `#error` guard untuk `ARDUINO`/`ESP_PLATFORM`; ELF produksi & `timing_10a` terverifikasi disarmed.

## Timing Blockers & Residual Risks

- Production timing gate tetap **OPEN** (`timing_10a` pada ESP32 fisik belum diukur).
- Stage 5B physical calibration, Stage 8B actual RF model & 100% golden-vector parity, Stage 10C bench `B01–B06`, Wokwi runtime, dan Stage 17–18 tetap **PENDING / NOT RUN**.
- Parameter `SortingPolicy` (termasuk Opsi 1 Aditif `closedAllowanceMs + downstreamClearanceMs` dari `S1 commanded-closed`) berstatus `PROVISIONAL / CALIBRATION_REQUIRED`; `commanded-closed` bukan bukti posisi fisik tertutup dan `TargetBin` bukan bukti landing fisik.
- Firmware produksi tetap **DISARMED**. Stage 10 keseluruhan tetap **PARTIAL**. Source aktif tetap berada pada [code_hardware](../../../../code_hardware/) sesuai SSOT `STD-ARTIFACT-01`.
