#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
# Writes games/<set>/roms.txt from the set's ROM_START block in MAME's driver source (the list of files, their
# CRCs and where each goes), and prints the region sizes for game.cfg.
#   python3 tools/mamerom.py <MAME's segas16b.cpp or segas16a.cpp> <set>
# Only the regions the board uses are kept (maincpu, tiles, sprites, soundcpu; System 16A's gfx1 is its tiles, and
# upd7751 and upd7751data its sample player's program and samples). A ROM_CONTINUE puts the file's next
# piece at another offset: it is written as "+OFFSET" after the file's name.
import os, re, sys

REGIONS = ('maincpu', 'tiles', 'sprites', 'soundcpu', 'upd7751', 'upd7751data')
ALIASES = {'gfx1': 'tiles'}

def main():
    source, game = sys.argv[1], sys.argv[2]
    text = open(source, encoding='utf-8', errors='replace').read()
    m = re.search(r'^ROM_START\(\s*%s\s*\)(.*?)^ROM_END' % re.escape(game), text, re.S | re.M)
    if not m:
        sys.exit('no ROM_START( %s )' % game)
    region, sizes, lines = None, {}, []
    for raw in m.group(1).splitlines():
        line = raw.split('//')[0].strip()
        r = re.match(r'ROM_REGION(?:16_BE)?\(\s*(0x[0-9a-fA-F]+)\s*,\s*"([^"]+)"', line)
        if r:
            region = ALIASES.get(r.group(2), r.group(2))
            region = region if region in REGIONS else None
            if region:
                sizes[region] = int(r.group(1), 16)
            continue
        if not region:
            continue
        r = re.match(r'ROM_LOAD(16_BYTE)?\(\s*"([^"]+)"\s*,\s*(0x[0-9a-fA-F]+)\s*,\s*(0x[0-9a-fA-F]+)\s*,\s*(?:BAD_DUMP\s*)?CRC\(([0-9a-fA-F]+)\)', line)
        if r:
            offset = int(r.group(3), 16)
            load = ('odd' if offset & 1 else 'even') if r.group(1) else 'whole'
            lines.append([region, offset, load, int(r.group(4), 16), r.group(5).lower(), r.group(2), []])
            continue
        r = re.match(r'ROM_CONTINUE\(\s*(0x[0-9a-fA-F]+)\s*,\s*(0x[0-9a-fA-F]+)', line)
        if r:
            if int(r.group(2), 16) != lines[-1][3]:
                sys.exit('%s: a ROM_CONTINUE of another size' % lines[-1][5])
            lines[-1][6].append(int(r.group(1), 16))
            continue
        if line.startswith('ROM_'):
            sys.exit('not handled: ' + line)
    root = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
    folder = os.path.join(root, 'games', game)
    os.makedirs(folder, exist_ok=True)
    with open(os.path.join(folder, 'roms.txt'), 'w', newline='\n') as out:
        out.write('# %s: from MAME\'s ROM_START( %s ) (tools/mamerom.py)\n' % (game, game))
        out.write('# region   offset   load   size     crc       name [+offset of each piece after the first]\n')
        for region, offset, load, size, crc, name, more in lines:
            extra = ''.join(' +%06x' % o for o in more)
            out.write('%-10s %06x   %-5s  %06x   %s  %s%s\n' % (region, offset, load, size, crc, name, extra))
    for region in REGIONS:
        if region in sizes:
            print('%s = %x' % (region, sizes[region]))

main()
