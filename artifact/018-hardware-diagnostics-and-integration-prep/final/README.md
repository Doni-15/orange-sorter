# Orange Sorter (`018`) — Full Software Integration & Interactive Hardware Diagnostics: Accepted Final Snapshot (`final/`)

- **Status Paket `018`:** **`FULL SOFTWARE INTEGRATION & DEPLOYMENT READINESS — LOCAL ACCEPTED AND ARCHIVED`**
- **Status Keseluruhan Proyek:** **`PARTIAL / PENDING PHYSICAL VALIDATION`**
- **Gates Terkunci:** Production Timing Gate **`OPEN`** · Production Firmware **`DISARMED`** · Kalibrasi **`Provisional`** · Model RF **`ModelNotReady`** · Wokwi Runtime **`NOT RUN`**
- **Waktu Pengarsipan:** `2026-12-14T14:52:00+07:00` (WIB)
- **Baseline Git:** `Doni-15/orange-sorter`, branch `master`, HEAD `89e05c1a25a2f7be879b9d2321c39224c37d5be2`
- **Revisi Diterima:** `18r3` (Independent Read-Only Review Pass 3: **`PASS` — 0 Critical, 0 Important**)
- **Standar Arsip:** `STD-ARTIFACT-01` (`PROJECT_BASELINE.md` §10)

> [!TIP]
> **Operator / Tim Hardware:** Mulai langsung dari **[`START-HERE.md`](START-HERE.md)** untuk panduan langkah demi langkah `1–15` mulai dari preflight kelistrikan, diagnostics Serial `00`–`18` & `12S`, timing, kalibrasi, integrasi RF, hingga Stage 17–18.

---

## 1. Indeks Deliverable Final (`STD-ARTIFACT-01`)

### A. Entry Point, Acceptance & Laporan Review
- **[`START-HERE.md`](START-HERE.md)** — Panduan handoff deployment berurutan (Langkah 1–15, command & path aktual, nol bypass gate)
- **[`005-final-acceptance.md`](005-final-acceptance.md)** — Catatan penerimaan lokal Doni, rekonsiliasi pre-arsip `18r3`, final limitations, dan freeze scope
- **[`004-local-implementation-and-review.md`](004-local-implementation-and-review.md)** — Laporan implementasi final, disposition lengkap Pass 1 (`19/19`) & Pass 2 (`6/6`), konfirmasi Pass 3 (`0` Critical / `0` Important), dan matriks `G01–G17`
- **[`003-review-pass1-and-remediation-plan.md`](003-review-pass1-and-remediation-plan.md)** — Rekaman Independent Review Pass 1 & rencana remediasi TDD yang disetujui
- **[`002-deployment-readiness-and-operator-guide.md`](002-deployment-readiness-and-operator-guide.md)** — Panduan deployment, daftar menu diagnostik `00`–`18` & `12S`, troubleshooting `Failure Reason`, electrical preflight, empirical verification checklist, & `G01–G17`
- **[`000-checkpoint.md`](000-checkpoint.md)** — Checkpoint persisten & Rulings Ledger Pass 1–3

### B. Firmware Binaries & Provenance (`binaries/`)
- **[`binaries/build-provenance.md`](binaries/build-provenance.md)** — Konfigurasi PlatformIO, versi toolchain & 6 library terkunci, ukuran RAM/Flash, SHA-256 biner, dan cara rebuild standalone
- `binaries/esp32doit-devkit-v1/firmware.{elf,bin}` — Production firmware terintegrasi penuh (boot `DISARMED`, `11/11` modul inti, `0/7` simbol diagnostik, baseline tanpa kredensial)
- `binaries/hardware_diagnostics/firmware.{elf,bin}` — Interactive Hardware Diagnostics firmware (`STD-DIAG-01`, menu `00`–`18` & `12S`, baseline tanpa kredensial)
- `binaries/timing_14_blynk/firmware.{elf,bin}` — Isolated WiFi/NTP/Blynk vendor-header timing fixture (baseline tanpa kredensial)
- `binaries/timing_10a/firmware.{elf,bin}` — Isolated Option A cooperative acquisition timing fixture

### C. Complete Reproducible Source Snapshot (`source/`)
- `source/code_hardware/` — Snapshot lengkap **164 file** (`platformio.ini`, `include/`, `src/`, `test/`, `scripts/`, `docs/11-requirements-traceability.md`) yang cocok **164/164** terhadap [`evidence/18r3-source.sha256`](evidence/18r3-source.sha256). Dapat di-build ulang langsung tanpa scratch directory maupun sesi AGY (`Secrets.hpp` tidak disertakan).

### D. Final Verification Evidence `18r3` (`evidence/`)
- [`evidence/18r3-native.txt`](evidence/18r3-native.txt) — `353/353 PASS` full native regression (`23/23` suite)
- [`evidence/18r3-sanitizer.txt`](evidence/18r3-sanitizer.txt) — `353/353 PASS` ASan/UBSan (`-Wall -Wextra -Werror -Wshadow`, `0` leaks, `0` UB)
- [`evidence/18r3-mutations.txt`](evidence/18r3-mutations.txt) & [`evidence/check-18r3-mutations.py`](evidence/check-18r3-mutations.py) — `45/45` targeted mutations detected (`0` survivors, `0` errors)
- [`evidence/18r3-build.txt`](evidence/18r3-build.txt) — `12/12` ESP32 target builds `SUCCESS`, `0` project warnings
- [`evidence/18r3-integrity.txt`](evidence/18r3-integrity.txt) — Audit Xtensa permanen (`9/9` zero-heap `.o`, `BOUNDED_TLS_SOCKET_TIMEOUT_RELOC_OK 2/2`, `11/11` prod ELF, `0/7` diag leak, `14/14` Xtensa `sizeof`, `15/15` historical archives OK, `NO_SECRETS_TRACKED_OR_PRESENT_OK`)
- [`evidence/18r3-scripts-tests.txt`](evidence/18r3-scripts-tests.txt) — `22/22` Python tooling tests (`15/15` + `7/7`, standar & `-O`)
- [`evidence/18r3-ino-compile-check.txt`](evidence/18r3-ino-compile-check.txt) — `28/28` per-unit Xtensa `-c` compile-check bundel `.ino` (`0` errors, `0` warnings)
- [`evidence/18r3-ino-full-link-check.txt`](evidence/18r3-ino-full-link-check.txt) — Full Xtensa ELF/BIN link verification bundel `.ino` di `/tmp` via PlatformIO `.ino` converter (`RAM 77,772 B`, `Flash 1,142,425 B`, `0` diagnostic leaks)
- [`evidence/18r3-source.sha256`](evidence/18r3-source.sha256), [`evidence/18r3-binaries.sha256`](evidence/18r3-binaries.sha256), [`evidence/18r3-evidence.sha256`](evidence/18r3-evidence.sha256) — Manifest SHA-256 revisi `18r3`

### E. Self-Contained Guides, Checklists & Empirical Protocols (`guides/`)
- [`guides/Secrets.hpp.example`](guides/Secrets.hpp.example) — Template kredensial lokal gitignored
- [`guides/wiring-guide.md`](guides/wiring-guide.md) — Panduan wiring pin-by-pin terkunci (`19/19` BOM)
- [`guides/calibration-empirical-protocol.md`](guides/calibration-empirical-protocol.md) & `guides/calibration-templates/` (5 CSV templates) — Protokol kalibrasi fisik `Stage 5B`
- [`guides/rf-model-integration-guide.md`](guides/rf-model-integration-guide.md) & [`guides/ai-team-handoff.md`](guides/ai-team-handoff.md) — Kontrak & handoff model RF aktual `Stage 8B`
- [`guides/blynk-dashboard-configuration-guide.md`](guides/blynk-dashboard-configuration-guide.md) — Konfigurasi Template, Datastream `V0–V14`, & widget Blynk
- [`guides/empirical-protocol-stage10a-timing.md`](guides/empirical-protocol-stage10a-timing.md) — Prosedur fixture Option A `timing_10a`
- [`guides/empirical-protocol-stage13-wifi-ntp.md`](guides/empirical-protocol-stage13-wifi-ntp.md), [`guides/empirical-protocol-stage14-blynk.md`](guides/empirical-protocol-stage14-blynk.md), [`guides/empirical-protocol-stage15-offline.md`](guides/empirical-protocol-stage15-offline.md), [`guides/empirical-protocol-stage16-fault-jam.md`](guides/empirical-protocol-stage16-fault-jam.md) — Protokol kualifikasi empiris ESP32 Stages 13–16
- [`guides/001-diagnostics-and-integration-plan.md`](guides/001-diagnostics-and-integration-plan.md) — Gap Inventory `G01–G17` & matriks keputusan arsitektur

### F. Single-Source Arduino IDE `.ino` Export (`arduino-ino/`)
- [`arduino-ino/OrangeSorter/OrangeSorter.ino`](arduino-ino/OrangeSorter/OrangeSorter.ino) + `src/**` + [`arduino-ino/OrangeSorter/LIBRARIES_REQUIRED.txt`](arduino-ino/OrangeSorter/LIBRARIES_REQUIRED.txt) + [`arduino-ino/OrangeSorter/README_COMPILE.txt`](arduino-ino/OrangeSorter/README_COMPILE.txt) + [`arduino-ino/OrangeSorter/EXPORT_SHA256SUMS.txt`](arduino-ino/OrangeSorter/EXPORT_SHA256SUMS.txt) (**77/77** file terverifikasi, `0` file `diagnostics/`, `0` `Secrets.hpp`).

### G. Archive Integrity
- **[`SHA256SUMS`](SHA256SUMS)** — Checksum SHA-256 seluruh file di dalam `final/` (`sha256sum -c SHA256SUMS`).

---

## 2. Final Limitations (Eksplisit & Jujur)

1. **Production Flash Usage `87.2%` (`1,142,425 B / 1,310,720 B`):** Sisa ruang Flash `168,295 B`; pertumbuhan ukuran model RF Stage 8B harus dipantau terhadap partisi default.
2. **Actual RF Model Belum Terintegrasi:** `RandomForestClassifier` produksi terkunci `ModelNotReady` hingga Stage 8B selesai dengan paritas 100% pada golden vectors.
3. **Runtime Heap, Stack, dan Timing Belum Terverifikasi Secara Fisik:** Nilai heap dinamis `WiFi`/`mbedTLS`/`Blynk`, stack high-water mark (`loopTask`, `os_net_c0`), serta timing Option A & OLED 1-tx/slot tetap `PENDING_PHYSICAL_VALIDATION`.
4. **Wokwi Runtime `NOT RUN`:** Tidak dieksekusi karena `WOKWI_CLI_TOKEN` tidak tersedia secara lokal.
5. **Live Blynk Belum Diverifikasi:** Pengujian dashboard cloud aktual & `V4` remote control menunggu isolated test device fisik.
6. **Calibration Values Masih Memerlukan Validasi Fisik (`Stage 5B`):** Profil produksi masih `CalibrationOrigin::Provisional`.
7. **Baseline Binaries Tanpa Kredensial:** Seluruh `.elf`/`.bin` dalam `binaries/` dibangun tanpa `Secrets.hpp`; konfigurasi WiFi/Blynk aktual, Stage 5B, dan Stage 8B memerlukan rebuild.
8. **Batas Verifikasi Arduino `.ino`:** Per-unit compile-check (`28/28`) dan full Xtensa ELF/BIN link via PlatformIO `.ino` converter lokal (`evidence/18r3-ino-full-link-check.txt`) telah lulus; namun `arduino-cli` tidak terpasang di host ini sehingga full Arduino IDE GUI/`arduino-cli` build & runtime acceptance tetap dicatat **`PENDING`**.
