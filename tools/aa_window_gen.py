#!/usr/bin/env python3
# Loopy Attorney
# Copyright (C) 2026 Derek Quenneville
# SPDX-License-Identifier: GPL-2.0-or-later
"""Write src/aa_gen/aa_window_gen.h: the text window's box and name tags.

    python3 tools/aa_window_gen.py

## The box

The dialogue box is a **nine-patch of 8x8 tiles**, and the original draws
it by writing one byte a cell into the script context's tilemap
(`sub_0201AA98`, from the table `WINDOW_MAP_EN`; `notes\\docs\\text.md`):

    row 16   02 08 08 ... 08 03      corners and the top edge
    rows 17-22  06 01 01 ... 01 07   sides and the body
    row 23   04 09 09 ... 09 05      corners and the bottom edge

-- so rows 16 to 23 of a 32-cell row, which is **y = 128..191, the whole
width of the screen**. (The Japanese box starts two rows lower and is six
rows tall; the English one is what this port draws.)

The tiles are the second of `state3_sub0`'s four fixed transfers,
`/data.bin 0x01A807D4 -> 0, 0x1000 bytes, slot 0x12`, and the box and the
tag's joining row use the first fifteen of the 128.

## The name tag

`sub_0201ABB0(ctx, speaker, side)`: the art for speaker *s* is at

    0x01A87454 + (s % 5) * 0xC0 + (s / 5) * 0x800

with the second row of six tiles `0x400` further on, and it goes in three
rows of six cells at **column 0 or 26** -- rows 14, 15 and 16 in English:

    row 14      54 55 56 57 58 59        the tag's top half
    row 15      5A 5B 5C 5D 5E 5F        its bottom half
    row 16      0A 0B 0B 0B 0B 0C        the join, left
       or       0D 0B 0B 0B 0B 0E        the join, right

`0xA80 / 0x20 = 0x54` and `0xB40 / 0x20 = 0x5A` -- the transfers'
destinations are exactly the tile numbers the map rows name, which is the
check that the two halves of this reading agree.

Only the speakers cases 1-4 name are emitted: opcode `0E` carries the
speaker in its high byte, and there are **38 of them**, one of which is 0
(no tag at all). Rendered and read: Phoenix, Maya, Mia, Judge, Edgeworth,
Gumshoe, and so on -- `screenshots\\m4-nametags.png`.

## The one palette

Measured here rather than assumed: the box uses colours 0, 1, 2 and 3 of
the window's sixteen, the joining tiles the same, and the tags 0 and
2..7. **Seven colours in all**, and the text layer's own bank has eight
free -- the font's ink lands on 3, 6, 9 and 12 (`docs\\text.md`) -- so the
window and its tags cost the Loopy's one 256-entry palette **nothing**.
That is not a small thing: the palette split (DIFFERENCES.md,
"Backgrounds have 176 colours") has every other entry spoken for.

The assignment is emitted as a table rather than an arithmetic rule,
because it is no longer one.

The output is the game's data: it goes under src/aa_gen/, which is never
committed, and carries the stamp the commit guard refuses.
"""
import os
import struct
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.dirname(HERE)
sys.path.insert(0, HERE)

import aa_census                             # noqa: E402
import aa_deflate                            # noqa: E402
import aa_script                             # noqa: E402
from aa_facts import facts                   # noqa: E402
from aa_mes import Script                    # noqa: E402
from aa_rom import Rom, RomError             # noqa: E402

OUT = os.path.join(REPO, 'src', 'aa_gen', 'aa_window_gen.h')

TILES = 0x01A807D4              # /data.bin: state3_sub0's second transfer
# The reveal panel's layout: sub_0201B04C's table for slide kinds 5-8
# (literal 0x0201B35C), 12 rows of 34 cells, all palette 0. The panel is
# rows 2-11 and columns 4-29; with the map's cell (r, c) at screen
# (8c - 8, 8r + 32) (BG2 scrolled 8 across and -32 down, 0x02048ED8),
# that is 208 x 80 at (24, 48).
PANEL_TABLE = 0x020A7068        # the USA image's, for the header's comment; the
                                # table is read at each ROM's WINDOW_PANEL_TABLE
PANEL_ROW0, PANEL_COL0 = 2, 4
PANEL_ROWS, PANEL_COLS = 10, 26
PANEL_X, PANEL_Y = 8 * PANEL_COL0 - 8, 8 * PANEL_ROW0 + 32
PANEL_ENTRIES = (31, 30, 29)    # the characters' first bank's top entries
# The text sprites' palette: sub_020251E8 (the scene's font set-up,
# docs\frame.md) transfers these 0x20 bytes to OBJ palette 0, and the
# glyphs' ink is colour 3 + 3c for text colour c (docs\text.md): white,
# orange, blue and green, each the top of a three-step ramp.
TEXT_PALETTE = 0x01BCB354
PALETTE = 0x01A807B4            # opcode 1C mode 0's transfer, 0x20 bytes
TAGS = 0x01A87454               # the English name tags
TAG_BYTES = 0xC0                # six 4bpp tiles: one row of a tag
TAG_SECOND = 0x400              # ...and its other row, this far on
ROW0 = 16                       # the first tilemap row the box covers
ROWS = 8
COLS = 32
NTILES = 15                     # the box's nine, and the join's 0x0A..0x0E
ICONBOX_TILE0 = 0x30            # the item icon window's box: 0x30..0x38
ICONBOX_TILES = 9               # (sub_0202FF68, sub_0202FDDC), same block
TAG_ROW = 14                    # in English; the tag is three rows of six
TAG_COLS = 6
SPEAKERS = 128

# Which palette entries the window may use: the text layer's bank, less
# the font's ink (3, 6, 9, 12) and 0, which is transparent. The order is
# the order they are handed out in, so the box's three keep the entries
# they had before the tags needed any.
FREE = (13, 14, 15, 1, 2, 4, 5, 7, 8, 10, 11)
# The item icon window's fill (tile 0x38) is colour 13, grey 15/32; the
# box's own grey, colour 3, is 16/32. One entry serves both, and the
# bank has no room for two: the box's three browns (10, 11, 12) take
# three of the four the strip used to have, and the strip draws in the
# font's inks instead (platform/lp_strip.c).
MERGE = {13: 3}


def expand(raw, ink):
    """0x20 bytes of a 4bpp tile -> 64 palette entries, 0 transparent."""
    px = bytearray(64)
    for y in range(8):
        for b in range(4):
            v = raw[y * 4 + b]
            px[y * 8 + b * 2] = ink[v & 15]
            px[y * 8 + b * 2 + 1] = ink[v >> 4]
    return bytes(px)


def colours_of(raw):
    out = set()
    for v in raw:
        out.add(v & 15)
        out.add(v >> 4)
    return out


def speakers(rom):
    """The speakers cases 1-4 name (opcode 0E's high byte), 0 aside."""
    script = Script(rom.file('/mes_all.bin'))
    first, last = aa_census.CASES_1_TO_4
    out = set()
    for s in range(first, last + 1):
        msgs, _ = script.section(s)
        for i in msgs:
            for _off, op, a in aa_script.decode(msgs[i])[0]:
                if op == 0x0E:
                    out.add((a[0] >> 8) & 0x7F)
    out.discard(0)
    return sorted(out)


def tag_art(data, s):
    at = TAGS + (s % 5) * TAG_BYTES + (s // 5) * 0x800
    return data[at:at + TAG_BYTES] + \
        data[at + TAG_SECOND:at + TAG_SECOND + TAG_BYTES]


def main(argv):
    if argv:
        print(__doc__.strip().split('\n\n')[1], file=sys.stderr)
        return 2
    try:
        rom = Rom.open()
        data = rom.file('/data.bin')
        arm9, base = rom.arm9(), rom.arm9_base
        at = facts(rom)['WINDOW_MAP_EN'] - base
        who = speakers(rom)
    except RomError as e:
        print(f'aa_window_gen: {e}', file=sys.stderr)
        return 1

    rows = [arm9[at + 32 * r:at + 32 * (r + 1)] for r in range(ROWS)]
    used = set()
    for r in rows:
        used |= set(r)
    if max(used) >= NTILES:
        print(f'aa_window_gen: the box uses tile {max(used)}, past the '
              f'{NTILES} this emits', file=sys.stderr)
        return 1

    tags = [(s, tag_art(data, s)) for s in who]

    # Every colour the window, the join and the tags between them use.
    want = set()
    for t in list(range(NTILES)) + list(range(ICONBOX_TILE0, ICONBOX_TILE0 + ICONBOX_TILES)):
        want |= colours_of(data[TILES + t * 0x20:TILES + (t + 1) * 0x20])
    want -= set(MERGE)
    for _s, art in tags:
        want |= colours_of(art)
    want.discard(0)
    if len(want) > len(FREE):
        print(f'aa_window_gen: the window wants {len(want)} colours and the '
              f'text bank has {len(FREE)} to spare', file=sys.stderr)
        return 1
    ink = [0] * 16
    for i, c in enumerate(sorted(want)):
        ink[c] = FREE[i]
    for c, to in MERGE.items():
        ink[c] = ink[to]

    # **The case-end reveal's panel** (touch 01 mode 5, 0x02048ED8): a
    # nine-patch from the same tile block and palette, laid out by the
    # table sub_0201B04C reads (PANEL_TABLE, 12 rows of 34 cells; the
    # panel is rows 2-11, columns 4-29). Its roles are read from the
    # table and checked to be a plain nine-patch. Its colours not already
    # in the box's cannot go in the text bank -- its last spare entry, 11,
    # is the strip's dark blue (platform/lp_main.c) -- so they take
    # entries of the characters' first bank, PANEL_ENTRIES, which nothing
    # uses at the title, and a list of their own that only the panel lays
    # (the box's showing mid-game must not touch a character's bank).
    panel_at = facts(rom)['WINDOW_PANEL_TABLE'] - base
    ptab = arm9[panel_at:panel_at + 2 * 34 * 12]
    cell = lambda r, c: struct.unpack_from('<H', ptab, 2 * (r * 34 + c))[0]
    panel = [[cell(PANEL_ROW0 + r, PANEL_COL0 + c) for c in range(PANEL_COLS)]
             for r in range(PANEL_ROWS)]
    for row in panel:
        for v in row:
            if v & 0xFC00:
                print(f'aa_window_gen: the panel\'s cell {v:#06x} flips or has '
                      f'a palette', file=sys.stderr)
                return 1
    roles = [panel[0][0], panel[0][1], panel[0][-1],
             panel[1][0], panel[1][1], panel[1][-1],
             panel[-1][0], panel[-1][1], panel[-1][-1]]
    for r, row in enumerate(panel):
        want_row = ([roles[0]] + [roles[1]] * (PANEL_COLS - 2) + [roles[2]] if r == 0
                    else [roles[6]] + [roles[7]] * (PANEL_COLS - 2) + [roles[8]]
                    if r == PANEL_ROWS - 1
                    else [roles[3]] + [roles[4]] * (PANEL_COLS - 2) + [roles[5]])
        if row != want_row:
            print(f'aa_window_gen: the panel\'s row {r} is not a nine-patch',
                  file=sys.stderr)
            return 1
    panel_tiles = [data[TILES + t * 0x20:TILES + (t + 1) * 0x20] for t in roles]
    extra = set()
    for raw in panel_tiles:
        extra |= colours_of(raw)
    extra -= want | set(MERGE) | {0}
    if len(extra) > len(PANEL_ENTRIES):
        print(f'aa_window_gen: the panel wants {len(extra)} colours of its '
              f'own and has {len(PANEL_ENTRIES)}', file=sys.stderr)
        return 1
    for i, c in enumerate(sorted(extra)):
        ink[c] = PANEL_ENTRIES[i]

    tiles = [expand(data[TILES + t * 0x20:TILES + (t + 1) * 0x20], ink)
             for t in range(NTILES)]
    iconbox = [data[TILES + t * 0x20:TILES + (t + 1) * 0x20]
               for t in range(ICONBOX_TILE0, ICONBOX_TILE0 + ICONBOX_TILES)]

    pal = data[PALETTE:PALETTE + 0x20]
    loopy = []
    for c in sorted(want):
        w = struct.unpack_from('<H', pal, 2 * c)[0]
        r, g, b = w & 31, (w >> 5) & 31, (w >> 10) & 31
        loopy.append((ink[c], (r << 10) | (g << 5) | b))

    # The tag's three rows of cells, from the ARM9 (docs\text.md).
    # Four rows of six at TAG_ROWS (tools/aa_facts.py; 0x020A6950 USA).
    rows_at = facts(rom)['TAG_ROWS'] - base
    tag_rows = {
        name: arm9[rows_at + 6 * i:rows_at + 6 * i + TAG_COLS]
        for i, name in enumerate(('top', 'bottom', 'join_left', 'join_right'))
    }
    # The join's tiles must be among the ones emitted above; the tag's own
    # two rows are the art, not the tile block, and are drawn from it.
    for side in ('join_left', 'join_right'):
        if max(tag_rows[side]) >= NTILES:
            print(f'aa_window_gen: the tag join uses tile '
                  f'{max(tag_rows[side])}', file=sys.stderr)
            return 1

    index = [0xFF] * SPEAKERS
    for i, (s, _art) in enumerate(tags):
        index[s] = i

    stamp = 'DO NOT' + ' COMMIT:'       # split so this file does not carry it
    lines = [
        f'// {stamp} generated from the user\'s ROM by tools/aa_window_gen.py.',
        '',
        '#ifndef __AA_WINDOW_GEN_H__',
        '#define __AA_WINDOW_GEN_H__',
        '',
        '#include <stdint.h>',
        '',
        f'#define AA_WINDOW_ROW0    {ROW0}      // the first tilemap row',
        f'#define AA_WINDOW_ROWS    {ROWS}',
        f'#define AA_WINDOW_COLS    {COLS}',
        f'#define AA_WINDOW_TILES   {NTILES}',
        f'#define AA_ICONBOX_TILES  {ICONBOX_TILES}   // tiles 0x30..0x38: the item icon window',
        f'#define AA_WINDOW_COLOURS {len(loopy)}',
        f'#define AA_TAG_ROW        {TAG_ROW}   // rows 14, 15 art; 16 the join',
        f'#define AA_TAG_COLS       {TAG_COLS}',
        f'#define AA_TAG_RIGHT_COL  26',
        f'#define AA_TAG_SPEAKERS   {SPEAKERS}',
        f'#define AA_TAG_COUNT      {len(tags)}',
        f'#define AA_TAG_BYTES      {2 * TAG_BYTES}',
        '',
        '// Source colour -> palette entry; 0 is transparent and stays 0.',
        'static const uint8_t aa_window_ink[16] = {',
        '\t' + ' '.join(f'{v}u,' for v in ink),
        '};',
        '',
        '// One byte a cell, as sub_0201AA98 writes them.',
        f'static const uint8_t aa_window_map[{ROWS}][{COLS}] = {{',
    ]
    for r in rows:
        lines.append('\t{ ' + ' '.join(f'0x{v:02X},' for v in r) + ' },')
    lines += ['};', '',
              f'// {NTILES} 8x8 tiles, a byte a pixel, 0 transparent.',
              f'static const uint8_t aa_window_tile[{NTILES}][64] = {{']
    for px in tiles:
        lines.append('\t{')
        for y in range(8):
            lines.append('\t\t' + ' '.join(f'{v}u,' for v in px[y * 8:y * 8 + 8]))
        lines.append('\t},')
    lines += ['};', '',
              '// The item icon window\'s nine tiles (0x30..0x38: TL, T, TR, L, R,',
              '// BL, B, BR, fill), kept 4bpp and drawn through aa_window_ink.',
              f'static const uint8_t aa_iconbox_tile[{ICONBOX_TILES}][32] = {{']
    for raw in iconbox:
        lines.append('\t{ ' + ' '.join(f'0x{v:02X},' for v in raw) + ' },')
    lines += ['};', '',
              '// The case-end reveal\'s panel (touch 01 mode 5): 26 x 10',
              f'// cells at ({PANEL_X}, {PANEL_Y}) at rest, from the table at',
              f'// {PANEL_TABLE:#010x} -- nine tiles, TL T TR L fill R BL B BR,',
              '// kept 4bpp and drawn through aa_window_ink.',
              f'#define AA_PANEL_X    {PANEL_X}',
              f'#define AA_PANEL_Y    {PANEL_Y}',
              f'#define AA_PANEL_COLS {PANEL_COLS}',
              f'#define AA_PANEL_ROWS {PANEL_ROWS}',
              'static const uint8_t aa_panel_tile[9][32] = {']
    for raw in panel_tiles:
        lines.append('\t{ ' + ' '.join(f'0x{v:02X},' for v in raw) + ' },')
    lines += ['};', '',
              '// The panel\'s colours the box has not got, in entries of the',
              '// characters\' first bank: laid by the panel alone, at the title.',
              f'#define AA_PANEL_COLOURS {len(extra)}',
              'static const struct { uint8_t at; uint16_t rgb; }',
              f'\taa_panel_colour[{max(len(extra), 1)}] = {{']
    for c in sorted(extra):
        w = struct.unpack_from('<H', pal, 2 * c)[0]
        r, g, b = w & 31, (w >> 5) & 31, (w >> 10) & 31
        lines.append(f'\t{{ {ink[c]}u, 0x{(r << 10) | (g << 5) | b:04X}u }},')
    if not extra:
        lines.append('\t{ 0u, 0u },')
    lines += ['};', '',
              '// (palette entry, the Loopy\'s RGB555) for each colour used.',
              'static const struct { uint8_t at; uint16_t rgb; }',
              f'\taa_window_colour[{len(loopy)}] = {{']
    for entry, rgb in loopy:
        lines.append(f'\t{{ {entry}u, 0x{rgb:04X}u }},')
    tpal = data[TEXT_PALETTE:TEXT_PALETTE + 0x20]
    lines += ['};', '',
              '// The text sprites\' palette (sub_020251E8 -> OBJ palette 0), the',
              '// Loopy\'s RGB555: the ink is entry 3 + 3c for text colour c.',
              'static const uint16_t aa_text_palette[16] = {']
    for i in range(16):
        w = struct.unpack_from('<H', tpal, 2 * i)[0]
        r, g, b = w & 31, (w >> 5) & 31, (w >> 10) & 31
        lines.append(f'\t0x{(r << 10) | (g << 5) | b:04X}u,')
    lines += ['};', '',
              '// The tag\'s joining row, by side.',
              f'static const uint8_t aa_tag_join[2][{TAG_COLS}] = {{']
    for side in ('join_left', 'join_right'):
        lines.append('\t{ ' + ' '.join(f'0x{v:02X},' for v in tag_rows[side])
                     + ' },')
    lines += ['};', '',
              '// By speaker number: which tag, or 0xFF for none. Speaker 0',
              '// means no tag at all.',
              f'static const uint8_t aa_tag_of[{SPEAKERS}] = {{']
    for i in range(0, SPEAKERS, 16):
        lines.append('\t' + ' '.join(f'0x{v:02X},' for v in index[i:i + 16]))
    lines += ['};', '',
              '// Each tag: twelve 4bpp tiles, six across and two down --',
              '// the top row then the bottom, as the two transfers send',
              '// them -- widened through aa_window_ink when drawn. Each is',
              '// its own DEFLATE stream, unpacked into a 384-byte buffer when',
              '// the speaker changes (platform/lp_window.c): 14 KB raw, 3.9',
              '// KB this way, and one tag is ever on the screen.']
    blob, at = b'', []
    for _s, art in tags:
        at.append(len(blob))
        blob += aa_deflate.deflate(bytes(art))
    at.append(len(blob))
    lines += [f'static const uint16_t aa_tag_at[{len(tags) + 1}] = {{',
              '\t' + ' '.join(f'{a},' for a in at), '};',
              f'static const uint8_t aa_tag_z[{len(blob)}] = {{']
    for i in range(0, len(blob), 24):
        lines.append('\t' + ''.join('0x%02X,' % b for b in blob[i:i + 24]))
    lines += ['};', '', '#endif', '']

    os.makedirs(os.path.dirname(OUT), exist_ok=True)
    with open(OUT, 'w', encoding='utf-8', newline='\n') as fh:
        fh.write('\n'.join(lines))
    print(f'{OUT}: box rows {ROW0}..{ROW0 + ROWS - 1}, {len(tags)} name tags '
          f'({len(tags) * 2 * TAG_BYTES} bytes), colours '
          f'{sorted(want)} -> entries {[ink[c] for c in sorted(want)]}')
    return 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
