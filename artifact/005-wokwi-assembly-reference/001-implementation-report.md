# Wokwi Assembly Reference — implementasi MVP v1

12 Desember 2026, 09:50–10:04 WIB. Codex. **`VERIFIED` untuk referensi statis.** Runtime Wokwi `NOT RUN`. Bench `PENDING_PHYSICAL_VALIDATION`. Doni memberi `ACCEPT STAGE 4 LOCAL IMPLEMENTATION AND VERIFICATION` dan `APPROVE WOKWI ASSEMBLY IMPLEMENTATION`. Stage 1–4 tetap `PARTIAL`.

Baseline `master` di `89e05c1a25a2f7be879b9d2321c39224c37d5be2` dengan implementasi Stage 1–4 di working tree. Pekerjaan ini mencakup referensi assembly, panduan tanpa solder dan pemeriksaan statis. Persyaratan OLED PAS tetap dicatat di luar MVP fisik. [Stage 4](../004-stage-04-actuators/002-implementation-report.md) · [STD-WOKWI-01–04](../../PROJECT_BASELINE.md#9-wokwi-assembly-reference--locked) · [Indeks progres](../README.md)

## Hasil dan keputusan

| File | Perubahan |
|---|---|
| [Diagram MVP](../../code_hardware/diagram.json) dan [konfigurasi utama](../../code_hardware/wokwi.toml) | Area A–E, part native dan custom TCS34725 terpasang, 19 jenis barang tercakup, dua resistor cadangan lepas, satu firmware produksi. |
| [Panduan wiring](../../code_hardware/docs/04-wiring.md) | Soket P1–P8/G1–G8, jenis konektor, pin, lubang breadboard, langkah pemasangan tanpa solder dan checklist pra-daya. |
| [Pemetaan 19/19 dan keterbatasan](../../code_hardware/docs/05-wokwi.md) | Identitas part/label, pemisahan virtual dan fisik, serta cara memilih proyek utama atau fixture. |
| [Fixture historis smoke 02](../../code_hardware/simulation/wokwi/fixtures/smoke_02_i2c_legacy/diagram.json) dan [konfigurasi fixture](../../code_hardware/simulation/wokwi/fixtures/smoke_02_i2c_legacy/wokwi.toml) | Salinan byte-identik diagram sebelumnya dengan target smoke lama dan path yang disesuaikan. [Fixture akademik smoke 05](../../code_hardware/simulation/wokwi/fixtures/smoke_05_oled/diagram.json) tetap tersedia secara terpisah. |
| [Pemeriksa diagram](../../code_hardware/scripts/check_wokwi_assembly.py) | Memeriksa semua endpoint/warna, kelompok lubang breadboard, net daya, pembagi, tipe part dan referensi produksi. |
| [Visual wiring SVG](evidence/wiring-preview.svg) | Render statis dari file diagram final dengan koordinat dan routing yang direkonstruksi serta label soket fisik. SVG memuat hash diagram sumber. |
| [README firmware](../../code_hardware/README.md), [roadmap](../../code_hardware/docs/10-development-roadmap.md#wokwi-assembly-reference--after-stage-4), [matriks keterlacakan](../../code_hardware/docs/11-requirements-traceability.md) dan [indeks](../README.md) | Jalur proyek baru, jadwal assembly dan status verifikasi aktual. |

- `rail_b:VCC` dan `star:GND` adalah titik fan-out virtual. Pilihan untuk memakai anotasi fisik pada charger, terminal, kapasitor dan konektor menghindari pin/part Wokwi yang tak didukung. Probe lint menolak tipe kapasitor, terminal block dan pin header yang dicoba. Status virtual/fisik tiap barang ada di tabel pemetaan. [Format diagram](https://docs.wokwi.com/diagram-format) · [Anotasi teks](https://docs.wokwi.com/parts/wokwi-text)
- Dua suplai positif terpisah. ESP32 3V3 memasok TCS melalui rail atas. P4/G4 hanya memberi suplai ke HC-SR04 dan C3 lewat strip 21/23 pada sisi f–j. Kedua servo mendapat daya langsung dari P/G. ESP32 VIN tidak terhubung. G5 mengikat GND ESP32 ke star GND dan G8 memberi referensi GND ke rail atas breadboard.
- ECHO mentah menempati strip 4 a–e. R1 1,2 kΩ menghubungkannya ke strip 10 a–e yang menuju D18. R2 2 kΩ menghubungkan strip 10 ke strip 16 yang menuju GND. Nominal 3,125 V berasal dari perhitungan pembagi, sehingga level dan transien tetap perlu diperiksa pada bench. Polaritas C1 + ke P5 dan − ke G6. C2 dan C3 100 nF masing-masing paralel di terminal dan dekat HC-SR04.
- Preset jarak virtual HC-SR04 adalah 16,5 cm, mengikuti nilai desain 165 mm. Batasan model sensor dan servo tetap dicatat. [Model HC-SR04](https://docs.wokwi.com/parts/wokwi-hc-sr04) · [Model resistor](https://docs.wokwi.com/parts/wokwi-resistor) · [Model servo](https://docs.wokwi.com/parts/wokwi-servo)

## Verifikasi aktual

Perintah di bawah dijalankan dari `code_hardware/`. Ringkasan ini disimpan di repository. Log lengkap sesi tersedia di `/tmp/orange-assembly.zuMvNP/`.

| Pemeriksaan | Perintah atau bukti | Hasil |
|---|---|---|
| Lint MVP | `wokwi-cli lint --offline .`, CLI 0.29.1 | Exit 0, **0 error**. Dua peringatan untuk resistor cadangan tanpa sambungan. Tiga info tipe part (ESP32 DOIT, VCC, GND). |
| Lint fixture | `wokwi-cli lint --offline simulation/wokwi/fixtures/smoke_02_i2c_legacy` dan perintah yang sama pada `simulation/wokwi/fixtures/smoke_05_oled` | Keduanya exit 0. Tiga info pada legacy dan satu info pada smoke 05. |
| Konektivitas dan pin | `python scripts/check_wokwi_assembly.py` | Exit 0, **27 koneksi**, termasuk empat kaki resistor dan dua link Serial Monitor. Cek 19 baris mapping, path BIN/ELF/WASM pada ketiga proyek, dan hash sumber SVG lulus. |
| Uji negatif checker | Jalankan checker pada salinan JSON di direktori sementara, dengan satu perubahan per salinan | ECHO langsung ke D18, penyatuan rail positif, daya S1 dipindah ke breadboard, dan OLED tambahan masing-masing ditolak dengan exit 1. Membalik urutan endpoint serial yang ekuivalen diterima dengan exit 0. |
| Native regression | `pio test -e native` | Exit 0, **59/59**. |
| Build | `pio run -e esp32doit-devkit-v1 -e smoke_02_i2c_scan -e smoke_03_tcs34725 -e smoke_04_hcsr04 -e smoke_05_oled -e smoke_06_servo_s1 -e smoke_07_servo_s2` | Exit 0, **7/7**. Konfigurasi utama menunjuk build produksi. Main saat ini menjalankan boot produksi. |
| Integritas | `git diff --check`, hash file awal di luar cakupan, dan `cmp` diagram lama terhadap salinan fixture | Exit 0. Driver dan kontrak Stage 1–4, PlatformIO, GPIO, konstanta, BOM, chip WASM, fixture akademik, dan OpenGL dipertahankan. |
| Runtime Wokwi | Pemeriksaan ketersediaan `WOKWI_CLI_TOKEN` tanpa membaca nilainya | **`NOT RUN`**. Render statis memberi visual untuk review. |
| Bench atau flashing | Di luar izin siklus ini | Bench **`PENDING_PHYSICAL_VALIDATION`**. Tegangan charger, proteksi, kecocokan mekanis terminal/pigtail, arus servo dan kestabilan rail belum dibuktikan. |

Review independen memeriksa paritas pin, kapasitor, resistor, daya dan pemisahan fixture. Masukannya menghasilkan penjelasan fit terminal tanpa solder, pengukuran ECHO dengan probe osiloskop saat D18 masih lepas, perapian routing visual, dan penerimaan urutan endpoint serial yang ekuivalen pada checker. Skill `using-superpowers`, `executing-plans`, `requesting-code-review` dan `verification-before-completion` diterapkan manual dari Superpowers lokal. Catatan dan checklist memakai Markdown lokal.

## Handoff

Tinjau [visual](evidence/wiring-preview.svg) bersama [panduan pin-by-pin](../../code_hardware/docs/04-wiring.md) sebelum perakitan fisik. Pemeriksaan awal bench memerlukan izin terpisah, prosedur validasi daya dan proteksi, serta horn terlepas. Stage 5 belum dimulai. Full-system integration testing tetap pada Stage 17.
