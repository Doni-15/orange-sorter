# Stage 15 — Empirical Qualification Protocol (ESP32 Offline Mode & Queue Replay)

**Status:** `PENDING_PHYSICAL_VALIDATION` (Wokwi runtime `NOT RUN`; physical ESP32 & live Blynk Cloud belum dieksekusi; Production timing gate `OPEN`; firmware produksi `DISARMED`)  
**Cakupan Akademik:** Soal PAS Tahap 5 (`AT-05` — mid-run WiFi disconnect, local sorting continuity, OLED `[OFFLINE]`/`[ONLINE]`, reconnect backlog flush).

---

## 1. Prasyarat Sebelum Eksekusi Fisik
1. Seluruh gate prasyarat fisik tertutup: Stage 5B (kalibrasi fisik), Stage 8B (model RF & golden-vector parity), Stage 10C (Option A timing qualification), Stage 13 (`E13-01`–`E13-04`), Stage 14 (`E14-01`–`E14-05`), serta persetujuan eksplisit Doni untuk bench/flashing/arming.
2. Kredensial WiFi 2.4 GHz & Blynk Auth Token ditempatkan **hanya** di `code_hardware/include/config/Secrets.hpp` (gitignored, tidak pernah di-commit).
3. Serial Monitor aktif di `115200 baud` untuk merekam log CSV 24-kolom permanen sebagai ground truth lokal.

## 2. Kasus Uji Empiris (`E15-01` – `E15-05`)

| ID | Skenario | Prosedur Eksekusi | Kriteria Lulus |
|---|---|---|---|
| `E15-01` | **`AT-05` Mid-Run Router/Hotspot Shutoff (15 Buah)** | Mulai penyortiran 15 jeruk saat WiFi & Blynk online; setelah buah ke-5, matikan hotspot/router hingga buah ke-12, lalu nyalakan kembali hotspot untuk buah ke-13–15. | Sortir lokal tidak pernah stall/berhenti; hitungan fisik wadah `W1/W2/W3` cocok 100% dengan Serial CSV & counters lokal; setelah reconnect, buah ke-6–12 ter-replay berurutan FIFO ke Blynk Terminal `V11` dengan timestamp asli (bukan waktu reconnect), dan `V3/V8/V9` cocok 100% dengan lokal. |
| `E15-02` | **Startup Tanpa WiFi (`UptimeOnly` Honesty)** | Boot ESP32 dengan router mati; sortir 5 buah; nyalakan router & tunggu NTP WIB sync; sortir 2 buah lagi. | 5 buah pertama di Blynk `V11` membawa `UP:<ms>ms` (nol fabricated NTP backfill); 2 buah setelah sync membawa timestamp WIB `YYYY-MM-DD HH:MM:SS`; sorting tidak pernah tertunda saat boot. |
| `E15-03` | **Offline Overflow (> 64 Buah) & Non-Blocking Continuity** | Uji dengan router mati melampaui kapasitas 64 record (atau fixture kapasitas terukur); pantau Serial CSV, counters, dan `OfflineQueueStatus`. | Penyortiran buah ke-65+ berjalan normal tanpa hang/reboot; `droppedOverflowCount` bertambah akurat; Serial CSV lokal merekam 100% buah; setelah reconnect, 64 record pertama di-replay FIFO dan counter `V3/V8/V9` menampilkan total terbaru (termasuk buah ke-65+). |
| `E15-04` | **Remote `V4=0` Pause Selama Replay Backlog & Rate-Limit Verification** | Akumulasi >= 10 buah offline, reconnect ke Blynk, lalu kirim `V4=0` dari Blynk App saat backlog sedang di-replay. | `V4=0` diterima segera tanpa menunggu backlog selesai; `OrangeSorter` berhenti aman; jarak antar `virtualWrite()` >= 100 ms tanpa banjir/disconnect server; max durasi tick `stepSync + cloud.tick` <= `4,000 µs` (Option A). |
| `E15-05` | **Heap & Stack Margin Saat WiFi + TLS + 64-Slot Queue Aktif** | Pantau `ESP.getFreeHeap()`, `ESP.getMinFreeHeap()`, dan `uxTaskGetStackHighWaterMark()` selama 30 menit siklus connect/disconnect/replay pada ESP32 fisik. | Nol alokasi heap dari `OfflineRecordQueue` / `CloudClient` (free heap stabil tanpa monotonic leak); stack high-water mark loop task tetap aman di atas margin minimum. |

## 3. Batasan Kejujuran Pelaporan
- Bukti native host, ASan/UBSan, dan kompilasi `.o` Xtensa pada Stage 15 **bukan** bukti kelulusan `E15-01`–`E15-05` maupun `AT-05`.
- Karena `Blynk.virtualWrite()` tidak menyediakan cloud ACK, verifikasi sampainya data di dashboard Blynk pada `E15-01`–`E15-04` wajib diverifikasi secara visual pada Blynk Web Console & Mobile App serta dibandingkan terhadap Serial CSV lokal.
