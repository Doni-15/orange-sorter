# Stage 10 — Kontrak FSM, otorisasi dan interlock

**PROPOSED / AWAITING_APPROVAL**. Pertahankan nilai enum `SystemState` existing. Tambah `GuideSettling`, `ClosingGate`, `WaitingClearance`, `ReturningGuide`, `Hold` di akhir karena masing-masing memiliki timer dan hak gerak berbeda. `ReleasingFruit` memantau opening, `WaitingSettle` menjadi open hold/exit confirmation, dan `LoggingAndReset` menutup cycle serta menyediakan outcome. Stage 11 tetap pemilik logging. [Rencana](001-integration-plan.md)

## Otorisasi

| Tingkat | Syarat | Kewenangan |
|---|---|---|
| Measurement valid | Ok, lengkap, elapsed <2.500 ms, pasangan ID attempt/cycle aktif benar, profil snapshot sesuai, timestamp segar saat admission. | Data sensor pada attempt. Identity logis tidak membuktikan objek fisik sama. |
| Classification valid | `classifyCurrentAttempt` Ok, kedua enum sah, flag valid dan version sesuai classifier yang dipilih. | Dua label. Panggil sekali per attempt. |
| Routable | Mapper Stage 9 memberi W1/W2/W3 dan grade sah dengan provenance/version dipertahankan. | Tujuan logis. |
| Physical authorization | Explicit arming setelah commissioning, bukti Stage 5B/8B, timing dan interlock lulus, satu classifier sah dan ready, profil Physical sesuai ID/version yang disetujui, power/mechanical readiness, release guards lengkap. | Hak sementara untuk tindakan. Periksa sebelum enqueue dan setiap langkah PWM bermakna. Cabut saat fault/disarm, deadline atau hilang readiness yang relevan. |

Production tetap disarmed pada deliverable lokal. Rule atau RF dipilih eksplisit. RF saat ini ModelNotReady dan rule fisik belum aktif. Tolak profil Synthetic/Provisional, model unapproved, fixture, version/provenance mismatch. Tidak ada fallback. Native simulated success memakai seam test-only yang tidak bisa meng-arm produksi. Freshness pre-release memeriksa live Fruit dan umur decision/cycle. Usulan `maxDecisionAgeMs` masih perlu pengukuran, terpisah dari freshness admission, karena S2 dan settling sendiri dapat melampaui age fixture 100 ms.

## Event, prioritas dan identitas

- Coordinator mengikat tracking cycle ID dari tracker dengan attempt ID dari acquisition dalam satu runtime session. Bekukan classification/route. Terima satu Arrival dan satu matching post-marker Exit. Tolak replay, ID nol, old attempt dan callback yang tertunda. Rollover memakai pengurangan modular dalam horizon <2³¹. Boot membuat sesi baru.
- Prioritas fault/disarm dan deadline menang atas edge/success tepat pada batas eksklusif. Minimum hold, settle dan clearance memakai `elapsed >= min`. Jam/deadline state habis saat `elapsed >= max`. Ambil waktu segar sebelum event/guard dan sesudah operasi sinkron. Maksimal satu transisi aplikasi per dispatch, tanpa catch-up.
- Drain pending ping sebelum raw→batch lalu invalidate evidence. Setelah batch, polling baru harus membangun bukti Fruit hingga live sebelum release boleh diotorisasi. Bila buah hilang sebelum marker, tahan cycle dan minta validasi ulang. Exit sah ketika opening dapat dilatch, tetapi close masih memerlukan minimum hold serta clearance. Negative evidence, stale, ambiguous, invalid atau timeout tidak mengonfirmasi Exit.
- Startup membutuhkan acknowledge/rehome yang diawasi dan Empty stabil sebelum cycle baru. Tracker boleh mendeteksi buah yang sudah ada saat boot. Coordinator menahannya untuk intervensi dan bootstrap ulang. Arrival baru selama cycle atau sebelum clearance tidak bisa mengganti cycle aktif dan dapat memicu containment.

### Waktu mekanik

S1 open hold **1–2 s** (1.200 ms nominal) dimulai setelah commanded open dan allowance fisik yang disahkan. Exit dini tidak mempersingkat hold. Limit 2 s tidak mengizinkan force-close bila path belum clear. Settling S2 dimulai setelah commanded target dan route PWM sehat. S1 close menunggu matching Exit, fresh Empty, min hold dan clearance sweep blade/stopper. S2 standby baru setelah S1 commanded closed plus allowance tutup dan clearance downstream. Maximum jam timeout terpisah dari evidence clear. `s2PositionMaxMs`, `s2SettleMinMs`, `openingMaxMs`, `exitMaxMs`, `gatePathClearMinMs`, `closingMaxMs`, `downstreamClearMinMs`, `clearanceMaxMs`, dan `standbyMaxMs` berstatus **proposed**, belum bernilai empiris. Validasi ordering dan konsistensi dengan slew sebelum arming.

Tidak ada sensor downstream. Candidate policy clearance hanya untuk satu buah dan envelope lintasan yang diukur dan disetujui, dengan waktu konservatif dan guard no jam/fault. Alternatif terbatas untuk commissioning adalah konfirmasi operator. Bila bukti tidak cukup untuk menyetujui policy, auto-standby dan cycle berikutnya tetap disabled. Timer dan simulasi tidak membuktikan chute bebas dari buah tertahan. [Geometri](../../simulasi_opengl/config/geometry.json) · [Interlock desain](../../simulasi_opengl/src/mechanical/Kinematics.cpp) · [Protokol empiris](004-empirical-protocol.md)

## State-transition table

| Source | Event dan guard | Action → destination | Timeout/failure response | Forbidden |
|---|---|---|---|---|
| Uninitialized | Boot passif. Arm eksplisit sesudah commissioning dan clear fisik | Init sensor disarmed. Saat arm sah, lakukan rehome terurut S1 kemudian S2. Empty stabil dan ready → Idle | Init/rehome deadline proposed. Occupied/unknown → Hold, hardware fault → Fault | Attach/PWM gerak tanpa izin |
| Idle | Arrival baru, armed, Empty baseline sebelumnya, S1 closed dan S2 standby sesuai policy, slot outcome kosong | Reserve cycle → FruitDetected | No arrival tetap Idle. Sensor failure berkepanjangan menginhibit arm | Timeout sebagai arrival, reuse ID |
| FruitDetected | Fresh Fruit dan HC-SR04 tersedia | Bind attempt, invalidate evidence, start cooperative → Measuring | Deadline stabilisasi/handoff proposed → Hold/Fault | Ping raw/batch tumpang tindih, motion |
| Measuring | Ready sebelum <2.500 ms dan pasangan ID cocok | Freeze measurement → Classifying | Cancel/timeout: hentikan admission, drain cleanup → Hold/Fault | Late/partial/stale output atau restart cycle yang sama |
| Classifying | Admission Ok, classifier ready, routable dan S1 closed/clearance memenuhi guard S2 | Freeze label/route, enqueue command bin sekali → PositioningGuide | Slice target ≤4 ms. Unknown/invalid/not-ready → Hold. Servo/timing fault → Fault | Silent fallback, route dari ukuran, membuka gate |
| PositioningGuide | S2 route sehat, commanded angle cocok dengan bin dan slew selesai, S1 closed | Mulai settle timer → GuideSettling | Position deadline atau unhealthy route → Fault, meski isMoving false | Timeout dianggap at-target atau S1 open |
| GuideSettling | S2 target dan route tetap sehat, settle minimum, Fruit fresh setelah batch, decision/authorization masih sah | Pasang marker untuk cycle aktif, lalu enqueue S1 open sekali dalam dispatch yang sama → ReleasingFruit | Marker gagal: jangan buka. Command gagal: batalkan cycle serta marker, Fault. Freshness/settling deadline → Hold/Fault | Marker tanpa izin, S2 standby, PWM sebelum guard |
| ReleasingFruit | S1 sehat mencapai commanded open, S2 fixed. Dapat latch Exit yang sah setelah marker | Catat commanded-open time → WaitingSettle | Opening timeout, revoke atau PWM fault → Fault | Sweep S2, marker duplikat, Exit dari command success |
| WaitingSettle | Matching Exit, fresh Empty, min hold dan clearance gate terpenuhi | Command close sekali → ClosingGate | Exit/jam/clearance maximum → Fault, tanpa force-close | Close dini, timeout sebagai Exit, ubah S2 |
| ClosingGate | S1 sehat di commanded closed, S2 masih fixed | Mulai atau lanjut allowance tutup dan clearance downstream → WaitingClearance | Fruit baru di sweep, fault atau closing timeout → Fault | Paksa langkah close atau pindah S2 |
| WaitingClearance | S1 commanded closed + margin, approved downstream policy terpenuhi, no jam/arrival baru | Enqueue S2 standby sekali → ReturningGuide | Clearance maximum → Fault tanpa sweep | Pakai Exit sebagai bukti downstream clear |
| ReturningGuide | S2 standby commanded sehat dan stabil, S1 masih closed | → LoggingAndReset | Standby timeout → Fault | Open kembali atau complete saat standby gagal |
| LoggingAndReset | Semua terminal guard lulus dan slot kosong | Emit success sekali, tunggu slot dikonsumsi dan Empty fresh → Idle | Slot belum dikonsumsi: backpressure, tetap aman | Drop/overwrite outcome atau publish ulang |
| Hold | Unknown/invalid sebelum release atau startup occupied | Tahan closed PWM yang sudah tervalidasi. Emit reject jika ada admitted cycle dan slot kosong. Tunggu acknowledge/reset → Uninitialized | Ketidakpastian mekanik naik → Fault | Auto-retry cycle lama atau gerakan baru |
| Fault | Fault global atau actionable fault state | Latch sebab, stop admission, drain cleanup, containment per phase, emit fault sekali jika cycle admitted | Recovery operator saja setelah safe clear dan rehome. Timeout recovery tetap Fault | Success palsu, unconditional detach, auto-resume |

## Containment dan recovery

| Fase ketika fault | Respons minimum |
|---|---|
| Sebelum release dan closed terbukti sesuai policy | Tahan S1 closed PWM jika sehat. Hentikan langkah S2 jika perlu dan pertahankan output terakhir. Cabut izin serta drain sensor. |
| S1 opening/open dengan exit/clearance unknown atau sensor hilang | S2 fixed. Jangan force-close atau detach. Hentikan progress S1 bila gerak lanjut berisiko, tahan last PWM bila masih sehat. |
| S1 closing dan path mungkin kembali occupied | Hentikan langkah yang berisiko, jangan lanjut menutup buta. S2 tetap fixed. |
| S1 closed tetapi downstream belum clear, atau S2 diduga stall | Jangan sweep atau reattach otomatis. Tahan PWM bila jalur sehat. Kehilangan route dapat membuat driver detach sendiri, sehingga torsi penahan tidak terjamin. |
| Reset/daya hilang/binding | Blokir gerak hingga pemeriksaan operator, power dan route sehat, path clear, safe rehome S1 lalu S2, bootstrap Empty stabil dan arm eksplisit. Jangan replay command, paksa stall atau naikkan endpoint. |

Disarm secara logis tidak memulihkan posisi mekanik. Last PWM, successful command, currentAngleDeg dan isMoving hanya bukti commanded motion. Gate EC-01 membawa dual rounded pins yang ikut bergerak saat blade berayun keluar. Sweep S1 dan S2 harus memiliki clearance terpisah. OpenGL memiliki simulated fallback/timing yang tidak boleh disalin ke controller fisik. Recovery membuang attempt/marker/evidence lama tanpa menggunakan hasil lama. [EC-01](../../simulasi_opengl/docs/CHANGE-REGISTER.md)

## Outcome untuk Stage 11/12

Satu snapshot immutable by value per admitted runtime cycle, dengan cycle ID, optional attempt dan validated measurement/provenance, classification/routing, commanded S2 angle, outcome Success/Rejected/Fault + first reason dan timestamp uptime. Bedakan open request diterima, commanded open selesai, matching chamber Exit, dan sequence lengkap. Nilai yang belum diketahui dicatat absent. Bin landing tetap tidak teramati.

Slot tunggal diisi sekali dan `takeOutcome()` mengembalikan nilai serta mengosongkan slot. Tahan admission baru jika slot belum dikonsumsi. Terminal latch mencegah duplicate outcome dari fault/poll berikutnya. Stage 11 membaca snapshot untuk CSV, Stage 12 memiliki counter. Tidak ada persistence, jaminan exactly-once lintas reboot, queue offline, NTP atau telemetry.
