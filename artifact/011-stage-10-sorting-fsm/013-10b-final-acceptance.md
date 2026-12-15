# Stage 10B — Final Local Acceptance & Focused Pass-2 Review Record

**Waktu:** `2026-12-13T16:17:00+07:00` (WIB)  
**Agent / Runtime:** Antigravity CLI (`agy`) + Read-Only Focused Reviewer (`research`, conversation `1d32a9d2-0211-47c4-98fd-fadf15623d18`)  
**Status:** **`LOCAL ACCEPTED AND ARCHIVED`** · Stage 10 keseluruhan `PARTIAL` · Production timing gate `OPEN` · Firmware produksi `DISARMED` · Stage 10C `PENDING`.

---

## 1. Conditional Acceptance Gate Verification

Doni menetapkan **Conditional Acceptance Stage 10B** dengan syarat satu focused independent review terhadap perbaikan Pass 2 pada revisi yang cocok dengan manifest final pasca-remediasi (`10b-rem-source.sha256`), tanpa mengulang suite mahal bila hash dan evidence cocok.

- **Reconciliation:** `sha256sum -c artifact/011-stage-10-sorting-fsm/evidence/10b-rem-source.sha256` (`101/101 OK`, `EXIT=0`) dan `sha256sum -c artifact/011-stage-10-sorting-fsm/evidence/10b-rem-evidence.sha256` (`11/11 OK`, `EXIT=0`). Seluruh 7 file yang diubah pada remediasi diverifikasi hash-nya oleh reviewer secara langsung di disk.
- **Evidence Diterima (tanpa re-run sia-sia karena manifest cocok byte-for-byte):**
  - Native regression: **203/203 PASS** (167 baseline + 36 Stage 10B)
  - ASan/UBSan: **203/203 PASS**
  - Targeted mutations: **37/37 non-equivalent mutations detected** (0 survivors)
  - ESP32 builds: **10/10 SUCCESS** (`esp32doit-devkit-v1`, `smoke_01..08`, `timing_10a`)
  - Sequences & stress: `46.810` exhaustive traces, `32×1.000` randomized steps (seed `0xEC010010`, 28 validated outcomes), `36/36` timed state-seeded sequences lintas 12 fase, `1.000` stress cycles (500 sukses + 500 stopped/recovered), `edges=30`, `transition pairs=50`.

## 2. Focused Pass-2 Review Findings

1. **Unexpected empty coinciding with actuator route loss (`OrangeSorter.cpp:363-369`) — `PASS`:** `holdSafe = gateClosed() && io_->guide.isReady()` mencegah `Hold` bila route hilang; `unexpected_empty_with_lost_route_faults_instead_of_hold` terbukti RED→GREEN (`10b-rem-pass2-red.txt:37` → `10b-rem-tdd-green.txt:37`) dan mutasi `Pass2-Imp1` terdeteksi (`exit=1`).
2. **`GateState::Fault` and route loss in `rehomeCanHold()` (`OrangeSorter.cpp:165-171`) — `PASS`:** `gateSafe` membedakan `GateState::Detached` dari `GateState::Fault`/unrouted pada S1 dan `guideSafe` menjaga sudut standby S2; `route_lost_faulted_actuator_during_recovery_never_enters_hold` (menggunakan `SetengahMatang` `W2 = 0°`) terbukti RED→GREEN (`10b-rem-pass2-red.txt:38` → `10b-rem-tdd-green.txt:38`) dan mutasi `Pass2-Imp2` terdeteksi (`exit=1`). *(Catatan non-blocking: `SortingActuator` Stage 4 di luar scope tidak mengekspos `status()`, sehingga kondisi sempit S2 route-lost saat sudah di `0°` dengan S1 live-routed `Closed` menghasilkan `Hold` yang tetap memblokir gerak dan mewajibkan `begin()` + `guide.begin()` sebelum `Idle`.)*
3. **Immediate `p.abandon()` on `TickTiming::Overrun` and `Fault`-drain (`OrangeSorter.cpp:515-528, 730-804`) — `PASS`:** Seluruh 4 jalur overrun (`Measuring` poll, `tick()` gap, sample, post-`advance()`) memanggil `finish()` lalu langsung `p.abandon()` bila `p.active()`, dan `Fault`-drain langsung `p.abandon()` bila `!hold.allowsWire() || gap == Overrun || kDrainWindowMs` atau post-poll `Overrun`; `measuring_overrun_and_fault_drain_overrun_immediately_abandon` (3a/3b/3c) terbukti RED→GREEN dan mutasi `Pass2-Imp3a/3b/3c` seluruhnya terdeteksi.

## 3. Pass-2 Minor Dispositions

| Item | Disposition | Lokasi | Alasan |
|---|---|---|---|
| Minor 1 (`M2` priority consistency di `GuideSettling` & `tick()` entry) | **`FIXED`** | `OrangeSorter.cpp:49-64, 595-610, 745-754` | `classifyFaultReason()` (`Actuator > Stop > Timeout > Timing > Interlock`) konsisten di seluruh titik fault sambil tetap menunggu `gatePathClear` di `GuideSettling` saat sehat. |
| Minor 2 (Test-honesty tightenings: `C1c` one-shot `refuseDrainOnce` & mandatory `out.has_value()`) | **`FIXED`** | `Fixture.hpp:92, 120-127`, `Behavior.hpp:390-403`, `Sequences.hpp:151-158` | `refuseDrainOnce` memastikan `FruitDetected` fault tanpa fallback `finish()`, dan `Sequences.hpp:154` mewajibkan outcome non-kosong pada semua fase ter-admit. |
| Minor 3 (Dokumentasi kontrak parameter `OrangeSorter::tick(uint32_t nowMs)`) | **`FIXED`** | `OrangeSorter.hpp:111-112`, `OrangeSorter.cpp:715` | Memperjelas bahwa `nowMs` dipertahankan untuk kompatibilitas API sementara jadwal internal membaca `millis()`/`micros()` monotonic. |

- **Material defects found:** **None.**
- **Final Verdict:** **`ACCEPT STAGE 10B LOCAL IMPLEMENTATION AND VERIFICATION.`**

## 4. Archival & Residual Risks

- Snapshot final diarsipkan di [10b/final/README.md](10b/final/README.md) dengan checksum terverifikasi [10b/final/SHA256SUMS](10b/final/SHA256SUMS) sesuai `STD-ARTIFACT-01`.
- Seluruh historical evidence Codex (`10b-*.txt`, `10b-source.sha256`, `check-10b-mutations.py`) dan AGY (`10b-rem-*`) tetap dipertahankan utuh.
- **Timing blockers & residual risks tetap terbuka:** Production timing gate `OPEN` (`timing_10a` pada ESP32 fisik), Stage 5B physical calibration, Stage 8B actual RF model & golden-vector parity, Stage 10C bench `B01–B06`, Wokwi runtime, dan Stage 17–18 academic acceptance; firmware produksi tetap `DISARMED`.
