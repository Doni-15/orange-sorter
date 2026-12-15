# Stage 9 — Keterlacakan, oracle dan rencana verifikasi

**PLANNED / NOT RUN**, 13 Desember 2026 WIB. Baseline Stage 8A 145/145 native dan sanitizer dari bukti yang diterima. Matriks menetapkan expected behavior. Tambahkan actual behavior, test/evidence dan status setelah implementasi. [Kontrak dan keputusan](001-plan.md) · [Baseline verifikasi](../009-stage-08-classification/final/README.md)

## Oracle independen dan enumerasi

1. Bekukan oracle test-only sebagai **sembilan baris pasangan dan keluaran** dari tabel yang dikunci Doni. Lookup fixture memakai pasangan raw integer dan hasil bin/grade eksplisit. Hasil valid hanya jika flag true dan ada pasangan tepat pada tabel. Default oracle `None/Unknown`. Jangan impor tabel/helper produksi atau menurunkan bin dari kesamaan nilai enum.
2. Assert pada compile time bahwa `std::underlying_type_t<MaturityCategory>` dan `std::underlying_type_t<SizeCategory>` keduanya `int8_t`. Loop memakai counter `int` dari `std::numeric_limits<int8_t>::min()` sampai `max()` inklusif untuk masing-masing. Konversi integer dalam range ke `int8_t`, lalu `static_cast` ke enum ber-underlying type tetap. Nilai tak bernama berada dalam range underlying type. Hindari counter `int8_t`, cast langsung dari 128–255 ke signed, dan manipulasi byte object. Uji kedua nilai flag di setiap pasangan.
3. Untuk tiap **131.072** kombinasi (256 × 256 × 2), assert bin, grade, routability, equality metadata panggilan itu dan input immutability per-field. Cek invariant None iff reject dan grade Unknown iff reject. Success pada Matang selalu W3. Jika mismatch, log raw integers, validity, expected dan actual.
4. Flag false harus menghasilkan 65.536 reject. Flag true harus menghasilkan sembilan routable dan 65.527 reject. Agregat reject **131.063**. Jalankan enumerasi yang sama pada native dan ASan/UBSan. Dimensi tambahan seperti input route/grade yang kotor, pointer version dan provenance dicakup melalui partisi tambahan. Tidak ada klaim exhaustive untuk seluruh struktur, metadata, timing, aktuator atau kondisi fisik.

## Keterlacakan requirements

| ID | Requirement / sumber | Skenario |
|---|---|---|
| R01 | Maturity menentukan W1/W2/W3 secara independen dari size, sesuai PAS Tahap 3 dan roadmap Stage 9. | M01–M03 |
| R02 | Grade terkunci untuk kesembilan pasangan sah dan kategori input tetap. | M01–M03, M08 |
| R03 | Invalid flag, Unknown dan nilai enum invalid fail closed pada kedua sumbu. | M02, M04–M05 |
| R04 | Tidak ada stale bin/grade, determinisme dan recovery. | M02, M06–M07 |
| R05 | Version dan calibration provenance berasal dari panggilan saat ini dan input tidak dimutasi. | M02, M07–M09 |
| R06 | Fungsi murni terisolasi dari sensor, inference, tracker, aktuator, counter dan cloud. Stage 10 memiliki izin aktuasi. | M08–M10, G02–G03 |
| R07 | Regression dan evidence mengikuti STD-TEST-01–08 serta STD-ARTIFACT-01. Stage 8B tetap prasyarat gate penuh. | G01–G03 |

## Matriks skenario

| ID | Domain | Input atau injected fault | Expected dan bukti yang diminta |
|---|---|---|---|
| M01 | Native | Kesembilan pasangan sah dengan valid=true dan field default Stage 8A. | Exact tabel sembilan baris, termasuk Matang+Kecil → W3+Ekonomis. |
| M02 | Native/sanitizer | Seluruh 256 × 256 × 2 representasi dengan metadata fixture tetap. | 131.072 per domain runner, 9 routable dan 131.063 reject. Assert invariant per input, log penghitung dan mismatch pertama. |
| M03 | Native | Seluruh ukuran sah untuk maturity tetap. | Bin konstan per maturity. Hanya Matang berubah grade. |
| M04 | Native | Unknown di satu/kedua sumbu, nilai tak bernama negatif/positif sekitar −1/0/2/3 dan `INT8_MIN/MAX`. | `None/Unknown`, isRoutable false. Mentah dan SetengahMatang tetap menolak size invalid. |
| M05 | Native | valid=false dengan sembilan pasangan sah dan valid=true dengan kategori invalid. | Keduanya fail closed. Unknown tidak menjadi Mentah. |
| M06 | Native | Input membawa W2, W3, None, grade Premium/Standar, serta nilai tak bernama route/grade pada input sah dan gagal. | Route/grade dihitung dari kategori saja. Field lama tidak bertahan. |
| M07 | Native | Variabel output sudah routable. Success→failure→success dengan metadata berbeda, copy/assignment hasil. | Failure mengganti bin dan grade menjadi None/Unknown. Version dan provenance selalu dari panggilan kini. |
| M08 | Native | Ulangi input, pilih urutan terbalik dan interleave attempt sintetis. | Snapshot per-field identik, hasil deterministik, tanpa retained state atau perubahan kategori. |
| M09 | Native | `profileId` 0/MAX, origin Synthetic/Provisional/Physical/Unspecified, version statis berbeda serta null/empty. Uji kasus sah/gagal. | Exact pointer, profileId dan origin diteruskan. Metadata tidak mengubah tabel atau menjadi bukti readiness. |
| M10 | Statis | Review dependency graph, source/filter build dan entry point. | Hanya dependensi value types. Tidak ada akses acquisition, actuator, tracker, counter, profile store, inference, cloud atau logger. |
| G01 | Native/sanitizer/mutasi | Full baseline 145+, tes baru dan mutasi per invariant. | Semua tes dan review cakupan selesai. Simpan commands, exit code, assertion dan checksum. |
| G02 | ESP32 build/statis | Production build dan cek unit translation Stage 9. | Build lulus. Smoke tak terdampak bila source tidak terhubung. Runtime dan bench dilaporkan terpisah. |
| G03 | Gate eksternal | Stage 8B dan bukti fisik Stage 5B, penjadwalan serta interlock Stage 10. | Stage 8B tetap prasyarat gate penuh. Mapper tidak memiliki izin aktuasi. Integrasi perlu approval sendiri. |

## Risiko dan failure modes

| Failure mode | Dampak | Prioritas | Mitigasi dan residual |
|---|---|---|---|
| Kategori invalid mapped ke W1 atau size gagal tidak dicek | Keputusan sortir dari klasifikasi invalid | Tinggi | Guard kedua kategori dan flag. Uji M02/M04/M05. Stage 10 tetap wajib interlock. |
| Bin/grade tertukar atau size mengubah routing | Salah wadah atau subgrade komersial | Tinggi | Tabel terkunci dan oracle independen, M01–M03. |
| Stale route/grade tersalin | Keputusan episode sebelumnya terlihat aktif | Tinggi | Output by value dan abaikan fields lama, M06–M08. Attempt freshness tetap milik admission/caller. |
| Version/provenance hilang atau beda attempt | Audit tidak bisa menghubungkan keputusan ke profil | Tinggi | Copy metadata panggilan kini, M07/M09. Caller menjamin asal dari attempt yang sama. |
| Routable dianggap izin release atau bukti landing | Pelepasan tanpa interlock atau laporan fisik keliru | Tinggi | Separation kontrak dan pemeriksaan dependency/entry point, M10/G03. |
| Fixture sintetis dianggap bukti empiris | Acceptance penuh prematur | Tinggi | Label fixture, gate 5B/8B, tanpa production wiring. G03. |

## Rencana mutasi

Gunakan salinan sementara. Simpan baseline kontrol, diff perubahan, command, failing assertion, exit code dan hash yang dipulihkan. Compile failure dinilai terpisah dari deteksi perilaku.

| ID | Mutasi | Skenario yang mendeteksi |
|---|---|---|
| U01 | Tukar W1↔W2, W2↔W3 atau W1↔W3. | M01, M02 |
| U02 | Peta Unknown atau enum tak bernama menjadi Mentah/W1. | M02, M04 |
| U03 | Abaikan valid flag, cek maturity saja atau size saja. | M02, M04, M05 |
| U04 | Size mengubah pengalihan maturity, misalnya Matang+Kecil pindah ke W1. | M01–M03 |
| U05 | Tukar Ekonomis↔Premium, atau Standar untuk seluruh ukuran Matang. | M01, M02 |
| U06 | Beri grade commercial Matang pada Mentah atau SetengahMatang. | M01, M02 |
| U07 | Pertahankan TargetBin atau BusinessGrade lama pada output sukses/gagal. | M06, M07 |
| U08 | Buang version, salah salin profileId/origin, atau teruskan metadata hasil lama. | M07, M09 |
| U09 | Gunakan valid flag kategori untuk isRoutable atau buat routable true pada reject. | M02, M05, M07 |

Pertukaran cabang ukuran yang sama-sama menghasilkan NotApplicable untuk satu maturity dapat ekuivalen bila semua field output identik. Buktikan ekuivalensi terhadap domain valid/invalid dan metadata. Mutasi observable yang bertahan merupakan coverage gap dan perlu remediation. Coverage finite mapping tidak membuktikan sensor atau mekanisme fisik.
