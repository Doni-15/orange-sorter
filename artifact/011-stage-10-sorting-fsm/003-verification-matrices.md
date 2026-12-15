# Stage 10 — Risiko, keterlacakan dan verifikasi

**PLANNED / NOT RUN**. Baseline 151/151 native dan sanitizer. Setelah implementasi catat input, kondisi awal, expected, actual, command/exit, evidence, scenario ID, domain dan status. Pisahkan native, statis, build, runtime Wokwi, OpenGL dan bench. [Arsitektur](001-integration-plan.md) · [FSM](002-fsm-and-safety.md) · [Bench](004-empirical-protocol.md)

## Requirements dan risiko

| ID | Requirement / failure mode | Dampak dan mitigasi | Skenario |
|---|---|---|---|
| R01 | Cooperative scheduling, timeout dan cleanup | Kritis. Bus/peripheral membekukan loop dan menunda interlock. Slice, deadline dan drain. Jitter target perlu diukur. | T01–T07, B01, B04 |
| R02 | One owner Wire/HC-SR04/servo | Kritis. Ping campur menyebabkan false Exit. Token generasi, serialisasi, 61 ms sejak return. | T03–T06, I01–I03 |
| R03 | Attempt/freshness dan otorisasi sah, tanpa synthetic physically armed | Kritis. Release dengan data/model salah. Validasi per attempt dan action. | A01–A06, S01–S04, B02 |
| R04 | Interlock S2 → settle → S1 → Exit → hold/close/clear → standby | Kritis. Pinch/sweep buah atau salah wadah. Clearance gate/downstream terpisah. | S01, S03–S11, B02–B05 |
| R05 | Fault containment per phase, explicit rehome/rearm | Kritis. Detach atau reset menghilangkan torsi. Tahan PWM jika sehat dan operator recovery, tanpa retry buta. | F01–F06, S07–S11, B02, B06 |
| R06 | Cycle identity dan immutable outlet sekali | Tinggi. Stale/duplicate data pencatatan. Bind IDs, latch terminal, single slot. Belum ada persistence. | A04, S02, S12, F02, I01, V01–V02 |
| R07 | Oracle independen, regression, sanitizer, mutation | Tinggi. Gap action/transition tersembunyi. Audit reachable edge pairs dan actual evidence. | V01–V04 |
| R08 | Tidak ada klaim empiris dari simulasi | Tinggi. Asumsi fruit path/ketahanan timing salah. Izin bench dan one-fruit envelope. | B01–B06, V04 |

## Skenario terarah

| ID | Domain | Setup atau fault | Expected |
|---|---|---|---|
| T01 | Native, target | Tick 4/5 ms boundary, overshoot saat command pending dan saat gerak | Trace target eksekusi ≤4 ms dan gap ≤5 ms. Latch fault sebelum operasi baru ketika lewat, tanpa catch-up. |
| T02 | Native | 2.499/2.500/2.501 ms, reserve size, 2.931 ms virtual, clock rollover, stale now sesudah return | Publish hanya <2.500 dan semua syarat sah. Jangan memulai phase baru setelah expiry. Cleanup tetap dilacak. |
| T03 | Native, bench | NACK/partial/missing byte, stuck bus, stale AVALID, fault di tiap subfase dan restore | One owner dan repeated-start/RX utuh. Reject partial/late. Restore atau tandai unready. Ukur timeout dan overhead. |
| T04 | Native, bench | Stuck HIGH/LOW, IRQ burst/drop, partial pair, late edge, attach fault, batas 30.000 µs dan wrap | Satu generasi, pasangan edge sah dalam window, no stale. Test cleanup dan no actuator/I²C dari ISR. |
| T05 | Native | 60.999/61.000/61.001 µs, raw→batch→raw, return tanpa ping, timeout/cancel, millis/micros wrap | No overlap/early ping. Guard rebase pada return/drain, termasuk fail. |
| T06 | Native | Pause singkat/panjang, freshness/gap ±1, batch gagal sebelum atau sesudah ukuran | Pre-pause evidence invalid, fresh Fruit debounce wajib. Jangan pakai callback dari phase lama. |
| T07 | Native, statis | Color first/second exposure window ±1 µs, delayed status/word, OLED/inference out-of-budget | Tolak cross-exposure atau sample telat. OLED tidak diflush dalam armed loop. RF tanpa timing gate unavailable. |
| A01 | Native, statis | Production default, tanpa arm, fake menyatakan ready | No attach dan no PWM production. Fixture tidak tertaut. |
| A02 | Native | Synthetic, Provisional, Physical label tanpa persetujuan, profile/version mismatch | No physical authorization meski label dan route sah. |
| A03 | Native | Pilih RF unready, Rule eksplisit, version dan readiness berubah setelah classification | No fallback, no open dengan model terpilih unready atau stale. |
| A04 | Native | Attempt dari cycle berbeda, duplicate callback, old marker, ID wrap dan decision expired | Reject tanpa membuka gate. Tidak ada stale publication. |
| A05 | Native | Unknown, enum invalid, bin None, grade/route bertentangan, flags tidak konsisten | Hold/reject, tidak ada fallback Mentah. |
| A06 | Native | Simulated success melalui fakes dan negative auth production terpisah | Jejak simulated sukses tidak memberi jalur izin physical. |
| S01 | Native | Sembilan pasangan klasifikasi sah, posisi W1/W2/W3 | Log aksi menegaskan exact bin, settle, marker/open, Exit, hold, close, clear dan standby. |
| S02 | Native | Startup occupied, Empty lalu Arrival, duplicate arrival, bounce, buah baru saat busy | Hold startup, satu cycle dan no overwrite. |
| S03 | Native | S2 salah target/stall/busy, status fault dengan isMoving false; settle ±1 | S1 tidak buka. Timeout tidak dianggap at-target. |
| S04 | Native | Command open gagal setelah marker, marker invalid/duplikat, pre-marker/same-tick echo | No success/Exit. Cleanup marker ketika cycle dibatalkan. |
| S05 | Native | Disarm atau late tick di antara enqueue dan langkah PWM, atau saat opening | Guard diperiksa sebelum langkah. Containment, no further unauthorized PWM. |
| S06 | Native | Matching Exit ketika opening, replay Exit dan request ulang | Latch maksimal sekali, min hold/clearance tetap. |
| S07 | Native | Hold/jam deadline −1/0/+1, sensor timeout/ambiguous/invalid ketika menunggu Exit | No synthetic Exit atau force-close. Fault pada cutoff. |
| S08 | Native | Gate path belum clear walau Empty, stale atau buah baru sebelum close | Close ditolak, latched Empty saja tidak cukup. |
| S09 | Native | Fault saat closing, S1 belum closed, margin tutup belum cukup | No S2 motion. Containment per phase. |
| S10 | Native | Clearance downstream ±1, objek tertahan, expiry sebelum clear | No S2 standby tanpa policy lulus. Tidak auto-clear dari jam timeout. |
| S11 | Native | Standby salah/stall, route hilang atau detach | Fault tanpa success. |
| S12 | Native | Slot pending, consume berulang, duplicate Exit/fault, reset/rollover | Outcome terminal sekali per runtime cycle. Pending menahan admission. Tidak persistensi. |
| F01 | Native | Fault injection pada setiap state, termasuk setup, motion, wait dan slot | Containment sesuai phase. Tidak ada successful completion hasil fault. |
| F02 | Native | Simulasi reset di setiap fase release dan sesudah publish | Boot disarmed, tanpa replay. Outcome RAM dapat hilang. |
| F03 | Native | Loss of route/torque, driver detach, sensor disconnect menunggu Exit | No further unsafe command, S2 fixed. Tidak menyatakan closed secara fisik. |
| F04 | Native | Recovery tanpa inspeksi atau clearance, kemudian recovery authorized | Block sampai semua syarat terpenuhi. Rehome terurut dan Empty bootstrap. |
| F05 | Native | Late tick + valid edge, lost route + Empty, expired attempt + duplicate success | Fault/deadline menang dari success, tanpa fallback. |
| F06 | Native | Cleanup timeout saat cancellation, fault recovery timeout | Fail closed, drain resource, no automatic admission. |
| I01 | Native integration | Coordinator + sampler/tracker, cursor acquisition, driver shim, Stage 8A native dan mapper Stage 9 | End-to-end sintetis, ID handoff, no counter/cloud dan interlock pada command trace. |
| I02 | Native integration | Shim Wire/GPIO dengan faults schedulable dan guarded release | Tiap poll menjaga owner, deadlines dan no overlapping ping. |
| I03 | Statis/build | Audit dependency, compile guard fixture, entry point produksi | Satu composition, no extra task, no fixture atau hidden actuator consumer. |
| V01 | Native, sanitizer | Independent oracle, bounded exhaustive dan seeded trace | Assert invariant per action/transisi. Bukti reachable pair coverage dan gap. |
| V02 | Native, sanitizer | 1.000 siklus virtual success/abort/recovery dan stress event | No orphan in-flight request, duplicate, slot overwrite atau unbounded resource. |
| V03 | Native/mutasi | Semua mutasi di bawah dan 151+ native/sanitizer | Control, mutation evidence, analisis survivor, all baseline. |
| V04 | Build, statis | Production dan smoke terdampak, traceability review | Build terpisah dari runtime/bench. Wokwi NOT RUN bila belum dijalankan. |

## Oracle independen

Gunakan ledger aksi eksternal dengan grammar milestone sukses: valid Arrival/Attempt → route S2 → commanded target + settle → authorized marker/open → matching Exit + hold + gate clearance → close + downstream clearance → standby → emit sekali. Ledger mencocokkan urutan dan batas waktu dari fixture, dengan expected bin dari tabel bisnis, tanpa menyalin switch production. Prefix yang belum memenuhi milestone tidak boleh menghasilkan aksi berikutnya. Fault memotong grammar dan membawa containment menurut jenis fase. Strict fakes membedakan command accepted, PWM step, commanded completed dan hardware fault, tanpa auto-success pada permintaan invalid.

Enumerasi **8 simbol, panjang 0–4, dari 10 prefix state/risk** (46.810 traces sebelum deduplikasi). Simbol terdiri dari evidence Fruit, Empty, Timeout/Invalid, Deadline, Fault/Disarm, Replay, Ready/Completed dan EarlyTick. Prefix diberikan lewat langkah sah, atau fault injection yang didokumentasikan. Tambah jejak terarah untuk tiap transition, seluruh forbidden transition dan reachable transition-pair yang belum kena. Laporkan unreachable pairs beserta alasan. Random **seed 0xEC010010, 32 jejak × 1.000 langkah**, termasuk rollover dan interaksi multi-fault berisiko. Setelah **setiap** action/transisi, assert no unauthorized open, illegal simultaneous movement, invalid route, stale/cross-cycle data, markerless Exit, false/duplicate outcome, bypass ownership/deadline dan auth synthetic. Saat mismatch simpan seed, failing prefix, model/actual state, waktu, IDs serta command log.

## Targeted mutations

| ID | Mutasi | Skenario |
|---|---|---|
| MU01 | Skip S2 positioning atau pilih bin salah. | S01, S03 |
| MU02 | Skip settle, anggap timeout sebagai at-target atau ubah comparator settle. | S03 |
| MU03 | Bypass authorization, Synthetic dianggap Physical, classifier invalid dianggap valid. | A01–A06 |
| MU04 | S2 bergerak saat S1 open/closing atau sebaliknya, ignore clearance. | S03, S05, S08–S10 |
| MU05 | Terima stale/foreign acquisition atau rollover salah. | T02, T06, A04 |
| MU06 | Timeout, stale atau marker lama dianggap Exit. | S04, S06, S07 |
| MU07 | Duplicate completion, atau fault diabaikan dan publish Success. | S11, S12, F01–F03 |
| MU08 | Deadline ≤ atau cached time sebelum operasi sinkron. | T01, T02, T07 |
| MU09 | Bypass minimum idle ping, guard owner atau cleanup. | T04, T05, I02 |
| MU10 | Jam timeout mengganti downstream clear atau min hold dihapus. | S07, S09, S10 |
| MU11 | Unconditional detach atau recovery tanpa rehome/Empty. | F01–F06 |

Jalankan baseline dan mutation replay pada salinan sementara. Simpan command, hash, counterexample dan exit. Compile failure dipisahkan. Survivor non-ekuivalen membutuhkan remediation; equivalence harus dijelaskan dari definisi domain dan guard.
