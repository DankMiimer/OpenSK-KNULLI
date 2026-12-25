#!/bin/bash
# Builds OpenSK-Vita's own renderer and program for ARM64 handhelds (see gles/). SYSROOT: include/{EGL,GLES3,KHR,SDL2}, lib/libSDL2.so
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

# One program for every firmware: it may ask for nothing newer than the oldest one has (ArkOS: glibc 2.30)
newest=$(aarch64-linux-gnu-objdump -T "$3/opensk" | grep -o 'GLIBC_[0-9.]*' | sort -uV | tail -n 1)
echo "opensk needs glibc ${newest#GLIBC_} and $(aarch64-linux-gnu-readelf -d "$3/opensk" | sed -n 's/.*NEEDED.*\[\(.*\)\]/\1/p' | tr '\n' ' ')"
if [[ $(printf '%s\n' "$newest" GLIBC_2.27 | sort -V | tail -n 1) != GLIBC_2.27 ]]; then
    echo "That is too new: see gles/kes_glibc.h" >&2
    exit 1
fi
