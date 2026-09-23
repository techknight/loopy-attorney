#!/usr/bin/env python3
# Loopy Attorney
# Copyright (C) 2026 Derek Quenneville
# SPDX-License-Identifier: GPL-2.0-or-later
"""The title's and the episode select's words, from the resident section.

    python3 tools/aa_title_gen.py            # writes src/aa_gen/aa_title_gen.h
    python3 tools/aa_title_gen.py --check    # verify without writing

On the DS the episode select's plates are art ("The First Turnabout" ...,
`notes\\docs\\title.md`) and the touch screen's own script context shows
the resident messages beside them: 0x82 "Select an episode.", 0x87
"Load failed.", and 0x88 + part, each part's title card ("The First
Turnabout / Day 1 - Trial"). The port has no second screen; the status
strip carries the words (D12, D18), in the game's font. This takes them
from the script, so nothing of the game's text is in the repository:

  * the four cases' names: the first line of message 0x88 + part for the
    parts the episode select starts, {0, 1, 5, 0x0B} (0x0204BA44);
  * the select's prompt, message 0x82's text.

Every character is one the strip can draw (the font's letters, digits,
space and a few marks); anything else refuses the build.
"""
import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.dirname(HERE)
sys.path.insert(0, HERE)

import aa_script                  # noqa: E402
from aa_mes import Script         # noqa: E402
from aa_rom import Rom, RomError  # noqa: E402

OUT = os.path.join(REPO, 'src', 'aa_gen', 'aa_title_gen.h')
RESIDENT = 36
PART_TITLE = 0x88                 # + part: the part's title card
SELECT_PROMPT = 0x82              # "Select an episode."
EPISODE_PARTS = (0, 1, 5, 0x0B)   # the episode select's table, 0x0204BA44
DRAWABLE = set('ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789 .,-!?\'')


def plain(msg):
    """-> the message's text lines, the opcodes dropped."""
    t = aa_script.message_text(msg)
    out, depth = [], 0
    for ch in t:
        if ch == '{':
            depth += 1
        elif ch == '}':
            depth -= 1
        elif depth == 0:
            out.append(ch)
    return [ln.strip() for ln in ''.join(out).split('\n') if ln.strip()]


def main(argv):
    check = argv == ['--check']
    if argv and not check:
        print(__doc__.strip().split('\n\n')[1], file=sys.stderr)
        return 2
    try:
        rom = Rom.open()
        script = Script(rom.file('/mes_all.bin'))
    except RomError as e:
        print(f'aa_title_gen: {e}', file=sys.stderr)
        return 1
    msgs, _ = script.section(RESIDENT)
    names = []
    for part in EPISODE_PARTS:
        lines = plain(msgs[PART_TITLE - 0x80 + part])
        if not lines:
            print(f'aa_title_gen: part {part} has no title', file=sys.stderr)
            return 1
        names.append(lines[0])
    prompt = ' '.join(plain(msgs[SELECT_PROMPT - 0x80]))
    for s in names + [prompt]:
        bad = set(s) - DRAWABLE
        if bad:
            print(f'aa_title_gen: {s!r} has characters the strip cannot draw: {sorted(bad)}',
                  file=sys.stderr)
            return 1

    stamp = 'DO NOT' + ' COMMIT:'
    h = [f'// {stamp} generated from the user\'s ROM by tools/aa_title_gen.py.', '',
         '#ifndef __AA_TITLE_GEN_H__', '#define __AA_TITLE_GEN_H__', '',
         '// The four cases\' names (resident message 0x88 + part, its first',
         '// line) and the episode select\'s prompt (message 0x82).',
         '#define AA_EPISODES 4u',
         'static const char *const aa_episode_name[AA_EPISODES] = {']
    for s in names:
        h.append(f'\t"{s}",')
    h += ['};', f'static const char aa_episode_prompt[] = "{prompt}";', '',
          '#endif', '']
    text = '\n'.join(h)
    if check:
        print(f'aa_title_gen: {len(names)} names and the prompt check')
        return 0
    os.makedirs(os.path.dirname(OUT), exist_ok=True)
    with open(OUT, 'w', newline='\n') as f:
        f.write(text)
    print(f'aa_title_gen: wrote {os.path.relpath(OUT, REPO)}')
    return 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
