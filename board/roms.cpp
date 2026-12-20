// SPDX-License-Identifier: GPL-3.0-only
#include "roms.h"

#include "../recomp-common/archive.h"

#include <cstdio>
#include <memory>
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

namespace {
// Where the set's files are: a folder (each by its name) or an archive, .zip, .7z or .rar (each by its CRC32, so a
// merged set's archive does too; by its name if the archive gives no CRC)
class Source {
public:
    explicit Source(const std::string &path) : m_path(path) {
        auto archive = std::make_unique<recomp::Archive>();
        if (archive->Open(path)) {
            m_archive = std::move(archive);
        }
    }
    bool Read(const std::string &name, uint32_t crc, std::vector<uint8_t> &data) const {
        if (!m_archive) {
            return ReadFile(m_path + "/" + name, data);
        }
        for (const recomp::Archive::Entry &e : m_archive->entries) {
            if (e.hasCrc ? e.crc == crc : (e.name == name || EndsWith(e.name, "/" + name))) {
                return m_archive->Read(e, data);
            }
        }
        return false;
    }

private:
    static bool EndsWith(const std::string &s, const std::string &end) {
        return s.size() >= end.size() && s.compare(s.size() - end.size(), end.size(), end) == 0;
    }
    std::string m_path;
    std::unique_ptr<recomp::Archive> m_archive;
};
} // namespace

bool LoadRoms(const std::string &gamesDir, const std::string &romDir, const std::string &set, Roms &roms,
              std::vector<std::string> *missingFiles) {
    std::string cfg, list;
    for (auto [name, text] : {std::pair{"game.cfg", &cfg}, std::pair{"roms.txt", &list}}) {
        std::vector<uint8_t> data;
        if (!ReadFile(gamesDir + "/" + set + "/" + name, data)) {
            fprintf(stderr, "no %s/%s/%s\n", gamesDir.c_str(), set.c_str(), name);
            return false;
        }
        text->assign(data.begin(), data.end());
    }
    return LoadRomsFrom(cfg, list, romDir, set, roms, missingFiles);
}

void ParseConfig(const std::string &cfgText, std::map<std::string, std::string> &config) {
    std::istringstream cfg(cfgText);
    std::string line;
    while (std::getline(cfg, line)) {
        if (const size_t hash = line.find_first_not_of(" \t"); hash != std::string::npos && line[hash] == '#') {
            continue; // (a comment; a value may have a # in it)
        }
        const size_t eq = line.find('=');
        if (eq == std::string::npos) {
            continue;
        }
        auto trim = [](std::string t) {
            t.erase(0, t.find_first_not_of(" \t\r"));
            t.erase(t.find_last_not_of(" \t\r") + 1);
            return t;
        };
        config[trim(line.substr(0, eq))] = trim(line.substr(eq + 1));
    }
}

bool LoadRomsFrom(const std::string &cfgText, const std::string &listText, const std::string &romDir, const std::string &set,
                  Roms &roms, std::vector<std::string> *missingFiles) {
    roms.set = set;
    std::map<std::string, std::vector<uint8_t> *> regions = {
        {"maincpu", &roms.maincpu}, {"tiles", &roms.tiles}, {"sprites", &roms.sprites}, {"soundcpu", &roms.soundcpu}};

    // the region sizes, from game.cfg
    ParseConfig(cfgText, roms.config);
    for (const auto &[key, region] : regions) {
        if (roms.config.count(key)) {
            region->assign(std::stoul(roms.config[key], nullptr, 16), 0xFF);
        }
    }

    std::istringstream list(listText);
    const Source source(romDir);
    std::vector<std::string> missing;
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
        if (!source.Read(name, static_cast<uint32_t>(std::stoul(crc, nullptr, 16)), data)) {
            fprintf(stderr, "%s: no %s (CRC %s)\n", romDir.c_str(), name.c_str(), crc.c_str());
            missing.push_back(name);
            continue;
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
    if (missingFiles) {
        *missingFiles = missing;
    }
    return missing.empty();
}

} // namespace s16
