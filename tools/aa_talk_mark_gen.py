#!/usr/bin/env python3
# Loopy Attorney
# Copyright (C) 2026 Derek Quenneville
# SPDX-License-Identifier: GPL-2.0-or-later
"""Write src/aa_gen/aa_talk_mark_gen.h: the Talk screen's check mark.

    python3 tools/aa_talk_mark_gen.py

The DS marks a topic already talked about with a red tick at the left
end of its plate (screenshots/ref-ds-q-talk-after1.png). The Talk
plates' draw (0x020568E4, the loop over the slots) tests, for each
slot, the topic's "talked" flag -- group 2, bit = the talk record's
byte 8 + slot, the bit opcode 0x0205600C's path sets when the topic is
chosen -- and when it is set calls

    sub_020442B4(0x6B, 2, slot y - 8, 7)    (0x02056990-0x020569C0)

which is sub_02044094(kind, x, y, palette): OBJ art kind 0x6B at x 2,
eight lines above the slot's y, in OBJ palette 7 -- which the Talk
screen itself loads as it opens, sub_02019878(0x01AB0F94, 0xE0, 0x20,
3) at 0x02055714: red, white and a pink edge (not the record's bank 7
from 0x02F51288, white and grey, which a first cut took).

The kind is laid as tools/aa_record_art.py lays every kind (the art
table at CURSOR_ART_TABLE, its shape and OBJ size). The port draws it in
the live palette's nearest colours, as the interface sprites are drawn,
so it costs the palette nothing.

**At half size** (the user, perf24: the DS's tick "looks huge on a TV";
chosen from mock-ups, screenshots/m12/mock-talk-tick3_*.png): the
white outline is taken off, the red shrunk two to one (a pixel where
two or more of its four are red, the commonest red), and a new
one-pixel white outline drawn round it. It sits with the bottom of its
V one pixel left of and nine above where the DS's V ends. DIFFERENCES.md,
"The Talk tick is half size".

The output is the game's data: it is written under src/aa_gen/, which is
never committed, and carries the stamp the commit guard refuses.
"""
import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.dirname(HERE)
sys.path.insert(0, HERE)

from aa_rom import Rom, RomError            # noqa: E402
import aa_record_art                        # noqa: E402
import struct                               # noqa: E402

OUT = os.path.join(REPO, 'src', 'aa_gen', 'aa_talk_mark_gen.h')

KIND = 0x6B
PALETTE = 7
PALETTE_AT = 0x01AB0F94         # /data.bin, the Talk screen's load
X, DY = 2, -8                   # the DS's, for its 32 x 32 art
SHIFT_X, SHIFT_Y = -1, -9       # the half-size V's bottom from the DS's


def lowest_left(art):
    """The bottom of the tick's V: the lowest row's leftmost pixel."""
    pts = [(x, y) for y, row in enumerate(art) for x, c in enumerate(row) if c]
    y = max(p[1] for p in pts)
    return min(p[0] for p in pts if p[1] == y), y


def half_size(art, outline):
    """The fill shrunk two to one and outlined afresh, a pixel all round."""
    h, w = len(art), len(art[0])
    s = max(w, h) // 2 + 2
    fill = [[0] * s for _ in range(s)]
    for y in range(h // 2):
        for x in range(w // 2):
            blk = [art[2 * y + j][2 * x + i] for j in (0, 1) for i in (0, 1)]
            red = [c for c in blk if c and c != outline]
            if len(red) >= 2:
                fill[y + 1][x + 1] = max(sorted(set(red)), key=red.count)
    out = [row[:] for row in fill]
    for y in range(s):
        for x in range(s):
            if not fill[y][x] and any(
                    0 <= y + j < s and 0 <= x + i < s and fill[y + j][x + i]
                    for j in (-1, 0, 1) for i in (-1, 0, 1)):
                out[y][x] = outline
    return out


def main(argv):
    if argv:
        print(__doc__.strip().split('\n\n')[1], file=sys.stderr)
        return 2
    try:
        src = aa_record_art.Src(Rom.open())
        w, h, rows = src.kind(KIND)
        pal = list(struct.unpack_from('<16H', src.data, PALETTE_AT))
    except (RomError, ValueError) as e:
        print(f'aa_talk_mark_gen: {e}', file=sys.stderr)
        return 1
    if w % 2 or w > 64 or h > 64:
        print(f'aa_talk_mark_gen: kind {KIND:#x} is {w} x {h}', file=sys.stderr)
        return 1
    whites = [i for i in range(1, 16) if pal[i] & 0x7FFF == 0x7FFF]
    if not whites:
        print('aa_talk_mark_gen: no white in the palette for the outline', file=sys.stderr)
        return 1
    art = [list(r[:w]) for r in rows[:h]]
    vx, vy = lowest_left(art)
    small = half_size(art, whites[0])
    hvx, hvy = lowest_left(small)
    x0 = X + vx + SHIFT_X - hvx
    dy0 = DY + vy + SHIFT_Y - hvy
    w = h = len(small)
    px = bytearray()
    for r in small:
        for x in range(0, w, 2):
            px.append(r[x] | r[x + 1] << 4)

    stamp = 'DO NOT' + ' COMMIT:'
    lines = [
        f'// {stamp} generated from the user\'s ROM by tools/aa_talk_mark_gen.py.',
        '',
        '#ifndef __AA_TALK_MARK_GEN_H__',
        '#define __AA_TALK_MARK_GEN_H__',
        '',
        '#include <stdint.h>',
        '',
        f'#define AA_TALK_MARK_W  {w}',
        f'#define AA_TALK_MARK_H  {h}',
        f'#define AA_TALK_MARK_X  {x0}',
        f'#define AA_TALK_MARK_DY ({dy0})',
        '',
        '// 4 bits a pixel, low nibble left; index 0 is transparent.',
        f'static const uint8_t aa_talk_mark[{len(px)}] = {{',
    ]
    for i in range(0, len(px), 16):
        lines.append('\t' + ', '.join(f'0x{b:02X}' for b in px[i:i + 16]) + ',')
    lines += [
        '};',
        '',
        '// OBJ palette 7 as the Talk screen loads it, in the Loopy\'s r<<10|g<<5|b.',
        'static const uint16_t aa_talk_mark_pal[16] = {',
        '\t' + ', '.join(f'0x{aa_record_art.ds_to_loopy(c):04X}' for c in pal[:8]) + ',',
        '\t' + ', '.join(f'0x{aa_record_art.ds_to_loopy(c):04X}' for c in pal[8:]) + ',',
        '};',
        '',
        '#endif',
        '',
    ]
    os.makedirs(os.path.dirname(OUT), exist_ok=True)
    with open(OUT, 'w', encoding='utf-8', newline='\n') as f:
        f.write('\n'.join(lines))
    print(f'aa_talk_mark_gen: kind {KIND:#x} at half size, {w} x {h} at ({x0}, y{dy0:+d}), '
          f'palette {PALETTE}')
    return 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
