// SPDX-License-Identifier: GPL-3.0-only
// s16recomp: a game's ROM regions, loaded from rom/<set>/ as games/<set>/roms.txt lists them.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace s16 {

struct Roms {
    // The bytes as the boards hold them; words are big-endian (the 68000's order) whatever the host's
    std::vector<uint8_t> maincpu, tiles, sprites, soundcpu;
    std::string set;
};

// Loads the set from `romDir` (the folder of its files) by the list in `gamesDir`/<set>/roms.txt.
// Returns false, with a message on stderr, when a file is missing or the wrong size.
bool LoadRoms(const std::string &gamesDir, const std::string &romDir, const std::string &set, Roms &roms);

} // namespace s16
