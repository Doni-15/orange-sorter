#!/usr/bin/env bash
set -u
artifact=artifact/019-independent-final-qa/evidence
scratch=$(mktemp -d /tmp/os-independent-safety-XXXXXX) || exit 2
printf 'SCRATCH=%s\n' "$scratch"
compile_flags=(-std=c++17 -Wall -Wextra -Werror -Wshadow -fsanitize=address,undefined
               -fno-omit-frame-pointer -fno-pie -no-pie -DORANGE_SORTER_NATIVE_FSM_TEST
               -Icode_hardware/include -Icode_hardware/test/native/support)
sources=(code_hardware/src/{application,calibration,classification,hardware}/*.cpp
         code_hardware/src/cloud/{CloudClient,NetworkTimeService,NetworkWorkerBridge,OfflineRecordQueue}.cpp
         code_hardware/src/diagnostics/HardwareDiagnostics.cpp)
printf 'COMPILER '
g++ --version | head -n 1
status=0
for test in safety-diagnostics safety-motion safety-sensors-oled; do
    # LeakSanitizer emits a fatal ptrace error in this runtime. ASan and UBSan remain enabled.
    timeout 45 g++ "${compile_flags[@]}" "$artifact/$test.cpp" "${sources[@]}" -o "$scratch/$test"
    compile_exit=$?
    printf '%s COMPILE_EXIT=%s\n' "$test" "$compile_exit"
    if (( compile_exit != 0 )); then
        status=2
        continue
    fi
    ASAN_OPTIONS=detect_leaks=0 UBSAN_OPTIONS=halt_on_error=1 timeout 10 "$scratch/$test" > "$artifact/$test.log" 2>&1
    test_exit=$?
    printf 'EXECUTION_EXIT=%s\n' "$test_exit" >> "$artifact/$test.log"
    printf '%s EXECUTION_EXIT=%s\n' "$test" "$test_exit"
    if (( test_exit != 0 && status != 2 )); then
        status=1
    fi
done
python3 -B "$artifact/safety-csv-oracle.py" "$artifact/safety-diagnostics.log" > "$artifact/safety-csv-oracle.log" 2>&1
csv_exit=$?
printf 'EXECUTION_EXIT=%s\n' "$csv_exit" >> "$artifact/safety-csv-oracle.log"
printf 'safety-csv-oracle EXECUTION_EXIT=%s\n' "$csv_exit"
if (( csv_exit != 0 && status != 2 )); then
    status=1
fi
exit "$status"
