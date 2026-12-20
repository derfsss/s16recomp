# s16recomp: the tools so far. `make` builds build/render.
CXX ?= g++
CXXFLAGS ?= -std=c++20 -O2 -Wall -Wextra

build/render: port/render.cpp board/video.cpp board/roms.cpp board/video.h board/roms.h
	@mkdir -p build
	$(CXX) $(CXXFLAGS) -o $@ port/render.cpp board/video.cpp board/roms.cpp
