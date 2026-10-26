#!/usr/bin/env python3
# Loopy Attorney
# Copyright (C) 2026 Derek Quenneville
# SPDX-License-Identifier: GPL-2.0-or-later
"""Write src/aa_gen/aa_piece_gen.h: the touch screen's 69 pieces.

    python3 tools/aa_piece_gen.py

The interface's plates -- Court Record, Back, the pan arrows, the
statement arrows, Press and Present, the tabs -- are 69 records of 0x20
bytes at 0x020B5764 (notes\\docs\\input.md, "The piece table"), and
sub_02038E88 runs each one's eight-phase machine over them every frame.
What that machine reads from a record, and what this bakes:

    +0x00  u32  kind        what it draws (the art's number)
    +0x04  u16  group
    +0x06  u16  x, y        where it rests
    +0x0A  u16  x2, y2      its element's and the hit tests' origin
                            (0x02039050, 0x02039208, ..), 12 px below
                            the rest for 14 pieces
    +0x0E  u16  w, h
    +0x12  u8   direction   0 up, 1 down, 2 left, 3 right, 4 none
    +0x13  s8   step        pixels a frame (always 4)
    +0x14  u8   frames      how many; 0 arrives at once
    +0x18  u32  handler     the routine the element fires; 0 for none
    +0x1C  u16  hit kind    the element's: 0 tap, 1 tap-or-press
    +0x1E  u16  pad bits    the pad keys that press it (0x100 R, 2 B...)

sub_020399D8 (coming in) starts the piece `frames * step` away along
`direction` and moves it back; sub_020398DC (going) reverses the step.
The handler is an ARM9 address the port cannot call; it is baked as a
yes/no, because a piece with none never takes an element.

The output is derived from the user's ROM: it goes under src/aa_gen/,
which is never committed, and carries the stamp the commit guard refuses.
"""
import os
import struct
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.dirname(HERE)
sys.path.insert(0, HERE)

from aa_facts import facts                  # noqa: E402
from aa_rom import Rom, RomError            # noqa: E402

OUT = os.path.join(REPO, 'src', 'aa_gen', 'aa_piece_gen.h')
# The table: PIECE_TABLE in tools/aa_facts.py.
COUNT = 69
STRIDE = 0x20


def main(argv):
    try:
        rom = Rom.open()
    except RomError as e:
        print(f'aa_piece_gen: {e}', file=sys.stderr)
        return 1
    arm9, base = rom.arm9(), rom.arm9_base
    table = facts(rom)['PIECE_TABLE']
    rows = []
    for n in range(COUNT):
        rec = arm9[table + n * STRIDE - base:table + (n + 1) * STRIDE - base]
        kind, group, x, y, x2, y2, w, h = struct.unpack_from('<IHHHHHHH', rec, 0)
        direction = rec[0x12]
        step = struct.unpack_from('<b', rec, 0x13)[0]
        frames = rec[0x14]
        handler, hit, bits = struct.unpack_from('<IHH', rec, 0x18)
        if direction > 4:
            print(f'aa_piece_gen: piece {n} has direction {direction}',
                  file=sys.stderr)
            return 1
        if step != 4:
            print(f'aa_piece_gen: piece {n} steps by {step}, not 4',
                  file=sys.stderr)
            return 1
        if hit > 2:
            print(f'aa_piece_gen: piece {n} has hit kind {hit}',
                  file=sys.stderr)
            return 1
        if handler and not (base <= handler < base + len(arm9)):
            print(f'aa_piece_gen: piece {n} has handler {handler:#010x} '
                  'outside the ARM9', file=sys.stderr)
            return 1
        rows.append((kind, group, x, y, x2, y2, w, h, direction, step, frames,
                     1 if handler else 0, hit, bits))
    stamp = 'DO NOT' + ' COMMIT:'
    lines = [
        f"// {stamp} generated from the user's ROM by tools/aa_piece_gen.py.",
        '',
        '#ifndef __AA_PIECE_GEN_H__',
        '#define __AA_PIECE_GEN_H__',
        '',
        '#include <stdint.h>',
        '',
        "// The touch screen's 69 pieces (tools/aa_piece_gen.py).",
        f'#define AA_PIECE_ROWS {COUNT}u',
        '',
        'typedef struct AaPieceRow {',
        '\tuint8_t kind;                   // the art',
        '\tuint8_t group;',
        '\tint16_t x, y;                   // where it rests',
        '\t// +0x0A, +0x0C: the origin of its element and of the hit tests',
        '\t// (sub_02038E88, 0x02039050), which is not always where it rests',
        '\tint16_t hx, hy;',
        '\tuint8_t w, h;',
        '\tuint8_t direction;              // 0 up, 1 down, 2 left, 3 right, 4 none',
        '\tuint8_t step;                   // pixels a frame',
        '\tuint8_t frames;                 // frames in or out; 0 at once',
        '\tuint8_t handler;                // it takes an element',
        '\tuint8_t hit;                    // the element\'s kind',
        '\tuint16_t pad;                   // the pad keys that press it',
        '} AaPieceRow;',
        '',
        f'static const AaPieceRow aa_piece_rows[{COUNT}] = {{',
    ]
    for r in rows:
        kind, group, x, y, hx, hy, w, h, d, st, fr, hd, hit, bits = r
        lines.append(f'\t{{ {kind}u, {group}u, {x}, {y}, {hx}, {hy}, {w}u, {h}u, {d}u, '
                     f'{st}u, {fr}u, {hd}u, {hit}u, {bits:#06x}u }},')
    lines += ['};', '', '#endif', '']
    os.makedirs(os.path.dirname(OUT), exist_ok=True)
    with open(OUT, 'w', encoding='utf-8', newline='\n') as fh:
        fh.write('\n'.join(lines))
    with_handler = sum(1 for r in rows if r[11])
    print(f'{OUT}: {COUNT} pieces, {with_handler} with a handler')
    return 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
