# s16recomp: the tools so far. `make` builds build/render and build/headless.
CXX ?= g++
CXXFLAGS ?= -std=c++20 -O2 -Wall -Wextra -Wno-unused-parameter

BOARD := board/video.cpp board/roms.cpp
BOARD_H := board/video.h board/roms.h
CPU := cpu/m68k.cpp cpu/z80.cpp

all: build/render build/headless

build/render: port/render.cpp $(BOARD) $(BOARD_H)
	@mkdir -p build
	$(CXX) $(CXXFLAGS) -o $@ port/render.cpp $(BOARD)

build/headless: port/headless.cpp board/machine.cpp board/machine.h $(BOARD) $(BOARD_H) $(CPU)
	@mkdir -p build
	$(CXX) $(CXXFLAGS) -o $@ port/headless.cpp board/machine.cpp $(BOARD) $(CPU)

.PHONY: all
