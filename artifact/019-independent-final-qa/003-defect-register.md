# Register temuan audit independen

Kolom severity ini mengendalikan hitungan rilis. Setiap tautan menuju detail requirement, file dan simbol, sebab, reproduksi, expected, actual, bukti, dampak, remediasi minimal, regresi dan keyakinan. S-02 dan S-03 dikalibrasi ke HIGH pada konsolidasi karena bukti menunjukkan kegagalan fungsi setelah gate dibuka pada fixture. Dampak mekanis aktual belum diukur.

| ID | Severity | Temuan terkonfirmasi | Detail |
|---|---|---|---|
| S-01 | CRITICAL | Konfirmasi lewat deadline atau beberapa jawaban dalam satu burst bisa memicu perintah buka S1. | [Reproduksi S-01](evidence/safety-review.md#s-01--konfirmasi-servo-kedaluwarsa-masih-mengeksekusi-gerak) |
| N-01 | CRITICAL | Stack Core 0 sebesar 1.536 B. Jalur TLS yang dianalisis memakai sedikitnya 1.664 B sebelum frame internal mbedTLS. | [Reproduksi N-01](evidence/data-review.md#n-01--critical--stack-tls-aktual-lebih-kecil-daripada-call-chain) · [Cross-check ELF](evidence/commissioning-stack.txt) |
| N-02 | CRITICAL | SNTP menyimpan pointer nama host ke buffer perintah sementara dan adapter stop tidak menutup lifetime vendor. | [Reproduksi N-02](evidence/data-review.md#n-02--critical--nama-host-sntp-merujuk-buffer-perintah-yang-sementara) |
| S-02 | HIGH | Adapter memberi token 1,1 untuk percobaan 1,2 dan optional berisi nol untuk reservasi gagal. | [Reproduksi S-02](evidence/safety-review.md#s-02--adapter-mengubah-identitas-attempt-menjadi-konstanta-1) |
| S-03 | HIGH | Deadline keputusan 1.000 ms menghentikan S1 pada 70° di W1/W3 sebelum pembukaan selesai. | [Reproduksi S-03](evidence/safety-review.md#s-03--timing-default-membekukan-gate-sebelum-terbuka-pada-w1-dan-w3) |
| S-04 | HIGH | Entry point belum menyediakan arming/recovery, pre-arm empty, dan start/rehome. Akuisisi juga menolak profil Physical. | [Reproduksi S-04](evidence/safety-review.md#s-04--jalur-armingpemulihan-yang-didokumentasikan-belum-dapat-dieksekusi-dari-target) · [Cross-check C-01](evidence/commissioning-review.md#c-01--arming-dan-recovery-produksi-tidak-terhubung-ke-entry-point) |
| S-05 | HIGH | Cold rehome memicu actuator fault ketika S2 sengaja masih detached. | [Reproduksi S-05](evidence/safety-review.md#s-05--cold-rehome-menganggap-s2-sengaja-detached-sebagai-fault-hardware) |
| S-06 | HIGH | Menu 06 dan 08 membaca raw sebelum initial exposure siap. Retest memulai ulang exposure. | [Reproduksi S-06](evidence/safety-review.md#s-06--tcs34725-sehat-gagal-pada-cold-menu-06-dan-coexistence-menu-08) |
| S-07 | MEDIUM | Satu NACK membuat OLED tidak pulih dalam 1.000 tick dengan slot bus aman. | [Reproduksi S-07](evidence/safety-review.md#s-07--satu-nack-menghentikan-output-oled-produksi-sampai-reset) |
| S-08 | HIGH | Main tidak mengirim metadata ping/acquisition/cleanup yang dibutuhkan supervisor. | [Reproduksi S-08](evidence/safety-review.md#s-08--supervisor-tidak-menerima-metadata-ping-dan-health-di-target) |
| S-09 | MEDIUM | Dua perintah Menu 07 dapat memicu ping berjarak 812 µs pada fixture. | [Reproduksi S-09](evidence/safety-review.md#s-09--menu-07-tidak-menegakkan-interval-ping-antar-perintah) |
| S-10 | MEDIUM | Menu 14 melaporkan PASS tanpa menjalankan replay atau membandingkan timestamp. | [Reproduksi S-10](evidence/safety-review.md#s-10--menu-14-memberi-pass-tanpa-menjalankan-replay-atau-memeriksa-timestamp) |
| S-11 | MEDIUM | Menu 17 memberi PASS ketika TCS34725 tidak menjawab. | [Reproduksi S-11](evidence/safety-review.md#s-11--bootbus-self-check-memberi-pass-ketika-tcs34725-wajib-tidak-merespons) |
| S-12 | LOW | CSV memenuhi lebar 9 kolom, tetapi terminator hanya LF walau panduan menjanjikan RFC 4180. | [Reproduksi S-12](evidence/safety-review.md#s-12--ekspor-csv-lf-lolos-parser-umum-dan-tidak-memenuhi-terminator-format-yang-dijanjikan) |
| S-13 | LOW | Verdict Menu 06, 12S dan 13 tidak menguji semua properti yang diklaim. | [Reproduksi S-13](evidence/safety-review.md#s-13--validasi-diagnostik-beberapa-fixture-lebih-lemah-daripada-deskripsi) |
| N-03 | HIGH | V4 Pause hilang pada ring penuh. Pause yang berhasil diantrekan dapat tertunda sepanjang fase aktif. | [Reproduksi N-03](evidence/data-review.md#n-03--important--v4-pause-dapat-hilang-atau-tertunda-satu-fase-sortir) |
| N-04 | HIGH | Guard koneksi 4.500 ms tidak memberi batas end-to-end untuk operasi sinkron DNS/TCP/TLS/auth. | [Reproduksi N-04](evidence/data-review.md#n-04--important--4500-ms-merupakan-guard-per-putaran-bukan-deadline-dnstcptlsauth-menyeluruh) |
| N-05 | HIGH | Tanpa kredensial, Serial mencatat tiga event, tetapi FIFO RAM dan accounting menerima nol. | [Reproduksi N-05](evidence/data-review.md#n-05--important--tanpa-kredensial-outcome-lokal-tidak-masuk-fifo-offline) |
| N-06 | MEDIUM | Timestamp first sync bergeser sebesar jeda konsumsi antrean, yaitu 4 detik pada host. | [Reproduksi N-06](evidence/data-review.md#n-06--important--antrean-menggeser-timestamp-ntp-ke-belakang) |
| N-07 | HIGH | FIFO melepas event ketika worker kemudian menolak V11, tanpa pencatatan partial transmission. | [Reproduksi N-07](evidence/data-review.md#n-07--important--v11-bisa-didequeue-saat-worker-menolak-submission-lokal) |
| C-02 | HIGH | Petunjuk kredensial snapshot masuk ke path yang tidak terkena aturan ignore. | [Reproduksi C-02](evidence/commissioning-review.md#c-02--jalur-kredensial-snapshot-tidak-dilindungi-ignore) |
| C-03 | HIGH | Shell pipeline operator memberi CLEAN ketika nm gagal. | [Reproduksi C-03](evidence/commissioning-review.md#c-03--pipeline-audit-elf-dapat-memberi-clean-ketika-inspeksi-gagal) |
| C-04 | MEDIUM | OpenGL memberi grade komersial untuk enam kombinasi nonmatang. Firmware menggunakan NotApplicable. | [Reproduksi C-04](evidence/commissioning-review.md#c-04--grade-bisnis-berbeda-antara-opengl-dan-firmware) |
| C-05 | HIGH | Protokol arsip menyebut divider lama dan tindakan fault pada rakitan berdaya yang bertentangan dengan wiring aktif. | [Reproduksi C-05](evidence/commissioning-review.md#c-05--konflik-protokol-kelistrikan-dan-injeksi-fault) |
| C-06 | MEDIUM | Sebagian rujukan operator tidak tersedia saat paket dipakai mandiri. | [Reproduksi C-06](evidence/commissioning-review.md#c-06--panduan-relokasi-arsip-kehilangan-rujukan-operasional) |
| C-08 | HIGH | Fixture terpisah tidak mengukur interaksi sorter/Core 0/OLED yang dibutuhkan untuk menutup 10C. | [Reproduksi C-08](evidence/commissioning-review.md#c-08--fixture-terpisah-tidak-mengukur-kualifikasi-komposisi-penuh) |
| C-09 | MEDIUM | Langkah AT-04 menganggap OLED bersyarat meskipun PAS mewajibkan display lokal. | [Reproduksi C-09](evidence/commissioning-review.md#c-09--oled-opsional-di-mvp-tetap-wajib-di-acceptance-pas) |
| Q-01 | LOW | Runner mutasi dapat menghitung crash sebagai mutant terbunuh. Semua 45 hasil replay aktual dibuktikan sebagai assertion failure. | [Detail Q-01](#q-01-validasi-mutasi) |
| Q-02 | LOW | Dokumentasi aktif masih memberi label Phase 0 untuk bagian yang telah diintegrasikan. | [Detail Q-02](#q-02-status-phase-0) |
| Q-03 | LOW | Preprocessor PlatformIO pada bundel Arduino menghasilkan tiga warning proyek. Link berhasil. | [Detail Q-03](#q-03-warning-sketch) |

C-01 digabung dengan S-04 dan C-07 digabung dengan N-01. Kalibrasi fisik, RF aktual, Wokwi runtime dan bukti PAS yang tertunda dicatat sebagai kondisi penerimaan, terpisah dari temuan defect.

## Q-01 Validasi mutasi

STD-TEST-06 dan QA-13. Fungsi build_and_run dan main di final/evidence/check-18r3-mutations.py menganggap returncode nonzero sebagai mutasi terdeteksi. Periksa branch keputusan proses dan jalankan replay lewat observer yang memisahkan keluaran Unity dan exit numerik. Expected assertion, crash, sinyal dan error harness diklasifikasi berbeda. Aktual runner tidak memisahkan. Seluruh 45 deteksi pada replay ini memiliki assertion Unity yang dapat dibaca. Usulkan validasi ringkasan Unity dan regresi untuk signal, compile failure, exit kosong, assertion valid dan survival. Keyakinan tinggi. [Keluaran assertion](evidence/mutation-oracle.log)

## Q-02 Status Phase 0

STD-DEPLOY-01 dan QA-02. Bandingkan code_hardware/README.md baris 5 dan docs/02-architecture.md baris 43–52 dengan src/main.cpp baris 375–408 serta ELF. Expected panduan awal menyatakan komposisi aktual dan status gate. Aktual dokumen lama menyebut idle shell dan contract-only. Dampaknya pengambilan keputusan onboarding keliru. Usulkan penandaan konteks historis dan tautan baseline aktual. Uji pemetaan status ke source dan bukti baru. Keyakinan tinggi. [Bukti integrasi ELF](evidence/xtensa.log)

## Q-03 Warning sketch

QA-12/13/16 dan G16. Jalankan scripts/export_arduino_ino.py dan PlatformIO pada salinan ekspor. Expected build reproducible dan warning preprocessing ditelusuri. Aktual link sukses dengan warning macro kredensial terdefinisi ulang serta dua deklarasi prototype lokal pada hasil konversi. Tidak ada bukti efek pada runtime sketch. Usulkan verifikasi Arduino CLI sebenarnya tanpa kredensial dan dengan template sintetis, lalu minimalisasi wrapper bila warning terbukti disebabkan layout. Regresi mencakup pengecualian secrets, preprocessing, link dan audit simbol. Keyakinan tinggi terhadap warning PlatformIO. [Build sketch](evidence/arduino-link-offline.log) · [Ekspor identik](evidence/arduino-export-equality.log)
