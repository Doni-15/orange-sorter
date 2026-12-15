# Checkpoint remediasi QA independen

Dibuka 14 Desember 2026, 22.04 WIB · Codex · `IN_PROGRESS`. Repository Orange Sorter, branch master, HEAD 89e05c1a25a2f7be879b9d2321c39224c37d5be2 dengan working tree implementasi 018 sudah modified/untracked. Doni menerima register/no-go 019 dan memberi `APPROVE TARGETED CORRECTIVE REMEDIATION OF ALL 30 REGISTERED FINDINGS`. Penerimaan software 018 superseded, firmware/panduan lama tidak layak dipakai untuk commissioning, dan produksi tetap DISARMED.

- [x] Periksa SHA256SUMS 018 final (287 file) dan 019 (86 file). Keduanya exit 0.
- [x] Tandai penerimaan lama superseded melalui indeks aktif dan notice aktif. Pertahankan kedua arsip.
- [x] Verifikasi Package A dari salinan source yang memuat seluruh perubahan hasil review.
- [ ] Kerjakan Package B sampai F dan verifikasi integrasi.
- [ ] Rekonsiliasi 30 temuan dan 141 requirement, verifikasi final dan buat kandidat baru.

[Plan yang disetujui melalui scope Doni](001-remediation-plan.md) · [Register asal](../019-independent-final-qa/003-defect-register.md)

### Checkpoint N-01

Reproduksi binaan arsip mendapati storage dan depth 1.536 byte, exit 1. Binaan produksi dan diagnostik di salinan 020 mendapati masing-masing 6.144 byte dan alignment 16, exit 0. Probe cross-compiler menunjukkan StackType_t berukuran 1 byte. Mutan target yang hanya menurunkan argumen task ke 1.536 byte berhasil dikompilasi dan ditolak oracle ELF. RAM awal target N-01 adalah 82.388 B produksi dan 86.908 B diagnostik, bertambah 4.616 B dari rebuild awal QA. Ini bukti linked static. Runtime HWM tetap tertunda. [RED](evidence/n01-red.log) · [GREEN](evidence/n01-green.log) · [Audit target](evidence/n01-audit-target.log) · [Mutasi](evidence/n01-mutation.log)

### Lanjut 15 Desember 2026, 02.37 WIB

Checksum 018 final 287/287 dan 019 86/86 dicek ulang. Snapshot Package A awal lulus native 360/360, tooling 28/28 di kedua mode, tiga target ESP32, dan audit ABI Xtensa. Snapshot awal mengandung perubahan N-01 dan N-02 serta S-01 sebelum dua uji tambahan dari review. Setelah revisi S-01, ulangi gate dari source bersih dan simpan dengan penanda run terpisah.

Review N-01 menunjukkan parser awal dapat melewatkan percabangan ke tengah penyiapan argumen. Dua kasus RED direproduksi dan sekarang ditolak. Review S-01 menemukan `Abort` yang tiba setelah pemeriksaan RX awal dapat mendahului pulsa tanpa diproses. Perubahan guard final dan verifikasinya masih berjalan. N-02 telah lulus oracle lifetime awal dan mutasi terarah. Review vendor sedang merinci periode DNS yang dapat bertahan sesudah `sntp_stop()` dan bukti bahwa DNS sudah menyalin hostname miliknya sendiri.

[Integritas arsip](evidence/historical-archive-checkpoint.log) · [Snapshot awal Package A](evidence/a-gate-source.sha256) · [Native](evidence/a-gate-native.log) · [Target](evidence/a-gate-target.log) · [Xtensa](evidence/a-gate-xtensa.log) · [Review parser RED](evidence/n01-audit-control-flow-red.log) · [Review parser GREEN](evidence/n01-audit-control-flow-green.log)

### Package A terverifikasi lokal, 15 Desember 2026, 02.40 WIB

Snapshot `a-reviewed` lulus 363/363 native, 28/28 tooling normal dan optimized, 3/3 build ESP32 serta audit Xtensa permanen. Perintah gabungan `ORANGE_QA_GATE_RUN=a-reviewed timeout 1680s bash artifact/020-independent-qa-remediation/evidence/run-firmware-gate.sh a` exit 0. S-01 lulus 17/17 masing-masing native dan ASan/UBSan serta 7/7 mutasi. Review pulse di shim driver mendapati nol attach dan nol write saat Abort tiba sebelum pemeriksaan akhir RX. N-02 lulus 39/39 native dan ASan/UBSan serta 7/7 mutasi. N-01 mengonfirmasi 6.144 byte untuk storage dan depth, alignment 16 byte dan probe StackType_t 1 byte. RAM/flash produksi 82.516 B / 1.142.833 B. Diagnostik 87.148 B / 1.143.061 B. Pengukuran PWM, HWM, timing, dan jaringan target tetap menunggu uji sah.

[Source identity](evidence/a-reviewed-gate-source.sha256) · [Native](evidence/a-reviewed-gate-native.log) · [Target](evidence/a-reviewed-gate-target.log) · [Xtensa](evidence/a-reviewed-gate-xtensa.log) · [S-01](evidence/s01-report.md) · [N-02](evidence/n02-report.md)

Package B dibuka setelah gate A. Remediasi yang memiliki pemilik file terpisah boleh berjalan paralel. Perubahan integrasi yang menyentuh jalur keselamatan yang sama dipadukan berurutan dan diuji ulang pada satu snapshot.
