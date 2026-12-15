# Stage 8A — Acceptance lokal dan arsip

13 Desember 2026 WIB · Codex · **ACCEPT STAGE 8A LOCAL IMPLEMENTATION AND VERIFICATION**. Stage 8A **LOCAL ACCEPTED** dan Stage 8 **PARTIAL**. Working tree `master`, HEAD `89e05c1a25a2f7be879b9d2321c39224c37d5be2`. [Baseline](../../PROJECT_BASELINE.md) · [Arsip final](final/README.md)

| Gate | Hasil |
|---|---|
| Integritas bukti | 21 checksum source/config/test cocok. Log implementasi menunjukkan native 145/145, ASan/UBSan 145/145, 29/29 skenario 8A lokal dan build ESP32 1/1. Enam skenario 8B tetap pending. Suite lengkap tidak dijalankan ulang. |
| Oracle | 12.000 kasus seeded `0xEC010008` dan 24.000 pemeriksaan Rule/RF, cocok pada log native serta sanitizer. Ini bukti pengujian synthetic/host. |
| Mutasi | 30/30 non-ekuivalen terdeteksi. M04b ekuivalen karena region yang beririsan ditolak saat readiness, sehingga memilih first match dan mencari satu match memberi hasil identik pada semua konfigurasi yang sah. M04a membuktikan tes mendeteksi bypass overlap. |
| Isolasi produksi | Bukti ELF dan object Rule/RF tidak menunjukkan fixture atau backend native. Script isolasi dijalankan ulang pada output build yang tersedia dan kembali lulus. Probe host non-native mengembalikan `ModelNotReady` untuk RF dan rule sintetis. Forced flag pada Arduino/ESP32 tetap ditolak oleh compile guard. |
| Semantik hasil | `valid` menyatakan dua label kategori. Route/grade tetap `None`/`Unknown`, termasuk pada hasil sukses. Admission memeriksa kontrak itu dan tidak meneruskan hasil yang menyimpang. Pemilihan route adalah Stage 9, otorisasi aktuasi Stage 10. |

Tidak ditemukan defect material terbuka pada scope 8A. Stage 8B menunggu Stage 5B, ukuran serta warna empiris, model ekspor, sign-off tim AI, preprocessing dan feature schema aktual, golden vectors, serta bukti dataset split. Wokwi runtime **NOT RUN**. Tidak ada pekerjaan fisik atau perubahan source untuk gate ini. [Matriks final](final/requirements-and-tests.md) · [Bukti isolasi baru](final/evidence/acceptance-isolation.txt) · [Handoff AI](final/ai-team-handoff.md)
