#!/usr/bin/env python3
# Loopy Attorney
# Copyright (C) 2026 Derek Quenneville
# SPDX-License-Identifier: GPL-2.0-or-later
"""Write src/aa_gen/aa_record_art_gen.h: the court record's art.

    python3 tools/aa_record_art_gen.py

The DS's touch screen under the record's list and detail -- a courthouse
picture with the record's furniture on it -- as tools/aa_record_art.py
takes it from the ROM: the backdrop and the pieces as two DEFLATE
streams, the pieces' table, the placements of the sixteen variants (list
or detail, Evidence or Profiles, with or without Check and Present), and
the five banks (the backdrop's, its striped twin, the furniture's three).
platform/lp_record.c composes a variant into the backdrop buffer once.

The output is the game's data: it is written under src/aa_gen/, which is
never committed, and carries the stamp the commit guard refuses.
"""
import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.dirname(HERE)
sys.path.insert(0, HERE)

import aa_record_art                        # noqa: E402
from aa_rom import Rom, RomError            # noqa: E402

OUT = os.path.join(REPO, 'src', 'aa_gen', 'aa_record_art_gen.h')


def c_bytes(name, data):
    lines = [f'static const uint8_t {name}[{len(data)}] = {{']
    for i in range(0, len(data), 24):
        lines.append('\t' + ''.join('0x%02X,' % b for b in data[i:i + 24]))
    return lines + ['};']


def main(argv):
    if argv:
        print(__doc__.strip().split('\n\n')[1], file=sys.stderr)
        return 2
    try:
        art = aa_record_art.record_art(Rom.open())
    except (RomError, ValueError) as e:
        print(f'aa_record_art_gen: {e}', file=sys.stderr)
        return 1
    names = art['names']
    index = {n: i for i, n in enumerate(names)}
    bpx = art['backdrop'][0]
    blob, offs = b'', []
    for n in names:
        offs.append(len(blob))
        blob += art['pieces'][n][2]
    banks = [art['backdrop_bank'], art['stripe_bank']] + art['banks']
    used = [max(i for i, c in enumerate(b) if c) + 1 for b in banks]
    name_bank = min(range(2, len(banks)), key=lambda k: used[k])
    free_slot = used[name_bank]

    stamp = 'DO NOT' + ' COMMIT:'       # split so this file does not carry it
    lines = [
        f'// {stamp} generated from the user\'s ROM by tools/aa_record_art_gen.py.',
        '',
        '#ifndef __AA_RECORD_ART_GEN_H__',
        '#define __AA_RECORD_ART_GEN_H__',
        '',
        '#include <stdint.h>',
        '',
        '// 4bpp, two pixels a byte, the left one in the low nibble; rows of',
        '// (w + 1) / 2 bytes. The backdrop is 256 x 192; its index 0 is never',
        '// shown (every variant covers it).',
        f'#define AA_RECART_BACKDROP_RAW {len(bpx)}u',
        f'#define AA_RECART_PIECES_RAW   {len(blob)}u',
        f'#define AA_RECART_PIECES       {len(names)}u',
        f'#define AA_RECART_BANKS        {len(banks)}u   // backdrop, stripes, furniture 0..',
        '// The furniture bank with the most unused entries, and its first: the',
        '// list lays its name\'s colours there (platform/lp_record.c).',
        f'#define AA_RECART_NAME_BANK    {name_bank}u',
        f'#define AA_RECART_FREE_SLOT    {free_slot}u',
        '',
    ] + [f'#define AA_RECART_P_{n.upper():14s} {i}u' for i, n in enumerate(names)] + [
        '',
        'typedef struct AaRecArtPiece {',
        '\tuint16_t off;                   // into the unpacked pieces',
        '\tuint8_t w, h;',
        '\tuint8_t bank;                   // 0.. into aa_recart_bank from 2',
        '} AaRecArtPiece;',
        '',
        '// A window at (x, y) of w x h: larger than its piece repeats it,',
        '// smaller crops it; flip 1 across, 2 down.',
        'typedef struct AaRecArtPlace {',
        '\tint16_t x, y;',
        '\tuint8_t w, h;',
        '\tuint8_t piece, flip;',
        '} AaRecArtPlace;',
        '',
        f'static const AaRecArtPiece aa_recart_piece[{len(names)}] = {{',
    ]
    for n, off in zip(names, offs):
        w, h, _px, b = art['pieces'][n]
        lines.append(f'\t{{ {off}u, {w}u, {h}u, {b}u }},   // {n}')
    lines += ['};', '',
              f'static const uint16_t aa_recart_bank[{len(banks)}][16] = {{']
    for b in banks:
        lines.append('\t{ ' + ', '.join('0x%04X' % c for c in b) + ' },')
    # The places in shared segments -- the 3D layer by screen, the title by
    # tab, the rail studs, the frame by button set, the plates -- and each
    # variant the segments it draws, back to front.
    places, segs, seg_of, var_segs = [], [], {}, []
    for v in art['segments']:
        ids = []
        for key, pl in v:
            if key not in seg_of:
                seg_of[key] = len(segs)
                segs.append((len(places), len(pl)))
                places += pl
            ids.append(seg_of[key])
        var_segs.append(ids)
    per = max(len(ids) for ids in var_segs)
    lines += ['};', '',
              f'#define AA_RECART_SEGS_PER {per}u',
              f'static const uint16_t aa_recart_segment[{len(segs)}][2] = {{',
              '\t' + ' '.join(f'{{ {a}, {c} }},' for a, c in segs), '};', '',
              '// The variants, by detail << 3 | profiles << 2 | check << 1 | present:',
              '// their segments, back to front; 0xFF ends.',
              f'static const uint8_t aa_recart_variant[16][{per}] = {{']
    for ids in var_segs:
        lines.append('\t{ ' + ', '.join(str(i) for i in ids + [255] * (per - len(ids))) + ' },')
    lines += ['};', '',
              f'static const AaRecArtPlace aa_recart_place[{len(places)}] = {{']
    for name, x, y, flip, w, h in places:
        if not (0 < w < 256 and 0 < h < 256):
            print(f'aa_record_art_gen: {name} at {x}, {y}, {w} x {h} does not fit the table',
                  file=sys.stderr)
            return 1
        lines.append(f'\t{{ {x}, {y}, {w}u, {h}u, {index[name]}u, {flip}u }},   // {name}')
    lines += ['};', '']
    zb, zp = aa_record_art.deflate(bpx), aa_record_art.deflate(blob)
    lines += c_bytes('aa_recart_backdrop_z', zb) + ['']
    lines += c_bytes('aa_recart_pieces_z', zp) + ['', '#endif', '']
    os.makedirs(os.path.dirname(OUT), exist_ok=True)
    with open(OUT, 'w', encoding='utf-8', newline='\n') as fh:
        fh.write('\n'.join(lines))
    print(f'{OUT}: {len(names)} pieces, {len(places)} places, '
          f'{len(zb) + len(zp)} bytes packed')
    return 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
