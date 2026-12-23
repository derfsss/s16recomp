# Plan

## The games

| Set | Game | ROM board | Attract mode against MAME (frames 600, 1200, 2400, 3600) |
| --- | --- | --- | --- |
| `shinobi5` | Shinobi (set 5, unprotected) | 171-5358 | pictures and video RAM the same to 2400; at 3600 one frame behind |
| `aliensyn` | Alien Syndrome (set 4, unprotected) | 171-5358, small | pictures and video RAM the same |
| `altbeast5d` | Altered Beast (set 5) | 171-5521 | everything the same |
| `dduxd` | Dynamite Dux (set 3, World) | 171-5521 | everything the same |
| `goldnaxe3d` | Golden Axe (set 3, World) | 171-5704 | pictures and video RAM the same |
| `wb33d` | Wonder Boy III: Monster Lair (set 3) | 171-5704 | pictures and video RAM the same (no speech samples) |
| `aurail` | Aurail (set 3, US, unprotected) | 171-5704 | everything the same |
| `tetris2d` | Tetris (set 2, Japan) | 171-5704 | everything the same |
| `cottond` | Cotton (set 4, World) | 171-5704 | pictures the same; one tile RAM word written at start-up differs (09CC, MAME 09CB) |
| `eswatj1d` | E-SWAT: Cyber Police (set 1, Japan) | 171-5704 | everything the same |
| `bayrouted` | Bay Route (set 3, World) | 171-5704 | pictures and video RAM the same |
| `mvpjd` | MVP (set 1, Japan) | 171-5704 | pictures and video RAM the same |
| `fpoint1d` | Flash Point (set 1, Japan) | 171-5704 | everything the same |
| `ryukyud` | RyuKyu (Japan) | 171-5704 | pictures and video RAM the same; a table of random numbers in work RAM differs (its seed) |
| `riotcity` | Riot City (Japan) | 171-5704 | the same to 1200; two or three frames behind around 2400 |
| `wrestwar1d` | Wrestle War (set 1, Japan) | 171-5704 | RAM close (MAME's pictures are turned, so only RAM is compared) |
| `sonicbomd` | Sonic Boom | 171-5358 | RAM the same (pictures turned) |
| `passshtd` | Passing Shot (World, 2 Players) | 171-5358 | video RAM the same; a few stack words differ (pictures turned) |
| `fantzone` | Fantasy Zone (Rev A, unprotected) | System 16A | everything the same to 2400 |
| `afightera` | Action Fighter (unprotected) | System 16A | everything the same to 600; then one frame behind at 1200, two at 3600 |
| `alexkidd` | Alex Kidd: The Lost Stars (set 2, unprotected) | System 16A, uPD7751 | everything the same to 2400; at 3600 four stack words differ |
| `quartet2a` | Quartet 2 (unprotected) | System 16A, uPD7751 | pictures and video RAM the same; one stack word differs at 1200 |
| `shdancer` | Shadow Dancer (World) | System 18, Shadow Dancer's | everything the same |
| `bloxeedd` | Bloxeed (Japan) | System 18, 171-5874 | everything the same |
| `astorm3d` | Alien Storm (World, 3 Players) | System 18, 171-5874 | pictures and video RAM the same; a few stack words differ |
| `cltchitrd` | Clutch Hitter (US) | System 18, 171-5987 | everything the same but a few stack words at 2400 |
| `ddcrewd` | D. D. Crew (World, 3 Players) | System 18, 171-5987 | everything the same |
| `desertbrd` | Desert Breaker (World) | System 18, 171-5987 | pictures and video RAM the same; a few stack words differ |
| `hamaway` | Hammer Away (Japan, prototype) | System 18, 837-7525 | pictures and video RAM the same; a few stack words differ |

The `*d` sets hold the program as the board's FD1094 deciphers it, so the plain board runs them; MAME files them
under "bootleg". Riot City's set has one program ROM marked as a bad dump in MAME; it runs as MAME runs it.

Differences that remain: Shinobi, Riot City and Action Fighter fall a frame or more behind MAME (the first two later
catch up), and a few stack words differ. Both point at the 68000's cycle counts against MAME's.

System 16A boards have no mapper: their memory is fixed. An 8255 links the 68000 to the Z80 (the sound latch and its
NMI) and to the video (row and column scroll). Some have a uPD7751, an 8048 that plays samples through a DAC; MAME
leaves it off Fantasy Zone's and Action Fighter's boards, and so does s16recomp. Its sound against MAME's over 60
seconds of attract mode: the RMS envelopes correlate 0.998 (Quartet 2) and 0.994 (Alex Kidd). MAME keeps a 16A
board's work RAM as NVRAM: compare with runs of MAME started without its `nv` folder.

System 18 keeps the mapper and 16B's tiles and sprites, with eight tile banks of 0x400 tiles set by a 315-5296 I/O
chip (which also has the players, the DIP switches and the display's switch). Its Z80 runs at 8 MHz with two YM3438s
(ymfm's) and an RF5C68 sampler; the sound latch is its NMI. A Mega Drive VDP (315-5313) sits on the bus, and most
of the games put its picture among the tiles: it draws a line as the line begins, and the board's video control latch
says which layer it goes over. MAME draws System 18's screen a line at a time (the VDP's timer), which shows in the
sprite chip's scratch words; s16recomp leaves them as that does. The 171-5987 and 837-7525 boards bank the tiles (and
the 171-5987 the sprites) through writes to their ROM. The sound against MAME's over 60 seconds of attract mode: the
envelopes correlate 1.000 for all but Hammer Away (0.986, where both clip). The work RAM is NVRAM here too.

Ten other sets play through these games' programs: Shadow Dancer (US) and (Japan), Desert Breaker (Japan), two more of
Alien Storm and five more of D. D. Crew (the bootleg sets of their other FD1094 keys). Each matches MAME's at the same
four frames, interpreted and translated, and their translated code is block-checked in play and in attract mode. The
translator finds 72% to 98% of the translated instructions moved in them (Desert Breaker's Japanese set has them in
place), and they run at most 18% slower than the game's own set on the PC, which is as fast as without them. D. D.
Crew's 4-player boards add an 8255 at 3020-3026 for players 3 and 4 (game.cfg's `extra_8255.<set>`): s16recomp has it,
with nobody at those controls.

MAME's machine starts where its screen's vertical blank starts (System 16's too), so the 68000 runs 262 lines to its
first vertical blank interrupt: s16recomp's System 18 does the same (its System 16 not yet). Without it the 68000 is 38 lines ahead of the Z80
all along, and Desert Breaker's first voice is lost (its command comes as the Z80 empties its queue). MAME's
`compressor` setting (on in many `mame.ini` files) changes the loud parts of its sound: compare with `-nocompressor`.

Unclaimed reads (the mapper's unused registers, unknown I/O) give the word on the data bus, the next instruction's,
as MAME's open bus does: Cotton tests such a bit.

Later: the 171-5797 board (its multiplier and comparator: Golden Axe set 1, Dunk Dream), Time Scanner and SDI and
Bullet and Major League and Action Fighter's analog set (their own controls: flippers, trackballs, two sticks a
player, a bat, an analog wheel), the FD1089 sets and the 8751 ones. System 18: Laser Ghost and Where's Wally (their own controls:
a light gun, trackballs), Moonwalker (its 8751), the VDP's DMA (none of the games here use it).

`tools/mamerom.py` writes a set's `roms.txt` from its `ROM_START` block in MAME's driver; `tools/mame_dump.lua`
writes the DIP switches MAME runs with (game.cfg's `dsw1`, `dsw2`).

## The parts

Taken from cps2recomp (their headers kept):

- `cpu/m68k.*`: the 68000 interpreter, behind its `M68KBus`, without CPS-2's video hooks.
- `cpu/z80.*`: the Z80 interpreter.
- `tools/recomp.py` (with `m68k.py`, `guess.py`, `merge_entries.sh`) and `runtime/`: the 68000 translator and
  what translated code runs on. Here translated code reads and writes through the board's page table (the 64 KB
  pages that are all ROM or all RAM of one mapper region, rebuilt when the mapper changes) in place of
  cps2recomp's fixed work RAM and ROM; it has no hooks or rewrites yet. The Z80 is not translated.
- `third_party/ymfm*`: the YM2151.

New, after MAME's drivers (BSD-3-Clause, notices kept):

- `board/mapper.*`: the 315-5195 memory mapper. The game sets where each of its eight regions goes (ROM, work
  RAM, tile, text, sprite and palette RAM, I/O); the sound latch and the Z80's interrupt.
- `board/io.*`: the inputs, DIP switches and the 315-5358 ROM board's other parts.
- `board/video.*`: the text layer, the two paged tile layers with row and column scroll, the sprites (`sega16sp`),
  the palette with shadow and highlight, and how they mix.
- `board/sound.*`: the Z80, the YM2151 and the uPD7759.
- `port/`: a small main of its own, headless first (frames to PNG, RAM to files), a window after.

## Milestones

1. **The interpreter boots Shinobi.** Checked against MAME in two steps, in attract mode from a fresh NVRAM: first
   the tile, sprite and palette RAM at set frames (the CPU, the mapper and the interrupts), then the pictures (the
   renderer). A picture that differs alone cannot say which side is wrong.
2. **Sound**, checked against MAME's WAV output.
3. **Translation**: explore, then the block check against the interpreter. All twenty-nine games done.
4. **A window and controls**, then the launcher, then the AmigaOS build.

## Where it stands

- **The interpreter runs Shinobi's attract mode as MAME does.** `build/headless` against MAME's captures
  (`tools/compare.py`): at frames 60, 300, 600 and 1200 the tile, text, sprite and palette RAM and the pictures are
  the same; work RAM differs in one word at FF3EAC, near the top of the stack (most likely an interrupt landing a few
  instructions apart: the CPU timing is cps2recomp's, not yet fitted to this board).
- `board/video` also draws MAME's own captures to the pixel (`build/render`). Not yet seen: a flipped screen, column
  scroll, the alternate layer, shadow sprites, sprite zoom.
- **Sound.** The YM2151 (ymfm) and the uPD7759 (ported from MAME, in slave mode: its DRQ is the Z80's NMI, so the
  sound chips are run after every Z80 instruction). `build/headless --wav` writes it. Over Shinobi's first 2,000
  frames its loudness follows MAME's second by second; MAME's own output goes through a netlist model of the board's
  amplifier, so the two can't match sample for sample. The game state is unchanged by it.
- The renderer draws every frame (the sprite chip writes back to its RAM), at about 3 ms a frame on a PC.
- **A window.** `make window` builds `build/s16recomp` (SDL3, linked statically; on Windows from MSYS2's UCRT64
  shell, a program that needs only Windows' own DLLs): the picture scaled to the window, keyboard or gamepad, sound,
  paced to the board's 60.05 Hz. It runs Shinobi's attract mode; play by hand is still to be tried.
- **AmigaOS 4.** `OS4_IMAGE=... tools/amigaos4/build.sh [GAME]` cross-builds the same program (clib4, SDL3
  linked statically). Shinobi, translated, runs on an X5000 (AmigaOS 4.1 FE) at full speed: 7.1 ms a frame on
  average over 4,346 frames, where the board's frame is 16.65 ms. The program asks for a 1 MB stack (its `$STACK`
  cookie): with AmigaOS's default it overflowed at start.
- **Translation (Shinobi).** game.cfg's `program_map` (the mapper's settings once the game has made them) says
  where the program is; `build/headless --dump-program` writes the ROM as the 68000 sees it there, and
  `tools/recomp.py` translates it. Translated code runs only while the mapper still shows the program so (else the
  interpreter). `make GAME=shinobi5 explore` plays it with made-up input (coins and starts, random controls; it
  plays the first stage) and adds the places reached to `games/shinobi5/entries.txt`: two rounds found 360, after
  which 39 instructions in 8,000 frames are left to the interpreter. `make GAME=shinobi5 check-blocks`: 50.2 million
  translated blocks over 8,000 frames of made-up play, all the same as the interpreter. Run translated, attract
  mode matches MAME as the interpreter does. 8,000 frames take 8.4 s of a PC's time (11.1 s interpreted): the
  picture and the sound are most of it now.
- An instruction that reads the open bus (Cotton's) needs the PC, which translated code does not keep: game.cfg's
  `interpret` leaves such instructions to the interpreter (`build/headless --log-open-bus` finds them).
- **Translation (all twenty-nine).** Each game explored with made-up play until a round found nothing new (and with
  its attract mode, System 18's), then
  checked block by block against the interpreter over 8,000 frames of play:

  | Set | Entries | Left to the interpreter (8,000 frames) | Blocks checked, all the same |
  | --- | ---: | ---: | ---: |
  | aliensyn | 491 | 37 | 31.2 million |
  | altbeast5d | 784 | 30 | 49.2 million |
  | aurail | 591 | 77 | 47.1 million |
  | bayrouted | 235 | 50 | 41.2 million |
  | cottond | 909 | 80 | 25.1 million |
  | dduxd | 541 | 29 | 49.0 million |
  | eswatj1d | 455 | 20 | 56.5 million |
  | fpoint1d | 338 | 30 | 4.1 million |
  | goldnaxe3d | 534 | 10,343 | 55.7 million |
  | mvpjd | 473 | 35 | 6.9 million |
  | riotcity | 349 | 73 | 56.1 million |
  | ryukyud | 22 | 61 | 18.9 million |
  | shinobi5 | 360 | 39 | 50.2 million |
  | tetris2d | 80 | 29 | 1.7 million |
  | wb33d | 689 | 45 | 31.8 million |
  | wrestwar1d | 552 | 38 | 8.1 million |
  | sonicbomd | 296 | 15 | 51.0 million |
  | passshtd | 399 | 26 | 40.1 million |
  | fantzone | 311 | 0 | 51.6 million |
  | afightera | 197 | 0 | 33.1 million |
  | alexkidd | 231 | 0 | 55.1 million |
  | quartet2a | 389 | 0 | 51.3 million |
  | shdancer | 1216 | 0 | 54.2 million |
  | bloxeedd | 447 | 0 | 7.2 million |
  | astorm3d | 1546 | 0 | 50.2 million |
  | cltchitrd | 973 | 0 | 9.7 million |
  | ddcrewd | 841 | 0 | 37.6 million |
  | desertbrd | 797 | 0 | 34.4 million |
  | hamaway | 702 | 0 | 54.9 million |

  Golden Axe moves one of its program's regions now and then, and runs in the interpreter while it is moved: hence
  its count. Cotton has three instructions that read the open bus (its `interpret` line); no other game has any.
- **The launcher** (`launcher/`: cps2recomp's shared one, with s16recomp's list of games). It finds each game's set
  in the player's folder (MAME's merged archives, or the set's own archive or folder), checks every file by its
  CRC32, and starts the game's program with `--rom`. Each game's program has its game.cfg and roms.txt built in.
  Seen working on Windows and on the X5000 (Shinobi and Golden Axe, started from it, from MAME's merged zips).
- The games read `.zip` and `.7z` sets (recomp-common's archive reader), finding each file by its CRC32: all
  sixteen run the same from MAME's merged zips as from folders.
- Wrestle War (game.cfg's `rotate = 270`) is shown turned, in a portrait window.
- game.cfg's `coin_bits` names the SERVICE port's coin bits for players 1 and 2 where a game moves them (Alien Storm's
  3-player boards take coin 1 at 0x80). A setting can be given for one of the other sets alone, as `<key>.<set>`:
  Alien Storm's 2-player Japanese set has `coin_bits.astormjd = 01 02`.
- **The first sixteen on AmigaOS 4.** Each game's program, built with its translated code, run on an X5000 from MAME's
  merged zip for about 18 seconds of attract mode and closed through its window. Every one ran translated, drew its
  attract mode and ended cleanly. Average time a frame, where the board's frame is 16.65 ms: Alien Syndrome 6.4,
  Altered Beast 6.1, Aurail 6.1, Bay Route 6.4, Cotton 8.7, Dynamite Dux 7.3, E-SWAT 6.0, Flash Point 5.7, Golden
  Axe 7.1, MVP 6.7, Riot City 6.8, Ryukyu 6.1, Shinobi 6.7, Tetris 6.4, Wonder Boy III 6.7, Wrestle War 6.0 ms.
- **The launcher on AmigaOS 4, all eighteen.** It found every set in rom/ beside it and ticked all eighteen, with
  its files kept in user/ beside it. Passing Shot started from its page full screen and muted, upright; a coin,
  start, a direction and a button pressed on the machine's keyboard took it into a match. Wrestle War, run alone,
  took a coin and start into a match too (6.91 ms a frame). Everything closed cleanly.
- **All twenty-nine on AmigaOS 4** (2026-12-23). The launcher found every set in roms/ beside it. Each game was started
  from it on an X5000, ran for about 9 seconds, drew its attract mode and closed cleanly. Average time a frame of
  those not timed before, where the board's frame is 16.65 ms: Action Fighter 6.7, Alex Kidd 6.8, Fantasy Zone 6.1,
  Quartet 2 6.6, Sonic Boom 6.5, Alien Storm 11.1, Bloxeed 8.6, Clutch Hitter 10.9, D. D. Crew 12.0, Desert Breaker
  11.6, Hammer Away 11.2, Shadow Dancer 9.6 ms.
- With two games running at once on AmigaOS 4, one hung in 1 of 2 runs when the other was closed: its audio thread
  waited in SDL's AHI driver for a request that did not come back. The cause is not known.
- **Controls.** Two players (keyboard and a gamepad each) and a fourth button (Passing Shot's). Coins, starts and
  both players tried with key presses on Windows (Shinobi, Altered Beast). The fourth button is wired but not yet
  tried in a game.
- Next: the timing
  slips (the 68000's cycle counts); sound against MAME.

## Rules

- Never commit game data or anything made from it (`rom/`, `work/`, `ref/`, translated code, captures).
- Endian-clean from the first file: no reading the game's words through host pointers of another width.
