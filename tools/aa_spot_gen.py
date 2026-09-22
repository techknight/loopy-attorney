#!/usr/bin/env python3
# Loopy Attorney
# Copyright (C) 2026 Derek Quenneville
# SPDX-License-Identifier: GPL-2.0-or-later
"""Bake the investigation's examine hotspots.

The per-section "enter a room" code copies a table of `0x14`-byte
records into `0x020CE888` and game state 4's hit test walks it
(`notes\\docs\\input.md`). This finds those tables the way
`tools/aa_spot_report.py` does -- by walking the ARM9 for the copy
itself, not from a list of addresses -- attributes each to the section
and room whose branch makes it, and emits the ones cases 1-4 reach.

    python3 tools/aa_spot_gen.py            # writes src/aa_gen/aa_spot_gen.h
    python3 tools/aa_spot_gen.py --check    # verify without writing

A table whose room cannot be read is **dropped with a count**, not
guessed at: the port would rather have no hotspots in a room than
somebody else's.
"""
import os
import struct
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
REPO = os.path.dirname(HERE)

import aa_census                             # noqa: E402
import aa_spot_report as report              # noqa: E402
from aa_rom import Rom, RomError             # noqa: E402

OUT = os.path.join(REPO, 'src', 'aa_gen', 'aa_spot_gen.h')


def collect(rom):
    """-> (pairs, dropped, dropped that were in cases 1-4).

    As of 2026-09-22 every one of the 23 dropped tables belongs to the
    fifth case's sections, so the third answer is empty -- and the
    caller refuses if it ever stops being.
    """
    arm9, base = rom.arm9(), rom.arm9_base
    blocks = report.section_blocks(arm9, base)
    first, last = aa_census.CASES_1_TO_4
    rooms, dropped, in_scope_dropped = {}, 0, []
    for at, (size, site) in sorted(report.tables(arm9, base).items()):
        recs = report.records(arm9, base, at, size)
        if not recs:
            continue
        # **`section_of` answers a tuple, not a section.** Sections run
        # in contiguous blocks and several share one (17 with 18, 22-24,
        # 28-30, `aa_spot_report.py`), so a table can serve all of them
        # and each needs its own way in.
        secs = report.section_of(blocks, site)
        _b_sec, room = report.room_of(arm9, base, site)
        if not secs or room is None:
            # **Which drop this is, matters.** A table whose sections
            # are all the fifth case's is nothing to us; one in cases
            # 1-4 would be a room the port silently has no hotspots in,
            # and main() refuses rather than shipping that.
            if any(first <= s <= last for s in secs):
                in_scope_dropped.append((at, site, secs))
            dropped += 1
            continue
        for sec in secs:
            if not (first <= sec <= last):
                continue                # the fifth case's, out of scope
            # **The first table for a room wins**, which is the rule
            # aa_room_gen.py found for the talk records and the same
            # code shape here: a section's branch makes one copy a room.
            rooms.setdefault((sec, room), recs)
    return sorted(rooms.items()), dropped, in_scope_dropped


def emit(pairs, dropped):
    recs = []
    index = []
    for (sec, room), rs in pairs:
        index.append((sec, room, len(recs), len(rs)))
        recs.extend(rs)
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
        '// The investigation\'s examine hotspots, by the section and room',
        '// whose "enter a room" branch copies them (notes\\docs\\input.md).',
        '// A record is the ROM\'s own 0x14 bytes: the message, the kind',
        '// (0x00 plain, 0xFD conditional), the flag a conditional tests,',
        '// and four points -- a quadrilateral, not a rectangle.',
        f'#define AA_SPOT_ROOMS {len(index)}u',
        f'#define AA_SPOT_RECORDS {len(recs)}u',
        f'// {dropped} table(s) whose room could not be read were dropped',
        '// rather than guessed at.',
        '',
        'typedef struct AaSpotRec {',
        '\tuint16_t message;',
        '\tuint8_t kind, flag;',
        '\tint16_t x[4], y[4];',
        '} AaSpotRec;',
        '',
        'typedef struct AaSpotRoom {',
        '\tuint8_t section, room;',
        '\tuint16_t first;',
        '\tuint8_t count;',
        '} AaSpotRoom;',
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
    lines.append(f'static const AaSpotRoom aa_spot_room[{len(index)}] = {{')
    for sec, room, at, n in index:
        lines.append(f'\t{{ {sec}u, {room}u, {at}u, {n}u }},')
    lines.append('};')
    lines.append('')
    lines.append('#endif')
    return '\n'.join(lines) + '\n'


def main(argv):
    try:
        rom = Rom.open()
    except RomError as e:
        print(f'aa_spot_gen: {e}', file=sys.stderr)
        return 1
    pairs, dropped, missed = collect(rom)
    text = emit(pairs, dropped)
    total = sum(len(r) for _k, r in pairs)
    print(f'{OUT}: {len(pairs)} rooms, {total} hotspots '
          f'({dropped} table(s) dropped for want of a room, all of them '
          'the fifth case\'s)')
    # **A room in cases 1-4 with no hotspots the port can find is a
    # silent hole**, so this refuses rather than emitting one.
    if missed:
        for at, site, secs in missed:
            print(f'aa_spot_gen: table {at:#010x} (site {site:#010x}, '
                  f'sections {secs}) is in cases 1-4 and has no room',
                  file=sys.stderr)
        return 1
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
