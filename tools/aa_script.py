#!/usr/bin/env python3
# Loopy Attorney
# Copyright (C) 2026 Derek Quenneville
# SPDX-License-Identifier: GPL-2.0-or-later
"""The script's byte code: opcode lengths, a linear decoder, and a census
of what each section uses.

A message is a stream of 16-bit tokens (the interpreter is sub_020249E8): a
token of 0x80 or more is a text character, one below 0x80 an opcode whose
arguments are the 16-bit words after it.  The interpreter has no length
table -- each handler steps the script pointer itself -- so WORDS below was
read out of the 105 handlers (tools/aa_ops.py for the straight-line ones,
the rest by hand; each is checked again when its handler is transcribed
for the port).

    python3 tools/aa_script.py --check     # do the lengths hold?
    python3 tools/aa_script.py --census    # what each section uses
    python3 tools/aa_script.py --glyphs    # the characters cases 1-4 type

--check decodes every message of every section from its first token to its
last and tests the result against the game's own data: every label in a
section's table (message number << 16 | byte offset; the far jumps 35, 36,
78, 7A go through them) must land on a token boundary, as must every near
jump of opcode 35, and none of the opcodes whose handlers are empty stubs
may appear.  A wrong length desynchronises the decode and fails these.

Decoding is linear: it does not follow jumps, it reads each message end to
end, which is what a census wants (every reference, reachable or not).
"""
import collections
import sys

from aa_mes import Script
from aa_rom import Rom, RomError

# Words per opcode, the opcode included.
WORDS = {}
for _n, _ops in {
    1: '00 01 02 07 11 14 16 1F 21 24 2B 2D 2E 40 41 49 4C '
       '60 61 62 63 64 66 67 68 6A 6C 6D 6E 70 71 72 73 7C 7D 7E 7F',
    2: '03 04 0A 0B 0C 0E 10 13 17 18 1B 1C 1D 20 25 26 28 29 2C 30 36 38 '
       '39 3C 3D 3E 42 43 44 46 4A 4E 5D 6F 78 7A',
    3: '05 06 08 0F 19 22 23 27 2F 31 32 35 37 3B 47 48 4B 4D 55 65 69 74 '
       '76 77 7B',
    4: '09 12 1E 2A 3A 5C 5F 6B',
    5: '1A 75',
    6: '33',
}.items():
    for _op in _ops.split():
        WORDS[int(_op, 16)] = _n

# Handlers that never step the pointer: the script stops there until
# something else moves it (0D goes to the message numbered at context
# +0x4C).  Taken as one word; --check says whether that holds.
HALTS = {0x0D, 0x15, 0x34, 0x3F, 0x45, 0x79}
# Handlers that are empty: unused opcodes.
STUBS = set(range(0x4F, 0x55)) | set(range(0x56, 0x5C)) | {0x5E}
for _op in HALTS | STUBS:
    WORDS[_op] = 1
assert sorted(WORDS) == list(range(0x80)), 'an opcode has no length'

LABEL_OFFSET_MASK = 0xFFFF      # the low half; the game masks with a constant
FAR_JUMPS = {0x36: 0, 0x78: 0, 0x7A: 0}     # opcode -> index of the label arg


def decode(msg):
    """-> ([(offset, opcode, [args])], {boundaries}, characters, overrun).
    overrun: an opcode's arguments ran past the message's end."""
    n = len(msg) // 2
    words = [msg[2 * i] | (msg[2 * i + 1] << 8) for i in range(n)]
    ops, bounds, chars, overrun = [], set(), 0, False
    i = 0
    while i < n:
        bounds.add(2 * i)
        t = words[i]
        if t >= 0x80:
            chars += 1
            i += 1
            continue
        size = WORDS[t]
        if i + size > n:
            overrun = True
            break
        ops.append((2 * i, t, words[i + 1:i + size]))
        i += size
    bounds.add(2 * n)
    return ops, bounds, chars, overrun


def check(script):
    bad = 0
    labels = near = 0
    stubs = collections.Counter()
    overruns = []
    for s in range(script.sections):
        msgs, specials = script.section(s)
        order = sorted(msgs)
        dec = {i: decode(msgs[i]) for i in order}
        for i in order:
            ops, bounds, _chars, overrun = dec[i]
            if overrun:
                overruns.append((s, i))
            for off, op, args in ops:
                if op in STUBS:
                    stubs[op] += 1
                if op == 0x35 and not args[0] & 0x80:
                    near += 1
                    if (args[1] & ~1) not in bounds:
                        bad += 1
                        print(f'section {s} message {i} +{off:#x}: near jump '
                              f'to {args[1] & ~1:#x} is not a token boundary')
        for idx, w in specials.items():
            labels += 1
            m, off = w >> 16, w & LABEL_OFFSET_MASK
            if m not in dec:
                bad += 1
                print(f'section {s} label {idx}: message {m} does not exist')
            elif off not in dec[m][1]:
                bad += 1
                print(f'section {s} label {idx}: message {m} +{off:#x} is '
                      f'not a token boundary')
    print(f'{labels} labels and {near} near jumps checked: {bad} off a token '
          f'boundary; stub opcodes seen: {dict(stubs) if stubs else "none"}')
    # Messages lie back to back and the interpreter knows nothing of their
    # ends, so a message may finish in the middle of an opcode and run on
    # into the next (section 33, message 70 does: its closing opcode 22
    # takes its second argument from message 71's first word).  Reported,
    # not counted as a fault.
    for s, i in overruns:
        print(f'  section {s} message {i} runs on into the next message')
    return bad == 0 and not stubs


def census(script):
    total = collections.Counter()
    for s in range(script.sections):
        msgs, _ = script.section(s)
        used = collections.Counter()
        pictures, slots, chars_ids, music, effects = set(), set(), set(), set(), set()
        objects = set()
        text = 0
        for i in sorted(msgs):
            ops, _b, chars, _o = decode(msgs[i])
            text += chars
            for _off, op, a in ops:
                used[op] += 1
                if op in (0x1B, 0x55):
                    pictures.add(a[0])
                elif op == 0x1E:
                    chars_ids.add(a[0] & 0xFF)
                    slots.update(a[1:3])
                elif op == 0x2F and a[1]:
                    # an object by animation ID (sub_020221AC, through the
                    # pointer at 0x02022334); a[1] == 0 removes it
                    objects.add(a[0])
                elif op == 0x05 and a[0] != 0xFF:
                    # sub_020254E4(fade frames, track): 0xFF is no track
                    # (it brings faded-out or paused music back)
                    music.add(a[0])
                elif op == 0x06 and a[1] & 1:
                    # flag bit 0 set plays the effect (sub_020258F4);
                    # clear stops it by ID (sub_0205ECD8)
                    effects.add(a[0])
        total.update(used)
        ds = sorted(op for op in used if op >= 0x65)
        print(f'section {s:2d}: {len(msgs):3d} messages, {text:6d} characters, '
              f'{len(pictures):3d} pictures, {len(chars_ids):2d} characters '
              f'({len(slots):3d} slots), {len(objects):2d} objects, '
              f'{len(music):2d} music, '
              f'{len(effects):3d} effects; opcodes >= 65: '
              + (' '.join(f'{op:02X}x{used[op]}' for op in ds) or '-'))
    print('opcode use over all sections:')
    print('  ' + ' '.join(f'{op:02X}:{n}' for op, n in sorted(total.items())))
    print('  never used: ' + ' '.join(f'{op:02X}' for op in range(0x80)
                                       if op not in total))


def glyphs(script, sections):
    """-> Counter of glyph numbers (token - 0x80) typed by those sections."""
    used = collections.Counter()
    for s in sections:
        msgs, _ = script.section(s)
        for i in msgs:
            msg = msgs[i]
            n = len(msg) // 2
            k = 0
            while k < n:
                t = msg[2 * k] | (msg[2 * k + 1] << 8)
                if t >= 0x80:
                    used[t - 0x80] += 1
                    k += 1
                elif k + WORDS[t] > n:
                    break               # the one message that ends mid-opcode
                else:
                    k += WORDS[t]
    return used


# What each glyph draws.  The font is ordered 0-9, A-Z, a-z and then
# punctuation, so the three runs are arithmetic; the rest were read off the
# text they spell (docs/text.md), and the few still unknown print as [XX] so
# that nothing is quietly wrong.
GLYPH_SPACE = 0xFF
PUNCTUATION = {
    0x3E: '!', 0x3F: '?', 0xE1: '.', 0xE5: '(', 0xE6: ')', 0xEC: '<',
    0xED: ':', 0xEF: ',', 0xF1: '/', 0xF2: '*', 0xF3: "'", 0xF5: '>',
    0xF7: '%', 0xFC: '&', 0x102: '"', 0x103: '"', 0x104: '$', 0x105: '#',
    0x100: '-',         # the stammers: "I-I've gotta..."
    0x101: '"',
    0x10A: 'e',        # an e-acute; the port has no accent to give it
    0x10C: ';',
}


def glyph_text(glyph):
    """-> the character glyph `glyph` draws, or None when it is unknown."""
    if glyph <= 9:
        return chr(ord('0') + glyph)
    if 0x0A <= glyph <= 0x23:
        return chr(ord('A') + glyph - 0x0A)
    if 0x24 <= glyph <= 0x3D:
        return chr(ord('a') + glyph - 0x24)
    if glyph == GLYPH_SPACE:
        return ' '
    return PUNCTUATION.get(glyph)


def message_text(msg):
    """-> the message as text, with every opcode shown in braces."""
    n = len(msg) // 2
    out = []
    i = 0
    while i < n:
        t = msg[2 * i] | (msg[2 * i + 1] << 8)
        if t >= 0x80:
            c = glyph_text(t - 0x80)
            out.append(c if c is not None else f'[{t - 0x80:02X}]')
            i += 1
            continue
        size = WORDS[t]
        if i + size > n:
            out.append('{overrun}')
            break
        args = ' '.join(f'{msg[2 * k] | (msg[2 * k + 1] << 8):04X}'
                        for k in range(i + 1, i + size))
        if t == 0x01:
            out.append('\n')
        elif t in (0x02, 0x07, 0x2D):
            out.append('{wait}')
        else:
            out.append('{%02X%s}' % (t, ' ' + args if args else ''))
        i += size
    return ''.join(out)


def text(script, section, only=None):
    msgs, _ = script.section(section)
    for i in sorted(msgs):
        if only is not None and i != only:
            continue
        print(f'--- section {section} message {i + 0x80:#x}')
        for line in message_text(msgs[i]).split('\\n'):
            print('  ' + line)
    return 0


def main(argv):
    if argv[:1] == ['--text'] and len(argv) in (2, 3):
        try:
            script = Script(Rom.open().file('/mes_all.bin'))
        except RomError as e:
            print(f'aa_script: {e}', file=sys.stderr)
            return 1
        return text(script, int(argv[1], 0),
                    int(argv[2], 0) - 0x80 if len(argv) == 3 else None)
    if argv not in (['--check'], ['--census'], ['--glyphs']):
        print('usage: aa_script.py --check | --census | --glyphs'
              ' | --text SECTION [MESSAGE]', file=sys.stderr)
        return 2
    try:
        script = Script(Rom.open().file('/mes_all.bin'))
    except RomError as e:
        print(f'aa_script: {e}', file=sys.stderr)
        return 1
    if argv == ['--check']:
        return 0 if check(script) else 1
    if argv == ['--glyphs']:
        used = glyphs(script, range(0, 17))     # cases 1-4: sections 0-16
        high = sorted(g for g in used if g >= 0x100)
        print(f'{len(used)} distinct glyphs, {sum(used.values())} characters; '
              f'{len(high)} at 0x100 or above: '
              + ' '.join(f'{g:#x}' for g in high))
        return 0
    census(script)
    return 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
