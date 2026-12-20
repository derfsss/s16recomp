// SPDX-License-Identifier: GPL-3.0-only
// s16recomp headless: runs a game with no window, and saves its RAM and pictures at the frames given, named as
// tools/mame_dump.lua names MAME's, for tools/compare.py.
//   headless <set> <folder> <frame>[,<frame>...] [--dsw1 XX] [--dsw2 XX] [--inputs <file>] [--wav <file>]
//            [--log-mapper]
// --inputs: lines "<frame> <SERVICE> <P1> <P2>" (hex, active low): from the end of that frame on, those inputs, as
// tools/mame_dump.lua takes them in MAME.
#include "../board/machine.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <map>
#include <set>
#include <sstream>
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
    s16::Machine::RomBoard board;
    if (!s16::Machine::ParseRomBoard(roms.Config("rom_board"), board)) {
        fprintf(stderr, "games/%s/game.cfg: rom_board %s is not one this board knows\n", set.c_str(), roms.Config("rom_board").c_str());
        return 1;
    }
    s16::Machine machine(roms, board);
    // (the DIP switches: game.cfg's, MAME's defaults; the command line's over them)
    machine.dsw1 = static_cast<uint8_t>(std::stoul(roms.Config("dsw1", "FF"), nullptr, 16));
    machine.dsw2 = static_cast<uint8_t>(std::stoul(roms.Config("dsw2", "FF"), nullptr, 16));
    struct Inputs {
        uint8_t service, p1, p2;
    };
    std::map<uint64_t, Inputs> inputs;
    std::string wavPath;
    for (int i = 4; i < argc; i++) {
        if (!strcmp(argv[i], "--dsw1") && i + 1 < argc) {
            machine.dsw1 = static_cast<uint8_t>(strtoul(argv[++i], nullptr, 16));
        } else if (!strcmp(argv[i], "--dsw2") && i + 1 < argc) {
            machine.dsw2 = static_cast<uint8_t>(strtoul(argv[++i], nullptr, 16));
        } else if (!strcmp(argv[i], "--inputs") && i + 1 < argc) {
            std::ifstream in(argv[++i]);
            std::string line;
            while (std::getline(in, line)) {
                std::istringstream fields(line);
                uint64_t at;
                std::string a, b, c;
                if (fields >> at >> a >> b >> c) {
                    inputs[at] = {static_cast<uint8_t>(std::stoul(a, nullptr, 16)),
                                  static_cast<uint8_t>(std::stoul(b, nullptr, 16)),
                                  static_cast<uint8_t>(std::stoul(c, nullptr, 16))};
                }
            }
        } else if (!strcmp(argv[i], "--wav") && i + 1 < argc) {
            wavPath = argv[++i];
        } else if (!strcmp(argv[i], "--log-mapper")) {
            machine.logMapper = true;
        }
    }
    machine.Reset();
    uint64_t drqs = 0;
    machine.sound.drq = [&] {
        drqs++;
        machine.soundCpu.Nmi();
    };
    const uint64_t last = *frames.rbegin();
    while (machine.frame < last) {
        machine.RunFrame([&] {
            const uint64_t n = machine.frame + 1; // (MAME counts the frame ending here as 1)
            if (auto it = inputs.find(n); it != inputs.end()) {
                machine.service = it->second.service;
                machine.player1 = it->second.p1;
                machine.player2 = it->second.p2;
            }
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
    if (!wavPath.empty()) {
        const std::vector<int16_t> &audio = machine.sound.audio;
        FILE *f = fopen(wavPath.c_str(), "wb");
        auto u32 = [&](uint32_t v) { const uint8_t b[4] = {uint8_t(v), uint8_t(v >> 8), uint8_t(v >> 16), uint8_t(v >> 24)}; fwrite(b, 1, 4, f); };
        auto u16 = [&](uint16_t v) { const uint8_t b[2] = {uint8_t(v), uint8_t(v >> 8)}; fwrite(b, 1, 2, f); };
        const uint32_t bytes = static_cast<uint32_t>(audio.size() * 2);
        fwrite("RIFF", 1, 4, f); u32(36 + bytes); fwrite("WAVEfmt ", 1, 8, f); u32(16); u16(1); u16(1);
        u32(s16::Sound::kSampleRate); u32(s16::Sound::kSampleRate * 2); u16(2); u16(16);
        fwrite("data", 1, 4, f); u32(bytes);
        for (int16_t v : audio) {
            u16(static_cast<uint16_t>(v)); // (little-endian, whatever the host)
        }
        fclose(f);
    }
    fprintf(stderr, "%llu frames, pc %06X, %llu uPD7759 data requests\n", static_cast<unsigned long long>(machine.frame),
            machine.cpu.pc, static_cast<unsigned long long>(drqs));
    return 0;
}
