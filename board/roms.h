// SPDX-License-Identifier: GPL-3.0-only
// s16recomp: a game's ROM regions, loaded from rom/<set>/ as games/<set>/roms.txt lists them.
#pragma once

#include <cstdint>
#include <map>
#include <string>
#include <vector>

namespace s16 {

struct Roms {
    // The bytes as the boards hold them; words are big-endian (the 68000's order) whatever the host's
    std::vector<uint8_t> maincpu, tiles, sprites, soundcpu;
    std::string set;
    // games/<set>/game.cfg's settings ("key = value"), the region sizes among them
    std::map<std::string, std::string> config;
    std::string Config(const std::string &key, const std::string &otherwise = "") const {
        auto it = config.find(key);
        return it == config.end() ? otherwise : it->second;
    }
};

// Loads the set from `romDir` (the folder of its files) by the list in `gamesDir`/<set>/roms.txt.
// Returns false, with a message on stderr, when a file is missing or the wrong size.
bool LoadRoms(const std::string &gamesDir, const std::string &romDir, const std::string &set, Roms &roms);

} // namespace s16
