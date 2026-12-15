# 07 — Classification & Random Forest Model Integration Contract

> Snapshot kontrak permintaan integrasi saat acceptance Stage 8A. Schema dan model aktual menunggu konfirmasi. [Dokumen pemilik](../../../code_hardware/docs/07-model-integration.md)

> **Phase 0 Scope**: Model training, threshold calibration, and production inference are **NOT IMPLEMENTED — INTENTIONALLY OUT OF SCOPE**. This document establishes the integration contract for Phase 8 & Phase 9.

## 1. Mandatory Dual-Approach Architecture (Academic Alignment)

To satisfy **Soal Resmi Tahap 1 & Tahap 2** as well as **Modul 14** (comparison between rule-based thresholds and AI/ML), the firmware architecture intentionally supports **two pluggable implementations** behind `orange_sorter::classification::IClassifier`:

1. **Approach A — Mandatory Calibrated Rule-Based Threshold Baseline (`RuleBaselineClassifier`)**:
   - Derived from physical color calibration (white/black reference + `>= 9` real oranges, 3 per class, 10× reading & average).
   - Required by Soal Tahap 1 & 2 to justify initial thresholds, document at least 1 misclassified fruit, and show how tuning fixes it.
   - Tagged explicitly with `modelVersion = "RULE_BASELINE_v1"`.
2. **Approach B — Exported Random Forest Classifier (`RandomForestClassifier`)**:
   - Trained offline (e.g., Python / Google Colab) by the AI sub-team on real sensor CSV logs collected from the physical tunnel.
   - Exported as pure generated C/C++ inference code (e.g., `micromlgen` or `emlearn`) — **TensorFlow Lite Micro is NOT used**.
   - Runs 100% locally in ESP32 flash (zero cloud dependency, supports Offline Mode).
   - Tagged explicitly with e.g. `modelVersion = "RF_v1.0"`.

**Do NOT fabricate threshold numbers during Phase 0.**

## 2. Provisional Random Forest Integration Contract

> [!WARNING]
> **STATUS: `PROVISIONAL — AWAITING AI TEAM CONFIRMATION`**
> Feature ordering, normalization method, and whether diameter is an input feature are **NOT locked** based solely on Figma diagrams. The final firmware adapter must match the exact trained model produced by the AI sub-team.

| Contract Field | Provisional Expectation | Final Authority |
|---|---|---|
| Input Features (`ProvisionalFeatureVector`) | Candidate: `[rNorm, gNorm, bNorm]` or `[rNorm, gNorm, bNorm, diameterCm]` | **AI Sub-Team (MUST CONFIRM)** |
| Feature Ordering | Must match training CSV column order **1-to-1** | **AI Sub-Team (MUST CONFIRM)** |
| Feature Types | `float` (32-bit IEEE 754) | **AI Sub-Team (MUST CONFIRM)** |
| Normalization Requirement | Candidate: `R/C, G/C, B/C` ratio, `0..255` scaled RGB, or white/black calibrated RGB | **AI Sub-Team (MUST CONFIRM)** |
| Output Category Mapping | `0 = Mentah (W1)`, `1 = Setengah Matang (W2)`, `2 = Matang (W3)`, `-1 = Unknown` | **Locked (Modul 14 / `ClassificationResult.hpp`)** |
| Invalid Output Handling | Any out-of-range class ID, `NaN` input, or `!isReady()` → `MaturityCategory::Unknown (-1)` & `TargetBin::None (-1)` (NEVER coerced to `0`) | **Locked** |
| Confidence Score | **NOT INCLUDED in Phase 0**; do not assume `0.60` threshold unless AI model exposes calibrated vote/probability output | **AI Sub-Team (MUST CONFIRM)** |
| Expected Generated Format | Self-contained C/C++ header (`RfModel.hpp`) with pure `int predict(const float* features)` function (`< 40 KB` flash, `< 4 KB` RAM, `< 5 ms` inference) | **AI Sub-Team (MUST CONFIRM)** |
| Model Version String | Semantic string constant embedded in generated header (e.g. `"RF_v1.0_20261215"`) | **AI Sub-Team** |

## 3. Preprocessing Parity & Golden-Vector Verification (Mandatory in Phase 8)

Before accepting any generated Random Forest header into firmware:
1. Obtain at least **5–10 golden test vectors** (raw sensor readings → preprocessed float array → expected Python `scikit-learn` predicted class) from the AI sub-team.
2. Execute those exact vectors through the C++ `RandomForestClassifier` via `[env:native]` (`pio test -e native`) and verify **100% prediction parity** against Python.
3. Verify strict dataset hygiene: calibration/training data must **never** overlap with the 30-orange final accuracy test set (see `docs/09-testing.md`).

## 4. Open Questions Checklist for AI Sub-Team

Before implementing Phase 8, request written confirmation from the AI sub-team on:
- [ ] Exact feature list and ordering (e.g., 3 features `[R, G, B]` vs 4 features `[R, G, B, diameter_cm]` vs ratios + Clear).
- [ ] Exact preprocessing / normalization equations (including white/black calibration formula and handling of `clear == 0`).
- [ ] Units of any size feature (`mm` vs `cm`).
- [ ] Code generator tool & version (`micromlgen`, `emlearn`, or custom C++ export) and exact function signature.
- [ ] Whether the exported C++ model outputs **class ID only** or also **per-class tree vote probabilities** (needed before considering any confidence field or threshold).
- [ ] Tree count, max depth, estimated flash/RAM footprint, and 5–10 golden verification test vectors.
- [ ] Exact training/validation split policy confirming zero overlap with the official 30-orange physical test set.

## 5. Handoff Stage 8 — Paket yang diminta dari tim AI

**Status: DRAFT / AWAITING AI TEAM CONFIRMATION.** Bagian ini adalah permintaan integrasi Stage 8B. Ekspektasi di tabel provisional di atas tetap kandidat sampai tim AI dan pemilik proyek menyetujui paket di bawah. Stage 8A hanya menggunakan fixture native sintetis. [Rencana Stage 8](../001-plan.md)

| Bagian | Yang diperlukan |
|---|---|
| Input dari tim hardware | Data pengukuran Stage 5B dengan ID buah/sesi, ground truth kematangan dan diameter mm dari caliper, raw RGBC per sampel dalam count, averaged RGBC 10×, flags/status, time/order, median distance dan diameter estimasi EC-01 dalam mm, revisi kalibrasi dan asal data, ATIME/gain serta kondisi cahaya/pose. Lampirkan referensi hitam/putih dan profil EC-01 autentik per ID. Gunakan data yang memang disetujui untuk tim AI. |
| Feature schema | Jumlah fitur dan daftar berurutan dengan nama, definisi input (raw, averaged atau corrected), satuan, tipe, presisi efektif, range, dan versi schema. Konfirmasi apakah Clear, rasio, atau diameter dipakai. Jika diameter memengaruhi maturity, sertakan alasan dan validasi kalau kategori ukuran tetap independen. Putusan memerlukan persetujuan pemilik proyek. |
| Preprocessing | Persamaan, konstanta/parameter yang dipelajari dari training, urutan operasi, rounding, kuantisasi, clipping jika disahkan, dan kebijakan missing/NaN/Infinity/zero denominator. Nyatakan persis titik konversi satuan serta kompatibilitas profil dan sensor. Sediakan fungsi Python referensi yang dapat dijalankan ulang. |
| Ekspor | Source C/C++ mandiri yang bisa dikompilasi oleh build ESP32 saat ini, entry point, tipe return, tipe array dan panjangnya, dependensi compile bila ada, generator tool dan version, opsi ekspor dan versi Python/package, seluruh file yang diperlukan. Lakukan pembelajaran offline. |
| Identitas dan kompatibilitas | Model version, schema dan preprocessing version, ID/revisi profil dan exposure/rig yang didukung, checksum SHA-256 setiap file ekspor, versi dataset manifest, tree count/depth, serta batasan model. Revisi model memicu gate parity dan resource lagi. |
| Output class | 0 Mentah, 1 SetengahMatang, 2 Matang, −1 Unknown (bila export dapat menghasilkan reject). Validasi nilai output dalam tipe aslinya sebelum narrowing ke enum. Nyatakan apakah output hanya class ID. Confidence membutuhkan kontrak baru bila benar-benar tersedia. |
| Split dataset | Manifest calibration, training, validation dan final test dipisahkan menurut ID buah. Semua replika, pose dan pengukuran buah yang sama mengikuti split yang sama. Lock 30 jeruk final (10 per kelas) sebelum tuning. Set itu tidak dipakai untuk training, threshold, model selection, parity fixture development, atau pemilihan toleransi. |
| Resource ESP32 | Ukur flash delta build dengan dan tanpa model, RAM statis dan perkiraan stack/heap peak saat inferensi, latency preprocessing dan predict terpisah. Catat compiler flags, target, kondisi, cold/warm runs, jumlah repetisi dan distribusi durasi. Biaya model dan target lama bersifat provisional sampai evidence diulas. |

### Golden vectors dan gate parity

Sediakan set versioned ≥5–10 vektor awal dengan label setiap kelas, plus batas split yang dapat dicapai, kasus unit/rounding yang rawan, dan reject path bila relevan. Pakai data yang diizinkan di luar 30 jeruk final. Setiap vektor perlu memuat:

- ID test dan sumbernya, referensi profil, model/schema/preprocess version, sensor/exposure, serta raw sensor readings atau rujukan raw yang dapat diverifikasi. Sertakan measurement input yang tepat bagi firmware, termasuk averaged RGBC count, median distance mm, diameter mm, flags dan timestamps bila digunakan oleh admission.
- Expected preprocessed features dalam urutan dan satuan yang disahkan. Simpan nilai float dengan representasi round-trip atau integer quantized yang tepat. Feature list versi ini kosong sampai disahkan.
- Expected Python prediction di domain integer class ID, atau expected rejection bila preprocessing tidak sah. Pisahkan ground truth buah dari prediksi Python.
- Metadata eksekusi Python dan checksum fixture/export. Laporkan feature deltas per fitur, toleransi finite yang ditetapkan sebelum running test, exact class equality, dan semua mismatch. Feature float dapat memakai batas absolute/relative/ULP yang dibuktikan oleh tipe dan export. Representasi integer diuji exact. Pada split near-boundary, uji sisi bawah/pada/atas dengan representasi aktual dan validasi prediksi secara exact.

Penerimaan model aktual menuntut **100% prediction parity** pada seluruh golden vectors, feature parity sesuai toleransi sah, dan hasil ukuran sumber daya pada target. Ini mengukur reproduksibilitas inferensi pada vektor uji. Akurasi resmi tetap berasal dari 30 jeruk yang ditahan. [Protokol testing](../../../code_hardware/docs/09-testing.md) · [Template data Stage 5B](../../006-stage-05-calibration/final/templates)
