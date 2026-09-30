#!/usr/bin/env python3
# Loopy Attorney
# Copyright (C) 2026 Derek Quenneville
# SPDX-License-Identifier: GPL-2.0-or-later
"""Write src/aa_gen/aa_present_gen.h: what presenting an item leads to.

    python3 tools/aa_present_gen.py [--check]

`sub_020304CC(globals, item)` is what the court record's Present path
calls (touch state 0B's mode 9 and 0C's mode 5, b3 = 2) to find the
message an item leads to, and it is a table walk:

    p = table[globals[0x69]]                    // PRESENT_TABLE, per section
    miss = p->miss                              // the first row's, whatever it is
    if (p->end != 0xFF)
        for (; p->end != 0xFF; ++p)
            if (p->character == character && p->room == globals[0x68]) {
                miss = p->miss;
                if (p->item == item) return p->hit;
            }
    return miss;

Eight-byte rows: the room (globals + 0x68), the item, the character on
screen (0x020D2C54 + 0x66, the Talk screen's key), a byte that is 0xFF
on the terminator, then the two messages -- the one the item earns and
the one a wrong item gets -- each a 16-bit message number.  So the
"wrong item" answer is the last matching (room, character) row's, which
is how each pairing gets its own put-down; five rows have item 0xFF,
which nothing presented can equal, and are there only for that answer.

Several sections share one table (the pointer repeats), so the rows are
emitted once and the sections index a range.  Cases 1-4 are sections
0..16; the fifth case's rows are not read (the port is cases 1-4).

**The trial's table** is the other one (TRIAL_PRESENT_TABLE, walked by
`sub_0203054C(message, item)` from the trial's present, sub_02031514):
eight-byte rows of the statement (a 16-bit message), the item, the
message the pair earns, a flag of group 0 the row needs set (0xFF:
none) and a byte that keeps the window up when 0 (the context's +0x5F);
a statement of 0xFFFF ends a table.  No row: the present was wrong.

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

OUT = os.path.join(REPO, 'src', 'aa_gen', 'aa_present_gen.h')

SECTIONS = 17                           # cases 1-4
ROW = 8
END = 0xFF
MAX_ROWS = 200                          # a runaway walk is a wrong address


class Reader:
    def __init__(self, rom):
        self.data = rom.arm9()
        self.base = rom.arm9_base

    def ok(self, at, n=1):
        off = at - self.base
        return 0 <= off and off + n <= len(self.data)

    def bytes(self, at, n):
        off = at - self.base
        return self.data[off:off + n]

    def u32(self, at):
        return int.from_bytes(self.bytes(at, 4), 'little')


def one_table(rd, at, section):
    """-> [(room, item, character, hit, miss)] up to the terminator."""
    rows = []
    while True:
        if not rd.ok(at, ROW):
            raise RomError(f'section {section}: the present table runs off '
                           f'the ARM9 at {at:#010x}')
        b = rd.bytes(at, ROW)
        if b[3] == END:
            return rows
        if b[3] != 0:
            raise RomError(f'section {section}: row {len(rows)} has byte 3 '
                           f'= {b[3]:#04x}, neither 0 nor the terminator')
        rows.append((b[0], b[1], b[2],
                     int.from_bytes(b[4:6], 'little'),
                     int.from_bytes(b[6:8], 'little')))
        at += ROW
        if len(rows) > MAX_ROWS:
            raise RomError(f'section {section}: more than {MAX_ROWS} rows')


def one_trial_table(rd, at, section):
    """-> [(statement, item, hit, flag, window)] up to the terminator."""
    rows = []
    while True:
        if not rd.ok(at, ROW):
            raise RomError(f'section {section}: the trial present table runs '
                           f'off the ARM9 at {at:#010x}')
        b = rd.bytes(at, ROW)
        statement = int.from_bytes(b[0:2], 'little')
        if statement == 0xFFFF:
            return rows
        rows.append((statement, int.from_bytes(b[2:4], 'little'),
                     int.from_bytes(b[4:6], 'little'), b[6], b[7]))
        at += ROW
        if len(rows) > MAX_ROWS:
            raise RomError(f'section {section}: more than {MAX_ROWS} trial rows')


def walk_tables(rom, key, one):
    """-> (rows, [(first, count)] per section), the shared tables once."""
    rd = Reader(rom)
    table = facts(rom)[key]
    rows = []
    ranges = []
    seen = {}
    for section in range(SECTIONS):
        ptr = rd.u32(table + section * 4)
        if ptr not in seen:
            got = one(rd, ptr, section)
            seen[ptr] = (len(rows), len(got))
            rows += got
        ranges.append(seen[ptr])
    return rows, ranges


def present_tables(rom):
    return walk_tables(rom, 'PRESENT_TABLE', one_table)


def trial_tables(rom):
    return walk_tables(rom, 'TRIAL_PRESENT_TABLE', one_trial_table)


def check_trial(rows, ranges):
    if len(ranges) != SECTIONS:
        raise RomError('not one trial range a section')
    for first, count in ranges:
        if first + count > len(rows):
            raise RomError('a section indexes past the trial rows')
    for statement, item, hit, flag, window in rows:
        # Section 10's row (0xD6, 0xFFFF, 0xFFFF) names no item and no
        # message: the exact compare never matches it, so it is dead.
        if item == 0xFFFF and hit == 0xFFFF:
            continue
        if statement < 0x80 or hit < 0x80:
            raise RomError(f'trial row {statement:#x} -> {hit:#x}: not messages')
        if item >= 0x80:
            raise RomError(f'trial item {item:#x} is not an item number')


def check(rows, ranges):
    """What the generator assumes, tested rather than trusted."""
    if len(ranges) != SECTIONS:
        raise RomError('not one range a section')
    for first, count in ranges:
        if first + count > len(rows):
            raise RomError('a section indexes past the rows')
    for room, item, character, hit, miss in rows:
        if hit == 0 or miss == 0:
            raise RomError('a row names message 0')
        # Five rows carry item 0xFF: no item number, so the exact compare
        # never matches them, and they exist to give a (room, character)
        # pairing its put-down when nothing else in the table names it.
        if item >= 0x80 and item != 0xFF:
            raise RomError(f'item {item:#x} is not an item number')


def main(argv):
    if argv and argv != ['--check']:
        print(__doc__.strip().split('\n\n')[1], file=sys.stderr)
        return 2
    try:
        rom = Rom.open()
        rows, ranges = present_tables(rom)
        check(rows, ranges)
        trows, tranges = trial_tables(rom)
        check_trial(trows, tranges)
    except RomError as e:
        print(f'aa_present_gen: {e}', file=sys.stderr)
        return 1
    if argv == ['--check']:
        print(f'aa_present_gen: {len(rows)} rows over {SECTIONS} sections, '
              f'{len(set(ranges))} distinct tables; the trial\'s {len(trows)} '
              f'rows, {len(set(tranges))} tables')
        return 0

    stamp = 'DO NOT' + ' COMMIT:'
    lines = [
        f'// {stamp} generated from the user\'s ROM by tools/aa_present_gen.py.',
        '',
        '#ifndef __AA_PRESENT_GEN_H__',
        '#define __AA_PRESENT_GEN_H__',
        '',
        '#include <stdint.h>',
        '',
        f'#define AA_PRESENT_SECTIONS {SECTIONS}',
        f'#define AA_PRESENT_ROWS {len(rows)}',
        '',
        '// One row of the per-section table sub_020304CC walks: the room,',
        '// the item, the character on screen, and the message the item',
        '// earns there or the one a wrong item gets.',
        'typedef struct AaPresentRow {',
        '\tuint8_t room, item, character;',
        '\tuint16_t hit, miss;',
        '} AaPresentRow;',
        '',
        f'static const AaPresentRow aa_present_rows[{max(len(rows), 1)}] = {{',
    ]
    for room, item, character, hit, miss in rows:
        lines.append(f'\t{{ {room}u, {item}u, {character}u, {hit}u, {miss}u }},')
    if not rows:
        lines.append('\t{ 0u, 0u, 0u, 0u, 0u },')
    lines += [
        '};',
        '',
        '// Each section\'s rows: where they start and how many. Sections',
        '// that share a table in the ROM share a range here.',
        'typedef struct AaPresentRange {',
        '\tuint16_t first, count;',
        '} AaPresentRange;',
        '',
        f'static const AaPresentRange aa_present_range[{SECTIONS}] = {{',
    ]
    for section, (first, count) in enumerate(ranges):
        lines.append(f'\t{{ {first}u, {count}u }},  // section {section}')
    lines += [
        '};',
        '',
        f'#define AA_TRIAL_PRESENT_ROWS {len(trows)}',
        '',
        '// One row of the trial table sub_0203054C walks: the statement',
        '// (a message), the item presented against it, the message the',
        '// pair earns, a flag of group 0 the row needs set (0xFF: none)',
        '// and a byte that keeps the window up when 0.',
        'typedef struct AaTrialPresentRow {',
        '\tuint16_t statement, item, hit;',
        '\tuint8_t flag, window;',
        '} AaTrialPresentRow;',
        '',
        f'static const AaTrialPresentRow aa_trial_present_rows[{max(len(trows), 1)}] = {{',
    ]
    for statement, item, hit, flag, window in trows:
        lines.append(f'\t{{ {statement}u, {item}u, {hit}u, {flag}u, {window}u }},')
    if not trows:
        lines.append('\t{ 0u, 0u, 0u, 0u, 0u },')
    lines += [
        '};',
        '',
        f'static const AaPresentRange aa_trial_present_range[{SECTIONS}] = {{',
    ]
    for section, (first, count) in enumerate(tranges):
        lines.append(f'\t{{ {first}u, {count}u }},  // section {section}')
    lines += ['};', '', '#endif', '']

    os.makedirs(os.path.dirname(OUT), exist_ok=True)
    with open(OUT, 'w', encoding='utf-8', newline='\n') as fh:
        fh.write('\n'.join(lines))
    print(f'aa_present_gen: {len(rows)} rows, {len(set(ranges))} tables '
          f'over {SECTIONS} sections; the trial\'s {len(trows)} rows, '
          f'{len(set(tranges))} tables -> {os.path.relpath(OUT, REPO)}')
    return 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
