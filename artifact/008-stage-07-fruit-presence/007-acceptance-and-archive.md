# Stage 7 — Acceptance lokal dan arsip

13 Desember 2026 WIB · Codex · **ACCEPT STAGE 7 LOCAL IMPLEMENTATION AND VERIFICATION**. Gate bersyarat Doni terpenuhi dan Stage 7 keseluruhan **LOCAL ACCEPTED / PARTIAL**. Working tree `master`, HEAD `89e05c1a25a2f7be879b9d2321c39224c37d5be2`. Bukti lokal tersimpan sebagai snapshot STD-ARTIFACT-01. [Arsip final](final/README.md) · [Baseline](../../PROJECT_BASELINE.md)

| Pemeriksaan | Hasil |
|---|---|
| Verifikasi implementasi | 18 checksum source/test/config cocok. Log implementasi menunjukkan native 125/125, ASan/UBSan 125/125, mutasi 24/24, build ESP32 2/2. Matriks mencakup 37 PASS lokal dan 5 PENDING_PHYSICAL_VALIDATION. |
| Enumerasi dan jejak acak | Log awal menunjukkan 37.324 jejak exhaustive dan **20 × 500** langkah acak (10.000 total), seed `0xEC010007`. Gate meminta **20 × 10.000**. Replay tambahan menjalankan 200.000 langkah acak dengan ASan/UBSan, pada produksi source yang sama dan perubahan panjang jejak hanya pada salinan test sementara. Seluruh 18 test Stage 7 pada replay terarah lulus. Jejak exhaustive tetap 37.324. Tidak ada perubahan source aktif atau pengulangan suite penuh. |
| Kepemilikan sensor | Sampler memiliki satu `SizeSensor` privat. Native adapter memakai instans yang sama untuk raw dan batch. Trace memeriksa idle ≥61.000 µs setelah return termasuk timeout dan handoff. Integrasi produksi serta scheduling tetap gate Stage 10. |
| State/event | Arrival dan Exit masing-masing paling banyak sekali per cycle. Marker membutuhkan cycle Occupied yang masih segar. Empty sebelum atau tepat saat marker ditolak sebagai bukti exit. Timeout, invalid, ambiguous, stale serta replay memutus streak. Latch mempertahankan state sampai bukti pasca-marker cukup. |
| Residual | Identitas dan jumlah buah, kesamaan objek antarsensor, penyebab echo tak normal dan landing fisik tidak dapat disimpulkan dari event. Profil sintetis, latensi target, dan pemisahan jendela chamber masih menunggu bench. Stage 5B dan fisik Stage 7 `PENDING_PHYSICAL_VALIDATION`, Wokwi runtime `NOT RUN`. |

Replay mengeksekusi `python -u artifact/008-stage-07-fruit-presence/evidence/replay_extended_sequences.py` dari root. Script mencetak command GCC/G++ dan verifikasi checksum sebelum serta sesudah. Bukti awal dan tambahan disimpan terpisah. Tidak ditemukan defect material dalam lingkup acceptance lokal. [Log replay tambahan](final/evidence/extended-sequence-output.txt) · [Matriks final](final/requirements-and-tests.md) · [Source lengkap](final/source-review.md)
