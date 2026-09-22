#!/usr/bin/env python3
# Loopy Attorney
# Copyright (C) 2026 Derek Quenneville
# SPDX-License-Identifier: GPL-2.0-or-later
"""Write src/aa_gen/aa_record_gen.h: what the court record starts each part with.

    python3 tools/aa_record_gen.py

`state3_sub0` calls `sub_02031AE8(globals, 0x020CDF88)` to reset the court
record at a scene's start, and that routine does not only clear it: it
**seeds** it from a list of the current part's own.  The list is reached
through the per-part pointer table at `RECORD_START_TABLE`, which is the
second of the three per-section data pointers `notes\\docs\\frame.md`
names (`0x020B42A8`, `0x020B4334`, `0x020B43C0`) -- so this is what data
pointer B is for, and the reading is what settles it.

Read from the routine, in its order:

    every profile slot (+0x38, 0x20 of them) = 0xFF;  profile_count = 0
    every evidence slot (+0x18, 0x20 of them) = 0xFF; evidence_count = 0
    p = table[part]
    while *p != 0xFE:  profile[profile_count++] = *p++     the profiles
    p++                                                    past the 0xFE
    while *p != 0xFF:  evidence[evidence_count++] = *p++    the evidence

So the **profiles come first**, terminated by `0xFE`, and the evidence
second, terminated by `0xFF`.  An empty list is just the terminator, and a
part that starts with nothing is `FE FF`.

The output is the game's data: it is written under src/aa_gen/, which is
never committed, and carries the stamp the commit guard refuses.
"""
import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.dirname(HERE)
sys.path.insert(0, HERE)

from aa_facts import facts                  # noqa: E402
from aa_rom import Rom, RomError            # noqa: E402

OUT = os.path.join(REPO, 'src', 'aa_gen', 'aa_record_gen.h')

# **Cases 1-4 only.**  The table has 32 entries and they all read, but
# parts 0x11 upward are the fifth case's and their lists are the fifth
# case's evidence -- game data this port does not ship (workspace
# CLAUDE.md).  Sections 0-16 are cases 1-4, so the parts are 0x00..0x10.
# A part past the end gets an empty record and the port says so, rather
# than reading whatever follows the array.
PARTS = 17
PROFILE_END = 0xFE
EVIDENCE_END = 0xFF
SLOTS = 32                              # AA_RECORD_SLOTS


class Reader:
    """The ARM9's static segment, addressed as the DS addresses it."""

    def __init__(self, rom):
        self.data = rom.arm9()
        self.base = rom.arm9_base

    def ok(self, at, n=1):
        off = at - self.base
        return 0 <= off and off + n <= len(self.data)

    def u8(self, at):
        return self.data[at - self.base]

    def u32(self, at):
        off = at - self.base
        return int.from_bytes(self.data[off:off + 4], 'little')


def one_list(rd, at, terminator, what, part):
    """The bytes up to `terminator`, and where the terminator was."""
    out = []
    while True:
        if not rd.ok(at):
            raise RomError(f'part {part}: the {what} list runs off the ARM9')
        b = rd.u8(at)
        at += 1
        if b == terminator:
            return out, at
        out.append(b)
        if len(out) > SLOTS:
            raise RomError(f'part {part}: more than {SLOTS} {what} '
                           f'({len(out)}), which the record cannot hold')


def starting_record(rom):
    """-> [(profiles, evidence)] per part, exactly as sub_02031AE8 fills it."""
    rd = Reader(rom)
    table = facts(rom)['RECORD_START_TABLE']
    out = []
    for part in range(PARTS):
        ptr = rd.u32(table + part * 4)
        if not rd.ok(ptr):
            # Past the parts the table really has: recorded as empty rather
            # than read out of whatever follows it.
            out.append((None, None))
            continue
        profiles, at = one_list(rd, ptr, PROFILE_END, 'profile', part)
        evidence, _ = one_list(rd, at, EVIDENCE_END, 'evidence', part)
        out.append((profiles, evidence))
    return out


def main(argv):
    if argv:
        print(__doc__.strip().split('\n\n')[1], file=sys.stderr)
        return 2
    try:
        rom = Rom.open()
        parts = starting_record(rom)
    except RomError as e:
        print(f'aa_record_gen: {e}', file=sys.stderr)
        return 1

    stamp = 'DO NOT' + ' COMMIT:'
    lines = [
        f'// {stamp} generated from the user\'s ROM by tools/aa_record_gen.py.',
        '',
        '#ifndef __AA_RECORD_GEN_H__',
        '#define __AA_RECORD_GEN_H__',
        '',
        '#include <stdint.h>',
        '',
        f'#define AA_RECORD_PARTS {PARTS}',
        '',
        '// What the court record holds when a part begins (sub_02031AE8,',
        '// through the per-part table the reading calls data pointer B).',
        '// A part with no list of its own has both counts 0.',
        'typedef struct AaRecordStart {',
        '\tuint8_t profiles;',
        '\tuint8_t evidence;',
        f'\tuint8_t profile[{SLOTS}];',
        f'\tuint8_t item[{SLOTS}];',
        '} AaRecordStart;',
        '',
        f'static const AaRecordStart aa_record_start[{PARTS}] = {{',
    ]
    for part, (profiles, evidence) in enumerate(parts):
        if profiles is None:
            lines.append('\t{ 0u, 0u, { 0 }, { 0 } },'
                         f'      // part 0x{part:02X}: no list')
            continue

        def arr(vals):
            if not vals:
                return '{ 0 }'
            return '{ ' + ', '.join(f'{v}u' for v in vals) + ' }'

        lines.append(f'\t{{ {len(profiles)}u, {len(evidence)}u, '
                     f'{arr(profiles)}, {arr(evidence)} }},'
                     f'  // part 0x{part:02X}')
    lines += ['};', '', '#endif', '']

    os.makedirs(os.path.dirname(OUT), exist_ok=True)
    with open(OUT, 'w', encoding='utf-8', newline='\n') as fh:
        fh.write('\n'.join(lines))

    named = [(i, p, e) for i, (p, e) in enumerate(parts) if p is not None]
    print(f'aa_record_gen: {len(named)} parts, '
          f'{sum(len(p) for _, p, _ in named)} profiles and '
          f'{sum(len(e) for _, _, e in named)} items between them '
          f'-> {os.path.relpath(OUT, REPO)}')
    for i, p, e in named:
        if p or e:
            print(f'  part 0x{i:02X}: profiles {p}  evidence {e}')
    return 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
