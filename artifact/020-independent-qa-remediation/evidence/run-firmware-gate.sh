#!/usr/bin/env bash
# Compile the selected source snapshot and attest the actual target ELF, entirely under /tmp.
set -euo pipefail
stage="${1:?supply a or final}"
case "$stage" in a|final) ;; *) exit 2 ;; esac
run_tag="${ORANGE_QA_GATE_RUN:-$stage}-gate"
[[ "$run_tag" =~ ^[[:alnum:]-]+$ ]] || exit 2
repo="$(git rev-parse --show-toplevel)"
qa="$repo/artifact/020-independent-qa-remediation/evidence"
scratch="$(bash "$qa/prepare-isolated-source.sh")"
printf '%s\n' "$scratch" > "$qa/$run_tag-path.txt"
export PLATFORMIO_CORE_DIR="$scratch/pio-core" PLATFORMIO_DISABLE_UPGRADE_CHECK=true PLATFORMIO_SETTING_ENABLE_TELEMETRY=no
cd "$scratch"
find code_hardware -path code_hardware/.pio -prune -o -type f -print0 |
    sort -z | xargs -0 sha256sum > "$qa/$run_tag-source.sha256"
log() {
    local name="$1" duration="$2" code=0
    shift 2
    {
        printf 'CWD=%s\nCOMMAND=' "$PWD"
        printf '%q ' timeout "$duration" "$@"
        printf '\n'
        timeout "$duration" "$@" || code=$?
        printf '\nEXIT=%s\n' "$code"
    } > "$qa/$run_tag-$name.log" 2>&1
    printf '%s EXIT=%s\n' "$name" "$code"
    return "$code"
}

targets=(-e esp32doit-devkit-v1 -e hardware_diagnostics -e timing_14_blynk)
if [[ "$stage" == final ]]; then
    targets+=(-e timing_10a)
    for name in smoke_01_esp32 smoke_02_i2c_scan smoke_03_tcs34725 smoke_04_hcsr04 smoke_05_oled smoke_06_servo_s1 smoke_07_servo_s2 smoke_08_integrated; do
        targets+=(-e "$name")
    done
    for environment in "${@:2}"; do targets+=(-e "$environment"); done
fi

log native 550s env PLATFORMIO_BUILD_DIR="$scratch/native-build" pio test -d code_hardware -e native &
native_pid=$!
log tooling 90s python3 -B -m unittest discover -s code_hardware/scripts -p 'test_*.py' -v &
tooling_pid=$!
log tooling-optimized 90s python3 -O -B -m unittest discover -s code_hardware/scripts -p 'test_*.py' -v &
optimized_pid=$!

code=0
if log target 1350s pio run -d code_hardware -j 4 "${targets[@]}"; then
    log xtensa 240s env GIT_DIR="$repo/.git" GIT_WORK_TREE="$repo" python3 -u -B         code_hardware/scripts/check_xtensa_integrity.py --repo-root "$scratch" --skip-archives || code=1
else
    code=1
fi
wait "$native_pid" || code=1
wait "$tooling_pid" || code=1
wait "$optimized_pid" || code=1
exit "$code"
