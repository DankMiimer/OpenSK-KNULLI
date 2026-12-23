#!/bin/bash
set -euo pipefail
if [[ $# != 3 ]]; then
    echo "Usage: bash build.sh UPSTREAM SYSROOT OUT" >&2
    exit 2
fi
src=$(realpath "$1")
sys=$(realpath "$2")
out=$(realpath -m "$3")
here=$(cd "$(dirname "$0")" && pwd)
for f in lib/libz.so include/{zlib.h,zconf.h}; do
    test -f "$sys/$f" || { echo "Missing $sys/$f" >&2; exit 1; }
done
flags="-mcpu=cortex-a53 -ffunction-sections -fdata-sections"
cmake -S "$src" -B "$out" -G Ninja -DCMAKE_BUILD_TYPE=Release \
    -DCMAKE_SYSTEM_NAME=Linux -DCMAKE_SYSTEM_PROCESSOR=aarch64 -DOSK_TARGET_VITA=OFF \
    -DCMAKE_C_COMPILER=aarch64-linux-gnu-gcc -DCMAKE_CXX_COMPILER=aarch64-linux-gnu-g++ \
    -DCMAKE_ASM_COMPILER=aarch64-linux-gnu-gcc -DCMAKE_SKIP_RPATH=ON \
    -DCMAKE_C_FLAGS="$flags" -DCMAKE_CXX_FLAGS="$flags" \
    -DZLIB_INCLUDE_DIR="$sys/include" -DZLIB_LIBRARY="$sys/lib/libz.so" \
    -DCMAKE_PROJECT_OpenSKVita_INCLUDE="$here/bridge.cmake"
cmake --build "$out" -j "${JOBS:-4}" --target test_app_world test_app_quality osk-sim make-scene
