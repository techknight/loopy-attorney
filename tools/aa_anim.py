#!/usr/bin/env python3
# Loopy Attorney
# Copyright (C) 2026 Derek Quenneville
# SPDX-License-Identifier: GPL-2.0-or-later
"""The sprite animations: a pair's animation blob, read the way the game does.

    python3 tools/aa_anim.py --check         # walk every slot's frames
    python3 tools/aa_anim.py --slot N        # one slot's frames
    python3 tools/aa_anim.py --sheet N       # draw them: build/sheets/anim_N.png

A character or object animation is a *slot*: an entry of the ARM9's slot
table (tools/aa_census.py) naming a pair of blobs in /data.bin and an offset
into the pair's second blob.  The first blob is graphics, the second the
animations that use it.  At the offset (sub_02021BA8, sub_02022AD0):

    +4   u32   offset, in the graphics blob, of this animation's section:
               a u32 palette count, that many 32-byte palettes, then tiles
    +8   frame records, 8 bytes each (sub_02021A4C steps through them):
         u16   offset, from the animation's start, of the frame's layout
         u8    duration in frames; or a terminator:
               0xFF loop to the first record, 0xFE stop on the last frame,
               0xFD remove the object
         u8    flags: bit 1 play the effect below; bit 2 a second cue
         u16   effect number
         u16   the second cue's argument (sub_02022590)

A frame's layout (sub_02020D24 draws it) is a u16 piece count, a u16, then
4-byte pieces: s8 x, s8 y from the object's position, and a u16:

    bits 12-15  the sprite's shape and size (the hardware's 12 sizes, 8x8 to
                64x64; the table at SHAPE_TABLE gives each one's tile bytes,
                width and height)
    bit 11      the palette, of the section's two; or, when the frame
                record's flag bit 0 is set, bits 9-11 of up to eight
    the rest    the piece's first tile (9 bits; 11 with flag bit 0, but only
                when the tiles are not packed)

Tiles are 4-bit, 8x8, in the hardware's order within a piece.  When the
section's palette count has bit 31 set the tiles are packed: the tile number
indexes a table of u32 offsets (from the tile base) to 16-bit run-length
data -- a word with bit 15 set repeats the next word that many times, any
other word is a count of literal words.

--sheet needs Pillow and writes the game's art: build/ is never committed.

--check walks every slot until a terminator and fails if a walk leaves the
blob, which a wrong reading of the format would make it do.
"""
import collections
import os
import struct
import sys

import aa_census
from aa_facts import facts
from aa_arc import Archive
from aa_rom import Rom, RomError

# SHAPE_TABLE (tools/aa_facts.py) is sub_02020D24's literal: 16 x u32,
# width << 24 | height << 16 | bytes.
PACKED = 0x80000000             # in a section's palette count: run-length packed tiles

LOOP, STOP, REMOVE = 0xFF, 0xFE, 0xFD
ENDS = {LOOP: 'loop', STOP: 'stop', REMOVE: 'remove'}
MAX_FRAMES = 4096


class AnimError(Exception):
    pass


def slots(rom):
    arm9, base = rom.arm9(), rom.arm9_base
    at = facts(rom)['SLOT_TABLE'] - base
    return [struct.unpack_from('<2H', arm9, at + 4 * i)
            for i in range(aa_census.SLOT_COUNT)]


def records(rom):
    """-> [(slot, x, y, flags, prio, hw)] by animation ID: the objects'
    records (sub_020221AC, sub_02022038), the English variant where a record
    names one.  x and y are signed; flags are OR-ed into the new object's.
    The byte at +0xE is two things, split by sub_02021BA8: its low nibble
    is prio, which sub_020226C8 sorts the draw list by, highest first; its
    high nibble, clamped to 3 by sub_02022CC8, is hw, the OBJ priority
    sub_02020D24 writes into attr2 (0-1 over the dialogue box, 2-3 under
    it)."""
    arm9, base = rom.arm9(), rom.arm9_base
    out = []
    for i in range(aa_census.ANIM_COUNT):
        at = facts(rom)['ANIM_TABLE'] + 0x18 * i - base
        variant = struct.unpack_from('<H', arm9, at + 0x14)[0]
        if variant != 0xFFFF:
            at = facts(rom)['ANIM_VARIANTS'] + 0x18 * variant - base
        slot, = struct.unpack_from('<H', arm9, at)
        x, y = struct.unpack_from('<2h', arm9, at + 8)
        flags, = struct.unpack_from('<I', arm9, at + 0x10)
        prio = arm9[at + 0xE] & 0x0F
        hw = min(arm9[at + 0xE] >> 4, 3)
        out.append((slot, x, y, flags, prio, hw))
    return out


def frames(blob, header):
    """-> ([(layout offset, duration, flags, effect, cue)], how it ends)."""
    out = []
    at = header + 8
    while len(out) < MAX_FRAMES:
        if at + 8 > len(blob):
            raise AnimError(f'frame record at {at:#x} is past the blob '
                            f'({len(blob):#x} bytes)')
        layout, duration, flags, effect, cue = struct.unpack_from('<HBBHH', blob, at)
        # The terminator is tested on the record stepped *to*, so the first
        # record is always a frame (sub_02021A4C).
        if out and duration in ENDS:
            return out, ENDS[duration]
        if header + layout >= len(blob):
            raise AnimError(f'frame {len(out)}: layout {layout:#x} is past the blob')
        out.append((layout, duration, flags, effect, cue))
        at += 8
    raise AnimError('no terminator')


def shapes(rom):
    """-> {shape: (width, height, tile bytes)} for the sizes that exist."""
    arm9, base = rom.arm9(), rom.arm9_base
    out = {}
    for i in range(16):
        v = struct.unpack_from('<I', arm9, facts(rom)['SHAPE_TABLE'] + 4 * i - base)[0]
        if v >> 24:
            out[i] = (v >> 24, (v >> 16) & 0xFF, v & 0xFFFF)
    return out


def pieces(blob, header, layout, wide):
    """-> [(x, y, shape, palette, tile)] of the layout at header + layout."""
    at = header + layout
    count = struct.unpack_from('<H', blob, at)[0]
    out = []
    for k in range(count):
        x, y, attr = struct.unpack_from('<bbH', blob, at + 4 + 4 * k)
        if wide:
            out.append((x, y, attr >> 12, (attr >> 9) & 7, attr & 0x7FF))
        else:
            out.append((x, y, attr >> 12, (attr >> 11) & 1, attr & 0x1FF))
    return out


def section(gfx, at):
    """-> (palettes, tile base offset, packed?) of the graphics section."""
    count = struct.unpack_from('<I', gfx, at)[0]
    packed = bool(count & PACKED)
    count &= ~PACKED & 0xFFFFFFFF
    pals = [gfx[at + 4 + 32 * i:at + 4 + 32 * (i + 1)] for i in range(count)]
    return pals, at + 4 + 32 * count, packed


def piece_tiles(gfx, base, packed, tile, nbytes):
    if not packed:
        return gfx[base + tile * 0x20:base + tile * 0x20 + nbytes]
    # Packed tiles are always numbered in 9 bits, whatever the frame's flag
    # says (sub_02020D24 masks with 0x1FF on this path).
    tile &= 0x1FF
    at = base + struct.unpack_from('<I', gfx, base + tile * 4)[0]
    out = bytearray()
    while len(out) < nbytes:
        word = struct.unpack_from('<H', gfx, at)[0]
        if word & 0x8000:
            out += gfx[at + 2:at + 4] * (word & 0x7FFF)
            at += 4
        else:
            out += gfx[at + 2:at + 2 + 2 * word]
            at += 2 + 2 * word
    return bytes(out[:nbytes])


def check(rom):
    data = rom.file('/data.bin')
    arc = Archive(data, aa_census.PAIR_ARCHIVE)
    table = slots(rom)
    ends = collections.Counter()
    bad = 0
    total = cues = longest = npieces = 0
    shape_of = shapes(rom)
    for n, (pair, header) in enumerate(table):
        if 2 * pair + 1 >= len(arc):
            continue                    # an unused slot: no such pair
        blob = arc.entry(2 * pair + 1)
        try:
            fr, how = frames(blob, header)
        except AnimError as e:
            print(f'slot {n} (pair {pair}, +{header:#x}): {e}')
            bad += 1
            continue
        gfx = arc.entry(2 * pair)
        sect = struct.unpack_from('<I', blob, header + 4)[0]
        try:
            if sect >= len(gfx):
                raise AnimError(f'graphics section {sect:#x} is past the graphics blob')
            pals, base, packed = section(gfx, sect)
            for layout, _d, flags, _e, _c in fr:
                for _x, _y, shape, pal, tile in pieces(blob, header, layout, flags & 1):
                    if shape not in shape_of:
                        raise AnimError(f'a piece of shape {shape:#x}')
                    if pal >= len(pals):
                        raise AnimError(f'palette {pal} of {len(pals)}')
                    got = piece_tiles(gfx, base, packed, tile, shape_of[shape][2])
                    if len(got) != shape_of[shape][2]:
                        raise AnimError(f'tile {tile:#x}: data runs past the blob')
                    npieces += 1
        except (AnimError, struct.error) as e:
            print(f'slot {n} (pair {pair}, +{header:#x}): {e}')
            bad += 1
            continue
        ends[how] += 1
        total += len(fr)
        cues += sum(1 for f in fr if f[2] & 6)
        longest = max(longest, len(fr))
    print(f'{sum(ends.values())} slots walked, {total} frames (longest {longest}), '
          f'{cues} with a cue, {npieces} pieces drawn; endings: {dict(ends)}; {bad} bad')
    return bad == 0


def show(rom, n):
    data = rom.file('/data.bin')
    arc = Archive(data, aa_census.PAIR_ARCHIVE)
    pair, header = slots(rom)[n]
    fr, how = frames(arc.entry(2 * pair + 1), header)
    print(f'slot {n}: pair {pair}, animation at +{header:#x}, {len(fr)} frames, ends: {how}')
    for i, (layout, duration, flags, effect, cue) in enumerate(fr):
        note = ''
        if flags & 2:
            note += f'  effect {effect:#x}'
        if flags & 4:
            note += f'  cue {cue:#x}'
        print(f'  {i:3d}: layout +{layout:#06x}  {duration:3d} frames  flags {flags:#04x}{note}')


def sheet(rom, n):
    from PIL import Image
    import aa_gfx
    data = rom.file('/data.bin')
    arc = Archive(data, aa_census.PAIR_ARCHIVE)
    pair, header = slots(rom)[n]
    blob, gfx = arc.entry(2 * pair + 1), arc.entry(2 * pair)
    fr, how = frames(blob, header)
    pals, base, packed = section(gfx, struct.unpack_from('<I', blob, header + 4)[0])
    shape_of = shapes(rom)
    distinct = []
    for f in fr:
        if (f[0], f[2] & 1) not in distinct:
            distinct.append((f[0], f[2] & 1))
    cell = 256
    out = Image.new('RGB', (cell * min(len(distinct), 8),
                            cell * ((len(distinct) + 7) // 8)), (32, 0, 32))
    for i, (layout, wide) in enumerate(distinct):
        ox, oy = (i % 8) * cell + cell // 2, (i // 8) * cell + cell // 2
        # The first piece is drawn first: sub_02020D24 fills the OAM from
        # entry 127 down, so the first piece is at the back.
        for x, y, shape, pal, tile in pieces(blob, header, layout, wide):
            w, h, nbytes = shape_of[shape]
            raw = piece_tiles(gfx, base, packed, tile, nbytes)
            rgb = aa_gfx.palette(pals[pal])
            for t in range(nbytes // 32):
                tx, ty = (t % (w // 8)) * 8, (t // (w // 8)) * 8
                for py in range(8):
                    for px in range(8):
                        b = raw[t * 32 + py * 4 + px // 2]
                        c = (b >> 4) if px & 1 else (b & 15)
                        if c:
                            X, Y = ox + x + tx + px, oy + y + ty + py
                            if 0 <= X < out.width and 0 <= Y < out.height:
                                out.putpixel((X, Y), tuple(rgb[3 * c:3 * c + 3]))
    here = os.path.dirname(os.path.abspath(__file__))
    path = os.path.join(os.path.dirname(here), 'build', 'sheets', f'anim_{n}.png')
    os.makedirs(os.path.dirname(path), exist_ok=True)
    out.save(path)
    print(f'{path}: {len(distinct)} distinct frames of {len(fr)}, ends: {how}, '
          f'{"packed" if packed else "plain"} tiles, {len(pals)} palettes')


def main(argv):
    try:
        rom = Rom.open()
        if argv == ['--check']:
            return 0 if check(rom) else 1
        if len(argv) == 2 and argv[0] == '--slot':
            show(rom, int(argv[1], 0))
            return 0
        if len(argv) == 2 and argv[0] == '--sheet':
            sheet(rom, int(argv[1], 0))
            return 0
    except (RomError, AnimError) as e:
        print(f'aa_anim: {e}', file=sys.stderr)
        return 1
    print('usage: aa_anim.py --check | --slot N | --sheet N', file=sys.stderr)
    return 2


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
