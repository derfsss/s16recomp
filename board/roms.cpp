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
            line = line.substr(0, line.find('#'));
            const size_t eq = line.find('=');
            if (eq == std::string::npos) {
                continue;
            }
            auto trim = [](std::string t) {
                t.erase(0, t.find_first_not_of(" \t\r"));
                t.erase(t.find_last_not_of(" \t\r") + 1);
                return t;
            };
            const std::string key = trim(line.substr(0, eq)), value = trim(line.substr(eq + 1));
            roms.config[key] = value;
            if (regions.count(key)) {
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
        // (the file's first piece goes at `offset`; each "+OFFSET" after the name takes the next piece: ROM_CONTINUE)
        std::vector<size_t> places = {std::stoul(offset, nullptr, 16)};
        for (std::string more; in >> more;) {
            if (more[0] == '+') {
                places.push_back(std::stoul(more.substr(1), nullptr, 16));
            }
        }
        const size_t bytes = std::stoul(size, nullptr, 16);
        if (data.size() != bytes * places.size()) {
            fprintf(stderr, "%s: %zu bytes, not %zu\n", name.c_str(), data.size(), bytes * places.size());
            return false;
        }
        const size_t step = load == "whole" ? 1 : 2;
        for (size_t piece = 0; piece < places.size(); piece++) {
            const size_t at = places[piece];
            if (at + (bytes - 1) * step >= dest.size()) {
                fprintf(stderr, "%s does not fit its region %s\n", name.c_str(), region.c_str());
                return false;
            }
            for (size_t i = 0; i < bytes; i++) {
                dest[at + i * step] = data[piece * bytes + i];
            }
        }
    }
    return true;
}

} // namespace s16
