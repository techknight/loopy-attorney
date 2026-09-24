#!/usr/bin/env python3
# Loopy Attorney
# Copyright (C) 2026 Derek Quenneville
# SPDX-License-Identifier: GPL-2.0-or-later
"""Write src/aa_gen/aa_room_gen.h: the investigation's map.

    python3 tools/aa_room_gen.py

Game state 4's `[0]` hands each section to a routine from the table at
0x020B421C, and every investigation section's routine begins with

    sub_02007498(<the section's rooms>, 0x020CEC10, n);

where 0x020CEC10 is `globals + 0x108` -- the address `[5]` indexes as
`globals + 0x108 + room * 8` to find the room it is about to load.
**That destination is what identifies the table**, so this generator
walks the routines and reads the argument rather than carrying a list of
addresses: a ROM whose sections copied somewhere else would fail here
instead of producing a plausible wrong map.

`sub_02007498` is `(src, dst, n)`, not `memcpy(dst, src, n)`: it loads
through r0 (`ldm r0!`) and stores through r1 (`stm r1!`).

The same routine then sets `globals[0x68]`, the room the section starts
in, which the generator takes as well.  The copy right after the room
table is the **Talk** screen's (0x020CE608, 0x14-byte records), not part
of the map -- but it is checked here, because this is the routine that
already has it in hand: **its 0xFF terminator must fall within
AA_TALK_RECORDS**, which is what makes src/aa_talk.c's search safe.

The first version of this check asked for the terminator to be the
table's *last* record, which is true of all eight tables cases 1-4
use -- and section 17's, at record 20 of 32, said no.  Case 5's
sections allocate more room than they fill.  The check that matters is
the one the port leans on, not the tidier one.

A record is eight bytes -- a scene, three unused, and **four exits, each
a room index**, 0xFF for none.  An all-zero record is an unused slot
padding the table to a fixed length; taken at face value it reads as
"scene 0, four exits to room 0", so the generator drops it and says how
many it dropped.

Three things are asserted rather than assumed, and each would fail the
build if the reading were wrong:

  * bytes 1-3 are 0xFF in every real record;
  * every exit names a room that exists in the same section;
  * **room 21 is never a real room**, which is what makes the Move
    screen's fold `(d < 0x15) ? d : d - 1` meet the data -- 27
    locations, not 28.

The scene's pan kind comes from the low two bits of the scene table at
0x020A7A88 (docs\\render.md): 1 is a 512-px room, 2 a 384-px one, 0 a
room that fits the screen.

The output is derived from the user's ROM: it goes under src/aa_gen/,
which is never committed, and carries the stamp the commit guard
refuses.
"""
import os
import struct
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.dirname(HERE)
sys.path.insert(0, HERE)

from aa_facts import facts                  # noqa: E402
from aa_rom import Rom, RomError            # noqa: E402

OUT = os.path.join(REPO, 'src', 'aa_gen', 'aa_room_gen.h')

# Set for the image by bind() from tools/aa_facts.py:
A_TABLE = None              # ROOM_A_TABLE: state 4's [0] calls table_A[section]
A_COUNT = 35                # the three per-section tables are 35 long
A_STUB = None               # FN_STUB: the shared `bx lr` every other section uses
COPY = None                 # FN_COPY: sub_02007498(src, dst, n)
ROOMS = None                # RAM_ROOMS: globals + 0x108
TALK = None                 # RAM_TALK: scene + 0x5A8, the Talk screen's table
TALK_STRIDE = 0x14
TALK_END = 0xFF             # a record's byte 0
TALK_MAX = 24               # src/aa_vm.h's AA_TALK_RECORDS
# The sections cases 1-4 reach. Case 5's allocate more Talk records than
# they fill, and are out of scope (DIFFERENCES.md, Content).
SCOPE = frozenset((1, 3, 5, 7, 9, 11, 13, 15))
# **The flags word of the picture table**, not a table of its own:
# aa_facts.py's PICTURE_TABLE is 0x020A7A80 with 16-byte records of
# (offset, size, flags, variant), so 0x020A7A88 + scene * 16 is record
# `scene`'s flags -- which is exactly what sub_0201C82C returns and what
# the pan's low two bits live in. (Written first as "the scene table at
# 0x020A7A88" with its own layout; see docs\render.md for the
# correction. The number here was right; the story about it was not.)
SCENES = None               # PICTURE_TABLE + 8, by bind()
STRIDE = 8
NONE = 0xFF
FOLD_HOLE = 0x15            # the Move screen's `(d < 0x15) ? d : d - 1`
SCAN = 0x180                # far enough into a routine to find the copy


def word(arm9, base, at):
    return struct.unpack_from('<I', arm9, at - base)[0]


def find_room_copy(arm9, base, at):
    """-> (table, size, start room) from a section's A routine.

    It copies its room table into globals + 0x108 and then sets
    globals[0x68], the room it starts in: `strb rX, [rN, #0x68]`.

    A three-register tracker is enough: the arguments are set by `mov
    rD, #imm` and `ldr rD, [pc, #off]` in the handful of instructions
    before the `bl`, which is what the compiler emits here.  Anything
    it cannot follow leaves the register unknown and the call is
    ignored, so a miss is a failure to find, never a wrong answer.
    """
    from capstone import Cs, CS_ARCH_ARM, CS_MODE_ARM
    md = Cs(CS_ARCH_ARM, CS_MODE_ARM)
    regs, found, talk = {}, None, None
    for ins in md.disasm(arm9[at - base:at - base + SCAN], at):
        op = ins.op_str
        if ins.mnemonic == 'strb' and op.endswith(', #0x68]'):
            src = op.split(',')[0]
            if found is not None and src in regs:
                return found[0], found[1], regs[src], talk
        elif ins.mnemonic == 'ldr' and 'pc, #' in op:
            dst = op.split(',')[0]
            try:
                off = int(op.split('pc, #')[1].split(']')[0], 0)
            except ValueError:
                continue
            regs[dst] = word(arm9, base, ins.address + 8 + off)
        elif ins.mnemonic == 'mov' and op.count(', #') == 1:
            dst, val = op.split(', ')
            try:
                regs[dst] = int(val[1:], 0)
            except ValueError:
                regs.pop(dst, None)
        elif ins.mnemonic == 'bl':
            if int(op[1:], 0) == COPY and regs.get('r1') == ROOMS:
                found = (regs.get('r0'), regs.get('r2'))
            elif int(op[1:], 0) == COPY and regs.get('r1') == TALK:
                talk = (regs.get('r0'), regs.get('r2'))
        elif ins.mnemonic in ('bx', 'pop', 'ldm'):
            break
    return None, None, None, None


def read_table(arm9, base, at, size):
    rooms, dropped = [], 0
    for i in range(size // STRIDE):
        rec = arm9[at - base + STRIDE * i:at - base + STRIDE * i + STRIDE]
        if rec == b'\0' * STRIDE:
            rooms.append(None)
            dropped += 1
            continue
        rooms.append((rec[0], tuple(rec[4:8]), tuple(rec[1:4])))
    return rooms, dropped


class Refuse(Exception):
    pass


def bind(rom):
    """The addresses above, for the image `rom` is (tools/aa_facts.py)."""
    global A_TABLE, A_STUB, COPY, ROOMS, TALK, SCENES
    f = facts(rom)
    A_TABLE, A_STUB, COPY = f['ROOM_A_TABLE'], f['FN_STUB'], f['FN_COPY']
    ROOMS, TALK, SCENES = f['RAM_ROOMS'], f['RAM_TALK'], f['PICTURE_TABLE'] + 8


def walk_sections(rom):
    """-> (tables, order, sections): every section's room table and
    Talk table, checked. `sections[sec]` is (room table address, start
    room, (talk table address, size)); `tables[at]` is `read_table`'s
    answer. Refuses on anything the checks below catch."""
    bind(rom)
    arm9, base = rom.arm9(), rom.arm9_base
    tables, order, sections = {}, [], {}
    for sec in range(A_COUNT):
        entry = word(arm9, base, A_TABLE + 4 * sec)
        if entry == A_STUB:
            continue
        at, size, start, talk = find_room_copy(arm9, base, entry)
        if talk is not None and None not in talk:
            n = talk[1] // TALK_STRIDE
            ends = [i for i in range(n)
                    if arm9[talk[0] - base + TALK_STRIDE * i] == TALK_END]
            if not ends:
                raise Refuse(f'section {sec}\'s Talk table at '
                      f'{talk[0]:#010x} has no 0xFF terminator in its '
                      f'{n} records')
            if sec in SCOPE and ends[0] >= TALK_MAX:
                raise Refuse(f'section {sec}\'s Talk table has its '
                      f'terminator at record {ends[0]}, past '
                      f'AA_TALK_RECORDS ({TALK_MAX}): src/aa_talk.c would '
                      f'walk off its array')
        if at is None or size is None or start is None:
            raise Refuse(f'section {sec} ({entry:#010x}) has an A '
                  f'routine but no copy into {ROOMS:#010x} followed by a '
                  f'start room')
        if at not in tables:
            tables[at] = read_table(arm9, base, at, size)
            order.append(at)
        elif len(tables[at][0]) * STRIDE != size:
            raise Refuse(f'section {sec} copies {size:#x} bytes from '
                  f'{at:#010x}, another copies '
                  f'{len(tables[at][0]) * STRIDE:#x}')
        if talk is None or None in talk:
            raise Refuse(f'section {sec} has no Talk table copy')
        sections[sec] = (at, start, talk)

    # The three checks.
    dropped_total = 0
    for at in order:
        rooms, dropped = tables[at]
        dropped_total += dropped
        for i, room in enumerate(rooms):
            if room is None:
                continue
            scene, exits, pad = room
            if pad != (NONE, NONE, NONE):
                raise Refuse(f'{at:#010x} room {i} has {pad} where '
                      f'every other record has 0xFF thrice')
            empty = False
            for e in exits:
                if e == NONE:
                    empty = True
                    continue
                if empty:
                    # src/aa_move.c counts the real exits rather than
                    # taking the last index plus one, so it does not
                    # need this -- but the Move screen draws them in
                    # slot order, and a gap would draw a hole.
                    raise Refuse(f'{at:#010x} room {i} has exits '
                          f'{exits}: an empty slot before a real one')
                if e >= len(rooms) or rooms[e] is None:
                    raise Refuse(f'{at:#010x} room {i} exits to room '
                          f'{e}, which is not a room of that section')
        if len(rooms) > FOLD_HOLE and rooms[FOLD_HOLE] is not None:
            raise Refuse(f'{at:#010x} room {FOLD_HOLE} is a real room, '
                  f"so the Move screen's fold would collide")
    for sec, (at, start, _talk) in sections.items():
        rooms = tables[at][0]
        if start >= len(rooms) or rooms[start] is None:
            raise Refuse(f'section {sec} starts in room {start}, which '
                  f'is not a room of its table {at:#010x}')

    return tables, order, sections


def rooms_per_section(rom):
    """-> {section: how many room records its table holds}."""
    tables, _order, secs = walk_sections(rom)
    return {sec: len(tables[at][0]) for sec, (at, _s, _t) in secs.items()}


def main(argv):
    if argv:
        print(__doc__.strip().split('\n\n')[1], file=sys.stderr)
        return 2
    try:
        rom = Rom.open()
        arm9, base = rom.arm9(), rom.arm9_base
        tables, order, secs = walk_sections(rom)
    except RomError as e:
        print(f'aa_room_gen: {e}', file=sys.stderr)
        return 1
    except Refuse as e:
        print(f'aa_room_gen: {e}', file=sys.stderr)
        return 1
    sections = secs

    def pan(scene):
        return word(arm9, base, SCENES + 16 * scene) & 3

    locations = max(len(r) for r, _ in tables.values())
    stamp = 'DO NOT' + ' COMMIT:'
    lines = [
        f"// {stamp} generated from the user's ROM by tools/aa_room_gen.py.",
        '',
        '#ifndef __AA_ROOM_GEN_H__',
        '#define __AA_ROOM_GEN_H__',
        '',
        '#include <stdint.h>',
        '',
        '// The investigation\'s map. A room names the scene it draws and up',
        '// to four rooms it can move to; AA_ROOM_NONE is an empty slot, and',
        '// so is a room whose scene is AA_ROOM_NONE.',
        '//',
        '// pan: 0 the room fits the screen, 1 it is 512 px wide, 2 it is',
        '// 384 px wide, and the original slides the view 6 px a frame',
        '// between two rest positions (docs\\frame.md, state 4\'s [1]/[3]).',
        f'#define AA_ROOM_NONE {NONE}u',
        f'#define AA_ROOM_MAX {locations}u',
        f'#define AA_ROOM_LOCATIONS {locations - 1}u   '
        f'// room {FOLD_HOLE} is never real',
        f'#define AA_ROOM_FOLD_HOLE {FOLD_HOLE}u',
        f'#define AA_ROOM_SECTIONS {A_COUNT}u',
        '',
        '// The Move screen folds a room index into a location id, closing',
        '// the gap the unused room leaves: sub at 0x0205798C.',
        '#define AaRoom_Location(room) \\',
        '\t((uint8_t) ((room) < AA_ROOM_FOLD_HOLE ? (room) : (room) - 1u))',
        '',
        'typedef struct AaRoom {',
        '\tuint8_t scene;',
        '\tuint8_t pan;',
        '\tuint8_t exit[4];',
        '} AaRoom;',
        '',
    ]

    first, flat = {}, []
    for at in order:
        rooms, _ = tables[at]
        first[at] = len(flat)
        flat.extend(rooms)
    lines.append(f'static const AaRoom aa_rooms[{len(flat)}] = {{')
    for room in flat:
        if room is None:
            lines.append('\t{ AA_ROOM_NONE, 0u, { AA_ROOM_NONE, AA_ROOM_NONE, '
                         'AA_ROOM_NONE, AA_ROOM_NONE } },')
        else:
            scene, exits, _ = room
            e = ', '.join('AA_ROOM_NONE' if x == NONE else f'{x}u'
                          for x in exits)
            lines.append(f'\t{{ {scene}u, {pan(scene)}u, {{ {e} }} }},')
    lines += ['};', '']

    lines += [
        '// Which rooms a section uses. count 0 means the section has no',
        '// investigation at all.',
        'typedef struct AaRoomSection {',
        '\tuint16_t first;',
        '\tuint8_t count;',
        '\tuint8_t start;                 // the room the section begins in',
        '} AaRoomSection;',
        '',
        f'static const AaRoomSection aa_room_sections[AA_ROOM_SECTIONS] = {{',
    ]
    for sec in range(A_COUNT):
        if sec not in sections:
            lines.append('\t{ 0u, 0u, 0u },')
        else:
            at, start, _talk = sections[sec]
            lines.append(f'\t{{ {first[at]}u, {len(tables[at][0])}u, '
                         f'{start}u }},\t// section {sec}')
    lines += ['};', '']

    # The Talk tables, the second copy every A routine makes: 0x14-byte
    # records into scene + 0x5A8, read by src/aa_talk.c. Only the
    # in-scope sections' -- the fifth case's are bigger than the port's
    # array and out of scope besides.
    talk_first, talk_flat = {}, []
    for sec in sorted(sections):
        if sec not in SCOPE:
            continue
        t_at, t_size = sections[sec][2]
        talk_first[sec] = len(talk_flat)
        for i in range(t_size // TALK_STRIDE):
            rec = arm9[t_at - base + TALK_STRIDE * i:
                       t_at - base + TALK_STRIDE * (i + 1)]
            talk_flat.append(rec)
    lines += [
        "// The Talk screen's records, per section (src/aa_talk.h names",
        '// the fields). first/count index aa_talk_recs.',
        f'#define AA_TALK_RECS {len(talk_flat)}u',
        'typedef struct AaTalkSection {',
        '\tuint16_t first;',
        '\tuint8_t count;',
        '} AaTalkSection;',
        '',
        f'static const uint8_t aa_talk_recs[{len(talk_flat)}][{TALK_STRIDE}] = {{',
    ]
    for rec in talk_flat:
        lines.append('\t{ ' + ', '.join(f'{b:#04x}' for b in rec) + ' },')
    lines += ['};', '',
              f'static const AaTalkSection aa_talk_sections[AA_ROOM_SECTIONS] = {{']
    for sec in range(A_COUNT):
        if sec in talk_first:
            n = sections[sec][2][1] // TALK_STRIDE
            lines.append(f'\t{{ {talk_first[sec]}u, {n}u }},\t// section {sec}')
        else:
            lines.append('\t{ 0u, 0u },')
    lines += ['};', '', '#endif', '']

    os.makedirs(os.path.dirname(OUT), exist_ok=True)
    with open(OUT, 'w', encoding='utf-8', newline='\n') as fh:
        fh.write('\n'.join(lines))
    dropped_total = sum(d for _r, d in tables.values())
    real = sum(1 for r in flat if r is not None)
    pans = sum(1 for r in flat if r is not None and pan(r[0]))
    print(f'{OUT}: {len(order)} tables, {len(sections)} sections, '
          f'{real} rooms ({dropped_total} empty slots), {pans} of them pan; '
          f"the in-scope sections' Talk tables terminate in range")
    return 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
