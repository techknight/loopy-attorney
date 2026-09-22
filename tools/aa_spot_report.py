#!/usr/bin/env python3
# Loopy Attorney
# Copyright (C) 2026 Derek Quenneville
# SPDX-License-Identifier: GPL-2.0-or-later
"""The edge-hugging hotspot report the user asked for at M4.

    python3 tools/aa_spot_report.py [--all] [--margin N]

The user's CRT hides about 5-8 px at the top and left and 1-4 px at the
right and bottom, more in the corners (workspace CLAUDE.md).  The port's
layout stays edge to edge -- losing background at the edges is fine --
but **an examine hotspot that hugs an edge is a thing the player cannot
point at**, and that is a decision for the user rather than for this
port.  So: every hotspot within `--margin` pixels of an edge, listed.

## Where the hotspots are

Game state 4's examine hit test, `sub_020353D8`, reads the list at
**0x020CE888** and walks it in 0x14-byte records:

    +0     u16  the message it plays
    +2     u8   0x00 plain, 0xFD conditional, 0xFF ends the table
    +3     u8   the flag a 0xFD record tests
    +4..   4 points, each a pair of int16 -- **a quadrilateral**, not a
                rectangle

The per-section and per-room code copies a table in with
`sub_02007498(src, 0x020CE888, n)`, and this walks the whole ARM9 for
those calls rather than carrying a list: every site whose destination is
that address is a hotspot table, whoever copies it.

The cursor is tested as a **16 x 16 box** around the pointer
(`x - 8, y - 8, 16, 16` at 0x020353E0), clamped at the screen's edges,
so a hotspot is reachable if the box can overlap it.  That is why the
report counts a hotspot as edge-hugging on the **inner** side too: a
quad whose right edge is at x 250 needs the cursor at 242 or beyond.

## What the numbers mean

x runs 0..255 in a room that fits the screen and 0..511 in one that
pans (`docs\\render.md`); y runs 0..191.  The report says which, from
the widest x it finds in the table.

The output is the game's data, so it belongs in the private notes and
never in the repository: redirect it.
"""
import os
import struct
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)

from aa_rom import Rom, RomError             # noqa: E402

COPY = 0x02007498               # sub_02007498(src, dst, n)
SPOTS = 0x020CE888              # what sub_020353D8 walks
STRIDE = 0x14
KIND_END = 0xFF
KIND_FLAG = 0xFD
VIEW_W, VIEW_H = 256, 192
WIDE_W = 512
MARGIN = 12                     # the user's own number, at M4


def tables(arm9, base):
    """-> {source address: size}, every copy into the hotspot list."""
    def word(a):
        return struct.unpack_from('<I', arm9, a - base)[0]

    def imm(w):
        v, rot = w & 0xFF, (w >> 8) & 0xF
        return ((v >> (2 * rot)) | (v << (32 - 2 * rot))) & 0xFFFFFFFF

    regs, out = {}, {}
    for i in range(0, len(arm9) - 3, 4):
        w = struct.unpack_from('<I', arm9, i)[0]
        a = base + i
        if (w & 0x0F000000) == 0x0B000000:
            off = w & 0xFFFFFF
            if off & 0x800000:
                off -= 0x1000000
            if (base + i + 8 + off * 4 == COPY and regs.get(1) == SPOTS
                    and regs.get(0) is not None and regs.get(2)
                    # Only sources inside the ARM9: a few sites copy
                    # from somewhere else entirely, and a tracker that
                    # guesses wrong should come up empty rather than
                    # read whatever is at that offset.
                    and base <= regs[0] < base + len(arm9)
                    and regs[0] + regs[2] <= base + len(arm9)):
                out.setdefault(regs[0], regs[2])
            regs.clear()
        elif (w & 0x0FFF0000) in (0x059F0000, 0x051F0000):
            d, o = (w >> 12) & 0xF, w & 0xFFF
            t = a + 8 + (o if (w & 0x00800000) else -o)
            if base <= t < base + len(arm9) - 3:
                regs[d] = word(t)
        elif (w & 0x0FEF0000) == 0x03A00000:
            regs[(w >> 12) & 0xF] = imm(w)
        elif (w & 0x0FE00000) == 0x01A00000:
            regs[(w >> 12) & 0xF] = regs.get(w & 0xF)
        elif (w & 0x0C000000) == 0:
            regs.pop((w >> 12) & 0xF, None)
    return out


def records(arm9, base, at, size):
    out = []
    for i in range(size // STRIDE):
        o = at - base + STRIDE * i
        msg = struct.unpack_from('<H', arm9, o)[0]
        kind, cond = arm9[o + 2], arm9[o + 3]
        if kind == KIND_END:
            break
        pts = struct.unpack_from('<8h', arm9, o + 4)
        out.append((msg, kind, cond,
                    tuple(zip(pts[0::2], pts[1::2]))))
    return out


def main(argv):
    show_all = '--all' in argv
    margin = MARGIN
    if '--margin' in argv:
        margin = int(argv[argv.index('--margin') + 1])
    try:
        rom = Rom.open()
        arm9, base = rom.arm9(), rom.arm9_base
    except RomError as e:
        print(f'aa_spot_report: {e}', file=sys.stderr)
        return 1

    found = tables(arm9, base)
    print(f'# Edge-hugging examine hotspots (margin {margin} px)')
    print()
    print(f'{len(found)} hotspot tables, found by walking the ARM9 for')
    print(f'sub_02007498(src, {SPOTS:#010x}, n) -- not from a list of')
    print('addresses, so a ROM that copied them elsewhere would come up')
    print('empty rather than wrong.')
    print()

    total = near = 0
    for at in sorted(found):
        recs = records(arm9, base, at, found[at])
        if not recs:
            continue
        wide = max(max(x for x, _y in q) for _m, _k, _c, q in recs) > VIEW_W
        w = WIDE_W if wide else VIEW_W
        rows = []
        for msg, kind, cond, q in recs:
            total += 1
            x0 = min(x for x, _y in q)
            x1 = max(x for x, _y in q)
            y0 = min(y for _x, y in q)
            y1 = max(y for _x, y in q)
            why = []
            if x0 <= margin:
                why.append(f'left {x0}')
            if w - x1 <= margin:
                why.append(f'right {w - x1}')
            if y0 <= margin:
                why.append(f'top {y0}')
            if VIEW_H - y1 <= margin:
                why.append(f'bottom {VIEW_H - y1}')
            corner = len([t for t in why
                          if t.split()[0] in ('left', 'right')]) and \
                len([t for t in why if t.split()[0] in ('top', 'bottom')])
            if why:
                near += 1
            if why or show_all:
                rows.append((msg, kind, cond, x0, y0, x1, y1, why, corner))
        if not rows:
            continue
        print(f'## {at:#010x} -- {len(recs)} hotspots, '
              f'{"a panning room" if wide else "one screen wide"}')
        print()
        for msg, kind, cond, x0, y0, x1, y1, why, corner in rows:
            tag = 'message %#06x' % msg
            if kind == KIND_FLAG:
                tag += f', only while flag {cond:#04x}'
            mark = ' **CORNER**' if corner else ''
            print(f'  ({x0:3},{y0:3})-({x1:3},{y1:3})  {tag}'
                  + (f'   [{", ".join(why)}]{mark}' if why else ''))
        print()

    print(f'{near} of {total} hotspots come within {margin} px of an edge.')
    return 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
