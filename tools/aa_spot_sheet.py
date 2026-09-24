#!/usr/bin/env python3
# Loopy Attorney
# Copyright (C) 2026 Derek Quenneville
# SPDX-License-Identifier: GPL-2.0-or-later
"""The contact sheet for the edge-hugging hotspot report.

    python3 tools/aa_spot_sheet.py OUTDIR [--margin N]

`tools/aa_spot_report.py` lists every investigation examine hotspot
within a few pixels of a screen edge, with its section, its room, the
scene it draws and a line of what it says.  This draws them: one PNG a
room, the room's own background with every hotspot outlined on it and
the edge-hugging ones picked out.

  * a hotspot that is **not** near an edge: a thin outline;
  * one within the margin: a **thick** outline;
  * one in a corner: thick, and its corner marked.

The hotspots are **quadrilaterals**, not rectangles, so the outline is
the four segments the game itself intersects against
(notes\\docs\\anim.md, `sub_02022748`) and not a bounding box.  A room
that pans is drawn at its full width.

Stdlib only, with its own PNG writer: `aa_gfx.to_image` wants Pillow,
and the project keeps Pillow optional (workspace CLAUDE.md).  The
pixels and the palette come from `aa_gfx.untile` and `aa_gfx.palette`,
which are the same two the rest of the tools use.

The output is the game's art: write it under `notes\\`, never into the
repository.
"""
import os
import struct
import sys
import zlib

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)

import aa_codec                              # noqa: E402
import aa_gfx                                # noqa: E402
import aa_spot_report as report              # noqa: E402
from aa_arc import Archive                   # noqa: E402
from aa_rom import Rom, RomError             # noqa: E402

THIN = (255, 64, 64)
THICK = (255, 255, 0)
CORNER = (0, 255, 255)


def png(path, rows):
    h, w = len(rows), len(rows[0])
    raw = b''.join(b'\0' + bytes(b for p in r for b in p) for r in rows)

    def chunk(tag, body):
        c = tag + body
        return (struct.pack('>I', len(body)) + c
                + struct.pack('>I', zlib.crc32(c)))

    with open(path, 'wb') as f:
        f.write(b'\x89PNG\r\n\x1a\n')
        f.write(chunk(b'IHDR', struct.pack('>IIBBBBB', w, h, 8, 2, 0, 0, 0)))
        f.write(chunk(b'IDAT', zlib.compress(raw, 9)))
        f.write(chunk(b'IEND', b''))


# **How wide a picture is, from its own flags** (notes\docs\render.md).
# The low two bits are the same ones the pan reads, and they mean the
# same thing there: 1 is a room that rests at x 0 and 0x100, so 512
# wide; 2 rests at 0 and 0x80, so 384. Bit 2 is a **tall** picture,
# 256 x 384, at the ordinary width. All three render cleanly, which is
# how they were settled.
ACROSS = {0: 32, 1: 64, 2: 48}


def untile(body, four_bit, across):
    """aa_gfx.untile, with the tile width as an argument."""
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


def scene_pixels(data, record):
    """-> (w, h, [(r, g, b)] rows) for one picture record."""
    off, _size, flags, _variant = record
    arc = Archive(data, off)
    if len(arc) != 7:
        raise ValueError(f'picture at {off:#x}: {len(arc)} entries, not 7')
    body = b''.join(aa_codec.decode(arc.entry(k)) for k in range(1, 7))
    w, h, px = untile(body, bool(flags & aa_gfx.FLAG_4BPP),
                      ACROSS.get(flags & 3, 32))
    pal = aa_gfx.palette(arc.entry(0))
    rows = []
    for y in range(h):
        rows.append([(pal[3 * p], pal[3 * p + 1], pal[3 * p + 2])
                     for p in px[y * w:(y + 1) * w]])
    return w, h, rows


def line(rows, x0, y0, x1, y1, colour, thick):
    """A segment, by the longer axis. Thick draws a 3 x 3 nib."""
    h, w = len(rows), len(rows[0])
    steps = max(abs(x1 - x0), abs(y1 - y0), 1)
    for i in range(steps + 1):
        x = x0 + (x1 - x0) * i // steps
        y = y0 + (y1 - y0) * i // steps
        for dy in ((-1, 0, 1) if thick else (0,)):
            for dx in ((-1, 0, 1) if thick else (0,)):
                px, py = x + dx, y + dy
                if 0 <= px < w and 0 <= py < h:
                    rows[py][px] = colour


def main(argv):
    if not argv or argv[0].startswith('--'):
        print(__doc__.strip().split('\n\n')[1], file=sys.stderr)
        return 2
    outdir = argv[0]
    margin = report.MARGIN
    if '--margin' in argv:
        margin = int(argv[argv.index('--margin') + 1])

    try:
        rom = Rom.open()
        report.bind(rom)
        arm9, base = rom.arm9(), rom.arm9_base
        data = rom.file('/data.bin')
    except RomError as e:
        print(f'aa_spot_sheet: {e}', file=sys.stderr)
        return 1

    pictures = aa_gfx.picture_records(rom)
    os.makedirs(outdir, exist_ok=True)
    found = report.tables(arm9, base)       # one scan, not one a table
    drawn = skipped = 0
    for at in sorted(found):
        size, site = found[at]
        recs = report.records(arm9, base, at, size)
        if not recs:
            continue
        sec, room = report.room_of(arm9, base, site)
        scene = report.scene_of(arm9, base, sec, room)
        if scene is None or scene >= len(pictures):
            skipped += 1
            continue
        try:
            w, h, rows = scene_pixels(data, pictures[scene])
        except Exception as e:                  # noqa: BLE001
            print(f'aa_spot_sheet: scene {scene:#04x}: {e}',
                  file=sys.stderr)
            skipped += 1
            continue
        wide = w > report.VIEW_W
        room_w = w
        for msg, _kind, _cond, q in recs:
            x0 = min(x for x, _y in q)
            x1 = max(x for x, _y in q)
            y0 = min(y for _x, y in q)
            y1 = max(y for _x, y in q)
            near = (x0 <= margin or room_w - x1 <= margin
                    or y0 <= margin or h - y1 <= margin)
            corner = ((x0 <= margin or room_w - x1 <= margin)
                      and (y0 <= margin or h - y1 <= margin))
            colour = CORNER if corner else (THICK if near else THIN)
            for i in range(4):
                ax, ay = q[i]
                bx, by = q[(i + 1) % 4]
                line(rows, ax, ay, bx, by, colour, near)
            del msg
        name = (f'sec{sec:02d}-room{room:02d}-scene{scene:02x}'
                f'-{at:08x}.png')
        png(os.path.join(outdir, name), rows)
        drawn += 1
        print(f'{name}: {len(recs)} hotspots, '
              f'{w}x{h}{" (pans)" if wide else ""}')
    print(f'{drawn} sheets written, {skipped} tables skipped '
          f'(no room, or no picture for the scene)')
    return 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
