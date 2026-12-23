#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-only
# s16recomp for AmigaOS 4 (PowerPC, clib4), cross-compiled in a docker image, as cps2recomp's tools/amigaos4/build.sh.
#
#   OS4_IMAGE=IMAGE tools/amigaos4/build.sh [GAME]      (from the repository's top folder, with docker)
#   OS4_IMAGE=IMAGE tools/amigaos4/build.sh launcher    the launcher of every game in games/: build/amigaos4/s16recomp-launcher,
#                                               and s16recomp-run, which it starts the games with
#
# With GAME (a set whose translated code `make GAME=<set> port` has made in work/<set>/gen), the program has that
# game's translated code and is written to build/amigaos4/<set>/s16recomp; without, it has the interpreter alone.
#
# IMAGE is any image with ppc-amigaos-gcc 15 on its PATH and the AmigaOS 4 SDK in /opt/ppc-amigaos/ppc-amigaos/SDK,
# with clib4, and SDL3 built for clib4 in the SDK's local/clib4 folder. The program is stripped beside itself as
# s16recomp.stripped (the one to copy to the Amiga, with games/ and the player's rom/ folder beside it).
set -e
IMAGE=${OS4_IMAGE:?set OS4_IMAGE to the docker image with the AmigaOS 4 cross-compiler (see the top of this file)}
GAME=${1:-}
SRC=$(pwd -W 2>/dev/null || pwd)
if [ "$GAME" = launcher ]; then
    B=build/amigaos4/launcher
    MSYS_NO_PATHCONV=1 docker run --rm -v "$SRC:/src" -w /src "$IMAGE" sh -c "
      set -e
      ln -sfn /opt/ppc-amigaos/ppc-amigaos/SDK /SDK
      cmake -S launcher -B $B -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_RUNTIME_OUTPUT_DIRECTORY=/src/build/amigaos4 \
        -DCMAKE_TOOLCHAIN_FILE=/src/tools/amigaos4/toolchain.cmake > /dev/null
      ninja -C $B
      ppc-amigaos-strip -o build/amigaos4/s16recomp-launcher.stripped build/amigaos4/s16recomp-launcher
      chown -R $(id -u):$(id -g) $B build/amigaos4/s16recomp-launcher* build/amigaos4/s16recomp-run
    "
    ls -l build/amigaos4/s16recomp-launcher.stripped
    exit 0
fi
OUT=build/amigaos4${GAME:+/$GAME}
if [ -n "$GAME" ] && [ ! -f "work/$GAME/gen/native_table.cpp" ]; then
    echo "work/$GAME/gen has no translated code: make GAME=$GAME port first" >&2
    exit 1
fi
FLAGS="-mcrt=clib4 -athread=native"
MSYS_NO_PATHCONV=1 docker run --rm -v "$SRC:/src" -w /src "$IMAGE" sh -c "
  set -e
  ln -sfn /opt/ppc-amigaos/ppc-amigaos/SDK /SDK
  make window GAME=$GAME BUILD=build/amigaos4 CXX=ppc-amigaos-g++ CC=ppc-amigaos-gcc \
    CXXFLAGS='-std=c++20 -O2 -Wall -Wextra -Wno-unused-parameter $FLAGS' CFLAGS='-O2 $FLAGS' \
    ZLIB_CFLAGS='-I/SDK/local/clib4/include' ZLIB_LIBS='-L/SDK/local/clib4/lib -lz' \
    SDL_CFLAGS='-I/SDK/local/clib4/include' SDL_LIBS='-L/SDK/local/clib4/lib -lSDL3 -lm' WINDOW_LDFLAGS='$FLAGS'
  ppc-amigaos-strip -o $OUT/s16recomp.stripped $OUT/s16recomp
  chown -R $(id -u):$(id -g) $OUT
"
ls -l $OUT/s16recomp.stripped
