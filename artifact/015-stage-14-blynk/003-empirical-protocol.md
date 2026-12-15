# Stage 14 — Empirical Qualification Protocol: Blynk Transport, Option A Timing & Remote `V4` Safety

**Status:** `PENDING_PHYSICAL_VALIDATION` (Protokol disiapkan di Stage 14; **BELUM** dijalankan di hardware fisik, Wokwi runtime, maupun live Blynk Cloud. Production timing gate tetap `OPEN`, firmware produksi tetap `DISARMED`.)  
**Prasyarat:** Izin bench terpisah, Stage 13 empirical protocol (`E13-01`–`E13-04`) selesai, akun/template Blynk dikonfigurasi sesuai [`002-dashboard-configuration-guide.md`](002-dashboard-configuration-guide.md), dan `include/config/Secrets.hpp` lokal (gitignored) terisi.

---

## 1. Tujuan Pengukuran Empiris

Audit terhadap library terkunci `blynkkk/Blynk@1.4.0` menunjukkan bahwa:
- `BlynkProtocol::run()` memanggil `conn.connect()` secara sinkron (blocking DNS + TCP hingga `6–12 s`, atau TLS handshake hingga `30 s` pada `BlynkSimpleEsp32_SSL.h`) dan `client->readBytes()` hingga `6 s`.
- `BlynkProtocol::sendCmd()` memiliki spin-wait blocking jika pemanggilan melampaui `BLYNK_MSG_LIMIT = 15 msg/s` (`~67 ms`).
- `BlynkProtocol::virtualWrite()` tidak menyediakan ACK delivery cloud.

Oleh karena itu, integrasi adapter ESP32 ke `Blynk@1.4.0` **tidak boleh** dimasukkan ke loop produksi armed sebelum pengukuran berikut lulus gate Option A (**healthy tick ≤ 4,000 µs, healthy gap ≤ 5,000 µs**).

---

## 2. Prosedur Pengukuran (Pisahkan Wokwi Virtual vs ESP32 Fisik)

### E14-01 — Isolasi `Blynk.config()` & Koneksi Awal (Di Luar Armed Loop)
1. Verifikasi bahwa `Blynk.begin()` dan `Blynk.connect()` **tidak pernah** dipanggil pada jalur runtime non-blocking.
2. Ukur durasi `micros()` dari `Blynk.config()` dan fase koneksi TCP/TLS (`port 443` vs `80`) saat:
   - (a) WiFi OFF
   - (b) WiFi ON tetapi WAN mati / DNS gagal
   - (c) Token auth sengaja salah (`BLYNK_INVALID_TOKEN`)
   - (d) Token valid dan Blynk Cloud reachable
3. **Kriteria:** Jika durasi `conn.connect()` melebihi `4,000 µs` (sangat mungkin pada DNS/TCP/TLS), maka koneksi awal & reconnect **wajib** dibatasi hanya di fase quiescent/maintenance (non-armed) atau diisolasi melalui arsitektur terpisah yang disetujui Doni.

### E14-02 — Latensi `Blynk.run()` & Rate-Limited `virtualWrite()` (`minWriteIntervalMs >= 100 ms`)
1. Setelah sesi Blynk `CONNECTED`, jalankan 500+ tick (cadence 4 ms) dengan pengiriman batch 14 pin (`1 write per slot`, jeda `>= 100 ms`).
2. Catat `min / p95 / max µs` untuk:
   - (a) `Blynk.run()` saat idle (tidak ada paket masuk)
   - (b) `Blynk.run()` saat menerima `BLYNK_WRITE(V4)`
   - (c) `Blynk.virtualWrite()` satu pin (`Int`, `Double`, `String <= 116 B`) dengan jarak `>= 100 ms`
3. Verifikasi `timingOverrunCount` terhadap batas `4,000 µs` dan pastikan spin-wait `BLYNK_MSG_LIMIT` tidak pernah terpicu.

### E14-03 — Verifikasi Paritas Datastream `V0–V14` & Kejujuran Delivery
1. Publikasikan 9 kombinasi valid `(Maturity × Size)` + 1 `Rejected` + 1 `Fault` melalui fixture bench aman (aktuator terlepas / disarmed).
2. Verifikasi setiap pin `V0–V3, V5–V14` di Blynk Web Console dan Mobile App cocok 1:1 dengan `SortingOutcomePipeline::displayView()` dan Serial CSV 24-kolom:
   - `V1` dalam `cm` (`mm / 10.0`), `V0/V5/V6` tidak menulis `0` saat measurement tidak tersedia.
   - `V8/V9/V3` cocok 1:1 dengan `SortingCountersSnapshot`.
   - `V11` tampil utuh tanpa terpotong pada widget Terminal (`<= 116 B`).
3. Uji putus internet/router di tengah batch publikasi dan saat reconnect: verifikasi tidak ada duplikasi baris `V11` dan status + counter tersinkron ulang.

### E14-04 — Uji Keamanan Remote Auto Mode (`V4`)
1. Set switch `V4 = 1` di Blynk saat ESP32 **offline**, lalu nyalakan koneksi (retained `V4 = 1`): verifikasi firmware **MENOLAK** retained auto-enable (`StaleCommand`) dan tetap aman.
2. Saat firmware masih `DISARMED` atau `calibrationReady == false` atau `modelReady == false` atau `hardwareFault == true`: toggle `V4 = 1` live → verifikasi **DITOLAK**, `V14` tetap `0`, dan tidak ada pulsa PWM aktuator.
3. Saat bench aman siap & `V4 = 0` dikirim: verifikasi pause/stop langsung aktif (`enabled=false, stop=true`) sesuai batas respons stop lokal (`<= 18,000 µs` di fase held).

### E14-05 — Isolasi Offline Sorting
1. Matikan router di tengah siklus sortir bench aman: verifikasi `OrangeSorter`, `SortingCounters`, dan `SortingEventLogger` tetap menyelesaikan siklus 100% tanpa stall, lalu catat kebutuhan Stage 15 ring buffer bila >1 buah selesai selama offline.

---

## 3. Aturan Keamanan Bukti
- **Dilarang keras** merekam `BLYNK_AUTH_TOKEN`, password WiFi, atau IP/SSID privat pada Serial log, screenshot, maupun file artifact.
- Catat hasil **Wokwi Simulation**, **Physical ESP32 Bench**, dan **Live Blynk Cloud** pada tabel yang terpisah secara eksplisit.
