#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
# Finds the other sets of a game that its translated code plays (other regions of the same program), and prints their
# game.cfg other_set lines:
#   python3 tools/othersets.py <mame> <set> <the game's ROM archive (a merged set's)> [--min 95]
# MAME (-listclones, -listxml) says which sets are the game's and what files each has. A set is taken when:
# - each of its files is one of the game's set's in size and place (the same board: only some files differ);
# - it needs nothing the board does not have: no key (FD1094, MC-8123), no microcontroller, no decryption PROM, unless
#   the game's set needs the same;
# - some of its files differ (one with the same files is the game's set by another name);
# Its program is compared with the translated code (work/<set>/program.bin and games/<set>/entries.txt, as `make
# translate` uses them). One with at least --min per cent of the translated code's bytes where the game's has them
# plays it with what differs left to the interpreter. One with less is another program: the translator looks for the
# translated routines moved in it (tools/recomp.py --other-programs, which says how many it found) and the rest is left to
# the interpreter. Such a set is printed too, with --moved.
# The archive must have the other sets' files (MAME's merged set has them all).
import argparse, os, subprocess, sys, zipfile
import xml.etree.ElementTree as ET

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import recomp  # noqa: E402



def machines(mame, names):
    xml = subprocess.run([mame, '-listxml'] + names, capture_output=True, check=True).stdout
    return {m.get('name'): m for m in ET.fromstring(xml).findall('machine') if m.get('name') in names}


def program(m, files, size):
    """The program as the 68000 sees it from offset 0 (maincpu: pairs of files at even and odd offsets interleaved)."""
    roms = [r for r in m.findall('rom') if r.get('region') == 'maincpu' and r.get('crc')]
    offsets = {int(r.get('offset'), 16) for r in roms}
    mem = bytearray(b'\xff' * size)
    for r in roms:
        data = files(int(r.get('crc'), 16))
        if data is None:
            return None
        at = int(r.get('offset'), 16)
        if (at ^ 1) in offsets:
            mem[at:(at & ~1) + 2 * len(data):2] = data
        else:
            mem[at:at + len(data)] = data
    return bytes(mem[:size])


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('mame')
    ap.add_argument('set')
    ap.add_argument('archive')
    ap.add_argument('--min', type=float, default=95.0)
    ap.add_argument('--moved', action='store_true', help='also print the sets with another program (moved code)')
    args = ap.parse_args()
    here = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
    game = args.set

    # the family: the parent and its clones
    lines = subprocess.run([args.mame, '-listclones'], capture_output=True, check=True, text=True).stdout.splitlines()
    pairs = [line.split() for line in lines[1:] if len(line.split()) == 2]
    parent = next((p for c, p in pairs if c == game), game)
    family = [parent] + [c for c, p in pairs if p == parent]
    ms = machines(args.mame, family)
    mine = ms[game]

    z = zipfile.ZipFile(args.archive)
    by_crc = {i.CRC: i.filename for i in z.infolist()}

    def files(crc):
        return z.read(by_crc[crc]) if crc in by_crc else None

    # our translation's blocks
    ours = open(os.path.join(here, 'work', game, 'program.bin'), 'rb').read()
    entries = [int.from_bytes(ours[4:8], 'big')]
    entries_file = os.path.join(here, 'games', game, 'entries.txt')
    if os.path.exists(entries_file):
        entries += [int(t.split('#')[0], 16) for t in open(entries_file) if t.split('#')[0].strip()]
    insns, starts, _ = recomp.discover(ours, [e for e in entries if not e & 1], len(ours), True)
    blocks = recomp.make_blocks(insns, starts)
    total = sum(b.end - b.addr for b in blocks.values())

    # roms.txt's lines by CRC: where each of the game's files goes, in roms.txt's terms
    ours_lines = {}
    for line in open(os.path.join(here, 'games', game, 'roms.txt')):
        f = line.split('#')[0].split()
        if len(f) >= 6:
            ours_lines[int(f[4], 16)] = (f[0], f[1], int(f[3], 16))
    mine_regions = {r.get('region') for r in mine.findall('rom')}
    mine_at = {(r.get('region'), r.get('offset')): r for r in mine.findall('rom') if r.get('crc')}

    for name in family:
        if name == game or name not in ms:
            continue
        m = ms[name]
        why = None
        regions = {r.get('region') for r in m.findall('rom')}
        extra = regions - mine_regions - {'plds'}
        if extra:
            why = 'needs ' + ', '.join(sorted(extra))
        replace = []
        if not why:
            for r in m.findall('rom'):
                if not r.get('crc') or r.get('region') == 'plds':
                    continue
                base = mine_at.get((r.get('region'), r.get('offset')))
                if base is None or base.get('size') != r.get('size'):
                    why = 'another layout (%s %s)' % (r.get('region'), r.get('name'))
                    break
                if base.get('crc') != r.get('crc'):
                    line = ours_lines.get(int(base.get('crc'), 16))
                    if line is None:
                        if base.get('region') in ('maincpu', 'gfx1', 'sprites', 'soundcpu'):
                            why = 'its %s is not in roms.txt' % base.get('name')
                            break
                        continue  # (a file the board does not use)
                    replace.append((line[0], line[1], r.get('name'), r.get('crc')))
                    if files(int(r.get('crc'), 16)) is None:
                        why = 'the archive has no %s' % r.get('name')
                        break
        if not why and not replace:
            why = 'the same files as the game\'s set'
        if not why:
            prog = program(m, files, len(ours))
            same = sum(b.end - b.addr for b in blocks.values() if prog[b.addr:b.end] == ours[b.addr:b.end])
            share = 100.0 * same / total
            if share < args.min and not args.moved:
                why = 'another program: %.1f%% of the translated code where ours has it (--moved takes it)' % share
        if why:
            print('# %s (%s): not taken, %s' % (name, m.findtext('description'), why))
            continue
        print('# %s: %.1f%% of the translated code as ours%s; %d files differ'
              % (name, share, ' (another program: its code is looked for moved)' if share < args.min else '', len(replace)))
        print('other_set = %s | %s | %s' % (name, m.findtext('description'),
                                           ' | '.join('%s %s %s %s' % f for f in replace)))


if __name__ == '__main__':
    main()
