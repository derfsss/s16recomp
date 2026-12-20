#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""The launcher's table of games, from games/<set>/game.cfg and roms.txt.

  gamecfg.py --collection OUT SET...   write OUT (games.h): each game's name, year, maker, genre, cover, logo and the files of its set
  gamecfg.py --embed OUT SET           write OUT (game_files.h): the set's game.cfg and roms.txt as two strings, for its
                                       own program (port/main.cpp), which then needs no games/ folder
  gamecfg.py --list                    print the sets that games/ has, one a line
"""

import os
import sys

ROOT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..")


def config(game):
    """game.cfg's "key = value" lines, as a dict"""
    values = {}
    with open(os.path.join(ROOT, "games", game, "game.cfg"), encoding="utf-8") as f:
        for line in f:
            line = line.split("#", 1)[0]
            if "=" in line:
                key, value = line.split("=", 1)
                values[key.strip()] = value.strip()
    return values


def files(game):
    """roms.txt's files: (crc, size in bytes, name), each once"""
    seen = {}
    with open(os.path.join(ROOT, "games", game, "roms.txt"), encoding="utf-8") as f:
        for line in f:
            fields = line.split("#", 1)[0].split()
            if len(fields) < 6:
                continue
            pieces = 1 + sum(1 for more in fields[6:] if more.startswith("+"))
            crc, name = fields[4].lower(), fields[5]
            seen.setdefault(name, (crc, int(fields[3], 16) * pieces, name))
    return list(seen.values())


def c_string(text):
    return '"' + text.replace("\\", "\\\\").replace('"', '\\"') + '"'


def collection(out, games):
    lines = ["// Generated from games/*/game.cfg and roms.txt by tools/gamecfg.py --collection", "#pragma once", ""]
    for game in games:
        lines.append("static const RomFile k%sFiles[] = {" % game.capitalize())
        for crc, size, name in files(game):
            lines.append("    {0x%s, 0x%X, %s}," % (crc, size, c_string(name)))
        lines.append("};")
    lines += ["", "static const GameInfo kGames[] = {"]
    # (in the order of their names, as the player reads them)
    for game in sorted(games, key=lambda g: config(g).get("name", g).lower()):
        cfg = config(game)
        rotate = cfg.get("rotate", "0")
        orientation = "Tate" if rotate in ("90", "270") else "Yoko"
        lines.append("    {%s, %s, %s, %s, %s, %s, %s, %s, %s, %s, k%sFiles, sizeof k%sFiles / sizeof k%sFiles[0]}," % (
            c_string(game), c_string(cfg.get("name", game)), c_string(cfg.get("released", "")),
            c_string(cfg.get("maker", "")), c_string(cfg.get("rom_name", "")), c_string(cfg.get("zip", game)),
            c_string(orientation), c_string(cfg.get("genre", "")), c_string(cfg.get("cover", "")), c_string(cfg.get("logo", "")),
            game.capitalize(), game.capitalize(), game.capitalize()))
    lines.append("};")
    os.makedirs(os.path.dirname(os.path.abspath(out)), exist_ok=True)
    text = "\n".join(lines) + "\n"
    # (written only when it changes, so the launcher is not built again for nothing)
    if not os.path.exists(out) or open(out, encoding="utf-8").read() != text:
        with open(out, "w", encoding="utf-8", newline="\n") as f:
            f.write(text)


def embed(out, game):
    def raw(name):
        with open(os.path.join(ROOT, "games", game, name), encoding="utf-8") as f:
            text = f.read()
        assert ")S16\"" not in text
        return 'R"S16(' + text + ')S16"'
    text = ("// Generated from games/%s/game.cfg and roms.txt by tools/gamecfg.py --embed\n#pragma once\n\n"
            "static const char kGameCfg[] = %s;\nstatic const char kRomsTxt[] = %s;\n" % (game, raw("game.cfg"), raw("roms.txt")))
    os.makedirs(os.path.dirname(os.path.abspath(out)), exist_ok=True)
    if not os.path.exists(out) or open(out, encoding="utf-8").read() != text:
        with open(out, "w", encoding="utf-8", newline="\n") as f:
            f.write(text)


def main(args):
    if len(args) >= 2 and args[0] == "--collection":
        collection(args[1], args[2:])
        return 0
    if len(args) == 3 and args[0] == "--embed":
        embed(args[1], args[2])
        return 0
    if args == ["--list"]:
        # (one a line, "\n" whatever the system: Windows' Python would write "\r\n" for a shell to read)
        for game in sorted(os.listdir(os.path.join(ROOT, "games"))):
            if os.path.exists(os.path.join(ROOT, "games", game, "game.cfg")):
                sys.stdout.buffer.write((game + "\n").encode())
        return 0
    print(__doc__, file=sys.stderr)
    return 2


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
