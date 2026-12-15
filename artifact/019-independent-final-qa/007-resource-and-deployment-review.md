# Resource, target build dan reproduksi deployment

Audit menggunakan source paket 018 pada salinan baru di direktori sementara. Manifest input 18r3 memuat 164 entri dengan hash manifest 17614c7fe87babc479f99c415a358b1b9d0a6c4508dab3494df8ec03b4901228. Seluruh target di bawah dibangun dengan PlatformIO Core 6.2.0, espressif32 8.0.0, Arduino-ESP32 3.3.12, SDK 5.5.5, Xtensa GCC 14.2.0 dan esptool 5.4.0. Dependensi lokal versi terkunci adalah TCS34725 1.4.4, BusIO 1.17.4, SSD1306 2.5.18, GFX 2.0.0, ESP32Servo 6.0.0 dan Blynk 1.4.0. [Perintah dan toolchain](evidence/toolchain.log) · [Manifest](evidence/archive-verification.log) · [Build 12 target](evidence/target-esp32-offline.log)

## Ukuran target

| Target | RAM linked / 327.680 B | Flash linked / 1.310.720 B | Flash historis 18r3 | Sisa partisi menurut ukuran linked |
|---|---:|---:|---:|---:|
| esp32doit-devkit-v1 | 77.772 B | 1.142.457 B | 1.142.425 B | 168.263 B |
| hardware_diagnostics | 82.292 B | 1.140.801 B | 1.140.785 B | 169.919 B |
| timing_10a | 51.692 B | 305.624 B | 305.592 B | 1.005.096 B |
| timing_14_blynk | 54.580 B | 1.012.589 B | 1.012.573 B | 298.131 B |

Semua 12 environment menghasilkan ELF/BIN. Build bersih awal mencatat 44 warning dari tiga atau empat lokasi di ESP32Servo vendor berulang lintas environment dan nol warning proyek teridentifikasi pada jalur .cpp. Arduino sketch terpisah link dengan tiga warning preprocessor. Panggilan pemeriksaan pembaruan PlatformIO setelah fase build sempat ditolak sandbox. Verifikasi ulang dengan upgrade check dinonaktifkan mengonfirmasi exit 0, lalu seluruh hasil dianalisis pada ELF. [Build awal](evidence/target-esp32.log) · [Verifikasi build offline](evidence/target-esp32-offline.log) · [Ekspor dan link](evidence/arduino-link-offline.log)

Images awal memiliki checksum/validation hash sendiri yang valid dan descriptor yang merujuk SHA ELF pasangannya. Keempat BIN dan ELF hasil rebuild biasa berbeda secara byte dari arsip. Perbandingan menunjukkan file path absolut vendor di DROM. Dengan kontrol compiler macro prefix, metadata build time masih berbeda. Menyamakan timestamp core diagnostik di salinan menghilangkan relayout akibat suffix literal 08. Setelah normalisasi dua field waktu build yang teridentifikasi dan SHA ELF tertanam, header dan seluruh segmen muat dari empat image cocok. Ini menunjukkan reproduksi payload dengan kontrol lingkungan yang didokumentasikan. File ELF dan BIN asli tetap memiliki hash berbeda dari rebuild biasa. [Perbandingan image](evidence/target-images.log) · [Kontrol path](evidence/binary-delta.log) · [Normalisasi waktu dan perbandingan segmen](evidence/timestamp-delta.log)

Build menghasilkan bootloader.bin dan partitions.bin. Tabel partisi memiliki app0 di 0x10000 dan app1 di 0x150000, masing-masing 1.310.720 B. Script vendor Arduino PlatformIO juga menyediakan image inisialisasi OTA boot_app0.bin dari framework. Arsip menyimpan ELF/BIN aplikasi untuk empat environment. Distribusi image untuk deployment perlu menggunakan environment dan toolchain yang merekonstruksi bootloader, tabel partisi dan OTA initialization sesuai board. Audit berhenti pada build dan inspeksi metadata. [Validasi image/tabel partisi](evidence/target-images.log)

## Stack, memori dinamis dan jalur TLS

- Pemeriksaan object dan relokasi Xtensa menghasilkan 9/9 object inti tanpa simbol heap/exception yang dicari, 2/2 timeout setter, 11/11 simbol komposisi, 0/7 simbol diagnostik pada ELF produksi, dan 14/14 probe sizeof. Nilai contoh adalah queue offline 13.568 B, bridge 4.952 B, pipeline 888 B, aplikasi 256 B, display 1.080 B dan diagnostik 5.452 B. Frame maksimum yang dilaporkan per unit ialah 224 B supervisor, 512 B bridge, 576 B aplikasi, 96 B display dan 1.248 B diagnostik. [Audit Xtensa](evidence/xtensa.log)
- Arduino menempatkan loop di Core 1 dengan stack 8.192 B dalam SDK aktif. Core 0 worker berjalan melalui task statis prioritas 1. SDK memakai byte untuk depth task dan membuktikan stack worker hanya 1.536 B. Disassembly independen mengidentifikasi dua jalur TLS bertumpuk yang melampaui alokasi, paling sedikit 1.600 B dan 1.664 B. Temuan ini memblokir penggunaan worker jaringan selama commissioning. [Provenance dan stack](evidence/target-images.log) · [Jalur call chain](evidence/data-target-audit.log) · [Rujukan API ESP-IDF](https://docs.espressif.com/projects/esp-idf/en/v5.5/esp32/api-reference/system/freertos_idf.html)
- Budget flash 168.263 B masih harus diuji dengan model aktual, fitur tambahan yang benar-benar disetujui, konstanta kalibrasi, dan layout final. Sisa RAM dari linker mencakup memori yang juga dibutuhkan heap WiFi/DNS/TLS, task SDK, kontainer transport, OLED dan data runtime. Audit belum mengukur reservasi runtime, fragmentasi, stack HWM atau brownout.
- SDK di konfigurasi DIO memakai bootloader WDT 9 detik, interrupt WDT 300 ms dan TWDT 5 detik yang memeriksa idle Core 0. Framework default menyetel loopTaskWDTEnabled false. Pengaturan ini tidak menutup batas Option A dan tidak menggantikan bukti latency. [Audit konfigurasi SDK](evidence/target-images.log)

## Rancangan pengukuran empiris sebelum kualifikasi

Setelah temuan blocker ditutup serta bench dan perangkat disetujui, rekam versi image, board, alat ukur, kondisi suplai dan identitas fixture. Kualifikasikan pertama dalam kondisi disarmed untuk boot, cold sensor dan pengamatan tanpa beban. Jalankan pengukuran jaringan hanya pada target test device terisolasi yang disetujui. [Checklist kesiapan](005-physical-readiness-checklist.md)

| Fase kandidat | Rekaman |
|---|---|
| Cold boot, idle, satu siklus disarmed | Minimum free heap per fase, largest free 8-bit block, stack high-water mark kedua task dalam byte, alasan reset, tegangan dan kondisi baseline. |
| AP tidak ada, AP tanpa internet, DHCP/DNS gagal, TLS gagal, server sehat | Durasi tiap fase dari jam monotonic, minimum heap dan largest block, HWM kedua core, recovery dan watchdog. Uji isolasi V4, misalnya pause berprioritas dan kapan sesi dianggap stale. |
| Reconnect burst dan operasi panjang | Jumlah siklus/seed/skema traffic, drop/overflow/replay conservation, minimum heap/fragmentasi dan end-to-end time queue. Condition stop dan fault tetap tercatat meskipun pengujian dihentikan. |
| Komposisi kontrol dan OLED dengan traffic sah | Tick/gap sehat dan fault, latency stop lokal, publication cutoff, antarping, count Wire per slot, restore timeout, observasi stall, serta HWM worker dan loop dalam satu trace. Pisahkan latensi perintah dari gerak shaft. |
| Gangguan tegangan atau reset selama operasi yang diizinkan | Catat reset reason, durasi, V_load, status disarmed pasca reboot, dan hilangnya queue volatil. Jangan menyuntik fault destruktif. |

Anggaran fisik minimum SOAL dan gate timing tetap provisional. Dua fixture terpisah memadai untuk karakterisasi lokal transport/sensor. Penutupan 10C membutuhkan trace komposisi penuh yang memiliki sumber observasi resmi. [Temuan C-08](evidence/commissioning-review.md#c-08--fixture-terpisah-tidak-mengukur-kualifikasi-komposisi-penuh)
