# Stage 10A — Checkpoint kelayakan transport I²C

**13 Desember 2026, WIB · Codex · BLOCKED pada gate kelayakan sebelum edit source.** Doni menerima baseline recovery dan menyetujui implementasi lokal 10A, diikuti 10B bila seluruh gate 10A lulus. Rencana mengharuskan proof timing sebelum wiring produksi dan menghentikan integrasi bila anggaran I²C gagal. Stage 10 keseluruhan `PARTIAL`. Production implementation 10A dan 10B `NOT STARTED`, 10C `PENDING`. [Rencana §5](001-integration-plan.md) · [Arsip recovery yang diterima](recovery/final/README.md)

## Baseline dan tindakan

- `Doni-15/orange-sorter`, branch `master`, HEAD `89e05c1a25a2f7be879b9d2321c39224c37d5be2`. Pemeriksaan memakai working tree lokal yang memuat perubahan pengguna dan koreksi Logger yang sudah diterima. Snapshot recovery diarsipkan dengan checksum source, laporan, diff dan evidence. Arsip Stage 9 masih lolos manifest historis.
- Superpowers lokal diterapkan manual melalui `executing-plans`, `test-driven-development`, `systematic-debugging`, `requesting-code-review` dan `verification-before-completion`. Urutan eksekusi adalah archive, regresi sebelum edit, pemeriksaan precondition timing, lalu tahap driver jika layak. Uji regresi dijalankan sebelum edit source. Counterexample pada precondition menghentikan pekerjaan sebelum RED–GREEN implementasi driver. Reviewer independen read-only memeriksa binary yang sama, mulai dari producer event ISR sampai reset, dan mengonfirmasi kontradiksi timeout 2 ms. 
- Artefak baru berada di folder Stage 10. Progress index dan matriks keterlacakan mencatat keputusan ini. Driver, entry point produksi, konfigurasi build, dependency, BOM 19/19, GPIO, wiring, geometri, serta source Stage 1–9 dipertahankan. [Manifest dan pemeriksaan](evidence/10a-integrity.txt)

## Blocker material

**Timeout 2 ms yang diusulkan tidak dapat menjadi batas durasi transaksi Wire utuh sebesar 4 ms.** Ini berasal dari fault path pada binary yang dipakai smoke 03. Satu owner Wire dan satu transaksi per tick mencegah interleaving software. Keduanya tetap memungkinkan fault path ini saat NACK datang dan bus tidak idle.

1. `ColorSensor` membaca register menggunakan repeated-start. `Wire.cpp::requestFrom()` meneruskan `_timeOutMillis` ke `i2cWriteReadNonStop`. HAL Arduino-ESP32 3.3.12 memilih `i2c_master_transmit_receive` sinkron di ESP-IDF 5.5.5 dengan `trans_queue_depth=0`. Build smoke 03 menautkan jalur ini. [ColorSensor](../../code_hardware/src/hardware/ColorSensor.cpp) · [Call graph binary](evidence/10a-wire-budget.txt)
2. ISR SDK mengantrekan event 2 (NACK) saat ACK_ERR tanpa memeriksa bus idle. `s_i2c_send_commands` mula-mula menunggu event dengan `xQueueReceive(timeoutTicks)`. Setelah NACK, ia mengambil `xTaskGetTickCount()` baru. Selama status `BUS_BUSY` masih set, disassembly menunjukkan perulangan dengan syarat `elapsedTicks <= timeoutTicks`. Setelah itu bus reset sinkron, termasuk sedikitnya dua panggilan `esp_rom_delay_us(5)`. Semuanya terjadi sebelum kontrol kembali ke tick aplikasi. Konfigurasi target memakai FreeRTOS 1 kHz. Log HAL Arduino yang dibahas sebagai risiko dalam review recovery dieliminasi oleh default build `CORE_DEBUG_LEVEL=0` pada jalur ini. Bukti overrun tidak bergantung pada log atau contention antar-owner. [Disassembly, header dan konfigurasi SDK](evidence/10a-wire-budget.txt)
3. **Counterexample analitis.** Jika tick aplikasi mulai 1 µs setelah tick RTOS 0, antrean mulai menunggu pada 20 µs, NACK diterima pada 1.200 µs dan status bus tetap sibuk, tunggu pertama berhasil sebelum cutoff 2.000 µs. Hitungan kedua dimulai pada tick RTOS 1 dan bertahan sampai tick RTOS 4. Ditambah dua delay reset, sedikitnya **4.009 µs** telah berlalu sejak awal tick sebelum overhead dan service actuator. Ini adalah witness urutan waktu dari cabang binary, tanpa klaim bahwa fault atau durasinya telah diukur pada perangkat.
4. **Menurunkan ke 1 ms juga memerlukan perubahan kontrak penjadwalan.** Timeout antrean dinyatakan dalam tick FreeRTOS. Bila mulai pada 920 µs dalam tick, wait satu tick dapat habis pada 1.000 µs. Read word sehat memerlukan 45 clock bus di 100 kHz, sekitar 450 µs sebelum overhead. Dengan peluncuran pada 910 µs, transfer sehat baru mungkin selesai pada 1.360 µs. Timeout nol tidak menunggu completion. Menjadwalkan transfer berdasar fase RTOS memerlukan bukti latensi dan starvation tambahan. [Replay analitis dan hasil aktual](evidence/10a-wire-budget.txt) · [Oracle](evidence/check-10a-wire-budget.py)

Pengukuran elapsed setelah transfer dapat menolak publikasi terlambat. Hal itu membiarkan tick yang sedang berlangsung terblokir selama jalur SDK belum kembali. Seluruh deadline tetap pada rencana asli. Target provisional tick ≤4 ms dan gap ≤5 ms, publikasi elapsed <2.500 ms, serta guard ≥61.000 µs setelah konsumsi echo atau cleanup. Skenario witness membuktikan pelanggaran target tick untuk kandidat transport sinkron. Gap >5 ms tidak diukur atau diinferensikan sebagai hasil aktual dari witness tersebut.

## Gate dan keterlacakan

| ID/domain | Kondisi, input dan expected | Hasil aktual dan status |
|---|---|---|
| V03 · baseline native | Working tree setelah recovery. Seluruh 151 test baseline lulus | Exit 0, 151/151 PASS, 0 tambahan. Regresi sebelum perubahan. [Log](evidence/10a-baseline-native.txt) |
| V03 · baseline sanitizer | Suite kompatibel dengan ASan/UBSan. Seluruh 151 test lulus | Exit 0, 151/151 PASS. Regresi sebelum perubahan. [Log](evidence/10a-baseline-sanitizer.txt) |
| V04 · build | Target produksi dan delapan smoke melalui konfigurasi terpasang | Exit 0, 9/9 PASS pada invokasi ulang build inkremental. Ini baseline entry point disarmed. [Log](evidence/10a-baseline-build.txt) |
| R01 / T01, T03 · analitis dan statis | Timeout kandidat 2 ms, delayed NACK, BUS_BUSY bertahan. Anggaran tick ≤4 ms harus bertahan pada fault path | **FAIL untuk kandidat transport.** Witness ≥4.009 µs pada jalur sinkron. Kontrol clean bus menunjukkan timeout 1 ms sendiri juga berisiko memutus transaksi sehat. [Bukti](evidence/10a-wire-budget.txt) |
| R02 / T04–T06, I01–I02 · cooperative ownership | Capture, cancel, stale edge, rollover, guard, perpindahan consumer | `NOT RUN`. Baseline lama lulus regresi. Jalur capture baru belum ada. |
| R01 / T02, T07, F05–F06 · cooperative scheduling | Exclusive deadline dan invalidasi, rollover, cleanup dan exposure window. Tidak ada stale measurement | `NOT RUN` untuk komponen baru. Deadline dan behavior Stage 6 lama tetap dicakup baseline. |
| I03 · production disarmed | Entry point aktif, simbol app dan proteksi arsip | Static entry point dan checksum sesuai recovery. Firmware boot tetap idle tanpa attach actuator. Tidak ada runtime yang dijalankan. [Bukti](evidence/10a-integrity.txt) |
| A01–A06, S01–S12, F01–F06, I01–I03, V01–V03 · FSM | Interlock, forbidden transition, classification authorization, release marker, clearance, immutable completion, independent oracle, exhaustive, stress dan mutasi | `NOT RUN`. Gate 10A belum lulus. 10B belum dimulai. |
| B01–B06 · target dan bench | Trace waktu ESP32, fault, endpoint, clearance, power, dan empirical acceptance | `PENDING`. Wokwi runtime `NOT RUN`. [Protokol Stage 10C](004-empirical-protocol.md) |

Perintah aktual dari root. Ketiga perintah PlatformIO selesai exit 0. Replay Python selesai exit 0 karena ia menguji dan menemukan counterexample yang diharapkan. Gate integrasi tetap gagal.

```sh
pio test --project-dir code_hardware -e native -v
bash code_hardware/scripts/verify_native_sanitizers.sh -v
pio run --project-dir code_hardware -e esp32doit-devkit-v1 -e smoke_01_esp32 -e smoke_02_i2c_scan -e smoke_03_tcs34725 -e smoke_04_hcsr04 -e smoke_05_oled -e smoke_06_servo_s1 -e smoke_07_servo_s2 -e smoke_08_integrated
python3 artifact/011-stage-10-sorting-fsm/evidence/check-10a-wire-budget.py
```

## Opsi dan handoff

**Usulan minimum untuk review** adalah proof terisolasi untuk transport TCS34725 yang memungkinkan satu submit dan hasil completion terpisah di loop pemilik yang sama. Evaluasi dukungan asinkron ESP-IDF yang sudah dibundel, tanpa dependency atau task baru. Kandidat harus membuktikan bahwa submit, status, cancel dan reset benar-benar bounded pada fault. Pertahankan repeated-start, buffer berumur tetap sampai drain selesai, generation token, dan satu pemilik bus termasuk integrasi OLED serta jalur diagnostik. Dukungan callback pada API SDK belum membuktikan bahwa reset bus atau cancel bounded. Perubahan transport perlu keputusan Doni sesuai batas rencana.

Jika mengubah transport tidak layak, usulkan kontrak scheduling terpisah untuk fase akuisisi aman dan fase gerak, setelah mengukur fault latency dan konsekuensi terhadap freshness, servo service, exit, dan jendela exposure. Penempatan operasi sinkron pada state tersendiri saja tetap menghambat loop. Target 4/5 ms tidak direvisi di checkpoint ini.

Lanjutkan 10A setelah transport dan batas fault disepakati. Tambahkan ke T01/T03 uji delayed NACK di sekitar batas tick RTOS dengan `BUS_BUSY` bertahan, fault log, reset, serta pengukuran terpisah untuk latency submit dan drain pada target ketika izin tersedia. Lanjutkan 10B hanya setelah gate software 10A lulus. Stage 5B dan 8B tetap menjadi prasyarat penerimaan penuh dan firmware tetap disarmed.
