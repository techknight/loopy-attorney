#!/usr/bin/env python3
# Loopy Attorney
# Copyright (C) 2026 Derek Quenneville
# SPDX-License-Identifier: GPL-2.0-or-later
"""Every call and every global inside a cited DS routine, accounted for.

    python3 tools/aa_coverage.py --check              # every site accounted (check.sh)
    python3 tools/aa_coverage.py --report             # the sites not accounted, by routine
    python3 tools/aa_coverage.py --routine 02018A84   # one routine, site by site
    python3 tools/aa_coverage.py --gaps               # the sites recorded as GAP

A routine the port cites is a routine the port claims to follow. A
citation says nothing about whether *all* of it was followed: a reset
that zeroes fifteen blocks, ported as three, cites just as well. This
reads every routine the sources cite (src/ and platform/) from the
Ghidra export and lists, inside each:

  - every call (BL/BLX to an address);
  - every indirect jump or call (BX/BLX through a register other than
    lr, a load into pc): a dispatch table, which a call graph misses;
  - every work-RAM address loaded from its literal pool (0x020A0000 up
    to 0x02400000): a `table` when it lies inside the ARM9 image (data
    the image carries), a `global` past it (state the code keeps).

and asks of each that it be accounted for:

  - a call is covered when its target is cited anywhere in the sources,
    unless the target is a primitive (a `P` line: the fill, the copy,
    the free), whose every call differs by its arguments and so needs
    its own citation (the instruction's address) or its own `S` line;
  - a literal is covered when it is cited (a table also when a
    generator in tools/ cites it: it lifts that table), or falls in a
    block (`B` line) whose base is cited;
  - an indirect site is covered only by a citation or an `S` line.

Whatever is not covered must be in test/golden/sites_accounted.txt:

    T <target>  <CODE> <why>   every call to this routine
    S <site>    <CODE> <why>   this one instruction (call, indirect, or
                               the load of a literal)
    L <addr>    <CODE> <why>   this work-RAM address, wherever loaded
    R <routine> <CODE> <why>   cited only in passing: its sites are not
                               claimed
    P <target>  <why>          a primitive: see above
    B <base> <size> <name>     a block: an address inside counts as cited
                               when the base is

with CODE one of PORTED (followed, under another name: cite it there
instead when convenient), SDK (hardware or SDK with no Loopy
counterpart), SKIP (not followed, on purpose: case 5, the microphone,
the touch screen's own drawing), or GAP (missing: to be read and
ported). GAP lines are allowed, so that a known gap is recorded rather
than hidden; --gaps lists them.

Addresses only, no game data. Needs the Ghidra export
(build/decomp/arm9/, gitignored) and the user's ROM for the literal
pools; without the export it says so and passes, like aa_cited_check.
"""
import bisect
import glob
import os
import re
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.dirname(HERE)
ARM9 = os.path.join(REPO, 'build', 'decomp', 'arm9')
ROUTINES = os.path.join(ARM9, 'routines.txt')
LISTING = os.path.join(ARM9, 'listing.txt')
ACCOUNTED = os.path.join(REPO, 'test', 'golden', 'sites_accounted.txt')

RAM_LO, RAM_HI = 0x020A0000, 0x02400000
CODES = ('PORTED', 'SDK', 'SKIP', 'GAP')

LINE = re.compile(r'^([0-9A-F]{8})\s+[0-9A-F]{8}\s+(\S+)\s*(.*)$')
LDR_LIT = re.compile(r'^ldr\w*\s+(\w+),\[0x([0-9a-f]+)\]$')
CITE = re.compile(r'(?:sub_|0x)(02[0-9A-Fa-f]{6})\b')


class Routines:
    def __init__(self, path):
        self.size = {}
        with open(path) as f:
            for ln in f:
                p = ln.split()
                self.size[int(p[0][4:], 16)] = int(p[3])
        self.starts = sorted(self.size)

    def owner(self, addr):
        i = bisect.bisect_right(self.starts, addr) - 1
        if i >= 0 and addr < self.starts[i] + self.size[self.starts[i]]:
            return self.starts[i]
        return None


def listing():
    ins = {}
    with open(LISTING) as f:
        for ln in f:
            m = LINE.match(ln)
            if m:
                ins[int(m.group(1), 16)] = (m.group(2), m.group(3).strip())
    return ins


def citations(tools=False):
    """The addresses the port cites; with tools, the generators' too (they
    lift the DS's tables, so a table they cite is followed)."""
    cited = set()
    files = []
    for d in ('src', 'platform'):
        files += glob.glob(os.path.join(REPO, d, '*.c')) + glob.glob(os.path.join(REPO, d, '*.h'))
    if tools:
        files += glob.glob(os.path.join(HERE, '*.py'))
    for fn in sorted(files):
        with open(fn, encoding='utf-8', errors='replace') as f:
            for m in CITE.finditer(f.read()):
                cited.add(int(m.group(1), 16))
    return cited


def accounted():
    acc = {'T': {}, 'S': {}, 'L': {}, 'R': {}, 'P': {}, 'B': []}
    if not os.path.exists(ACCOUNTED):
        return acc
    with open(ACCOUNTED) as f:
        for n, ln in enumerate(f, 1):
            ln = ln.split('#', 1)[0].strip()
            if not ln:
                continue
            p = ln.split(None, 3)
            kind = p[0]
            where = f'{os.path.relpath(ACCOUNTED, REPO)}:{n}'
            if kind == 'B':
                acc['B'].append((int(p[1], 16), int(p[2], 16), p[3] if len(p) > 3 else ''))
            elif kind == 'P':
                acc['P'][int(p[1], 16)] = ' '.join(p[2:])
            elif kind in 'TSLR' and len(p) >= 3 and p[2] in CODES:
                acc[kind][int(p[1], 16)] = (p[2], p[3] if len(p) > 3 else '')
            else:
                raise SystemExit(f'aa_coverage: {where}: cannot read "{ln}"')
    return acc


def image_words():
    """A reader of the ARM9 image's words, and the address its image ends
    at: a literal below it is a table (data the image carries), above it a
    variable (work RAM the code clears and sets)."""
    sys.path.insert(0, HERE)
    from aa_rom import Rom
    blob = Rom.open().arm9()

    def word(addr):
        off = addr - 0x02000000
        if 0 <= off <= len(blob) - 4:
            return int.from_bytes(blob[off:off + 4], 'little')
        return None
    return word, 0x02000000 + len(blob)


def sites(rt, ins, word, image_end, start):
    """(site, kind, value) for every call, indirect site and RAM literal;
    a literal's kind is 'table' inside the image, 'global' past it."""
    out = []
    for a in range(start, start + rt.size[start], 4):
        e = ins.get(a)
        if not e:
            continue
        op, args = e
        if op in ('bl', 'blx') and args.startswith('0x'):
            out.append((a, 'call', int(args, 16)))
        elif (op.startswith('blx') and not args.startswith('0x')) or \
                (op.startswith('bx') and args != 'lr') or \
                (op.startswith('ldr') and args.startswith('pc,')) or \
                (op.startswith('mov') and args.startswith('pc,')):
            out.append((a, 'indirect', None))
        else:
            m = LDR_LIT.match(f'{op} {args}')
            if m:
                v = word(int(m.group(2), 16))
                if v is not None and RAM_LO <= v < RAM_HI:
                    out.append((a, 'table' if v < image_end else 'global', v))
    return out


def survey():
    """Every cited routine's sites, with the uncovered ones marked."""
    rt = Routines(ROUTINES)
    ins = listing()
    word, image_end = image_words()
    cited = citations()
    cited_data = citations(tools=True)
    acc = accounted()
    cited_rt = {rt.owner(a) for a in cited} - {None}
    blocks = [(b, s) for b, s, _ in acc['B'] if b in cited]

    def in_block(v):
        return any(b <= v < b + s for b, s in blocks)

    result = {}
    for r in sorted(cited_rt):
        rows = []
        claimed = r not in acc['R']
        for site, kind, v in sites(rt, ins, word, image_end, r):
            why = None
            if site in cited:
                why = 'cited'
            elif site in acc['S']:
                why = 'S ' + acc['S'][site][0]
            elif kind == 'call':
                if v in acc['T']:
                    why = 'T ' + acc['T'][v][0]
                elif v in cited_rt and v not in acc['P']:
                    why = 'callee cited'
            elif kind in ('table', 'global'):
                if v in cited or (kind == 'table' and v in cited_data):
                    why = 'cited'
                elif v in acc['L']:
                    why = 'L ' + acc['L'][v][0]
                elif in_block(v):
                    why = 'in a block'
            rows.append((site, kind, v, why))
        result[r] = (claimed, rows)
    return result, acc


def fmt(site, kind, v):
    if kind == 'call':
        return f'{site:08X}  call     sub_{v:08X}'
    if kind in ('table', 'global'):
        return f'{site:08X}  {kind:8} 0x{v:08X}'
    return f'{site:08X}  indirect'


def main(argv):
    if not argv or argv[0] not in ('--check', '--report', '--routine', '--gaps'):
        print(__doc__.strip().split('\n\n')[0], file=sys.stderr)
        return 2
    if not os.path.exists(ROUTINES) or not os.path.exists(LISTING):
        print('aa_coverage: no Ghidra export (build/decomp/arm9/); skipped')
        return 0
    result, acc = survey()
    if argv[0] == '--routine':
        want = int(argv[1].replace('sub_', ''), 16)
        if want not in result:
            print(f'aa_coverage: sub_{want:08X} is not cited by the sources')
            return 1
        claimed, rows = result[want]
        print(f'sub_{want:08X}' + ('' if claimed else '  (R: cited in passing)'))
        for site, kind, v, why in rows:
            print(f'  {fmt(site, kind, v):40} {why or "-- NOT ACCOUNTED"}')
        return 0
    if argv[0] == '--gaps':
        for kind in 'TSLR':
            for a, (code, why) in sorted(acc[kind].items()):
                if code == 'GAP':
                    print(f'{kind} {a:08X}  {why}')
        return 0
    open_rows = {r: [x for x in rows if x[3] is None]
                 for r, (claimed, rows) in result.items() if claimed}
    open_rows = {r: v for r, v in open_rows.items() if v}
    total = sum(len(v) for v in open_rows.values())
    sites_all = sum(len(rows) for claimed, rows in result.values() if claimed)
    if argv[0] == '--report':
        for r, rows in sorted(open_rows.items(), key=lambda kv: -len(kv[1])):
            print(f'sub_{r:08X}: {len(rows)} not accounted')
            for site, kind, v, _ in rows:
                print(f'    {fmt(site, kind, v)}')
        print(f'aa_coverage: {len(result)} cited routines, {sites_all} sites, '
              f'{total} not accounted in {len(open_rows)} routines')
        return 0
    gaps = sum(1 for k in 'TSLR' for code, _ in acc[k].values() if code == 'GAP')
    if total:
        print(f'aa_coverage: FAIL: {total} sites in {len(open_rows)} cited routines are not '
              f'accounted for (--report lists them; record each in '
              f'{os.path.relpath(ACCOUNTED, REPO)})')
        return 1
    print(f'aa_coverage: {len(result)} cited routines, {sites_all} sites, all accounted '
          f'({gaps} recorded as GAP)')
    return 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
