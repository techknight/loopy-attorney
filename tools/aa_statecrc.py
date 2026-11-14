#!/usr/bin/env python3
# Loopy Attorney
# Copyright (C) 2026 Derek Quenneville
# SPDX-License-Identifier: GPL-2.0-or-later
"""Compare the state fingerprints an LP_STATE_CRC build sends (lp_statecrc.h).

    python3 tools/aa_statecrc.py LOG --list                # the dumps in a log
    python3 tools/aa_statecrc.py LOG --auto [--nm NM]      # the run's own invariants
    python3 tools/aa_statecrc.py LOG:3 LOG2:0 [--nm NM]    # two dumps, by number
    python3 tools/aa_statecrc.py --gen NM src/aa_gen/lp_statecrc_syms.h

--gen writes the per-object table an LP_STATE_CRC=2 build hashes by,
from the symbols of an LP_STATE_CRC=1 build of the same sources and
switches (the table goes in ROM, so work RAM keeps that layout; give
the same NM when comparing, and the dumps' signature is checked
against it).

LOG is a LoopyMSE serial log (cap_out.txt, captured with --verbose) or
the text tools/aa_serial.py recovers from one. --auto checks the two
invariants a single run can show:

  - every "title" dump after the first (a quit, then the title again)
    against the first (the title after power-on);
  - every "susp" dump against the next "resume" (the same game, saved
    and read back).

Two dumps from two runs (a part booted directly against the same part
reached from the title) are compared by number.

A differing work-RAM chunk is named by the symbols it overlaps, from the
ELF's symbol table: NM is the output of `sh-elf-nm -S -l
obj/LoopyAttorney.elf` (from the build that made the log). Symbols that
differ for a known reason -- counters, caches keyed by what they hold,
this check's own -- are listed in test/golden/statecrc_allow.txt as
`file:symbol` with the reason, and reported apart. Exit 1 when anything not allowed
differs. Standard library only.
"""
import os
import re
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.dirname(HERE)
ALLOW = os.path.join(REPO, 'test', 'golden', 'statecrc_allow.txt')
RAM_LO, RAM_HI = 0x09000000, 0x09080000        # the Loopy's work RAM (tools/loopy.ld)
sys.path.insert(0, HERE)


def lines_of(path):
    with open(path, 'rb') as f:
        raw = f.read()
    if b'[Serial] port0 tx' in raw:
        from aa_serial import text_of
        return text_of(path).splitlines()
    with open(path, encoding='ascii', errors='replace') as f:
        return f.read().splitlines()


def dumps(path):
    """The log's dumps in order: dicts with tag, seq, lo, hi and the hashes."""
    out, cur = [], None
    for ln in lines_of(path):
        p = ln.split()
        if len(p) < 2 or p[0] != 'Y':
            continue
        if p[1] == 'begin' and len(p) >= 7:
            cur = {'tag': p[2], 'seq': int(p[3]), 'lo': int(p[5], 16), 'hi': int(p[6], 16),
                   'r': {}, 's': {}, 'b': {}, 't': {}, 'hw': {}, 'sig': None}
        elif cur is None:
            continue
        elif p[1] == 'end':
            out.append(cur)
            cur = None
        elif p[1] == 'syms' and len(p) >= 4:
            cur['sig'] = int(p[3], 16)
        elif p[1] in 'rbts' and len(p) >= 4:
            first = int(p[2], 16)
            for i, h in enumerate(p[3:]):
                cur[p[1]][first + i] = h
        elif p[1] in HW:
            cur['hw'][p[1]] = ' '.join(p[2:])
    return out


def symbols(nm_path):
    """(start, end, name, where) for every data and bss object. .data is
    flagged CODE (the routines kept in work RAM live there), so nm marks
    its objects `t`: those count too when they lie in work RAM (a routine
    among them hashes the same every time)."""
    out = []
    with open(nm_path, encoding='utf-8', errors='replace') as f:
        for ln in f:
            m = re.match(r'^([0-9a-f]{8}) ([0-9a-f]{8}) ([bBdDtT]) (\S+)\s*(\S*)$', ln.strip())
            if not m:
                continue
            a, n = int(m.group(1), 16), int(m.group(2), 16)
            if m.group(3) in 'tT' and not RAM_LO <= a < RAM_HI:
                continue
            w = re.search(r'((?:src|platform|boot)/[^:]+:\d+)', m.group(5))
            out.append((a, a + n, m.group(4).lstrip('_'), w.group(1) if w else m.group(5)))
    return sorted(out)


# The game's own blocks (platform/lp_game.c holds them), hashed in 16-byte
# slices so that a difference names its field's offset, not just "g".
CORE = {'ctx', 'g', 'touch', 'elements', 'move_list', 'sound', 'scene', 'slide',
        'display', 'objects', 'screen'}
SLICE = 16


def ram_objects(syms):
    """The work-RAM objects a --gen table hashes, in its order; the core
    blocks as slices named block+offset."""
    out = []
    for a, e, name, where in syms:
        if not RAM_LO <= a < RAM_HI or e <= a:
            continue
        if name in CORE and 'lp_game.c' in where and e - a > SLICE:
            for off in range(0, e - a, SLICE):
                out.append((a + off, min(e, a + off + SLICE), f'{name}+0x{off:x}', where))
        else:
            out.append((a, e, name, where))
    return out


def signature(objs):
    h = 0
    for a, e, _, _ in objs:
        h = (h * 31 + a * 7 + (e - a)) & 0xFFFFFFFF
    return h


def gen(nm_path, out_path):
    objs = ram_objects(symbols(nm_path))
    with open(out_path, 'w', newline='\n') as f:
        f.write('// Generated by tools/aa_statecrc.py --gen from a build\'s symbols:\n'
                '// the work-RAM objects LP_STATE_CRC=2 hashes one by one. Do not edit.\n'
                '#include <stdint.h>\n'
                f'#define LP_STATECRC_SYMS {len(objs)}u\n'
                f'#define LP_STATECRC_SIG 0x{signature(objs):08x}ul\n'
                'static const struct { uint32_t at, size; } lp_statecrc_syms[] = {\n')
        for a, e, name, where in objs:
            f.write(f'\t{{ 0x{a:08x}u, 0x{e - a:x}u }},\n')
        f.write('};\n')
    print(f'aa_statecrc: {len(objs)} objects to {out_path} (signature {signature(objs):08x})')
    return 0


def allowed():
    out = {}
    if os.path.exists(ALLOW):
        with open(ALLOW) as f:
            for ln in f:
                ln = ln.split('#', 1)[0].strip()
                if ln:
                    name, _, why = ln.partition(' ')
                    out[name] = why.strip()
    return out


HW = {'b': 'bitmap VRAM 4K', 't': 'tile VRAM 4K', 'o': 'OAM', 'p': 'palette',
      'g': 'MODE BM_CTRL BM_SUBPAL BG_CTRL OBJ_CTRL CHARBASE BLEND LAYER_CTRL',
      'h': 'SCREENPRIO BACKDROP_A BACKDROP_B BG_SCROLL0 BG_SCROLL1 BG_SUBPAL0 BG_SUBPAL1 OBJ_SUBPAL0',
      'm': 'BM_SCROLLX BM_SCROLLY BM_SCREENX BM_WIDTH'}


def compare(a, b, syms, allow, label):
    """Print what differs between dumps a and b; True when nothing unexplained does."""
    print(f'== {label}: {a["tag"]} #{a["seq"]} against {b["tag"]} #{b["seq"]}')
    if (a['lo'], a['hi']) != (b['lo'], b['hi']):
        print('   the two builds lay out work RAM differently: not comparable')
        return False
    bad, ok = {}, {}
    if a['sig'] is not None or b['sig'] is not None:
        objs = ram_objects(syms)
        if not (a['sig'] == b['sig'] == signature(objs)):
            print('   the per-object table does not match these symbols (give the --nm '
                  'the table was generated from): not comparable')
            return False
        for i in sorted(set(a['s']) | set(b['s'])):
            if a['s'].get(i) != b['s'].get(i):
                _, _, name, where = objs[i]
                key = f'{os.path.basename(where.split(":")[0])}:{name}'
                (ok if key in allow else bad).setdefault(f'{key}  {where}', []).append(i)
    for i in sorted(set(a['r']) | set(b['r'])):
        if a['r'].get(i) == b['r'].get(i):
            continue
        lo = a['lo'] + i * 256
        hit = [s for s in syms if s[0] < lo + 256 and s[1] > lo]
        if not hit:
            bad.setdefault(f'(no symbol) 0x{lo:08x}', []).append(i)
        for s in hit:
            name = f'{os.path.basename(s[3].split(":")[0])}:{s[2]}'
            key = f'{name}  {s[3]}'
            (ok if name in allow else bad).setdefault(key, []).append(i)
    for what in ('b', 't'):
        diff = [i for i in sorted(set(a[what]) | set(b[what])) if a[what].get(i) != b[what].get(i)]
        if diff:
            bad[f'{HW[what]} chunks ' + ' '.join(f'{i:x}' for i in diff)] = diff
    for k in sorted(set(a['hw']) | set(b['hw'])):
        va, vb = a['hw'].get(k, ''), b['hw'].get(k, '')
        if va == vb:
            continue
        names = HW.get(k, k).split()
        pa, pb = va.split(), vb.split()
        if len(names) == len(pa) == len(pb) and len(names) > 1:
            for n, x, y in zip(names, pa, pb):
                if x != y:
                    bad[f'{n}: {x} -> {y}'] = [0]
        else:
            bad[f'{HW.get(k, k)}: {va} -> {vb}'] = [0]
    for k in sorted(bad):
        print(f'   DIFFERS  {k}')
    for k in sorted(ok):
        print(f'   allowed  {k}  ({allow[k.split()[0]]})')
    if not bad:
        print('   nothing unexplained')
    return not bad


def main(argv):
    nm = None
    if '--nm' in argv:
        i = argv.index('--nm')
        nm = argv[i + 1]
        del argv[i:i + 2]
    if not argv:
        print(__doc__.strip().split('\n\n')[1], file=sys.stderr)
        return 2
    if len(argv) == 3 and argv[0] == '--gen':
        return gen(argv[1], argv[2])
    syms = symbols(nm) if nm else []
    allow = allowed()
    if len(argv) == 2 and argv[1] == '--list':
        for n, d in enumerate(dumps(argv[0])):
            print(f'{n:3}  {d["tag"]:7} seq {d["seq"]}')
        return 0
    if len(argv) == 2 and argv[1] == '--auto':
        ds = dumps(argv[0])
        good = True
        titles = [d for d in ds if d['tag'] == 'title']
        for t in titles[1:]:
            good &= compare(titles[0], t, syms, allow, 'the title after a quit')
        for n, d in enumerate(ds):
            if d['tag'] == 'susp':
                nxt = next((e for e in ds[n + 1:] if e['tag'] == 'resume'), None)
                if nxt:
                    good &= compare(d, nxt, syms, allow, 'a suspend read back')
        if len(titles) < 2 and not any(d['tag'] == 'susp' for d in ds):
            print('aa_statecrc: the log has no second title and no suspend: nothing to compare')
        return 0 if good else 1
    if len(argv) == 2:
        pair = []
        for spec in argv:
            path, _, n = spec.rpartition(':')
            pair.append(dumps(path)[int(n)])
        return 0 if compare(pair[0], pair[1], syms, allow, 'two dumps') else 1
    print(__doc__.strip().split('\n\n')[1], file=sys.stderr)
    return 2


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
