"""Write the observed test matrix without converting observed failures into passes."""
import csv
from pathlib import Path

qa = Path(__file__).resolve().parents[1]
table = """T01|QA-01/16|Checksum final dan provenance|SHA256SUMS dan 18r3 manifests cocok|16 seal; 287/287 018; 164/164 source; 6/6 pra-arsip biner; 8/8 provenance; 10/10 evidence; 77/77 export; exit 0|STATIC_ANALYSIS|PASS|archive-verification.log|0|Snapshot dan checkout
T02|QA-16|Hash source aktif terhadap snapshot|Kecocokan source atau selisih dijelaskan|163/164 karena dokumen traceability diperbarui setelah arsip; diff diperiksa|STATIC_ANALYSIS|PASS|archive-verification.log|0|Snapshot 18r3 dan checkout
T03|QA-15/16|Pemeriksaan tautan lokal|Panduan dapat direlokasi|219 kemunculan link arsip dan 61 target hilang berbeda; cakupan diperluas 598 dan 61. Anchor tidak diuji.|STATIC_ANALYSIS|FAIL|archive-verification.log|0 inventory|Arsip
T04|QA-13|Native suite penuh|353 sukses|353/353, 23 suite, exit 0|NATIVE_TEST|PASS|native.log|0|Snapshot 18r3
T05|QA-13|Sanitizer dengan leak pada sandbox default|353 sukses dengan ASan/UBSan/LSan|353 assertion lulus, 23 proses suite gagal di tahap ptrace LeakSanitizer. Tool melabeli returncode 1 sebagai SIGHUP.|SANITIZER|BLOCKED|sanitizer.log; sanitizer-environment.log|1|Snapshot 18r3
T06|QA-13|Sanitizer tanpa leak di sandbox|353 sukses, LSan dikecualikan|353/353 dengan ASan/UBSan|SANITIZER|PASS|sanitizer-no-leaks.log|0|Snapshot 18r3
T07|QA-13|Sanitizer dengan leak setelah eskalasi sandbox|353 sukses dengan leak aktif|353/353, 23 suite, exit 0|SANITIZER|PASS|sanitizer-with-leaks.log|0|Snapshot 18r3
T08|QA-13|Python unittest standard|22 lulus|22/22|NATIVE_TEST|PASS|tooling-normal.log|0|Snapshot 18r3
T09|QA-13|Python unittest -O|22 lulus|22/22|NATIVE_TEST|PASS|tooling-optimized.log|0|Snapshot 18r3
T10|QA-13|Targeted mutation suite dan oracle Unity|45 deteksi valid, zero survivors|45 deteksi, 0 survivors, 0 compile error/crash; 45 assertion terkonfirmasi|MUTATION|PASS|mutation.log; mutation-oracle.log|0|Snapshot 18r3, mutasi ephemeral
T11|QA-12/13|Build target environments|12 sukses|12/12. Build bersih awal mencatat 44 warning vendor; offline verification exit 0.|TARGET_COMPILE|PASS|target-esp32.log; target-esp32-offline.log|0 offline|Snapshot 18r3
T12|QA-09/12|ELF komposisi, diagnostic isolation, reloc, object sizes|11 komponen, 0 leak dan dua timeout setters pada dua object|11/11, 0/7 leak, 2/2 relokasi, 14/14 ukuran, 9/9 object inti|TARGET_LINK|PASS|xtensa.log|0|ELF fresh 18r3
T13|QA-12/16|SHA dan segment provenance rebuild|Payload bisa diterangkan ulang|4/4 payload/header cocok setelah koreksi metadata; hash file ELF/BIN biasa berbeda|TARGET_LINK|PASS|target-images.log; timestamp-delta.log|0|Arsip/fresh 18r3
T14|QA-13/16|Arduino export dan PlatformIO link|77 file identik dan link|77 manifest identik, link sukses dengan tiga warning preprocessing proyek|TARGET_LINK|PASS|arduino-export.log; arduino-export-equality.log; arduino-link-offline.log|0|Ekspor 18r3
T15|QA-16/17|Arduino CLI full sketch build|Link Arduino CLI aktual|Binary arduino-cli tidak tersedia|TARGET_LINK|BLOCKED|toolchain.log|N/A|Ekspor 18r3
T16|QA-14|Wokwi lint/netlist offline|Diagram valid dan 27 koneksi benar|Lint exit 0 dengan dua warning spare dan tiga info; netlist lulus|STATIC_ANALYSIS|PASS|wokwi-lint.log; wokwi-netlist.log|0/0|Salinan active Wokwi + Pins snapshot
T17|QA-14|Wokwi runtime|Boot aman pada simulator|Token CLI tidak tersedia; tidak mengakses kredensial tambahan|SIMULATION|BLOCKED|toolchain.log|N/A|Wokwi
T18|QA-14|OpenGL CMake build dan CTest|Build dan geometri/kinematika/physics lulus|1/1 CTest, 22 keluaran PASS, 19 lokasi assertion|SIMULATION|PASS|opengl-build.log; opengl-ctest.log|0/0|Salinan active OpenGL
T19|QA-14|Grade OpenGL versus firmware, 3x3|Sembilan grade konsisten|6 nonripe grade mismatch; 9 kategori/ukuran cocok, 3 grade matang cocok|SIMULATION|FAIL|commissioning-simulator-grade.txt|1|Salinan active sources
T20|QA-04/05|Averaging dan kalibrasi: ID, Physical, range, EC-01 dan label|ID unik, Physical diproses setelah kualifikasi, sembilan rute dan invalid guarded|ID 1/1 vs 1/2, Physical ditolak; average 10, clipping, formula host dan 9/9 grade lulus|NATIVE_TEST|FAIL|safety-sensors-oled.log|1 harness|Snapshot 18r3 + fixture independen
T21|QA-06|Cold rehome dan route W1–W3|Semua rute selesai dengan policy dan cold rehome aman|W1/W3 berhenti di 70 derajat, W2 lulus, cold rehome fault pada S2 detached|NATIVE_TEST|FAIL|safety-motion.log|1 harness|Snapshot 18r3 + fixture independen
T22|QA-11|Parser/abort, invalid inputs, konfirmasi servo dan menu summary|No stale auth; verdict dan CSV jujur|Deadline/rollover/burst dispatch, boot bus false PASS; abort containment positif; 5 ketidakcocokan pada satu harness|NATIVE_TEST|FAIL|safety-diagnostics.log|1 harness|Snapshot 18r3 + fixture independen
T23|QA-04/07/11|Cold TCS/OLED readiness, HC ping guard, OLED NACK dan 1 tx/slot|Initial conversion siap; ping guard; recovery dan timeout restore|3/3 cold TCS gagal; ping 812 µs; OLED 0 recovery dalam 1000 tick. Batas slot, preemption dan restore lulus.|NATIVE_TEST|FAIL|safety-sensors-oled.log|1 harness|Snapshot 18r3 + fixture independen
T24|QA-11|Oracle CSV diagnostik strict|9 kolom dan terminator CRLF RFC 4180|20 baris, 9 kolom dan ID benar, tetapi LF-only|NATIVE_TEST|FAIL|safety-csv-oracle.log|1|Snapshot 18r3 + fixture independen
T25|QA-08|SPSC dan bridge concurrency stress TSan|Tidak laporan race pada schedule host yang dijalankan|1 juta transfer, 3000 bridge cycles, 1000 reset, konsisten per run|SANITIZER|PASS|data-tsan.log|0|Snapshot 18r3 + fixture independen
T26|QA-10|CSV/log/counter/fault-after-exit dan conservation FIFO|Record valid dan accounting sesuai oracle|89 x 24 baris, 18 fault setelah exit, 73 FIFO V11, 16 overflow sesuai kebijakan, 14 outbound pin|NATIVE_TEST|PASS|data-native.log; data-csv-oracle.log|0 oracle; subtest positif|Snapshot 18r3 + fixture independen
T27|QA-08/09/10|Stress adverse: pause, NTP, offline, V11|Pause reliable, timestamp akurat, event tidak hilang|N-02,03,05,06,07 direproduksi pada native dan ASan/UBSan|NATIVE_TEST|FAIL|data-native.log; data-asan.log|1 dan 1 harness|Snapshot 18r3 + fixture independen
T28|QA-07/09/12|Static TLS stack path, timeout runtimes dan lifetime NTP|Resource siap, pointer owned dan deadline end-to-end|1.536 B alokasi vs ≥1.664 B call chain; pointer tersimpan lwIP dan guard tak memotong DNS sinkron|TARGET_LINK|FAIL|data-target-audit.log; commissioning-stack.txt|0 alat inspeksi|Arsip dan ELF baru 18r3
T29|QA-15|Dry-run operator CMD dan checkout secrets|Aman terhadap input path salah|False CLEAN dan path secret arsip tidak di-ignore; klaim absolute arming path tidak lengkap|STATIC_ANALYSIS|FAIL|commissioning-review.md|0 untuk false CLEAN|Aktif + 018 archive
T30|QA-03/07|ESP32, timing Option A, actuator endpoint, resource runtime|Bukti alat ukur dan fixture komposisi|Bench/power/flash/arming tidak dijalankan. Kualifikasi full production masih pending.|PHYSICAL_BENCH|BLOCKED|../005-physical-readiness-checklist.md|N/A|Perangkat belum dibuktikan
T31|QA-09/10|Hosted NTP/Blynk dan reconnect|V0–V14 dan record tervalidasi|Tidak ada koneksi test device atau production|LIVE_CLOUD|NOT_RUN|data-review.md|N/A|Bukti hosted belum tersedia
T32|QA-17|Akademik PAS AT-01–06 dan pengumpulan|Data per buah, konsistensi, dashboard, akurasi dan dokumen akhir|Bukti empiris tidak tersedia; prosedur dan driver dianalisis|ACADEMIC_EMPIRICAL|BLOCKED|../006-academic-compliance-checklist.md|N/A|Data aktual belum tersedia
T33|QA-16|Seal/manifest historis|Seal formal seluruhnya lulus; hash lama dicocokkan dengan objek yang dapat ditemukan|94 manifest; 5604/6463 baris cocok pada kandidat versi yang tersedia; 0 seal formal gagal; pre-remediation source dan biner tidak seluruhnya dipertahankan|STATIC_ANALYSIS|PASS|historical-provenance.log|0|Arsip historis dan checkout
T34|QA-08/13|LSan harness independen (tanpa eskalasi tambahan)|Analisis leak aktif|Terhalang ptrace. Full regression dengan LSan aktif sudah lulus terpisah.|SANITIZER|BLOCKED|data-lsan-blocked.log|1|Harness independen
T35|QA-14|WASM chip runtime pada shim ABI Node|ID, warmup, exposure, coherent reads dan cleanup|ID 0x44; AVALID 52.8 ms; 21504 clipping; repeat word dan E6 lulus|SIMULATION|PASS|wokwi-wasm-oracle.log|0|Salinan active WASM
"""
command_groups = {
    "T01 T02 T03": "timeout 160s python3 -B evidence/audit-integrity.py archives",
    "T04 T05 T08 T09": "bash evidence/run-local-qa.sh; log mencatat command timeout dan cwd",
    "T06 T07": "Lihat command timeout, cwd dan pengaturan sanitizer pada log",
    "T10": "timeout 570s python3 -u -B evidence/audit-mutation-exits.py ARCHIVED_RUNNER_IN_TEMP",
    "T11 T12 T14": "bash evidence/finalize-target-qa.sh dan bash evidence/run-simulation-and-sketch.sh",
    "T13": "bash evidence/audit-target-images.sh; bash evidence/run-rebuild-package-path.sh; bash evidence/run-timestamp-delta.sh",
    "T15 T17": "Probe ketersediaan CLI dan konfigurasi; lihat toolchain.log",
    "T16 T18": "bash evidence/run-simulation-and-sketch.sh; log mencatat command timeout dan cwd",
    "T19": "Lihat command g++ dan invocation pada commissioning-simulator-grade.txt",
    "T20 T21 T22 T23 T24": "bash evidence/run-safety-review.sh; lihat command dan exit di safety-review.md dan log",
    "T25 T26 T27 T34": "bash evidence/run-data-qa.sh dengan mode plain/asan/tsan; command lengkap di data-review.md",
    "T28": "python3 -B evidence/data-target-audit.py dan pemeriksaan tambahan commissioning-stack.txt",
    "T29": "git check-ignore dan fallback nm di reproduksi commissioning-review.md",
    "T30 T31 T32": "N/A, bukti fisik atau hosted tidak dieksekusi",
    "T35": "timeout 15s node evidence/wokwi-wasm-oracle.cjs CHIP_WASM_COPY",
    "T33": "timeout 150s python3 -B evidence/audit-historical.py",
}
commands = {key: command for keys, command in command_groups.items() for key in keys.split()}
with (qa / "004-independent-test-matrix.csv").open("w", newline="", encoding="utf-8") as file:
    output = csv.writer(file)
    output.writerow(["ID", "Domain", "Requirement", "Expected", "Actual", "VerificationDomain", "Status", "Evidence", "ExitCode", "Source", "TestMethod", "Implementation", "Severity", "Blocker", "NextAction"])
    for line in table.strip().splitlines():
        key, domain, requirement, expected, actual, vd, status, logs, exit_code, source = line.split("|")
        path_links = "; ".join(log if log.startswith("../") else "evidence/" + log for log in logs.split("; ")).replace("../00", "00")
        output.writerow([key, domain, requirement, expected, actual, vd, status, path_links, exit_code, source, commands[key], "", "", "YES" if status in {"BLOCKED", "FAIL"} else "NO", "Lihat register dan putusan rilis" if status in {"BLOCKED", "FAIL", "NOT_RUN"} else "Simpan bukti regresi"])
