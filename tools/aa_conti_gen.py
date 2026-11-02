#!/usr/bin/env python3
# Loopy Attorney
# Copyright (C) 2026 Derek Quenneville
# SPDX-License-Identifier: GPL-2.0-or-later
"""Write src/aa_gen/aa_conti_gen.h: the Continue screen's "LOAD" panel, the
save question's "SAVE" one, and the save question's hint under it.

    python3 tools/aa_conti_gen.py

The title's Continue (touch state 01 mode 4) shows the save's details
on a panel of its own: texture `conti2` (piece 0x61 of the table at
0x020B990C, its name at 0x020B7094), drawn by mode 4's frame routine
0x0204A86C through sub_02040ED0 flat at (x, 0), 256 x 128 -- loaded by
sub_02042FE8 from /data.bin 0x0257B4CC in English (0x0204A3A0), 0x4034
bytes: a format-3 container, 4 bits a pixel, one sixteen-colour
palette. The picture is a dark red rounded box with a bevelled border
and "LOAD" in green letters; everything round it is colour 0, the green
key.

The save question (touch state 0F) and the erase prompt (1C) have one
of their own, plate 3, the same piece drawn at (x, 8): slot +3 of their
table, English (language 1) at 0x02577498 (notes\\docs\\menu.md), the
same box saying "SAVE", in the same sixteen colours (checked here).

The port carries each box alone -- BOX_X..BOX_X + BOX_W - 1 by
BOX_Y..BOX_Y + BOX_H - 1 of the texture, checked here to hold every
pixel that is not colour 0 -- run-length coded a row at a time, since it
is drawn straight from the cartridge (the RAM has no room to unpack it
into) and is mostly one flat red: a byte a run, the colour in the low
nibble and the run's length less one in the high (1 to 15), a run of 16
or more as the high nibble 15 and a second byte with the length less 16,
no run past its row's end.

The output is the game's data: it is written under src/aa_gen/, which is
never committed, and carries the stamp the commit guard refuses.
"""
import os
import struct
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.dirname(HERE)
sys.path.insert(0, HERE)

from aa_rom import Rom, RomError            # noqa: E402
from aa_census import container             # noqa: E402

OUT = os.path.join(REPO, 'src', 'aa_gen', 'aa_conti_gen.h')

CONTI2 = 0x0257B4CC             # /data.bin, English (0x0204A3A0)
SAVE2 = 0x02577498              # 0F's and 1C's slot +3, English
CONTI2_LEN = 0x4034
BOX_X, BOX_Y, BOX_W, BOX_H = 29, 5, 198, 86


def texture(data, at, name):
    blob = data[at:at + CONTI2_LEN]
    if len(blob) != CONTI2_LEN:
        raise RomError(f'{name} runs off the end of /data.bin')
    fmt, w, h, bits, texels, pals = container(blob)
    if (w, h, bits) != (256, 128, 4):
        raise RomError(f'{name} is {w} x {h} at {bits} bits, not 256 x 128 at 4')

    def px(x, y):
        b = texels[y * (w // 2) + x // 2]
        return (b >> 4) if x & 1 else (b & 15)

    for y in range(h):
        for x in range(w):
            inside = BOX_X <= x < BOX_X + BOX_W and BOX_Y <= y < BOX_Y + BOX_H
            if px(x, y) and not inside:
                raise RomError(f'{name} has a pixel at ({x}, {y}) outside the box')
    return px, pals


RUN_LONG = 16                   # a run this long or longer takes a second byte
RUN_MAX = RUN_LONG + 255


def run_bytes(c, n):
    """A run's bytes: the colour in the low nibble and the length less one
    in the high, 1 to 15; 16 and up as the high nibble 15 and a second byte,
    the length less 16 (platform/lp_window.c, Runs)."""
    if n < RUN_LONG:
        return bytes((c | (n - 1) << 4,))
    return bytes((c | 15 << 4, n - RUN_LONG))


def runs(px, box=(BOX_X, BOX_Y, BOX_W, BOX_H)):
    bx, by, bw, bh = box
    out = bytearray()
    used = set()
    for y in range(by, by + bh):
        x = bx
        while x < bx + bw:
            c = px(x, y)
            n = 1
            while n < RUN_MAX and x + n < bx + bw and px(x + n, y) == c:
                n += 1
            out += run_bytes(c, n)
            used.add(c)
            x += n
    return bytes(out), used


# **The save question's hint** (0F's plate 0, piece 0x8D at (x, 0x9C):
# "Press START at anytime during the game to save your data."): slot +2 of
# its table, sai_0a, English at 0x0254D57C (notes\\docs\\menu.md), 256 x 32
# at 4 bits. Three colours (an outline, white, a light blue), carried in
# the panel's own bank at HINT_FIRST.. (the panels use none of them,
# checked here); its pixels inside HINT_BOX, checked too.
SAI_0A = 0x0254D57C
SAI_0A_LEN = 0x1034
HINT_BOX = (4, 1, 179, 28)
HINT_FIRST = 9


def hint(data, panel_used):
    blob = data[SAI_0A:SAI_0A + SAI_0A_LEN]
    if len(blob) != SAI_0A_LEN:
        raise RomError('sai_0a runs off the end of /data.bin')
    fmt, w, h, bits, texels, pals = container(blob)
    if (w, h, bits) != (256, 32, 4):
        raise RomError(f'sai_0a is {w} x {h} at {bits} bits, not 256 x 32 at 4')

    def raw(x, y):
        b = texels[y * (w // 2) + x // 2]
        return (b >> 4) if x & 1 else (b & 15)

    bx, by, bw, bh = HINT_BOX
    colours = set()
    for y in range(h):
        for x in range(w):
            if raw(x, y):
                colours.add(raw(x, y))
                if not (bx <= x < bx + bw and by <= y < by + bh):
                    raise RomError(f'sai_0a has a pixel at ({x}, {y}) outside its box')
    top = max(colours)
    if set(range(HINT_FIRST, HINT_FIRST + top)) & set(panel_used):
        raise RomError('the hint\'s colours would land on the panels\'')

    def px(x, y):
        v = raw(x, y)
        return HINT_FIRST - 1 + v if v else 0

    out, _ = runs(px, HINT_BOX)
    return out, palette(pals)[1:top + 1]


def palette(pals):
    pal = []
    for c in range(16):
        v = struct.unpack_from('<H', pals, 2 * c)[0]
        r, g, b = v & 31, (v >> 5) & 31, (v >> 10) & 31
        pal.append((r << 10) | (g << 5) | b)
    return pal


def panels(data):
    load, load_pals = texture(data, CONTI2, 'conti2')
    save, save_pals = texture(data, SAVE2, 'the SAVE conti2')
    if save_pals != load_pals:
        raise RomError('the SAVE panel has colours of its own')
    load_runs, used = runs(load)
    save_runs, used_save = runs(save)
    return load_runs, save_runs, palette(load_pals), sorted((used | used_save) - {0})


def array(name, blob):
    lines = [f'static const uint8_t {name}[{len(blob)}] = {{']
    for i in range(0, len(blob), 24):
        lines.append('\t' + ''.join(f'0x{b:02X},' for b in blob[i:i + 24]))
    return lines + ['};', '']


def main(argv):
    if argv:
        print(__doc__.strip().split('\n\n')[1], file=sys.stderr)
        return 2
    try:
        data = Rom.open().file('/data.bin')
        load_runs, save_runs, pal, used = panels(data)
        hint_runs, hint_pal = hint(data, used)
    except RomError as e:
        print(f'aa_conti_gen: {e}', file=sys.stderr)
        return 1

    stamp = 'DO NOT' + ' COMMIT:'
    lines = [
        f'// {stamp} generated from the user\'s ROM by tools/aa_conti_gen.py.',
        '',
        '#ifndef __AA_CONTI_GEN_H__',
        '#define __AA_CONTI_GEN_H__',
        '',
        '#include <stdint.h>',
        '',
        '// The panels: the box of conti2, at its place in the texture.',
        f'#define AA_CONTI_X {BOX_X}',
        f'#define AA_CONTI_Y {BOX_Y}',
        f'#define AA_CONTI_W {BOX_W}',
        f'#define AA_CONTI_H {BOX_H}',
        '',
        '// A byte a run, a row at a time: the colour (0 transparent) in the',
        '// low nibble, the length less one in the high. LOAD, then SAVE.',
    ]
    lines += array('aa_conti_runs', load_runs)
    lines += array('aa_save_runs', save_runs)
    lines += [f'// Their sixteen colours in the Loopy\'s order; used: {used}.',
              'static const uint16_t aa_conti_palette[16] = {',
              '\t' + ' '.join(f'0x{v:04X}u,' for v in pal),
              '};', '',
              '// The save question\'s hint (sai_0a): its box in the plate, its runs',
              f'// (the colours at {HINT_FIRST}.. of the same bank) and those colours.',
              f'#define AA_HINT_X {HINT_BOX[0]}',
              f'#define AA_HINT_Y {HINT_BOX[1]}',
              f'#define AA_HINT_W {HINT_BOX[2]}',
              f'#define AA_HINT_H {HINT_BOX[3]}',
              f'#define AA_HINT_FIRST {HINT_FIRST}',
              f'#define AA_HINT_COLOURS {len(hint_pal)}']
    lines += array('aa_hint_runs', hint_runs)
    lines += [f'static const uint16_t aa_hint_palette[{len(hint_pal)}] = {{',
              '\t' + ' '.join(f'0x{v:04X}u,' for v in hint_pal),
              '};', '', '#endif', '']

    os.makedirs(os.path.dirname(OUT), exist_ok=True)
    with open(OUT, 'w', encoding='utf-8', newline='\n') as fh:
        fh.write('\n'.join(lines))
    print(f'wrote {OUT}: LOAD {len(load_runs)} bytes, SAVE {len(save_runs)}, '
          f'hint {len(hint_runs)}, colours {used}')
    return 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
