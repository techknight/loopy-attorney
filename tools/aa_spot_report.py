#!/usr/bin/env python3
# Loopy Attorney
# Copyright (C) 2026 Derek Quenneville
# SPDX-License-Identifier: GPL-2.0-or-later
"""The edge-hugging hotspot report the user asked for at M4.

    python3 tools/aa_spot_report.py [--all] [--margin N]

The user's CRT hides about 5-8 px at the top and left and 1-4 px at the
right and bottom, more in the corners (workspace CLAUDE.md).  The port's
layout stays edge to edge -- losing background at the edges is fine --
but **an examine hotspot that hugs an edge is a thing the player cannot
point at**, and that is a decision for the user rather than for this
port.  So: every hotspot within `--margin` pixels of an edge, listed.

## Where the hotspots are

Game state 4's examine hit test, `sub_020353D8`, reads the list at
**0x020CE888** and walks it in 0x14-byte records:

    +0     u16  the message it plays
    +2     u8   0x00 plain, 0xFD conditional, 0xFF ends the table
    +3     u8   the flag a 0xFD record tests
    +4..   4 points, each a pair of int16 -- **a quadrilateral**, not a
                rectangle

The per-section and per-room code copies a table in with
`sub_02007498(src, 0x020CE888, n)`, and this walks the whole ARM9 for
those calls rather than carrying a list: every site whose destination is
that address is a hotspot table, whoever copies it.

The cursor is tested as a **16 x 16 box** around the pointer
(`x - 8, y - 8, 16, 16` at 0x020353E0), clamped at the screen's edges,
so a hotspot is reachable if the box can overlap it.  That is why the
report counts a hotspot as edge-hugging on the **inner** side too: a
quad whose right edge is at x 250 needs the cursor at 242 or beyond.

## What the numbers mean

x runs 0..255 in a room that fits the screen and 0..511 in one that
pans (`docs\\render.md`); y runs 0..191.  The report says which, from
the widest x it finds in the table.

The output is the game's data, so it belongs in the private notes and
never in the repository: redirect it.
"""
import os
import struct
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)

import aa_script                             # noqa: E402
from aa_mes import Script                    # noqa: E402
from aa_room_gen import find_room_copy        # noqa: E402
from aa_facts import facts                   # noqa: E402
from aa_rom import Rom, RomError             # noqa: E402

# Set for the image by bind() from tools/aa_facts.py (USA values in the
# comments): FN_COPY, sub_02007498(src, dst, n); RAM_SPOT_LIST, the list
# sub_020353D8 walks (0x020CE888); ROOM_C_TABLE (0x020B44D8), FN_STUB
# (0x02028848), ROOM_A_TABLE (0x020B421C), ROOM_B_TABLE (0x020B444C).
COPY = SPOTS = C_TABLE = C_STUB = A_TABLE = B_TABLE = None
STRIDE = 0x14
KIND_END = 0xFF
KIND_FLAG = 0xFD
VIEW_W, VIEW_H = 256, 192
WIDE_W = 512
MARGIN = 12                     # the user's own number, at M4

# Each section's own code begins at its entry in the per-frame table and
# runs to the next section's, so a copy site's address names its section
# (notes\docs\frame.md). Only the sixteen with an investigation have
# hotspots, and only the eight below 17 are in scope.
C_COUNT = 35
FIRST_MESSAGE = 0x80
BLOCK_CAP = 0x2000              # see section_blocks


def bind(rom):
    """The addresses above, for the image `rom` is (tools/aa_facts.py).
    Every entry point that opens the ROM calls this first."""
    global COPY, SPOTS, C_TABLE, C_STUB, A_TABLE, B_TABLE
    f = facts(rom)
    COPY, SPOTS, C_STUB = f['FN_COPY'], f['RAM_SPOT_LIST'], f['FN_STUB']
    A_TABLE, B_TABLE, C_TABLE = f['ROOM_A_TABLE'], f['ROOM_B_TABLE'], f['ROOM_C_TABLE']


def section_blocks(arm9, base):
    """-> [(start, end, section)], each section's own run of code."""
    import struct

    def word(a):
        return struct.unpack_from('<I', arm9, a - base)[0]

    # **Sections share blocks**: 17 and 18 have the same entry, so do
    # 22-24 and 28-30 (docs\frame.md). Group them, or the first of
    # each pair gets a zero-length range and the table is labelled with
    # the wrong one -- which is what the first run did, reporting
    # section 18 and never 17.
    shared = {}
    for sec in range(C_COUNT):
        v = word(C_TABLE + 4 * sec)
        if v != C_STUB:
            shared.setdefault(v, []).append(sec)
    starts = sorted((v, secs) for v, secs in shared.items())
    out = []
    for i, (v, secs) in enumerate(starts):
        end = starts[i + 1][0] if i + 1 < len(starts) else v + BLOCK_CAP
        # **And capped.** The gap before the next section is not the
        # block: section 15's neighbour is section 17, twelve thousand
        # bytes away in the overlay, and without a cap every copy in the
        # touch-screen code at 0x0205xxxx would be labelled section 15.
        # The real blocks are well under 0x1000; the cap is generous.
        out.append((v, min(end, v + BLOCK_CAP), secs))
    return out


def section_of(blocks, site):
    """-> the sections whose block holds the call site, or ()."""
    for start, end, secs in blocks:
        if start <= site < end:
            return tuple(secs)
    return ()


def first_line(script, section, message):
    """-> the message's first line as plain text, or None."""
    if script is None or message < FIRST_MESSAGE:
        return None
    try:
        msgs, _ = script.section(section)
    except Exception:                       # noqa: BLE001
        return None
    msg = msgs.get(message - FIRST_MESSAGE)
    if msg is None:
        return None
    text = aa_script.message_text(msg)
    for line in text.replace('\\n', '\n').split('\n'):
        line = ' '.join(line.split())
        if line and not line.startswith('{'):
            return line[:64]
    return None


# Each section's "enter a room" routine -- table B, notes\docs\frame.md
# -- begins by clearing the hotspot list and then switching on
# globals[0x68], the room:
#
#     sub_0200744C(-1, 0x020CE888, 0x280);
#     switch (globals[0x68]) { case 0: ...; case 1: ...; }
#
# and the switch is a real jump table: `ldrb rX, [rY, #0x68]`,
# `cmp rX, #n`, `addls pc, pc, rX, lsl #2`, then n + 1 branches. So the
# room a hotspot table belongs to is **readable**, not guessable: walk
# the branches, and whichever case's body makes the copy owns it.
ROOM_BYTE = 0x68
CASE_SCAN = 0x400               # a case body is a few hundred bytes


def room_cases(arm9, base, entry):
    """-> {room: (start, end)} from a B routine's jump table."""
    from capstone import Cs, CS_ARCH_ARM, CS_MODE_ARM
    md = Cs(CS_ARCH_ARM, CS_MODE_ARM)

    seen_room, limit, table_at = None, None, None
    for ins in md.disasm(arm9[entry - base:entry - base + 0x80], entry):
        op = ins.op_str
        if ins.mnemonic == 'ldrb' and op.endswith(f', #{ROOM_BYTE:#x}]'):
            seen_room = op.split(',')[0]
        elif ins.mnemonic == 'cmp' and seen_room and op.startswith(seen_room):
            try:
                limit = int(op.split('#')[1], 0)
            except (IndexError, ValueError):
                limit = None
        # `addls`, not `add`: the jump table is only taken when the room
        # is in range, and capstone keeps the condition in the mnemonic.
        elif (ins.mnemonic.startswith('add') and 'pc, pc,' in op
                and limit is not None):
            table_at = ins.address + 8
            break
    if table_at is None or limit is None:
        return {}

    import struct
    out, targets = {}, []
    for i in range(limit + 1):
        w = struct.unpack_from('<I', arm9, table_at + 4 * i - base)[0]
        if (w & 0x0F000000) != 0x0A000000:
            return {}
        off = w & 0xFFFFFF
        if off & 0x800000:
            off -= 0x1000000
        targets.append(table_at + 4 * i + 8 + off * 4)
    # A case runs until the next case's body starts, or CASE_SCAN.
    order = sorted(set(targets))
    for room, t in enumerate(targets):
        after = [x for x in order if x > t]
        out[room] = (t, min(after[0] if after else t + CASE_SCAN,
                            t + CASE_SCAN))
    return out


def scene_of(arm9, base, sec, room):
    """-> the picture the room draws, from the section's room table.

    tools/aa_room_gen.py already walks a section's entry routine for
    that table; this asks it rather than reading the table again, so
    the two cannot drift.
    """
    import struct

    if sec is None or room is None:
        return None
    entry = struct.unpack_from('<I', arm9, A_TABLE + 4 * sec - base)[0]
    if entry == C_STUB:
        return None
    at, size, _start, _talk = find_room_copy(arm9, base, entry)
    if at is None or size is None or room * 8 >= size:
        return None
    return arm9[at - base + room * 8]


def room_of(arm9, base, site):
    """-> (section, room) for a copy site, or (None, None).

    The section's B routine is found from the table at 0x020B444C, and
    the case whose body contains the site is the room. Several rooms can
    share a case body -- the default, mostly -- and then the lowest is
    answered, which is what the switch itself would do.
    """
    import struct

    for sec in range(C_COUNT):
        entry = struct.unpack_from('<I', arm9, B_TABLE + 4 * sec - base)[0]
        if entry == C_STUB or not (base <= entry < base + len(arm9)):
            continue
        for room, (start, end) in sorted(room_cases(arm9, base,
                                                    entry).items()):
            if start <= site < end:
                return sec, room
    return None, None


def tables(arm9, base):
    """-> {source address: (size, the call site)}.

    The site is kept because it is what names the section: the
    per-section code runs in contiguous blocks, so where the copy is
    made says whose table it is, and the section says which script the
    message numbers belong to.
    """
    def word(a):
        return struct.unpack_from('<I', arm9, a - base)[0]

    def imm(w):
        v, rot = w & 0xFF, (w >> 8) & 0xF
        return ((v >> (2 * rot)) | (v << (32 - 2 * rot))) & 0xFFFFFFFF

    regs, out = {}, {}
    for i in range(0, len(arm9) - 3, 4):
        w = struct.unpack_from('<I', arm9, i)[0]
        a = base + i
        if (w & 0x0F000000) == 0x0B000000:
            off = w & 0xFFFFFF
            if off & 0x800000:
                off -= 0x1000000
            if (base + i + 8 + off * 4 == COPY and regs.get(1) == SPOTS
                    and regs.get(0) is not None and regs.get(2)
                    # Only sources inside the ARM9: a few sites copy
                    # from somewhere else entirely, and a tracker that
                    # guesses wrong should come up empty rather than
                    # read whatever is at that offset.
                    and base <= regs[0] < base + len(arm9)
                    and regs[0] + regs[2] <= base + len(arm9)):
                out.setdefault(regs[0], (regs[2], a))
            regs.clear()
        elif (w & 0x0FFF0000) in (0x059F0000, 0x051F0000):
            d, o = (w >> 12) & 0xF, w & 0xFFF
            t = a + 8 + (o if (w & 0x00800000) else -o)
            if base <= t < base + len(arm9) - 3:
                regs[d] = word(t)
        elif (w & 0x0FEF0000) == 0x03A00000:
            regs[(w >> 12) & 0xF] = imm(w)
        elif (w & 0x0FE00000) == 0x01A00000:
            regs[(w >> 12) & 0xF] = regs.get(w & 0xF)
        elif (w & 0x0C000000) == 0:
            regs.pop((w >> 12) & 0xF, None)
    return out


def records(arm9, base, at, size):
    out = []
    for i in range(size // STRIDE):
        o = at - base + STRIDE * i
        msg = struct.unpack_from('<H', arm9, o)[0]
        kind, cond = arm9[o + 2], arm9[o + 3]
        if kind == KIND_END:
            break
        pts = struct.unpack_from('<8h', arm9, o + 4)
        out.append((msg, kind, cond,
                    tuple(zip(pts[0::2], pts[1::2]))))
    return out


def main(argv):
    show_all = '--all' in argv
    margin = MARGIN
    if '--margin' in argv:
        margin = int(argv[argv.index('--margin') + 1])
    try:
        rom = Rom.open()
        bind(rom)
        arm9, base = rom.arm9(), rom.arm9_base
    except RomError as e:
        print(f'aa_spot_report: {e}', file=sys.stderr)
        return 1

    found = tables(arm9, base)
    blocks = section_blocks(arm9, base)
    try:
        script = Script(rom.file('/mes_all.bin'))
    except Exception:                       # noqa: BLE001 -- best effort
        script = None
    print(f'# Edge-hugging examine hotspots (margin {margin} px)')
    print()
    print(f'{len(found)} hotspot tables, found by walking the ARM9 for')
    print(f'sub_02007498(src, {SPOTS:#010x}, n) -- not from a list of')
    print('addresses, so a ROM that copied them elsewhere would come up')
    print('empty rather than wrong.')
    print()

    total = near = 0
    for at in sorted(found):
        size, site = found[at]
        recs = records(arm9, base, at, size)
        if not recs:
            continue
        sec = section_of(blocks, site)
        b_sec, room = room_of(arm9, base, site)
        scene = scene_of(arm9, base, b_sec, room)
        wide = max(max(x for x, _y in q) for _m, _k, _c, q in recs) > VIEW_W
        w = WIDE_W if wide else VIEW_W
        rows = []
        for msg, kind, cond, q in recs:
            total += 1
            x0 = min(x for x, _y in q)
            x1 = max(x for x, _y in q)
            y0 = min(y for _x, y in q)
            y1 = max(y for _x, y in q)
            why = []
            if x0 <= margin:
                why.append(f'left {x0}')
            if w - x1 <= margin:
                why.append(f'right {w - x1}')
            if y0 <= margin:
                why.append(f'top {y0}')
            if VIEW_H - y1 <= margin:
                why.append(f'bottom {VIEW_H - y1}')
            corner = len([t for t in why
                          if t.split()[0] in ('left', 'right')]) and \
                len([t for t in why if t.split()[0] in ('top', 'bottom')])
            if why:
                near += 1
            if why or show_all:
                rows.append((msg, kind, cond, x0, y0, x1, y1, why, corner))
        if not rows:
            continue
        where = ('section ' + ', '.join(str(x) for x in sec)
                 if sec else 'no section')
        if room is not None:
            where += f', **room {room}**'
            if scene is not None:
                where += f' (scene {scene:#04x})'
            if b_sec is not None and sec and b_sec not in sec:
                where += f' (B routine says section {b_sec})'
        print(f'## {at:#010x} -- {len(recs)} hotspots, {where}, '
              f'{"a panning room" if wide else "one screen wide"}')
        print()
        for msg, kind, cond, x0, y0, x1, y1, why, corner in rows:
            # Sections that share a block share their script too, so the
            # first of them answers for all.
            said = first_line(script, sec[0], msg) if sec else None
            tag = said if said else 'message %#06x' % msg
            if kind == KIND_FLAG:
                tag += f'  (only while flag {cond:#04x})'
            mark = ' **CORNER**' if corner else ''
            print(f'  ({x0:3},{y0:3})-({x1:3},{y1:3})  {tag}')
            if why:
                print(f'        [{", ".join(why)}]{mark}')
        print()

    print(f'{near} of {total} hotspots come within {margin} px of an edge.')
    return 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
