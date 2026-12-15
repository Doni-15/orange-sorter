# Stage 5A — Gate acceptance lokal dan arsip

12 Desember 2026 WIB · Codex · `ACCEPT STAGE 5A LOCAL IMPLEMENTATION AND VERIFICATION` menurut gate bersyarat yang diberikan Doni. Stage 5A **LOCAL ACCEPTED**. Stage 5 **PARTIAL**, Stage 5B **PENDING_PHYSICAL_VALIDATION**, Wokwi runtime **NOT RUN**, Stage 6 **NOT STARTED**. [Arsip final](final/README.md)

Pemeriksaan terarah dilakukan pada working tree `master`, HEAD `89e05c1a25a2f7be879b9d2321c39224c37d5be2`. Sumber aktif, laporan implementasi, matriks aktual, jejak mutasi, laporan build dan snapshot source menjadi dasar gate. Pemeriksaan penutupan memakai skill lokal Superpowers `verification-before-completion` secara manual. Tidak ditemukan defect implementasi material yang terbuka.

## Hasil review dan keterlacakan

- Seluruh **39 skenario awal** tercatat pada matriks aktual. C01–C13 memeriksa warna dan referensi, S01–S11 memeriksa ukuran dan recovery, V01–V06 memeriksa verifikasi lintas domain, dan P01–P09 mengacu ke prosedur fisik. S12 adalah regresi tambahan untuk mayoritas echo. Total arsip **40 baris skenario**. **26 tes native Stage 5A** adalah jumlah fungsi Unity. Beberapa fungsi menjalankan puluhan atau ribuan input, sebagian dipakai lintas skenario. Skenario build, statis, acceptance, Wokwi dan fisik dicatat sebagai domain tersendiri. Semua skenario software lokal wajib memiliki bukti. V03 tetap NOT RUN karena token belum tersedia dan P01–P09 tertunda karena memerlukan izin dan hardware nyata. [Matriks final](final/requirements-and-tests.md)
- `readRaw()` menghasilkan count satu bacaan, `readAveraged()` menghasilkan count rata-rata, `calibrateColor()` menghasilkan `CalibratedColor` unitless, dan `ProvisionalFeatureVector` tetap kontrak AI terpisah. Eksposur batch diperiksa lewat state konfigurasi, AEN off/on, validitas sebelum dan sesudah serta batas waktu register terakhir. Model native membedakan frame lama, frame baru dengan count sama dan perubahan frame saat transfer. Bukti bahwa unit fisik mengikuti asumsi tersebut masih di P03. [Source review](006-source-review.md) · [Kontrak classifier](../../code_hardware/include/classification/Classifier.hpp)
- Gate ukuran mempertahankan **minimal tiga dari lima** echo rated dalam jendela inklusif. S02 mencakup 120 permutasi, S11/S12 mencakup jumlah 0–5 echo in-window, pencilan bawah/atas/kedua sisi, dan kasus median valid dengan mayoritas di luar. S03/S06 mencakup jeda ≥61 ms dari akhir ECHO pada panggilan berulang, timeout dan recovery. S01/S09 memeriksa profil dan input invalid. Pemeriksaan batas jendela yang sebelumnya ada pada estimator diperluas ke penghitung mayoritas dalam tes S12. Tiga echo tepat pada masing-masing endpoint diterima. Menggeser batas satu representasi float ke dalam membuat kasus itu ditolak. Dua mutasi sementara yang membuat salah satu pembanding menjadi eksklusif gagal pada assertion. [Driver ukuran](../../code_hardware/src/hardware/SizeSensor.cpp) · [Bukti mutasi](final/evidence/mutation.txt)
- Parameter sintetis berada di fixture native dan build diagnostik. Smoke 04 menerima profil kandidat eksplisit yang dilabeli pada output. Overload produksi tanpa profil mengembalikan hasil invalid tanpa memicu ping. Posisi mounting, daya, repeatability, rentang chamber serta pemisahan echo buah dan ruang kosong membutuhkan data fisik. Protokol final memperjelas pemisahan dua distribusi dan penanganan echo yang tidak stabil. [Protokol empiris final](final/empirical-protocol.md) · [Daftar parameter terbuka](final/physical-calibration-pending.md)

## Bukti gate

| Domain | Hasil dan asal |
|---|---|
| Native | `pio test -e native` dari `code_hardware/`, exit 0, 85/85, termasuk 59 baseline dan 26 Stage 5A. |
| ASan/UBSan | `bash code_hardware/scripts/verify_native_sanitizers.sh -v`, exit 0, seluruh enam suite dan 85/85. Diagnosis `-vvv -f native/test_calibration` menunjukkan flag pada compile dan link, exit 0. |
| Mutasi | `python artifact/006-stage-05-calibration/evidence/replay_mutations.py`, exit 0, 13/13 dari rencana, kontrol 26/26. Dua mutasi batas chamber tambahan masing-masing keluar 1 karena assertion yang ditargetkan. |
| Build | Tujuh build ESP32/smoke sukses dari implementasi Stage 5A. Source produksi, fixture hardware dan manifest terkait cocok dengan snapshot review. Gate menggunakan bukti build itu. |
| Statis | Hash source review dan file terlindungi, struktur CSV, checksum arsip, tautan serta konsistensi matriks diperiksa. |
| Wokwi runtime dan bench | V03 NOT RUN. P01–P09 PENDING_PHYSICAL_VALIDATION. Lint Wokwi dan pemeriksaan topologi tersedia sebagai bukti statis historis. |

STD-TEST-08 memuat ASan dan UBSan untuk modul native yang kompatibel. Script baru menjalankan target native yang sama dalam build directory sementara, dengan leak detection dan kegagalan langsung bila sanitizer melapor. Cakupannya terbatas pada host dan jalur terinstrumentasi yang dieksekusi. ASan/UBSan tidak memberi bukti atas hardware ESP32, timing fisik, perilaku driver vendor pada target atau jalur yang tidak dijalankan. [Standar](../../PROJECT_BASELINE.md#11-standar-cakupan-dan-penerimaan-pengujian) · [Perintah regresi](../../code_hardware/docs/09-testing.md#native-regression-gate)

## Perubahan dan handoff

Perubahan kode terbatas pada subkasus boundary dalam tes ukuran native dan script verifikasi sanitizer. Driver produksi, threshold, konfigurasi build dan dependency, BOM, pin, topologi dan desain mekanik tetap. Laporan dan bukti historis dipertahankan. Snapshot memasukkan copy laporan, matriks final, evidence, referensi source ber-checksum, protokol 5B, lima CSV kosong dan daftar parameter kalibrasi. Source aktif tetap pada direktori pemiliknya.

Pekerjaan berhenti pada acceptance dan pengarsipan lokal. Pelaksanaan protokol 5B membutuhkan izin terpisah. Stage 6 belum dimulai.
