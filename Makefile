# s16recomp. `make` builds build/render and build/headless (the interpreter alone).
#
# A game's translated code (GAME=<set>, whose game.cfg has a program_map):
#   make GAME=<set> port          translates the program and builds build/<set>/headless and build/<set>/check
#   make GAME=<set> explore       plays it (made-up play) and adds the places reached to games/<set>/entries.txt;
#                                 then `make GAME=<set> port` again
#   make GAME=<set> check-blocks  checks the translated code against the interpreter, block by block
#   make GAME=<set> window        the game in a window with its translated code (SDL3)
# Nothing made from the ROMs (work/, build/) is for the repository.
.DEFAULT_GOAL := all
CXX ?= g++
PYTHON ?= python3
BUILD ?= build
CXXFLAGS ?= -std=c++20 -O2 -Wall -Wextra -Wno-unused-parameter

BOARD := board/video.cpp board/roms.cpp board/vdp.cpp
BOARD_H := board/video.h board/roms.h board/vdp.h
CPU := cpu/m68k.cpp cpu/z80.cpp cpu/mcs48.cpp
SOUND := board/sound.cpp board/upd7759.cpp board/rf5c68.cpp third_party/ymfm_opm.cpp third_party/ymfm_opn.cpp third_party/ymfm_ssg.cpp third_party/ymfm_adpcm.cpp
RUNTIME := runtime/recomp.cpp
RUNTIME_H := runtime/native.h runtime/lift.h

# The reader of the player's archives (recomp-common/archive.h: .zip and .7z; zlib and the LZMA SDK, compiled as C)
CC ?= gcc
CFLAGS ?= -O2
ZLIB_CFLAGS ?=
ZLIB_LIBS ?= -lz
LZMA := 7zAlloc 7zArcIn 7zBuf 7zCrc 7zCrcOpt 7zDec 7zStream Bcj2 Bra Bra86 BraIA64 CpuArch Delta Lzma2Dec LzmaDec Ppmd7 Ppmd7Dec
ARCHIVE := $(BUILD)/archive/archive.o $(patsubst %,$(BUILD)/archive/%.o,$(LZMA))
ARCHIVE_DEFS := -DZ7_PPMD_SUPPORT -DZ7_EXTRACT_ONLY

$(BUILD)/archive/archive.o: recomp-common/archive.cpp recomp-common/archive.h
	@mkdir -p $(BUILD)/archive
	$(CXX) $(CXXFLAGS) -Wno-sign-compare $(ARCHIVE_DEFS) $(ZLIB_CFLAGS) -c -o $@ $<

$(BUILD)/archive/%.o: recomp-common/lzma/%.c
	@mkdir -p $(BUILD)/archive
	$(CC) $(CFLAGS) $(ARCHIVE_DEFS) -c -o $@ $<

MACHINE := board/machine.cpp $(BOARD) $(CPU) $(SOUND) $(RUNTIME)
MACHINE_H := board/machine.h board/sound.h board/upd7759.h board/rf5c68.h cpu/m68k.h $(BOARD_H) $(RUNTIME_H) $(ARCHIVE)

all: build/render build/headless

build/render: port/render.cpp $(BOARD) $(BOARD_H) $(ARCHIVE)
	@mkdir -p build
	$(CXX) $(CXXFLAGS) -o $@ port/render.cpp $(BOARD) $(ARCHIVE) $(ZLIB_LIBS)

build/headless: port/headless.cpp $(MACHINE) $(MACHINE_H) runtime/no_blocks.cpp
	@mkdir -p build
	$(CXX) $(CXXFLAGS) -o $@ port/headless.cpp $(MACHINE) runtime/no_blocks.cpp $(ARCHIVE) $(ZLIB_LIBS)

.PHONY: all

# --- a game's translated code ---
GAME ?=
WORK := work/$(GAME)
GEN := $(WORK)/gen
ENTRIES := games/$(GAME)/entries.txt
FRAMES ?= 8000
SEEDS ?= 6
FIRST_SEED ?= 1

define need_game
	@test -n "$(GAME)" || { echo "say which game: make GAME=<set> ..."; exit 1; }
endef

# The program as the 68000 sees it (game.cfg's program_map), translated from it and the entries
$(WORK)/program.bin: build/headless games/$(GAME)/game.cfg
	$(need_game)
	@mkdir -p $(WORK)
	./build/headless $(GAME) - 0 --dump-program $@

# The programs of the game's other sets (game.cfg's other_set: other regions of it), from rom/<set>/ too: the
# translated code leaves what each has changed to the interpreter (tools/recomp.py --other-programs)
OTHER_SETS = $(shell sed -n 's/^other_set *= *\([^ |]*\).*/\1/p' games/$(GAME)/game.cfg 2>/dev/null)
OTHER_PROGRAMS = $(patsubst %,$(WORK)/program_%.bin,$(OTHER_SETS))
$(WORK)/program_%.bin: build/headless games/$(GAME)/game.cfg
	@mkdir -p $(WORK)
	./build/headless $(GAME) - 0 --rom-set $* --dump-program $@

translate: $(WORK)/program.bin $(OTHER_PROGRAMS)
	$(need_game)
	@mkdir -p $(GEN)
	@touch $(ENTRIES)
	@sed -n 's/^interpret *= *//p' games/$(GAME)/game.cfg | tr ' ' '\n' > $(WORK)/interpret.txt
	$(PYTHON) tools/recomp.py --program $(WORK)/program.bin --entries $(ENTRIES) --interpret $(WORK)/interpret.txt --out $(GEN) \
	    --other-programs $(OTHER_PROGRAMS)
	@printf '// Generated: the game this translated code is of\n#define S16_GAME "%s"\n' $(GAME) > $(GEN)/game_info.h

GAME_CXXFLAGS = $(CXXFLAGS) -I$(GEN) -Iruntime -DS16_GAME='"$(GAME)"'

$(BUILD)/$(GAME)/headless: translate port/headless.cpp $(MACHINE) $(MACHINE_H)
	@mkdir -p $(BUILD)/$(GAME)
	$(CXX) $(GAME_CXXFLAGS) -o $@ port/headless.cpp $(MACHINE) $(GEN)/native_*.cpp $(ARCHIVE) $(ZLIB_LIBS)

$(BUILD)/$(GAME)/check: translate port/headless.cpp $(MACHINE) $(MACHINE_H)
	@mkdir -p $(BUILD)/$(GAME)
	$(CXX) $(GAME_CXXFLAGS) -DCPS2RECOMP_CHECK -o $@ port/headless.cpp $(MACHINE) $(GEN)/native_*.cpp $(ARCHIVE) $(ZLIB_LIBS)

port: $(BUILD)/$(GAME)/headless $(BUILD)/$(GAME)/check

# Made-up play, SEEDS runs side by side, each FRAMES long, recording where the code went that the translator
# did not follow; the places go into games/<set>/entries.txt
explore: $(BUILD)/$(GAME)/headless
	@mkdir -p $(WORK)/explore
	seq $(FIRST_SEED) $$(( $(FIRST_SEED) + $(SEEDS) - 1 )) | xargs -P $(SEEDS) -I{} \
	    $(BUILD)/$(GAME)/headless $(GAME) - $(FRAMES) --mode native --auto {} --record-entries $(WORK)/explore/entries_{}.txt
	sh tools/merge_entries.sh $(ENTRIES) $(WORK)/explore/entries_*.txt
	rm -f $(WORK)/explore/entries_*.txt

check-blocks: $(BUILD)/$(GAME)/check
	$(BUILD)/$(GAME)/check $(GAME) - $(FRAMES) --mode check --auto $(FIRST_SEED)

.PHONY: translate port explore check-blocks

# The game in a window (SDL3, linked statically). On Windows, from MSYS2's UCRT64 shell: make window (with GAME=<set>,
# that game's translated code in it; then it runs only that set)
SDL_CFLAGS ?= $(shell pkg-config --cflags sdl3)
SDL_LIBS ?= $(shell pkg-config --static --libs sdl3)
ifneq ($(MSYSTEM),)
WINDOW_LDFLAGS ?= -static -mwindows
endif

# (the in-game menu and the settings: recomp-common's, which keeps UTF-8 paths with std::filesystem::u8path, deprecated
# in C++20 but still the way to them)
FRONTEND_FLAGS := -Wno-deprecated-declarations
FRONTEND := recomp-common/menu.cpp recomp-common/settings.cpp
FRONTEND_H := port/controls.h recomp-common/menu.h recomp-common/settings.h recomp-common/state_slots.h assets/icon/icon_png.h

ifeq ($(GAME),)
window: $(BUILD)/s16recomp

$(BUILD)/s16recomp: port/main.cpp $(MACHINE) $(MACHINE_H) $(FRONTEND) $(FRONTEND_H) runtime/no_blocks.cpp
	@mkdir -p $(BUILD)
	$(CXX) $(CXXFLAGS) $(FRONTEND_FLAGS) $(SDL_CFLAGS) -o $@ port/main.cpp $(FRONTEND) $(MACHINE) runtime/no_blocks.cpp $(ARCHIVE) $(WINDOW_LDFLAGS) $(SDL_LIBS) $(ZLIB_LIBS)
else
window: $(BUILD)/$(GAME)/s16recomp

# (the game's game.cfg and roms.txt built into its program)
$(BUILD)/$(GAME)/game_files.h: games/$(GAME)/game.cfg games/$(GAME)/roms.txt tools/gamecfg.py
	@mkdir -p $(BUILD)/$(GAME)
	python3 tools/gamecfg.py --embed $@ $(GAME)

$(BUILD)/$(GAME)/s16recomp: port/main.cpp $(MACHINE) $(MACHINE_H) $(FRONTEND) $(FRONTEND_H) $(GEN)/native_table.cpp $(BUILD)/$(GAME)/game_files.h
	@mkdir -p $(BUILD)/$(GAME)
	$(CXX) $(GAME_CXXFLAGS) $(FRONTEND_FLAGS) -I$(BUILD)/$(GAME) $(SDL_CFLAGS) -o $@ port/main.cpp $(FRONTEND) $(MACHINE) $(GEN)/native_*.cpp $(ARCHIVE) $(WINDOW_LDFLAGS) $(SDL_LIBS) $(ZLIB_LIBS)
endif

.PHONY: window
