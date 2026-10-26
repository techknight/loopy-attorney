#!/usr/bin/env python3
# Loopy Attorney
# Copyright (C) 2026 Derek Quenneville
# SPDX-License-Identifier: GPL-2.0-or-later
"""What every pack generator needs: the Loopy's colour word, the palette
split, and **how one background is stored on the cartridge**.

Split out of tools/aa_pack_gen.py when that file passed the commit
guard's 64 KB, so that tools/aa_pack_screens.py could take the three
screen generators without importing back into it.

`bake` moved here on 2026-09-22 for a second reason, and it is the one
that matters. tools/aa_census.py is "the one definition of the asset
set, shared by this report, the decoder check and the budget check" --
but it was handing the budget every background **as the DS stores it**,
8bpp with a 256-colour palette, while the cartridge stores something
else entirely: re-quantised to PAL_COLOURS in the hardware's five-bit
space and re-indexed from PAL_BASE (decisions D11 and D15). The budget
was therefore charging for pictures the port does not carry, by
**140,626 bytes** on the 91 it had baked.

aa_pack_gen imports aa_census, so the census could not import the bake
back. Here, both can.
"""
import struct

import aa_codec
import aa_gfx
from aa_arc import Archive
from aa_facts import facts

VIEW_W, VIEW_H = 256, 192

# The palette split, **decision D11 signed off 2026-09-21 and widened for
# D15 on 2026-09-22** (DIFFERENCES.md):
#
#     0..15    the text layer, the dialogue box and its name tags
#     16..79   four 16-colour banks for the characters and objects
#     80..255  the background
#
# The Loopy has one 256-entry palette for the bitmap, the tile layers and
# the sprites together, and the parts add up to more than it holds: a
# background wants 224 entries as the DS stores it, the text 16, and each
# character or object 16 more.
PAL_BASE = 80
PAL_COLOURS = 256 - PAL_BASE            # 176

# **Pictures baked to fewer colours**, so the objects over them get the
# banks above (platform/lp_anim.c, "Banks above the picture"). D25 (the
# user, 2026-09-26): the courtroom's overview, picture 6, has seven
# figures in six palettes over it; at 144 colours two more banks are free
# (entries 224-255) and every figure shows.
PICTURE_COLOURS = {0x06: 144}

# **Pictures baked to sixteen colours at four bits**: the episode select's
# key art and courthouse (decision D23 option E, the user, 2026-09-30;
# DIFFERENCES.md). 256 x 384 each; at 176 colours the five would be
# 245 KB, at sixteen 115 KB. The sixteen are chosen as the Move
# thumbnails' are -- k-means in OKLab over the picture's colours
# (tools/aa_census.py) -- here over the whole picture, and the result is
# an ordinary four-bit picture, which the port widens from PAL_BASE.
SIXTEEN_COLOUR_PICTURES = (0xE3,)

# **The case art, fitted to the view** (the user, 2026-10-12, replacing
# D23's sixteen colours and the scroll): each 256 x 384 picture halved
# to 128 x 192 by a 2 x 2 average in the hardware's five-bit RGB, set
# in the middle of a 256 x 192 picture between black bands, and
# quantised to the 176 colours every background has. The whole art is
# on screen at once and keeps its colour; src/aa_title.c shows it at
# rest (AA_SELECT_ART_FIT).
FIT_HALF_PICTURES = (0xCE, 0xCF, 0xD0, 0xD1)

# **Case 3's opening, the two drifting pictures** (0x4A and 0x4B share
# one record; decision D31, the user, 2026-10-12). The DS does not show
# the record as a tall picture: sub_0201E360 sends its first 0x6000
# bytes of tiles -- the top half, the moon on the sky -- to BG3
# (0x0201E4E8: 0x02104FE0, slot 0x15), over a 25-row map whose last
# row is tile 0, and unpacks its own layer over the rest of the
# staging (the grass, overlay 2 below, BG2). The bottom half (the
# duel's silhouettes) is never on screen for these two. So the port
# keeps the record's height, for the tall picture's vertical view the
# drift moves (BG3 VOFS 8 + count / 40, src/aa_frame.c), with the
# bottom half the darkest colour: what tile 0 rows show under it.
DRIFT_PICTURES = (0x4A, 0x4B)
DRIFT_LAYER = 0x01E0D0F4           # /data.bin: sub_0201E360's own archive


def _fit_half(px, pal, w, h):
    """A 256 x 384 picture -> 256 x 192 RGB texels: halved, centred,
    black either side."""
    entries = struct.unpack(f'<{len(pal) // 2}H', pal)
    rgb = [(e & 31, (e >> 5) & 31, (e >> 10) & 31) for e in entries]
    if (w, h) != (VIEW_W, 2 * VIEW_H):
        raise ValueError(f'case art is {w} x {h}, not 256 x 384')
    half_w, left = VIEW_W // 2, VIEW_W // 4
    out = [(0, 0, 0)] * (VIEW_W * VIEW_H)
    for y in range(VIEW_H):
        for x in range(half_w):
            acc = [0, 0, 0]
            for dy in (0, 1):
                for dx in (0, 1):
                    i = px[(2 * y + dy) * w + 2 * x + dx]
                    c = rgb[i] if i < len(rgb) else (0, 0, 0)
                    for a in range(3):
                        acc[a] += c[a]
            out[y * VIEW_W + left + x] = tuple((v + 2) // 4 for v in acc)
    return out


def _quantise_rgb(texels, limit=PAL_COLOURS):
    """RGB texels -> (pixels re-indexed from PAL_BASE, colours), as
    quantise() does for a paletted picture."""
    hist = {}
    for k in texels:
        hist[k] = hist.get(k, 0) + 1
    colours = sorted(hist) if len(hist) <= limit else median_cut(dict(hist), limit)
    where = {k: nearest(colours, k) for k in hist}
    return bytes(PAL_BASE + where[k] for k in texels), colours


def _sixteen(px, pal):
    """8-bit texels and their DS palette -> (packed nibbles, 16 colours)."""
    import aa_census                    # it imports this module: at call time
    entries = struct.unpack(f'<{len(pal) // 2}H', pal)
    rgb = [(e & 31, (e >> 5) & 31, (e >> 10) & 31) for e in entries]
    hist = {}
    for i in px:
        c = rgb[i] if i < len(rgb) else (0, 0, 0)
        hist[c] = hist.get(c, 0) + 1
    chosen = aa_census._kmeans(hist, 16)
    lab = [aa_census._oklab(c) for c in chosen]
    near = {}
    for c in hist:
        lc = aa_census._oklab(c)
        near[c] = min(range(len(chosen)), key=lambda k: aa_census._d2(lc, lab[k]))
    packed = bytearray((len(px) + 1) // 2)
    for p, i in enumerate(px):
        v = near[rgb[i] if i < len(rgb) else (0, 0, 0)] & 15
        packed[p // 2] |= v << (4 * (p & 1))
    colours = list(chosen) + [(0, 0, 0)] * (16 - len(chosen))
    return bytes(packed), colours


# Opcode 46's **two fixed overlays** (op_46 at 0x0202BA70, read
# 2026-09-22). Each is one block of /data.bin holding three things:
#
#     +0        0x20     a 16-colour palette
#     +0x20     0x600    a 32 x 24 map
#     +0x620    varies   4bpp tiles
#
# and the handler builds a full-screen picture out of them -- a field of
# tile 0x42 with the map's cells, numbered `entry + 0x42`, over it. Tile
# 0x42 is the blob's tile 0, so the +0x42 cancels and a map entry is a
# plain tile index.
#
# It **replaces the background**: the handler asks for preset 7 (the main
# engine's BG2 control) and turns BG2 on, which is the layer the
# background module owns. So the port loads it as a backdrop, the same
# way it loads a picture, and the scene's own scroll (+/-14, which
# src/aa_vm.c's Op46 already sets) moves it.
OVERLAYS = (
    # (base, tile bytes) -- which one is chosen by bit 0 of the opcode's
    # argument, and the tile length is the handler's own constant for it.
    (0x021E155C, 0x1EE0),       # arg & 0xF != 1
    (0x021E3A5C, 0x25A0),       # arg & 0xF == 1
)


def overlay_flat(data, base, tile_bytes):
    """One overlay as a flat 256 x 192 4bpp image and its colours."""
    pal = data[base:base + 0x20]
    mp = data[base + 0x20:base + 0x20 + 0x600]
    tl = data[base + 0x620:base + 0x620 + tile_bytes]
    cells = struct.unpack(f'<{len(mp) // 2}H', mp)
    out = bytearray(VIEW_W * VIEW_H // 2)
    for cy in range(VIEW_H // 8):
        for cx in range(VIEW_W // 8):
            c = cells[cy * (VIEW_W // 8) + cx]
            t = c & 0x3FF
            tile = tl[t * 32:t * 32 + 32]
            if len(tile) < 32:
                # Past the tiles this overlay carries: the map should not
                # name one, and a generator that painted rubbish here
                # would be hard to see on screen.
                raise ValueError(f'overlay at {base:#x}: cell names tile '
                                 f'{t}, past its {len(tl) // 32}')
            for row in range(8):
                src = tile[(7 - row if c & 0x800 else row) * 4:][:4]
                px = []
                for b in src:
                    px.append(b & 15)
                    px.append(b >> 4)
                if c & 0x400:
                    px = px[::-1]
                at = ((cy * 8 + row) * VIEW_W + cx * 8) // 2
                for i in range(0, 8, 2):
                    out[at + i // 2] = px[i] | (px[i + 1] << 4)
    colours = [(w & 31, (w >> 5) & 31, (w >> 10) & 31)
               for w in struct.unpack(f'<{len(pal) // 2}H', pal)]
    return bytes(out), colours


# **Overlay 2: case 3's opening grass** (decision D31). sub_0201E360's
# own archive (/data.bin 0x01E0D0F4): entry 0 the sixteen colours (0
# white, transparent; the rest black), entries 1-6 the 768 tiles,
# 0x6000 bytes, which it lays in BG2's 64-wide map row by row in
# columns 1-32 (tile 0x80, a blank one, in 0 and 33). The port
# carries it flat, 256 x 192 at four bits, and slides it by BG2's
# offset (platform/lp_layer2.c).
def drift_flat(data):
    arc = Archive(data, DRIFT_LAYER)
    pal = arc.entry(0)
    tl = b''.join(aa_codec.decode(arc.entry(k)) for k in range(1, len(arc)))
    if len(tl) != 0x6000:
        raise ValueError(f'the drift layer unpacks to {len(tl):#x}, not 0x6000')
    out = bytearray(VIEW_W * VIEW_H // 2)
    for t in range(768):
        cx, cy = t % 32, t // 32
        for row in range(8):
            src = tl[t * 32 + row * 4:t * 32 + row * 4 + 4]
            at = ((cy * 8 + row) * VIEW_W + cx * 8) // 2
            out[at:at + 4] = src
    colours = [(w & 31, (w >> 5) & 31, (w >> 10) & 31)
               for w in struct.unpack(f'<{len(pal) // 2}H', pal)]
    return bytes(out), colours


def loopy_words(colours):
    """(r, g, b) in 0..31 -> the Loopy's r<<10|g<<5|b, as big-endian
    halfwords: the SH-1's own order, so the port reads them straight."""
    out = bytearray()
    for r, g, b in colours:
        out += struct.pack('>H', (r << 10) | (g << 5) | b)
    return bytes(out)


def median_cut(hist, want):
    """{(r, g, b): how many pixels} in the hardware's 0..31 -> at most
    `want` colours, by median cut weighted by how often each appears.

    Stdlib, because every tool here is, and in the
    five-bit space the hardware has rather than in eight, so what is
    measured is what the console shows.
    """
    boxes = [list(hist.items())]
    while len(boxes) < want:
        best, best_score = -1, 0
        for i, box in enumerate(boxes):
            if len(box) < 2:
                continue
            weight = sum(c for _k, c in box)
            spread = max(max(k[a] for k, _c in box) - min(k[a] for k, _c in box)
                         for a in range(3))
            if spread * weight > best_score:
                best, best_score = i, spread * weight
        if best < 0:
            break                       # every box is one colour already
        box = boxes.pop(best)
        axis = max(range(3),
                   key=lambda a: max(k[a] for k, _c in box)
                   - min(k[a] for k, _c in box))
        box.sort(key=lambda kc: kc[0][axis])
        half = sum(c for _k, c in box) // 2
        run, cut = 0, 1
        for j, (_k, c) in enumerate(box):
            run += c
            if run >= half:
                cut = max(1, min(j, len(box) - 1))
                break
        boxes.append(box[:cut])
        boxes.append(box[cut:])
    out = []
    for box in boxes:
        weight = sum(c for _k, c in box)
        out.append(tuple(int(round(sum(k[a] * c for k, c in box) / weight))
                         for a in range(3)))
    return out


def nearest(palette, colour):
    best, best_d = 0, 1 << 30
    for i, p in enumerate(palette):
        # Green weighted as the eye weighs it, which is what the
        # comparison sheet was judged by.
        d = (3 * (p[0] - colour[0]) ** 2 + 6 * (p[1] - colour[1]) ** 2
             + (p[2] - colour[2]) ** 2)
        if d < best_d:
            best, best_d = i, d
    return best


def quantise(pixels, pal, limit=PAL_COLOURS):
    """An 8bpp picture and its DS palette -> (pixels re-indexed from
    PAL_BASE, at most `limit` Loopy colours). Untouched when it already
    fits."""
    rgb = [(w & 31, (w >> 5) & 31, (w >> 10) & 31)
           for w in struct.unpack(f'<{len(pal) // 2}H', pal)]
    hist = {}
    for b in pixels:
        k = rgb[b]
        hist[k] = hist.get(k, 0) + 1
    if len(hist) <= limit:
        colours = sorted(hist)
    else:
        colours = median_cut(dict(hist), limit)
    where = {k: nearest(colours, k) for k in hist}
    out = bytes(PAL_BASE + where[rgb[b]] for b in pixels)
    return out, colours


def bake(rom, data, record, colours_out=None, picture=None):
    """One picture -> (payload, width, height, bpp, palette entries), or
    None when the port has no place for it yet. `colours_out`, a list,
    receives the cartridge colours in order (the pastes are quantised
    against them, tools/aa_pack_paste.py). `picture`, the picture's ID,
    finds a smaller colour count in PICTURE_COLOURS.

    **This is what the cartridge stores**, so it is what the budget has
    to be charged for as well: tools/aa_census.py calls it too.
    """
    arm9, base = rom.arm9(), rom.arm9_base
    off, _size, flags, variant = record
    if variant != aa_gfx.NO_VARIANT:
        off, _size = struct.unpack_from(
            '<2I', arm9, facts(rom)['VARIANT_TABLE'] + 8 * variant - base)
    try:
        arc = Archive(data, off)
    except Exception:
        return None                     # the two records in the other format
    four = bool(flags & aa_gfx.FLAG_4BPP)
    body = b''.join(aa_codec.decode(arc.entry(k)) for k in range(1, len(arc)))
    # **The picture's own width, from its flags** (notes\docs\render.md,
    # settled 2026-09-22): the low two bits are 1 for 512 x 192 and 2 for
    # 384 x 192, and bit 2 is a 256 x 384 tall one. Eleven of the pictures
    # cases 1-4 reach are one of those, and they were left out of the pack
    # while the geometry was open. It is not open any more, so they are
    # baked at their own width and the height falls out of the tile count.
    #
    # Of the eleven, five are 512 x 192 -- the rooms the investigation
    # pans -- and six are 256 x 384. None is 384 wide, but the case is
    # here because the flag has it.
    across = {1: 512, 2: 384}.get(flags & 3, VIEW_W) // 8
    w, h, px = aa_gfx.untile(body, four, across)
    if w not in (VIEW_W, 384, 2 * VIEW_W) or h not in (VIEW_H, 2 * VIEW_H):
        return None                     # a shape the port has no place for
    pal = arc.entry(0)
    colours = None
    if four and picture in DRIFT_PICTURES and h == 2 * VIEW_H:
        entries = struct.unpack(f'<{len(pal) // 2}H', pal)
        dark = min(range(1, 16), key=lambda i: (entries[i] & 31) + ((entries[i] >> 5) & 31)
                   + ((entries[i] >> 10) & 31))
        px = list(px[:w * VIEW_H]) + [dark] * (w * VIEW_H)
    if four:
        # Index 0 is the DS's transparent one, and exactly one background
        # in cases 1-4 uses it: picture 0x17, over 61% of its area. Its
        # colour 0 is black and so is what the DS shows through it, so the
        # port drawing it opaque comes out the same. A picture whose key
        # colour is not black would not, and would need a real answer
        # about what is behind it -- so it fails here rather than quietly
        # painting a key colour on the screen.
        if 0 in px:
            key = pal[0] | (pal[1] << 8)
            if key != 0:
                raise ValueError(
                    'a 4bpp picture uses index 0 and its colour is not '
                    f'black ({key:#06x}): what the DS shows through it is '
                    'untraced')
        # Back to nibbles, the order untile() unpacked them in: the low
        # nibble is the left pixel. The port widens these on the way in,
        # adding PAL_BASE, so keeping them 4bpp here is 24 KB a picture the
        # budget does not have to find.
        packedpx = bytearray(len(px) // 2)
        for i in range(0, len(px), 2):
            packedpx[i // 2] = (px[i] & 15) | ((px[i + 1] & 15) << 4)
        pixels = bytes(packedpx)
        colours = [(w2 & 31, (w2 >> 5) & 31, (w2 >> 10) & 31)
                   for w2 in struct.unpack(f'<{len(pal) // 2}H', pal)]
    elif picture in FIT_HALF_PICTURES:
        pixels, colours = _quantise_rgb(_fit_half(px, pal, w, h))
        w, h = VIEW_W, VIEW_H
    elif picture in SIXTEEN_COLOUR_PICTURES:
        pixels, colours = _sixteen(px, pal)
        four = True
    else:
        # D11 and D15: down to PAL_COLOURS and re-indexed from PAL_BASE,
        # so the entries below belong to the text and to the cast.
        pixels, colours = quantise(px, pal,
                                   PICTURE_COLOURS.get(picture, PAL_COLOURS))
    if colours_out is not None:
        colours_out.extend(colours)
    return (pixels + loopy_words(colours), w, h, 4 if four else 8,
            len(colours))


# The closing card (game state 11, sub_02026EA0): one LZ block of
# /data.bin -- the English one at 0x01A7C1CC, 0x3DE7 bytes; the other
# language's at 0x01A77D1C -- that unpacks to 0x200 bytes of palette and
# 0xC000 of 8bpp tiles, 256 x 192: the game's title logo over black,
# which the case's end fades in over the ending's music. The DS runs
# each colour through sub_0201C288(c, 0x20, 0) on the way to VRAM, and
# level 0x20 is full sepia (0 is the colour): the card is brown, and the
# reveal after it fades the logo back to colour. The card is baked in
# its stored colours and the port converts them at run time
# (AaFrame_Sepia, AaPort_LogoLevel), as the DS converts its kept copy.
CARD_AT, CARD_LEN = 0x01A7C1CC, 0x3DE7


def bake_card(rom, data):
    """The closing card -> (payload, width, height, 8, palette entries),
    quantised to the port's picture range like every other 8bpp
    picture (D11)."""
    del rom
    raw = aa_codec.decode(data[CARD_AT:CARD_AT + CARD_LEN])
    if len(raw) != 0x200 + 0xC000:
        raise ValueError(f'the closing card unpacks to {len(raw)} bytes, not 0xC200')
    pal, body = raw[:0x200], raw[0x200:]
    w, h, px = aa_gfx.untile(body, False, VIEW_W // 8)
    if (w, h) != (VIEW_W, VIEW_H):
        raise ValueError(f'the closing card is {w} x {h}')
    pixels, colours = quantise(px, pal)
    return (pixels + loopy_words(colours), w, h, 8, len(colours))
