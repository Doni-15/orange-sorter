# Stage 9 — Rencana Classification & Business Grade Pipeline

> **Eksekusi setelah approval** — gunakan Superpowers `executing-plans`, TDD, review independen, dan verifikasi sesuai AGENTS.md.

13 Desember 2026 WIB · Codex · **AWAITING_APPROVAL** · Production implementation **NOT STARTED**. Working tree `master`, HEAD `89e05c1a25a2f7be879b9d2321c39224c37d5be2`. Stage 8A **LOCAL ACCEPTED**, Stage 8 **PARTIAL**. Baseline 145/145 native dan 145/145 ASan/UBSan dari gate 8A. [Stage 8A final](../009-stage-08-classification/final/README.md) · [Aturan proyek](../../AGENTS.md) · [Baseline](../../PROJECT_BASELINE.md)

**Tujuan** — Gunakan dua kategori hasil Stage 8 untuk memilih bin berdasarkan kematangan dan menentukan subgrade tanpa mengubah kategori sumber.

**Arsitektur** — Satu fungsi murni di namespace `classification` mengembalikan keputusan by value. Tabel bisnis memiliki satu pemilik implementasi. API `IClassifier` dan layout model tetap.

**Teknologi** — C++17, Unity native, ESP32 via PlatformIO, serta ASan/UBSan yang tersedia. Ikuti STD-TEST-01–08 dan STD-ARTIFACT-01. Superpowers `using-superpowers`, `writing-plans` dan `verification-before-completion` diterapkan manual. [Roadmap](../../code_hardware/docs/10-development-roadmap.md#stage-9--classification--business-grade-pipeline) · [Kontrak firmware](../../code_hardware/docs/06-firmware-contracts.md#2-size--maturity-business-rule-design-decision-soal-tahap-3) · [Soal PAS](../../1.%20Soal-Proyek-Akhir-Semester-Penyortir-Jeruk-Berbasis-Cloud-FASILKOMTI-USU.docx) · [Testing](../../code_hardware/docs/09-testing.md)

## Scope dan prasyarat

- Kategori sintetis dapat digunakan untuk implementasi dan verifikasi lokal Stage 9 **setelah approval**. Stage 8 complete tetap prasyarat penerimaan penuh. Stage 8B membutuhkan Stage 5B, threshold optik dan ukuran empiris, ekspor model RF aktual, AI team sign-off, preprocessing dan feature schema aktual, dataset terpisah, serta **100% prediction parity** pada golden vectors aktual. [Handoff AI](../009-stage-08-classification/final/ai-team-handoff.md) · [Gate 8B](../009-stage-08-classification/final/requirements-and-tests.md)
- Mapper hanya menerima kategori yang sudah tersedia. Scope ini tidak mencakup classifier, preprocessing, threshold, inference, sensor acquisition, perubahan tracker, counter, logging, Blynk atau konfigurasi kalibrasi. BOM, GPIO, dependency, wiring, OpenGL dan mekanik tetap. Tidak ada bench, flashing atau aktivasi sortir.
- Stage 10 memiliki aktuasi, interlock dan penjadwalan. Single-owner HC-SR04, single-owner I²C, latensi acquisition dan kontrol release tetap gate sebelum integrasi. Hasil mapping belum memberi bukti servo bergerak, chamber exit atau landing fisik. [Gate timing Stage 6](../007-stage-06-measurement-acquisition/final/implementation-report.md#analisis-timing-dan-gate-stage-10) · [Stage 7](../008-stage-07-fruit-presence/final/README.md)

## Keputusan arsitektur dan kontrak

Stage 8A mengisi `ClassificationResult.valid` ketika maturity dan size sah. Rule dan RF mengosongkan hasil saat gagal. `classifyCurrentAttempt` memeriksa status, freshness dan identitas attempt, lalu memvalidasi label, route `None`, grade `Unknown` dan model version. Version ada pada `ClassificationResult`. Calibration provenance ada pada `FruitMeasurement`, termasuk saat disalin ke `SortingRecord`. [Admission](../../code_hardware/src/application/ClassificationAdmission.cpp) · [IClassifier](../../code_hardware/include/classification/Classifier.hpp) · [ClassificationResult](../../code_hardware/include/models/ClassificationResult.hpp) · [FruitMeasurement](../../code_hardware/include/models/FruitMeasurement.hpp) · [SortingRecord](../../code_hardware/include/models/SortingRecord.hpp)

**Usulan API** — `[[nodiscard]] RoutingDecision mapSortingDecision(const models::ClassificationResult& classification, models::MeasurementProvenance provenance) noexcept` di `classification/SortingDecision.hpp`.

| Bagian | Kontrak |
|---|---|
| Kategori input | `classification` immutable. `valid` harus true dan kedua kategori harus tepat salah satu dari tiga enumerator sah. `Unknown = -1` atau nilai tak bernama pada salah satu sumbu gagal aman. Kedua kategori diperiksa untuk semua tingkat kematangan. |
| Metadata input | Caller memberikan provenance dari measurement yang menghasilkan klasifikasi pada attempt aktif yang sama. `profileId` dan `origin` disalin by value. `modelVersion` diteruskan sebagai pointer immutable dengan lifetime sesuai Stage 8, tanpa dereference, alokasi atau upgrade provenance. Pemetaan tidak menilai pertautan kedua argumen, freshness, atau readiness model. Itu tanggung jawab admission dan caller Stage 10. |
| Field lama | `classification.targetBin` dan `classification.businessGrade` tidak dibaca sebagai masukan keputusan. Nilai lama, termasuk nondefault atau representasi enum invalid, tidak mengubah mapping. |
| Hasil | `RoutingDecision` memuat `TargetBin targetBin`, `BusinessGrade businessGrade`, `const char* modelVersion` dan `MeasurementProvenance provenance`. Default None/Unknown, pointer null dan provenance kosong. Setiap pemanggilan mapper membawa metadata milik input saat ini, termasuk jika ditolak untuk diagnosis. Invalid selalu None/Unknown. |
| Valid routing | `isRoutable() const noexcept` diturunkan dari bin bukan None pada hasil mapper yang patuh kontrak. W1/W2/W3 hanya muncul dari pasangan kategori sah dan flag true. Tidak perlu flag kedua yang bisa berbeda dari bin. Kategori sintetis dapat menghasilkan route logis. Stage 10 tetap harus mengotorisasi aksi berdasarkan attempt aktif, validasi fisik, interlock dan kondisi chamber. |
| Pemanggilan berulang | Assignment nilai hasil mengganti seluruh bin, grade dan metadata lama, termasuk setelah gagal. Mapper tidak menyimpan clock atau mutable state. |

Pertahankan API dan layout model lama serta consumer Display. Mengisi route langsung pada `ClassificationResult` akan mengaburkan arti satu flag valid. Out-parameter menambah jalur yang harus memastikan output parsial dibersihkan. Struct keputusan kecil by value mempertahankan hasil kategori sumber. Penyatuan ke record untuk log atau telemetry tetap pada tahap pemilik integrasi.

## Tabel keputusan terkunci

| Maturity | Size | TargetBin | BusinessGrade |
|---|---|---|---|
| Mentah | Kecil | W1_Mentah | NotApplicable |
| Mentah | Sedang | W1_Mentah | NotApplicable |
| Mentah | Besar | W1_Mentah | NotApplicable |
| SetengahMatang | Kecil | W2_SetengahMatang | NotApplicable |
| SetengahMatang | Sedang | W2_SetengahMatang | NotApplicable |
| SetengahMatang | Besar | W2_SetengahMatang | NotApplicable |
| Matang | Kecil | W3_Matang | Ekonomis |
| Matang | Sedang | W3_Matang | Standar |
| Matang | Besar | W3_Matang | Premium |
| Flag false atau salah satu kategori Unknown/invalid | — | None | Unknown |

Implementasi yang diusulkan memvalidasi kedua kategori secara eksplisit. Switch maturity menetapkan bin. Pemetaan size menetapkan grade Matang. Gunakan enumerator bernama tanpa cast antar enum hanya karena ID sekarang sama. SSOT bisnis berada pada mapper. Aktuator tetap pemilik pemetaan bin ke PWM, Display pemilik label teks, dan classifier pemilik keputusan kategori. [Kontrak aturan bisnis](../../code_hardware/docs/06-firmware-contracts.md#2-size--maturity-business-rule-design-decision-soal-tahap-3)

## File dan urutan pengerjaan setelah approval

| Urutan | File | Bukti yang disyaratkan |
|---|---|---|
| 1. RED dan GREEN mapping | Buat `code_hardware/include/classification/SortingDecision.hpp`, `code_hardware/src/classification/SortingDecision.cpp` serta `code_hardware/test/native/test_sorting_decision/test_main.cpp`. | Sembilan pasangan, semua representasi enum, None/Unknown fail closed, unchanged input, nilai baru tanpa stale fields. |
| 2. Metadata dan recovery | Perluas suite Stage 9 yang sama. Gunakan version statis dan provenance fixture. | Success→failure→success, dirty input/output, exact pointer/profileId/origin, pengujian isolasi dependency. |
| 3. Mutasi, review dan verifikasi | Native sudah memakai `+<classification/>`, target produksi memakai `+<*>`. Perbarui status dan traceability saat eksekusi. | Full baseline 145+ tes baru, ASan/UBSan, mutasi, build ESP32 dan review. Smoke target tidak berubah jika tidak memasukkan komponen baru. |

Cek build filter aktual. Jalankan `pio test --project-dir code_hardware -e native -f native/test_sorting_decision -v`, `pio test --project-dir code_hardware -e native`, `bash code_hardware/scripts/verify_native_sanitizers.sh`, `pio run --project-dir code_hardware -e esp32doit-devkit-v1` dan `git diff --check`. Rollback lokal bila diperlukan hanya melepas file Stage 9 sendiri dan entri dokumentasi terkait, dengan perubahan pengguna dipertahankan. [Matriks dan oracle](002-verification-matrices.md)

## Acceptance dan handoff

- **Gate lokal setelah approval.** Seluruh sembilan pasangan cocok. Exhaustive **131.072** input mencapai **9 routable dan 131.063 rejected** sesuai oracle. Tidak ada stale route/grade, perubahan input, subsistem baru atau perubahan API existing. Bukti metadata, mutasi non-ekuivalen, survivor yang dianalisis, native/sanitizer baseline plus tes baru dan build ESP32 tersedia.
- **Gate penuh.** Stage 8B tetap prasyarat roadmap. Bukti 5B, model ekspor, approval AI, threshold terukur, dataset split serta actual parity diperlukan. Validasi pipeline ini terbatas pada mapping. Physical release, timing dan ownership sebelum Stage 10 memerlukan gate terpisah.
- **Review focus.** Size invalid untuk Mentah, Unknown dengan flag true, stale grade pada failure, pointer version pada repeated call, dan route logis dari provenance Synthetic. Camkan input yang sudah sah untuk admission tetapi masih tidak layak untuk aktuasi fisik. Semua kasus punya skenario atau gate eksplisit.
- **Status** — Stage 9 **AWAITING_APPROVAL**, implementasi **NOT STARTED**. Tunggu `APPROVE STAGE 9` untuk mulai tahap software lokal. Draft tanpa folder `final/`.
