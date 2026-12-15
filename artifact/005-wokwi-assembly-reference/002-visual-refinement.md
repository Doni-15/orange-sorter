# Wokwi Assembly Reference — penyempurnaan visual

12 Desember 2026, 10:18–10:27 WIB dan handoff 11:07 WIB. Codex. **VERIFIED untuk tata letak statis dan kesetaraan konektivitas.** Doni menerima pemeriksaan konektivitas statis secara provisional dan meminta perapian visual. Stage 1–4 tetap PARTIAL. [Implementasi awal](001-implementation-report.md) · [Indeks progres](../README.md)

Baseline kerja pada branch master di commit 89e05c1a25a2f7be879b9d2321c39224c37d5be2. Snapshot sebelum edit mencakup perubahan lokal Stage 1–4 dan assembly sebelumnya. Snapshot dibandingkan dengan kondisi sesudah edit.

## Hasil

- Diagram Wokwi menempatkan label sumber daya, soket P1–P8/G1–G8 dan kapasitor pada area terpisah dari jalur kabel. Jalur panjang menggunakan koridor di atas dan bawah modul. Label sensor berada di luar jalur konektornya. S1 SG90 memakai horn virtual tunggal berwarna krem. S2 MG996R memakai horn virtual ganda berwarna abu-abu. Keduanya mempertahankan model servo generik. [Diagram](../../code_hardware/diagram.json) · [Pratinjau tata letak](evidence/wokwi-refined.png) · [Format routing Wokwi](https://docs.wokwi.com/diagram-format) · [Atribut servo Wokwi](https://docs.wokwi.com/parts/wokwi-servo)
- SVG perakitan menunjukkan charger Infinix, terminal sekrup USB-C, dua common bus masing-masing dengan delapan soket, polaritas C1 1000 µF, C2 dan C3 100 nF, konektor servo dan kabel USB data ESP32. Ilustrasi SG90 dan MG996R memakai bentuk yang berbeda; horn 25T digambar terpisah. Tag kabel mengacu ke baris pin-by-pin yang sudah ada. Ilustrasi tidak berskala. [Panduan wiring](../../code_hardware/docs/04-wiring.md) · [SVG perakitan fisik](../../code_hardware/docs/figures/wiring-physical.svg)
- Bentuk fisik yang tidak tersedia sebagai part Wokwi tetap berlabel pada diagram dan diperjelas di SVG, memakai komponen teks yang didukung. Panduan wiring yang ada memuat SVG dan dokumentasi Wokwi menunjuk pratinjau terbaru. Ilustrasi perlu dicocokkan dengan orientasi dan label komponen aktual. [Anotasi Wokwi](https://docs.wokwi.com/parts/wokwi-text) · [Dokumentasi Wokwi](../../code_hardware/docs/05-wokwi.md)

## Bukti perubahan

| Pemeriksaan | Bukti |
|---|---|
| Lint sebelum dan sesudah | Dari code_hardware, dua eksekusi wokwi-cli lint --offline . keluar 0. Diff log kosong. Keduanya 0 error, dua warning untuk resistor cadangan tanpa sambungan dan tiga info tipe part. |
| Konektivitas sebelum dan sesudah | python scripts/check_wokwi_assembly.py keluar 0 pada keduanya. Perbandingan JSON membuktikan 27 pasangan endpoint beserta warna identik, keempat sambungan $bb identik, ID dan tipe part identik, serta posisi objek bb/r1/r2 identik. OLED/LCD tetap di luar diagram MVP. |
| Pemeriksaan visual | rsvg-convert menghasilkan PNG SVG perakitan dan rekonstruksi lokal layout diagram. PNG diperiksa langsung, termasuk pemisahan judul, ruang label dari kabel, posisi terminal dan polaritas. [Pratinjau statis](evidence/wokwi-refined.png) |
| Integritas workspace | SHA-256 file awal di luar diagram, panduan dan indeks identik. git diff --check berhasil. Firmware, dependency, konfigurasi build, GPIO, BOM dan OpenGL dipertahankan. |
| Build dan runtime | Build tidak diulang karena hash source dan konfigurasi build identik. Runtime Wokwi NOT RUN. Pratinjau tata letak berasal dari rekonstruksi lokal atas diagram.json. Bench fisik tetap PENDING_PHYSICAL_VALIDATION. |

SHA-256 27 urutan endpoint/warna (JSON ringkas) identik sebelum/sesudah:

    8596a6dff37eb537d522d07b7648064ce7b23f718518b431d42d5f46b9807038

SHA-256 diagram final dan pratinjau hasil render:

    8223b6c23e472492a76d9731174b9229570eafbcf58f2aea008dbb803d9803ce  diagram.json
    98b7c14f5581a27cd117ec3bf46a3df1a057a25b270a0a418347cdb5163426b0  wokwi-refined.png

Skill verification-before-completion digunakan secara manual dari Superpowers lokal. Langkah berikutnya adalah review visual oleh Doni. Validasi daya dan perakitan fisik menunggu izin bench terpisah. Stage 5 belum dimulai.
