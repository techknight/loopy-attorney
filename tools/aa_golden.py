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
import aa_facts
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
    # The programs differ between the images this port accepts -- the JP
    # ARM9 is 672 bytes longer -- so their hashes carry the image's game
    # code. Everything below them is the data, which is identical in both,
    # and is named without one: a change there is a change in both.
    out = [f'arm9 static {rom.code}   1  {sha1_blobs([rom.arm9()])}',
           f'arm9 autoload {rom.code} {len(rom.autoload())}  '
           f'{sha1_blobs([blob for _a, blob, _b in rom.autoload()])}',
           f'arm7 {rom.code}          1  {sha1_blobs([rom.arm7()])}']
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
    head = ['# What tools/aa_golden.py extracts: class, count, SHA-1. Hashes only.',
            '# The three program lines carry the image they came from, because the',
            '# images this port accepts have different programs; everything else is',
            '# the data, which is identical in all of them. Rewrite with --write',
            '# after a deliberate change -- it keeps the lines of images it cannot',
            '# see, so running it with one image does not drop another\'s.']
    try:
        with open(PATH, encoding='utf-8') as fh:
            want = [l.rstrip('\n') for l in fh if not l.startswith('#')]
    except FileNotFoundError:
        want = []
    if argv == ['--write']:
        mine = {line.rsplit('  ', 1)[0] for line in now}
        kept = [l for l in want if l.rsplit('  ', 1)[0] not in mine]
        codes = set(aa_facts.ARM9)
        out = now + [l for l in kept
                     if l.startswith(('arm9 ', 'arm7 '))
                     and any(c in l.split('  ')[0] for c in codes)]
        os.makedirs(os.path.dirname(PATH), exist_ok=True)
        with open(PATH, 'w', encoding='utf-8', newline='\n') as fh:
            fh.write('\n'.join(head + out) + '\n')
        print(f'{PATH}: {len(out)} lines ({len(out) - len(now)} kept from '
              f'other images)')
        return 0
    if not want:
        print(f'aa_golden: {PATH} is missing; --write makes it', file=sys.stderr)
        return 1
    # Every line this image produces has to be in the file. Lines in the file
    # for another image are not this image's business.
    have = set(want)
    bad = [n for n in now if n not in have]
    for n in bad:
        label = n.rsplit('  ', 1)[0]
        was = [w for w in want if w.rsplit('  ', 1)[0] == label]
        print(f'golden: {was[0] if was else "(no line for " + label + ")"}')
        print(f'   now: {n}')
    print(f'aa_golden: {len(now) - len(bad)} of {len(now)} match')
    return 1 if bad else 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
