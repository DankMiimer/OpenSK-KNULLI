#!/bin/bash
# Builds osk-etc2 (see osk_etc2.cpp) on the PC, from an OpenSK-Vita checkout and an etcpak checkout (github.com/wolfpld/etcpak).
set -euo pipefail
if [[ $# != 3 ]]; then
    echo "Usage: bash build_etc2.sh UPSTREAM ETCPAK OUT" >&2
    exit 2
fi
here=$(cd "$(dirname "$0")" && pwd)
osk=$(realpath "$1") etc=$(realpath "$2")
mkdir -p "$3" && cd "$3"
for f in ProcessRGB Tables Decode Dither; do g++ -std=c++20 -O3 -march=native -c "$etc/$f.cpp" -o $f.o; done
gcc -O3 -c "$etc/bcdec.c" -o bcdec.o
g++ -std=c++20 -O3 -march=native -I"$etc" -I"$osk/shared/include" -I"$osk/tools/oskc" "$here/osk_etc2.cpp" *.o -o osk-etc2 -lpthread
