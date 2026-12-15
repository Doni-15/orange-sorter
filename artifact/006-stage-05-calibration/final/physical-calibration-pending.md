# Stage 5 — Parameter yang menunggu bukti fisik

Status **PENDING_PHYSICAL_VALIDATION**. Nilai nominal berikut menunjuk konfigurasi yang berlaku saat acceptance Stage 5A. Catat pengukuran, ketidakpastian, kondisi rig dan keputusan pemilik sebelum mengaktifkan profil fisik. [Baseline](../../../PROJECT_BASELINE.md) · [Protokol dan gate 5B](empirical-protocol.md)

| Kelompok | Parameter atau bukti yang masih diperlukan | Gate |
|---|---|---|
| Optik TCS34725 | Referensi hitam/putih RGBC, validitas span dan noise, pengaruh LED, cahaya, suhu, pose dan kulit buah. ATIME 0xEB dan gain 4× masih nominal. Ukur headroom analog/optik, verifikasi batas digital turunan dan timing AEN/AVALID beserta eksposur baru pada unit fisik. | BR-02/03 |
| HC-SR04 EC-01 | d0 geometris dan α pemasangan aktual, distribusi echo ruang kosong, jendela `dMinMm/dMaxMm`, bias terhadap caliper, repeatability, pengaruh bentuk/pose/suhu, dan interval serta timeout pada perangkat. d0 165 mm dan α 35° adalah nilai desain. Kecepatan suara, ping idle 61 ms dan timeout aktif tetap konfigurasi nominal sampai bukti dievaluasi. | BR-04 |
| Aktuator S1 dan S2 | Orientasi pemasangan, endpoint mekanis/PWM aktual, first pulse, alignment gate dan W1/W2/W3, clearance, durasi sampai stabil dan hold 1–2 s sesuai PAS. | BR-01/05 |
| Kelistrikan dan boot | Bukti rail 5 V nominal, proteksi charger yang disyaratkan baseline, polaritas dan level divider ECHO aktual, respons beban, cold boot GPIO5, tidak ada reset saat gerak yang diizinkan. | BR-01/05 |
| Keputusan setelah kalibrasi | Ambang kematangan RGB, boundary kategori ukuran, profil yang diaktifkan dan dataset/model yang sah. Gunakan bukti 5B dan review pada stage pemiliknya. | BR-06, DR-01 |

Threshold dispersi echo khusus tidak ditetapkan pada acceptance lokal. Ketidakstabilan echo adalah risiko empiris sampai distribusi dan pengulangan diuji pada rig.
