#!/usr/bin/env python3
# Loopy Attorney
# Copyright (C) 2026 Derek Quenneville
# SPDX-License-Identifier: GPL-2.0-or-later
"""Diff the disassembly's routine list against what the docs cite.

    python3 tools/cited.py build/decomp/arm9/routines.txt ../notes/docs/*.md src/*.c
    python3 tools/cited.py --gba build/decomp/gba/routines.txt ../notes/docs/*.md

REPORT is the file tools/ghidra/ExportRoutines.java wrote.  In the named
files, these count as a citation of the routine whose extent contains the
address:

  DS (default)   sub_02XXXXXX, loc_/FUN_/LAB_ the same, and 0x02XXXXXX;
                 the ITCM's 01FFXXXX likewise
  --gba          gba:08XXXXXX, and sub_/loc_/FUN_/LAB_08XXXXXX

A bare eight-digit number is not a citation: the notes are full of hashes
and sizes that look like one.  Two lists come out:

  * reached but never cited -- code the analysis found that no document
    has read, biggest first.  This is the unread-code queue.
  * cited but never reached -- a doc names an address inside no known
    routine: either the analysis is missing an entry or the doc is wrong.

(Adapted from loopy-shanghai's SH-2 version.)
"""
import bisect
import re
import sys

SPACES = {
    'ds': r'(?:02|01FF|01ff)',
    'gba': r'08',
}
REPORT = re.compile(r'sub_([0-9A-F]{8})\s+(\d+)\s+(\d+)\s+(\d+)\s+(\S+)')


def patterns(space):
    head = SPACES[space]
    tail = {'ds': 6, 'gba': 6}[space]
    # 01FF leaves four digits, 02 and 08 six: match "prefix + the rest of
    # eight hex digits" without caring which.
    body = rf'({head}[0-9A-Fa-f]{{4,{tail}}})(?![0-9A-Fa-f])'
    label = re.compile(rf'\b(?:sub|loc|FUN|LAB)_{body}')
    if space == 'gba':
        addr = re.compile(rf'\bgba:{body}')
    else:
        addr = re.compile(rf'\b0x{body}')
    return label, addr


def load_report(path):
    subs = {}           # addr -> (callers, insts, bytes, name)
    for line in open(path, encoding='utf-8'):
        m = REPORT.match(line)
        if m:
            subs[int(m.group(1), 16)] = (int(m.group(2)), int(m.group(3)),
                                         int(m.group(4)), m.group(5))
    return subs


def main():
    args = sys.argv[1:]
    space = 'ds'
    if args and args[0] == '--gba':
        space = 'gba'
        args = args[1:]
    if len(args) < 2:
        sys.exit(__doc__)
    label, addr = patterns(space)
    subs = load_report(args[0])
    starts = sorted(subs)
    cited = set()
    strays = set()
    for path in args[1:]:
        text = open(path, encoding='utf-8', errors='replace').read()
        addrs = set()
        for rx in (label, addr):
            for m in rx.finditer(text):
                if len(m.group(1)) == 8:
                    addrs.add(int(m.group(1), 16))
        for a in addrs:
            i = bisect.bisect_right(starts, a) - 1
            if i < 0:
                strays.add(a)
                continue
            s = starts[i]
            _, _insts, nbytes, _ = subs[s]
            if a < s + max(nbytes, 1):
                cited.add(s)
            else:
                strays.add(a)
    unread = [(subs[s][2], s) for s in subs if s not in cited]
    unread.sort(reverse=True)
    print(f'; routines {len(subs)}, cited {len(cited)}, '
          f'uncited {len(unread)} ({sum(b for b, _ in unread)} bytes)')
    print('; --- never cited (bytes, callers, name) ---')
    for nbytes, s in unread:
        callers, _, _, name = subs[s]
        print(f'sub_{s:08X}  {nbytes:6d}  {callers:3d}  {name}')
    print('; --- cited but inside no known routine ---')
    for a in sorted(strays):
        print(f'0x{a:08X}')


if __name__ == '__main__':
    main()
