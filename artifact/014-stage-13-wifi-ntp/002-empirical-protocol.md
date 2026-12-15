# Stage 13 — Empirical Qualification Protocol: WiFi Reconnect, NTP Sync & Option A Timing

**Status:** `PENDING_PHYSICAL_VALIDATION` (Protocol disiapkan di Stage 13; **BELUM** dijalankan di hardware fisik maupun Wokwi runtime. Production timing gate tetap `OPEN`, firmware produksi tetap `DISARMED`.)  
**Prasyarat:** Izin bench terpisah, ESP32 DOIT DevKit V1 + akses AP 2.4 GHz (atau Wokwi `"Wokwi-GUEST"` channel 6 sebagai uji virtual terpisah), dan kredensial lokal pada `include/config/Secrets.hpp` (gitignored, tidak pernah direkam dalam log).

---

## 1. Tujuan Pengukuran Empiris

Hasil inspeksi SDK Arduino-ESP32 `4.30312.261116` (3.3.12) menunjukkan bahwa beberapa API jaringan memiliki lock internal (`LOCK_TCPIP_CORE()`), IPC WiFi/netif, atau potensi blocking (`WiFi.STA.begin()` hingga `1,000 ms`, `WiFi.mode()` kalibrasi RF, `STAClass::disconnect()` hingga `1,000 ms`). Oleh karena itu, kontrak timing Option A (**healthy tick ≤ 4,000 µs, healthy gap ≤ 5,000 µs**) **tidak boleh diklaim lulus** hanya dari simulasi native.

---

## 2. Prosedur Uji (Terpisah antara Wokwi Virtual & ESP32 Fisik)

### E13-01 — Cold Boot & WiFi Init Timing (Di Luar Armed Loop)
1. Pastikan `WiFi.setAutoReconnect(false)` dan `WiFi.persistent(false)` dipanggil sebelum `WiFi.mode(WIFI_STA)`.
2. Ukur durasi `micros()` untuk `WiFi.mode(WIFI_STA)` dan `WiFi.begin(ssid, pass)` saat AP **OFF** dan saat AP **ON**.
3. Catat `min / p95 / max µs`. **Kriteria:** Init WiFi tetap diisolasi pada fase startup/maintenance (tidak pernah dipanggil dari armed `OrangeSorter::tick()`).

### E13-02 — Non-Blocking Poll & Reconnect Tick Duration (`Option A ≤ 4,000 µs`)
1. Setelah `WIFI_STA` aktif, jalankan loop 1.000+ tick (cadence 4 ms) pada 4 kondisi:
   - (a) `Disconnected / BackoffWait` (AP mati)
   - (b) `Connecting` (`WiFi.status()` polling saat AP mati sampai timeout)
   - (c) `Connected` (`WiFi.status()` + `WiFi.localIP()` polling)
   - (d) Transisi `BackoffWait -> Connecting` (`esp_wifi_connect()` / `WiFi.begin()` reconnect)
2. Catat `min / p95 / max µs` durasi tick & start-to-start gap serta jumlah `timingOverrunCount > 4,000 µs`.
3. **Kriteria lulus gate:** `max(tickUs) <= 4,000 µs` dan `max(gapUs) <= 5,000 µs` pada seluruh kondisi yang diizinkan berjalan saat armed. Jika `esp_wifi_connect()` atau `configTime()` melampaui `4,000 µs`, operasi tersebut wajib dibatasi hanya pada fase maintenance/quiescent atau dipisahkan ke skema yang disetujui Doni sebelum arming.

### E13-03 — NTP Synchronization, Holdover & Reconnect Recovery
1. **Startup tanpa internet (AP mati):** verifikasi sistem menyelesaikan boot lokal, `wallClockValid == false`, `timestampIso == ""`, mode `UPTIME_MS`, dan tidak ada hang.
2. **AP hidup tanpa internet (router tanpa WAN):** verifikasi `wifiConnected == true`, `hasValidIp == true`, `internetStatus == NtpUnreachable` setelah `syncTimeoutMs`, `ntpSynchronized == false`, retry mengikuti bounded backoff tanpa flooding.
3. **AP hidup dengan internet (`pool.ntp.org` / `time.nist.gov`):** verifikasi `ntpSynchronized == true`, bandingkan `utcIso8601` & `localWibIso` (`UTC+7`) terhadap jam referensi independen (`|error| <= 2 s`), dan catat waktu dari `Connected` hingga `Synchronized`.
4. **Disconnect pasca-sync (matikan AP 5 menit):** verifikasi `wifiConnected == false`, `wallClockValid == true` (`TimestampSource::WallClockHoldover`), drift jam lokal selama 5 menit `< 2 s`, dan reconnect otomatis setelah AP hidup kembali tanpa duplikasi `CycleOutcome` atau gangguan sorting lokal.
5. **Pre-sync event immutability:** pastikan event yang dibuat sebelum sync pertama tetap `UptimeOnly` (tidak di-backfill dengan timestamp palsu).

### E13-04 — Coexistence dengan Acquisition & Servo Timing (`10A/10C`)
1. Jalankan siklus pengukuran TCS34725 + HC-SR04 + S1/S2 (disarmed/bench aman) bersamaan dengan WiFi disconnect/reconnect burst.
2. Verifikasi nol pelanggaran `kHealthyTickUs`, `kHeldColorFaultTickUs`, `kSizePingIdleUs >= 61,000 µs`, dan `kMeasurementPublicationDeadlineMs < 2,500 ms`.

---

## 3. Larangan & Keamanan Bukti
- **Jangan pernah** mencatat `SSID` privat, `password`, atau `BLYNK_AUTH_TOKEN` dalam log Serial, tangkapan layar, atau file artifact.
- Pisahkan hasil **Wokwi Simulation** dan **Physical ESP32 Hardware** dalam tabel terpisah.
