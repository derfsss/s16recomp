# Plan

## The first game

*Shinobi* (set 5, System 16B, unprotected), MAME's `shinobi5`: the plain `system16b` machine, the 171-5358 ROM board
(`init_generic_5358`), no FD1094 or FD1089 cipher, no 8751. Its files are in a merged `shinobi.zip`.

Next, on the same machine with no cipher: Alien Syndrome (set 4, `aliensyn`, 171-5358 small), Aurail (set 3,
`aurail`, 171-5704), Riot City (`riotcity`, 171-5704), Time Scanner (`timescan`, its own init). Then the sets with
an 8751 (Golden Axe, Altered Beast, Wonder Boy III) and those MAME has decrypted (`*d` clones).

## The parts

Taken from cps2recomp (their headers kept):

- `cpu/m68k.*`: the 68000 interpreter, behind its `M68KBus`, without CPS-2's video hooks.
- `cpu/z80.*`: the Z80 interpreter.
- `tools/recomp.py`, `tools/recompz80.py`, `runtime/`: the translator and what translated code runs on. Its
  fast paths assume work RAM at FF0000 and ROM from 0, and the block check's read overlay names CPS addresses:
  both become the board's to say before translated code runs here.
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
3. **Translation**: explore, then the block check against the interpreter.
4. **A window and controls**, then the launcher, then the AmigaOS build.

## Where it stands

- **The interpreter runs Shinobi's attract mode as MAME does.** `build/headless` against MAME's captures
  (`tools/compare.py`): at frames 60, 300, 600 and 1200 the tile, text, sprite and palette RAM and the pictures are
  the same; work RAM differs in one word at FF3EAC, near the top of the stack (most likely an interrupt landing a few
  instructions apart: the CPU timing is cps2recomp's, not yet fitted to this board).
- `board/video` also draws MAME's own captures to the pixel (`build/render`). Not yet seen: a flipped screen, column
  scroll, the alternate layer, shadow sprites, sprite zoom.
- The Z80 runs its program, but there is no sound: no YM2151 or uPD7759 yet, and no NMI in the Z80 core (the
  uPD7759's DRQ needs one).
- **Play, too.** With the same inputs (a coin, a start, 3,500 frames of made-up play: `tools/inputs.py`, read by
  both `build/headless --inputs` and `tools/mame_dump.lua`), frames 1000, 1500, 2000 and 4000 of play are the same
  as MAME's: pictures and video RAM. Frames 600 and 3000 fall in a screen wipe that the game draws over several
  frames, and differ by about a tenth of a frame's progress (23 of the 200 or so words it writes a frame): the CPU
  timing again. The game is back in step after it.
- Next: sound (the YM2151 from cps2recomp's ymfm, the uPD7759 after MAME, the Z80's NMI), then a window and
  controls.

## Rules

- Never commit game data or anything made from it (`rom/`, `work/`, `ref/`, translated code, captures).
- Endian-clean from the first file: no reading the game's words through host pointers of another width.
