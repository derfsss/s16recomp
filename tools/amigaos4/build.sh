#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-only
# s16recomp for AmigaOS 4 (PowerPC, clib4), cross-compiled in a docker image, as cps2recomp's tools/amigaos4/build.sh.
#
#   OS4_IMAGE=IMAGE tools/amigaos4/build.sh   (from the repository's top folder, with docker)
#
# IMAGE is any image with ppc-amigaos-gcc 15 on its PATH and the AmigaOS 4 SDK in /opt/ppc-amigaos/ppc-amigaos/SDK,
# with clib4, and SDL3 built for clib4 in the SDK's local/clib4 folder. The program is written to
# build/amigaos4/s16recomp, and stripped beside it as s16recomp.stripped (the one to copy to the Amiga, with games/
# and the player's rom/ folder beside it).
set -e
IMAGE=${OS4_IMAGE:?set OS4_IMAGE to the docker image with the AmigaOS 4 cross-compiler (see the top of this file)}
SRC=$(pwd -W 2>/dev/null || pwd)
FLAGS="-mcrt=clib4 -athread=native"
MSYS_NO_PATHCONV=1 docker run --rm -v "$SRC:/src" -w /src "$IMAGE" sh -c "
  set -e
  ln -sfn /opt/ppc-amigaos/ppc-amigaos/SDK /SDK
  make window BUILD=build/amigaos4 CXX=ppc-amigaos-g++ \
    CXXFLAGS='-std=c++20 -O2 -Wall -Wextra -Wno-unused-parameter $FLAGS' \
    SDL_CFLAGS='-I/SDK/local/clib4/include' SDL_LIBS='-L/SDK/local/clib4/lib -lSDL3 -lm' WINDOW_LDFLAGS='$FLAGS'
  ppc-amigaos-strip -o build/amigaos4/s16recomp.stripped build/amigaos4/s16recomp
  chown -R $(id -u):$(id -g) build/amigaos4
"
ls -l build/amigaos4/s16recomp.stripped
