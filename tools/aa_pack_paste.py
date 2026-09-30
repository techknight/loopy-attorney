# Loopy Attorney
# Copyright (C) 2026 Derek Quenneville
# SPDX-License-Identifier: GPL-2.0-or-later
"""The investigation's ten scene-detail pastes, for tools/aa_pack_gen.py.

`sub_0205D77C(scene, 0)` runs as a room is shown and, on a story flag,
calls `sub_0205D9BC(record, 1, mode)`: a small block of tiles pasted into
the room's picture -- the Thinker gone from its stand, a stain, a note.
Ten 16-byte records at `0x020C05B4`:

    +0  u32  /data.bin offset of the packed tiles (LZ10)
    +4  u32  packed size
    +8  u16  tile x        +0xA u16  tile y     (in 8 x 8 tiles)
    +0xC u16 tiles across  +0xE u16  tiles down

The paste copies `down` rows of `across` tiles into the picture's tile
buffer at (x, y): mode bit 0 says the picture is 512 wide (a 0x1000
stride), bit 2 384 wide, bit 4 that the tiles are 4 bits (0x20 a tile),
and bit 1 skips the save of what was there. In pixels that is the
rectangle (8x, 8y, 8w, 8h), which is all the port needs: it keeps its
pictures flat.

Which record goes on which picture is `sub_0205D77C`'s own table, read
into src/aa_invest.c (AaInvest_RoomDetail) and repeated here so the
paste can be quantised **with its picture's colours**: the port stores
every 8-bit picture re-indexed into its own 176 colours (decision D11,
tools/aa_pack_util.py), and a paste's DS indices mean nothing on the
cartridge until they have been through the same map. Records 0, 1, 8
and 9 paste onto scene 0x0F -- no room, but the plan case 2's trial
shows, which RoomDetail marks on flag 0x2E: the killer's K and the
victim's V (0 and 1; 8 and 9 are the same in Japanese, left out). They
are 4 bits, and a 4-bit picture keeps its own sixteen colours, so they
need no map.
"""
import struct

import aa_codec
import aa_gfx
from aa_arc import Archive
from aa_facts import facts
from aa_pack_util import PAL_BASE, bake, nearest

# The ten records: PASTE_TABLE in tools/aa_facts.py.
PASTE_COUNT = 10
JAPANESE = (8, 9)               # the plan's two marks in Japanese; 0 and 1 are K and V
# record -> (picture it pastes onto, sub_0205D9BC's mode), from
# sub_0205D77C's cases.
TARGETS = {
    0: (0x0F, 0x110), 1: (0x0F, 0x110), 8: (0x0F, 0x110), 9: (0x0F, 0x110),
    2: (0x0C, 0x101), 4: (0x0C, 0x101),
    3: (0x00, 0x101),
    5: (0x28, 0x100), 7: (0x48, 0x100), 6: (0x50, 0x100),
}


def paste_records(rom):
    """-> [(src, size, x, y, w, h)] in tiles, the ten of them."""
    arm9, base = rom.arm9(), rom.arm9_base
    table = facts(rom)['PASTE_TABLE']
    out = []
    for n in range(PASTE_COUNT):
        src, size, xy, wh = struct.unpack_from('<4I', arm9,
                                               table + 16 * n - base)
        out.append((src, size, xy & 0xFFFF, xy >> 16, wh & 0xFFFF, wh >> 16))
    return out


def paste_blocks(rom, data, records):
    """-> ([(n, picture, x, y, w, h, payload)], [(n, why) left out]).

    `payload` is the block flat, one byte a pixel, already in the
    picture's cartridge indices; x, y, w, h in pixels.
    """
    out, left = [], []
    colours_of = {}
    palette_of = {}
    for n, (src, size, tx, ty, tw, th) in enumerate(paste_records(rom)):
        picture, mode = TARGETS[n]
        if mode & 0x10:
            # The plan's K and V (scene 0x0F, 4 bits): pasted on flag
            # 0x2E when a trial shows the plan (case 2's, section 4). The
            # port keeps a 4-bit picture's own sixteen colours at
            # PAL_BASE, so the block's indices go straight on. Records 8
            # and 9 are the Japanese pair.
            if n in JAPANESE:
                left.append((n, f'the Japanese pair, for scene {picture:#04x}'))
                continue
            baked = bake(rom, data, records[picture], picture=picture)
            if baked is None or baked[3] != 4:
                left.append((n, f'picture {picture:#04x} is not baked at 4 bits'))
                continue
            tiles = aa_codec.decode(data[src:src + size])
            if len(tiles) != tw * th * 32:
                raise ValueError(f'paste {n}: {len(tiles)} bytes for '
                                 f'{tw} x {th} tiles at 4 bits')
            w, h, px = aa_gfx.untile(tiles, True, tw)
            if (w, h) != (tw * 8, th * 8):
                raise ValueError(f'paste {n}: untiled to {w} x {h}')
            out.append((n, picture, tx * 8, ty * 8, w, h,
                        bytes(PAL_BASE + v for v in px)))
            continue
        if picture not in colours_of:
            rec = records[picture]
            cols = []
            baked = bake(rom, data, rec, colours_out=cols, picture=picture)
            if baked is None or baked[3] != 8:
                left.append((n, f'picture {picture:#04x} is not baked at 8 bits'))
                continue
            colours_of[picture] = cols
            palette_of[picture] = Archive(data, rec[0]).entry(0)
        cols = colours_of[picture]
        pal = palette_of[picture]
        tiles = aa_codec.decode(data[src:src + size])
        if len(tiles) != tw * th * 64:
            raise ValueError(f'paste {n}: {len(tiles)} bytes for '
                             f'{tw} x {th} tiles at 8 bits')
        w, h, px = aa_gfx.untile(tiles, False, tw)
        if (w, h) != (tw * 8, th * 8):
            raise ValueError(f'paste {n}: untiled to {w} x {h}')
        rgb = [(c & 31, (c >> 5) & 31, (c >> 10) & 31)
               for c in struct.unpack(f'<{len(pal) // 2}H', pal)]
        where = {}
        payload = bytearray()
        for b in px:
            if b not in where:
                where[b] = PAL_BASE + nearest(cols, rgb[b])
            payload.append(where[b])
        out.append((n, picture, tx * 8, ty * 8, w, h, bytes(payload)))
    return out, left
