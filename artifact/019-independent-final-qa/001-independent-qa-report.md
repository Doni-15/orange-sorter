# Orange Sorter · Laporan audit QA independen

**Keputusan software dan commissioning: NO-GO.** Source arsip lolos verifikasi identitas dan seluruh target firmware dapat dibangun. Audit menemukan tiga defect Critical yang memblokir penerimaan lokal. Input Serial terlambat atau buffered dapat memicu perintah gerak S1. Worker TLS memiliki stack 1.536 B untuk call chain yang membutuhkan setidaknya 1.664 B sebelum frame internal mbedTLS. lwIP menyimpan pointer konfigurasi nama host SNTP ke buffer perintah dengan lifetime yang terlalu pendek. [Putusan tujuh domain](008-qa-release-verdict.md) · [Register 30 temuan](003-defect-register.md)

## Identitas audit dan lingkup

- Audit dimulai 14 Desember 2026 pukul 16.14 WIB di root Orange Sorter, branch master dengan HEAD 89e05c1a25a2f7be879b9d2321c39224c37d5be2. HEAD menunjuk baseline Git lama, dan working tree berisi source dan test yang sudah dimodifikasi serta untracked. Identitas utama adalah manifest snapshot paket 018 revisi 18r3, SHA-256 manifest 17614c7fe87babc479f99c415a358b1b9d0a6c4508dab3494df8ec03b4901228. [Working tree awal](evidence/working-tree-before.txt) · [Identitas file dilindungi](evidence/protected-baseline.sha256)
- Audit berpedoman pada AGENTS, PROJECT_BASELINE, soal DOCX termasuk tabel dan Bagian A–E, dokumen firmware, wiring, OpenGL, artifact tahapan dan paket 018. Snapshot 018 yang disalin menjadi input untuk fresh build dan host regression. Wokwi diagram/chip serta OpenGL diuji dari salinan aktif yang memiliki hash awal. Source vendor Arduino-ESP32, Blynk, IDF dan lwIP lokal diperiksa ketika perilaku adapter bergantung padanya. [Resource dan toolchain aktual](007-resource-and-deployment-review.md)
- Codex menjalankan koordinasi, tes baseline, pemeriksaan artefak dan konsolidasi. Tiga review seat independen menangani firmware/safety, data/worker, dan commissioning/akademik. Skill using-superpowers, verification-before-completion, systematic-debugging serta requesting-code-review diterapkan dari file lokal. Review mengikuti jalur diagnosis/reproduksi lalu berhenti sebelum perbaikan. [Review safety](evidence/safety-review.md) · [Review data](evidence/data-review.md) · [Review commissioning](evidence/commissioning-review.md)
- Bukti byte awal–akhir melindungi 2.693 file pada scope source/config, soal, aturan proyek dan riwayat artifact bernomor sampai 018. Bukti status Git di luar artifact sama. File cache build PlatformIO di luar manifest QA tidak digunakan sebagai firmware yang diverifikasi. Perubahan persisten hanya folder 019 dan indeks artifact. [Pemeriksaan akhir](evidence/protected-after.log)

## Hasil per paket QA

| Area | Hasil audit | Bukti dan keputusan lokal |
|---|---|---|
| QA-01 Requirements | FAIL / BLOCKED | 141 baris traceability untuk PAS, standar proyek, G01–G17, menu, dan gate per domain. Model/kalibrasi/qualification fisik tercatat sebagai prasyarat, terpisah dari defect. |
| QA-02 Source | FAIL | Entry point target berhenti pada boot disarmed dan tick. Tidak menghubungkan alur arming/rehome/presence pra-arm, adapter salah meneruskan token akuisisi, dan state acquisition/health belum terhubung sepenuhnya. |
| QA-03 Hardware/electrical | BLOCKED | BOM 19/wiring bersesuaian pada static netlist. Protokol arsip konflik dengan wiring aktif. Rating unit, transien ECHO, suplai dan endpoint fisik belum diperiksa. |
| QA-04 Akuisisi | FAIL lokal | Oracle host warna 10 sampel, clipping, EC-01/echo math lulus. Cold TCS, admission Physical, token dan diagnostik ping interval gagal. |
| QA-05 Klasifikasi | PASS lokal terpilih / BLOCKED aktual | Oracle 9/9 untuk routing/grade firmware dan Unknown aman. RF target jujur ModelNotReady. Skema, preprocessing, parity dan threshold fisik belum tersedia. |
| QA-06 FSM/safety | FAIL | Native fault latch dan driver containment diuji. Cold rehome fault dan rute W1/W3 berhenti ketika S1 baru mencapai 70°. |
| QA-07 Timing | FAIL review / BLOCKED empiris | Satu transaksi per slot OLED, preemption/restore timeout lulus pada shim. OLED gagal pulih dari transient NACK, ada coverage gap observasi timing dan bound network. Semua batas fisik Option A masih terbuka. |
| QA-08 Concurrency | PASS pada stress terpilih / FAIL aplikasi | TSan menyelesaikan 1 juta payload dan 3.000 siklus bridge dengan 1.000 reset. Pause tetap bisa hilang/tertunda dan ownership V11 bermasalah pada kombinasi yang diuji. |
| QA-09 WiFi/NTP/Blynk | FAIL | ABI stack, lifetime SNTP, guard latensi dan privasi konfigurasi bermasalah. Relokasi kedua timeout setter serta jalur TLS-only terbukti. Hosted cloud dan AP fisik belum dijalankan. |
| QA-10 Data integrity | FAIL | Oracle 89 outcome, 24 field, fault-after-exit, short write, overflow, rollover/FIFO pada port positif lulus. Jalur tanpa kredensial gagal intake, worker rejection kehilangan V11, dan anchor NTP tertunda. |
| QA-11 Diagnostics | FAIL | Menu/runbook direkonsiliasi. Seluruh 19 slot termasuk 12S dan jalur abort ditinjau. Host menunjukkan bypass konfirmasi stale, false PASS bus dan replay yang tidak berlangsung. |
| QA-12 Resource/deploy | FAIL worker / PASS build | 12/12 ESP32 build. Fresh production RAM 77.772 B dan flash 1.142.457 B. Alokasi worker di bawah call chain. |
| QA-13 Test quality | PASS re-run / FAIL gap kualitas | 353 native, 353 ASan+UBSan+leak, 44 eksekusi tooling dan 45 mutasi sah. Harness independen menemukan kekurangan oracle dan integrasi target yang tidak tertangkap suite. |
| QA-14 Simulasi | PASS terbatas / FAIL parity grade | Lint Wokwi offline, netlist 27, chip WASM dengan ABI shim dan 1/1 CTest OpenGL lulus. Enam grade nonmatang berbeda dari firmware. Wokwi runtime penuh BLOCKED. |
| QA-15 Operator dry-run | FAIL | Top-level START-HERE dapat dibuka. Instruksi credentials, audit simbol, kualifikasi terpadu dan langkah arm memiliki cacat atau prasyarat yang belum terpenuhi. |
| QA-16 Archive reproducibility | PASS source/payload / FAIL self-contained guides | 287/287 seal final, 164/164 sumber, 8/8 provenance biner, serta 77/77 ekspor. Payload 4/4 dapat direproduksi lewat kontrol metadata. Eksperimen rekonsiliasi link menemukan 61 target lokal hilang dalam cakupan scan arsip. |
| QA-17 Academic | BLOCKED | Artefak konsep dan driver tersedia. Bukti 9+9, 15 dan 30, display fisik, dashboard, PDF, presentasi/demo/absensi belum tersedia untuk penerimaan. |
| QA-18 Team handoff | BLOCKED | Kebutuhan kelas A–H, urutan tanpa circular prerequisite, dan pemeriksaan pra-daya didokumentasikan. Ketersediaan nyata belum diasumsikan. |

[Traceability](002-master-requirements-checklist.csv) · [Matriks verifikasi](004-independent-test-matrix.csv) · [Kesiapan fisik](005-physical-readiness-checklist.md) · [Checklist PAS](006-academic-compliance-checklist.md)

## Memahami hasil regresi dan perbedaan baseline

Fresh baseline mengikuti regresi developer secara umum. Semua tes native/ASan/UBSan lulus, dan mutation observer membuktikan seluruh 45 deteksi berasal dari assertion Unity. LeakSanitizer awal gagal karena batas ptrace sandbox. Uji ulang setelah eskalasi lulus 353/353 dengan leak aktif dan kontrol tanpa leak juga lulus 353/353. Test tooling menghasilkan 22 PASS standar dan 22 PASS Python optimized. Ada 44 warning vendor ESP32Servo pada clean build; warning proyek ditemukan pada konversi bundel Arduino, tiga warning dengan link tetap sukses. Kompilasi Arduino CLI tidak dijalankan karena alat tidak tersedia. [Matriks tes](004-independent-test-matrix.csv) · [Perbandingan resource](007-resource-and-deployment-review.md)

Arsip 018 pada disk berisi 288 file termasuk seal. Seluruh 16 segel final cocok, termasuk 15 segel historis lainnya. Inventaris memperluas pemeriksaan ke 94 manifest, banyak di antaranya menyegel sumber pada tahap pra-perubahan. Dari 6.463 baris cek, 5.604 dapat dicocokkan dengan objek versi yang tersedia dan tidak ada seal formal gagal. Contoh bukti yang tersimpan adalah manifest log Pass 1 29/29 dan Pass 2 10/10. Sebagian isi source dan biner pra-remediasi tidak tersedia sebagai pasangan versi lama yang identik. Ketiadaan pasangan tersebut membatasi reproduksi historis lama dan tidak membatalkan segel final 18r3. [Pemeriksaan historis](evidence/historical-provenance.log)

Klaim dokumentasi 505/505 memakai cakupan yang tidak tercatat di manifest final. Scan QA membaca 219 kemunculan tautan relatif pada Markdown arsip dan 598 pada cakupan gabungan. Terdapat 61 target hilang berbeda pada cakupan itu, tanpa memeriksa anchor maupun URL luar. Guide tertentu dalam final/ mengandalkan material di luar arsip. [Log scan](evidence/archive-verification.log)

## Hasil adversarial

- Fixture komposisi, aktuator nyata di host dan mock Wire menghasilkan kegagalan yang direproduksi. Bukti termasuk konfirmasi servo kedaluwarsa dan input burst, gate berhenti pada 70°, cold rehome fault, token 1/1, Physical rejected, AVALID cold, 812 µs ping, dan OLED tidak pulih dalam 1.000 slot aman. Harness dibiarkan exit 1 saat kontrak yang diuji gagal. [Motion](evidence/safety-motion.log) · [Diagnostik](evidence/safety-diagnostics.log) · [Sensor/OLED](evidence/safety-sensors-oled.log)
- Oracle data positif mencatat 89 outcome dan 24 kolom per CSV, 18 fault setelah exit, 73 submission V11 berurutan, 16 overflow terhitung, dan 14 pin outbound. Compound failure menunjukkan antrean remote kehilangan Pause, NTP bergeser 4 detik pada clock uji, FIFO tanpa konfigurasi tidak menerima tiga event, dan event V11 dilepas meskipun worker menolak write. [Data native](evidence/data-native.log) · [Stress TSan](evidence/data-tsan.log) · [Oracle CSV](evidence/data-csv-oracle.log)
- Probe target cross-linked memeriksa dua relokasi timeout pada dua object dan dua call chain worker. Hasil statis tidak mengukur reset nyata. Custom TCS WASM menjalankan initial exposure dari warmup sampai AVALID 52,8 ms dan clipping 21.504 counts pada ABI shim lokal. Wokwi runtime penuh tidak tersedia tanpa kredensial yang sah. [Xtensa](evidence/xtensa.log) · [Stack vendor](evidence/data-target-audit.log) · [WASM](evidence/wokwi-wasm-oracle.log) · [Dokumentasi Wokwi CLI](https://docs.wokwi.com/wokwi-ci/cli-usage)

## Batas interpretasi dan handoff

Tidak ada powering bench, flash, arming, operasi servo, koneksi hosted Blynk, dataset jeruk aktual, atau penilaian Figma langsung. Scan source mencakup jalur produksi dan diagnostik yang terhubung, test yang terkait, dan konfigurasi simulator. Jalur OS, grafis interaktif penuh, seluruh implementasi dependensi pihak ketiga, serta semua interleaving target tidak diuji exhaustif. Unit test, ELF dan simulator memberi bukti masing-masing dalam domain tersebut. Status 10C, 5B, 8B, AT-01–06 dan kesiapan submission tetap membutuhkan bukti terkait.

Tahap pekerjaan berikutnya yang diusulkan adalah perbaikan S-01 pada otorisasi gerak diagnostik dengan ulang uji host sebelum pembicaraan gerak fisik dibuka. Tahap itu menunggu persetujuan Doni dan laporan ini berhenti di audit. [Register](003-defect-register.md) · [Putusan](008-qa-release-verdict.md)

## Ringkasan 002-master-requirements-checklist.csv

| Domain | PASS | FAIL | BLOCKED | NOT RUN | N/A |
|---|---:|---:|---:|---:|---:|
| ACADEMIC_EMPIRICAL | 3 | 0 | 17 | 1 | 0 |
| LIVE_CLOUD | 0 | 0 | 2 | 0 | 0 |
| MUTATION | 1 | 0 | 0 | 0 | 0 |
| NATIVE_TEST | 1 | 5 | 0 | 0 | 0 |
| PHYSICAL_BENCH | 0 | 0 | 12 | 0 | 0 |
| SANITIZER | 2 | 0 | 0 | 0 | 0 |
| SIMULATION | 2 | 1 | 1 | 0 | 0 |
| SOURCE_REVIEW | 35 | 40 | 6 | 0 | 0 |
| STATIC_ANALYSIS | 4 | 2 | 0 | 0 | 0 |
| TARGET_LINK | 5 | 0 | 1 | 0 | 0 |
| **Total 141** | 53 | 48 | 39 | 1 | 0 |

## Ringkasan 004-independent-test-matrix.csv

| Domain | PASS | FAIL | BLOCKED | NOT RUN | N/A |
|---|---:|---:|---:|---:|---:|
| ACADEMIC_EMPIRICAL | 0 | 0 | 1 | 0 | 0 |
| LIVE_CLOUD | 0 | 0 | 0 | 1 | 0 |
| MUTATION | 1 | 0 | 0 | 0 | 0 |
| NATIVE_TEST | 4 | 6 | 0 | 0 | 0 |
| PHYSICAL_BENCH | 0 | 0 | 1 | 0 | 0 |
| SANITIZER | 3 | 0 | 2 | 0 | 0 |
| SIMULATION | 2 | 1 | 1 | 0 | 0 |
| STATIC_ANALYSIS | 4 | 2 | 0 | 0 | 0 |
| TARGET_COMPILE | 1 | 0 | 0 | 0 | 0 |
| TARGET_LINK | 3 | 1 | 1 | 0 | 0 |
| **Total 35** | 18 | 10 | 6 | 1 | 0 |

Temuan terkonfirmasi berjumlah **30**, terdiri dari **3 Critical**, **14 High**, **8 Medium**, **5 Low**, dan **0 Informational** yang dihitung sebagai temuan. Setiap jumlah memakai klasifikasi register konsolidasi.
