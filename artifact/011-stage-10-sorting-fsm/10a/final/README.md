# Final — Stage 10A local software acceptance

**LOCAL ACCEPTED · 13 Desember 2026 WIB.** Doni menyetujui software-first dan gate acceptance 10A. Gate lokal terpenuhi pada manifest source Stage 10A sebelum Stage 10B dimulai. REV D-S v1.2 EC-01 dan dependency produksi tetap terkunci.

| Isi | Fungsi |
|---|---|
| [Laporan dan matriks](007-10a-local-implementation.md) | Implementasi, acceptance lokal, domain verifikasi dan risiko |
| [Fixture dan prosedur](008-10a-fixture-procedure.md) | Target ESP32 disarmed dan template pengukuran kosong |
| [Evidence](evidence/) | 167/167 native dan ASan/UBSan, 151 baseline dan 16 tambahan, 13/13 mutasi, 10/10 build, isolasi ELF |
| [Source snapshot](source/) | Implementasi Stage 10A, fixture, tes dan konfigurasi build yang diterima |
| [Checksum](SHA256SUMS) | Verifikasi salinan dari directory ini |

Bukti sebelumnya diverifikasi dengan manifest source terkini sebelum pengarsipan dan dipakai kembali. Perbandingan section `common_esp32` terhadap Git HEAD juga cocok byte-for-byte. Laporan hanya menyesuaikan tautan lintas direktori. Source aktif tetap pada [code_hardware](../../../../code_hardware/). Evidence mencakup manifest pada saat acceptance, sehingga perubahan yang disetujui pada tahap berikutnya dapat dibandingkan tanpa menimpa snapshot ini. Runner mutasi disimpan untuk referensi. Jalankan dari posisi [source runner asal](../../evidence/check-10a-local-mutations.py) jika perlu mereproduksi struktur path.

Production timing gate **OPEN**. Runtime ESP32, Wokwi dan bench fisik **PENDING / NOT RUN**. Produksi **DISARMED**. Stage 10 keseluruhan **PARTIAL**. [Kontrak timing](../../timing-decision/final/README.md) · [Status proyek](../../../README.md)
