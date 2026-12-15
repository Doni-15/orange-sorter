#!/usr/bin/env bash
# Reproducible build script for the Wokwi Custom TCS34725 WASM Chip.
#
# SAFETY POLICY:
# - Never overwrites the existing verified `tcs34725.chip.wasm` unless a complete
#   WASI-SDK / clang wasm32 + wasm-ld toolchain is available and produces a valid
#   output binary into a temporary file first.
# - Do NOT claim binary reproducibility until a build from source succeeds and
#   passes Wokwi runtime verification.

set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
CHIP_DIR="$(cd "${SCRIPT_DIR}/../simulation/wokwi/chips" && pwd)"
SRC_FILE="${CHIP_DIR}/tcs34725.chip.c"
OUT_FILE="${CHIP_DIR}/tcs34725.chip.wasm"
TMP_FILE="${CHIP_DIR}/tcs34725.chip.wasm.tmp"

if [[ ! -f "${SRC_FILE}" ]]; then
    echo "[ERROR] Source file not found: ${SRC_FILE}" >&2
    exit 1
fi

WASI_CLANG=""
WASI_SYSROOT=""

if [[ -n "${WASI_SDK_PATH:-}" && -x "${WASI_SDK_PATH}/bin/clang" ]]; then
    WASI_CLANG="${WASI_SDK_PATH}/bin/clang"
    WASI_SYSROOT="${WASI_SDK_PATH}/share/wasi-sysroot"
elif [[ -x "/opt/wasi-sdk/bin/clang" ]]; then
    WASI_CLANG="/opt/wasi-sdk/bin/clang"
    WASI_SYSROOT="/opt/wasi-sdk/share/wasi-sysroot"
elif command -v clang >/dev/null 2>&1 && command -v wasm-ld >/dev/null 2>&1 && [[ -d "/usr/share/wasi-sysroot" ]]; then
    WASI_CLANG="$(command -v clang)"
    WASI_SYSROOT="/usr/share/wasi-sysroot"
fi

if [[ -z "${WASI_CLANG}" ]]; then
    echo "[SKIP] WASI-SDK / wasm32 toolchain not found (need clang + wasm-ld + wasi-sysroot)." >&2
    echo "       Existing verified binary preserved untouched: ${OUT_FILE}" >&2
    echo "       Arch Linux install options:" >&2
    echo "         1) Install wasi-sdk (AUR) and export WASI_SDK_PATH=/opt/wasi-sdk" >&2
    echo "         2) Or install lld + wasi-libc + wasi-compiler-rt" >&2
    echo "         3) Or compile via Wokwi official container (wokwi/builder-clang-wasm)" >&2
    exit 2
fi

echo "[INFO] Compiling ${SRC_FILE} using ${WASI_CLANG}..."
"${WASI_CLANG}" \
    --target=wasm32-wasi \
    --sysroot="${WASI_SYSROOT}" \
    -O2 \
    -Wall -Wextra \
    -I"${CHIP_DIR}" \
    -Wl,--no-entry \
    -Wl,--export-dynamic \
    -Wl,--allow-undefined \
    -o "${TMP_FILE}" \
    "${SRC_FILE}"

mv "${TMP_FILE}" "${OUT_FILE}"
echo "[OK] Built ${OUT_FILE}"
sha256sum "${OUT_FILE}"
