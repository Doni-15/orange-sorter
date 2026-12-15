# Wokwi Assembly Reference — snapshot final

Doni mencatat `ACCEPT WOKWI ASSEMBLY REFERENCE` dan `ACCEPT WOKWI VISUAL REFINEMENT` pada 12 Desember 2026, WIB. Snapshot ini merekam referensi statis yang diterima setelah koreksi label breadboard dan pratinjau PWM. Baseline hardware adalah **MVP v1 · REV D-S v1.2 EC-01**, dengan **19/19** jenis barang di dalam cakupan referensi. [Baseline hardware](../../../PROJECT_BASELINE.md#2-hardware-baseline--locked) · [Catatan penerimaan](../004-acceptance-and-archive.md)

## Isi dan sumber

| File final | Fungsi | Sumber asli atau bukti render |
|---|---|---|
| [diagram.json](diagram.json) | Snapshot diagram Wokwi MVP dengan 27 koneksi, topologi divider dan tata letak label terakhir. | [code_hardware/diagram.json](../../../code_hardware/diagram.json) |
| [wiring-physical.svg](wiring-physical.svg) | Ilustrasi vektor rakitan fisik dan tag kabel tanpa skala. | [code_hardware/docs/figures/wiring-physical.svg](../../../code_hardware/docs/figures/wiring-physical.svg) |
| [wiring-physical.png](wiring-physical.png) | Raster dari SVG fisik yang ditinjau pada penutupan visual. | [evidence/wiring-physical-render.png](../evidence/wiring-physical-render.png) |
| [wokwi-preview.png](wokwi-preview.png) | Rekonstruksi statis tata letak Wokwi setelah koreksi sambungan visual PWM. | [evidence/wokwi-closeout.png](../evidence/wokwi-closeout.png) |
| [wiring-guide.md](wiring-guide.md) | Panduan pin-by-pin, urutan perakitan tanpa solder, dan checklist pra-daya. | [code_hardware/docs/04-wiring.md](../../../code_hardware/docs/04-wiring.md) |
| [README.md](README.md) | Indeks snapshot, lokasi sumber aktif, bukti, dan status. | Catatan arsip ini. |

Kelima file deliverable disalin byte-identik. Tautan relatif bawaan `wiring-guide.md` mengikuti konteks direktori sumber. Untuk menelusurinya dari arsip, gunakan tautan yang sudah disesuaikan di sini. [Panduan aktif](../../../code_hardware/docs/04-wiring.md) · [Protokol bench](../../../code_hardware/docs/09-testing.md) · [Pemetaan Wokwi dan BOM](../../../code_hardware/docs/05-wokwi.md)

Pengembangan selanjutnya dilakukan di direktori sumber. Diagram dalam arsip adalah snapshot referensi. Konfigurasi proyek dan custom chip untuk menjalankan Wokwi tersedia di proyek aktif. [Konfigurasi Wokwi](../../../code_hardware/wokwi.toml) · [STD-ARTIFACT-01](../../../PROJECT_BASELINE.md#10-standar-pengarsipan-deliverable)

## Verifikasi terakhir

- Pembandingan byte kelima salinan terhadap sumber/render memberi hasil identik. Render ulang SVG fisik dan rekonstruksi tata letak penutupan visual juga menghasilkan PNG identik dengan bukti yang diterima.
- Pemeriksa konektivitas terhadap `diagram.json` di arsip keluar `0` untuk seluruh 27 koneksi. Lint offline diagram aktif yang byte-identik keluar `0`, dengan dua peringatan resistor cadangan yang terlepas dan tiga info tipe part.
- Regresi native 59/59 dan tujuh build ESP32 lulus pada implementasi assembly. Pemeriksaan visual dan pengarsipan memakai hasil historis tersebut. [Bukti implementasi](../001-implementation-report.md) · [Bukti penutupan visual](../003-visual-closeout.md)

## Status dan batasan

| Lingkup | Status |
|---|---|
| Stage 1–4 | `LOCAL ACCEPTED / PARTIAL` |
| Wokwi Assembly | `STATIC ACCEPTED` |
| Visual Refinement | `ACCEPTED` |
| Wokwi runtime | `NOT RUN` |
| Physical validation | `PENDING` |
| Stage 5 | `NOT STARTED` |

Pratinjau Wokwi merekam hasil rekonstruksi statis. Validasi editor/runtime Wokwi dan pengukuran bench masih terbuka, termasuk proteksi dan kestabilan catu daya, level ECHO, serta pulsa dan respons aktual servo.
