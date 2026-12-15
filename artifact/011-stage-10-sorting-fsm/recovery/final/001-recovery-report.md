# Pre-Stage 10 — Targeted baseline recovery

**13 Desember 2026, WIB · Codex · READY FOR REVIEW.** Doni memberi `AUTHORIZE TARGETED BASELINE RECOVERY`. Arsitektur kooperatif Stage 10 diterima secara prinsip. Implementasi production Stage 10 masih `NOT STARTED` dan rencana tetap `AWAITING_APPROVAL`. [Rencana integrasi](../../001-integration-plan.md) · [Review timing](002-timing-feasibility.md)

## Baseline dan cakupan

- Repository `Doni-15/orange-sorter`, branch `master`, HEAD `89e05c1a25a2f7be879b9d2321c39224c37d5be2`. Working tree awal dan akhir memuat source stage yang sudah diterima serta perubahan lokal pengguna. Manifest awal mengikat source, test, konfigurasi dan arsip yang diperiksa. Perubahan format lokal dipertahankan. [Manifest sebelum recovery](evidence/before.sha256)
- Sumber keputusan adalah AGENTS.md, PROJECT_BASELINE.md, Stage 4 dan Stage 9, serta rencana Stage 10. Pemeriksaan teknis memakai source Logger, actuator dan shim, entry point firmware, driver hardware, acquisition/tracker, manifest PlatformIO, serta source Arduino-ESP32 dan library yang terpasang. Superpowers `systematic-debugging` untuk reproduksi, `test-driven-development` untuk RED/GREEN, dan `verification-before-completion` untuk gate diterapkan manual dari `superpowers-main/skills/`.
- Perubahan source dibatasi pada satu token di [Logger.hpp](../../../../code_hardware/include/utils/Logger.hpp). Perubahan lainnya adalah laporan dan evidence recovery, [indeks artifact](../../../README.md), dan [matriks keterlacakan](../../../../code_hardware/docs/11-requirements-traceability.md). Tidak ada perubahan terhadap driver, konfigurasi build, GPIO, BOM 19/19, topologi, desain mekanik, OpenGL atau dependency. Arsip Stage 9 tetap `LOCAL ACCEPTED / PARTIAL`. [Penerimaan Stage 9](../../../010-stage-09-business-grade/final/README.md)

## Logger — reproduksi, root cause dan perbaikan

1. RED. Dari root, `printf '#include "utils/Logger.hpp"\n' | g++ -std=c++17 -Icode_hardware/include -x c++ -fsyntax-only -` keluar 1. Compiler melaporkan `zlevelLabel` tidak dideklarasikan pada baris 57. Fungsi yang benar didefinisikan sebagai `levelLabel` pada baris 64 dan sudah dipanggil cabang Arduino. Referensi HEAD juga memakai `levelLabel` pada kedua cabang. Dampaknya adalah kegagalan compile host untuk translation unit yang menyertakan Logger. [RED aktual](evidence/logger-red.txt) · [Source sebelum fix](evidence/Logger.before.hpp.txt)
2. GREEN. Satu pemanggilan di cabang host dikoreksi menjadi `levelLabel(level)`. Format, filter log level, API, dan cabang Arduino tetap sama. [Diff terhadap working tree awal](evidence/logger.diff)
3. Regresi terarah. Probe mengompilasi header lama dan menuntut kegagalan dengan diagnostik simbol yang sama. Ia mengompilasi header hasil perbaikan dengan `-Wall -Wextra -Werror`, menjalankan native dan cabang Arduino melalui shim host, serta mencocokkan byte format keluaran, tag default, substitusi angka, filter None/Debug dan prefix waktu Arduino. Ini menambah dua probe terpisah dan nol kasus Unity. Replay terhadap typo asli sudah membuktikan deteksi regresi ini. Tidak ada perilaku baru yang memerlukan mutasi tambahan. [Probe](evidence/check_logger.py) · [Hasil](evidence/logger-probes.txt)

## GateActuator.hpp — rekonsiliasi read-only

Pembanding Stage 4 menjelaskan inisialisasi gate ke closed, state busy selama penutupan, slew satu langkah terjadwal, serta posisi yang dilaporkan sebagai command. Git HEAD adalah titik awal Phase 0 sehingga pembanding byte saat ini berasal dari manifest kerja Stage 8/9. Arsip Stage 9 mencatat kendala mendapatkan file pembanding. Recovery merekonstruksi kandidat dari header kerja dengan variasi indentasi dan baris kosong di memori, lalu mencocokkan hasil terhadap SHA-256 yang sudah dicatat di manifest Stage 8/9. File asli tidak disentuh. [Stage 4](../../../004-stage-04-actuators/002-implementation-report.md) · [Manifest historis Stage 9](../../../010-stage-09-business-grade/evidence/protected-before.sha256) · [Pembanding terautentikasi](evidence/GateActuator.authenticated-before.hpp.txt)

| Dimensi | Hasil aktual |
|---|---|
| Pembanding historis | SHA-256 `aa956d78338ffe600adba14bb5e5349eb9e350a935d004dde63d32faaf950575`, cocok dengan manifest Stage 8/9 |
| Header kerja | SHA-256 `57938d3018ba7e48bd59aca17938f1b76f6bc5bc1d98d3fbffe4a88367bf33fe`. Hash berbeda dan header ini dipertahankan |
| Whitespace dan komentar | Raw diff berisi indentasi dan baris kosong. `diff -w -B --strip-trailing-cr` keluar 0. Teks komentar sama |
| Token dan kontrak | Token C++ hasil preprocessing native identik, termasuk literal. Deklarasi API, anggota state, enum dan kontrak komentar sama |
| Perilaku yang bisa diperiksa | GateActuator.cpp, SortingActuator.cpp dan ServoMotion.hpp cocok dengan SHA-256 historis. Seluruh 23 kasus actuator lulus. Build ESP32 adalah bukti kompilasi. Posisi fisik, pulse aktual dan respons mekanik tetap perlu bench |
| Batas rekonstruksi | Pembanding berhasil direkonstruksi untuk hash header pada manifest Stage 8/9. Tidak ada klaim bahwa byte header dari setiap revisi Stage 4 dapat dikembalikan atau bahwa working header identik secara byte |

[Raw diff header](evidence/gate-format.diff) · [Hasil SHA-256 dan token](evidence/gate-reconciliation.txt) · [Native actuator](evidence/actuator-output.txt)

## Gate verifikasi aktual

Semua perintah dari root, kecuali verifikasi checksum arsip yang dijalankan dari folder arsip. Ringkasan mencatat eksekusi baru pada working tree setelah fix.

| Domain | Perintah | Aktual dan evidence |
|---|---|---|
| Native | `pio test --project-dir code_hardware -e native -v` | Exit 0, **151/151 PASS**, 151 baseline + 0 test Unity baru. [Log](evidence/native-output.txt) |
| ASan/UBSan | `bash code_hardware/scripts/verify_native_sanitizers.sh -v` | Exit 0, **151/151 PASS** pada suite native kompatibel. Cakupan sanitizer adalah jalur host yang dieksekusi. [Log](evidence/sanitizer-output.txt) |
| Native actuator | `pio test --project-dir code_hardware -e native -f native/test_actuators -v` | Exit 0, **23/23 PASS**, subset dari 151. Meliputi attach/LEDC, slew, limit, detach, recovery, dan isolasi channel. [Log](evidence/actuator-output.txt) |
| Logger | `python3 artifact/011-stage-10-sorting-fsm/recovery/evidence/check_logger.py` | Exit 0, RED lama terdeteksi dan **2/2** probe perilaku lulus. Probe Arduino berjalan pada host. Build ESP32 di bawah mengompilasi implementasi Arduino aktual. [Log](evidence/logger-probes.txt) |
| ESP32 build | `pio run --project-dir code_hardware -e esp32doit-devkit-v1 -e smoke_01_esp32 -e smoke_02_i2c_scan -e smoke_03_tcs34725 -e smoke_04_hcsr04 -e smoke_05_oled -e smoke_06_servo_s1 -e smoke_07_servo_s2 -e smoke_08_integrated` | Exit 0, **9/9 PASS**, 1 produksi + 8 smoke. Compiler melaporkan warning unused variable pada ESP32Servo dalam smoke. [Log](evidence/build-output.txt) |
| Integritas | `sha256sum -c SHA256SUMS` dari arsip final Stage 9, verifikasi manifest sebelum recovery dan tautan recovery | Evidence baru terpisah dari arsip yang telah diterima. [Log pemeriksaan](evidence/integrity-output.txt) · [Checksum recovery](SHA256SUMS) |
| Runtime dan bench | Wokwi, ESP32 runtime, physical bench | Wokwi `NOT RUN`. Runtime ESP32 tidak dijalankan. Physical `PENDING_PHYSICAL_VALIDATION`. Tidak ada upload atau flashing |

## Handoff

Gate lokal pulih. Stage 5B tetap `PENDING_PHYSICAL_VALIDATION`, Stage 8B `BLOCKED BY PREREQUISITES`, dan arming produksi tetap dinonaktifkan. Timing per tick, gap, dan safe recovery pada ESP32 masih membutuhkan bukti target. Langkah berikutnya adalah review recovery dan persetujuan eksplisit atas perubahan integrasi Stage 10. Setelah recovery diterima, arsipkan deliverable korektif menurut STD-ARTIFACT-01.
