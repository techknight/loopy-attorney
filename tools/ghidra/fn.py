#!/usr/bin/env python3
# Loopy Attorney
# Copyright (C) 2026 Derek Quenneville
# SPDX-License-Identifier: GPL-2.0-or-later
"""Print functions from the Ghidra export (build/decomp/all.c) by address
or name, for reading without opening a 1 MB file.

    python3 tools/ghidra/fn.py 060219B4 0602909C     # by address
    python3 tools/ghidra/fn.py main                   # by name
    python3 tools/ghidra/fn.py --callers 060291E8    # who calls it
    python3 tools/ghidra/fn.py --grep 'DAT_0609e5c4' # functions mentioning
"""
import os
import re
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.dirname(os.path.dirname(HERE))
ALLC = os.path.join(REPO, 'build', 'decomp', 'all.c')

HEAD = re.compile(r'^// ---- (\S+) @ ([0-9A-F]{8}) \((\d+) bytes\)')


def load():
    funcs = []   # (name, addr, text)
    cur = None
    with open(ALLC, encoding='utf-8', errors='replace') as fh:
        for line in fh:
            m = HEAD.match(line)
            if m:
                if cur:
                    funcs.append((cur[0], cur[1], ''.join(cur[2])))
                cur = (m.group(1), int(m.group(2), 16), [line])
            elif cur:
                if not line.startswith('/* WARNING'):
                    cur[2].append(line)
    if cur:
        funcs.append((cur[0], cur[1], ''.join(cur[2])))
    return funcs


def main(argv):
    if not argv:
        sys.exit(__doc__)
    funcs = load()
    if argv[0] == '--callers':
        want = int(argv[1], 16)
        pat = re.compile(r'\b(?:FUN|thunk_FUN)_%08x\b' % want, re.I)
        for name, addr, text in funcs:
            n = len(pat.findall(text))
            if n and addr != want:
                print(f'{addr:08X} {name} ({n})')
        return
    if argv[0] == '--grep':
        pat = re.compile(argv[1])
        for name, addr, text in funcs:
            n = len(pat.findall(text))
            if n:
                print(f'{addr:08X} {name} ({n})')
        return
    for key in argv:
        try:
            a = int(key, 16)
        except ValueError:
            a = None
        for name, addr, text in funcs:
            if addr == a or name == key:
                print(text.rstrip() + '\n')
                break
        else:
            print(f'// {key}: not a function in the export (a bare label?)')


if __name__ == '__main__':
    main(sys.argv[1:])
