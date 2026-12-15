# Final — Pre-Stage 10 baseline recovery

**ACCEPTED · 13 Desember 2026, WIB.** Doni memberi `ACCEPT PRE-STAGE 10 BASELINE RECOVERY`. Baseline Hardware MVP v1, REV D-S v1.2 EC-01. Arsip ini merekam working tree yang diterima setelah koreksi Logger di branch `master`, HEAD `89e05c1a25a2f7be879b9d2321c39224c37d5be2`.

| Isi | Fungsi |
|---|---|
| [Laporan recovery](001-recovery-report.md) | Reproduksi kompilasi Logger, koreksi satu token, rekonsiliasi semantik GateActuator.hpp dan hasil verifikasi aktual |
| [Analisis timing](002-timing-feasibility.md) | Asumsi, risiko residual dan skenario verifikasi yang diteruskan ke Stage 10 |
| [Evidence](evidence/) | Source sebelum perbaikan, diff, pembanding GateActuator terautentikasi, manifest awal, probe dan log hasil |
| [Checksum source](source.sha256) | SHA-256 Logger.hpp dan GateActuator.hpp pada saat pengarsipan. Periksa dari root repository |
| [Checksum snapshot](SHA256SUMS) dan [manifest asli](accepted-content.sha256) | Periksa snapshot dari folder ini. Periksa manifest asli terhadap folder recovery induk |

Source aktif tetap pada [Logger.hpp](../../../../code_hardware/include/utils/Logger.hpp) dan [GateActuator.hpp](../../../../code_hardware/include/hardware/GateActuator.hpp). Laporan asli berada di [recovery](../001-recovery-report.md) dan [catatan timing](../002-timing-feasibility.md). Salinan kedua Markdown hanya menyesuaikan tautan lintas direktori untuk kedalaman `final/`. File evidence disalin byte-for-byte. Jalankan ulang [probe Logger dari direktori recovery](../evidence/check_logger.py) karena script aslinya menentukan root workspace berdasarkan posisi file tersebut.

Verifikasi yang diterima mencakup 151/151 native, 151/151 ASan/UBSan, 23/23 subset actuator, 2/2 probe Logger, serta 9/9 build ESP32 produksi dan smoke. Header GateActuator kerja berbeda whitespace dari pembanding historis dan memiliki token C++ yang sama. [Verifikasi integritas](evidence/integrity-output.txt)

Scope arsip adalah recovery lokal. Wokwi dan ESP32 runtime berstatus `NOT RUN`. Timing target, Stage 5B, Stage 8B, perilaku servo fisik, dan keselamatan sistem saat diaktifkan berada pada gate lanjutan. Lacak status terbaru melalui [indeks artifact](../../../README.md).
