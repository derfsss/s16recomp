// SPDX-License-Identifier: GPL-3.0-only
// s16recomp: a game in a window (SDL3), with keyboard or gamepads, sound, the in-game menu, settings and save states.
//   s16recomp [<set>] [--rom <folder or archive>] [--settings <settings.ini>] [--saves <folder>] [--fullscreen] [--mute]
//             [--rom-set <set>] [--dsw1 XX] [--dsw2 XX] [--scale N] [--list-features] [--make-title-here] [--make-title <file.png>]
// The set's files: --rom's folder, .zip or .7z (MAME's merged set's too), else rom/<set>/ beside the program. A build
// with one game's translated code has that game's game.cfg and roms.txt built in; any other set's are read from games/.
// --settings: the game's settings (its features, the board's settings, the keys and buttons: the launcher's
// Controllers page writes them; recomp-common settings.h, bindings.h); none: settings.ini beside the program.
// --saves: where the save states, the last screen (picture.png, the launcher's Last screen) and screenshots go; none:
// saves/ beside the settings.
// --list-features: the features, for the launcher (settings.h's FeatureListText), and nothing else.
// --make-title-here: runs the game unseen to game.cfg's title_frame and writes its picture as side-art/title.png in the
// saves folder (with side-art.txt, its pixels' shape), where the launcher's Pictures > Title screen finds it (the Tools
// tab's Make title pictures), then quits: 0 done, 2 no title_frame. --make-title: the same, to the file named.
// While playing: Esc, F1 or Tab (or a gamepad's Guide, or Start and Back together) the menu; P (or the right stick's
// click) pause; F12 a screenshot; F2 the operator's test switch; F11 or Alt+Enter full screen.
#ifdef S16_GAME
#include "game_files.h" // (tools/gamecfg.py --embed: the game's game.cfg and roms.txt)
#endif
#include "../assets/icon/icon_png.h"
#include "../board/machine.h"
#include "../cpu/state.h"
#include "../recomp-common/icon.h"
#include "controls.h"
#include "../recomp-common/menu.h"
#include "../recomp-common/menu_sdl.h"
#include "../recomp-common/settings.h"
#include "../recomp-common/state_slots.h"
#include "../runtime/native.h"

#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>

#include <zlib.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <deque>
#include <filesystem>
#include <fstream>
#include <memory>
#include <sstream>
#include <string>
#include <vector>

#ifdef __amigaos4__
// (the stack AmigaOS starts the program with: translated routines call one another on it, up to 64 deep)
extern "C" const char __attribute__((used)) kStackCookie[] = "$STACK:1048576";
#endif

namespace {

// The board's frame: 400 pixels of 25.1748 MHz / 4 a line, 262 lines
constexpr double kFrameSeconds = 400.0 * 262.0 / (25174800.0 / 4.0);
constexpr uint32_t kStateVersion = 1;

// ---- the features (settings.h) ------------------------------------------------------------------------------

using recomp::FeatureInfo;
using recomp::kFeatureLauncher;
using recomp::kFeatureOwn;
using recomp::PadInput;
using s16::S16BindTable;
using namespace s16::actions;

// The port's own, in the order the launcher and the menu show them. Those marked kFeatureLauncher are on the
// launcher's Settings page as well as in the menu; Keyboard only and Right stick click are on its Controllers page
// (launcher/src/description.cpp's controller_features), as cps2recomp's.
std::vector<FeatureInfo> PortFeatures() {
    return {
        {"display_scaling", "Display", "Scaling",
         "How the picture fills the window. Fit: as large as it goes, in its shape. Whole pixels: the board's lines each the "
         "same number of the screen's, sharp, with a border. Stretch: the whole window.",
         kFeatureLauncher, {"Fit", "Whole pixels", "Stretch"}},
        {"display_shape", "Display", "Picture shape",
         "Arcade monitor: the picture as the board's 4:3 monitor showed it. Square pixels: each of the board's pixels as wide "
         "as it is high (a little narrower).",
         kFeatureLauncher, {"Arcade monitor", "Square pixels"}},
        {"display_scanlines", "Display", "Scanlines", "Darkens the gap between the board's lines, as a monitor's tube shows them.",
         0, {"Off", "Light", "Dark"}},
        {"display_smooth", "Display", "Smooth", "The picture smoothed as it is made larger, in place of the board's sharp pixels.", 0, {}},
        {"window_size", "Display", "Window size", "How large the window opens: the board's picture so many times over.",
         kFeatureLauncher, {"3x", "1x", "2x", "4x", "5x"}},
        {"fps_counter", "Display", "FPS counter", "The frames a second, in the top left corner.", 0, {}},
        {"keyboard_only", "Game", "Keyboard only",
         "For JoyToKey and other keyboard mappers. Ignore native gamepad buttons, sticks and shortcuts. Your keyboard bindings "
         "still work.",
         0, {}},
        {"right_stick_click", "Game", "Right stick click",
         "What a click of a gamepad's right stick does: pause the game, or nothing (P still pauses).", 0, {"Pause", "Nothing"}},
    };
}

// The board's settings that game.cfg declares (board_option_1 on), as cps2recomp's: choices of the board's DIP switches,
// on the Board page of the menu and the launcher. Each line is
//   name | title | bank:low-high | description | choice=value | choice=value ...
// (bank A dsw1, B dsw2; the bits low to high; each choice's value as the bits hold it). "As the board is set", the
// first choice, leaves the bits as game.cfg's dsw1 and dsw2 have them.
struct BoardOption {
    std::string name;
    int bank = 0, low = 0, high = 0;
    std::vector<uint8_t> values;
};

std::string Trimmed(const std::string &s) {
    const size_t a = s.find_first_not_of(" \t"), b = s.find_last_not_of(" \t");
    return a == std::string::npos ? "" : s.substr(a, b - a + 1);
}

bool ParseBoardOption(const std::string &line, BoardOption &option, FeatureInfo &feature) {
    std::vector<std::string> fields;
    for (size_t at = 0; at <= line.size();) {
        const size_t bar = std::min(line.find('|', at), line.size());
        fields.push_back(Trimmed(line.substr(at, bar - at)));
        at = bar + 1;
    }
    if (fields.size() < 5 || fields[0].empty()) {
        return false;
    }
    char bank = 0;
    if (sscanf(fields[2].c_str(), "%c:%d-%d", &bank, &option.low, &option.high) != 3) {
        if (sscanf(fields[2].c_str(), "%c:%d", &bank, &option.low) != 2) {
            return false;
        }
        option.high = option.low;
    }
    if ((bank != 'A' && bank != 'B') || option.low < 0 || option.high > 7 || option.low > option.high) {
        return false;
    }
    option.name = fields[0];
    option.bank = bank - 'A';
    feature = {fields[0], "Board", fields[1], fields[3], kFeatureOwn | kFeatureLauncher, {"As the board is set"}};
    for (size_t n = 4; n < fields.size(); n++) {
        const size_t eq = fields[n].rfind('=');
        if (eq == std::string::npos) {
            return false;
        }
        feature.choices.push_back(Trimmed(fields[n].substr(0, eq)));
        option.values.push_back(static_cast<uint8_t>(strtoul(fields[n].c_str() + eq + 1, nullptr, 10)));
    }
    return true;
}

} // namespace

namespace {

// ---- the program ------------------------------------------------------------------------------------------------

struct Options {
    std::string set, romPath, romSet, settingsPath, savesPath, makeTitle;
    bool makeTitleHere = false;
    int scale = 0, dsw1 = -1, dsw2 = -1;
    bool fullscreen = false, mute = false, listFeatures = false;
};

std::string ReadText(const std::string &path) {
    std::ifstream in(std::filesystem::u8path(path), std::ios::binary);
    std::ostringstream text;
    text << in.rdbuf();
    return text.str();
}

bool WriteBytes(const std::string &path, const std::vector<uint8_t> &data) {
    std::ofstream out(std::filesystem::u8path(path), std::ios::binary | std::ios::trunc);
    out.write(reinterpret_cast<const char *>(data.data()), static_cast<std::streamsize>(data.size()));
    return static_cast<bool>(out.flush());
}

// 0x00RRGGBB to 0xAABBGGRR (the menu's, and a PNG's RGBA32 in memory on a little-endian host)
inline uint32_t Abgr(uint32_t c) {
    return 0xFF000000u | ((c & 0xFF) << 16) | (c & 0xFF00) | ((c >> 16) & 0xFF);
}

class Game {
public:
    Game(Options o, std::map<std::string, std::string> cfg) : opt(std::move(o)), config(std::move(cfg)) {
        features = PortFeatures();
        for (int n = 1; n <= 32; n++) {
            auto it = config.find("board_option_" + std::to_string(n));
            if (it == config.end()) {
                continue;
            }
            BoardOption option;
            FeatureInfo feature;
            if (ParseBoardOption(it->second, option, feature)) {
                features.push_back(feature);
                board.push_back(option);
                boardFeature.push_back(features.size() - 1);
            } else {
                fprintf(stderr, "game.cfg: board_option_%d is not name | title | bank:bits | description | choice=value...\n", n);
            }
        }
    }

    Options opt;
    std::map<std::string, std::string> config;
    std::vector<FeatureInfo> features;
    std::vector<BoardOption> board;
    std::vector<size_t> boardFeature; // (each board option's place in `features`)

    std::string Config(const std::string &key, const std::string &otherwise = "") const {
        auto it = config.find(key);
        return it == config.end() ? otherwise : it->second;
    }

    // -- settings --
    std::unique_ptr<recomp::Ini> ini;
    std::vector<int> values;
    void LoadSettings() {
        ini = std::make_unique<recomp::Ini>(opt.settingsPath);
        ini->load();
        recomp::MigrateFeatures(*ini, features);
        values = recomp::FeatureValues(*ini, features);
    }
    int Value(const char *name) const {
        for (size_t i = 0; i < features.size(); i++) {
            if (features[i].name == name) {
                return values[i];
            }
        }
        return 0;
    }
    void SetValue(size_t i, int value) {
        recomp::SetFeature(*ini, features, i, value);
        ini->save();
        values = recomp::FeatureValues(*ini, features);
        if (std::find(boardFeature.begin(), boardFeature.end(), i) != boardFeature.end()) {
            ApplyBoard();
        }
    }

    // -- the board --
    std::unique_ptr<s16::Roms> roms;
    std::unique_ptr<s16::Machine> machine;
    // The DIP switches: game.cfg's (MAME's defaults), the command line's over them, the Board settings over those
    void ApplyBoard() {
        uint8_t dsw[2] = {static_cast<uint8_t>(std::stoul(Config("dsw1", "FF"), nullptr, 16)),
                          static_cast<uint8_t>(std::stoul(Config("dsw2", "FF"), nullptr, 16))};
        if (opt.dsw1 >= 0) dsw[0] = static_cast<uint8_t>(opt.dsw1);
        if (opt.dsw2 >= 0) dsw[1] = static_cast<uint8_t>(opt.dsw2);
        for (size_t n = 0; n < board.size(); n++) {
            const int choice = values[boardFeature[n]];
            const BoardOption &o = board[n];
            if (choice > 0 && choice <= static_cast<int>(o.values.size())) {
                const uint8_t mask = static_cast<uint8_t>(((1u << (o.high - o.low + 1)) - 1) << o.low);
                dsw[o.bank] = static_cast<uint8_t>((dsw[o.bank] & ~mask) | ((o.values[choice - 1] << o.low) & mask));
            }
        }
        machine->dsw1 = dsw[0];
        machine->dsw2 = dsw[1];
    }

    // -- the saves folder --
    std::string Saves() const {
        return opt.savesPath.empty() ? "" : opt.savesPath + "/";
    }
    std::string StatePath(int slot) const {
        return Saves() + "state" + std::to_string(slot) + ".bin";
    }

    // -- the picture as shown: turned upright for a monitor on its side --
    int rotate = 0;
    uint8_t coinBits[2] = {0x01, 0x02}; // (game.cfg's coin_bits: the SERVICE port's coin bits for each player)
    bool Turned() const {
        return rotate == 90 || rotate == 270;
    }
    int ShownW() const {
        return Turned() ? s16::Video::kHeight : s16::Video::kWidth;
    }
    int ShownH() const {
        return Turned() ? s16::Video::kWidth : s16::Video::kHeight;
    }
    // The last frame, turned (`abgr`: in the menu's order; else 0x00RRGGBB)
    void Shown(std::vector<uint32_t> &out, bool abgr) const {
        const int w = s16::Video::kWidth, h = s16::Video::kHeight;
        out.resize(static_cast<size_t>(w) * h);
        const std::vector<uint32_t> &in = machine->picture;
        for (int y = 0; y < h; y++) {
            for (int x = 0; x < w; x++) {
                int tx = x, ty = y;
                if (rotate == 270) {
                    tx = y;
                    ty = w - 1 - x;
                } else if (rotate == 90) {
                    tx = h - 1 - y;
                    ty = x;
                }
                const uint32_t c = in[static_cast<size_t>(y) * w + x];
                out[static_cast<size_t>(ty) * ShownW() + tx] = abgr ? Abgr(c) : c;
            }
        }
    }
    bool WritePng(const std::string &path) const {
        std::vector<uint32_t> shown;
        Shown(shown, true);
        SDL_Surface *surface = SDL_CreateSurfaceFrom(ShownW(), ShownH(), SDL_PIXELFORMAT_ABGR8888, shown.data(), ShownW() * 4);
        const bool good = surface && SDL_SavePNG(surface, path.c_str());
        SDL_DestroySurface(surface);
        return good;
    }

    // -- save states --
    bool SaveState(int slot, std::string &said) {
        std::vector<uint8_t> data;
        cps2recomp::Archive ar(data, true);
        ar.Mark(0x53313652); // "S16R"
        uint32_t version = kStateVersion;
        ar.Pod(version);
        machine->Serialize(ar);
        uLongf packed = compressBound(static_cast<uLong>(data.size()));
        std::vector<uint8_t> out(16 + packed);
        memcpy(out.data(), "S16STATE", 8);
        const uint64_t raw = data.size();
        memcpy(out.data() + 8, &raw, 8);
        if (compress2(out.data() + 16, &packed, data.data(), static_cast<uLong>(data.size()), Z_BEST_SPEED) != Z_OK) {
            said = "STATE NOT SAVED";
            return false;
        }
        out.resize(16 + packed);
        SDL_CreateDirectory(opt.savesPath.c_str());
        if (!WriteBytes(StatePath(slot), out)) {
            said = "STATE NOT SAVED";
            return false;
        }
        std::vector<uint32_t> shown;
        Shown(shown, true);
        recomp::slots::Write(StatePath(slot), "", shown.data(), ShownW(), ShownH(), ShownW(), recomp::slots::Pixels::Abgr);
        said = "STATE " + std::to_string(slot) + " SAVED";
        return true;
    }
    bool LoadState(int slot, std::string &said) {
        const std::string text = ReadText(StatePath(slot));
        std::vector<uint8_t> data;
        uint64_t raw = 0;
        if (text.size() < 16 || memcmp(text.data(), "S16STATE", 8) != 0 || (memcpy(&raw, text.data() + 8, 8), raw > (64u << 20))) {
            said = text.empty() ? "SLOT " + std::to_string(slot) + " IS EMPTY" : "NOT A STATE";
            return false;
        }
        data.resize(static_cast<size_t>(raw));
        uLongf size = static_cast<uLongf>(raw);
        if (uncompress(data.data(), &size, reinterpret_cast<const Bytef *>(text.data() + 16), static_cast<uLong>(text.size() - 16)) != Z_OK ||
            size != raw) {
            said = "NOT A STATE";
            return false;
        }
        // (read into a copy first: a state that does not fit leaves the game as it was)
        std::vector<uint8_t> before;
        {
            cps2recomp::Archive keep(before, true);
            machine->Serialize(keep);
        }
        cps2recomp::Archive ar(data, false);
        ar.Mark(0x53313652);
        uint32_t version = 0;
        ar.Pod(version);
        ar.Check(version == kStateVersion);
        if (ar.Ok()) {
            machine->Serialize(ar);
        }
        if (!ar.Ok() || !ar.AtEnd()) {
            cps2recomp::Archive back(before, false);
            machine->Serialize(back);
            said = "THAT STATE IS ANOTHER BUILD'S";
            return false;
        }
        said = "STATE " + std::to_string(slot) + " LOADED";
        return true;
    }
};

// Where the picture goes in the window: Fit, Whole pixels or Stretch; the arcade monitor's 4:3 or square pixels
SDL_FRect PictureRect(const Game &g, int winW, int winH) {
    const int scaling = g.Value("display_scaling"), shape = g.Value("display_shape");
    const float w = static_cast<float>(g.ShownW()), h = static_cast<float>(g.ShownH());
    // (the picture's shape: the monitor's 4:3, on its side 3:4; or its pixels square)
    const float aspect = shape == 1 ? w / h : (g.Turned() ? 3.0f / 4.0f : 4.0f / 3.0f);
    if (scaling == 2) {
        return {0, 0, static_cast<float>(winW), static_cast<float>(winH)};
    }
    float outH = std::min(static_cast<float>(winH), winW / aspect);
    if (scaling == 1) {
        // (whole pixels: the lines each the same number of the screen's; across, the board's pixels too where they are
        // square, else the shape kept)
        const float lines = g.Turned() ? w : h;
        const float along = g.Turned() ? outH * aspect : outH;
        const float times = std::max(1.0f, std::floor(along / lines));
        outH = g.Turned() ? std::floor(times * lines / aspect) : times * lines;
        if (shape == 1) {
            outH = std::max(1.0f, std::floor(std::min(winW / w, winH / h))) * h;
        }
    }
    const float outW = std::round(outH * aspect);
    return {std::floor((winW - outW) / 2), std::floor((winH - outH) / 2), outW, std::round(outH)};
}

// The menu: its pages and rows (menu.h): the bar's Save, Load, Slot, Reset, Mute and Quit; the tabs Display, Board and Game
recomp::MenuConfig MenuOf(Game &g, bool &muted) {
    recomp::MenuConfig c;
    for (const FeatureInfo &f : g.features) {
        c.features.push_back({f.category, f.title, f.description, f.choices});
    }
    c.value = [&g](size_t i) { return g.values[i]; };
    c.setValue = [&g](size_t i, int v) { g.SetValue(i, v); };
    c.defaultValue = [](size_t) { return 0; };
    c.tabs = {{"Display", {"Display"}}, {"Board", {"Board"}},
              {"Game", {"Game"}, {recomp::MenuRow(recomp::MenuRow::Speed), recomp::MenuRow(recomp::MenuRow::ResetOptions)}}};
    c.bar = {recomp::MenuRow(recomp::MenuRow::Save), recomp::MenuRow(recomp::MenuRow::Load), recomp::MenuRow(recomp::MenuRow::Slot),
             recomp::MenuRow(recomp::MenuRow::Reset), recomp::MenuRow(recomp::MenuRow::Mute), recomp::MenuRow(recomp::MenuRow::Quit)};
    c.speeds = {"Half", "Three quarters", "Full", "One and a half", "Double"};
    c.normalSpeed = 2;
    c.speedDescription = "How fast the game runs: slower to practise a hard part, faster to get past the attract mode.";
    c.muted = [&muted] { return muted; };
    c.setMuted = [&muted](bool m) { muted = m; };
    c.confirmName = recomp::sdl::kConfirmName;
    c.closeName = recomp::sdl::kCloseName;
    c.tabsName = recomp::sdl::kTabsName;
    c.backName = recomp::sdl::kBackName;
    c.slots = 9;
    c.slotInfo = [&g](int slot) { return recomp::slots::Read(g.StatePath(slot)); };
    c.icon = recomp::sdl::MenuIconOf(kIconPng, kIconPngSize);
    return c;
}

// The tick a note stays on the screen
constexpr Uint64 kNoteNs = 2000000000ull;

int Run(Game &g) {
    Options &opt = g.opt;
    s16::Machine &machine = *g.machine;
    // (translated code when this build has the game's, and game.cfg says where the program is: else the interpreter)
    const std::string programMap = g.Config("program_map");
#ifdef S16_GAME
    const bool ours = opt.set == S16_GAME; // (a build with one game's translated code runs no other set's with it)
#else
    const bool ours = false;
#endif
    if (!programMap.empty() && machine.SetProgramMap(programMap) && cps2recomp::HasNativeCode() && ours) {
        machine.mode = cps2recomp::M68K::Mode::Native;
    }
    g.ApplyBoard();
    machine.extra8255 = g.roms->SetConfig("extra_8255") == "yes";
    if (opt.makeTitleHere || !opt.makeTitle.empty()) {
        // (the title frames were found with game.cfg's switches, not the player's Board settings)
        machine.dsw1 = static_cast<uint8_t>(std::stoul(g.Config("dsw1", "FF"), nullptr, 16));
        machine.dsw2 = static_cast<uint8_t>(std::stoul(g.Config("dsw2", "FF"), nullptr, 16));
    }
    fprintf(stderr, "board switches: dsw1 %02X dsw2 %02X\n", machine.dsw1, machine.dsw2);
    machine.Reset();
    machine.sound.drq = [&machine] { machine.soundCpu.Nmi(); };
    g.rotate = atoi(g.Config("rotate", "0").c_str());
    {
        unsigned p1 = 0x01, p2 = 0x02;
        if (sscanf(g.roms->SetConfig("coin_bits", "01 02").c_str(), "%x %x", &p1, &p2) == 2) {
            g.coinBits[0] = static_cast<uint8_t>(p1);
            g.coinBits[1] = static_cast<uint8_t>(p2);
        }
    }

    // The title picture (the Tools tab's Make title pictures): unseen, to the frame game.cfg names, then written
    if (opt.makeTitleHere) {
        const std::string folder = g.Saves() + "side-art/";
        SDL_CreateDirectory(folder.c_str());
        opt.makeTitle = folder + "title.png";
        // (its pixels' shape, for the Library's tile: the monitor's 4:3, or 3:4 on its side, over the picture's own)
        std::ofstream shape(std::filesystem::u8path(folder + "side-art.txt"), std::ios::trunc);
        shape << "title.png " << (g.Turned() ? (3.0 / 4.0) / (224.0 / 320.0) : (4.0 / 3.0) / (320.0 / 224.0)) << "\n";
    }
    if (!opt.makeTitle.empty()) {
        const uint64_t at = strtoull(g.Config("title_frame", "0").c_str(), nullptr, 10);
        if (!at) {
            fprintf(stderr, "game.cfg has no title_frame\n");
            return 2;
        }
        while (machine.frame < at) {
            machine.RunFrame();
            machine.sound.audio.clear();
        }
        if (!SDL_Init(0) || !g.WritePng(opt.makeTitle)) {
            fprintf(stderr, "could not write %s\n", opt.makeTitle.c_str());
            return 1;
        }
        SDL_Quit();
        return 0;
    }

    if (!SDL_Init(SDL_INIT_VIDEO | SDL_INIT_AUDIO | SDL_INIT_GAMEPAD)) {
        fprintf(stderr, "SDL_Init: %s\n", SDL_GetError());
        return 1;
    }
    const std::string title = g.Config("name", opt.set);
    static const int kSizes[] = {3, 1, 2, 4, 5};
    const int scale = opt.scale > 0 ? opt.scale : kSizes[std::clamp(g.Value("window_size"), 0, 4)];
    SDL_Window *window = nullptr;
    SDL_Renderer *renderer = nullptr;
    // (the window as the picture's shape makes it: the monitor's 4:3 unless square pixels)
    const SDL_FRect first = PictureRect(g, g.ShownW() * scale * 2, g.ShownH() * scale);
    const int winW = static_cast<int>(first.w), winH = g.ShownH() * scale;
    if (!SDL_CreateWindowAndRenderer(title.c_str(), winW, winH, SDL_WINDOW_RESIZABLE | (opt.fullscreen ? SDL_WINDOW_FULLSCREEN : 0),
                                     &window, &renderer)) {
        fprintf(stderr, "SDL_CreateWindowAndRenderer: %s\n", SDL_GetError());
        return 1;
    }
    recomp::sdl::SetWindowIcon(window, kIconPng, kIconPngSize);
    SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);
    SDL_Texture *texture =
        SDL_CreateTexture(renderer, SDL_PIXELFORMAT_ABGR8888, SDL_TEXTUREACCESS_STREAMING, g.ShownW(), g.ShownH());
    // (the menu: drawn over the picture made twice as large, for its letters)
    const int menuW = g.ShownW() * 2, menuH = g.ShownH() * 2;
    SDL_Texture *menuTexture = SDL_CreateTexture(renderer, SDL_PIXELFORMAT_ABGR8888, SDL_TEXTUREACCESS_STREAMING, menuW, menuH);
    SDL_SetTextureScaleMode(menuTexture, SDL_SCALEMODE_LINEAR);

    const SDL_AudioSpec spec{SDL_AUDIO_S16, 1, static_cast<int>(s16::Sound::kSampleRate)};
    // (--mute, the launcher's Muted: the menu's Mute on at the start, which the menu can switch off)
    SDL_AudioStream *audio = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &spec, nullptr, nullptr);
    if (audio) {
        SDL_ResumeAudioStreamDevice(audio);
    } else {
        fprintf(stderr, "no sound: %s\n", SDL_GetError());
    }
    bool muted = opt.mute; // (the menu's Mute)

    const recomp::BindTable &table = S16BindTable();
    const recomp::Bindings bindings = recomp::LoadBindings(opt.settingsPath, table);
    const recomp::PadChoices padChoices = recomp::LoadPadChoices(opt.settingsPath);
    std::vector<SDL_Gamepad *> open; // (in the order they were connected)
    SDL_Gamepad *pads[recomp::kBindMaxPlayers] = {};
    auto assign = [&] { recomp::AssignPads(padChoices, open.data(), static_cast<int>(open.size()), 2, pads); };

    recomp::Menu menu;
    menu.Configure(MenuOf(g, muted));
    recomp::MenuRepeat repeat;
    recomp::sdl::MenuChord chord;
    recomp::QuitPress menuPress, quitPress;
    recomp::StatePresses statePresses;
    std::vector<uint32_t> shown, canvas(static_cast<size_t>(menuW) * menuH);

    std::string note;
    Uint64 noteUntil = 0;
    auto say = [&](const std::string &text) {
        note = text;
        noteUntil = SDL_GetTicksNS() + kNoteNs;
    };

    Uint64 next = SDL_GetTicksNS();
    bool running = true, paused = false;
    Uint64 busyNs = 0, fpsFrom = SDL_GetTicksNS();
    int fpsFrames = 0;
    float fps = 0;
    while (running) {
        const bool keyboardOnly = g.Value("keyboard_only") != 0;
        SDL_Event e;
        bool menuToggle = false;
        while (SDL_PollEvent(&e)) {
            if (e.type == SDL_EVENT_QUIT) {
                running = false;
            } else if (e.type == SDL_EVENT_KEY_DOWN && !e.key.repeat) {
                const SDL_Scancode k = e.key.scancode;
                if (!menu.IsOpen() && recomp::sdl::EscQuits(k)) {
                    running = false;
                } else if (recomp::sdl::MenuKey(k, false) || k == SDL_SCANCODE_ESCAPE || k == SDL_SCANCODE_F1) {
                    menuToggle = true;
                } else if (k == SDL_SCANCODE_F11 || (k == SDL_SCANCODE_RETURN && (SDL_GetModState() & SDL_KMOD_ALT))) {
                    SDL_SetWindowFullscreen(window, !(SDL_GetWindowFlags(window) & SDL_WINDOW_FULLSCREEN));
                } else if (k == SDL_SCANCODE_P && !menu.IsOpen()) {
                    paused = !paused;
                } else if (k == SDL_SCANCODE_F12) {
                    const std::string folder = g.Saves() + "screenshots/";
                    SDL_CreateDirectory(folder.c_str());
                    char stamp[32] = "";
                    const std::time_t now = std::time(nullptr);
                    if (const std::tm *local = std::localtime(&now)) {
                        std::strftime(stamp, sizeof stamp, "%Y-%m-%d %H.%M.%S", local);
                    }
                    const std::string name = opt.set + " " + stamp + ".png";
                    say(g.WritePng(folder + name) ? "SCREENSHOT SAVED  screenshots/" + name : "SCREENSHOT NOT SAVED");
                }
            } else if (e.type == SDL_EVENT_GAMEPAD_ADDED) {
                if (SDL_Gamepad *pad = SDL_OpenGamepad(e.gdevice.which)) {
                    open.push_back(pad);
                    assign();
                }
            } else if (e.type == SDL_EVENT_GAMEPAD_REMOVED) {
                for (size_t i = 0; i < open.size(); i++) {
                    if (SDL_GetGamepadID(open[i]) == e.gdevice.which) {
                        SDL_CloseGamepad(open[i]);
                        open.erase(open.begin() + static_cast<long>(i));
                        break;
                    }
                }
                assign();
            } else if (e.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN && !keyboardOnly) {
                const SDL_GamepadButton b = static_cast<SDL_GamepadButton>(e.gbutton.button);
                if (recomp::sdl::MenuButton(b)) {
                    menuToggle = true;
                } else if (b == SDL_GAMEPAD_BUTTON_RIGHT_STICK && g.Value("right_stick_click") == 0 && !menu.IsOpen()) {
                    paused = !paused;
                }
            } else if (menu.IsOpen()) {
                // (the mouse, over the menu's picture where it is in the window)
                int w = 0, h = 0;
                SDL_GetWindowSizeInPixels(window, &w, &h);
                const SDL_FRect r = PictureRect(g, w, h);
                recomp::sdl::MenuPlace place;
                place.x = r.x;
                place.y = r.y;
                place.w = r.w;
                place.h = r.h;
                place.width = menuW;
                place.height = menuH;
                recomp::Menu::Chosen chosen;
                if (recomp::sdl::MouseEvent(e, window, place, menu, chosen) && chosen.kind == recomp::Menu::Chosen::Quit) {
                    running = false;
                }
            }
        }
        const bool *keys = SDL_GetKeyboardState(nullptr);
        int keyCount = 0;
        SDL_GetKeyboardState(&keyCount);
        SDL_Gamepad *const *playPads = keyboardOnly ? nullptr : pads;
        if (menuPress.Step(recomp::MenuActionHeld(bindings, table, keys, keyCount, playPads)) ||
            (!keyboardOnly && chord.Step(open.data(), static_cast<int>(open.size())))) {
            menuToggle = true;
        }
        if (quitPress.Step(recomp::QuitHeld(bindings, table, keys, keyCount, playPads))) {
            running = false;
        }
        if (menuToggle) {
            if (menu.IsOpen()) {
                menu.Close();
            } else {
                menu.Configure(MenuOf(g, muted));
                menu.Open();
                repeat = {};
            }
        }

        // The keys and buttons that save and load states without the menu
        const unsigned states = statePresses.Step(bindings, table, keys, keyCount, playPads);
        if (!menu.IsOpen() && states) {
            std::string said;
            if (states & recomp::kStateSave) {
                g.SaveState(menu.Slot(), said);
                menu.ForgetSlots();
            } else if (states & recomp::kStateLoad) {
                g.LoadState(menu.Slot(), said);
            } else {
                menu.SetSlot(menu.Slot() + (states & recomp::kStateSlotNext ? 1 : -1));
                said = menu.SlotLine(menu.Slot());
            }
            say(said);
        }

        if (menu.IsOpen()) {
            const unsigned held = recomp::sdl::MenuHeld(keys, keyboardOnly ? nullptr : open.data(), static_cast<int>(open.size()));
            const recomp::Menu::Chosen chosen = menu.Buttons(repeat.Step(held));
            std::string said;
            switch (chosen.kind) {
            case recomp::Menu::Chosen::Save:
                if (g.SaveState(menu.Slot(), said)) {
                    menu.ForgetSlots();
                    menu.Close();
                }
                say(said);
                break;
            case recomp::Menu::Chosen::Load:
                if (g.LoadState(menu.Slot(), said)) {
                    menu.Close();
                }
                say(said);
                break;
            case recomp::Menu::Chosen::Reset:
                g.ApplyBoard();
                machine.Reset();
                menu.Close();
                say("RESET");
                break;
            case recomp::Menu::Chosen::ResetOptions:
                // (every option back as it first was: the preset's again)
                recomp::SetPreset(*g.ini, g.features, recomp::Preset(*g.ini) == "custom" ? "pure" : recomp::Preset(*g.ini));
                g.ini->save();
                g.values = recomp::FeatureValues(*g.ini, g.features);
                g.ApplyBoard();
                break;
            case recomp::Menu::Chosen::Quit:
                running = false;
                break;
            default:
                break;
            }
        } else if (!paused) {
            // The players' controls, by their bindings; a gamepad's left stick moves its player too
            uint8_t players[2] = {0xFF, 0xFF};
            uint8_t service = 0xFF;
            static const uint8_t kBits16[kPlayActions] = {0x20, 0x10, 0x80, 0x40, 0x02, 0x04, 0x01, 0x08, 0, 0};
            static const uint8_t kBits18[kPlayActions] = {0x20, 0x10, 0x80, 0x40, 0x01, 0x02, 0x04, 0x08, 0, 0};
            const uint8_t *kBits = machine.PlayerButtonsInOrder() ? kBits18 : kBits16;
            for (int p = 0; p < 2; p++) {
                bool held[kPlayActions] = {};
                for (int a = 0; a < kPlayActions; a++) {
                    const SDL_Scancode key = bindings.key[p][a];
                    held[a] = key != SDL_SCANCODE_UNKNOWN && key < keyCount && keys[key];
                    SDL_Gamepad *pad = playPads ? playPads[p] : nullptr;
                    const PadInput in = bindings.pad[p][a];
                    if (pad && ((in.button >= 0 && SDL_GetGamepadButton(pad, static_cast<SDL_GamepadButton>(in.button))) ||
                                (in.axis >= 0 && SDL_GetGamepadAxis(pad, static_cast<SDL_GamepadAxis>(in.axis)) > recomp::kTriggerPressed))) {
                        held[a] = true;
                    }
                }
                if (SDL_Gamepad *pad = playPads ? playPads[p] : nullptr) {
                    constexpr Sint16 kDead = 12000;
                    const Sint16 x = SDL_GetGamepadAxis(pad, SDL_GAMEPAD_AXIS_LEFTX), y = SDL_GetGamepadAxis(pad, SDL_GAMEPAD_AXIS_LEFTY);
                    held[kUp] |= y < -kDead;
                    held[kDown] |= y > kDead;
                    held[kLeft] |= x < -kDead;
                    held[kRight] |= x > kDead;
                }
                // (not both ways at once)
                if (held[kUp] && held[kDown]) held[kUp] = held[kDown] = false;
                if (held[kLeft] && held[kRight]) held[kLeft] = held[kRight] = false;
                for (int a = 0; a < kCoin; a++) {
                    if (held[a]) players[p] &= static_cast<uint8_t>(~kBits[a]);
                }
                // (SERVICE: 01 coin 1 (or game.cfg's coin_bits), 02 coin 2, 10 start 1, 20 start 2)
                if (held[kCoin]) service &= static_cast<uint8_t>(~g.coinBits[p]);
                if (held[kStart]) service &= static_cast<uint8_t>(~(p ? 0x20 : 0x10));
            }
            if (keys[SDL_SCANCODE_F2]) {
                service &= ~0x04; // (the test switch)
            }
            machine.service = service;
            machine.player1 = players[0];
            machine.player2 = players[1];
            const Uint64 started = SDL_GetTicksNS();
            machine.RunFrame();
            busyNs += SDL_GetTicksNS() - started;
            fpsFrames++;
        }

        // The picture
        int w = 0, h = 0;
        SDL_GetWindowSizeInPixels(window, &w, &h);
        const SDL_FRect r = PictureRect(g, w, h);
        g.Shown(shown, true);
        SDL_SetRenderDrawColor(renderer, 0, 0, 0, 255);
        SDL_RenderClear(renderer);
        if (menu.IsOpen()) {
            for (int y = 0; y < menuH; y++) {
                for (int x = 0; x < menuW; x++) {
                    canvas[static_cast<size_t>(y) * menuW + x] = shown[static_cast<size_t>(y / 2) * g.ShownW() + x / 2];
                }
            }
            menu.Draw(canvas.data(), menuW, menuH);
            SDL_UpdateTexture(menuTexture, nullptr, canvas.data(), menuW * 4);
            SDL_RenderTexture(renderer, menuTexture, nullptr, &r);
        } else {
            SDL_SetTextureScaleMode(texture, g.Value("display_smooth") ? SDL_SCALEMODE_LINEAR : SDL_SCALEMODE_PIXELART);
            SDL_UpdateTexture(texture, nullptr, shown.data(), g.ShownW() * 4);
            SDL_RenderTexture(renderer, texture, nullptr, &r);
            // (scanlines: the lower part of each of the board's lines darkened; across a monitor on its side)
            if (const int lines = g.Value("display_scanlines")) {
                SDL_SetRenderDrawColor(renderer, 0, 0, 0, lines == 1 ? 70 : 140);
                const int count = s16::Video::kHeight;
                std::vector<SDL_FRect> rects(static_cast<size_t>(count));
                for (int n = 0; n < count; n++) {
                    if (g.Turned()) {
                        const float each = r.w / count;
                        rects[static_cast<size_t>(n)] = {r.x + n * each + each * 0.5f, r.y, each * 0.5f, r.h};
                    } else {
                        const float each = r.h / count;
                        rects[static_cast<size_t>(n)] = {r.x, r.y + n * each + each * 0.5f, r.w, each * 0.5f};
                    }
                }
                SDL_RenderFillRects(renderer, rects.data(), count);
            }
        }
        const Uint64 now = SDL_GetTicksNS();
        SDL_SetRenderDrawColor(renderer, 255, 255, 255, 255);
        if (g.Value("fps_counter") && !menu.IsOpen()) {
            if (now - fpsFrom >= 1000000000ull) {
                fps = static_cast<float>(fpsFrames * 1e9 / static_cast<double>(now - fpsFrom));
                fpsFrom = now;
                fpsFrames = 0;
            }
            char text[32];
            snprintf(text, sizeof text, "%.1f FPS", fps);
            SDL_RenderDebugText(renderer, r.x + 4, r.y + 4, text);
        }
        if (paused && !menu.IsOpen()) {
            SDL_RenderDebugText(renderer, r.x + r.w / 2 - 24, r.y + r.h / 2 - 4, "PAUSED");
        }
        if (now < noteUntil && !menu.IsOpen()) {
            SDL_RenderDebugText(renderer, r.x + 4, r.y + r.h - 12, note.c_str());
        }
        SDL_RenderPresent(renderer);

        if (audio) {
            std::vector<int16_t> &samples = machine.sound.audio;
            // (if the device has fallen far behind, drop what it has not played rather than lag further)
            if (SDL_GetAudioStreamQueued(audio) > static_cast<int>(s16::Sound::kSampleRate / 5 * 2)) {
                SDL_ClearAudioStream(audio);
            }
            if (!muted && !menu.IsOpen() && !paused) {
                SDL_PutAudioStreamData(audio, samples.data(), static_cast<int>(samples.size() * 2));
            }
        }
        machine.sound.audio.clear();

        // The pace: the board's frame, at the menu's speed
        static const double kSpeeds[] = {0.5, 0.75, 1.0, 1.5, 2.0};
        const double speed = kSpeeds[std::clamp(menu.Speed(), 0, 4)];
        const Uint64 frameNs = static_cast<Uint64>(kFrameSeconds * 1e9 / speed);
        next += frameNs;
        const Uint64 after = SDL_GetTicksNS();
        if (next > after) {
            SDL_DelayPrecise(next - after);
        } else if (after - next > frameNs * 4) {
            next = after; // (far behind: start counting again rather than run fast to catch up)
        }
    }
    // (the last screen, for the launcher's Library: picture.png in the saves folder)
    if (!opt.savesPath.empty() && machine.frame > 0) {
        SDL_CreateDirectory(opt.savesPath.c_str());
        g.WritePng(g.Saves() + "picture.png");
    }
    for (SDL_Gamepad *pad : open) {
        SDL_CloseGamepad(pad);
    }
    if (audio) {
        SDL_DestroyAudioStream(audio);
    }
    SDL_DestroyTexture(menuTexture);
    SDL_DestroyTexture(texture);
    SDL_DestroyRenderer(renderer);
    SDL_DestroyWindow(window);
    if (machine.frame) {
        printf("%s: %llu frames, %.2f ms a frame on average (the board's frame is %.2f ms)%s\n", opt.set.c_str(),
               static_cast<unsigned long long>(machine.frame), busyNs / 1e6 / static_cast<double>(machine.frame),
               kFrameSeconds * 1000.0, machine.mode == cps2recomp::M68K::Mode::Native ? ", translated" : ", interpreted");
    }
    SDL_Quit();
    return 0;
}

} // namespace

int main(int argc, char **argv) {
    Options opt;
#ifdef S16_GAME
    opt.set = S16_GAME; // (the game whose translated code this build has)
#else
    opt.set = "shinobi5";
#endif
    for (int i = 1; i < argc; i++) {
        const auto arg = [&](const char *name) { return !strcmp(argv[i], name) && i + 1 < argc; };
        if (arg("--dsw1")) {
            opt.dsw1 = static_cast<int>(strtoul(argv[++i], nullptr, 16));
        } else if (arg("--dsw2")) {
            opt.dsw2 = static_cast<int>(strtoul(argv[++i], nullptr, 16));
        } else if (arg("--scale")) {
            opt.scale = atoi(argv[++i]);
        } else if (arg("--rom-set")) {
            opt.romSet = argv[++i]; // (one of game.cfg's other_set, or the game's own: the launcher's choice)
        } else if (arg("--rom")) {
            opt.romPath = argv[++i];
        } else if (arg("--settings")) {
            opt.settingsPath = argv[++i];
        } else if (arg("--saves")) {
            opt.savesPath = argv[++i];
        } else if (!strcmp(argv[i], "--make-title-here")) {
            opt.makeTitleHere = true;
        } else if (arg("--make-title")) {
            opt.makeTitle = argv[++i];
        } else if (!strcmp(argv[i], "--fullscreen")) {
            opt.fullscreen = true;
        } else if (!strcmp(argv[i], "--mute")) {
            opt.mute = true;
        } else if (!strcmp(argv[i], "--list-features")) {
            opt.listFeatures = true;
        } else if (argv[i][0] != '-') {
            opt.set = argv[i];
        }
    }

    // (games/ and rom/ are beside the program, wherever it is: SDL's base path, PROGDIR: on AmigaOS; else, as when it
    // is run from the source tree's build folder, the current folder's)
    const char *basePath = SDL_GetBasePath();
    std::string base = basePath ? basePath : "";
    if (!std::ifstream(base + "games/" + opt.set + "/game.cfg") && !SDL_GetPathInfo((base + "rom").c_str(), nullptr)) {
        base.clear();
    }
    // game.cfg: built in for its own game, else games/<set>/game.cfg
    std::string cfgText, listText;
#ifdef S16_GAME
    if (opt.set == S16_GAME) {
        cfgText = kGameCfg;
        listText = kRomsTxt;
    }
#endif
    if (cfgText.empty()) {
        cfgText = ReadText(base + "games/" + opt.set + "/game.cfg");
        listText = ReadText(base + "games/" + opt.set + "/roms.txt");
    }
    std::map<std::string, std::string> cfg;
    s16::ParseConfig(cfgText, cfg);
    Game g(opt, cfg);
    if (opt.listFeatures) {
        fputs(recomp::FeatureListText(g.features).c_str(), stdout);
        return 0;
    }
    if (cfgText.empty()) {
        fprintf(stderr, "no games/%s/game.cfg\n", opt.set.c_str());
        return 1;
    }
    if (g.opt.settingsPath.empty()) {
        g.opt.settingsPath = base + "settings.ini";
    }
    if (g.opt.savesPath.empty()) {
        const std::filesystem::path settings = std::filesystem::u8path(g.opt.settingsPath);
        const std::filesystem::path saves = settings.parent_path() / "saves";
        const auto text = saves.u8string();
        g.opt.savesPath.assign(text.begin(), text.end());
        if (settings.parent_path().empty()) {
            g.opt.savesPath = "saves";
        }
    }
    g.LoadSettings();

    g.roms = std::make_unique<s16::Roms>();
    const std::string romFrom = opt.romPath.empty() ? base + "rom/" + opt.set : opt.romPath;
    g.roms->only = opt.romSet;
    if (!s16::LoadRomsFrom(cfgText, listText, romFrom, opt.set, *g.roms)) {
        return 1;
    }
    s16::Machine::RomBoard board;
    if (!s16::Machine::ParseRomBoard(g.roms->Config("rom_board"), board)) {
        fprintf(stderr, "games/%s/game.cfg: rom_board %s is not one this board knows\n", opt.set.c_str(), g.roms->Config("rom_board").c_str());
        return 1;
    }
    // (on the heap: it is large, and AmigaOS gives a program a small stack)
    g.machine = std::make_unique<s16::Machine>(*g.roms, board);
    return Run(g);
}
