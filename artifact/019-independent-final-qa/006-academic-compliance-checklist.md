# Checklist kepatuhan akademik PAS Penyortir Buah Jeruk

Audit 019 · 14 Desember 2026, WIB · Codex · Branch `master`, HEAD `89e05c1a25a2f7be879b9d2321c39224c37d5be2`. Status **`PARTIAL` untuk dokumentasi dan bukti software, `BLOCKED` untuk penilaian fisik akhir**. Soal resmi dibaca dari `word/document.xml` pada DOCX secara read-only. Ada satu tabel informasi proyek, sembilan baris, diikuti Bagian A–E dan penutup. [Soal resmi PAS](../../1.%20Soal-Proyek-Akhir-Semester-Penyortir-Jeruk-Berbasis-Cloud-FASILKOMTI-USU.docx)

## A–C · Persyaratan sistem dan uji

| Butir PAS | Bukti yang tersedia | Bukti yang masih diperlukan |
|---|---|---|
| A dan B · ESP32, TCS34725, HC-SR04, servo tiga wadah, display lokal dan Blynk mobile | Pin dan wiring terdokumentasi, kontrak `V0–V14`, simulator dan source terintegrasi berstatus `DISARMED`. OLED deferred untuk MVP; ada fixture akademik SSD1306. | Unit fisik berfungsi, layar LCD/OLED terpasang dan berfungsi, aplikasi Blynk live, dan rekam setiap jeruk. Kolom minimum `fruit_id`, `R,G,B`, ukuran+satuan, kategori, posisi servo, waktu dengan sumber, dan status kegagalan. Tambahkan ground truth, target bin, chamber exit dan landing aktual agar hasil sortir bisa diaudit. |
| C Tahap 1 · Perancangan | Dokumentasi arsitektur, alur sortir, wiring pin-by-pin, baseline threshold dan desain dashboard sebagai bahan penulisan. | Diagram blok, flowchart operasional, wiring as-built, rule/ambang yang dipilih dan justifikasi empiris dalam BAB 3. Catat pembagian Rail A/Rail B dan spesifikasi PSU dalam BAB 3/4. |
| C Tahap 2 · Sensor warna, AT-01 | Driver/smoke `A` menjalankan `kColorSampleCount=10`, output Serial RGBC. Protokol dan template kalibrasi tersimpan. | ≥9 buah fisik, 3 per kelas, nilai rata-rata 10 pembacaan per buah pada Serial dan layar lokal. Hitam/putih, eksposur dan kondisi pencahayaan, tabel R/G/B, pilihan threshold berdasar data, satu kasus nyata salah klasifikasi dan tindak lanjut. `NOT RUN`. |
| C Tahap 3 · Sensor ukuran, AT-02 | Persamaan inverse EC-01 dan kategori desain, uji sintetis serta protokol jangka sorong. Routing firmware mempertahankan kematangan. `Matang + Kecil → W3, Ekonomis`. | ≥9 jeruk fisik ukuran bervariasi, panjang referensi/estimasi dan hasil kategori, error dan data gagal. Jelaskan risiko bentuk, pose dan empty echo. Dasar bisnis ukuran/subgrade dicantumkan di laporan. `NOT RUN`. |
| C Tahap 4 · Aktuator, AT-03 | Driver ramp, target mekanik desain, default hold `1.200 ms`, pemisahan Rail B dan model gerak OpenGL. | Tabel sudut/PWM terukur per endpoint, torsi/beban aktual dan kapasitas suplai, gerak halus dan tahan stabil 1–2 s, konfirmasi aktual jalur W1/W2/W3. `NOT RUN`. |
| C Tahap 5 · Integrasi online, AT-04 | Logging/counter, OLED/CloudClient, peta dashboard dan pengujian integrasi native dengan test double. | 15 buah berturut-turut pada firmware yang diotorisasi, tabel bukti per buah, foto/video prototipe, screenshot Blynk Web/Mobile aktual. Cocokkan field yang tersedia melalui satu cycle ID per buah antara Serial, OLED, Blynk, counter, target dan landing. `BLOCKED`, lihat checklist fisik. |
| C Tahap 5 · Offline, AT-05 | FIFO 64 volatil dan laporan software; ada protokol router putus/pulih. | Putus/pulih router ketika penyortiran sedang berjalan, catat kelanjutan sortir, OLED `[OFFLINE]` dan counter, backlog, urutan FIFO dan data yang benar-benar tampak kembali di Blynk. Sertakan timestamp uptime untuk event sebelum NTP dan holdover bila berlaku. Catat setiap hambatan atau record hilang. `BLOCKED`. |
| C Tahap 6 · Evaluasi, AT-06 | Protokol 30 buah baru dan format tabel kosong. OpenGL memberi demonstrasi statistik sintetis berlabel. | 30 buah fisik baru (10 per kelas) yang ditahan dari kalibrasi, training dan tuning. Label independen, data per buah dan matrix 3×3, jumlah kegagalan per kelas, akurasi all-attempt termasuk gagal, analisis ≥3 sumber kesalahan nyata dan solusi masing-masing. `BLOCKED`. |
| C Tahap 6 · Presentasi dan demo | Entry point dan daftar panduan tersedia. | Bahan presentasi 10 menit dan demo live sesuai instruksi dosen (tentatif). Identifikasi kontribusi dan tanggung jawab tiap anggota. `NOT RUN`. |

Sumber implementasi dan panduan: [rancangan](../../code_hardware/docs/02-architecture.md) · [wiring](../../code_hardware/docs/04-wiring.md) · [kontrak firmware](../../code_hardware/docs/06-firmware-contracts.md) · [dashboard](../../code_hardware/docs/08-blynk.md) · [matriks AT-01–AT-07](../../code_hardware/docs/09-testing.md#b-official-assignment--lecturer-module-test-matrix) · [status commissioning](005-physical-readiness-checklist.md).

### Protokol hitung AT-06

1. Kunci 30 ID buah final dan labelnya sebelum menjalankan uji. Pisahkan ID beserta semua rotasi/ulangan dari kalibrasi, training dan validasi. Catat firmware, profil dan model yang dipakai.
2. Buat tabel 3×3 dari ground truth × prediksi `Mentah`, `Setengah Matang`, `Matang`. Laporkan `Unknown`, timeout, jam, abort dan hasil hilang per baris kelas di tabel samping. Jangan memberi kelas palsu untuk melengkapi tabel. Cocokkan total tabel 3×3 plus jumlah gagal prediksi ke 30. Buat hasil akhir sortir yang membedakan benar klasifikasi dari benar mendarat. Buah yang prediksinya benar tetapi mendarat salah tetap gagal pada akurasi ujung ke ujung.
3. Untuk 30 buah yang ditetapkan, akurasi kelas = jumlah diagonal prediksi / 30 × 100%. Akurasi sortir ujung ke ujung = jumlah buah yang benar dari klasifikasi sampai landing / 30 × 100%. Jika memakai lebih dari 30 sesuai soal, gunakan total buah sah yang benar-benar dijalankan dan laporkan jumlah per kelas. Ulangan/tindakan pemulihan ditautkan ke percobaan awal tanpa menghapus kegagalan. Tidak ada angka hasil karena sesi fisik belum berlangsung. [Protokol pemisahan dataset](../../code_hardware/docs/09-testing.md#c-strict-dataset-separation-policy-anti-data-leakage)

## D–E · Laporan dan pengumpulan

| Deliverable | Checklist pengisian dan status |
|---|---|
| BAB 1 | Latar belakang, rumusan masalah, tujuan, manfaat dan batasan. PDF final `BELUM DITEMUKAN` pada workspace yang diperiksa. |
| BAB 2 | Teori ESP32, TCS34725, HC-SR04, kedua servo, Blynk dan klasifikasi warna. Cantumkan sumber pustaka/datasheet dan sitasi pihak ketiga. `PENDING`. |
| BAB 3 | Diagram blok, flowchart, tabel pin, desain dashboard, rule dan threshold. Dokumentasi teknik tersedia sebagai bahan, versi as-built `PENDING`. |
| BAB 4 | Kode lengkap, penjelasan fungsi setup/loop/warna/ukuran/klasifikasi/servo/Blynk, foto rangkaian dan dashboard aktual. Source lokal tersedia; foto dan dashboard aktual `PENDING`. |
| BAB 5 | Uji warna, ukuran, servo, integrasi 15 buah, putus WiFi, 30 buah, confusion matrix dan ≥3 analisis penyebab beserta solusi. `PENDING_PHYSICAL_VALIDATION`. |
| BAB 6 | Kesimpulan berdasarkan hasil dan saran pengembangan. `PENDING` sampai BAB 5 memiliki data. |
| Lampiran dan paket akhir | Folder `PAS_PenyortirJeruk_NamaKelompok_NIM` dalam ZIP/Google Drive, PDF, kode `.ino` dan pendukung, screenshot Blynk aktual serta video demo maksimal 3 menit bila ada. Cantumkan kontribusi anggota, sitasi, link video bila tersedia, dan ketentuan absensi UAS. `PENDING`. |
| Kode program `.ino` | Snapshot `18r3` memuat [OrangeSorter.ino](../018-hardware-diagnostics-and-integration-prep/final/arduino-ino/OrangeSorter/OrangeSorter.ino), `src/**`, versi library dan manifest. Arsip 018 melaporkan build/link melalui PlatformIO `.ino` converter. Arduino IDE/CLI asli dan final bundle setelah kalibrasi/model tetap menunggu. Verifikasi format `.ino` beserta folder pendukung dengan dosen sesuai catatan operator. |

Pencarian terarah di workspace lokal mencantumkan sketch arsip dan screenshot confusion matrix simulasi, tanpa menemukan PDF laporan final, paket submission, video atau bukti live dashboard dalam jalur yang diperiksa. Ketentuan akademik berasal dari DOCX dan status runtime berasal dari bukti domain terkait. [Laporan acceptance 018](../018-hardware-diagnostics-and-integration-prep/final/005-final-acceptance.md) · [Temuan C-09](evidence/commissioning-review.md#c-09--oled-opsional-di-mvp-tetap-wajib-di-acceptance-pas)

Langkah berikutnya untuk domain ini adalah menyiapkan lembar pencatatan yang dipasangkan dengan ID test fisik pada checklist sebelum sesi uji yang berizin. Penerimaan tetap menunggu penutupan blocker commissioning dan bukti asli Stage 17–18.
