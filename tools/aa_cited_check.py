#!/usr/bin/env python3
# Loopy Attorney
# Copyright (C) 2026 Derek Quenneville
# SPDX-License-Identifier: GPL-2.0-or-later
"""The citations in the port's own sources, kept honest.

    python3 tools/aa_cited_check.py --check    # compare with test/golden/cited_elsewhere.txt
    python3 tools/aa_cited_check.py --write    # after a deliberate change

Every behaviour in src/ and platform/ cites the DS routine it was read
from (`sub_02XXXXXX`, or an address inside one). tools/cited.py sets
those citations against the routine list the Ghidra export wrote and
names every address that falls inside no routine. Many of those are
right -- a table (`0x020B3BA0`), a literal, a spot in the main loop the
analysis does not call a routine -- so the list cannot simply be empty.
What it can be is **fixed**: this compares it with the list recorded in
test/golden/cited_elsewhere.txt, and a citation added since that points
nowhere the list knows fails the check, until it is corrected or, if it
is a table after all, recorded with --write.

Without the Ghidra export (build/decomp/arm9/routines.txt, derived from
the user's ROM and gitignored) there is nothing to compare against, and
the check says so and passes.
"""
import glob
import os
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.dirname(HERE)
ROUTINES = os.path.join(REPO, 'build', 'decomp', 'arm9', 'routines.txt')
GOLDEN = os.path.join(REPO, 'test', 'golden', 'cited_elsewhere.txt')


def elsewhere():
    files = []
    for pat in ('src/*.c', 'src/*.h', 'platform/*.c', 'platform/*.h', 'host/*.c'):
        files += sorted(glob.glob(os.path.join(REPO, pat)))
    out = subprocess.run([sys.executable, os.path.join(HERE, 'cited.py'), ROUTINES] + files,
                         capture_output=True, text=True, cwd=REPO).stdout
    got, on = [], False
    for line in out.splitlines():
        if line.startswith('; --- cited but inside no known routine'):
            on = True
            continue
        if line.startswith(';'):
            on = False
            continue
        if on and line.startswith('0x'):
            got.append(line.split()[0].upper().replace('0X', '0x'))
    return sorted(set(got))


def main(argv):
    if argv not in (['--check'], ['--write']):
        print(__doc__.strip().split('\n\n')[1], file=sys.stderr)
        return 2
    if not os.path.exists(ROUTINES):
        print('aa_cited_check: no Ghidra export (build/decomp/arm9/routines.txt); skipped')
        return 0
    got = elsewhere()
    if argv == ['--write']:
        os.makedirs(os.path.dirname(GOLDEN), exist_ok=True)
        with open(GOLDEN, 'w', newline='\n') as f:
            f.write('\n'.join(got) + '\n')
        print(f'aa_cited_check: wrote {os.path.relpath(GOLDEN, REPO)}: {len(got)} addresses')
        return 0
    want = set()
    if os.path.exists(GOLDEN):
        with open(GOLDEN) as f:
            want = {ln.strip() for ln in f if ln.strip()}
    new = [a for a in got if a not in want]
    if new:
        print('aa_cited_check: FAIL: cited in the sources, inside no routine, and not recorded:')
        for a in new:
            print(f'  {a}')
        print('  (a wrong address: correct it; a table or a literal: --write)')
        return 1
    print(f'aa_cited_check: {len(got)} addresses outside routines, all recorded')
    return 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
