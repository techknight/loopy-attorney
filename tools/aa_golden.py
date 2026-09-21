#!/usr/bin/env python3
# Loopy Attorney
# Copyright (C) 2026 Derek Quenneville
# SPDX-License-Identifier: GPL-2.0-or-later
"""Golden hashes for what the tools extract from the user's ROM.

    python3 tools/aa_golden.py --check     # compare with test/golden/extract_sha1.txt
    python3 tools/aa_golden.py --write     # (re)write it, after a deliberate change

A change to a tool that alters what it extracts -- a decoder, a table
address, the set of assets a case references -- shows up here as a changed
hash.  The file holds hashes and counts only, never data: nothing from the
game is committed.

Hashed: the ARM9's static segment and its autoload blocks; the ARM7; each
class of the cases 1-4 asset set (tools/aa_census.py), every asset unpacked,
as the SHA-1 of each asset's length and bytes in order; and the script's
census of what each section references.
"""
import hashlib
import os
import struct
import sys

import aa_census
import aa_script
from aa_mes import Script
from aa_rom import Rom, RomError

HERE = os.path.dirname(os.path.abspath(__file__))
PATH = os.path.join(os.path.dirname(HERE), 'test', 'golden', 'extract_sha1.txt')


def sha1_blobs(blobs):
    h = hashlib.sha1()
    for b in blobs:
        h.update(struct.pack('<I', len(b)))
        h.update(b)
    return h.hexdigest()


def lines(rom):
    out = [f'arm9 static        1  {sha1_blobs([rom.arm9()])}',
           f'arm9 autoload      {len(rom.autoload())}  '
           f'{sha1_blobs([blob for _a, blob, _b in rom.autoload()])}',
           f'arm7               1  {sha1_blobs([rom.arm7()])}']
    for name, blobs, _ds in aa_census.classes(rom):
        out.append(f'{name:22s} {len(blobs):4d}  {sha1_blobs(blobs)}')
    # What the scripts of cases 1-4 reference, as the census sees it.
    script = Script(rom.file('/mes_all.bin'))
    first, last = aa_census.CASES_1_TO_4
    refs = aa_census.referenced(script, range(first, last + 1))
    for name, ids in zip(('picture ids', 'character slots', 'object ids',
                          'item numbers'), refs):
        packed = b''.join(struct.pack('<H', i & 0xFFFF) for i in sorted(ids))
        out.append(f'{name:22s} {len(ids):4d}  {hashlib.sha1(packed).hexdigest()}')
    out.append(f'{"opcode lengths":22s} {len(aa_script.WORDS):4d}  '
               + hashlib.sha1(bytes(aa_script.WORDS[i] for i in range(0x80))).hexdigest())
    return out


def main(argv):
    if argv not in (['--check'], ['--write']):
        print('usage: aa_golden.py --check | --write', file=sys.stderr)
        return 2
    try:
        now = lines(Rom.open())
    except RomError as e:
        print(f'aa_golden: {e}', file=sys.stderr)
        return 1
    head = ['# What tools/aa_golden.py extracts from the USA ROM: class, count,',
            '# SHA-1. Hashes only. Rewrite with --write after a deliberate change.']
    if argv == ['--write']:
        os.makedirs(os.path.dirname(PATH), exist_ok=True)
        with open(PATH, 'w', encoding='utf-8', newline='\n') as fh:
            fh.write('\n'.join(head + now) + '\n')
        print(f'{PATH}: {len(now)} lines')
        return 0
    try:
        with open(PATH, encoding='utf-8') as fh:
            want = [l.rstrip('\n') for l in fh if not l.startswith('#')]
    except FileNotFoundError:
        print(f'aa_golden: {PATH} is missing; --write makes it', file=sys.stderr)
        return 1
    bad = [(w, n) for w, n in zip(want, now) if w != n]
    if len(want) != len(now):
        bad.append((f'{len(want)} lines', f'{len(now)} lines'))
    for w, n in bad:
        print(f'golden: {w}\n   now: {n}')
    print(f'aa_golden: {len(now) - len(bad)} of {len(now)} match')
    return 1 if bad else 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
