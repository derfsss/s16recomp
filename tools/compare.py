#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
# Compares s16recomp's captures (build/headless) with MAME's (tools/mame_dump.lua): each RAM by words, and the
# pictures by pixels.
#   python3 tools/compare.py <ours> <MAME's ref folder> <MAME's snapshot folder> <frame>[,<frame>...]
# MAME numbers its snapshots in the order taken; the frames it took them at are read from the ref folder's names.
import glob, os, re, sys

def words(path):
    data = open(path, 'rb').read()
    return [(data[i] << 8) | data[i + 1] for i in range(0, len(data) - 1, 2)]

def main():
    ours, ref, snaps, frames = sys.argv[1], sys.argv[2], sys.argv[3], [int(f) for f in sys.argv[4].split(',')]
    taken = sorted({int(m.group(1)) for m in (re.search(r'_(\d+)\.bin$', p) for p in glob.glob(ref + '/textram_*.bin')) if m})
    shots = sorted(glob.glob(snaps + '/*.png'))
    try:
        from PIL import Image
    except ImportError:
        Image = None
    for frame in frames:
        line = ['frame %d:' % frame]
        for share in ('workram', 'tileram', 'textram', 'sprites', 'paletteram', 'vdpregs', 'vdpvram', 'vdpcram', 'vdpvsram'):
            a, b = '%s/%s_%06d.bin' % (ours, share, frame), '%s/%s_%06d.bin' % (ref, share, frame)
            if share.startswith('vdp') and not (os.path.exists(a) or os.path.exists(b)):
                continue  # (System 18's VDP only)
            if not (os.path.exists(a) and os.path.exists(b)):
                line.append('%s missing' % share)
                continue
            wa, wb = words(a), words(b)
            diff = [i for i in range(min(len(wa), len(wb))) if wa[i] != wb[i]]
            line.append('%s %s' % (share, 'same' if not diff else '%d differ (first at %04X)' % (len(diff), diff[0] * 2)))
        if Image and frame in taken and taken.index(frame) < len(shots):
            a = Image.open('%s/frame_%06d.ppm' % (ours, frame)).convert('RGB')
            b = Image.open(shots[taken.index(frame)]).convert('RGB')
            pa, pb = a.tobytes(), b.tobytes()
            bad = sum(1 for i in range(0, len(pa), 3) if pa[i:i + 3] != pb[i:i + 3])
            line.append('picture %s' % ('same' if not bad else '%d pixels differ' % bad))
        print(' '.join(line))

main()
