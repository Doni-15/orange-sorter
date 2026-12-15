# Stage 16 — Empirical Fault & Jam Qualification Protocol (`PENDING_PHYSICAL_VALIDATION`)

**Waktu:** `2026-12-14T07:25:00+07:00` (WIB)  
**Status Eksekusi:** **`PENDING_PHYSICAL_VALIDATION`** *(belum dijalankan pada hardware fisik; tidak ada flashing, arming, atau aktivasi servo)*  
**Gate Proyek:** Production timing gate **`OPEN`** · Production firmware **`DISARMED`**

---

## 1. Prasyarat Keselamatan Bench Wajib (Sebelum Pengujian Fisik Apa Pun)

1. Persetujuan eksplisit Doni untuk bench session & flashing.
2. Verifikasi fisik lengkap berdasarkan `artifact/005-wokwi-assembly-reference/final/wiring-guide.md`:
   - Voltage divider `ECHO` 5 V -> 3,3 V (`1 kΩ` / `2 kΩ`) terverifikasi dengan multimeter sebelum menyalakan ESP32.
   - Rail servo terpisah (`5 V >= 2–3 A`, `V_load >= 4,75 V`) dengan **common/star GND** ke ESP32.
   - Emergency power cut-off fisik (saklar/cabut PSU Rail B) mudah dijangkau operator — **software stop bukan hardware E-STOP** dan **power loss safety tidak dijamin hanya oleh firmware**.
3. Stage 5B (kalibrasi sensor & endpoint mekanis S1/S2), Stage 10C (verifikasi timing Option A di ESP32 nyata), dan kalibrasi batas waktu jam (`JamDetectionPolicy`) telah disiapkan di bench dengan buah uji terkontrol (terpisah dari 30 jeruk uji akhir BAB 5).

---

## 2. Daftar Eksperimen Kualifikasi Empiris (`E16-01` – `E16-06`)

| ID | Target Validasi | Prosedur Bench Aman | Data & Metrik Wajib Dicatat | Kriteria Lulus Fisik |
|---|---|---|---|---|
| `E16-01` | **Kalibrasi Window Dugaan Jam (`MissingConfirmedExit`, `PersistentChamberOccupancy`)** | Uji 10 pelepasan normal (ukuran Kecil/Sedang/Besar) pada ramp `14°` untuk mengukur distribusi waktu aktual `t_exit` (`ReleasingFruit -> confirmed exit`) dan `t_clear` (`exit -> emptyLive` stabil). Turunkan nilai `missingExitWindowMs`, `persistentPresenceWindowMs`, `gateClosureObstructionWindowMs` dengan margin aman di atas persentil ke-99 normal. | `t_exit` min/median/max/p99 per ukuran buah; jumlah false-jam pada 10 siklus normal; versi firmware & sudut ramp terukur. | `0` false-jam pada siklus normal; window jam berbatas dan terdokumentasi di tabel kalibrasi. |
| `E16-02` | **Simulasi Obstruksi Pelepasan (Inferred Jam pada `WaitingSettle`)** | Gunakan penahan lunak (busa/pengganjal aman, bukan tangan di area servo!) untuk menahan buah di ruang ukur saat S1 membuka. Amati deteksi `MissingConfirmedExitJam`. | Waktu dari `commandedOpen` hingga `SystemState::Fault` + `MissingConfirmedExitJam`; posisi S1/S2 setelah fault; jumlah siklus gerak servo pasca-fault; tampilan OLED & Blynk `V7/V14`; catatan Serial CSV (`chamber_exit=0`, `invalidCount++`). | Masuk `Fault` dalam batas window; S1 tetap `holdCommand` (tidak auto-close menjepit buah), S2 tetap diam, **0** auto-cycling; OLED & `V7` tampilkan status fault; `V14=0`; tidak masuk hitungan kategori valid. |
| `E16-03` | **Pemutusan Sensor Saat Operasi (`TCS34725` I²C & `HC-SR04` ECHO/TRIG)** | Putus kabel SDA/SCL (atau matikan modul TCS34725) dan uji secara terpisah pemutusan ECHO HC-SR04 saat sistem berada di `Idle` dan `Measuring`. | Waktu deteksi fault; bukti tidak ada bus hang/watchdog reset; `maxTickDurationUs` pada osiloskop/logic analyzer terhadap batas Option A (`<= 4 ms` healthy, `<= 8 ms` held color fault cleanup); konfirmasi `abandon()` saat `hold.allowsWire() == false`. | Sistem masuk `Fault` deterministik tanpa hang/WDT reset; tidak ada false-empty/false-exit dari timeout ECHO; Option A terpenuhi. |
| `E16-04` | **Kontrol Keamanan Remote `V4` Saat Fault & Recovery Operator Lokal** | Saat sistem sedang dalam `Fault` (dari `E16-02`/`E16-03`), kirim `V4=1` dari Blynk Mobile/Web berulang kali, lalu reconnect WiFi/Blynk. Setelah itu bersihkan obstruksi fisik, periksa readiness, dan lakukan otorisasi recovery lokal + rehome. | Log penolakan `V4=1` (`HardwareFaultActive`/`LocalGateBlocked`), status `V14=0` tetap bertahan setelah reconnect, daftar prasyarat recovery yang gagal sebelum pembersihan, serta transisi bersih `Fault -> Uninitialized (rehome) -> Idle` hanya setelah seluruh 8 prasyarat terpenuhi. | Remote `V4=1` dan reconnect **0 kali** menghapus fault atau menggerakkan servo; recovery hanya berhasil setelah inspeksi & otorisasi lokal; buah lama tidak dihitung ulang. |
| `E16-05` | **Fault Pasca Confirmed Exit (`ClosingGate` / `WaitingClearance` / `ReturningGuide`)** | Setelah buah melewati ruang ukur (`chamberExit == true`), picu kondisi fault/stop lokal sebelum siklus selesai di `LoggingAndReset`. Bandingkan counter lokal (`SortingCounters`), OLED, Serial CSV, Blynk `V3/V8/V9`, dan isi fisik wadah. | `cycleId`, `chamber_exit=1`, `disposition=FAULT`, delta `mentah/setengahMatang/matang/invalid`, isi fisik wadah. | Buah yang sudah keluar terhitung **tepat 1×** pada kategori keluarnya (`faultAfterExit=true`), tanpa hilang maupun terhitung ganda; tetap dicatat jujur bahwa `physicalBinArrivalConfirmed=false` sampai diverifikasi mata operator. |
| `E16-06` | **Isolasi Kegagalan Komunikasi (`AT-05` + Serial Backpressure) terhadap Keselamatan Lokal** | Matikan router WiFi hingga antrean offline terisi (`>64` buah atau kapasitas uji) dan uji kegagalan sinkronisasi saat sistem normal maupun saat fault bersamaan. | Kelanjutan sorting lokal saat offline/overflow, conservation accounting `OfflineRecordQueue`, prioritas `Fault` di atas status `OFFLINE` saat terjadi bersamaan. | WiFi/Blynk drop & queue overflow **tidak pernah** memicu fault atau menghentikan sorting lokal; bila terjadi bersamaan dengan fault mekanis/sensor, fault keselamatan tetap diprioritaskan penuh. |

---

## 3. Batasan Klaim Empiris (Anti-Fabrikasi)

- Pengujian native Stage 16 **bukan** bukti perilaku mekanis, arus stall servo, kelenturan buah, atau timing I²C/WiFi ESP32 fisik.
- Firmware tidak memiliki encoder posisi poros servo, sensor torsi, sensor arus stall, maupun sensor jatuh di wadah W1/W2/W3; seluruh diagnosis jam dari firmware wajib dilaporkan sebagai **inferred jam** dari sensor BOM terkunci dan diverifikasi secara fisik pada sesi bench ini.
