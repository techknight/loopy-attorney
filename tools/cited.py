#!/usr/bin/env python3
# Loopy Attorney
# Copyright (C) 2026 Derek Quenneville
# SPDX-License-Identifier: GPL-2.0-or-later
"""Diff the disassembler's coverage report against what the docs cite.

    python3 tools/cited.py build/a00_routines.txt ../notes/docs/*.md [more files...]

REPORT is the file `dis_sh2.py --report` wrote.  Every `sub_06XXXXXX` /
`loc_06XXXXXX` label and every `0x06XXXXXX` (or bare `06XXXXXX`) address
in the named files counts as a citation of the routine whose extent
contains it.  Two lists come out:

  * reached but never cited -- code the trace entered that no document
    has read, biggest first.  This is the unread-code queue.
  * cited but never reached -- a doc names an address the trace does not
    know: either the trace is missing an entry or the doc is wrong.

(Adapted from loopy-puzzlebobble's 65816 version.)
"""
import bisect
import re
import sys

LABEL = re.compile(r'\b(?:sub|loc|FUN|LAB)_(06[0-9A-Fa-f]{6})\b')
ADDR = re.compile(r'(?<![0-9A-Fa-f])(?:0x)?(06[0-9A-F]{6})(?![0-9A-Fa-f])')
REPORT = re.compile(r'sub_(06[0-9A-F]{6})\s+(\d+)\s+(\d+)\s+(\d+)\s+(\S+)')


def load_report(path):
    subs = {}           # addr -> (callers, insts, bytes, name)
    for line in open(path, encoding='utf-8'):
        m = REPORT.match(line)
        if m:
            subs[int(m.group(1), 16)] = (int(m.group(2)), int(m.group(3)),
                                         int(m.group(4)), m.group(5))
    return subs


def main():
    if len(sys.argv) < 3:
        sys.exit(__doc__)
    subs = load_report(sys.argv[1])
    starts = sorted(subs)
    cited = set()
    strays = set()
    for path in sys.argv[2:]:
        text = open(path, encoding='utf-8', errors='replace').read()
        addrs = set()
        for m in LABEL.finditer(text):
            addrs.add(int(m.group(1), 16))
        for m in ADDR.finditer(text):
            addrs.add(int(m.group(1), 16))
        for a in addrs:
            i = bisect.bisect_right(starts, a) - 1
            if i < 0:
                strays.add(a)
                continue
            s = starts[i]
            _, insts, nbytes, _ = subs[s]
            if a < s + max(nbytes, 1):
                cited.add(s)
            elif a in subs:
                cited.add(a)
            else:
                strays.add(a)
    unread = [(subs[s][2], s) for s in subs if s not in cited]
    unread.sort(reverse=True)
    print(f'; routines reached {len(subs)}, cited {len(cited)}, '
          f'uncited {len(unread)} ({sum(b for b, _ in unread)} bytes)')
    print('; --- reached but never cited (bytes, callers, name) ---')
    for nbytes, s in unread:
        callers, _, _, name = subs[s]
        print(f'sub_{s:08X}  {nbytes:6d}  {callers:3d}  {name}')
    print('; --- cited but inside no reached routine ---')
    for a in sorted(strays):
        print(f'0x{a:08X}')


if __name__ == '__main__':
    main()
