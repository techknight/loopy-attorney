#!/usr/bin/env python3
# Loopy Attorney
# Copyright (C) 2026 Derek Quenneville
# SPDX-License-Identifier: GPL-2.0-or-later
"""Can the player reach every examine hotspot?

The examine hit test is the one interface in this game that is not a
rectangle: the hotspots are quadrilaterals and the cursor is a 16 x 16
box (`notes\\docs\\input.md`). `src/aa_spot.c` transcribes the four
routines that do it -- `sub_020353D8`'s box, `sub_0201A2CC`'s
point-in-quad, `sub_020228D0`'s segment crossing and `sub_02022748`'s
sixteen edge pairs -- and **the original has a gap**: a hotspot lying
wholly inside the cursor's box crosses no edge and does not contain the
box's corner, so it is never found.

This asks whether that gap ever bites, and whether anything else makes a
hotspot unreachable, by running the test over every quadrilateral in the
ROM and looking for one that **no** cursor position can touch.

    python3 tools/aa_spot_reach.py            # a summary
    python3 tools/aa_spot_reach.py --check    # exit 1 if any is unreachable

**A survey, not a proof.** The arithmetic is written twice -- here and
in C -- from one reading of the same routines, so this cannot catch a
mistake common to both. What it does catch is a hotspot the player could
never touch, which is what M6 needed to know before trusting the cursor.

It prints counts and addresses, never script text, so its output is safe
in a way `aa_spot_report.py`'s is not.
"""
import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)

import aa_spot_report as report              # noqa: E402
from aa_rom import Rom, RomError             # noqa: E402

# src/aa_spot.h's own two.
BOX, HALF = 0x10, 8
VIEW_H = 192


def box_of(cx, cy):
    """sub_020353D8's box. **The clamp is not a clip** and is not
    monotonic: `w = 8 - x` is 9 one pixel inside the left edge and 16 at
    the edge itself. Transcribed, because that is what decides whether
    an edge-hugging hotspot can be reached."""
    bx, by = cx - HALF, cy - HALF
    if bx < 0:
        w, bx = HALF - bx, 0
    else:
        w = BOX
    if by < 0:
        h, by = HALF - by, 0
    else:
        h = BOX
    return bx, by, w, h


def cross(ax, ay, bx, by, px, py):
    return (ax - bx) * (py - by) - (ay - by) * (px - bx)


def point_in(q, px, py):
    """sub_0201A2CC: four cross products from the opposite corners q0 and
    q2, every one of them inclusive."""
    return (cross(*q[1], *q[0], px, py) >= 0
            and cross(*q[3], *q[0], px, py) <= 0
            and cross(*q[1], *q[2], px, py) <= 0
            and cross(*q[3], *q[2], px, py) >= 0)


def _between(v, den):
    return (0 <= v <= den) if den > 0 else (den <= v <= 0)


def seg_cross(a0, a1, b0, b1):
    """sub_020228D0. Inclusive at both ends, and **parallel is never a
    crossing** -- collinear and overlapping included."""
    dax, day = a0[0] - a1[0], a0[1] - a1[1]
    dbx, dby = b0[0] - b1[0], b0[1] - b1[1]
    den = dax * dby - day * dbx
    if den == 0:
        return False
    ex, ey = a1[0] - b1[0], a1[1] - b1[1]
    return (_between(ey * dbx - ex * dby, den)
            and _between(ey * dax - ex * day, den))


def box_in(q, x, y, w, h):
    """sub_02022748: the box's top-left corner inside, or any of the
    sixteen edge pairs crossing. There is no third case."""
    if point_in(q, x, y):
        return True
    b = ((x, y), (x + w, y), (x + w, y + h), (x, y + h))
    return any(seg_cross(q[i], q[(i + 1) % 4], b[j], b[(j + 1) % 4])
               for i in range(4) for j in range(4))


def reachable(q, room_w):
    """Is there any cursor position whose box touches this hotspot?"""
    xs = [p[0] for p in q]
    ys = [p[1] for p in q]
    # Nearly every hotspot is reachable from its own middle, so try the
    # cheap candidates before scanning.
    for cx, cy in (((min(xs) + max(xs)) // 2, (min(ys) + max(ys)) // 2),
                   (min(xs), min(ys)), (max(xs), max(ys))):
        cx = max(0, min(room_w - 1, cx))
        cy = max(0, min(VIEW_H - 1, cy))
        if box_in(q, *box_of(cx, cy)):
            return True
    for cy in range(max(0, min(ys) - BOX), min(VIEW_H, max(ys) + BOX)):
        for cx in range(max(0, min(xs) - BOX), min(room_w, max(xs) + BOX)):
            if box_in(q, *box_of(cx, cy)):
                return True
    return False


def survey(rom):
    arm9, base = rom.arm9(), rom.arm9_base
    total = tiny = 0
    bad = []
    for at, (size, _site) in sorted(report.tables(arm9, base).items()):
        for msg, _kind, _cond, q in report.records(arm9, base, at, size):
            total += 1
            xs = [p[0] for p in q]
            ys = [p[1] for p in q]
            # A room that pans is 512 wide (docs\render.md); the widest
            # x in the table says which, as the report does it.
            room_w = 512 if max(xs) > 256 else 256
            if max(xs) - min(xs) < BOX and max(ys) - min(ys) < BOX:
                tiny += 1
            if not reachable(q, room_w):
                bad.append((at, msg, q))
    return total, tiny, bad


def main(argv):
    try:
        rom = Rom.open()
        report.bind(rom)
    except RomError as e:
        print(f'aa_spot_reach: {e}', file=sys.stderr)
        return 1
    total, tiny, bad = survey(rom)
    print(f'{total} hotspots')
    print(f'  smaller than the cursor box in both axes: {tiny}'
          '   (the shape the original\'s gap would catch)')
    print(f'  unreachable: {len(bad)}')
    for at, msg, q in bad:
        print(f'    table {at:#010x} message {msg:#06x}: {q}')
    if '--check' in argv and bad:
        return 1
    return 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
