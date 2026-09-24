#!/usr/bin/env python3
# Loopy Attorney
# Copyright (C) 2026 Derek Quenneville
# SPDX-License-Identifier: GPL-2.0-or-later
"""Golden hashes of the walker's run through every part of cases 1-4.

    python3 tools/aa_walk_golden.py --check    # compare with test/golden/walk_sha1.txt
    python3 tools/aa_walk_golden.py --write    # (re)write it, after a deliberate change

The host harness (`aahost`, Makefile.host) runs the core on a part's
script section: the trials (the even sections) by `walk`, which answers
every screen and takes every choice in turn until the case's closing
card or until no new message is reached; the investigations (the odd
sections) by `invest`, which also sweeps every room's hotspots, topics,
exits and presents until the investigation is exhausted. Both are
deterministic, so the report each prints at its end -- the frames, the
messages visited, the choices, what the screens were asked for, the
opcodes and game states with no code, where and why it stopped -- is a
trace of the core's behaviour over the whole part. A change to the core
that alters any path shows here as a changed hash; the counts and the
stop reason beside the hash say which part moved and how far.

Only hashes and counts are written, never script text: nothing from
the game is committed. The sections are dumped by tools/aa_mes.py
--dump when missing. Linux (or WSL) only, where aahost runs.
"""
import hashlib
import os
import re
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.dirname(HERE)
GOLDEN = os.path.join(REPO, 'test', 'golden', 'walk_sha1.txt')
AAHOST = os.path.join(REPO, 'aahost')
SECTIONS = os.path.join(REPO, 'build', 'sections')
RESIDENT = 36
TRIALS = (0, 2, 4, 6, 8, 10, 12, 14, 16)
INVESTIGATIONS = (1, 3, 5, 7, 9, 11, 13, 15)
TIMEOUT = 1500

FRAMES = re.compile(r'^walk: (\d+) frames, (\d+) messages of (\d+) visited')
STOPPED = re.compile(r'^walk: stopped in message (0x[0-9A-F]+) at token \+\d+: ([^(]*)')


def section(n):
    return os.path.join(SECTIONS, f'{n:02d}.bin')


def ensure_sections():
    want = [n for n in TRIALS + INVESTIGATIONS + (RESIDENT,) if not os.path.exists(section(n))]
    if want:
        subprocess.run([sys.executable, os.path.join(HERE, 'aa_mes.py'), '--dump']
                       + [str(n) for n in want], check=True, cwd=REPO)


def rel(path):
    # The walker prints the section files it loads, so the paths it is
    # given are in the hashed report: relative to the repository (the
    # walk runs there), or a clone elsewhere hashes differently.
    return os.path.relpath(path, REPO)


def run(n):
    """-> (rc, the report's lines) for part n."""
    if n in TRIALS:
        argv = [AAHOST, 'walk', rel(section(RESIDENT)), rel(section(n))]
    else:
        argv = [AAHOST, 'invest', rel(section(RESIDENT)), rel(section(n)), str(n)]
    try:
        p = subprocess.run(argv, capture_output=True, text=True, timeout=TIMEOUT, cwd=REPO)
    except subprocess.TimeoutExpired:
        return -1, []
    lines = [ln for ln in p.stdout.splitlines() if ln.startswith('walk:')]
    return p.returncode, lines


def summary(n, rc, lines):
    h = hashlib.sha1(('\n'.join(lines) + '\n').encode('utf-8')).hexdigest()
    frames = messages = total = '?'
    where, why = '?', '?'
    for ln in lines:
        m = FRAMES.match(ln)
        if m:
            frames, messages, total = m.groups()
        m = STOPPED.match(ln)
        if m:
            where, why = m.group(1), m.group(2).strip()
    kind = 'walk' if n in TRIALS else 'invest'
    return (f'{h}  part{n:02d}  {kind} rc {rc}, {frames} frames, {messages}/{total} messages, '
            f'stopped in {where}: {why}')


def main(argv):
    if argv not in (['--check'], ['--write']):
        print(__doc__.strip().split('\n\n')[1], file=sys.stderr)
        return 2
    if not os.path.exists(AAHOST):
        print('aa_walk_golden: no aahost (make -f Makefile.host check builds it)', file=sys.stderr)
        return 1
    ensure_sections()
    got = []
    bad_rc = []
    for n in sorted(TRIALS + INVESTIGATIONS):
        rc, lines = run(n)
        got.append(summary(n, rc, lines))
        if rc != 0:
            bad_rc.append(n)
    if argv == ['--write']:
        os.makedirs(os.path.dirname(GOLDEN), exist_ok=True)
        with open(GOLDEN, 'w', newline='\n') as f:
            f.write('\n'.join(got) + '\n')
        print(f'aa_walk_golden: wrote {os.path.relpath(GOLDEN, REPO)}: {len(got)} parts')
        return 1 if bad_rc else 0
    if not os.path.exists(GOLDEN):
        print('aa_walk_golden: no golden yet (--write)', file=sys.stderr)
        return 1
    with open(GOLDEN) as f:
        want = {ln.split()[1]: ln.rstrip('\n') for ln in f if ln.strip()}
    moved = 0
    for line in got:
        part = line.split()[1]
        if want.get(part, '').split()[:1] != line.split()[:1]:
            moved += 1
            print(f'  {part} moved:')
            print(f'    was {want.get(part, "(none)")[42:]}')
            print(f'    now {line[42:]}')
    for n in bad_rc:
        print(f'  part{n:02d}: the walk did not finish cleanly')
    if moved or bad_rc:
        print(f'aa_walk_golden: FAIL: {moved} parts moved, {len(bad_rc)} not clean')
        return 1
    print(f'aa_walk_golden: {len(got)} parts walk as the golden says')
    return 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
