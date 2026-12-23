// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of recomp-common: https://github.com/tmcleroy/recomp-common
//
// Where a port keeps the player's things (settings, save states, the board's memory, logs). Usually the system's
// folder for them, a folder for each game (SDL_GetPrefPath: ~/Library/Application Support/<name>/ on macOS,
// ~/.local/share/<name>/ on Linux and Steam Deck, %APPDATA%\<name>\ on Windows). Portable mode: with a file named
// portable.txt in the folder the download was unpacked to (beside the launcher; on macOS beside the app, which
// is never written to), they are in user/<name>/ there instead, so the whole thing can go on a drive and be
// carried to another computer. Taking portable.txt away goes back to the system's folders; nothing is moved
// either way. The launcher and the game ask the same question, and so find the same folders. A folder is named by
// FolderName(name), which on Windows leaves out what Windows refuses in a name (X-Men: Children of the Atom is
// X-Men - Children of the Atom there). Nothing here knows of a game or SDL.
#pragma once

#include <cstdlib>
#include <filesystem>
#include <algorithm>
#include <set>
#include <string>
#include <system_error>
#include <vector>

namespace recomp {

constexpr const char *kPortableMarker = "portable.txt";
constexpr const char *kPortableFolder = "user";

// The folder the download was unpacked to, from the folder the program is in: that folder; on macOS the folder
// the app is in (the program is in <name>.app/Contents/MacOS or Resources); the AppImage's folder for a program
// run from one (APPIMAGE, which the AppImage sets: the program itself is in a folder that is gone when it ends).
inline std::filesystem::path InstallFolder(const std::filesystem::path &program_folder) {
#ifdef __amigaos4__
    // (AmigaOS 4: the folder as it is, less a '/' at its end. lexically_normal there takes "Files:" for a root name and
    // leaves it out: "Files:Games/X" became ":Games/X", the root of whatever volume the program was started from.)
    std::string name = program_folder.string();
    if (name.size() > 1 && name.back() == '/' && name[name.size() - 2] != ':' && name[name.size() - 2] != '/') {
        name.pop_back();
    }
    return std::filesystem::path(name);
#endif
    if (const char *appimage = std::getenv("APPIMAGE"); appimage && *appimage) {
        return std::filesystem::path(appimage).parent_path();
    }
    std::filesystem::path folder = program_folder.lexically_normal();
    if (!folder.has_filename() && folder.has_relative_path()) {
        folder = folder.parent_path();  // ("a/b/" is "a/b")
    }
    for (std::filesystem::path at = folder; at.has_relative_path(); at = at.parent_path()) {
        if (at.filename() == "Contents" && at.parent_path().extension() == ".app") {
            return at.parent_path().parent_path();
        }
    }
    return folder;
}

// Renames `from` to `to`, putting it in place of a file already called that, as POSIX's rename does (a file written
// beside its place, then moved there whole). AmigaOS 4's Rename, and clib4's rename() without its Unix path
// semantics, refuse a name that is taken: there the old file goes first.
inline void ReplaceFile(const std::filesystem::path &from, const std::filesystem::path &to, std::error_code &error) {
    std::filesystem::rename(from, to, error);
#ifdef __amigaos4__
    std::error_code ignored;
    if (error && std::filesystem::is_regular_file(from, ignored) && std::filesystem::is_regular_file(to, ignored)) {
        std::filesystem::remove(to, ignored);
        error.clear();
        std::filesystem::rename(from, to, error);
    }
#endif
}

#ifdef __amigaos4__
// AmigaOS 4: a folder in the program's folder (user, cache, logs), joined as a string: std::filesystem there takes
// "Ram Disk:" as a root name, as a drive letter, and its generic form leaves it out. "Work:" and "PROGDIR:" are
// joined to the name with no '/', which there means the folder above.
inline std::filesystem::path ProgramSubfolder(const std::filesystem::path &program_folder, const char *name) {
    const std::string folder = program_folder.string();
    return std::filesystem::path(folder.empty() || folder.back() == ':' || folder.back() == '/' ? folder + name
                                                                                                 : folder + "/" + name);
}
#endif

// The folder portable mode keeps the player's folders in (user/ beside portable.txt), or none when it is not on.
// AmigaOS: always on, with no portable.txt (programs there keep their things beside them, not in ENVARC:, SDL's
// folder for them).
inline std::filesystem::path PortableFolder(const std::filesystem::path &program_folder) {
#ifdef __amigaos4__
    return ProgramSubfolder(program_folder, kPortableFolder);
#else
    const std::filesystem::path install = InstallFolder(program_folder);
    std::error_code error;
    return std::filesystem::is_regular_file(install / kPortableMarker, error) ? install / kPortableFolder : std::filesystem::path();
#endif
}

#if defined(_WIN32) || defined(__amigaos4__)
// (AmigaOS 4 too: a colon there ends a volume's name, "1944: The Loop Master" asks for the volume 1944:, and a slash
// is between folders)
constexpr bool kWindowsNames = true;
#else
constexpr bool kWindowsNames = false;
#endif

// The name of a player's folder for a game (or a collection) named so. As it is, except on Windows, which refuses
// < > : " / \ | ? * and the control characters in a name, and a name ending in a dot or a space (the folder can't
// be made, and a game started in it doesn't start: error 267): a colon is " -" there, the others are left out.
// Elsewhere the name is kept, so the folders players already have keep theirs.
inline std::string FolderName(const std::string &name, bool windows = kWindowsNames) {
    if (!windows) {
        return name;
    }
    std::string folder;
    for (const char c : name) {
        if (c == ':') {
            folder += " -";
        } else if (static_cast<unsigned char>(c) >= 32 && std::string("<>\"/\\|?*").find(c) == std::string::npos) {
            folder += c;
        }
    }
    while (!folder.empty() && (folder.back() == '.' || folder.back() == ' ')) {
        folder.pop_back();
    }
    return folder.empty() ? "_" : folder;
}

// A folder the player chose to look in for their files (a collection's ROM sets, say), with the folders in it: the
// folder first, then the folders in it, a level at a time, each level by name (CPS2, CPS2 HACKS, then what is in
// those), down to `depth` levels below it and no more than `limit` folders in all (one chosen too high up, a whole
// drive, stays quick). Hidden folders (a name starting with a dot) and an app bundle's insides are left out; a
// folder reached twice (a link back up) is listed once. Nothing is read but the folders' names.
inline std::vector<std::filesystem::path> FoldersWithin(const std::filesystem::path &folder, int depth = 3, size_t limit = 500) {
    std::vector<std::filesystem::path> list;
    std::set<std::filesystem::path> seen;
    std::error_code error;
    if (!std::filesystem::is_directory(folder, error)) {
        return list;
    }
    auto first_time = [&](const std::filesystem::path &one) {
        std::error_code ignored;
        const std::filesystem::path real = std::filesystem::weakly_canonical(one, ignored);
        return seen.insert(ignored ? one : real).second;
    };
    first_time(folder);
    list.push_back(folder);
    size_t level_start = 0;
    for (int level = 0; level < depth && list.size() < limit; level++) {
        const size_t level_end = list.size();
        for (size_t at = level_start; at < level_end && list.size() < limit; at++) {
            std::vector<std::filesystem::path> within;
            std::filesystem::directory_iterator each(list[at], std::filesystem::directory_options::skip_permission_denied, error);
            for (; !error && each != std::filesystem::directory_iterator(); each.increment(error)) {
                const auto name = each->path().filename().native();  // (char, or wchar_t on Windows)
                std::error_code ignored;
                if (name.empty() || name[0] == '.' || each->path().extension() == ".app" || !each->is_directory(ignored)) {
                    continue;
                }
                within.push_back(each->path());
            }
            error.clear();
            std::sort(within.begin(), within.end());
            for (const std::filesystem::path &one : within) {
                if (list.size() >= limit) {
                    break;
                }
                if (first_time(one)) {
                    list.push_back(one);
                }
            }
        }
        level_start = level_end;
    }
    return list;
}

}  // namespace recomp
