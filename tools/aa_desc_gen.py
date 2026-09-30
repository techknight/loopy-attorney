#!/usr/bin/env python3
# Loopy Attorney
# Copyright (C) 2026 Derek Quenneville
# SPDX-License-Identifier: GPL-2.0-or-later
"""Write src/aa_gen/aa_desc_gen.h: the court record's long descriptions.

    python3 tools/aa_desc_gen.py [--list]

On the DS the item's detail (touch state 0C) shows, on the desk under the
item, two or three lines about it -- "No one would believe I / was a
defense attorney / if I didn't carry this." They are not script text:
each item has a 256 x 64 4bpp texture in /data.bin, a 0x14-byte header, the
pixels and a palette (the index is the u16 at ITEM_TABLE + 0x18 * item + 8;
sub_02083CB4 reads 0x2B62684 + index * 0x2034 raw, English only), which
sub_0208E2CC draws at (0, 0x71) through sub_020420C8.

The textures are the dialogue's font typeset one way, so they are read
back to glyphs here and drawn again by the port's own font: the pen at x
18, each glyph at pen & ~1, the dialogue's advances (0x020B3D08), lines 16
apart, one ink colour (0x7FFF). Every item's re-render must equal its
texture bit for bit or this fails. One line (item 0x18's first) spaces
its words 6 apart, not 8, to fit; the stream has a code for that space.

The stream: a byte a glyph through aa_desc_glyph[] (codes below
AA_DESC_CODES), DESC_NARROW the six-wide space, DESC_LINE a line's end,
DESC_END an item's end; one DEFLATE blob; aa_desc_at[item] the offset of
an item's text in it (0xFFFF none).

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
import aa_deflate                           # noqa: E402
import aa_font_gen                          # noqa: E402
import aa_script                            # noqa: E402
from aa_facts import facts                  # noqa: E402
from aa_mes import Script                   # noqa: E402
from aa_record_gen import starting_record   # noqa: E402
from aa_rom import Rom, RomError            # noqa: E402

OUT = os.path.join(REPO, 'src', 'aa_gen', 'aa_desc_gen.h')

DESC_BASE, DESC_STRIDE = 0x2B62684, 0x2034
DESC_HEAD = bytes([3, 5, 3, 0])
# The item table and the font's advances are the ARM9's, each ROM's own
# (tools/aa_facts.py: ITEM_TABLE, FONT_WIDTHS).
PEN0, PITCH, LINES = 18, 16, 4
SPACE = 0xFF
DESC_NARROW, DESC_LINE, DESC_END = 0xFD, 0xFE, 0xFF


class Reader:
    def __init__(self, rom):
        self.a9, self.base = rom.arm9(), rom.arm9_base
        self.data = rom.file('/data.bin')
        f = facts(rom)
        order = aa_font_gen.rows_table(rom)
        self.item_table = f['ITEM_TABLE']
        adv = f['FONT_WIDTHS'] - self.base
        self.adv = self.a9[adv:adv + 0x110]
        self.ink = {}
        for n in list(range(0x100)) + list(range(0x100, 0x110)):
            try:
                rows = aa_font_gen.glyph_rows(self.data, order, f['FONT_ENGLISH'],
                                              f['FONT_JAPANESE'], n)
            except aa_font_gen.FontError:
                continue
            ink = [(x, y) for y in range(16) for x in range(16) if rows[y][x]]
            if ink:
                self.ink[n] = ink
        self.left = {n: min(x for x, _y in ink) for n, ink in self.ink.items()}

    def width(self, n):
        return self.adv[n] if n < len(self.adv) else 14

    def texture(self, index):
        at = DESC_BASE + index * DESC_STRIDE
        if self.data[at:at + 4] != DESC_HEAD:
            raise ValueError(f'description {index:#x}: no texture at {at:#x}')
        vals = []
        for b in self.data[at + 0x14:at + 0x2014]:
            vals += [b & 15, b >> 4]
        return [vals[y * 256:(y + 1) * 256] for y in range(64)]

    def item_index(self, item):
        return struct.unpack_from('<12H', self.a9, self.item_table + 0x18 * item - self.base)[4]

    def glyphs_at(self, t, y0):
        """-> [(glyph, x)] left to right, each placed by its leftmost ink."""
        rows = range(y0, min(64, y0 + 16))
        done = [[False] * 256 for _ in range(64)]
        out = []
        for x in range(256):
            if not any(t[y][x] and not done[y][x] for y in rows):
                continue
            best = None
            for n, ink in self.ink.items():
                cx = x - self.left[n]
                if not all(0 <= cx + gx < 256 and y0 + gy < 64 and t[y0 + gy][cx + gx]
                           for gx, gy in ink):
                    continue
                s = set(ink)
                if all((not t[y][x]) or done[y][x] or (x - cx, y - y0) in s for y in rows):
                    if best is None or len(ink) > best[0]:
                        best = (len(ink), n, cx)
            if best is None:
                raise ValueError(f'no glyph at ({x}, {y0})')
            _k, n, cx = best
            for gx, gy in self.ink[n]:
                done[y0 + gy][cx + gx] = True
            out.append((n, cx))
        return out

    def fit(self, found, space):
        """The glyphs with the spaces between them, placed as the DS
        places them (the pen from 18, each at pen & ~1); None if not."""
        if not found:
            return []
        pen = PEN0
        if pen & ~1 != found[0][1]:
            return None
        seq = [found[0][0]]
        for (a, _ca), (b, cb) in zip(found, found[1:]):
            pen += self.width(a)
            k = 0
            while pen & ~1 < cb and k < 30:
                pen += space
                k += 1
            if pen & ~1 != cb:
                return None
            seq += [SPACE] * k + [b]
        return seq

    def render(self, lines):
        out = [[0] * 256 for _ in range(64)]
        for li, (seq, space) in enumerate(lines):
            pen = PEN0
            for n in seq:
                for gx, gy in self.ink.get(n, ()):
                    X, Y = (pen & ~1) + gx, li * PITCH + gy
                    if X < 256 and Y < 64:
                        out[Y][X] = 1
                pen += space if n == SPACE else self.width(n)
        return out

    def read(self, item):
        """-> [(glyphs, space width)] per line, checked bit for bit."""
        t = self.texture(self.item_index(item))
        lines = []
        for li in range(LINES):
            found = self.glyphs_at(t, li * PITCH)
            for space in (self.width(SPACE), 6, 7, 5, 9, 10):
                seq = self.fit(found, space)
                if seq is not None:
                    break
            else:
                raise ValueError(f'item {item:#x} line {li}: no spacing fits')
            lines.append((seq, space))
        while lines and not lines[-1][0]:
            lines.pop()
        if self.render(lines) != [[1 if v else 0 for v in r] for r in t]:
            raise ValueError(f'item {item:#x}: the re-render is not the texture')
        return lines


def items_of(rom):
    """The items and profiles cases 1-4 can show: the scripts' and the
    parts' starting records."""
    script = Script(rom.file('/mes_all.bin'))
    first, last = aa_census.CASES_1_TO_4
    wanted = set(aa_census.referenced(script, range(first, last + 1))[3])
    for p, e in starting_record(rom):
        wanted |= set(p or []) | set(e or [])
    return sorted(wanted)


def main(argv):
    if argv and argv != ['--list']:
        print(__doc__.strip().split('\n\n')[1], file=sys.stderr)
        return 2
    try:
        rom = Rom.open()
        rd = Reader(rom)
        texts = {item: rd.read(item) for item in items_of(rom)}
    except (RomError, ValueError, aa_font_gen.FontError) as e:
        print(f'aa_desc_gen: {e}', file=sys.stderr)
        return 1
    if argv == ['--list']:
        for item, lines in texts.items():
            print(f'{item:#04x}')
            for seq, _sp in lines:
                print('    ' + ''.join(aa_script.glyph_text(n) or '?' for n in seq))
        return 0
    glyphs = sorted({n for lines in texts.values() for seq, _sp in lines for n in seq})
    if len(glyphs) > DESC_NARROW:
        print(f'aa_desc_gen: {len(glyphs)} glyphs, more than the codes', file=sys.stderr)
        return 1
    code = {n: i for i, n in enumerate(glyphs)}
    stream, at = bytearray(), {}
    for item, lines in texts.items():
        at[item] = len(stream)
        for seq, space in lines:
            for n in seq:
                stream.append(DESC_NARROW if (n == SPACE and space != rd.width(SPACE))
                              else code[n])
            stream.append(DESC_LINE)
        stream.append(DESC_END)
    top = max(texts) + 1
    packed = aa_deflate.deflate(bytes(stream))

    stamp = 'DO NOT' + ' COMMIT:'       # split so this file does not carry it
    lines = [
        f'// {stamp} generated from the user\'s ROM by tools/aa_desc_gen.py.',
        '',
        '#ifndef __AA_DESC_GEN_H__',
        '#define __AA_DESC_GEN_H__',
        '',
        '#include <stdint.h>',
        '',
        f'#define AA_DESC_RAW    {len(stream)}u',
        f'#define AA_DESC_ITEMS  {top}u',
        f'#define AA_DESC_CODES  {len(glyphs)}u',
        f'#define AA_DESC_NARROW 0x{DESC_NARROW:02X}u   // the six-wide space',
        f'#define AA_DESC_LINE   0x{DESC_LINE:02X}u',
        f'#define AA_DESC_END    0x{DESC_END:02X}u',
        f'#define AA_DESC_PEN0   {PEN0}',
        f'#define AA_DESC_PITCH  {PITCH}',
        f'#define AA_DESC_NARROW_W 6',
        '',
        f'static const uint16_t aa_desc_glyph[{len(glyphs)}] = {{',
        '\t' + ' '.join(f'0x{n:03X},' for n in glyphs),
        '};',
        '',
        '// By item: where its text starts in the unpacked stream; 0xFFFF none.',
        f'static const uint16_t aa_desc_at[{top}] = {{',
    ]
    row = [at.get(i, 0xFFFF) for i in range(top)]
    for i in range(0, top, 12):
        lines.append('\t' + ' '.join(f'{v},' for v in row[i:i + 12]))
    lines += ['};', '', f'static const uint8_t aa_desc_z[{len(packed)}] = {{']
    for i in range(0, len(packed), 24):
        lines.append('\t' + ''.join('0x%02X,' % b for b in packed[i:i + 24]))
    lines += ['};', '', '#endif', '']
    os.makedirs(os.path.dirname(OUT), exist_ok=True)
    with open(OUT, 'w', encoding='utf-8', newline='\n') as fh:
        fh.write('\n'.join(lines))
    print(f'{OUT}: {len(texts)} items, {len(glyphs)} glyphs, {len(stream)} bytes, '
          f'{len(packed)} packed')
    return 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
