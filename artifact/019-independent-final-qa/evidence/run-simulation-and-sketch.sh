#!/usr/bin/env bash
set -eu
root="$(git rev-parse --show-toplevel)"
out="$root/artifact/019-independent-final-qa/evidence"
qa_tmp="$(cat "$out/scratch-path.txt")"
case "$qa_tmp" in /tmp/orange-final-qa.*) ;; *) exit 2 ;; esac
export PLATFORMIO_CORE_DIR="$qa_tmp/pio-core" PLATFORMIO_SETTING_ENABLE_TELEMETRY=no PLATFORMIO_DISABLE_UPGRADE_CHECK=true
cd "$qa_tmp"
log() {
  local name="$1" limit="$2" rc=0
  shift 2
  {
    printf 'CWD=%s\nPLATFORMIO_CORE_DIR=%s\nCOMMAND=' "$PWD" "$PLATFORMIO_CORE_DIR"
    printf '%q ' timeout "$limit" "$@"
    printf '\n'
    timeout "$limit" "$@" || rc=$?
    printf '\nEXIT=%s\n' "$rc"
  } > "$out/$name.log" 2>&1
  printf '%s EXIT=%s\n' "$name" "$rc"
  return "$rc"
}
(
  opengl="$qa_tmp/opengl"
  generated="$qa_tmp/opengl-build"
  mkdir -p "$opengl" "$generated/_deps/stb"
  for entry in CMakeLists.txt assets config docs include src tests; do
    cp -a "$root/simulasi_opengl/$entry" "$opengl/"
  done
  local_deps="$root/simulasi_opengl/build/_deps"
  cp "$local_deps/stb/stb_image_write.h" "$generated/_deps/stb/"
  log opengl-config 90s cmake -S "$opengl" -B "$generated" -G Ninja -DCMAKE_BUILD_TYPE=Release -DFETCHCONTENT_FULLY_DISCONNECTED=ON "-DFETCHCONTENT_SOURCE_DIR_IMGUI=$local_deps/imgui-src" "-DFETCHCONTENT_SOURCE_DIR_NLOHMANN_JSON=$local_deps/nlohmann_json-src" &&
  log opengl-build 360s cmake --build "$generated" -j 3 &&
  log opengl-ctest 30s ctest --test-dir "$generated" --output-on-failure -V
) &
(
  fixture="$qa_tmp/wokwi"
  mkdir -p "$fixture/include/config" "$fixture/scripts"
  cp -a "$root/code_hardware/simulation" "$fixture/"
  cp "$root/code_hardware/diagram.json" "$root/code_hardware/wokwi.toml" "$fixture/"
  cp "$qa_tmp/code_hardware/include/config/Pins.hpp" "$fixture/include/config/"
  cp "$qa_tmp/code_hardware/scripts/check_wokwi_assembly.py" "$fixture/scripts/"
  log wokwi-lint 30s wokwi-cli lint --offline "$fixture" || true
  log wokwi-netlist 30s python3 -B "$fixture/scripts/check_wokwi_assembly.py" || true
) &
(
  mkdir -p "$qa_tmp/arduino-project"
  log arduino-export 60s python3 -B code_hardware/scripts/export_arduino_ino.py --code-hardware-dir code_hardware --output-dir "$qa_tmp/arduino-project" || exit $?
  sketch="$qa_tmp/arduino-project/OrangeSorter"
  cp -a code_hardware/.pio/libdeps/esp32doit-devkit-v1 "$qa_tmp/arduino-project/libs"
  {
    cat <<'CONFIG'
[platformio]
src_dir = OrangeSorter

[env:ino_full_link]
platform = espressif32@8.0.0
board = esp32doit-devkit-v1
framework = arduino
build_flags = -Wall -Wextra -DORANGE_SORTER_LOG_LEVEL=3
CONFIG
    printf 'lib_extra_dirs = %s\n' "$qa_tmp/arduino-project/libs"
  } > "$qa_tmp/arduino-project/platformio.ini"
  log arduino-link 500s pio run -d "$qa_tmp/arduino-project" -j 3 || true
) &
wait
