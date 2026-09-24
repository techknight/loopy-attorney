#!/usr/bin/env python3
# Loopy Attorney
# Copyright (C) 2026 Derek Quenneville
# SPDX-License-Identifier: GPL-2.0-or-later
"""Bake the investigation's examine hotspots.

The per-section "enter a room" code copies a table of `0x14`-byte
records into `0x020CE888` and game state 4's hit test walks it
(`notes\\docs\\input.md`). This finds those tables the way
`tools/aa_spot_report.py` does -- by walking the ARM9 for the copy
itself, not from a list of addresses -- and emits every one that code
cases 1-4 reach makes.

    python3 tools/aa_spot_gen.py            # writes src/aa_gen/aa_spot_gen.h
    python3 tools/aa_spot_gen.py --check    # verify without writing

**Keyed by table, not by room.** The first version keyed them by
(section, room) with "the first table for a room wins", and that was a
guess that reading the B routines retired: a room installs one of
several tables **by story flag** -- section 1's first room has three,
of 5, 5 and 6 hotspots -- and section 3's per-frame routine swaps one
in mid-room once a flag is set. So a table is a table, `src/aa_section.c`
installs whichever the section's own tree names (tools/aa_section_gen.py),
and that generator refuses if any table here is one no room installs.
"""
import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
REPO = os.path.dirname(HERE)

import aa_census                             # noqa: E402
import aa_spot_report as report              # noqa: E402
from aa_rom import Rom, RomError             # noqa: E402

OUT = os.path.join(REPO, 'src', 'aa_gen', 'aa_spot_gen.h')


class Table:
    def __init__(self, at, size, site, recs, sections):
        self.at, self.size, self.site = at, size, site
        self.recs, self.sections = recs, sections


def tables(rom):
    """-> the hotspot tables code cases 1-4 reach copies, by address.

    A table is one whose copy site sits in a section block of cases 1-4
    (`aa_spot_report.section_blocks`); the fifth case's are left out
    with the rest of it.
    """
    report.bind(rom)
    arm9, base = rom.arm9(), rom.arm9_base
    blocks = report.section_blocks(arm9, base)
    first, last = aa_census.CASES_1_TO_4
    out = []
    for at, (size, site) in sorted(report.tables(arm9, base).items()):
        recs = report.records(arm9, base, at, size)
        if not recs:
            continue
        secs = report.section_of(blocks, site)
        if not secs or not any(first <= s <= last for s in secs):
            continue
        out.append(Table(at, size, site, recs, secs))
    return out


def emit(tabs):
    recs = []
    index = []
    for t in tabs:
        index.append((t.at, len(recs), len(t.recs)))
        recs.extend(t.recs)
    # Split, so this file does not itself carry the stamp the commit
    # guard refuses -- the same trick every generator here uses.
    stamp = 'DO NOT' + ' COMMIT:'
    lines = [
        f'// {stamp} generated from the user\'s ROM by '
        'tools/aa_spot_gen.py.',
        '',
        '#ifndef __AA_SPOT_GEN_H__',
        '#define __AA_SPOT_GEN_H__',
        '',
        '#include <stdint.h>',
        '',
        '// The investigation\'s examine hotspots: every table the code of',
        '// cases 1-4 installs, by table (notes\\docs\\input.md). Which one a',
        '// room gets, and when, is the section\'s own tree',
        '// (src/aa_gen/aa_section_gen.h). A record is the ROM\'s own 0x14',
        '// bytes: the message, the kind (0x00 plain, 0xFD conditional), the',
        '// flag a conditional tests, and four points -- a quadrilateral, not',
        '// a rectangle.',
        f'#define AA_SPOT_TABLES {len(index)}u',
        f'#define AA_SPOT_RECORDS {len(recs)}u',
        '',
        'typedef struct AaSpotRec {',
        '\tuint16_t message;',
        '\tuint8_t kind, flag;',
        '\tint16_t x[4], y[4];',
        '} AaSpotRec;',
        '',
        'typedef struct AaSpotTable {',
        '\tuint16_t first;',
        '\tuint8_t count;',
        '} AaSpotTable;',
        '',
        f'static const AaSpotRec aa_spot_rec[{len(recs)}] = {{',
    ]
    for msg, kind, flag, q in recs:
        xs = ', '.join(str(p[0]) for p in q)
        ys = ', '.join(str(p[1]) for p in q)
        lines.append(f'\t{{ {msg}u, {kind}u, {flag}u, '
                     f'{{ {xs} }}, {{ {ys} }} }},')
    lines.append('};')
    lines.append('')
    lines.append(f'static const AaSpotTable aa_spot_table[{len(index)}] = {{')
    for at, first, n in index:
        lines.append(f'\t{{ {first}u, {n}u }},\t// {at:#010x}')
    lines.append('};')
    lines.append('')
    lines.append('#endif')
    return '\n'.join(lines) + '\n'


def main(argv):
    try:
        rom = Rom.open()
        report.bind(rom)
    except RomError as e:
        print(f'aa_spot_gen: {e}', file=sys.stderr)
        return 1
    tabs = tables(rom)
    text = emit(tabs)
    total = sum(len(t.recs) for t in tabs)
    print(f'{OUT}: {len(tabs)} tables, {total} hotspots')
    if '--check' in argv:
        try:
            with open(OUT, encoding='utf-8') as fh:
                same = fh.read() == text
        except FileNotFoundError:
            same = False
        if not same:
            print('aa_spot_gen: the generated header is out of date',
                  file=sys.stderr)
            return 1
        return 0
    os.makedirs(os.path.dirname(OUT), exist_ok=True)
    with open(OUT, 'w', encoding='utf-8', newline='\n') as fh:
        fh.write(text)
    return 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
