#!/usr/bin/env bash
set -eu
base=code_hardware
scratch=$(mktemp -d /tmp/orange-s02-s04-XXXXXX)
unity="${UNITY_SRC:-$base/.pio/libdeps/native/Unity/src}"
sanitizers=()
if [[ "${SANITIZE:-0}" == 1 ]]; then
    sanitizers=(-fsanitize=address,undefined -fno-omit-frame-pointer -fno-pie -no-pie)
fi
shared_flags=(-DUNITY_INCLUDE_DOUBLE)
gcc -std=c99 "${shared_flags[@]}" -I"$unity" -c "$unity/unity.c" -o "$scratch/unity.o"
common=(-std=c++17 -Wall -Wextra -Werror -Wshadow "${shared_flags[@]}" "${sanitizers[@]}"
        -DORANGE_SORTER_NATIVE_FSM_TEST=1 -DORANGE_SORTER_NATIVE_CLASSIFICATION_TEST=1
        -I"$base/include" -I"$base/test/native/support" -I"$unity")
sources=("$base"/src/{calibration,classification,hardware}/*.cpp
         "$base"/src/application/{ClassificationAdmission,MeasurementAcquisition,UltrasonicSampler}.cpp
         "${FSM_SOURCE:-$base/src/application/OrangeSorter.cpp}"
         "${COOP_SOURCE:-$base/src/application/CooperativeAcquisition.cpp}"
         "${PRESENCE_SOURCE:-$base/src/application/FruitPresenceTracker.cpp}")
case "${1:-}" in
    fsm) entry="$base/test/native/test_sorting_fsm/test_main.cpp" ;;
    acquisition) entry="$base/test/native/test_cooperative_acquisition/test_main.cpp" ;;
    wiring) entry="artifact/020-independent-qa-remediation/evidence/s02-s04-wiring.cpp"
            common+=(-I"$base/test/native/test_cooperative_acquisition")
            if [[ "${LEGACY_ADAPTER:-0}" == 1 ]]; then common+=(-DORANGE_QA_LEGACY_ADAPTER=1); fi ;;
    *) printf 'usage: %s fsm|acquisition|wiring\n' "$0" >&2; exit 2 ;;
esac
timeout 65 g++ "${common[@]}" "$entry" "${sources[@]}" "$scratch/unity.o" -o "$scratch/test"
ASAN_OPTIONS=detect_leaks=0 UBSAN_OPTIONS=halt_on_error=1 timeout 20 "$scratch/test"
