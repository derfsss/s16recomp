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
    // System 16A's uPD7751 sample player: its program ROM inside, and the sample ROMs (empty on a board without it)
    std::vector<uint8_t> upd7751, upd7751data;
    std::string set;
    // The set it is: `set`, or one of game.cfg's other_set (another region of the game with the same code); and that
    // set's name as the player reads it ("" for the game's own)
    std::string played, playedName;
    // Before loading: only this set (`set` or an other_set's; empty: the game's own, else the first other set whose
    // files are all there)
    std::string only;
    // games/<set>/game.cfg's settings ("key = value"), the region sizes among them
    std::map<std::string, std::string> config;
    std::string Config(const std::string &key, const std::string &otherwise = "") const {
        auto it = config.find(key);
        return it == config.end() ? otherwise : it->second;
    }
    // A setting the set played may have its own of ("key.<set>", an other_set's: its coin_bits, say), else the game's
    std::string SetConfig(const std::string &key, const std::string &otherwise = "") const {
        auto it = played.empty() ? config.end() : config.find(key + "." + played);
        return it == config.end() ? Config(key, otherwise) : it->second;
    }
};

// game.cfg's "key = value" lines (a line starting with # a comment)
void ParseConfig(const std::string &cfgText, std::map<std::string, std::string> &config);

// Loads the set from `romDir` by the list in `gamesDir`/<set>/roms.txt: a folder of its files (found by name) or an
// archive (.zip, .7z, .rar; found by CRC32, so a merged set's archive does as well). Returns false, with a message on
// stderr, when a file is missing or the wrong size; `missingFiles`, if given, gets the names of those not found.
bool LoadRoms(const std::string &gamesDir, const std::string &romDir, const std::string &set, Roms &roms,
              std::vector<std::string> *missingFiles = nullptr);
// game.cfg's other_set lines: "set | name | region offset file crc | ..." (each a roms.txt line of the game's set, by its
// region and offset, that this set has another file in)
struct OtherSet {
    std::string set, name;
    struct File {
        std::string region, offset, name, crc;
    };
    std::vector<File> files;
};
std::vector<OtherSet> OtherSets(const std::string &cfgText);
// roms.txt's text for an other set: the game's, with its files in their places
std::string OtherSetList(const std::string &listText, const OtherSet &other);
// The same, with game.cfg's and roms.txt's text given (a game's own program has them built in: tools/gamecfg.py --embed)
bool LoadRomsFrom(const std::string &cfgText, const std::string &listText, const std::string &romDir, const std::string &set,
                  Roms &roms, std::vector<std::string> *missingFiles = nullptr);

} // namespace s16
