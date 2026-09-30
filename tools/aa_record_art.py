#!/usr/bin/env python3
# Loopy Attorney
# Copyright (C) 2026 Derek Quenneville
# SPDX-License-Identifier: GPL-2.0-or-later
"""The court record's art: the DS's touch screen under the list (touch
state 0B) and the item's detail (0C), in the DS's own layout.

    python3 tools/aa_record_art.py            # the pieces, banks and sizes
    python3 tools/aa_record_art.py --check    # also re-render every variant
                                              # from the baked form and
                                              # compare (slow)
    python3 tools/aa_record_art.py --png DIR  # the port's look (Pillow)

record_art(rom) is what tools/aa_record_art_gen.py bakes. On the DS the
record is on the touch screen over a courthouse picture, with furniture
on it that is partly textured quads (the shelf, the name bar, the side
bars, the detail's band, rails, desk and frames) and partly OBJ (the
title, the plates, the light grey frame round them). The port draws the
record over its whole view (decision D12), so this art is its backdrop
there, composed once (platform/lp_record.c).

Where each thing comes from (the USA ROM):

  backdrop     sub_0203ADD0(0) case 0: /data.bin 0x01C0ED5C, LZ10 -> a
               32-byte palette + 0x6000 bytes of 4bpp tiles, map n | 0x2000
  stripes      sub_0203ADD0(0xD): /data.bin 0x02F6C608, tile 0x61 colour 2
               (0x39CE) on the lines y % 4 == 2, blended over the layers
               below -- measured +28 of 255 on every channel (+3.5 in five
               bits: the Loopy's twin bank rounds it to +4). The port puts
               them on the backdrop only (the user, 2026-09-26)
  textures     sai_10 (English) 0x02556B6C, sai_11 0x0255EC00, sai_13
               0x02562C34 in /data.bin (sub_02095D00 loads sai_11 and
               sai_13 through sub_0204301C; sai_10 is in the load list at
               0x020B6574); regions from the texture record table
               0x020B990C (0x14 a record: +4 u, +6 v, +8 w, +0xA h)
  quads        sub_02040ED0 -> sub_0203F0B8: x..x+w, y..y+h, the texture
               region stretched over it
  OBJ art      table 0x020BAF78 (0x1C a kind; English data at +0xC, size
               +0x10, byte 1 of +0 the shape), laid out by sub_02044094:
               the shape table 0x020BAA9C (columns, rows, OBJ size), OBJ
               sizes 0x020BAA3C; each OBJ's tiles 1D, row-major
  OBJ palettes sub_020442F4: banks 2..7 from 0x02F51288, then 4 <-
               0x02F51348, 5 <- 0x02F51268, 6 <- 0x02F51368; sub_02095D00:
               8 <- 0x02F514A8, 9 <- 0x02F51528, 10 <- 0x02F51548
  plates       the piece table 0x020B5764 (sub_02038E88 draws piece n's
               kind at its rest x, y in palette = its group; OBJ priority
               1 for the title's kinds, else 0); layout 0x0B
               (sub_02037B50) wants piece 2 (Back), 7 or 0x14 (the tab
               plate), 0x26/0x29 or 0x25/0x28 (the title), 0x2E (its
               slant), 0x2B-0x2D (its bar; kind 0x39 drawn 200% wide by
               sub_02043BD0); 0x0C Check; 0x0E Present (layout 9)
  frame        the button set (sub_02038C0C, table 0x020BC8AC, 0xA6 bytes a
               half, set n = halves n and n + 1): kinds 0-4 in palette 5,
               drawn after the pieces -- in front of the title, behind the
               plates. Set 0x0E the list, 0x10 / 0x12 the detail with /
               without Check, 0x1C / 0x18 the trial's without / with
  layout       sub_020928E0 draws both screens' quads from the list's
               block, which mode 7 (0x020943B0, English) moves to the
               detail's rest; the words each screen rests at are below

Pixels are 4bpp, two a byte, the left pixel in the low nibble (the order
platform/lp_record.c's RecordPaint reads), rows of ceil(w / 2) bytes.
"""
import os
import struct
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)

import aa_census                            # noqa: E402
import aa_codec                             # noqa: E402
from aa_facts import facts                  # noqa: E402

BACKDROP = (0x01C0ED5C, 0x400F)
TEXTURES = {'sai_10': 0x02556B6C, 'sai_11': 0x0255EC00, 'sai_13': 0x02562C34}
# The ARM9's tables (the addresses above are the USA image's; each ROM's
# own come from tools/aa_facts.py): the texture records, the OBJ art
# (CURSOR_ART_TABLE), its shapes and OBJ sizes, and the button sets.
OBJPAL_LOADS = ((2, 0x02F51288, 6), (4, 0x02F51348, 1), (5, 0x02F51268, 1),
                (6, 0x02F51368, 1), (8, 0x02F514A8, 1), (9, 0x02F51528, 1),
                (10, 0x02F51548, 1))

# texture record -> texture: 0x16-0x1D sai_10's, 0x1E-0x22 sai_11's,
# 0x23-0x30 sai_13's (the record's +0 names it)
REC_TEX = {}
for _r in range(0x16, 0x1E):
    REC_TEX[_r] = 'sai_10'
for _r in range(0x1E, 0x23):
    REC_TEX[_r] = 'sai_11'
for _r in range(0x23, 0x31):
    REC_TEX[_r] = 'sai_13'

STRIPE_ADD_5BIT = 4


def ds_to_loopy(w):
    r, g, b = w & 31, (w >> 5) & 31, (w >> 10) & 31
    return (r << 10) | (g << 5) | b


def loopy_rgb(w):
    return (w >> 10) & 31, (w >> 5) & 31, w & 31


class Src:
    def __init__(self, rom):
        self.a9 = rom.arm9()
        self.base = rom.arm9_base
        f = facts(rom)
        self.texrec_at, self.art_at = f['TEXTURE_RECORDS'], f['CURSOR_ART_TABLE']
        self.shapes_at, self.objsize_at = f['OBJ_SHAPES'], f['OBJ_SIZES']
        self.framesets_at = f['BUTTON_SETS']
        self.data = rom.file('/data.bin')
        raw = aa_codec.decode(self.data[BACKDROP[0]:BACKDROP[0] + BACKDROP[1]])
        if len(raw) != 0x6020:
            raise ValueError(f'the record backdrop unpacks to {len(raw)} bytes')
        self.bd_pal = list(struct.unpack('<16H', raw[:32]))
        t = raw[32:]
        self.bd = [[(t[((y // 8) * 32 + x // 8) * 32 + (y % 8) * 4 + (x % 8) // 2]
                     >> (4 * (x & 1))) & 15 for x in range(256)] for y in range(192)]
        self.tex = {}
        for n, off in TEXTURES.items():
            fmt, w, h, bits, px, pal = aa_census.container(self.data, off)
            if fmt != 3 or bits != 4:
                raise ValueError(f'{n}: format {fmt}, {bits} bits')
            self.tex[n] = (w, h, px, list(struct.unpack('<%dH' % (len(pal) // 2), pal)))
        self.objpal = [[0] * 16 for _ in range(16)]
        for bank, off, n in OBJPAL_LOADS:
            ws = struct.unpack_from('<%dH' % (16 * n), self.data, off)
            for i in range(n):
                self.objpal[bank + i] = list(ws[i * 16:i * 16 + 16])

    def texrec(self, r):
        return struct.unpack_from('<4H', self.a9, self.texrec_at + r * 0x14 + 4 - self.base)

    def tex_region(self, r, pal=0):
        """-> (w, h, rows of indices, 16 DS words) of texture record r."""
        tw, _th, px, pal_all = self.tex[REC_TEX[r]]
        u, v, w, h = self.texrec(r)
        rows = [[(px[((v + j) * tw + u + i) // 2] >> (4 * ((u + i) & 1))) & 15
                 for i in range(w)] for j in range(h)]
        return w, h, rows, pal_all[pal * 16:pal * 16 + 16]

    def kind(self, k):
        """-> (w, h, rows) of OBJ art kind k (English), as sub_02044094 lays it."""
        words = struct.unpack_from('<7I', self.a9, self.art_at + k * 0x1C - self.base)
        code = (words[0] >> 8) & 0xFF
        off, size = words[3], words[4]
        cols, nrows, obj = struct.unpack_from('<3H', self.a9, self.shapes_at + code * 6 - self.base)
        ow, oh = struct.unpack_from('<2H', self.a9, self.objsize_at + obj * 4 - self.base)
        W, H = cols * ow, nrows * oh
        rows = [[0] * W for _ in range(H)]
        blk = self.data[off:off + size]
        t = 0
        for rr in range(nrows):
            for cc in range(cols):
                for ty in range(oh // 8):
                    for tx in range(ow // 8):
                        tb = blk[t * 32:t * 32 + 32]
                        t += 1
                        for y in range(8):
                            for x in range(8):
                                rows[rr * oh + ty * 8 + y][cc * ow + tx * 8 + x] = \
                                    (tb[y * 4 + x // 2] >> (4 * (x & 1))) & 15
        if t * 32 != size:
            raise ValueError(f'art kind {k:#x}: {t * 32} bytes laid, {size} stored')
        return W, H, rows

    def frame_half(self, n):
        at = self.framesets_at + n * 0xA6 + 4 - self.base
        out = []
        for i in range(16):
            k, _b, x, y, hf, vf = struct.unpack_from('<bBhhBB', self.a9, at + i * 10)
            if k == -1:
                break
            out.append((k, x, y, hf, vf))
        return out


def _squeeze(rows, axis):
    """Two columns ('x') or two rows ('y') of a region uniform along that
    axis -- what the DS's stretched quad amounts to; checked."""
    if axis == 'x':
        for r in rows:
            if len(set(r)) != 1:
                raise ValueError('a stretched piece is not uniform across')
        return [r[:2] for r in rows]
    for r in rows:
        if r != rows[0]:
            raise ValueError('a stretched piece is not uniform down')
    return [list(rows[0]) for _ in range(2)]


def _pack(rows):
    w = len(rows[0])
    out = bytearray()
    for r in rows:
        rr = list(r) + [0] * (w & 1)
        for i in range(0, len(rr), 2):
            out.append(rr[i] | (rr[i + 1] << 4))
    return bytes(out)


# name -> ('tex', texture record, palette, squeeze) | ('obj', kind, OBJ bank, squeeze)
PIECE_SRC = [
    # the list's shelf (sub_0204190C / sub_02041BA8)
    ('shelf_end_l', ('tex', 0x1E, 0, None)),
    ('shelf_end_r', ('tex', 0x1F, 0, None)),
    ('shelf_mid', ('tex', 0x20, 0, None)),
    # the name bar, the detail's panel frame (records 0x27-0x2C)
    ('bar_l', ('tex', 0x27, 0, None)),
    ('bar_r', ('tex', 0x28, 0, None)),
    ('bar_mid', ('tex', 0x29, 0, 'x')),
    ('bar_foot_l', ('tex', 0x2A, 0, None)),
    ('bar_foot_r', ('tex', 0x2B, 0, None)),
    ('bar_foot_mid', ('tex', 0x2C, 0, 'x')),
    # the side bars (sub_02083448 left, sub_02083204 right), palette 0
    ('side_top_l', ('tex', 0x16, 0, None)),
    ('side_mid_l', ('tex', 0x17, 0, 'y')),
    ('side_bot_l', ('tex', 0x18, 0, None)),
    ('side_top_r', ('tex', 0x1A, 0, None)),
    ('side_mid_r', ('tex', 0x1B, 0, 'y')),
    ('side_bot_r', ('tex', 0x1C, 0, None)),
    # the list's page arrows over the side bars, drawn by the frame: recs
    # 0x19 and 0x1D at (0 + wobble, 96) and (240 - wobble, 96), the wobble
    # 0, 1, 2, 3, 2, 1 a step every three frames (0x020C9F44)
    ('arrow_l', ('tex', 0x19, 0, None)),
    ('arrow_r', ('tex', 0x1D, 0, None)),
    # the icon frame's corners (0x020CA3AC, 0x020CA40C)
    ('corner_tl', ('tex', 0x23, 0, None)),
    ('corner_tr', ('tex', 0x24, 0, None)),
    ('corner_bl', ('tex', 0x25, 0, None)),
    ('corner_br', ('tex', 0x26, 0, None)),
    # the detail's band, rails and desk
    ('band', ('tex', 0x22, 0, 'x')),
    ('rail', ('tex', 0x30, 0, 'x')),
    ('desk_l', ('tex', 0x2D, 0, None)),
    ('desk_r', ('tex', 0x2E, 0, None)),
    ('desk_mid', ('tex', 0x2F, 0, 'x')),
    # OBJ: the title, its bar, the plates, the frame, the rail studs
    ('title_ev_a', ('obj', 0x38, 6, None)),
    ('title_ev_b', ('obj', 0x41, 6, None)),
    ('title_pr_a', ('obj', 0x37, 6, None)),
    ('title_pr_b', ('obj', 0x54, 6, None)),
    ('title_slant', ('obj', 0x42, 6, None)),
    ('title_bar', ('obj', 0x39, 6, 'x')),
    ('plate_back', ('obj', 0x07, 2, None)),
    ('plate_profiles', ('obj', 0x0B, 2, None)),
    ('plate_evidence', ('obj', 0x17, 2, None)),
    ('plate_check', ('obj', 0x10, 2, None)),
    ('plate_present', ('obj', 0x12, 2, None)),
    ('frame_fill', ('obj', 0x00, 5, 'x')),
    ('frame_edge', ('obj', 0x01, 5, None)),
    ('frame_slant', ('obj', 0x03, 5, None)),
    ('rail_stud', ('obj', 0x3F, 8, None)),
]
KIND = {n: s[0] for n, s in PIECE_SRC}
# Pieces the port draws each frame rather than composes: the page arrows,
# which move.
DRAWN = ('arrow_l', 'arrow_r')


def build_pieces(src):
    """-> {name: (w, h, rows, [16 DS words])}"""
    out = {}
    for name, (typ, ref, pal, sq) in PIECE_SRC:
        if typ == 'tex':
            w, h, rows, words = src.tex_region(ref, pal)
        else:
            w, h, rows = src.kind(ref)
            words = src.objpal[pal]
        if sq:
            rows = _squeeze(rows, sq)
            h, w = len(rows), len(rows[0])
        if name == 'rail_stud':
            # one stud every 16 pixels: padded to 16 wide, a rail's row of
            # them is one repeating window
            rows = [list(r) + [0] * (16 - w) for r in rows]
            w = 16
        out[name] = (w, h, rows, list(words))
    return out


def _frame_places(src, set_no):
    """The button set's frame (sub_02038C0C): half 0 draws kind 0 at 200%
    width through sub_02043BD0, half 1 as two 16 x 32 OBJs; the other
    kinds plain, with their flips. OAM order is draw order and the first
    OBJ is in front, so the list (back to front) runs the second half
    before the first, the fills before the edges, each last record first."""
    names = {0: 'frame_fill', 1: 'frame_edge', 3: 'frame_slant'}
    out = []
    for half in (1, 0):
        recs = src.frame_half(set_no + half)
        for k, x, y, hf, vf in reversed(recs):
            if k == 0:
                out.append(('frame_fill', x, y, 0 if half == 0 else hf | (vf << 1), 32, 32))
        for k, x, y, hf, vf in reversed(recs):
            if k != 0:
                if k not in names:
                    raise ValueError(f'button set {set_no + half:#x}: kind {k}')
                out.append((names[k], x, y, hf | (vf << 1), 16, 32))
    return out


def screen_segments(src, screen, profiles, check=False, present=False):
    """The placement lists for screen '0B' or '0C' as (key, places)
    segments, back to front, each shared by every variant that has it:
    the 3D layer, the title, the rail studs, the frame, the plates. A
    place is (piece, x, y, flip, w, h), flip 1 h, 2 v; a window larger
    than its piece repeats it, smaller crops it. present: the trial's
    record (layout 9: Back, Present, the title; button sets 0x1C /
    0x18), with no tab plate."""
    segs = []
    P = []
    # The list's block words at each screen's rest (s = block + 0x1C):
    #            s24   s26   s28   s2a   a8    ac
    #   0B rest  0x20  0x24  0xC0  0x13  0x38  0x60
    #   0C rest  0x60  0x26  0x85  0x42  0x28  0x40
    # Quads of equal z: the first drawn wins (the depth test is "less"),
    # so each z group is listed in reverse draw order.
    if screen == '0B':
        s24, s26, s28, s2a, sy, sh = 0x20, 0x24, 0xC0, 0x13, 0x38, 0x60
    else:
        s24, s26, s28, s2a, sy, sh = 0x60, 0x26, 0x85, 0x42, 0x28, 0x40
    if screen == '0B':
        # z 0x3000: the shelf (0x1E at 0x18, 0x1F at 0xE0, 0x20 at 0x20,
        # 0x50, 0x80, 0xB0; y 0x38). In 0C the band, rails and desk hide it.
        P += [('shelf_mid', x, 56, 0, 48, 104) for x in (176, 128, 80, 32)]
        P += [('shelf_end_r', 224, 56, 0, 8, 104), ('shelf_end_l', 24, 56, 0, 8, 104)]
    if screen == '0C':
        # z 0x4000: the desk, 0x020CA2CC (English): 0x2D (8, 112), 0x2E
        # (240, 112), 0x2F (16, 112) 224 wide
        P += [('desk_mid', 16, 112, 0, 224, 48), ('desk_r', 240, 112, 0, 8, 48),
              ('desk_l', 8, 112, 0, 8, 48)]
        # the band, 0x020CA314 row 3: 0x22 (0, 36) 255 x 72
        P.append(('band', 0, 36, 0, 255, 72))
        # the icon frame: 0x23..0x26 at (s3e, s40) + s42 steps
        P += [('corner_br', 53, 72, 0, 34, 34), ('corner_bl', 19, 72, 0, 34, 34),
              ('corner_tr', 53, 38, 0, 34, 34), ('corner_tl', 19, 38, 0, 34, 34)]
    # the name bar / panel frame, table 0x020CA46C: x s24-7, s24+s28, s24;
    # y s26; h 18+s2a-19; the foot at y s2a+18+s26-19, 2 tall
    bh = 18 + s2a - 0x13
    fy = s2a + 18 + s26 - 0x13
    P += [('bar_foot_mid', s24, fy, 0, s28, 2), ('bar_foot_r', s24 + s28, fy, 0, 8, 2),
          ('bar_foot_l', s24 - 7, fy, 0, 8, 2),
          ('bar_mid', s24, s26, 0, s28, bh), ('bar_r', s24 + s28, s26, 0, 8, bh),
          ('bar_l', s24 - 7, s26, 0, 8, bh)]
    if screen == '0C':
        # z 0x5000: the rails, 0x020CA314 rows 1-2: 0x30 at (0, 32), (0, 106)
        P += [('rail', 0, 106, 0, 255, 6), ('rail', 0, 32, 0, 255, 6)]
    # z 0x6000: the side bars, sub_02083448(0, a8, ac) / sub_02083204(0xF0)
    for side, x in (('r', 240), ('l', 0)):
        P += [('side_bot_' + side, x, sy + sh - 16, 0, 16, 16),
              ('side_mid_' + side, x, sy + 16, 0, 16, sh - 32),
              ('side_top_' + side, x, sy, 0, 16, 16)]
    segs.append((('3d', screen), P))
    # OBJ at priority 1: the title (pieces 0x25-0x2E), later OAM behind
    P = []
    P.append(('title_slant', 64, 0, 0, 16, 32))
    for x in (208, 144, 80):
        P.append(('title_bar', x, 16, 0, 64, 16))
    if profiles:
        P += [('title_pr_b', 32, 0, 0, 32, 32), ('title_pr_a', 0, 0, 0, 32, 32)]
    else:
        P += [('title_ev_b', 32, 0, 0, 32, 32), ('title_ev_a', 0, 0, 0, 32, 32)]
    segs.append((('title', profiles), P))
    if screen == '0C':
        # the rail studs: kind 0x3F in bank 8 at 16 i - 3 (i 0..15), y 0x20
        # and 0x6A -- the padded piece repeated
        segs.append((('studs',), [('rail_stud', -3, 0x20, 0, 248, 8),
                                  ('rail_stud', -3, 0x6A, 0, 248, 8)]))
    # OBJ at priority 0: the frame, then the plates (lower piece in front)
    if present:
        set_no = 0x18 if check else 0x1C
    else:
        set_no = 0x0E if screen == '0B' else (0x10 if check else 0x12)
    segs.append((('frame', set_no), _frame_places(src, set_no)))
    P = []
    if check:
        P.append(('plate_check', 176, 160, 0, 80, 32))
    if present:
        P.append(('plate_present', 88, 0, 0, 80, 32))
    elif profiles:
        P.append(('plate_evidence', 176, 0, 0, 80, 32))
    else:
        P.append(('plate_profiles', 176, 0, 0, 80, 32))
    P.append(('plate_back', 0, 160, 0, 80, 32))
    segs.append((('plates', check, present, profiles), P))
    return segs


def screen_places(src, screen, profiles, check=False, present=False):
    """The segments of screen_segments, flat."""
    return [p for _k, places in screen_segments(src, screen, profiles, check, present)
            for p in places]


def variant_index(detail, profiles, check, present):
    """The runtime's variant number: detail << 3 | profiles << 2 |
    check << 1 | present (the list has no Check: its entries repeat
    the plain ones)."""
    return (detail << 3) | (profiles << 2) | (check << 1) | present


def variant_segments(src):
    """-> [16 segment lists] by variant_index."""
    out = []
    for i in range(16):
        detail, profiles, check, present = (i >> 3) & 1, (i >> 2) & 1, (i >> 1) & 1, i & 1
        if not detail:
            check = 0
        out.append(screen_segments(src, '0C' if detail else '0B', profiles,
                                   bool(check), bool(present)))
    return out


def variants(src):
    """-> [16 placement lists] by variant_index."""
    return [[p for _k, places in segs for p in places] for segs in variant_segments(src)]


def _window_pixel(piece, flip, i, j):
    w, h, rows = piece[0], piece[1], piece[2]
    ii, jj = i % w, j % h
    if flip & 1:
        ii = w - 1 - ii
    if flip & 2:
        jj = h - 1 - jj
    return rows[jj][ii]


def coverage(pieces, places):
    """-> set of (x, y) an opaque pixel covers."""
    cov = set()
    for name, x0, y0, flip, w, h in places:
        pc = pieces[name]
        for j in range(h):
            for i in range(w):
                X, Y = x0 + i, y0 + j
                if 0 <= X < 256 and 0 <= Y < 192 and _window_pixel(pc, flip, i, j):
                    cov.add((X, Y))
    return cov


def _used_colours(pieces, names):
    cols = set()
    for n in names:
        _w, _h, packed, pal = pieces[n]
        for byte in packed:
            for v in (byte & 15, byte >> 4):
                if v:
                    cols.add(pal[v])
    return cols


def pack_banks(pieces, names, limit=15, max_banks=4):
    """The fewest 16-colour banks (index 0 transparent) holding every
    named piece whole, colours unchanged: -> [(colours, [names])].
    Exact search, pieces with the most colours first."""
    sets = {n: frozenset(_used_colours(pieces, [n])) for n in names}
    order = sorted(names, key=lambda n: -len(sets[n]))
    for nb in range(1, max_banks + 1):
        banks = [set() for _ in range(nb)]
        members = [[] for _ in range(nb)]

        def place(i):
            if i == len(order):
                return True
            n = order[i]
            tried = set()
            for b in range(nb):
                key = frozenset(banks[b])
                if key in tried:
                    continue
                tried.add(key)
                u = banks[b] | sets[n]
                if len(u) <= limit:
                    old = set(banks[b])
                    banks[b] = u
                    members[b].append(n)
                    if place(i + 1):
                        return True
                    banks[b] = old
                    members[b].pop()
            return False
        if place(0):
            return [(sorted(banks[b]), members[b]) for b in range(nb)]
    return None


def _lighten(w):
    r, g, b = loopy_rgb(w)

    def f(c):
        return min(31, c + STRIPE_ADD_5BIT)
    return (f(r) << 10) | (f(g) << 5) | f(b)


def record_art(rom):
    """-> dict:
      'backdrop':  (pixels, 16 words): 256 x 192, index 0 where every
                   variant covers it (never shown)
      'pieces':    {name: (w, h, pixels, bank number)}
      'banks':     [16 words] x n, the furniture's (colours unchanged)
      'backdrop_bank', 'stripe_bank': the backdrop's colours and their
                   lightened twins, same indices
      'variants':  [16 placement lists] by variant_index
    """
    src = Src(rom)
    raw = build_pieces(src)
    screens = variants(src)
    cov = None
    for places in screens:
        c = coverage(raw, places)
        cov = c if cov is None else cov & c
    # 15 indices, 14 colours: 0x212A and 0xA12A differ in bit 15 alone
    cols = sorted(set(ds_to_loopy(src.bd_pal[v]) for r in src.bd for v in r))
    if len(cols) > 15:
        raise ValueError(f'the record backdrop has {len(cols)} colours')
    bd_bank = [0] + cols + [0] * (15 - len(cols))
    bd_rows = [[0 if (x, y) in cov else bd_bank.index(ds_to_loopy(src.bd_pal[src.bd[y][x]]))
                for x in range(256)] for y in range(192)]
    lp = {n: (w, h, rows, [ds_to_loopy(x) for x in words])
          for n, (w, h, rows, words) in raw.items()}
    names = sorted(set(p[0] for v in screens for p in v) | set(DRAWN))
    packing = pack_banks({n: (lp[n][0], lp[n][1], _pack(lp[n][2]), lp[n][3]) for n in names},
                         names)
    if packing is None:
        raise ValueError('the record furniture does not fit four banks')
    banks, bank_of = [], {}
    for b, (colours, members) in enumerate(packing):
        banks.append([0] + list(colours) + [0] * (15 - len(colours)))
        for n in members:
            bank_of[n] = b
    pieces = {}
    for n in names:
        w, h, rows, pal = lp[n]
        bank = banks[bank_of[n]]
        pieces[n] = (w, h, _pack([[bank.index(pal[v]) if v else 0 for v in r] for r in rows]),
                     bank_of[n])
    stripes = [0] + [_lighten(w) for w in cols] + [0] * (15 - len(cols))
    return {'backdrop': (_pack(bd_rows), bd_bank), 'pieces': pieces, 'banks': banks,
            'backdrop_bank': bd_bank, 'stripe_bank': stripes, 'variants': screens,
            'segments': variant_segments(src),
            'names': names, '_src': src, '_raw': raw, '_covered': cov}


def render(art, v):
    """Variant v from the baked form alone: 192 rows of 256 Loopy words,
    None where a masked backdrop pixel would show."""
    bpx, bpal = art['backdrop']
    scr = [[None] * 256 for _ in range(192)]
    for y in range(192):
        for x in range(256):
            i = (bpx[y * 128 + x // 2] >> (4 * (x & 1))) & 15
            if i:
                scr[y][x] = (art['stripe_bank'] if y % 4 == 2 else bpal)[i]
    for name, x0, y0, flip, w, h in art['variants'][v]:
        pw, ph, packed, b = art['pieces'][name]
        rb = (pw + 1) // 2
        pal = art['banks'][b]
        for j in range(h):
            for i in range(w):
                X, Y = x0 + i, y0 + j
                if not (0 <= X < 256 and 0 <= Y < 192):
                    continue
                ii, jj = i % pw, j % ph
                if flip & 1:
                    ii = pw - 1 - ii
                if flip & 2:
                    jj = ph - 1 - jj
                c = (packed[jj * rb + ii // 2] >> (4 * (ii & 1))) & 15
                if c:
                    scr[Y][X] = pal[c]
    return scr


def check(art):
    """Every variant: no masked pixel shows, and every furniture pixel is
    the DS's own colour (the stripes aside, which are the port's)."""
    src, raw = art['_src'], art['_raw']
    for v, places in enumerate(art['variants']):
        got = render(art, v)
        want = [[ds_to_loopy(src.bd_pal[src.bd[y][x]]) for x in range(256)] for y in range(192)]
        for y in range(192):
            if y % 4 == 2:
                want[y] = [_lighten(c) for c in want[y]]
        for name, x0, y0, flip, w, h in places:
            pc = raw[name]
            for j in range(h):
                for i in range(w):
                    X, Y = x0 + i, y0 + j
                    if 0 <= X < 256 and 0 <= Y < 192:
                        c = _window_pixel(pc, flip, i, j)
                        if c:
                            want[Y][X] = ds_to_loopy(pc[3][c])
        for y in range(192):
            for x in range(256):
                if got[y][x] != want[y][x]:
                    raise ValueError(f'variant {v}: ({x}, {y}) {got[y][x]} != {want[y][x]:#06x}')
    return True


def deflate(b):
    """The build's packer (tools/aa_deflate.py)."""
    import aa_deflate
    return aa_deflate.deflate(b)


def main(argv):
    from aa_rom import Rom
    art = record_art(Rom.open())
    bpx = art['backdrop'][0]
    pieces = b''.join(art['pieces'][n][2] for n in art['names'])
    print(f'backdrop: {len(bpx)} raw, {len(deflate(bpx))} packed '
          f'({len(art["_covered"])} of 49152 pixels never shown)')
    print(f'{len(art["names"])} pieces: {len(pieces)} raw, {len(deflate(pieces))} packed')
    for b, bank in enumerate(art['banks']):
        mem = sorted(n for n in art['names'] if art['pieces'][n][3] == b)
        print(f'bank {b}:', ' '.join('%04X' % c for c in bank), '--', ', '.join(mem))
    if '--check' in argv:
        check(art)
        print('every variant re-rendered from the baked form: as the DS draws it')
    if '--png' in argv:
        from PIL import Image
        outdir = argv[argv.index('--png') + 1]
        for v in range(16):
            scr = render(art, v)
            im = Image.new('RGB', (256, 192))
            im.putdata([tuple(((c >> s) & 31) * 255 // 31 for s in (10, 5, 0)) if c is not None
                        else (255, 0, 255) for row in scr for c in row])
            im.save(os.path.join(outdir, f'record-art-{v:02d}.png'))
    return 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
