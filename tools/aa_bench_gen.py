#!/usr/bin/env python3
# Loopy Attorney
# Copyright (C) 2026 Derek Quenneville
# SPDX-License-Identifier: GPL-2.0-or-later
"""Write src/aa_gen/aa_bench.h: one packed picture for the decoder's timing
ROM (make BENCH=inflate).

    python3 tools/aa_bench_gen.py [PICTURE_ID]

The picture (default: ID 1, a 256x192 picture of 256 colours) comes from
the user's ROM through the game's own picture table.  It is stored the way
the cartridge will store pictures: the palette already in the Loopy's
colour order (red in the high bits; the DS keeps blue there), then the
pixels in row order, one byte each, the whole packed as raw DEFLATE.  The
header also carries the unpacked length and its FNV-1a hash, so the ROM can
tell a wrong decode from a right one.

The output is the game's art: it is written under src/aa_gen/, which is
never committed, and carries the stamp the commit guard refuses.
"""
import os
import struct
import sys
import zlib

import aa_census
import aa_codec
import aa_gfx
import aa_lz
from aa_arc import Archive
from aa_rom import Rom, RomError

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.dirname(HERE)
OUT = os.path.join(REPO, 'src', 'aa_gen', 'aa_bench.h')


def fnv1a(data):
    h = 0x811C9DC5
    for b in data:
        h = ((h ^ b) * 0x01000193) & 0xFFFFFFFF
    return h


def loopy_palette(raw):
    """DS colours (0BBBBBGGGGGRRRRR, little-endian) -> the Loopy's
    (0RRRRRGGGGGBBBBB), big-endian as the SH-1 reads them."""
    out = bytearray()
    for i in range(len(raw) // 2):
        w = raw[2 * i] | (raw[2 * i + 1] << 8)
        r, g, b = w & 31, (w >> 5) & 31, (w >> 10) & 31
        out += struct.pack('>H', (r << 10) | (g << 5) | b)
    return bytes(out)


def main(argv):
    pic = int(argv[0], 0) if argv else 1
    try:
        rom = Rom.open()
    except RomError as e:
        print(f'aa_bench_gen: {e}', file=sys.stderr)
        return 1
    data = rom.file('/data.bin')
    arm9, base = rom.arm9(), rom.arm9_base
    off, size, flags, variant = aa_gfx.picture_records(rom)[pic]
    if variant != aa_gfx.NO_VARIANT:
        off, size = struct.unpack_from(
            '<2I', arm9, facts(rom)['VARIANT_TABLE'] + 8 * variant - base)
    if flags & aa_gfx.FLAG_4BPP:
        print(f'aa_bench_gen: picture {pic:#x} is a 16-colour one; the bench '
              f'wants 256 colours', file=sys.stderr)
        return 1
    arc = Archive(data, off)
    body = b''.join(aa_codec.decode(arc.entry(k)) for k in range(1, len(arc)))
    width, height, pixels = aa_gfx.untile(body, False)
    if (width, height) != (256, 192):
        print(f'aa_bench_gen: picture {pic:#x} is {width}x{height}, not '
              f'256x192', file=sys.stderr)
        return 1
    raw = loopy_palette(arc.entry(0)) + pixels
    c = zlib.compressobj(9, zlib.DEFLATED, -15, 9)
    packed = c.compress(raw) + c.flush()
    # The same bytes under the cartridge's plain LZSS (platform/lp_lz.c), for
    # the bench to time beside DEFLATE: a worse ratio, but no bit stream and
    # so no variable shifts, which the SH-1 has to call out for.
    lzss = aa_lz.compress(raw)
    assert aa_lz.decompress(lzss, len(raw)) == raw

    stamp = 'DO NOT' + ' COMMIT:'       # split so this file does not carry it
    lines = [
        f'// {stamp} generated from the user\'s ROM by tools/aa_bench_gen.py.',
        '//',
        f'// Picture {pic:#x}: a {len(arc.entry(0))}-byte palette (Loopy colour '
        f'order, big-endian)',
        f'// and {width}x{height} pixels in row order, packed as raw DEFLATE.',
        '',
        '#ifndef __AA_BENCH_H__',
        '#define __AA_BENCH_H__',
        '',
        '#include <stdint.h>',
        '',
        f'#define AA_BENCH_PICTURE   {pic:#x}',
        f'#define AA_BENCH_PALETTE   {len(arc.entry(0))}u',
        f'#define AA_BENCH_RAW_LEN   {len(raw)}u',
        f'#define AA_BENCH_RAW_FNV1A 0x{fnv1a(raw):08x}u',
        '',
        'static const uint8_t aa_bench_packed[] = {',
    ]
    for i in range(0, len(packed), 16):
        lines.append('\t' + ', '.join(f'0x{b:02x}' for b in packed[i:i + 16]) + ',')
    lines += ['};', '', '// The same bytes packed with tools/aa_lz.py.',
              'static const uint8_t aa_bench_lzss[] = {']
    for i in range(0, len(lzss), 16):
        lines.append('\t' + ', '.join(f'0x{b:02x}' for b in lzss[i:i + 16]) + ',')
    lines += ['};', '', '#endif', '']
    os.makedirs(os.path.dirname(OUT), exist_ok=True)
    with open(OUT, 'w', encoding='utf-8', newline='\n') as fh:
        fh.write('\n'.join(lines))
    print(f'{OUT}: picture {pic:#x}, {len(raw)} bytes raw, {len(packed)} '
          f'DEFLATE, {len(lzss)} LZSS')
    return 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
