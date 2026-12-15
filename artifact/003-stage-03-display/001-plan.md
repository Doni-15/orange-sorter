# Stage 3 — Rencana driver SSD1306 untuk fixture akademik

**`AWAITING_APPROVAL`** · 12 Desember 2026, 07:38 WIB · Codex

> Setelah persetujuan, ikuti Superpowers `executing-plans` dan `test-driven-development`. Dasar rencana adalah [roadmap Stage 3](../../code_hardware/docs/10-development-roadmap.md#stage-3--display-driver-oled-ssd1306), [kontrak Display](../../code_hardware/include/hardware/Display.hpp), [kontrak firmware](../../code_hardware/docs/06-firmware-contracts.md) dan [PROJECT_BASELINE.md](../../PROJECT_BASELINE.md).

## Tujuan dan batas

Implementasikan `Display::begin()`, `showStatus()` dan `showSortingSummary()` sebagai renderer read-only untuk kebutuhan PAS. Gunakan fixture smoke 05 terpisah dengan SSD1306 virtual. OLED fisik tetap ditunda dari MVP. Paket kerja ini tidak menambah pembelian, mengaktifkan OLED pada main firmware, atau memasukkan OLED ke diagram utama assembly.

Pada checkout `master` di `89e05c1a25a2f7be879b9d2321c39224c37d5be2`, `Display.hpp` baru berisi kontrak. `smoke_05_oled.cpp` langsung memakai library untuk frame statis. Bukti tahap sebelumnya mencatat 26 tes native lulus, sementara runtime dan bench Stage 1/2 masih pending. Stage 3 dapat direncanakan dengan fixture akademik tanpa menunggu part visual Stage 17. [Closeout Stage 2](../002-stage-02-size-sensor/003-closeout.md)

## Keputusan implementasi yang diusulkan

- Gunakan Adafruit SSD1306 2.5.18 dan GFX 2.0.0 yang sudah terpin. Satu instance perangkat dan satu framebuffer library. Pilihan ini memakai filter target yang ada dan tipe `DisplayError` tetap.
- Pakai GPIO SDA 21/SCL 22 dari `Pins.hpp`, clock 100 kHz, alamat 0x3C, resolusi 128×64 dan reset −1 dari `HardwareConfig.hpp`. Gunakan satu task pemilik bus sesuai `STD-I2C-01`, panggil `Wire.begin` dengan sumber resmi dan gunakan `periphBegin=false` pada library. Gunakan clock proyek untuk transfer dan restore. Uji bahwa TCS34725 tetap dapat dibaca pada bus fixture setelah render.
- Probe ACK sebelum init dan sebelum render. Gunakan `NotInitialized` saat metode render dipanggil sebelum init, `DeviceNotFound` untuk address NACK saat init, dan `RenderFailed` untuk kegagalan transport teramati atau kegagalan init library yang lain. Setelah gagal probe saat render, tandai tidak siap dan uji recovery melalui `begin()`. Pada library lokal, `display()` mengembalikan `void` dan mengabaikan hasil `endTransmission()`. Dokumentasikan bahwa probe membuktikan ACK pada saat diperiksa. Sukses API berarti frame disusun dan pengiriman diminta. Bukti end-to-end berasal dari tampilan fixture.
- Render snapshot `const` dari caller. `showStatus()` menangani teks null atau panjang dengan batas kolom. Ringkasan memuat RGB, diameter cm jika valid, kematangan, ukuran, grade, posisi S2/status S1 dari record, counter dan ONLINE/OFFLINE dari argumen. Tampilkan penanda yang jelas ketika input invalid. Buat susunan ringkas atau ganti baris untuk menjaga keterbacaan dalam 128×64. Konsumsi `SortingRecord` dan `SortingCountersSnapshot` tanpa polling sensor, mutasi counter, atau `String` dinamis. Blynk dan sinkronisasi live tetap mengikuti stage integrasi.
- Ukur lama update pada fixture saat runtime tersedia. Payload layar 1.024 byte sudah membutuhkan sekitar 92 ms pada 100 kHz untuk data dengan bit ACK, sebelum overhead, sehingga pemanggil nantinya perlu menjadwalkan render di luar jalur kendali yang ketat.

## Tes dan acceptance

| File rencana | Pekerjaan setelah persetujuan |
|---|---|
| `code_hardware/src/hardware/Display.cpp`, komentar `include/hardware/Display.hpp` | Implementasi tiga metode dan kontrak ACK/flush yang dapat dibuktikan |
| `code_hardware/test/native/test_display/test_main.cpp`, shim native sesuai kebutuhan | Tes perilaku untuk urutan init dan render, alamat, input valid/invalid, nilai dari snapshot, kegagalan dan recovery. Perluas ekspektasi alamat Wire secara minimal agar skenario 0x3C/0x29 bisa dibedakan. |
| `code_hardware/test/hardware/smoke_05_oled.cpp`, `platformio.ini` | Filter runner menautkan driver. Smoke menampilkan status dan record fixture serta membuktikan baca warna setelah render. |
| `code_hardware/docs/06-firmware-contracts.md`, `docs/09-testing.md` | Semantik init/render, batas bukti dan prosedur fixture akademik |

- [ ] Jalankan baseline `pio test -e native` dan `pio run -e smoke_05_oled`. Pertahankan 26 tes lama sebagai regresi.
- [ ] TDD RED–GREEN untuk panggilan sebelum init, kegagalan ACK dan init, recovery, input valid, snapshot invalid, teks null/panjang, dan perbedaan online/offline. Expected output memakai nilai referensi independen. Shim mengamati perintah render/flush dan urutan I²C. Piksel, kontras dan bus fisik berada di luar bukti host.
- [ ] Jalankan `pio test -e native` dan build `pio run -e esp32doit-devkit-v1 -e smoke_05_oled -e smoke_03_tcs34725`. Uji runtime fixture akademik jika tersedia dengan SSD1306 virtual dan TCS34725, lalu catat status atau blocker secara terpisah. [SSD1306 Wokwi](https://docs.wokwi.com/parts/board-ssd1306)
- [ ] Verifikasi diff dan rendering. Fixture akademik berlabel terpisah. Main, baseline perangkat, driver Stage 1/2, dependency, GPIO, OpenGL dan diagram assembly dipertahankan. Handoff mencatat batas bukti dan status validasi.

Perencanaan menggunakan `writing-plans` manual. Belum ada perubahan source Stage 3. Approval untuk eksekusi rencana ini adalah `APPROVE STAGE 3`. Validasi fisik atau pembelian OLED memerlukan keputusan tersendiri.
