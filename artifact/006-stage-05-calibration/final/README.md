# Stage 5A — Snapshot final yang diterima

Doni menetapkan gate bersyarat pada 12 Desember 2026 WIB. Setelah pemeriksaan lokal, gate menutup Stage 5A sebagai **`ACCEPT STAGE 5A LOCAL IMPLEMENTATION AND VERIFICATION`**. Baseline hardware tetap **MVP v1 · REV D-S v1.2 EC-01**. [Catatan acceptance](../007-acceptance-and-archive.md) · [PROJECT_BASELINE.md](../../../PROJECT_BASELINE.md)

| Lingkup | Status |
|---|---|
| Stage 1–4 | LOCAL ACCEPTED / PARTIAL |
| Wokwi Assembly dan Visual Refinement | STATIC ACCEPTED dan ACCEPTED |
| Stage 5A | LOCAL ACCEPTED |
| Stage 5 | PARTIAL |
| Stage 5B | PENDING_PHYSICAL_VALIDATION |
| Wokwi runtime | NOT RUN |
| Stage 6 | NOT STARTED |

## Isi arsip

| Deliverable | Fungsi dan sumber |
|---|---|
| [Laporan implementasi](implementation-report.md) | Salinan laporan implementasi dengan tautan relatif yang disesuaikan dan penanda status historis. [Laporan asli](../004-implementation-report.md) |
| [Matriks requirement dan hasil aktual](requirements-and-tests.md) | 39 skenario awal, ditambah S12. Status software, build, statis, Wokwi dan fisik dicatat terpisah. [Rencana](../002-verification-matrices.md) · [Matriks implementasi](../005-verification-results.md) |
| [Bukti native](evidence/native.txt), [build](evidence/build.txt), [sanitizer](evidence/sanitizer.txt), [mutasi](evidence/mutation.txt), [statis](evidence/static.txt) | Output dan status gate. Bukti build berasal dari eksekusi implementasi dengan source dan konfigurasi produksi yang sama. [Bukti implementasi asli](../evidence/verification-output.txt) · [Skrip mutasi](../evidence/replay_mutations.py) |
| [Manifest source](source.sha256) | Referensi SHA-256 untuk source aktif, konfigurasi dan input tes/gate yang diarsipkan. [Source lengkap untuk code review](../006-source-review.md) |
| [Protokol empiris Stage 5B](empirical-protocol.md) | Salinan kerja protokol awal dengan klarifikasi risiko echo, pemisahan buah dan ruang kosong, serta status penutupan 5A. [Protokol historis](../003-empirical-protocol.md) |
| [Sessions](templates/sessions.csv), [Fruit truth](templates/fruit_truth.csv), [Batches](templates/batches.csv), [Sensor samples](templates/sensor_samples.csv), [Motion and events](templates/motion_and_events.csv) | Lima templat CSV dengan header saja. Field dan unit diambil dari protokol empiris. |
| [Parameter kalibrasi fisik tertunda](physical-calibration-pending.md) | Daftar nilai nominal dan bukti yang masih harus dikumpulkan. |
| [Checksum arsip](SHA256SUMS) | Verifikasi integritas file snapshot. |

## Hasil dan verifikasi snapshot

- Native biasa **85/85**, termasuk 59 baseline dan 26 fungsi Unity Stage 5A. Build ESP32/smoke **7/7** pada implementasi Stage 5A.
- ASan dan UBSan **85/85** pada keenam suite native. Coverage terbatas pada jalur host terinstrumentasi yang dieksekusi.
- **13/13** varian mutasi rencana terdeteksi. Kedua mutasi pembanding batas chamber tambahan juga gagal pada assertion yang ditargetkan.
- Tautan lokal, kelengkapan ID skenario, lima CSV kosong, hash source utama dan hash file arsip diverifikasi. Untuk pengecekan snapshot gunakan `sha256sum -c SHA256SUMS` dari folder ini. Untuk memeriksa source aktif gunakan `sha256sum -c artifact/006-stage-05-calibration/final/source.sha256` dari root repository. Perubahan source di masa mendatang dapat membuat verifikasi source aktif berbeda dari snapshot yang diterima.

Source utama tetap berada di direktori pemiliknya. Preview atau model native tidak membuktikan sinkronisasi eksposur fisik, kestabilan echo, hasil kalibrasi, kinerja aktuator, atau kelayakan catu daya. Runtime Wokwi masih menunggu token. Stage 5B menunggu izin fisik terpisah. [STD-ARTIFACT-01](../../../PROJECT_BASELINE.md#10-standar-pengarsipan-deliverable)
