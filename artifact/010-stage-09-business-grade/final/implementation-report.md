# Stage 9 — Implementasi Classification & Business Grade Pipeline

> Snapshot historis. Penerimaan lokal dan pemeriksaan source tercatat pada [README final](README.md).

13 Desember 2026 WIB · Codex · **READY FOR REVIEW / PARTIAL**. Doni memberi `APPROVE STAGE 9`. Working tree `master`, HEAD `89e05c1a25a2f7be879b9d2321c39224c37d5be2`. Perubahan lokal Stage 1–8A dipertahankan. [Rencana yang disetujui](../001-plan.md) · [Baseline](../../../PROJECT_BASELINE.md) · [Gate Stage 8A](../../009-stage-08-classification/final/README.md)

## Implementasi

`mapSortingDecision` mengembalikan satu `RoutingDecision` by value, tanpa menulis ke `ClassificationResult`. Fungsi memeriksa flag valid dan dua kategori. Maturity yang sah menentukan W1/W2/W3. Size yang sah menentukan subgrade hanya untuk Matang. Mentah dan SetengahMatang memperoleh NotApplicable untuk semua ukuran sah. Flag false, Unknown dan enum tak bernama menghasilkan None/Unknown. Stage 9 mengabaikan bin dan grade yang sudah tersimpan pada input. [Mapper](../../../code_hardware/src/classification/SortingDecision.cpp)

Setiap hasil membawa pointer versi model dan salinan provenance dari panggilan saat ini, termasuk ketika ditolak untuk diagnosis. Kategori sumber dan `ClassificationResult.valid` dipertahankan. `isRoutable()` pada hasil mapper menunjukkan bahwa tabel bisnis memberi tujuan logis. Caller tetap bertanggung jawab memasangkan provenance dengan klasifikasi attempt yang sama dan mempertahankan lifetime version string. Keputusan ini tidak berisi bukti freshness, readiness fisik, izin aktuasi, posisi servo, release atau landing. [Kontrak hasil](../../../code_hardware/include/classification/SortingDecision.hpp)

| File | Perubahan |
|---|---|
| [SortingDecision.hpp](../../../code_hardware/include/classification/SortingDecision.hpp) | Value type hasil, contract metadata dan signature mapper. |
| [SortingDecision.cpp](../../../code_hardware/src/classification/SortingDecision.cpp) | Pemilik tunggal aturan bin dan grade, dengan jalur invalid yang gagal aman. |
| [test_sorting_decision/test_main.cpp](../../../code_hardware/test/native/test_sorting_decision/test_main.cpp) | Enam tes Unity. Oracle literal sembilan baris, exhaustive enum, sweep stale fields, recovery, copy/assignment dan metadata. |
| [Indeks artifact](../../README.md) · [Requirements traceability](../../../code_hardware/docs/11-requirements-traceability.md) | Status dan tautan implementasi Stage 9. |

Filter native dan ESP32 yang tersedia sudah mencakup source classifier. Stage 9 tidak mengedit konfigurasi build, dependency, BOM, GPIO, topologi, OpenGL, desain mekanik, model hasil lama atau source Stage 1–8A. Saat verifikasi akhir muncul perubahan format eksternal pada beberapa deklarasi header di working tree. Isi non-whitespace tiap file cocok dengan baseline sebelum Stage 9. Perubahan dipertahankan, arsip Stage 8A tetap identik, dan regresi/build dijalankan ulang pada tree terkini. [Selisih dan checksum](../evidence/external-format-check.txt) Mapper tidak terhubung ke entry point firmware, tracker, sensor, classifier backend, actuator, counter, cloud atau logger. Stage 9 source dan tes lengkap tersedia untuk review. [Snapshot source](source-review.md)

## Verifikasi aktual

Commands dijalankan dari root. Bukti build, host dan fisik dipisahkan.

| Domain | Command | Hasil |
|---|---|---|
| Baseline sebelum edit | `pio test --project-dir code_hardware -e native` dan `bash code_hardware/scripts/verify_native_sanitizers.sh` | **145/145** keduanya, exit 0. [Native](../evidence/baseline-native.txt) · [ASan/UBSan](../evidence/baseline-sanitizer.txt) |
| TDD terarah | `pio test --project-dir code_hardware -e native -f native/test_sorting_decision -v` | Stub non-routable gagal pada enam assertion perilaku. Contoh m=0/s=0/valid=1 mengharapkan W1/NotApplicable, tetapi stub memberi None/Unknown. Runner melaporkan SIGABRT setelah summary RED. Implementasi aktual lulus **6/6**, exit 0. [RED](../evidence/tdd-red.txt) · [GREEN](../evidence/tdd-green.txt) |
| Full regression | `pio test --project-dir code_hardware -e native -v` dan `bash code_hardware/scripts/verify_native_sanitizers.sh -v` | **151/151** keduanya, exit 0. 145 baseline dan enam tes Stage 9. Sanitizer hanya mencakup jalur host yang dieksekusi. [Native](evidence/native-output.txt) · [ASan/UBSan](evidence/sanitizer-output.txt) |
| Exhaustive oracle | Di dalam tes Unity pada kedua runner | **131.072** kombinasi, **9 routable**, **131.063 rejected**, tanpa counterexample pada source aktif. Dari rejected, 65.536 flag false dan 65.527 flag true. Nama enum di-cast melalui underlying `int8_t` dari counter `int` yang in range. Per input diperiksa exact route, grade, routability, metadata, kategori dan field sumber. [Oracle native](evidence/native-output.txt) · [Oracle instrumentasi](evidence/sanitizer-output.txt) |
| Field lama dan metadata | Di dalam tes Unity pada kedua runner | Seluruh **65.536** pasangan representasi bin/grade lama pada 13 partisi kategori menghasilkan **851.968** cek tambahan. 180 partisi menguji version, profile ID, origin dan flag. Keduanya tidak mengklaim exhaustive seluruh struktur. [Matriks aktual](requirements-and-tests.md) |
| Mutasi | `python -u artifact/010-stage-09-business-grade/evidence/replay_mutations.py` | Kontrol 6/6, **27/27 non-ekuivalen terdeteksi**, satu ekuivalen. Hash aktif tetap, exit 0. [Log dan counterexample varian](evidence/mutation-output.txt) · [Replay](../evidence/replay_mutations.py) |
| Build ESP32 | `pio run --project-dir code_hardware -e esp32doit-devkit-v1` | **1/1** dan object mapper terkompilasi, exit 0. Warning unused variable berasal dari ESP32Servo terpin. Tidak ada smoke target terdampak karena filter dan entry point smoke tidak memasukkan mapper. [Build](evidence/build-output.txt) |
| Statis dan keterlacakan | `git diff --check`, source manifest, pemeriksaan Xtensa `nm` pada object dan ELF, serta pemeriksaan tautan dan status | Arsip Stage 8A cocok. Pemeriksaan hash source Stage 8A mendeteksi selisih format eksternal, lalu membandingkan setiap file terkait dengan source sebelum Stage 9. Object mapper tidak memiliki undefined symbol dan ELF tidak memuat mapper yang belum dipanggil. Dua belas skenario lokal PASS dan G03 menunggu prasyarat. [Statis](evidence/static-output.txt) · [SHA-256 source](source.sha256) |
| Wokwi dan fisik | — | Wokwi **NOT RUN**. Tidak ada flashing atau bench. |

Superpowers `using-superpowers`, `executing-plans`, `test-driven-development`, `requesting-code-review` dan `verification-before-completion` diterapkan manual. Review independen read-only tidak menemukan defect dalam scope implementasi atau masalah pada oracle. Working tree tetap dipakai sesuai SOP tanpa worktree baru, commit atau push.

### Mutasi dan counterexamples

Varian U01–U09 menguji seluruh pertukaran bin dan grade, konversi Unknown/invalid, bypass flag atau conjunct kategori, routing akibat ukuran, stale injection, dan kehilangan metadata. U06c mengganti predicate Matang dengan predicate W3 untuk pemilihan grade. Varian ini ekuivalen pada implementasi kini karena W3 muncul hanya untuk Matang setelah kedua kategori valid dan jalur reject identik. Tidak ada survivor non-ekuivalen. Contoh counterexample varian U09b adalah maturity −128, size −128, flag true. Hasil yang diharapkan None/Unknown, tetapi varian memunculkan W1. Log juga menyimpan exact input dan output setiap assertion yang gagal. [Mutasi](evidence/mutation-output.txt)

## Prasyarat, residual dan handoff

Stage 8B **BLOCKED BY PREREQUISITES** dan Stage 5B **PENDING_PHYSICAL_VALIDATION**. Gate penuh membutuhkan threshold empiris, RF aktual, konfirmasi AI, parity golden vectors dan split dataset yang terpisah. Mapper menerima kategori sintetis untuk pengujian logis. Integrasi Stage 10 tetap harus membuktikan scheduling, sensor ownership, latency, interlock dan otorisasi fisik. Hasil native tidak mengukur timing target atau perilaku mekanis.

Stage 9 tetap **PARTIAL** dan siap direview. Pekerjaan berikutnya adalah review/acceptance lokal Stage 9. Folder `final/` menunggu acceptance sesuai STD-ARTIFACT-01. Stage 10 belum dimulai.
