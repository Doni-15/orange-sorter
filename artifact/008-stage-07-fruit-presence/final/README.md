# Stage 7 — Snapshot final yang diterima

**ACCEPT STAGE 7 LOCAL IMPLEMENTATION AND VERIFICATION** pada 13 Desember 2026 WIB. Status **LOCAL ACCEPTED / PARTIAL**. Hardware Baseline **MVP v1 · REV D-S v1.2 EC-01**. [Catatan acceptance](../007-acceptance-and-archive.md) · [Baseline](../../../PROJECT_BASELINE.md)

| Isi | Fungsi dan sumber |
|---|---|
| [Laporan implementasi](implementation-report.md) | Kontrak, file dan keputusan saat Stage 7 diimplementasikan. [Laporan historis](../004-implementation-report.md) |
| [Keterlacakan dan matriks aktual](requirements-and-tests.md) | 37 skenario lokal PASS dan 5 skenario bench tertunda. [Matriks asli](../005-verification-results.md) |
| [Source lengkap](source-review.md) · [SHA-256 source](source.sha256) | Referensi empat file implementasi dan manifest 18 source/input konfigurasi serta test. Source aktif tetap di `code_hardware/`. |
| [Native dan sequence](evidence/native-output.txt) · [ASan/UBSan](evidence/sanitizer-output.txt) · [Build ESP32](evidence/build-output.txt) | Evidence historis 125/125 native dan 125/125 sanitizer, 2/2 build. |
| [Mutasi](evidence/mutation-output.txt) · [Replay awal](evidence/mutation-first-pass.txt) · [Pemeriksaan statis](evidence/static-output.txt) | 24/24 terdeteksi pada replay terakhir. Replay awal menjelaskan coverage gap yang ditutup. [Skrip mutasi](../evidence/replay_mutations.py) |
| [Replay tambahan ASan/UBSan](evidence/extended-sequence-output.txt) | 37.324 jejak exhaustive dan 20 × 10.000 langkah acak dengan seed `0xEC010007`. Produksi source sama. Hanya panjang jejak test dalam salinan sementara yang diubah. [Skrip replay](../evidence/replay_extended_sequences.py) |
| [Protokol empiris](empirical-protocol.md) | Prosedur bench B01–B05. [Protokol asli](../003-empirical-protocol.md) |
| [Checksum arsip](SHA256SUMS) | Verifikasi semua file snapshot yang terdaftar. |

Tujuh file bukti disalin byte-identik. Tautan pada dokumen historis disesuaikan dengan lokasi arsip. Jalankan `sha256sum -c SHA256SUMS` dari folder ini. Dari root repository, jalankan `sha256sum -c artifact/008-stage-07-fruit-presence/final/source.sha256` untuk membandingkan source aktif dengan referensi ketika diterima.

Stage 5B dan pengujian fisik Stage 7 **PENDING_PHYSICAL_VALIDATION**. Wokwi runtime **NOT RUN**. Identitas, jumlah dan kesamaan objek antarsensor belum diketahui. Exit membuktikan observasi chamber kosong sesuai kontrak fixture, sementara landing fisik tetap perlu bukti lain. Wiring aplikasi, hak release dan scheduling ESP32 tetap gate Stage 10. [STD-ARTIFACT-01](../../../PROJECT_BASELINE.md#10-standar-pengarsipan-deliverable)
