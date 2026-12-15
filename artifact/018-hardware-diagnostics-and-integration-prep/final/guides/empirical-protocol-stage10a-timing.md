# Stage 10A — Prosedur fixture timing ESP32

**Build dan inspeksi ELF saja. Runtime `NOT RUN`.** Target `timing_10a` memakai entry point terpisah, Arduino-ESP32 dan Wire terpasang, serta driver warna dan pipeline yang sama dengan jalur lokal Stage 10A. Tidak ada attach atau gerak servo, arming, OLED, WiFi, maupun cloud. Profil sintetis dan flag holding software hanya untuk menguji penjadwalan. [Source aktif](../../../../code_hardware/test/hardware/timing_10a.cpp) · [Snapshot source](evidence/timing_10a.cpp.txt) · [Template kosong](evidence/10a-physical-measurements.csv)

## Build dan penggunaan setelah izin

```sh
pio run --project-dir code_hardware -e timing_10a
```

Gunakan kelak hanya fixture sensor disarmed yang telah disetujui dengan konfigurasi wiring resmi. Siapkan ground truth dan analyzer untuk SCL/SDA, TRIG dan ECHO. NACK/bus-busy diinjeksikan menggunakan fixture fault yang disetujui secara terpisah. Hindari melepas kabel live, menahan aktuator fisik, atau mengubah kelistrikan alat. Prosedur ini tidak memberi izin daya, flashing atau bench.

Fixture menunggu perintah Serial 115200. Kirim `n` untuk satu attempt atau `s150000` dengan newline untuk menjadwalkan stop sintetis 150.000 µs dari anchor run. Offset 1–2.499.999 µs diterima. Sesuaikan offset dari trace sebelumnya untuk menempatkan stop di fase yang ditargetkan. Inisialisasi, pembacaan perintah dan output Serial berada di luar slot terukur. Simpan stdout dan log analyzer dengan ID run sama. Buffer tetap memuat 768 baris. Jika `dropped` bukan nol, catat cakupan yang hilang dan ulangi dengan trace lengkap sebelum acceptance.

| Ukuran | Definisi dan evidence |
|---|---|
| Tick dan gap | `tick_us` mencakup pemanggilan `poll()` hingga return. `gap_us` diukur dari start tick sebelumnya. Gap baris pertama adalah sentinel nol |
| Wire | `wire_start_us` relatif terhadap anchor dan `wire_us` mengukur transaksi utuh hingga RX dikonsumsi. Register dan status trace menunjukkan posisi fault. Wire dapat merangkum NACK dan timeout sebagai read gagal, sehingga deskripsi stimulus dan analyzer diperlukan |
| Reset/cleanup | `restore=1` menandai write dan readback restore. Cocokkan pola bus-clear pada analyzer untuk mengestimasi bagian reset hardware internal. Jika reset tidak bisa diidentifikasi, catat elapsed call utuh dan biarkan durasi reset kosong dengan alasan |
| Stop lokal | Awal adalah offset request tersedia yang ditetapkan fixture. Akhir adalah `inhibitedAtUs`, saat loop melatch inhibit dan menghentikan kemajuan attempt sebelum dispatch berikut. Atribusikan `local_stop_latency_us` jika cause akhir Cancelled. Ini tidak mengukur waktu berhenti aktuator fisik atau emergency stop |
| RGBC | `exposure_age_us` mengukur dari sebelum AEN-on hingga transfer status/word selesai. Korelasikan dengan SCL/SDA. Pastikan awal baca ≥56.320 µs setelah enable-return dan word terakhir selesai <95.340 µs dari sebelum AEN-on. Ini evidence digital |
| Instrumentasi | `record_us` mengukur pencatatan trace setelah return. `max_timestamp_pair_us` berasal dari 64 pasang timestamp sebelum attempt. Jangan mengurangi overhead dari elapsed secara diam-diam |

Hitung jumlah sampel, maximum observed, distribusi p50/p95 dan jumlah pelanggaran per jenis. Pisahkan tick/gap sehat 4.000/5.000 µs dan slot fault/cleanup yang sah 8.000/10.000 µs. Bandingkan respons stop fase warna terhadap 18.000 µs dan lindungi target state kritis dari kelonggaran fault. Hitung dari trace penuh dan laporkan kondisi/jitter pengujian. Maximum observed berlaku pada pengukuran yang dilakukan.

## Matriks target yang tertunda

- Jalur sehat pada berbagai fase RTOS, sepuluh exposure, lima ping, pulsa ECHO sempit, guard ≥61.000 µs, dan publikasi <2.500 ms.
- NACK awal/akhir, BUS_BUSY setelah NACK, timeout tanpa completion, reset, restore dan recovery eksplisit. Periksa stuck HIGH/LOW serta IRQ tertunda di sekitar cancel dan re-arm. Fixture mengaktifkan IRQ sebelum TRIG dan menolak ECHO yang sudah HIGH pada handoff. Echo terlalu dini dapat menghasilkan timeout yang perlu dicatat.
- Stop sebelum/selama transfer di beberapa fase, fault dan deadline bersamaan, rollover, overrun serta biaya instrumentasi. Verifikasi quiescence, reject hasil parsial dan no auto-resume.

[Kontrak timing](../../../../PROJECT_BASELINE.md#10a-kontrak-timing-stage-10a--provisional) · [Protokol Stage 10C](../../004-empirical-protocol.md)
