#!/usr/bin/env python3
# Loopy Attorney
# Copyright (C) 2026 Derek Quenneville
# SPDX-License-Identifier: GPL-2.0-or-later
"""Write src/aa_gen/aa_route_gen.h: the route player's steps for cases 1-4.

    python3 tools/aa_route_gen.py [--full] [--no-validate] [--keep-logs]

The host walker (`aahost walk` / `invest`, host/walk.c) sweeps every
part of a case -- every hotspot, topic, present, press and choice
branch -- and reaches the case's closing card. With WALK_ROUTE set it
logs each decision with a digest of the story's state (host/walk_route.c).
This tool runs the four case walks (parts 0, 1, 5 and 11: each walk
carries on into the case's later parts), keeps the decisions that moved
the story, replays the result on the host with the route player
(`aahost route`, src/aa_route.c) to prove it still reaches the closing
card, and bakes the steps. A case whose pruned route fails the replay
falls back to the whole sweep, and the header says which.

Kept from the sweep:
  * an examine, a topic, a present or a move after which the digest
    changed before the next action (an item, a flag, a topic turned on,
    a room opened, the section's end);
  * the first press of each statement, and a press that opened a new
    branch of a press conversation;
  * a present against a statement, a prompt's item and an evidence-
    examine spot that took no penalty;
  * a choice's branch when it took no penalty (in the order the sweep
    answered the message's visits; one whose asking was dropped is an
    orphan the player skips).
Moves the story does not need are dropped: the player finds its own way
between rooms through the room table's exits (src/aa_route.c).

The route files beside the logs (build/route/case<N>.route) are what
`aahost route` replays and hold the same rows as the header. The output
is the game's data: it is written under src/aa_gen/, which is never
committed, and carries the stamp the commit guard refuses. Linux (or
WSL) only, where aahost runs.
"""
import os
import re
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.dirname(HERE)
sys.path.insert(0, HERE)

from aa_walk_golden import AAHOST, RESIDENT, ensure_sections, section, rel  # noqa: E402

OUT = os.path.join(REPO, 'src', 'aa_gen', 'aa_route_gen.h')
ROUTE_DIR = os.path.join(REPO, 'build', 'route')
CASES = ((1, 0), (2, 1), (3, 5), (4, 11))      # the case and its first part
TIMEOUT = 1500
ACTIONS = 'XTMPLRQE'
KIND_NUMBER = {'C': 1, 'X': 2, 'T': 3, 'M': 4, 'P': 5, 'L': 6, 'R': 7, 'Q': 8, 'E': 9}

LINE = re.compile(r'^([A-Z]) (\d+) (\d+) (\d+) (\d+) (\d+) (-?\d+) (-?\d+) \| (\d+) ([0-9A-F]{8})$')
FRAMES = re.compile(r'^walk: (\d+) frames, (\d+) messages of (\d+) visited')
RESULT = re.compile(r'^route: case (\d+): (\d+) steps, (\d+) taken, (\d+) skipped, (\d+) penalties, '
                    r'first open step (\d+); (.*)$')


class Line:
    __slots__ = ('kind', 'sec', 'room', 'a', 'key', 'b', 'x', 'y', 'seen', 'digest')

    def __init__(self, m):
        self.kind = m.group(1)
        (self.sec, self.room, self.a, self.key, self.b, self.x, self.y,
         self.seen) = (int(m.group(i)) for i in range(2, 10))
        self.digest = m.group(10)

    def row(self):
        return (KIND_NUMBER[self.kind], self.sec, self.room, self.a, self.key, self.b,
                self.x, self.y)


def parse(path):
    lines = []
    with open(path) as f:
        for n, text in enumerate(f, 1):
            m = LINE.match(text.rstrip('\n'))
            if not m:
                raise SystemExit(f'aa_route_gen: {path}:{n}: not a walker line: {text!r}')
            lines.append(Line(m))
    return lines


def prune(lines):
    """-> the lines kept, in order (see the docstring)."""
    n = len(lines)
    keep = set()
    pressed = set()

    def after(i):
        # The next line that is an action or the end, past the choices
        # and penalties that belong to line i.
        j = i + 1
        while j < n and lines[j].kind in 'CY':
            j += 1
        return j

    def penalised(i):
        return i + 1 < n and lines[i + 1].kind == 'Y'

    for i, ln in enumerate(lines):
        if ln.kind in 'XTMP':
            j = after(i)
            if j < n and lines[j].digest != ln.digest:
                keep.add(i)
        elif ln.kind in 'RQE':
            if not penalised(i):
                keep.add(i)
    # The choices, in the order the sweep answered each message's
    # visits: the player answers them in that order. In an investigation
    # a choice is asked by the action before it (an examine's, a topic's,
    # a present's message), so it is **bound** to that action: kept only
    # with it, and given up by the player once a later action is taken
    # (src/aa_route.c). In a trial it is not: a testimony's "what now?"
    # comes round by itself, and its way on was the third branch, logged
    # after a re-press that moved nothing (section 8, 2026-09-28); those
    # are **free**, kept whenever no penalty followed, and found by their
    # message wherever the player meets them.
    def branch_penalised(i):
        # A penalty anywhere on the branch: up to the next decision (an
        # action or a choice), a prompt on the way being the branch's
        # own (section 10's 0xD4: the first branch leads to a prompt no
        # item satisfies).
        j = i + 1
        while j < n and lines[j].kind in 'QY':
            if lines[j].kind == 'Y':
                return True
            j += 1
        return False

    last = None
    answers = {}
    answered = {}
    free_visits = {}
    for i, ln in enumerate(lines):
        if ln.kind in ACTIONS:
            last = i
        elif ln.kind == 'S':
            last = None
        elif ln.kind == 'C':
            bound = last is not None and lines[last].kind in 'XTMP'
            ln.x = 1 if bound else 0
            if bound and last not in keep:
                continue
            answers.setdefault((ln.sec, ln.key), []).append(i)
            if branch_penalised(i):
                continue
            # A free choice's visits after the last one that grew the
            # messages seen, moved the story or took a new answer add
            # nothing: the sweep goes round a testimony's press-and-
            # answer as long as a branch is untried, and section 4's
            # 0x8F was answered fourteen times over (case 2's run spent
            # forty minutes on it, 2026-09-28). The visits before that
            # last one are kept whole, useful or not: the answers are
            # taken visit by visit, and section 16's parrot opens on
            # 0x9F's third visit only if the two before it were made.
            # The presses that asked the dropped visits go with them.
            if not bound:
                j = i + 1
                while j < n and lines[j].kind in 'QY':
                    j += 1
                grew = j < n and lines[j].seen - ln.seen >= 2
                moved = j < n and lines[j].digest != ln.digest
                # ...or its branch goes on to another decision (a
                # prompt, a nested choice) before the next action:
                # section 16's 0x98 leads through a prompt to 0x9F.
                leads = (j < n and lines[j].kind == 'C') \
                    or any(lines[k].kind == 'Q' for k in range(i + 1, j))
                taken = answered.setdefault((ln.sec, ln.key), set())
                useful = grew or moved or leads or ln.a not in taken
                taken.add(ln.a)
                free_visits.setdefault((ln.sec, ln.key), []).append((i, useful))
            keep.add(i)
    for visits in free_visits.values():
        last = max((k for k, (i, useful) in enumerate(visits) if useful), default=-1)
        for i, useful in visits[last + 1:]:
            keep.discard(i)
    # A message every answer of which was penalised: the sweep's own
    # path is the first, kept so the player's answer is the sweep's
    # rather than a guess (section 8's 0xA0).
    for visits in answers.values():
        if not any(v in keep for v in visits):
            keep.add(visits[0])
    # The presses, last: a press that asks a kept choice is kept with it.
    for i, ln in enumerate(lines):
        if ln.kind != 'L':
            continue
        first = (ln.sec, ln.key) not in pressed
        pressed.add((ln.sec, ln.key))
        j = after(i)
        # A re-press that reached a message the first did not -- a new
        # branch of its conversation's choice, counted up to the next
        # action (the branch's own messages included). A next statement
        # is a message of its own; the same statement again (a re-press,
        # a present) is not.
        growth = lines[j].seen - ln.seen if j < n else 0
        same = j < n and lines[j].kind in 'LR' and lines[j].key == ln.key
        grew = growth >= 2 or (same and growth >= 1)
        # Or its branch moved the story without a new message (section
        # 8's 0x85: the third answer sets the flag and says nothing new).
        moved = j < n and lines[j].digest != ln.digest
        # Or its conversation asks a choice whose answer is kept: the
        # answers are taken visit by visit, so every visit is needed
        # (section 16's parrot: 0x95 pressed a dozen times, and the way
        # on is 0x9F's third visit, each through 0x98's second branch).
        asks = any(k in keep for k in range(i + 1, j) if lines[k].kind == 'C')
        if not penalised(i) and (first or grew or moved or asks):
            keep.add(i)
    return [lines[i] for i in sorted(keep)]


def full(lines):
    last = None
    for ln in lines:
        if ln.kind in ACTIONS:
            last = ln
        elif ln.kind == 'S':
            last = None
        elif ln.kind == 'C':
            ln.x = 1 if last is not None and last.kind in 'XTMP' else 0
    return [ln for ln in lines if ln.kind in ACTIONS or ln.kind == 'C']


def write_route(path, steps, title):
    with open(path, 'w', newline='\n') as f:
        f.write(f'# {title}: {len(steps)} steps (kind sec room a key b x y)\n')
        for ln in steps:
            f.write(f'{ln.kind} {ln.sec} {ln.room} {ln.a} {ln.key} {ln.b} {ln.x} {ln.y}\n')


def run(argv, env=None):
    e = dict(os.environ)
    if env:
        e.update(env)
    try:
        p = subprocess.run(argv, capture_output=True, text=True, timeout=TIMEOUT, cwd=REPO, env=e)
    except subprocess.TimeoutExpired:
        return -1, []
    return p.returncode, p.stdout.splitlines()


def walk(case, part, log):
    """The case's sweep, logged to `log`."""
    if part in (0,):
        argv = [AAHOST, 'walk', rel(section(RESIDENT)), rel(section(part))]
    else:
        argv = [AAHOST, 'invest', rel(section(RESIDENT)), rel(section(part)), str(part)]
    rc, lines = run(argv, {'WALK_ROUTE': rel(log)})
    frames = '?'
    for ln in lines:
        m = FRAMES.match(ln)
        if m:
            frames = m.group(1)
    reached = any("the case's closing card is up" in ln for ln in lines)
    return rc, frames, reached


def validate(case, part, route):
    """-> (reached, summary dict) of `aahost route` on the route file."""
    argv = [AAHOST, 'route', rel(section(RESIDENT)), rel(section(part)), str(case), rel(route)]
    rc, lines = run(argv)
    info = {'rc': rc, 'frames': '?', 'steps': '?', 'taken': '?', 'skipped': '?',
            'penalties': '?', 'reached': False, 'skips': []}
    for ln in lines:
        m = FRAMES.match(ln)
        if m:
            info['frames'] = m.group(1)
        m = RESULT.match(ln)
        if m:
            info['steps'], info['taken'], info['skipped'], info['penalties'] = m.group(2, 3, 4, 5)
            info['reached'] = 'closing card reached' in m.group(7)
        if 'SKIPPED' in ln:
            info['skips'].append(ln)
    with open(route + '.out', 'w', newline='\n') as f:
        f.write('\n'.join(lines) + '\n')
    return info['reached'] and rc == 0, info


def main(argv):
    want_full = '--full' in argv
    no_validate = '--no-validate' in argv
    if not os.path.exists(AAHOST):
        print('aa_route_gen: no aahost (make -f Makefile.host builds it)', file=sys.stderr)
        return 1
    ensure_sections()
    os.makedirs(ROUTE_DIR, exist_ok=True)
    cases = []
    for case, part in CASES:
        log = os.path.join(ROUTE_DIR, f'case{case}.log')
        rc, frames, reached = walk(case, part, log)
        if rc != 0 or not reached:
            print(f'aa_route_gen: case {case}: the walk did not reach the closing card '
                  f'(rc {rc}, {frames} frames)', file=sys.stderr)
            return 1
        lines = parse(log)
        sweep = full(lines)
        pruned = prune(lines)
        pruned_path = os.path.join(ROUTE_DIR, f'case{case}.pruned.route')
        full_path = os.path.join(ROUTE_DIR, f'case{case}.full.route')
        route_path = os.path.join(ROUTE_DIR, f'case{case}.route')
        write_route(pruned_path, pruned, f'case {case}, pruned')
        write_route(full_path, sweep, f'case {case}, the whole sweep')
        chosen, steps, is_pruned = pruned_path, pruned, 1
        info = {'frames': frames, 'taken': '?', 'skipped': '?', 'penalties': '?', 'skips': []}
        if want_full:
            chosen, steps, is_pruned = full_path, sweep, 0
        if not no_validate:
            ok, info = validate(case, part, chosen)
            print(f'aa_route_gen: case {case}: {"pruned" if is_pruned else "full"} route '
                  f'{len(steps)} steps: {"reached" if ok else "NOT reached"} in {info["frames"]} '
                  f'frames, {info["taken"]} taken, {info["skipped"]} skipped, '
                  f'{info["penalties"]} penalties')
            for s in info['skips'][:12]:
                print('   ' + s)
            if not ok and is_pruned:
                chosen, steps, is_pruned = full_path, sweep, 0
                ok, info = validate(case, part, chosen)
                print(f'aa_route_gen: case {case}: falling back to the whole sweep, '
                      f'{len(steps)} steps: {"reached" if ok else "NOT reached"} in '
                      f'{info["frames"]} frames, {info["taken"]} taken, {info["skipped"]} '
                      f'skipped, {info["penalties"]} penalties')
                if not ok:
                    print(f'aa_route_gen: case {case}: no route reaches the closing card',
                          file=sys.stderr)
                    return 1
        with open(chosen) as src, open(route_path, 'w', newline='\n') as dst:
            dst.write(src.read())
        cases.append((case, part, steps, is_pruned, info))

    stamp = 'DO NOT' + ' COMMIT:'
    out = [
        f'// {stamp} generated from the user\'s ROM by tools/aa_route_gen.py.',
        '',
        '#ifndef __AA_ROUTE_GEN_H__',
        '#define __AA_ROUTE_GEN_H__',
        '',
        '#include "aa_route.h"',
        '',
        '// The route player\'s steps (src/aa_route.h), one table a case: the',
        '// host walker\'s sweep of the case pruned to what moved the story, or',
        '// the whole sweep where the pruned route did not reach the closing',
        '// card on the host. Each table was replayed on the host by',
        '// `aahost route` before it was written here.',
        '',
        '#define AA_ROUTE_CASES 4',
        '',
    ]
    for case, part, steps, is_pruned, info in cases:
        out.append(f'// Case {case} (from part {part}): {"pruned" if is_pruned else "the whole sweep"}, '
                   f'{len(steps)} steps; replayed in {info["frames"]} frames, '
                   f'{info["taken"]} taken, {info["skipped"]} skipped, '
                   f'{info["penalties"]} penalties.')
        out.append(f'static const AaRouteStep aa_route_case{case}_steps[{max(len(steps), 1)}] = {{')
        for ln in steps:
            k, sec, room, a, key, b, x, y = ln.row()
            out.append(f'\t{{ {k}u, {sec}u, {room}u, {a}u, {key}u, {b}u, {x}, {y} }},')
        if not steps:
            out.append('\t{ 0u, 0u, 0u, 0u, 0u, 0u, 0, 0 },')
        out.append('};')
        out.append('')
    out.append('static const AaRouteCase aa_route_cases[AA_ROUTE_CASES] = {')
    for case, part, steps, is_pruned, info in cases:
        out.append(f'\t{{ aa_route_case{case}_steps, {len(steps)}u, {is_pruned}u, {part}u }},')
    out += ['};', '', '#endif', '']
    os.makedirs(os.path.dirname(OUT), exist_ok=True)
    with open(OUT, 'w', encoding='utf-8', newline='\n') as fh:
        fh.write('\n'.join(out))
    total = sum(len(c[2]) for c in cases)
    print(f'aa_route_gen: {total} steps over {len(cases)} cases -> {os.path.relpath(OUT, REPO)}')
    return 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
