# Stage 14 — Panduan Konfigurasi Dashboard Blynk (`V0–V14`)

> [!IMPORTANT]
> Dokumen ini adalah **panduan konfigurasi pre-deployment** yang disinkronkan dengan `include/config/BlynkConfig.hpp`, `docs/08-blynk.md`, dan implementasi Stage 14 (`CloudClient`). **Belum ada akun/device cloud aktual yang dibuat secara otomatis dan tidak ada tangkapan layar dashboard buatan.** Pembuatan Template/Device di `blynk.cloud` dan pengambilan tangkapan layar aktual dilakukan oleh tim saat tahap integrasi live (Stage 17).

---

## 1. Setup Template & Device di Blynk.Console (`blynk.cloud`)

1. Masuk ke [Blynk.Console](https://blynk.cloud/) menggunakan akun tim proyek Orange Sorter (verifikasi kuota aktif Free Plan pada akun: minimal 15 datastream, 1 device, Web + Mobile dashboard).
2. Buka **Developer Zone → Templates → + New Template**:
   - **Name:** `Orange Sorter`
   - **Hardware:** `ESP32`
   - **Connection Type:** `WiFi`
   - Simpan → catat **`BLYNK_TEMPLATE_ID`** dan **`BLYNK_TEMPLATE_NAME`**.
3. Setelah seluruh datastream `V0–V14` (§2) dikonfigurasi dan disimpan, buka **Devices → + New Device → From template** → pilih `Orange Sorter` → beri nama mis. `OrangeSorter-ESP32-01` → catat **`BLYNK_AUTH_TOKEN`**.
4. Salin `code_hardware/include/config/Secrets.hpp.example` menjadi `code_hardware/include/config/Secrets.hpp` (file ini **gitignored** — **JANGAN PERNAH** commit, tampilkan di log Serial, atau simpan token asli ke dalam `artifact/`):
   ```cpp
   #define BLYNK_TEMPLATE_ID   "TMPL_REPLACE_ME"
   #define BLYNK_TEMPLATE_NAME "Orange Sorter"
   #define BLYNK_AUTH_TOKEN    "REPLACE_WITH_BLYNK_AUTH_TOKEN"
   ```

---

## 2. Tabel Datastream Virtual Pin (`V0–V14` — SSOT `BlynkConfig.hpp`)

Konfigurasikan tepat 15 datastream berikut pada tab **Datastreams → + New Datastream → Virtual Pin**:

| VPin | Nama Datastream | Data Type | Min | Max | Default | Units | Arah | Catatan Semantik & Keamanan |
|---|---|---|---|---|---|---|---|---|
| `V0` | `Red` | `Integer` | `0` | `65535` | `0` | `cnt` | ESP → Cloud | Kanal R rata-rata 10× TCS34725 (`uint16_t`). **Tidak ditulis** bila sensor tidak valid (bukan `0` palsu). |
| `V1` | `Diameter cm` | `Double` | `0.0` | `15.0` | `0.0` | `cm` | ESP → Cloud | Konversi `estimatedDiameterMm / 10.0`. **Tidak ditulis** bila ukuran invalid/NaN/out-of-range. |
| `V2` | `Maturity Category` | `Integer` | `-1` | `2` | `-1` | — | ESP → Cloud | Enum: `-1`=Unknown, `0`=Mentah (`W1`), `1`=Setengah Matang (`W2`), `2`=Matang (`W3`). |
| `V3` | `Matang Counter` | `Integer` | `0` | `9999` | `0` | `pcs` | ESP → Cloud | Counter kumulatif `W3` dari single `SortingCountersSnapshot` (confirmed chamber exit). |
| `V4` | `Auto Mode` | `Integer` | `0` | `1` | `0` | — | Cloud → ESP | **`0`=Pause/Stop**, **`1`=Request Auto**. Default **`0`** (fail-safe); retained `1` pasca reconnect ditolak firmware. |
| `V5` | `Green` | `Integer` | `0` | `65535` | `0` | `cnt` | ESP → Cloud | Kanal G rata-rata 10× TCS34725 (`uint16_t`). Tidak ditulis bila invalid. |
| `V6` | `Blue` | `Integer` | `0` | `65535` | `0` | `cnt` | ESP → Cloud | Kanal B rata-rata 10× TCS34725 (`uint16_t`). Tidak ditulis bila invalid. |
| `V7` | `System Status` | `String` | — | — | `UNINIT` | — | ESP → Cloud | Nilai: `READY`, `MEASURING`, `SORTING`, `HOLD`, `FAULT`, `UNINIT`. |
| `V8` | `Mentah Counter` | `Integer` | `0` | `9999` | `0` | `pcs` | ESP → Cloud | Counter kumulatif `W1` dari single `SortingCountersSnapshot`. |
| `V9` | `Setengah Matang Counter` | `Integer` | `0` | `9999` | `0` | `pcs` | ESP → Cloud | Counter kumulatif `W2` dari single `SortingCountersSnapshot`. |
| `V10` | `Servo Status` | `String` | — | — | `CMD S1:CLOSED S2:NA` | — | ESP → Cloud | Posisi **commanded** S1 (`OPENED`/`CLOSED` untuk siklus selesai) & S2 + target bin (bukan sudut terukur / bukti fisik mendarat). |
| `V11` | `Event Log` | `String` | — | — | `""` | — | ESP → Cloud | Baris log ringkas per buah (`<= 116 byte`, aman untuk `BLYNK_MAX_SENDBYTES=128`). |
| `V12` | `Size Category` | `String` | — | — | `Unknown` | — | ESP → Cloud | `Kecil`, `Sedang`, `Besar`, `Unknown` (ortogonal terhadap kematangan). |
| `V13` | `Business Grade` | `String` | — | — | `N/A` | — | ESP → Cloud | `Ekonomis`, `Standar`, `Premium`, `N/A` (`Matang+Kecil → W3 Ekonomis`). |
| `V14` | `System Ready LED` | `Integer` | `0` | `1` | `0` | — | ESP → Cloud | `0`=Not Ready/Disarmed/Fault/Paused, `1`=Ready (armed + calibrated + model ready + idle). |

---

## 3. Pemetaan Widget (Web Console & Mobile App)

| Kelompok | Widget | Virtual Pin | Konfigurasi Disarankan |
|---|---|---|---|
| **Status & Kontrol** | LED Widget | `V14` | ON=`1` (Hijau), OFF=`0` (Abu/Merah) |
| **Status & Kontrol** | Label / Value Display | `V7` | Teks status sistem (`READY`/`MEASURING`/`SORTING`/`HOLD`/`FAULT`) |
| **Status & Kontrol** | Switch | `V4` | OFF=`0` (`PAUSE`), ON=`1` (`AUTO`); matikan opsi *Show on/off labels* bila penuh |
| **Status & Kontrol** | Label / Value Display | `V10` | Menampilkan ringkasan posisi **commanded** S1/S2 |
| **Pengukuran & Klasifikasi** | Gauge | `V1` | Range `0.0 .. 15.0 cm`, presisi `0.1 cm` (`1` atau `2` desimal) |
| **Pengukuran & Klasifikasi** | Value Display (×3) | `V0`, `V5`, `V6` | Label `R`, `G`, `B` (0–65535) |
| **Pengukuran & Klasifikasi** | Value Display / Label (×3) | `V2`, `V12`, `V13` | `V2` (Maturity ID `-1..2`), `V12` (Size), `V13` (Business Grade) |
| **Counter Kategori** | Value Display (×3) | `V8`, `V9`, `V3` | `W1 Mentah (V8)`, `W2 Set.Matang (V9)`, `W3 Matang (V3)` — harus identik 1:1 dengan OLED |
| **Grafik Historis** | SuperChart | `V0`, `V5`, `V6`, `V1` | 4 datastream (RGB + Diameter cm); opsional tab kedua untuk counter `V8/V9/V3` |
| **Log Audit** | Terminal | `V11` | *Auto-scroll ON*, *Input line OFF* (read-only audit display) |

---

## 4. Batasan Blynk Free Plan & Protokol Bukti Akademik

1. **Kuota & Flood Rate:** Firmware Stage 14 membatasi pengiriman maksimal **1 write per slot dengan jeda `>= 100 ms`** (`<= 10 msg/s`, lebih rendah dari batas library `BLYNK_MSG_LIMIT = 15` dan batas flood server) serta hanya mempublikasikan **per siklus selesai / perubahan status**, tidak pernah di setiap iterasi `loop()`. Satu buah = maksimal 14 write → 15 buah uji integrasi = ≤ 210 pesan (sangat aman di bawah kuota bulanan Free Plan).
2. **Terminal Reset pada Free Plan:** Widget Terminal (`V11`) pada Free Plan terhapus saat aplikasi di-refresh. Oleh karena itu **Serial Monitor CSV 24-kolom (Stage 11)** tetap menjadi catatan audit permanen untuk tabel BAB 5, dan tangkapan layar Web + Mobile diambil langsung selama sesi uji integrasi Stage 17.
3. **Prioritas Mobile jika Kuota Widget Terbatas:** Jika akun gratis membatasi jumlah widget Mobile, tampilkan seluruh `V0–V14` pada Web Console dan prioritaskan `V0–V11 + V14` pada Mobile App.
