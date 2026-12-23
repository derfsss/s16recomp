#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-only
# The AmigaOS 4 drawer of the launcher and every game whose program tools/amigaos4/build.sh has built:
#
#   tools/amigaos4/assemble.sh [OUT]     (OUT: build/amigaos4/collection)
#
#   OUT/s16recomp-launcher      (build.sh launcher)
#   OUT/s16recomp-run           starts the games for the launcher (build.sh launcher)
#   OUT/games/<set>             (build.sh <set>: the game's program, its game.cfg and roms.txt built in)
#   OUT/rom/                    empty: the player's ROM sets may go here, or anywhere the launcher is shown
set -e
OUT=${1:-build/amigaos4/collection}
[ -f build/amigaos4/s16recomp-launcher.stripped ] || { echo "no launcher: tools/amigaos4/build.sh launcher first" >&2; exit 1; }
mkdir -p "$OUT/games" "$OUT/rom"
cp build/amigaos4/s16recomp-launcher.stripped "$OUT/s16recomp-launcher"
cp build/amigaos4/s16recomp-run "$OUT/s16recomp-run"
n=0
for game in $(python3 tools/gamecfg.py --list); do
    if [ -f "build/amigaos4/$game/s16recomp.stripped" ]; then
        cp "build/amigaos4/$game/s16recomp.stripped" "$OUT/games/$game"
        n=$((n + 1))
    else
        echo "$game: not built (tools/amigaos4/build.sh $game)" >&2
    fi
done
echo "$OUT: the launcher and $n games"
