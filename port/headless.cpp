// SPDX-License-Identifier: GPL-3.0-only
// s16recomp headless: runs a game with no window, and saves its RAM and pictures at the frames given, named as
// tools/mame_dump.lua names MAME's, for tools/compare.py.
//   headless <set> <folder> <frame>[,<frame>...] [--rom <folder or archive>] [--rom-set <set>] [--dsw1 XX] [--dsw2 XX] [--inputs <file>]
//            [--auto <seed>]
//            [--wav <file>] [--log-mapper] [--log-open-bus] [--mode interpreter|blocks|native|check]
//            [--record-entries <file>] [--dump-program <file>] [--state-test <frame>]
// <folder> "-": nothing saved (a run for its other outputs).
// --rom: the set's folder or archive (.zip, .7z; a merged set's too), in place of rom/<set>/.
// --rom-set: one of game.cfg's other_set (another region of the game) to play, or the game's own.
// --inputs: lines "<frame> <SERVICE> <P1> <P2>" (hex, active low): from the end of that frame on, those inputs, as
// tools/mame_dump.lua takes them in MAME.
// --auto: made-up play from the seed: coins and starts now and then, and the players' controls changed at random.
// --mode: how the 68000 runs (runtime/recomp.cpp): the interpreter an instruction at a time (the default, as the
// tests against MAME run), by blocks, translated code, or translated code checked block by block against the
// interpreter (the check build only).
// --log-open-bus: the instructions that read the open bus (run with the interpreter: for game.cfg's interpret).
// --record-entries: adds the places the code reached that the translator could not follow to the file.
// --dump-program: writes the program as game.cfg's program_map shows it (what tools/recomp.py translates).
// --state-test: a save state kept at that frame; at the last frame the board's state is noted, the state loaded, the same
// frames run again, and the two compared (they must be the same, byte for byte). Not with --auto.
#include "../board/machine.h"
#include "../cpu/state.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <map>
#include <set>
#include <sstream>
#include <string>
#include <vector>

#include "../runtime/native.h"

#include <algorithm>
#include <random>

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
        fprintf(stderr, "headless <set> <folder> <frame>[,<frame>...] [--rom <path>] [--dsw1 XX] [--dsw2 XX] [--inputs <file>]\n"
                        "         [--auto <seed>]\n"
                        "         [--wav <file>] [--log-mapper] [--log-open-bus] [--mode interpreter|blocks|native|check]\n"
                        "         [--record-entries <file>] [--dump-program <file>]\n");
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
    // (the set: rom/<set>/, or --rom's folder or archive)
    std::string romPath = "rom/" + set;
    for (int i = 4; i + 1 < argc; i++) {
        if (!strcmp(argv[i], "--rom")) {
            romPath = argv[i + 1];
        } else if (!strcmp(argv[i], "--rom-set")) {
            roms.only = argv[i + 1]; // (one of game.cfg's other_set, or the game's own)
        }
    }
    if (!s16::LoadRoms("games", romPath, set, roms)) {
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
    machine.extra8255 = roms.SetConfig("extra_8255") == "yes";
    struct Inputs {
        uint8_t service, p1, p2;
    };
    std::map<uint64_t, Inputs> inputs;
    std::string wavPath, entriesPath, programPath;
    long autoSeed = -1;
    long long stateTest = -1;
    bool logOpenBus = false;
    if (!roms.Config("program_map").empty() && !machine.SetProgramMap(roms.Config("program_map"))) {
        fprintf(stderr, "games/%s/game.cfg: program_map is not eight words\n", set.c_str());
        return 1;
    }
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
        } else if (!strcmp(argv[i], "--log-open-bus")) {
            logOpenBus = true;
        } else if (!strcmp(argv[i], "--rom-set") && i + 1 < argc) {
            i++;
        } else if (!strcmp(argv[i], "--rom") && i + 1 < argc) {
            i++; // (read above)
        } else if (!strcmp(argv[i], "--auto") && i + 1 < argc) {
            autoSeed = strtol(argv[++i], nullptr, 10);
        } else if (!strcmp(argv[i], "--record-entries") && i + 1 < argc) {
            entriesPath = argv[++i];
            machine.cpu.recording = true;
        } else if (!strcmp(argv[i], "--state-test") && i + 1 < argc) {
            stateTest = strtoll(argv[++i], nullptr, 10);
        } else if (!strcmp(argv[i], "--dump-program") && i + 1 < argc) {
            programPath = argv[++i];
        } else if (!strcmp(argv[i], "--mode") && i + 1 < argc) {
            const std::string mode = argv[++i];
            if (mode == "interpreter") machine.mode = cps2recomp::M68K::Mode::Interpreter;
            else if (mode == "blocks") machine.mode = cps2recomp::M68K::Mode::Blocks;
            else if (mode == "native") machine.mode = cps2recomp::M68K::Mode::Native;
            else if (mode == "check") machine.mode = cps2recomp::M68K::Mode::Check;
            else {
                fprintf(stderr, "--mode: interpreter, blocks, native or check\n");
                return 2;
            }
        } else {
            fprintf(stderr, "not an option: %s\n", argv[i]);
            return 2;
        }
    }
    if (!programPath.empty()) {
        if (machine.program.empty()) {
            fprintf(stderr, "games/%s/game.cfg has no program_map\n", set.c_str());
            return 1;
        }
        Save(programPath, machine.program);
    }
#ifdef S16_GAME
    if (cps2recomp::HasNativeCode() && set != S16_GAME) {
        fprintf(stderr, "this build has %s's translated code, not %s's\n", S16_GAME, set.c_str());
        return 1;
    }
#endif
    if (machine.mode != cps2recomp::M68K::Mode::Interpreter && machine.program.empty()) {
        fprintf(stderr, "games/%s/game.cfg has no program_map: only the interpreter can run it\n", set.c_str());
        return 1;
    }
    // Made-up play: a coin and a start about every ten seconds, the controls changed every few frames
    std::mt19937 random(static_cast<uint32_t>(autoSeed));
    uint8_t heldP1 = 0xFF, heldP2 = 0xFF;
    unsigned coin1 = 0x01, coin2 = 0x02; // (game.cfg's coin_bits: where a game moves coin 1)
    sscanf(roms.SetConfig("coin_bits", "01 02").c_str(), "%x %x", &coin1, &coin2);
    auto madeUp = [&](uint64_t n) {
        if (n < 200) {
            return;
        }
        const uint64_t t = n % 600;
        machine.service = 0xFF;
        if (t < 4) {
            machine.service &= static_cast<uint8_t>(~coin1); // (coin 1)
        } else if (t >= 30 && t < 34) {
            machine.service &= ~0x10; // (start 1)
        } else if (t >= 60 && t < 64 && (random() & 1)) {
            machine.service &= ~0x20; // (start 2)
        }
        if (random() % 8 == 0) {
            heldP1 = static_cast<uint8_t>(random());
        }
        if (random() % 8 == 0) {
            heldP2 = static_cast<uint8_t>(random());
        }
        // (not both ways at once: left and right, up and down)
        auto sane = [](uint8_t v) {
            if ((v & 0xC0) == 0) v |= 0x40;
            if ((v & 0x30) == 0) v |= 0x10;
            return v;
        };
        machine.player1 = sane(heldP1);
        machine.player2 = sane(heldP2);
    };
    machine.Reset();
    uint64_t drqs = 0;
    machine.sound.drq = [&] {
        drqs++;
        machine.soundCpu.Nmi();
    };
    const uint64_t last = *frames.rbegin();
    std::vector<uint8_t> kept;
    auto whole = [&] {
        std::vector<uint8_t> data;
        cps2recomp::Archive ar(data, true);
        machine.Serialize(ar);
        return data;
    };
    for (int pass = 0; pass < (stateTest >= 0 ? 2 : 1); pass++) {
    while (machine.frame < last) {
        if (stateTest >= 0 && pass == 0 && machine.frame == static_cast<uint64_t>(stateTest)) {
            kept = whole();
        }
        machine.RunFrame([&] {
            const uint64_t n = machine.frame + 1; // (MAME counts the frame ending here as 1)
            if (autoSeed >= 0) {
                madeUp(n);
            }
            if (auto it = inputs.find(n); it != inputs.end()) {
                machine.service = it->second.service;
                machine.player1 = it->second.p1;
                machine.player2 = it->second.p2;
            }
            if (!frames.count(n) || folder == "-") {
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
            if (machine.HasVdp()) {
                // (System 18's VDP: as tools/mame_dump.lua writes MAME's)
                auto words = [](const uint16_t *from, size_t count) {
                    std::vector<uint8_t> bytes;
                    for (size_t i = 0; i < count; i++) {
                        bytes.push_back(static_cast<uint8_t>(from[i] >> 8));
                        bytes.push_back(static_cast<uint8_t>(from[i]));
                    }
                    return bytes;
                };
                uint16_t regs[0x20];
                for (int i = 0; i < 0x20; i++) {
                    regs[i] = machine.vdp.m_regs[i];
                }
                const std::pair<const char *, std::vector<uint8_t>> vdp[] = {
                    {"vdpvram", words(machine.vdp.m_vram, 0x8000)}, {"vdpcram", words(machine.vdp.m_cram, 0x40)},
                    {"vdpvsram", words(machine.vdp.m_vsram, 0x40)}, {"vdpregs", words(regs, 0x20)}};
                for (const auto &share : vdp) {
                    snprintf(name, sizeof name, "/%s_%06llu.bin", share.first, static_cast<unsigned long long>(n));
                    Save(folder + name, share.second);
                }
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
    if (stateTest >= 0 && pass == 0) {
        if (kept.empty()) {
            fprintf(stderr, "--state-test: frame %lld was never reached\n", stateTest);
            return 1;
        }
        const std::vector<uint8_t> first = whole();
        cps2recomp::Archive ar(kept, false);
        machine.Serialize(ar);
        if (!ar.Ok() || !ar.AtEnd()) {
            fprintf(stderr, "--state-test: the state did not read back\n");
            return 1;
        }
        // (the second pass ends where the first did; then compared)
        while (machine.frame < last) {
            machine.RunFrame();
        }
        const std::vector<uint8_t> second = whole();
        size_t at = 0;
        while (at < first.size() && at < second.size() && first[at] == second[at]) {
            at++;
        }
        if (first.size() == second.size() && at == first.size()) {
            fprintf(stderr, "state test: frame %lld to %llu again from the state: the same (%zu bytes)\n", stateTest,
                    static_cast<unsigned long long>(last), first.size());
        } else {
            fprintf(stderr, "state test: DIFFERENT at byte %zu of %zu\n", at, first.size());
            return 1;
        }
        break;
    }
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
    if (!entriesPath.empty()) {
        // (added to what the file has: one address a line, as tools/merge_entries.sh keeps them)
        std::vector<uint32_t> all = machine.cpu.newEntries;
        std::ifstream in(entriesPath);
        std::string line;
        while (std::getline(in, line)) {
            if (!line.empty() && line[0] != '#') {
                all.push_back(static_cast<uint32_t>(std::stoul(line, nullptr, 16)));
            }
        }
        std::sort(all.begin(), all.end());
        all.erase(std::unique(all.begin(), all.end()), all.end());
        FILE *f = fopen(entriesPath.c_str(), "w");
        if (!f) {
            fprintf(stderr, "cannot write %s\n", entriesPath.c_str());
            return 1;
        }
        fprintf(f, "# Places the game's code was seen to reach in ways the translator cannot follow\n");
        for (uint32_t address : all) {
            fprintf(f, "%06X\n", address);
        }
        fclose(f);
    }
    if (logOpenBus) {
        fprintf(stderr, "open bus read at:");
        for (uint32_t at : machine.openBusAt) {
            fprintf(stderr, " %06X", at);
        }
        fprintf(stderr, "\n");
    }
    fprintf(stderr, "%llu frames, pc %06X, %llu uPD7759 data requests\n", static_cast<unsigned long long>(machine.frame),
            machine.cpu.pc, static_cast<unsigned long long>(drqs));
    if (machine.mode != cps2recomp::M68K::Mode::Interpreter) {
        fprintf(stderr, "%llu instructions interpreted%s\n", static_cast<unsigned long long>(machine.cpu.interpreted),
                cps2recomp::HasNativeCode() ? "" : " (no translated code in this build)");
    }
#ifdef CPS2RECOMP_CHECK
    fprintf(stderr, "%llu translated blocks checked against the interpreter\n",
            static_cast<unsigned long long>(cps2recomp::BlocksChecked()));
#endif
    return 0;
}
