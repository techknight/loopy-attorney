#!/usr/bin/env python3
# Loopy Attorney
# Copyright (C) 2026 Derek Quenneville
# SPDX-License-Identifier: GPL-2.0-or-later
"""Write src/aa_gen/aa_cursor_gen.h: the Examine screen's cursor.

    python3 tools/aa_cursor_gen.py [--check]

## What the DS draws

`sub_02043550(x, y, _, prio)` is the Examine cursor, and it is three
pieces of interface art out of the touch screen's art table
(`0x020BAF78`, 0x1C bytes a kind: +4 the /data.bin offset, +8 the size):

    kind 0x3D  16 x 16  the box, a 15 x 15 frame with a cross inside,
                        drawn once at (x - 8, y - 8)
    kind 0x3C  16 x 16  a vertical line down column 7, drawn ten times
                        at x - 8, y = 16, 32 .. 160
    kind 0x3B  16 x 16  a horizontal line along row 7, drawn sixteen
                        times at y - 8, x = 0, 16 .. 240

So the cross hairs run the whole width of the screen and rows 16..175
of its height, and both pass through the box's centre at (x - 1, y - 1).
Each is a 4bpp OBJ tile block, four 8 x 8 tiles in 1D order, and the
lines use colour 1 while the box shades 1..4.

Their palette is the block `sub_02059024` (Examine's mode 0) loads with
`sub_02019878(0x02F513A8, 0x100, 0x80, 3)`: **four** sixteen-colour
palettes into the touch screen's OBJ palette at entries 128..191, of
which each uses colours 0..4. The draw picks one by
`(frames >> 2) % 6` folded as 0 1 2 3 2 1 -- a pulse, four frames a
step, twenty-four frames round.

## What this bakes

The Loopy's tile format is the same 32 bytes an 8 x 8 cell, with the
**left pixel in the high nibble** where the DS has it in the low one
(LoopyManiac's cursor upload, loopy-maniac/platform/lp_video.c), so the
nibbles are swapped here and the platform copies the cells straight
into char VRAM. The horizontal line goes up as one BG cell -- a BG row
of it scrolled to the cursor's y is sixteen sprites the Loopy's
per-scanline budget could not carry -- and the vertical line and the
box as 16 x 16 sprites, so the vertical line's cells are kept in the
order LP_TILE16_CELL wants.

The generator checks what it assumes: each block is 0x80 bytes, the
horizontal line is exactly row 7 in colour 1 and nothing else, the
vertical line exactly column 7, the box uses colours 1..4 only, and the
four palettes use entries 0..4 only.

## And the menus' highlight frame

The Talk and Move screens mark the highlighted label with an orange
frame, and the command menu its plate: `sub_0203721C` draws four 16 x 16
quads through the 3D engine (`sub_02040ED0`) at (x + 5, y),
(x + w - 21, y), (x + 5, y + h - 16) and (x + w - 21, y + h - 16) of
the highlight block's rectangle, with texture records 0x71..0x74 of the
table at 0x020B990C -- the four 16 x 16 quarters of the 32 x 32 texture
**`sai_1f`**, a rounded frame with bracket corners. The texture is a
format-3 container in /data.bin, found through the load list that pairs
its name with its offset and size (the ARM9 word after the string's
address). Baked here as four Loopy 16 x 16 sprites and its own sixteen
colours.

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

OUT = os.path.join(REPO, 'src', 'aa_gen', 'aa_cursor_gen.h')

# The touch screen's art table: CURSOR_ART_TABLE in tools/aa_facts.py.
ART_STRIDE = 0x1C
KIND_HLINE = 0x3B
KIND_VLINE = 0x3C
KIND_BOX = 0x3D
BLOCK = 0x80                    # 16 x 16 at 4 bits: four 8 x 8 tiles
PALETTES = 0x02F513A8           # /data.bin: four palettes of sixteen
PALETTE_COUNT = 4
PALETTE_USED = 5                # colours 0..4
LINE = 7                        # the row (column) the line is on
FRAME_NAME = b'sai_1f\0'        # the frame's texture, records 0x71..0x74
FRAME_W = FRAME_H = 32
# The four records' (u, v): top-left, top-right, bottom-left, bottom-right.
FRAME_CORNERS = ((0, 0), (16, 0), (0, 16), (16, 16))


class Refuse(Exception):
    pass


def pixels(block):
    """A 16 x 16 block of four 1D tiles -> rows of 16 pixel values."""
    px = [[0] * 16 for _ in range(16)]
    for t in range(4):
        tx, ty = (t % 2) * 8, (t // 2) * 8
        tile = block[t * 32:(t + 1) * 32]
        for row in range(8):
            for b, byte in enumerate(tile[row * 4:row * 4 + 4]):
                px[ty + row][tx + b * 2] = byte & 15
                px[ty + row][tx + b * 2 + 1] = byte >> 4
    return px


def swap_nibbles(cell):
    return bytes(((b & 15) << 4) | (b >> 4) for b in cell)


def art(rom, data, kind):
    arm9, base = rom.arm9(), rom.arm9_base
    at = facts(rom)['CURSOR_ART_TABLE'] + kind * ART_STRIDE - base
    src, size = struct.unpack_from('<II', arm9, at + 4)
    if size != BLOCK:
        raise Refuse(f'kind {kind:#x} is {size:#x} bytes, not {BLOCK:#x}')
    if src + size > len(data):
        raise Refuse(f'kind {kind:#x} at {src:#x} is past /data.bin')
    return data[src:src + size]


def check_line(px, kind, horizontal):
    for y in range(16):
        for x in range(16):
            on = (y == LINE) if horizontal else (x == LINE)
            want = 1 if on else 0
            if px[y][x] != want:
                raise Refuse(f'kind {kind:#x} pixel ({x}, {y}) is '
                             f'{px[y][x]}, expected {want}')


def check_box(px):
    used = {v for row in px for v in row}
    if used - {0, 1, 2, 3, 4}:
        raise Refuse(f'the box uses colours {sorted(used)}')
    if not any(px[0][x] for x in range(15)):
        raise Refuse('the box has no top edge')


def palettes(data):
    blk = data[PALETTES:PALETTES + PALETTE_COUNT * 32]
    if len(blk) != PALETTE_COUNT * 32:
        raise Refuse('the palettes are past /data.bin')
    out = []
    for p in range(PALETTE_COUNT):
        cols = struct.unpack_from('<16H', blk, p * 32)
        if any(cols[PALETTE_USED:]):
            raise Refuse(f'palette {p} uses an entry past {PALETTE_USED - 1}')
        out.append([loopy_colour(w) for w in cols[:PALETTE_USED]])
    return out


def loopy_colour(w):
    """A DS colour word (red in the low five bits) -> the Loopy's (red in
    the high five), the same swap tools/aa_pack_util.py makes for every
    palette in the pack; RGB555() in include/loopy/macros.h is the C
    side of it."""
    r, g, b = w & 31, (w >> 5) & 31, (w >> 10) & 31
    return (r << 10) | (g << 5) | b


def frame(rom, data):
    """The `sai_1f` texture -> (four corners as [tl, tr, bl, br] cells,
    its sixteen colours in the Loopy's order)."""
    import aa_census
    arm9, base = rom.arm9(), rom.arm9_base
    at = arm9.find(FRAME_NAME)
    entry = None
    while at != -1 and entry is None:
        want = struct.pack('<I', base + at)
        i = arm9.find(want)
        while i != -1:
            if i % 4 == 0:
                off, size = struct.unpack_from('<II', arm9, i + 4)
                if 0 < off < len(data) and 0 < size < 0x10000:
                    entry = (off, size)
                    break
            i = arm9.find(want, i + 1)
        at = arm9.find(FRAME_NAME, at + 1)
    if entry is None:
        raise Refuse('no load-list entry names sai_1f')
    off, size = entry
    fmt, w, h, bits, px, pal = aa_census.container(data, off)
    if (w, h, bits) != (FRAME_W, FRAME_H, 4):
        raise Refuse(f'sai_1f is {w}x{h} at {bits} bits, not 32x32 at 4')
    corners = []
    for (u, v) in FRAME_CORNERS:
        cells = []
        for (cx, cy) in ((0, 0), (8, 0), (0, 8), (8, 8)):
            cell = bytearray()
            for row in range(8):
                y = v + cy + row
                for bx in range(0, 8, 2):
                    x = u + cx + bx
                    left = (px[(y * w + x) // 2] >> (4 * (x & 1))) & 15
                    right = (px[(y * w + x + 1) // 2] >> (4 * ((x + 1) & 1))) & 15
                    cell.append((left << 4) | right)
            cells.append(bytes(cell))
        corners.append(cells)
    cols = struct.unpack('<16H', pal)
    return corners, [loopy_colour(c) for c in cols]


def build(rom):
    data = rom.file('/data.bin')
    frame_cells, frame_pal = frame(rom, data)
    hline, vline, box = (art(rom, data, k)
                         for k in (KIND_HLINE, KIND_VLINE, KIND_BOX))
    check_line(pixels(hline), KIND_HLINE, True)
    check_line(pixels(vline), KIND_VLINE, False)
    check_box(pixels(box))
    return {
        'hline': swap_nibbles(hline[0:32]),     # tile 0 carries the row
        'vline': [swap_nibbles(vline[t * 32:(t + 1) * 32]) for t in range(4)],
        'box': [swap_nibbles(box[t * 32:(t + 1) * 32]) for t in range(4)],
        'pal': palettes(data),
        'frame': frame_cells,
        'frame_pal': frame_pal,
    }


def cell_lines(name, cells):
    lines = [f'static const uint8_t {name}[{len(cells)}][32] = {{']
    for c in cells:
        lines.append('\t{ ' + ', '.join(f'{b:#04x}' for b in c[:16]) + ',')
        lines.append('\t  ' + ', '.join(f'{b:#04x}' for b in c[16:]) + ' },')
    lines.append('};')
    return lines


def render(b):
    stamp = 'DO NOT' + ' COMMIT:'
    lines = [
        f"// {stamp} generated from the user's ROM by tools/aa_cursor_gen.py.",
        '',
        '#ifndef __AA_CURSOR_GEN_H__',
        '#define __AA_CURSOR_GEN_H__',
        '',
        '#include <stdint.h>',
        '',
        "// The Examine cursor's art (tools/aa_cursor_gen.py): Loopy 4bpp",
        '// cells, left pixel in the high nibble. The box and the vertical',
        '// line are 16 x 16 in DS tile order (top-left, top-right,',
        '// bottom-left, bottom-right); the horizontal line is one cell.',
        f'#define AA_CURSOR_LINE {LINE}      // the row and column the lines are on',
        f'#define AA_CURSOR_PALETTES {PALETTE_COUNT}u',
        f'#define AA_CURSOR_COLOURS {PALETTE_USED}u',
        '',
        'static const uint8_t aa_cursor_hline[32] = {',
        '\t' + ', '.join(f'{v:#04x}' for v in b['hline'][:16]) + ',',
        '\t' + ', '.join(f'{v:#04x}' for v in b['hline'][16:]) + ',',
        '};',
    ]
    lines += cell_lines('aa_cursor_vline', b['vline'])
    lines += cell_lines('aa_cursor_box', b['box'])
    lines += ['',
              '// The four palettes the pulse cycles through, colours 0..4',
              "// (0 is transparent on the sprite and the cell alike), in the Loopy's",
              '// word order: red in the high five bits.',
              f'static const uint16_t aa_cursor_pal[{PALETTE_COUNT}][{PALETTE_USED}] = {{']
    for p in b['pal']:
        lines.append('\t{ ' + ', '.join(f'{v:#06x}' for v in p) + ' },')
    lines += ['};', '',
              "// The menus' highlight frame (sai_1f): four 16 x 16 corners,",
              '// each four cells in Loopy sprite order, and its palette.',
              'static const uint8_t aa_frame_cells[4][4][32] = {']
    for corner in b['frame']:
        lines.append('\t{')
        for c in corner:
            lines.append('\t\t{ ' + ', '.join(f'{v:#04x}' for v in c[:16]) + ',')
            lines.append('\t\t  ' + ', '.join(f'{v:#04x}' for v in c[16:]) + ' },')
        lines.append('\t},')
    lines += ['};', '',
              'static const uint16_t aa_frame_pal[16] = {',
              '\t' + ', '.join(f'{v:#06x}' for v in b['frame_pal'][:8]) + ',',
              '\t' + ', '.join(f'{v:#06x}' for v in b['frame_pal'][8:]) + ',',
              '};', '', '#endif', '']
    return '\n'.join(lines)


def main(argv):
    try:
        rom = Rom.open()
        b = build(rom)
    except (RomError, Refuse) as e:
        print(f'aa_cursor_gen: {e}', file=sys.stderr)
        return 1
    text = render(b)
    if '--check' in argv:
        print('aa_cursor_gen: ok')
        return 0
    os.makedirs(os.path.dirname(OUT), exist_ok=True)
    with open(OUT, 'w', encoding='utf-8', newline='\n') as fh:
        fh.write(text)
    print(f'{OUT}: the box, two lines, {PALETTE_COUNT} palettes')
    return 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
