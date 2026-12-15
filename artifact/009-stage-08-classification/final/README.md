# Stage 8A — Snapshot final yang diterima

**ACCEPT STAGE 8A LOCAL IMPLEMENTATION AND VERIFICATION**, 13 Desember 2026 WIB. Stage 8A **LOCAL ACCEPTED**, Stage 8 **PARTIAL**. Hardware Baseline **MVP v1 · REV D-S v1.2 EC-01**. [Catatan gate](../006-acceptance-and-archive.md) · [Baseline](../../../PROJECT_BASELINE.md)

| Isi | Fungsi dan sumber |
|---|---|
| [Laporan implementasi](implementation-report.md) | Implementation, verifikasi, Stage 8B blockers dan residual. [Riwayat](../003-implementation-report.md) |
| [Matriks aktual dan keterlacakan](requirements-and-tests.md) | 29 skenario lokal lulus dan enam skenario 8B belum dijalankan. [Riwayat](../004-verification-results.md) |
| [Source lengkap](source-review.md) · [SHA-256 source](source.sha256) | Source untuk review dan manifest 21 input. Source utama tetap di `code_hardware/`. |
| [Native dan randomized oracle](evidence/native-output.txt) · [ASan/UBSan](evidence/sanitizer-output.txt) | 145/145 pada keduanya. 12.000 kasus dan 24.000 oracle checks pada seed `0xEC010008`. |
| [Mutasi](evidence/mutation-output.txt) · [Build ESP32](evidence/build-output.txt) · [Statis](evidence/static-output.txt) | 30/30 non-ekuivalen terdeteksi, M04b ekuivalen, dan satu build produksi sukses. [Skrip mutasi](../evidence/replay_mutations.py) |
| [Isolasi implementasi](evidence/isolation-output.txt) · [Isolasi saat gate](evidence/acceptance-isolation.txt) | Bukti ELF/object, fail-closed probe dan compile guard. [Skrip isolasi](../evidence/check_production_isolation.py) |
| [Handoff tim AI](ai-team-handoff.md) | Snapshot permintaan paket model dan golden vectors. Status tetap menunggu sign-off. [Dokumen pemilik](../../../code_hardware/docs/07-model-integration.md) |
| [Checksum arsip](SHA256SUMS) | Integritas seluruh file snapshot yang terdaftar. |

Salinan log di arsip byte-identik dan tautan pada dokumen snapshot disesuaikan. Jalankan `sha256sum -c SHA256SUMS` dari folder ini. Untuk menguji source aktif dari root repository gunakan `sha256sum -c artifact/009-stage-08-classification/final/source.sha256`. Perubahan build filter tahap berikutnya akan mengubah hash konfigurasi aktif.

RF produksi tetap `ModelNotReady`. Threshold empiris, profil fisik, schema dan export RF aktual, exact prediction parity, resource measurement dan dataset split tetap gate Stage 8B. Wokwi runtime **NOT RUN**, Stage 5B **PENDING_PHYSICAL_VALIDATION**. Penerimaan lokal ini tidak mengizinkan aktuasi. [STD-ARTIFACT-01](../../../PROJECT_BASELINE.md#10-standar-pengarsipan-deliverable)
