# s16recomp

Native PC and AmigaOS 4 ports of Sega System 16B, System 16A and System 18 arcade games, made by static
recompilation: the game's 68000 program is translated into C++ and built into the port, with the board (memory mapper
or 8255, tile and sprite video, YM2151 and uPD7759 or uPD7751 sound on a Z80, or System 18's YM3438s and RF5C68) run
alongside it.

> **Early work.** Twenty-nine games run in the interpreter, with sound, nearly all of them the same as MAME frame for
> frame in the tests so far, among them *Shinobi*, *Altered Beast*, *Golden Axe*, *Aurail*, *E-SWAT*, *Tetris*,
> *Fantasy Zone*, *Alex Kidd: The Lost Stars*, *Shadow Dancer*, *Alien Storm* and *D. D. Crew*. All of them also run as translated code on a PC; the System 16B
> games but *Sonic Boom* have been run on AmigaOS 4 (an X5000 at full speed); a launcher finds the player's sets and
> starts them. See [docs/PLAN.md](docs/PLAN.md) for the plan and where it stands.

## Trying it

Each game is a program of its own, with its translated code built in (Linux or WSL for the first two steps; the
last from MSYS2's UCRT64 shell on Windows, and SDL3):

```sh
make GAME=shinobi5 port       # translates the program (game.cfg's program_map says where it is)
make GAME=shinobi5 explore    # made-up play: adds the places reached to games/shinobi5/entries.txt; then port again
make GAME=shinobi5 window     # build/shinobi5/s16recomp
build/shinobi5/s16recomp --rom /path/to/shinobi.zip
```

`--rom` takes the set as MAME keeps it: a `.zip` or `.7z` (a merged set's archive too, as `shinobi.zip` for
shinobi5), or a folder of its files. Without it the program looks in `rom/<set>/` beside itself. `make window`
alone builds `build/s16recomp`, which runs any set in `games/` in the interpreter.

Keys: arrows; Z, X, C and V the buttons; 5 a coin; 1 start. Player 2: R, F, D and G to move, A, S, Q and W, 6 and 2.
A gamepad for each player works too. The launcher's Controllers page changes them.

Esc or F1 (or a gamepad's Guide, or Start and Back together) opens the in-game menu: save states, the speed, the
display and the board's own settings (its DIP switches), Reset and Quit. P pauses, F12 takes a screenshot, F11 or
Alt+Enter switches full screen, F2 is the operator's test switch.

### Other regions of a game

Some games' other MAME sets are other regions of the same program (Golden Axe's Japanese set, say). game.cfg lists them
(`other_set`), and the game plays any of them: its own set is looked for first, then each other set whose files are
all there; `--rom-set <set>` asks for one. The launcher shows a Set choice when a ROM set has more than one.

The translation covers them all: `make translate` reads each other set's program as well (from `rom/<set>/`, which
needs their files too), and the instructions a set has changed are left to the interpreter while that set plays. A
set costs only those instructions; the code that loads other sets is about 20 KB, once.

A set whose program has the code somewhere else (a later revision, say: Altered Beast's Japanese set 3) is played the
same way. The translator looks for each translated routine in its program: one found whole, the same instructions a
fixed distance on, is played by the translated code with that set's addresses and numbers, which a table gives (`K(n)`
in the generated code); the rest is left to the interpreter. `tools/recomp.py` says how much of the code each set has.
For Juuouki that is 87% of the instructions, and it costs the program about 135 KB, a ninth of a program of its own.

`python3 tools/othersets.py <mame> <set> <merged set's archive>` finds the sets that qualify and prints their lines
(`--moved` adds the ones with another program).

### The launcher

`launcher/` builds a launcher for all the games (CMake; it is the launcher cps2recomp's ports share). It finds each
game's ROM set in a folder the player chooses, checks it, and starts the game. Each game's program goes beside it,
named by its set (`shinobi5`, `goldnaxe3d`...); on AmigaOS 4 in a `games` drawer beside it. There it starts them with
`s16recomp-run`, also beside it, which gives back a game's code memory when the game ends.

```sh
cmake -S launcher -B build/launcher && cmake --build build/launcher        # build/launcher/s16recomp-launcher
OS4_IMAGE=... tools/amigaos4/build.sh launcher                              # AmigaOS 4
tools/amigaos4/assemble.sh       # build/amigaos4/collection: the launcher, s16recomp-run, games/ with every game built, rom/
```

**No game files are included, and none can be committed.** You need your own copy of each game's arcade ROM set,
from a board you own. Nothing made from the game's data (translated code, captures, ROM images) goes in the
repository.

## Where it comes from

- The toolkit is [cps2recomp](https://github.com/tmcleroy/cps2recomp) by Tommy McLeroy (GPL-3.0): its 68000 and Z80
  cores, the translator and the runtime the translated code runs on. Their files keep their copyright headers.
- The boards follow [MAME](https://github.com/mamedev/mame)'s drivers by Aaron Giles (`segas16b`, `segas16a`,
  `segas18`, `segaic16`, `sega16sp`, `315_5195`, `315_5296`, `i8243`), its 8255 (Curt Coder), its MCS-48 core (Dan
  Boris, Mirko Buffoni, Aaron Giles, Couriersud), its 315-5313 (David Haywood) and its RF5C68 (Olivier Galibert, Aaron
  Giles); all BSD-3-Clause. Files whose logic comes from them say so and keep MAME's licence notice.
- The YM2151 and YM3438 are [ymfm](https://github.com/aaronsgiles/ymfm)'s (Aaron Giles, BSD-3-Clause).

## Licence

GPL-3.0-only, as cps2recomp. See [LICENSE](LICENSE).

This project is not affiliated with, endorsed by, or sponsored by Sega. *Shinobi*, *Alien Syndrome*, *Altered
Beast*, *Golden Axe*, *Wonder Boy III: Monster Lair*, *Aurail*, *Riot City*, *Tetris*, *Cotton*, *Dynamite Dux*,
*E-SWAT*, *Bay Route*, *Wrestle War*, *MVP*, *Flash Point*, *RyuKyu*, *Sonic Boom*, *Passing Shot*, *Fantasy Zone*,
*Action Fighter*, *Alex Kidd*, *Quartet*, *Shadow Dancer*, *Bloxeed*, *Alien Storm*, *Clutch Hitter*, *D. D. Crew*,
*Desert Breaker*, *Hammer Away*, *System 16* and *System 18* are trademarks of their owners.
