# Review independen S-01 · Package A

15 Desember 2026, 02.39 WIB · Codex · `master`, `89e05c1a25a2f7be879b9d2321c39224c37d5be2` · Sumber kandidat 020. Review read-only pada source. S-01 `VERIFIED` pada probe software setelah retest. Runtime fisik `NOT RUN`. [Rencana](../001-remediation-plan.md) · [Defect S-01](../../019-independent-final-qa/evidence/safety-review.md#s-01--konfirmasi-servo-kedaluwarsa-masih-mengeksekusi-gerak)

## Bukti segar

- `timeout 65 bash artifact/020-independent-qa-remediation/evidence/s01-run.sh` dan `SANITIZE=1 timeout 85 bash artifact/020-independent-qa-remediation/evidence/s01-run.sh`: 14/14 masing-masing, exit 0. Harness sanitizer menginstrumentasi ASan/UBSan dengan `detect_leaks=0`. Cakupan mencakup deadline biasa dan rollover, kode stale/session, beberapa konfirmasi dalam burst, fragment UART, Abort yang telah ada di backlog 256 byte, perubahan gate dan empat rute S2.
- Probe independen menyambungkan parser dan `GateActuator` asli ke shim LEDC. `FakeIo` menempatkan byte ke buffer dengan deterministik. Mode 0 adalah kontrol affirmative yang sah. Mode 1 menaruh `00\n` dalam batch yang sama dengan reply. Mode 2 menaruh `00\n` saat snapshot kedua, setelah scan RX selesai tetapi sebelum dispatch. Mode 3 memakai reply pada deadline eksklusif. [Source probe](s01-independent-pulse-probe.cpp.txt)

```text
mode=0 attach=1 seedWrites=1 firstPulseUs=500 afterQueuedAbort=0 aborts=0 rxBytes=0 status=RUNNING
mode=1 attach=0 seedWrites=0 firstPulseUs=0 afterQueuedAbort=0 aborts=1 rxBytes=0 status=ABORTED
mode=2 attach=1 seedWrites=1 firstPulseUs=500 afterQueuedAbort=1 aborts=0 rxBytes=3 status=RUNNING
  subsequent tick aborted=1 attach=1 pulseWrites=1
mode=3 attach=0 seedWrites=0 firstPulseUs=0 afterQueuedAbort=0 aborts=1 rxBytes=0 status=ABORTED
PULSE_PROBE_EXIT=0
```

Untuk mereproduksi, salin `s01-independent-pulse-probe.cpp.txt` ke file `.cpp` dalam `/tmp`. Gunakan perintah runner S-01 dengan penggantian operand `test_main.cpp` ke file probe sementara, dan tambahkan `-Icode_hardware` agar probe menemukan helper native. Seluruh executable dan object dibuat pada `/tmp`. Exit 0 menandakan probe mengobservasi semua mode di atas, termasuk perilaku mode 2, sesuai ekspetasi sebelum remediasi lebih lanjut. [Runner source](s01-run.sh)

## Kesimpulan dan residual

Deadline baru diperiksa sebelum konsumsi reply dan sesudah snapshot tepat sebelum dispatch. Kode prompt berbeda dan respons hanya dikonsumsi untuk prompt aktif. Scanner memprioritaskan `00`/`ABORT` lengkap dalam batch yang telah tersedia dan menunggu hingga fragment/batch selesai. Status interlock dari driver meliputi route, state/angle perintah dan gerak, dengan S1 fisik dikonfirmasi manual. Jalur rollback 019 berupa `Y` pada deadline atau beberapa `Y` dalam satu burst sekarang tidak menulis PWM. [Scan RX](../../../code_hardware/src/diagnostics/HardwareDiagnostics.cpp#L383) · [Predispatch](../../../code_hardware/src/diagnostics/HardwareDiagnostics.cpp#L604)

**R-A2 · Celah RX pra-dispatch, terkonfirmasi pada versi sebelum revisi dan lulus retest setelah revisi.** Ada interval dari pembacaan `readChar()` yang menemukan RX kosong ke callback gerak, meliputi dua snapshot dan pembacaan ulang jam. Sebelum revisi, byte UART yang telah siap pada snapshot kedua tidak terlihat sebelum `s1EnsureAndCommand` dan ditangani tick berikutnya. Pada hardware target, adapter S1 memanggil `GateActuator::begin()` bila belum attached. `ServoMotion::attachPwm` memasang route dan menulis seed PWM sebelum perintah ramp. Probe membuktikan write pada shim, dengan pulsa aktual dan respons mekanik ESP32 belum diukur. [Adapter target](../../../code_hardware/test/hardware/hardware_diagnostics.cpp#L153) · [Driver gate](../../../code_hardware/src/hardware/GateActuator.cpp#L17) · [Write seed PWM](../../../code_hardware/src/hardware/detail/ServoMotion.hpp#L141)

### Retest R-A2 setelah observasi RX baru

`DiagIoPort::hasPendingRx` target membaca `Serial.available()>0`, diwajibkan bersama clock pada build ESP. Sesudah snapshot, kandidat membatalkan reply final jika ada input baru sebelum dispatch. S1/S2 juga menahan langkah ramp/close jika RX kembali berisi pada titik pemeriksaan terkait. Fresh probe identik dengan outcome oracle yang mewajibkan nol pulse pada mode 2. Build C++ standar dengan `-Wall -Wextra -Wshadow -Werror` dan executable exit 0. [Source retest](s01-independent-pulse-retest.cpp.txt) · [Gerbang final](../../../code_hardware/src/diagnostics/HardwareDiagnostics.cpp#L608)

```text
mode=0 attach=1 seedWrites=1 firstPulseUs=500 afterQueuedAbort=0 aborts=0 rxBytes=0 status=RUNNING
mode=1 attach=0 seedWrites=0 firstPulseUs=0 afterQueuedAbort=0 aborts=1 rxBytes=0 status=ABORTED
mode=2 attach=0 seedWrites=0 firstPulseUs=0 afterQueuedAbort=0 aborts=1 rxBytes=3 status=ABORTED
  subsequent tick aborted=2 attach=0 pulseWrites=0
mode=3 attach=0 seedWrites=0 firstPulseUs=0 afterQueuedAbort=0 aborts=1 rxBytes=0 status=ABORTED
PULSE_PROBE_EXIT=0
```

Mode 2 mencatat dua tindakan aman terpisah, yaitu pembatalan saat menemukan byte baru dan penanganan perintah operator pada tick berikutnya. ISR masih dapat menerima byte setelah titik observasi terakhir. Status software ini membuktikan cakupan pada titik observasi RX dan tidak menggantikan cut-off fisik yang disetujui.

Kesiapan fisik, LEDC first pulse saat attach, gerak horn dan respons pelepasan tetap memerlukan pengukuran bench terpisah. Suite S-01 menilai software dan shim driver.
