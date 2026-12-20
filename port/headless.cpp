// SPDX-License-Identifier: GPL-3.0-only
// s16recomp headless: runs a game with no window, and saves its RAM and pictures at the frames given, named as
// tools/mame_dump.lua names MAME's, for tools/compare.py.
//   headless <set> <folder> <frame>[,<frame>...] [--dsw1 XX] [--dsw2 XX] [--log-mapper]
#include "../board/machine.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <set>
#include <string>
#include <vector>

// (the watch hooks the 68000 interpreter looks for: none here yet)
namespace cps2recomp {
const uint8_t *g_watchMap = nullptr;
uint32_t g_watchMapSize = 0;
void RunWatch(M68K &, uint32_t) {}
} // namespace cps2recomp

static void Save(const std::string &path, const std::vector<uint8_t> &data) {
    FILE *f = fopen(path.c_str(), "wb");
    if (!f) {
        fprintf(stderr, "cannot write %s\n", path.c_str());
        exit(1);
    }
    fwrite(data.data(), 1, data.size(), f);
    fclose(f);
}

int main(int argc, char **argv) {
    if (argc < 4) {
        fprintf(stderr, "headless <set> <folder> <frame>[,<frame>...] [--dsw1 XX] [--dsw2 XX] [--log-mapper]\n");
        return 2;
    }
    const std::string set = argv[1], folder = argv[2];
    std::set<uint64_t> frames;
    for (char *p = argv[3]; *p;) {
        frames.insert(strtoull(p, &p, 10));
        if (*p == ',') {
            p++;
        }
    }
    s16::Roms roms;
    if (!s16::LoadRoms("games", "rom/" + set, set, roms)) {
        return 1;
    }
    s16::Machine machine(roms, s16::Machine::RomBoard::Board5358);
    for (int i = 4; i < argc; i++) {
        if (!strcmp(argv[i], "--dsw1") && i + 1 < argc) {
            machine.dsw1 = static_cast<uint8_t>(strtoul(argv[++i], nullptr, 16));
        } else if (!strcmp(argv[i], "--dsw2") && i + 1 < argc) {
            machine.dsw2 = static_cast<uint8_t>(strtoul(argv[++i], nullptr, 16));
        } else if (!strcmp(argv[i], "--log-mapper")) {
            machine.logMapper = true;
        }
    }
    machine.Reset();
    const uint64_t last = *frames.rbegin();
    while (machine.frame < last) {
        machine.RunFrame([&] {
            const uint64_t n = machine.frame + 1; // (MAME counts the frame ending here as 1)
            if (!frames.count(n)) {
                return;
            }
            char name[64];
            const std::pair<const char *, const std::vector<uint8_t> *> shares[] = {
                {"tileram", &machine.tileRam}, {"textram", &machine.textRam}, {"sprites", &machine.spriteRam},
                {"paletteram", &machine.paletteRam}, {"workram", &machine.workRam}};
            for (const auto &share : shares) {
                snprintf(name, sizeof name, "/%s_%06llu.bin", share.first, static_cast<unsigned long long>(n));
                Save(folder + name, *share.second);
            }
            snprintf(name, sizeof name, "/frame_%06llu.ppm", static_cast<unsigned long long>(n));
            FILE *f = fopen((folder + name).c_str(), "wb");
            fprintf(f, "P6\n%d %d\n255\n", s16::Video::kWidth, s16::Video::kHeight);
            for (uint32_t c : machine.picture) {
                const unsigned char px[3] = {static_cast<unsigned char>(c >> 16), static_cast<unsigned char>(c >> 8),
                                             static_cast<unsigned char>(c)};
                fwrite(px, 1, 3, f);
            }
            fclose(f);
        });
    }
    fprintf(stderr, "%llu frames, pc %06X\n", static_cast<unsigned long long>(machine.frame), machine.cpu.pc);
    return 0;
}
