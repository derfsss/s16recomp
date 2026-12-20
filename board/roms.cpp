// SPDX-License-Identifier: GPL-3.0-only
#include "roms.h"

#include <cstdio>
#include <fstream>
#include <map>
#include <sstream>

namespace s16 {

static bool ReadFile(const std::string &path, std::vector<uint8_t> &data) {
    std::ifstream f(path, std::ios::binary);
    if (!f) {
        return false;
    }
    data.assign(std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>());
    return true;
}

bool LoadRoms(const std::string &gamesDir, const std::string &romDir, const std::string &set, Roms &roms) {
    roms.set = set;
    std::map<std::string, std::vector<uint8_t> *> regions = {
        {"maincpu", &roms.maincpu}, {"tiles", &roms.tiles}, {"sprites", &roms.sprites}, {"soundcpu", &roms.soundcpu}};

    // the region sizes, from game.cfg
    {
        std::ifstream cfg(gamesDir + "/" + set + "/game.cfg");
        if (!cfg) {
            fprintf(stderr, "no %s/%s/game.cfg\n", gamesDir.c_str(), set.c_str());
            return false;
        }
        std::string line;
        while (std::getline(cfg, line)) {
            std::istringstream in(line.substr(0, line.find('#')));
            std::string key, eq, value;
            if (in >> key >> eq >> value && eq == "=" && regions.count(key)) {
                regions[key]->assign(std::stoul(value, nullptr, 16), 0xFF);
            }
        }
    }

    std::ifstream list(gamesDir + "/" + set + "/roms.txt");
    if (!list) {
        fprintf(stderr, "no %s/%s/roms.txt\n", gamesDir.c_str(), set.c_str());
        return false;
    }
    std::string line;
    while (std::getline(list, line)) {
        std::istringstream in(line.substr(0, line.find('#')));
        std::string region, offset, load, size, crc, name;
        if (!(in >> region >> offset >> load >> size >> crc >> name)) {
            continue;
        }
        auto it = regions.find(region);
        if (it == regions.end()) {
            fprintf(stderr, "roms.txt: unknown region %s\n", region.c_str());
            return false;
        }
        std::vector<uint8_t> &dest = *it->second;
        std::vector<uint8_t> data;
        if (!ReadFile(romDir + "/" + name, data)) {
            fprintf(stderr, "missing %s/%s\n", romDir.c_str(), name.c_str());
            return false;
        }
        const size_t at = std::stoul(offset, nullptr, 16), bytes = std::stoul(size, nullptr, 16);
        if (data.size() != bytes) {
            fprintf(stderr, "%s: %zu bytes, not %zu\n", name.c_str(), data.size(), bytes);
            return false;
        }
        const size_t step = load == "whole" ? 1 : 2;
        if (at + (bytes - 1) * step >= dest.size()) {
            fprintf(stderr, "%s does not fit its region %s\n", name.c_str(), region.c_str());
            return false;
        }
        for (size_t i = 0; i < bytes; i++) {
            dest[at + i * step] = data[i];
        }
    }
    return true;
}

} // namespace s16
