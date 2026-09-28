#!/usr/bin/env python3
# Loopy Attorney
# Copyright (C) 2026 Derek Quenneville
# SPDX-License-Identifier: GPL-2.0-or-later
"""Write src/aa_gen/aa_static_gen.h: the Move screen's static.

    python3 tools/aa_static_gen.py

A place not yet visited shows no picture of its own on the DS but TV
static: sub_020569FC draws records 0xC6-0xC8 (thumb1d, thumb1e,
thumb1f) there (0x02058190..0x02058264), `0xC6 + counter / 5` with the
counter at 0x02314738 going round 15, and each frame shifted sideways
by a random 0..127 texels, wrapping (sub_0201A20C; the repeat flag
sub_02040A74 passes for these three records alone). They are format-3
containers, 128 x 128 at 4 bits with a grey ramp, at /data.bin
0x0287CC10, 0x0287EC44 and 0x02880C78 (tools/aa_census.py MOVE_FIXED);
the quad shows their top 94 rows, which is what is carried here --
unpacked, since a frame is drawn straight from the cartridge every
frame and the RAM has no room to unpack them into.

The output is the game's data: it is written under src/aa_gen/, which is
never committed, and carries the stamp the commit guard refuses.
"""
import os
import struct
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.dirname(HERE)
sys.path.insert(0, HERE)

import aa_census                            # noqa: E402
from aa_rom import Rom, RomError            # noqa: E402

OUT = os.path.join(REPO, 'src', 'aa_gen', 'aa_static_gen.h')
ROWS = 94
W = 128


def frames(data):
    out, pal = [], None
    for at in aa_census.MOVE_FIXED:
        fmt, w, h, bits, texels, pals = aa_census.container(data, at)
        if (w, h, bits) != (W, 128, 4):
            raise RomError(f'static at {at:#x}: {w} x {h} at {bits} bits')
        rows = texels[:ROWS * W // 2]
        for i, b in enumerate(rows):
            if not (b & 15) or not (b >> 4):
                raise RomError(f'static at {at:#x}: colour 0 in the shown rows '
                               f'(byte {i})')
        out.append(bytes(rows))
        p = [struct.unpack_from('<H', pals, 2 * c)[0] for c in range(16)]
        p = [((v & 31) << 10) | (((v >> 5) & 31) << 5) | ((v >> 10) & 31) for v in p]
        if pal is None:
            pal = p
        elif p != pal:
            raise RomError('the three static frames do not share a palette')
    return out, pal


def main(argv):
    if argv:
        print(__doc__.strip().split('\n\n')[1], file=sys.stderr)
        return 2
    try:
        fr, pal = frames(Rom.open().file('/data.bin'))
    except RomError as e:
        print(f'aa_static_gen: {e}', file=sys.stderr)
        return 1
    stamp = 'DO NOT' + ' COMMIT:'
    lines = [
        f'// {stamp} generated from the user\'s ROM by tools/aa_static_gen.py.',
        '',
        '#ifndef __AA_STATIC_GEN_H__',
        '#define __AA_STATIC_GEN_H__',
        '',
        '#include <stdint.h>',
        '',
        f'#define AA_STATIC_W      {W}',
        f'#define AA_STATIC_ROWS   {ROWS}',
        f'#define AA_STATIC_FRAMES {len(fr)}',
        '',
        '// 4 bits a pixel, low nibble left; no colour 0 in these rows.',
        f'static const uint8_t aa_static_pixels[{len(fr)}][{ROWS * W // 2}] = {{',
    ]
    for f in fr:
        lines.append('\t{')
        for i in range(0, len(f), 24):
            lines.append('\t\t' + ''.join(f'0x{b:02X},' for b in f[i:i + 24]))
        lines.append('\t},')
    lines += ['};', '',
              '// Their grey ramp, the Loopy\'s order.',
              'static const uint16_t aa_static_palette[16] = {',
              '\t' + ' '.join(f'0x{v:04X}u,' for v in pal),
              '};', '', '#endif', '']
    os.makedirs(os.path.dirname(OUT), exist_ok=True)
    with open(OUT, 'w', encoding='utf-8', newline='\n') as fh:
        fh.write('\n'.join(lines))
    print(f'wrote {OUT}: {len(fr)} frames of {ROWS * W // 2} bytes')
    return 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
