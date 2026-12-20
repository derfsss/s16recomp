// SPDX-License-Identifier: GPL-3.0-only
// What s16recomp tells the shared launcher (recomp-common/launcher/src/launcher.h): its games, from the table
// tools/gamecfg.py writes (games.h), each game's ROM set checked against the files of its games/<set>/roms.txt, where
// a player's folder of sets may have it, and how its program is started. The sets are only ever read.
#include "launcher.h"

#include "../../assets/icon/icon_png.h"
#include "../../port/controls.h"

#include "archive.h"

#include <zlib.h>

#include <cstdint>
#include <cstdio>
#include <fstream>
#include <map>
#include <string>
#include <vector>

namespace {

struct RomFile {
    uint32_t crc;
    uint32_t size;
    const char *name;
};

struct GameInfo {
    const char *id;   // the set, and its program's name
    const char *name; // as the player reads it
    const char *released;
    const char *maker;
    const char *rom_name;    // MAME's name of the set
    const char *zip;         // the merged set's archive it is in (its parent's), as MAME keeps them
    const char *orientation; // "Tate" or "Yoko"
    const char *genre;       // for the Library's Genre filter, or ""
    const char *cover;       // its cover's name at Collection::covers_url (several apart by "||"), or "": none
    const char *logo;        // its logo's name at Collection::logos_url, the same way, or ""
    const RomFile *files;
    size_t count;
};

} // namespace

#include "games.h"

namespace {

// A folder's file's CRC32, or false if it can't be read
bool FileCrc(const std::filesystem::path &path, uint32_t &crc, uint64_t &size) {
    std::ifstream in(path, std::ios::binary);
    if (!in) {
        return false;
    }
    uLong value = crc32(0L, Z_NULL, 0);
    size = 0;
    std::vector<char> buffer(1 << 16);
    while (in) {
        in.read(buffer.data(), static_cast<std::streamsize>(buffer.size()));
        const std::streamsize got = in.gcount();
        if (got <= 0) {
            break;
        }
        value = crc32(value, reinterpret_cast<const Bytef *>(buffer.data()), static_cast<uInt>(got));
        size += static_cast<uint64_t>(got);
    }
    crc = static_cast<uint32_t>(value);
    return true;
}

// The set at `path` (an archive: each file found by its CRC32, so the merged set's archive does too; or a folder of
// its files, by their names) against the game's list of files
launcher::FileCheck check_set(const GameInfo &game, const std::string &path) {
    launcher::FileCheck result;
    std::error_code error;
    const std::filesystem::path where = std::filesystem::u8path(path);
    size_t found = 0;
    std::string firstMissing;
    if (std::filesystem::is_directory(where, error)) {
        for (size_t i = 0; i < game.count; i++) {
            uint32_t crc = 0;
            uint64_t size = 0;
            if (FileCrc(where / game.files[i].name, crc, size) && crc == game.files[i].crc && size == game.files[i].size) {
                found++;
            } else if (firstMissing.empty()) {
                firstMissing = game.files[i].name;
            }
        }
    } else {
        recomp::Archive archive;
        if (!archive.Open(path)) {
            result.message = "Not a ROM set: a .zip or .7z archive, or a folder of the set's files.";
            return result;
        }
        std::map<uint32_t, uint64_t> crcs;
        for (const recomp::Archive::Entry &e : archive.entries) {
            if (e.hasCrc) {
                crcs[e.crc] = e.size;
            }
        }
        for (size_t i = 0; i < game.count; i++) {
            auto it = crcs.find(game.files[i].crc);
            if (it != crcs.end() && it->second == game.files[i].size) {
                found++;
            } else if (firstMissing.empty()) {
                firstMissing = game.files[i].name;
            }
        }
    }
    if (found == game.count) {
        result.result = launcher::FileCheck::Result::Good;
        result.message = std::string(game.rom_name) + ": every file is there.";
    } else if (found == 0) {
        result.message = std::string("Not this game's set: none of its ") + std::to_string(game.count) + " files is in it.";
    } else {
        result.message = std::to_string(game.count - found) + " of the set's " + std::to_string(game.count) +
                         " files are missing or different (" + firstMissing + " the first). The game needs " + game.rom_name + ".";
    }
    return result;
}

// Where in a folder the game's set may be: the merged set's archive (its parent's name, as MAME keeps them), the set's
// own archive, or a folder named by either
std::vector<std::filesystem::path> candidates_of(const GameInfo &game, const std::filesystem::path &folder) {
    std::vector<std::filesystem::path> list;
    std::error_code error;
    std::vector<std::string> names = {game.zip};
    if (std::string(game.id) != game.zip) {
        names.push_back(game.id);
    }
    for (const std::string &name : names) {
        for (const char *ending : {".zip", ".7z"}) {
            const std::filesystem::path one = folder / (name + ending);
            if (std::filesystem::is_regular_file(one, error)) {
                list.push_back(one);
            }
        }
        const std::filesystem::path dir = folder / name;
        if (std::filesystem::is_directory(dir, error)) {
            list.push_back(dir);
        }
    }
    return list;
}

std::vector<std::string> arguments_of(const GameInfo &game, const launcher::Launch &launch) {
    // (the game's settings, and its saves folder: save states, the last screen the Library shows, screenshots)
    std::vector<std::string> args = {game.id, "--rom", launch.file, "--settings", (launch.folder / "settings.ini").u8string(),
                                     "--saves", (launch.folder / "saves").u8string()};
    if (launch.on("fullscreen")) {
        args.push_back("--fullscreen");
    }
    return args;
}

launcher::Description describe_game(const GameInfo &game) {
    launcher::Description d;
    d.subtitle = "Sega System 16B";
    d.original = "in the arcade";
    d.file_heading = "ROM SET";
    d.file_intro = "Choose your own copy of the game: its MAME ROM set, as a .zip or .7z, or a folder of its files. It stays where it is: the "
                   "launcher only reads it.\n\nWhile playing, Esc or F1 on the keyboard, or Guide (or Start and Back together) on a "
                   "gamepad, opens the in-game menu: save states, speed, the display, and the board's own settings.";
    d.file_empty = "No ROM set chosen. Drop it on this window or choose it.";
    d.file_not_set_up = "The game isn't set up yet. Open the launcher (without --play) once to choose its ROM set.";
    d.file_filter = {"ROM set", "zip;7z"};
    d.file_key = "rom";
    d.check = [&game](const std::string &path) { return check_set(game, path); };
    d.check_on_thread = true;
    d.candidates = [&game](const std::filesystem::path &folder) { return candidates_of(game, folder); };
    // (a ROM set shipped beside the launcher, in rom/: rom/<set>/ or rom/<zip>.zip)
    d.find_beside = [&game](const std::filesystem::path &install) { return candidates_of(game, install / "rom"); };
    d.arguments = [&game](const launcher::Launch &launch) { return arguments_of(game, launch); };
    d.features_name = "Settings";
    // (the launcher shows only what is set before a game starts, the features port/main.cpp marks kFeatureLauncher: the
    // board's own settings are a card on each game's page, Keyboard only and Right stick click are on the Controllers page;
    // the rest are the in-game menu's)
    d.launcher_features_only = true;
    d.board_category = "Board";
    d.controller_features = {"keyboard_only", "right_stick_click"};
    d.bindings = s16::S16BindTable();
    d.saves_folder = true;
    d.icon_png = kIconPng; // (assets/icon, cps2recomp's: the window's, and beside the name in the top bar)
    d.icon_png_size = kIconPngSize;
    d.layout = launcher::Description::Layout::Tabs; // (tabs along the top, the games as a grid, as cps2recomp's)
    d.display = {{"fullscreen", "Full screen", "The game fills the screen. Off: a window.", false, nullptr}};
    d.controls_heading = "WHILE PLAYING";
    d.controls = {{"Menu", "Esc or F1, or a gamepad's Guide (or Start and Back together): the in-game menu"},
                  {"Keys", "P: pause   F12: a screenshot   F11 or Alt+Enter: full screen   F2: the operator's test switch"}};
    return d;
}

} // namespace

const launcher::Collection &launcher::describe_collection() {
    static const Collection about = [] {
        Collection c;
        c.subtitle = "Sega System 16B arcade games, native";
        c.intro = "Each game needs your own copy of it: its MAME ROM set. Show the launcher the folder you keep them in, or drop a set (or "
                  "the folder) on this window. The sets stay where they are: the launcher only reads them.";
        c.find_title = "Look in a folder";
        c.find_detail = "Finds each game's ROM set in a folder of them, and in the folders inside it: MAME's merged sets (shinobi.zip "
                        "has Shinobi's), or the game's own set or folder.";
        c.file_name = "ROM set";
        c.bindings = s16::S16BindTable();
        for (const GameInfo &game : kGames) {
            c.games.push_back({game.id, game.name, game.id, "", describe_game(game)});
            c.games.back().released = *game.released ? game.released : nullptr;
            c.games.back().hardware = "System 16B";
            c.games.back().orientation = game.orientation;
            c.games.back().genre = *game.genre ? game.genre : nullptr;
            c.games.back().cover_name = *game.cover ? game.cover : nullptr;
            c.games.back().logo_name = *game.logo ? game.logo : nullptr;
        }
        // (covers, Filter & Sort > Pictures > Cover: each game's box art, downloaded for the player from the libretro
        // project's MAME thumbnails, by its game.cfg's cover; none is shipped)
        c.covers_url = "https://raw.githubusercontent.com/libretro-thumbnails/MAME/master/Named_Boxarts/";
        c.covers_from = "the libretro project's arcade box art";
        c.logos_url = "https://raw.githubusercontent.com/libretro-thumbnails/MAME/master/Named_Logos/";
        // (Pictures > Title screen: each game's title, made by the Tools tab's Make title pictures in its saves folder:
        // port/main.cpp's --make-title-here, at game.cfg's title_frame)
        c.title_picture = "side-art/title.png";
        c.tools = {{"Title pictures",
                    "Makes every game's title picture from your ROM sets, two games at a time: each game runs unseen to its title "
                    "screen. A game whose picture is made already is made again. They are the Library's pictures with Filter & "
                    "Sort > Pictures > Title screen.",
                    "Make title pictures", nullptr, {"--make-title-here"}, 2, 2}};
        return c;
    }();
    return about;
}

// (the launcher of one game is never built: s16recomp's is always the collection's)
const launcher::Description &launcher::describe() {
    static const Description about = describe_game(kGames[0]);
    return about;
}
