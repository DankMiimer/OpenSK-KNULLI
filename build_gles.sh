#!/bin/bash
# Builds OpenSK-Vita's own renderer and program for KNULLI (see gles/). SYSROOT: include/{EGL,GLES3,KHR,SDL2}, lib/{libmali,libSDL2}.so
set -euo pipefail
if [[ $# != 3 ]]; then
    echo "Usage: bash build_gles.sh UPSTREAM SYSROOT OUT" >&2
    exit 2
fi
here=$(cd "$(dirname "$0")" && pwd)
flags="-mcpu=cortex-a53"
cmake -S "$here/gles" -B "$3" -G Ninja -DCMAKE_BUILD_TYPE=Release \
    -DCMAKE_SYSTEM_NAME=Linux -DCMAKE_SYSTEM_PROCESSOR=aarch64 -DCMAKE_C_COMPILER=aarch64-linux-gnu-gcc \
    -DCMAKE_SKIP_RPATH=ON -DCMAKE_C_FLAGS="$flags" -DCMAKE_C_FLAGS_RELEASE="" \
    -DOSK="$(realpath "$1")" -DSYS="$(realpath "$2")"
cmake --build "$3" -j "${JOBS:-8}" -- -k 0
