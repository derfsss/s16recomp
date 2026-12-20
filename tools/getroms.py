#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
# Copies a game's ROM files out of its MAME zip into rom/<set>/, found by CRC (so a merged or split zip both work).
#   python3 tools/getroms.py shinobi5 /path/to/shinobi.zip
import os, sys, zipfile

def main():
    game, zpath = sys.argv[1], sys.argv[2]
    root = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
    wanted = {}
    with open(os.path.join(root, 'games', game, 'roms.txt')) as f:
        for line in f:
            line = line.split('#')[0].split()
            if line:
                wanted[line[4].lower()] = line[5]
    out = os.path.join(root, 'rom', game)
    os.makedirs(out, exist_ok=True)
    found = set()
    with zipfile.ZipFile(zpath) as z:
        for info in z.infolist():
            crc = '%08x' % info.CRC
            if crc in wanted and crc not in found:
                with open(os.path.join(out, wanted[crc]), 'wb') as o:
                    o.write(z.read(info))
                found.add(crc)
    missing = [n for c, n in wanted.items() if c not in found]
    if missing:
        sys.exit('missing: ' + ' '.join(missing))
    print('%s: %d files in %s' % (game, len(found), out))

main()
