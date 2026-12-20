# s16recomp: the tools so far. `make` builds build/render and build/headless.
CXX ?= g++
BUILD ?= build
CXXFLAGS ?= -std=c++20 -O2 -Wall -Wextra -Wno-unused-parameter

BOARD := board/video.cpp board/roms.cpp
BOARD_H := board/video.h board/roms.h
CPU := cpu/m68k.cpp cpu/z80.cpp
SOUND := board/sound.cpp board/upd7759.cpp third_party/ymfm_opm.cpp

all: build/render build/headless

build/render: port/render.cpp $(BOARD) $(BOARD_H)
	@mkdir -p build
	$(CXX) $(CXXFLAGS) -o $@ port/render.cpp $(BOARD)

build/headless: port/headless.cpp board/machine.cpp board/machine.h board/sound.h board/upd7759.h $(BOARD) $(BOARD_H) $(CPU) $(SOUND)
	@mkdir -p build
	$(CXX) $(CXXFLAGS) -o $@ port/headless.cpp board/machine.cpp $(BOARD) $(CPU) $(SOUND)

.PHONY: all

# The game in a window (SDL3, linked statically). On Windows, from MSYS2's UCRT64 shell: make window
SDL_CFLAGS ?= $(shell pkg-config --cflags sdl3)
SDL_LIBS ?= $(shell pkg-config --static --libs sdl3)
ifneq ($(MSYSTEM),)
WINDOW_LDFLAGS ?= -static -mwindows
endif

window: $(BUILD)/s16recomp

$(BUILD)/s16recomp: port/main.cpp board/machine.cpp board/machine.h board/sound.h board/upd7759.h $(BOARD) $(BOARD_H) $(CPU) $(SOUND)
	@mkdir -p $(BUILD)
	$(CXX) $(CXXFLAGS) $(SDL_CFLAGS) -o $@ port/main.cpp board/machine.cpp $(BOARD) $(CPU) $(SOUND) $(WINDOW_LDFLAGS) $(SDL_LIBS)

.PHONY: window
