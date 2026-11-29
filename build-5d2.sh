#!/bin/bash
# Build helper for macOS: compila ML para 5D2.212 usando el toolchain de Arm
# y herramientas locales (venv con docutils). Uso: ./build-5d2.sh [args de make]
set -e
HERE="$(cd "$(dirname "$0")" && pwd)"
ROOT="$(dirname "$HERE")"
TC="${ARM_BINPATH:-$ROOT/toolchain/arm-gnu-toolchain-13.3.rel1-darwin-arm64-arm-none-eabi/bin}"
export PATH="$ROOT/venv/bin:$PATH"
cd "$HERE/platform/5D2.212"
make ARM_BINPATH="$TC" READELF="$TC/arm-none-eabi-readelf" \
     STAT_CMD="stat -f '%N: %z bytes'" -j8 "$@"
