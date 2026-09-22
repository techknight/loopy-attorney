#!/usr/bin/env python3
# Loopy Attorney
# Copyright (C) 2026 Derek Quenneville
# SPDX-License-Identifier: GPL-2.0-or-later
"""Look at the art in /data.bin: contact sheets for analysis.

    python3 tools/aa_gfx.py --pictures [START [COUNT]]
    python3 tools/aa_gfx.py --sheet SUB [START [COUNT [STEP]]]
    python3 tools/aa_gfx.py --font

--pictures writes build/sheets/pictures_START.png: COUNT pictures (default
32) from the game's picture table, starting at ID START (default 0), eight
to a row in ID order; an unused ID leaves its cell blank.
--sheet writes build/sheets/subSUB_START.png: COUNT entries (default 32) of
one of the archives at the head of /data.bin (the frame sequences), from
START, every STEP-th.
--font writes build/sheets/font.png: the 256 glyphs of the English font, 16
to a row, each in a cell as wide as the game advances the pen for it.

The sheets are the game's art: they belong under build/, which is never
committed, and the pre-commit guard refuses any PNG anyway.  Needs Pillow.

FORMATS.  All pixels are stored as 8x8 tiles, one tile after another, 32
tiles across; a 4-bit tile is 32 bytes (eight rows of four bytes, low
nibble first), an 8-bit tile 64.  Colours are little-endian 15-bit BGR.

  A picture (the table at PICTURE_TABLE, read by sub_0201EC30: 16-byte
  records of /data.bin offset, size, flags, language-variant index) is an
  archive of seven entries: the palette, raw (32 bytes or 512), then the
  picture in six equal LZ10 strips.  Flag bit 31 means 4-bit pixels.

  A glyph (sub_020245B8 reads 0x80 bytes of /data.bin at FONT_ENGLISH +
  glyph * 0x80) is four 4-bit tiles, two across: 16x16 pixels.  The pen
  advances by the glyph's byte in the table at FONT_WIDTHS.

  A frame of the sequences at the head of /data.bin is a 32-byte palette
  followed by 4-bit tiles: 24 rows of tiles in a 24,608-byte entry
  (256x192), 20 in a 20,512-byte one (256x160).  This reading yields clean
  frames but has not been tied to the game's loader yet.
"""
import os
import struct
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.dirname(HERE)
sys.path.insert(0, HERE)

import aa_codec                             # noqa: E402
from aa_facts import facts                  # noqa: E402
from aa_rom import Rom                      # noqa: E402
from aa_arc import Archive, ArcError, Chain  # noqa: E402

ACROSS = 32                     # tiles to a row
FRAME_ROWS = {24608: 192, 20512: 160}

# Addresses in the USA ROM's ARM9 (sub_0201EC30's literal pool).
PICTURE_COUNT = 243
NO_VARIANT = 0x8000
FLAG_4BPP = 0x80000000
# sub_020245B8's literal pool: where the fonts lie in /data.bin, and the
# pen advance of each glyph below FONT_WIDTH_COUNT.
FONT_ENGLISH = 0x01BFC374       # glyphs 0..0xFF when the language is English
FONT_JAPANESE = 0x01BCB374      # every glyph otherwise
FONT_WIDTH_COUNT = 0x110
GLYPH_BYTES = 0x80


def palette(raw):
    out = []
    for i in range(len(raw) // 2):
        w = raw[2 * i] | (raw[2 * i + 1] << 8)
        r, g, b = w & 31, (w >> 5) & 31, (w >> 10) & 31
        out += [r * 255 // 31, g * 255 // 31, b * 255 // 31]
    return out + [0] * (768 - len(out))


def untile(body, four_bit, across=ACROSS):
    """Tile-ordered pixels -> (width, height, one byte per pixel).

    `across` is how many tiles a row holds, which is the picture's width
    in tiles. Every background the port has drawn so far is 256 wide, so
    the default is the 32 that makes it -- but eleven of the pictures
    cases 1-4 reach are 512 x 192 or 256 x 384, and the low two bits of a
    picture's flags say which (notes\\docs\\render.md). The height falls
    out of the tile count either way.
    """
    per = 32 if four_bit else 64
    ntiles = len(body) // per
    width = across * 8
    height = (ntiles // across) * 8
    px = bytearray(width * height)
    for t in range((ntiles // across) * across):
        at0 = (t // across) * 8 * width + (t % across) * 8
        for y in range(8):
            at = at0 + y * width
            if four_bit:
                four = body[t * 32 + y * 4:t * 32 + y * 4 + 4]
                px[at:at + 8:2] = bytes(b & 15 for b in four)
                px[at + 1:at + 8:2] = bytes(b >> 4 for b in four)
            else:
                px[at:at + 8] = body[t * 64 + y * 8:t * 64 + y * 8 + 8]
    return width, height, bytes(px)


def to_image(pal, body, four_bit):
    from PIL import Image
    w, h, px = untile(body, four_bit)
    im = Image.frombytes('P', (w, h), px)
    im.putpalette(palette(pal))
    return im.convert('RGB')


def frame_image(raw):
    if len(raw) not in FRAME_ROWS:
        raise SystemExit(f'aa_gfx: no layout for a {len(raw)}-byte frame')
    return to_image(raw[:32], raw[32:], True)


def picture_records(rom):
    """-> [(offset, size, flags, variant)] from the ARM9's picture table."""
    arm9 = rom.arm9()
    at = facts(rom)['PICTURE_TABLE'] - rom.arm9_base
    return [struct.unpack_from('<4I', arm9, at + 16 * i)
            for i in range(PICTURE_COUNT)]


def picture_image(data, record):
    off, _size, flags, _variant = record
    arc = Archive(data, off)
    if len(arc) != 7:
        raise ArcError(f'picture at {off:#x}: {len(arc)} entries, not 7')
    body = b''.join(aa_codec.decode(arc.entry(k)) for k in range(1, 7))
    return to_image(arc.entry(0), body, bool(flags & FLAG_4BPP))


def glyph_pixels(raw):
    """One glyph's 0x80 bytes -> 16 rows of 16 colour numbers (0..15)."""
    rows = []
    for y in range(16):
        row = []
        for tile in (0, 1):
            at = ((y // 8) * 2 + tile) * 32 + (y % 8) * 4
            for b in raw[at:at + 4]:
                row += [b & 15, b >> 4]
        rows.append(row)
    return rows


def font():
    from PIL import Image
    rom = Rom.open()
    data = rom.file('/data.bin')
    arm9 = rom.arm9()
    at = facts(rom)['FONT_WIDTHS'] - rom.arm9_base
    widths = arm9[at:at + FONT_WIDTH_COUNT]
    shade = {0: (32, 0, 32)}
    out = Image.new('RGB', (16 * 18, 16 * 18), (0, 0, 0))
    for g in range(256):
        raw = data[FONT_ENGLISH + g * GLYPH_BYTES:][:GLYPH_BYTES]
        x0, y0 = (g % 16) * 18 + 1, (g // 16) * 18 + 1
        for y, row in enumerate(glyph_pixels(raw)):
            for x, c in enumerate(row):
                inside = x < widths[g]
                out.putpixel((x0 + x, y0 + y),
                             (c * 17, c * 17, c * 17) if c
                             else (shade[0] if inside else (0, 0, 0)))
    path = os.path.join(REPO, 'build', 'sheets', 'font.png')
    os.makedirs(os.path.dirname(path), exist_ok=True)
    out.save(path)
    print(f'{path}: glyphs 0..255; the tinted part of a cell is its advance')


def paste_grid(ims, cell, path):
    from PIL import Image
    cols = 8
    rows = (len(ims) + cols - 1) // cols
    out = Image.new('RGB', (cols * cell[0], rows * cell[1]), (32, 0, 32))
    for n, im in enumerate(ims):
        if im is not None:
            out.paste(im.crop((0, 0) + cell), ((n % cols) * cell[0],
                                               (n // cols) * cell[1]))
    os.makedirs(os.path.dirname(path), exist_ok=True)
    out.save(path)


def pictures(start, count):
    rom = Rom.open()
    data = rom.file('/data.bin')
    recs = picture_records(rom)
    ims = []
    wide = []
    for i in range(start, min(start + count, len(recs))):
        try:
            im = picture_image(data, recs[i]) if recs[i][0] else None
        except ArcError:
            im = None               # the two records in the other format
        if im is not None and im.size != (256, 192):
            wide.append((i, im.size))
        ims.append(im)
    path = os.path.join(REPO, 'build', 'sheets', f'pictures_{start}.png')
    paste_grid(ims, (256, 192), path)
    print(f'{path}: IDs {start}..{start + len(ims) - 1}, '
          f'{sum(im is None for im in ims)} blank')
    for i, size in wide:
        print(f'  ID {i} is {size[0]}x{size[1]}: only its first 256x192 shown')


def sheet(sub_no, start, count, step):
    chain = Chain(Rom.open().file('/data.bin'))
    sub = chain.subs[sub_no]
    picks = list(range(start, len(sub), step))[:count]
    if not picks:
        raise SystemExit(f'aa_gfx: sub {sub_no} has {len(sub)} entries')
    ims = [frame_image(sub.decoded(i)) for i in picks]
    path = os.path.join(REPO, 'build', 'sheets', f'sub{sub_no}_{start}.png')
    paste_grid(ims, ims[0].size, path)
    print(f'{path}: entries {picks[0]}..{picks[-1]} step {step} '
          f'({len(ims)} of {len(sub)})')


def main(argv):
    if argv and argv[0] == '--pictures':
        nums = [int(a) for a in argv[1:3]]
        nums += [0, 32][len(nums):]
        pictures(nums[0], nums[1])
        return 0
    if len(argv) >= 2 and argv[0] == '--sheet':
        nums = [int(a) for a in argv[1:5]]
        nums += [0, 32, 1][len(nums) - 1:]
        sheet(nums[0], nums[1], nums[2], nums[3])
        return 0
    if argv == ['--font']:
        font()
        return 0
    print(__doc__.strip().split('\n\n')[1], file=sys.stderr)
    return 2


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
