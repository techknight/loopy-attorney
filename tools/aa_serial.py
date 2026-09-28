#!/usr/bin/env python3
# Loopy Attorney
# Copyright (C) 2026 Derek Quenneville
# SPDX-License-Identifier: GPL-2.0-or-later
"""The cartridge's serial output, recovered from a LoopyMSE log.

    python3 tools/aa_serial.py <cap_out.txt> [--trace]

LoopyMSE models the Loopy's SCI0 as write-only, but under --verbose it
logs every byte as it is clocked out (`[Serial] port0 tx 4C`), and
scripts/capture.ps1 redirects the emulator's stdout to cap_out.txt beside
it. This prints what the cartridge wrote. With --trace it also sums a
LOADTRACE=1 run (platform/lp_trace.c): the unpacks, the pictures and
the frames that missed a field, and the longest stretch of slow frames.
Standard library only.
"""
import re
import sys

TX = re.compile(rb"\[Serial\] port0 tx ([0-9A-Fa-f]{2})")


def text_of(path):
    with open(path, 'rb') as f:
        return bytes(int(m.group(1), 16) for m in TX.finditer(f.read())).decode(
            'ascii', 'replace')


def trace(lines):
    unpack = []
    frames = []
    pictures = []
    video = []
    for ln in lines:
        p = ln.split()
        if len(p) != 8 or p[0] not in 'IFMSV':
            continue
        kind, ms, frame, a, b, c, d, e = p[0], *map(int, p[1:])
        if kind == 'I':
            unpack.append((ms, frame, a, b, c, d))
        elif kind == 'F':
            # total << 16 | clear, then scene, strip, text, present
            frames.append((ms, frame, a >> 16, a & 0xFFFF, b, c, d, e))
        elif kind == 'S' and frames and frames[-1][1] == frame:
            # the step of the frame just read: core, characters, window, fade
            frames[-1] = frames[-1] + (a, b, c, d)
        elif kind == 'V' and frames and frames[-1][1] == frame:
            video.append((frame, a, b, c, d, e))
        elif kind == 'M' and a == ord('B'):
            pictures.append((ms, frame, b, c))
        elif kind == 'M' and a == ord('D'):
            print(f'DIRTYTEST failed at {ms} ms, frame {frame}: pixel ({b}, {c})')
        elif kind == 'M' and a == ord('W'):
            print(f'DIRTYTEST failed at {ms} ms, frame {frame}: a widened pixel '
                  f'(the picture or slide-strip check in lp_scene.c)')
    print(f'unpacks: {len(unpack)}, {sum(u[2] for u in unpack)} ms, '
          f'{sum(max(u[3], 0) for u in unpack)} bytes out')
    for u in sorted(unpack, key=lambda u: -u[2])[:15]:
        print(f'  at {u[0]:7d} ms frame {u[1]:5d}: {u[2]:4d} ms, '
              f'{u[3]:6d} out of {u[5]:6d} from {u[4]:#010x}')
    print(f'pictures: {len(pictures)}')
    for pc in pictures:
        print(f'  at {pc[0]:7d} ms frame {pc[1]:5d}: picture {pc[2]:#04x} in {pc[3]} ms')
    print(f'frames of 34 ms or more: {len(frames)}, {sum(f[2] for f in frames)} ms')
    for f in sorted(frames, key=lambda f: -f[2])[:15]:
        print(f'  at {f[0]:7d} ms frame {f[1]:5d}: {f[2]:4d} ms (clear {f[3]}, '
              f'scene {f[4]}, strip {f[5]}, text {f[6]}, present {f[7]})')
    # By stretches of twenty frames: where the time goes, on average.
    runs = {}
    for f in frames:
        runs.setdefault(f[1] // 20 * 20, []).append(f)
    print('slow frames by stretch (averages): clear scene strip text present'
          ' | scene = core characters window fade')
    for k in sorted(runs):
        r = runs[k]
        avg = [sum(f[i] for f in r) // len(r) for i in range(2, 8)]
        split = ''
        if all(len(f) == 12 for f in r):
            s = [sum(f[i] for f in r) // len(r) for i in range(8, 12)]
            split = f' | {s[0]:3d} {s[1]:3d} {s[2]:3d} {s[3]:3d}'
        vr = [v for v in video if k <= v[0] < k + 20]
        vs = ''
        if vr:
            va = [sum(v[i] for v in vr) // len(vr) for i in range(1, 6)]
            vs = (f' | restored {va[0]:5d} blitted {va[1]:5d} touched {va[2]:5d}'
                  f' bands {va[3]:2d} dmas {va[4]:3d}')
        print(f'  frames {k:5d}-{k + 19:5d}: {len(r):2d} slow, total {avg[0]:3d} = '
              f'{avg[1]:3d} {avg[2]:3d} {avg[3]:3d} {avg[4]:3d} {avg[5]:3d}{split}{vs}')


def main(argv):
    if not argv or len(argv) > 2 or (len(argv) == 2 and argv[1] != '--trace'):
        print(__doc__.strip().split('\n\n')[1], file=sys.stderr)
        return 2
    out = text_of(argv[0])
    if len(argv) == 2:
        trace(out.splitlines())
    else:
        sys.stdout.write(out)
    return 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
