#!/usr/bin/env bash
set -euo pipefail

project_dir="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.." && pwd)"
sanitizer_build_dir="$(mktemp -d "${TMPDIR:-/tmp}/orange-native-sanitizers.XXXXXX")"
trap 'rm -rf -- "$sanitizer_build_dir"' EXIT

export PLATFORMIO_BUILD_DIR="$sanitizer_build_dir"
export PLATFORMIO_BUILD_FLAGS="${PLATFORMIO_BUILD_FLAGS:-} -O1 -g -Wall -Wextra -Werror -Wshadow -fsanitize=address,undefined -fno-omit-frame-pointer -no-pie"
export ASAN_OPTIONS="detect_leaks=1:halt_on_error=1"
export UBSAN_OPTIONS="halt_on_error=1:print_stacktrace=1"

pio test --project-dir "$project_dir" -e native "$@"
