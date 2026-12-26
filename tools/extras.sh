#!/bin/bash
# What this port wants besides upstream's converted data, from the same copy of the game. After upstream's converter, before osk-etc2.
#   hud.osk, racemenu.osk    again, with the pictures of an Xbox controller's buttons, too
#   worn.osk, worn_tex.osk   clothes and armor the converter leaves out: a head with such a helmet was not there at all
#   pvs.osk                  what can be seen from where in the walled cities (upstream's own, which takes 1-2 hours there: here on the
#                            processor's cores, 40-90 minutes). NO_PVS=1 leaves it out; the port runs without it, slower in cities.
# UPSTREAM: the OpenSK-Vita checkout; HOST: the folder where its tools were built (it has tools/oskc/osk-hud)
set -euo pipefail
if [[ $# != 4 ]]; then
    echo "Usage: bash extras.sh UPSTREAM HOST SKYRIM_DATA CONVERTED_DATA" >&2
    exit 2
fi
here=$(cd "$(dirname "$0")" && pwd)
osk=$(realpath "$1") host=$(realpath "$2") game=$(realpath "$3") data=$(realpath "$4") t=$(realpath "$2")/tools/oskc
[[ -f "$game/Skyrim.esm" && -f "$data/opensk_manifest.txt" ]] || { echo "No Skyrim.esm in $game or no opensk_manifest.txt in $data" >&2; exit 1; }
w=$(mktemp -d) n=$(nproc)
trap 'rm -rf "$w"' EXIT
put() { # into the data, with its size in the list the engine checks
    local size
    size=$(stat -c %s "$w/$1")
    mv "$w/$1" "$data/$1.tmp" && mv "$data/$1.tmp" "$data/$1"
    sed -i "s/^file $1 [0-9]*/file $1 $size/" "$data/opensk_manifest.txt"
    echo "$1: $size bytes"
}

python3 - "$osk/tools/oskc/main_hud.cpp" "$w/main_hud.cpp" <<'E'
import sys
t = open(sys.argv[1], encoding="utf-8").read()
for a, b in ((' if (n.rfind("PS3_", 0) != 0) continue;', ' if (n.rfind("PS3_", 0) != 0 && n.rfind("360_", 0) != 0) continue;'),
             ('"PS3_LB", "PS3_RB"}) rm_button', '"PS3_LB", "PS3_RB", "360_X", "360_B", "360_A", "360_LT", "360_RT"}) rm_button')):
    assert t.count(a) == 1, "another version of OpenSK-Vita?"
    t = t.replace(a, b)
open(sys.argv[2], "w", encoding="utf-8").write(t)
E
g++ -O2 -std=gnu++17 -DOSK_HOST=1 -D_GNU_SOURCE=1 -I"$host/generated" -I"$osk/tools/oskc" -I"$osk/tools" -I"$osk/shared/include" -I"$osk/engine" "$w/main_hud.cpp" \
    "$t/liboskc_lib.a" -lz "$host"/engine/libosk_{game,world,asset,platform,anim,combat,core}.a -lpthread -lm -o "$w/osk-hud"
"$w/osk-hud" bake "$game" "$w/hud.osk" > /dev/null
"$w/osk-hud" bake-racemenu "$game" "$w/racemenu.osk" > /dev/null
put hud.osk
put racemenu.osk

rm -f "$data/worn.osk" "$data/worn_tex.osk"
python3 "$here/worn.py" "$game" "$data" > "$w/want.txt"
"$t/osk-bsa" list "$game/Skyrim - Meshes.bsa" | awk '{$1="";$2="";sub(/^ +/,"");print}' | LC_ALL=C sort > "$w/there.txt"
LC_ALL=C comm -12 <(LC_ALL=C sort "$w/want.txt") "$w/there.txt" > "$w/list.txt"
"$t/osk-skin" --outdir "$w" --data "$game" --list "$w/list.txt" --anims "$data/anims.osk" --out "$w/worn.osk" --report "$w/worn_report" --threads "$n"
"$t/osk-tex" --outdir "$w" --data "$game" --list "$w/actors_textures_referenced.txt" --cap hero=512 --out "$w/worn_tex.osk" --report "$w/tex_report" --threads "$n"
put worn.osk
put worn_tex.osk

if [[ -z "${NO_PVS:-}" && ! -s "$data/pvs.osk" ]]; then
    merge=()
    for c in 0x1A26F 0x1691D 0x16BB4 0x16D71 0x37EDF; do # Whiterun, Windhelm, Riften, Markarth, Solitude
        echo "$(date +%T) what can be seen in city $c"
        nice "$t/osk-pvs" --data "$data/" --world $c --out "$w/$c.osk" --threads "$n" --cpu > /dev/null
        merge+=(--merge "$w/$c.osk")
    done
    "$t/osk-pvs" "${merge[@]}" --out "$w/pvs.osk"
    put pvs.osk
fi