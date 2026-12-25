#!/bin/sh
# Ports-menu entry: OpenSK-Vita's Skyrim on SceGxm over OpenGL ES. Everything is in the folder opensk/ next to this file.
D=$(dirname "$(readlink -f "$0")")/opensk
cd "$D" || exit 1
[ -f log.txt ] && mv -f log.txt log.old.txt
# the engine reads and writes "ux0:data/opensk/": a folder of that name here, which is a link to data/
mkdir -p data cache "ux0:data"
[ -e "ux0:data/opensk" ] || ln -s ../data "ux0:data/opensk"
[ -e data/shots.txt ] || : > data/shots.txt        # else the engine writes three test pictures a run
export OSK_DATA="ux0:data/opensk/" KES_SCREEN=1 KES_CACHE="$D/cache"
[ -f settings.sh ] && . ./settings.sh
./opensk > log.txt 2>&1
exit 0