// SPDX-License-Identifier: GPL-3.0-only
// s16recomp: a game's ROM regions, loaded from the player's set as games/<set>/roms.txt lists them.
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

// game.cfg's "key = value" lines (a line starting with # a comment)
void ParseConfig(const std::string &cfgText, std::map<std::string, std::string> &config);

// Loads the set from `romDir` by the list in `gamesDir`/<set>/roms.txt: a folder of its files (found by name) or an
// archive (.zip, .7z, .rar; found by CRC32, so a merged set's archive does as well). Returns false, with a message on
// stderr, when a file is missing or the wrong size; `missingFiles`, if given, gets the names of those not found.
bool LoadRoms(const std::string &gamesDir, const std::string &romDir, const std::string &set, Roms &roms,
              std::vector<std::string> *missingFiles = nullptr);
// The same, with game.cfg's and roms.txt's text given (a game's own program has them built in: tools/gamecfg.py --embed)
bool LoadRomsFrom(const std::string &cfgText, const std::string &listText, const std::string &romDir, const std::string &set,
                  Roms &roms, std::vector<std::string> *missingFiles = nullptr);

} // namespace s16
