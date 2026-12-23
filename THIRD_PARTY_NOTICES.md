# Third-party notices

## cps2recomp

`cpu/`, `runtime/` and the translator (`tools/recomp.py`, `tools/m68k.py`, `tools/guess.py`,
`tools/merge_entries.sh`) are taken from [cps2recomp](https://github.com/tmcleroy/cps2recomp), copyright (C) 2026
Tommy McLeroy, GPL-3.0-only (the same licence as this project; see [LICENSE](LICENSE)). `cpu/COMMIT` says which
version; each file says what was changed.

`board/sound.cpp` follows cps2recomp's `machine/cps1_sound.cpp` (the same licence).

The icon, `assets/icon/`, is cps2recomp's (`icon.py` draws it; the same licence), unchanged.

## recomp-common, and the launcher

`recomp-common/` is cps2recomp's copy of [recomp-common](https://github.com/tmcleroy/recomp-common) (the launcher, the
settings rules and the ROM archive reader; copyright (C) 2026 Tommy McLeroy, GPL-3.0), as cps2recomp's AmigaOS 4
branch has it (`recomp-common/COMMIT` says which version it started from), with later changes from that branch and
some of s16recomp's own, in the files that say "Modified for s16recomp". Its launcher descends from the launcher of
[wiiparty-recomp](https://github.com/arelkair/wiiparty-recomp) by arelkair (GPL-3.0-or-later):
`launcher/src/ui.cpp`, `ui.h` and `embedded.h` are that project's files nearly unchanged and are marked
GPL-3.0-or-later; `main.cpp`, parts of `app.cpp`, `game_process.cpp` and `embed_fonts.cmake` follow it.
s16recomp's own part of the launcher is `launcher/` and `tools/gamecfg.py`.

The ROM sets' `.7z` archives are read (`recomp-common/archive.cpp`) with the 7z decoder of Igor Pavlov's
[LZMA SDK](https://www.7-zip.org/sdk.html), kept unchanged in `recomp-common/lzma/` and compiled into every game's
program and the launcher. The LZMA SDK is in the public domain.

`recomp-common/launcher/flags.png` (compiled into the launcher) holds every ISO country's flag from
[flag-icons](https://github.com/lipis/flag-icons) 7.2.3, Copyright (c) 2013 Panayiotis Lipiridis, MIT License
(`recomp-common/launcher/flags-LICENSE.txt`); `recomp-common/launcher/src/countries.h` has their names from it.

### Downloaded when the launcher is built, or the system's

None of these is stored in this repository.

| Component | License | Used for |
| --- | --- | --- |
| [SDL 3](https://libsdl.org) | zlib. Copyright (C) 1997-2026 Sam Lantinga | Window, input and sound (games and launcher), linked in |
| [Dear ImGui](https://github.com/ocornut/imgui) 1.92.9b | MIT. Copyright (c) 2014-2026 Omar Cornut | The launcher's interface |
| [Inter](https://rsms.me/inter/) 4.1 | SIL Open Font License 1.1. Copyright (c) 2016 The Inter Project Authors | The launcher's font, compiled in |
| [stb_image](https://github.com/nothings/stb) | MIT or public domain. Sean Barrett | The launcher's pictures (JPEG) |
| [zlib](https://zlib.net) | zlib. Copyright (C) 1995-2024 Jean-loup Gailly and Mark Adler | Reading a ROM set's `.zip`; the system's |

On AmigaOS 4 the launcher also has the SDK's libcurl and OpenSSL linked in (`recomp-common/launcher/src/amiga_curl.cpp`),
to download the covers and logos a player asks for: [curl](https://curl.se), Copyright (c) 1996-2026 Daniel Stenberg
and many contributors, the curl licence; and [OpenSSL](https://www.openssl.org) 3.5, Copyright (c) 1998-2026 The
OpenSSL Project Authors, Apache License 2.0. The pictures come from the
[libretro project's thumbnails](https://github.com/libretro-thumbnails/MAME); none is included.

## ymfm

`third_party/ymfm*` is [ymfm](https://github.com/aaronsgiles/ymfm) by Aaron Giles (BSD-3-Clause, the licence
below; copyright (c) 2021, Aaron Giles), unchanged: the OPM (YM2151) sources as cps2recomp keeps them, and the OPN
(YM3438) sources with the SSG and ADPCM ones they need, from the same version (upstream's commit ecae2f5).

## MAME

These follow the logic of MAME files under the BSD-3-Clause licence below:

- `board/video.*` and `board/machine.*`: `src/mame/sega/segaic16.cpp`, `sega16sp.cpp`, `segas16b_v.cpp`,
  `segas16b.cpp`, `segas16a.cpp`, `segas18.cpp`, `segas18_v.cpp`, `315_5195.cpp`, `315_5296.cpp`
  (copyright-holders Aaron Giles); `src/emu/video/resnet.cpp` (Couriersud); `src/devices/machine/i8255.cpp`
  (Curt Coder).
- `board/vdp.*`: `src/devices/video/315_5313.cpp` (copyright-holders David Haywood).
- `board/rf5c68.*`: `src/devices/sound/rf5c68.cpp` (copyright-holders Olivier Galibert, Aaron Giles).
- `cpu/mcs48.*`: `src/devices/cpu/mcs48/mcs48.cpp` (copyright-holders Dan Boris, Mirko Buffoni, Aaron Giles,
  Couriersud).
- `board/sound.*`, System 16A's uPD7751 and its 8243: `src/mame/sega/segas16a.cpp` and
  `src/devices/machine/i8243.cpp` (copyright-holders Aaron Giles); the 8-bit DAC's range as
  `src/devices/sound/dac.cpp` has it (Aaron Giles). System 18's two YM3438s and RF5C68 as `src/mame/sega/segas18.cpp`
  has them.
- `board/upd7759.*`, a port: `src/devices/sound/upd7759.cpp` (copyright-holders Juergen Buchmueller, Mike Balfour,
  Howie Cohen, Olivier Galibert, Aaron Giles).

```text
Redistribution and use in source and binary forms, with or without modification, are permitted provided that the
following conditions are met:

1. Redistributions of source code must retain the above copyright notice, this list of conditions and the following
   disclaimer.
2. Redistributions in binary form must reproduce the above copyright notice, this list of conditions and the
   following disclaimer in the documentation and/or other materials provided with the distribution.
3. Neither the name of the copyright holder nor the names of its contributors may be used to endorse or promote
   products derived from this software without specific prior written permission.

THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS "AS IS" AND ANY EXPRESS OR IMPLIED WARRANTIES,
INCLUDING, BUT NOT LIMITED TO, THE IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE ARE
DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT HOLDER OR CONTRIBUTORS BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL,
SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR
SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY,
WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE
OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
```
