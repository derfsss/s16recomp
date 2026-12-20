#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
# Writes an input schedule for build/headless --inputs and tools/mame_dump.lua (S16_INPUTS): a coin, player 1's
# start, then made-up play (a seeded random choice of stick and buttons every few frames), so both run the same game.
#   python3 tools/inputs.py <file> [--frames N] [--seed S] [--coin F] [--start F]
import argparse, random

p = argparse.ArgumentParser()
p.add_argument('file')
p.add_argument('--frames', type=int, default=4000)
p.add_argument('--seed', type=int, default=1)
p.add_argument('--coin', type=int, default=300)
p.add_argument('--start', type=int, default=400)
a = p.parse_args()
rnd = random.Random(a.seed)
# SERVICE: 01 coin 1, 10 start 1. P1: 01 button 3, 02 button 1, 04 button 2, 10 down, 20 up, 40 right, 80 left
lines = [(a.coin, 0xFE, 0xFF), (a.coin + 6, 0xFF, 0xFF), (a.start, 0xEF, 0xFF), (a.start + 6, 0xFF, 0xFF)]
f = a.start + 60
sticks = [0x00, 0x40, 0x80, 0x20, 0x10, 0x50, 0x90, 0x40, 0x40]
while f < a.frames:
    pressed = rnd.choice(sticks) | rnd.choice([0, 0, 0x02, 0x04, 0x01, 0x02])
    lines.append((f, 0xFF, 0xFF & ~pressed))
    f += rnd.randint(4, 30)
with open(a.file, 'w') as out:
    for frame, service, p1 in sorted(lines):
        out.write('%d %02X %02X FF\n' % (frame, service, p1))
