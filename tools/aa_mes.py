#!/usr/bin/env python3
# Loopy Attorney
# Copyright (C) 2026 Derek Quenneville
# SPDX-License-Identifier: GPL-2.0-or-later
"""The script file, /mes_all.bin, at the container level.

One archive (tools/aa_arc.py) of 74 entries: 37 sections, each stored once
per language, language 0 at the even index and language 1 at the odd one.
The game (sub_020251E8) reads the archive's table, then always loads
section 0 and one other: entry `language + 2 * section`, where language is
1 when the byte at 0x020CEB08 + 4 is 1.  In the USA ROM the language 0
entries are empty (their headers state a size of 0), so language 1 is
English.

Entries are unpacked by the game's LZ10 routine, which ignores the type
byte (aa_codec.decode_as_game).  An unpacked section is

    u32 count, then count x u32 offsets from the section's start, then the
    messages; message i runs from offsets[i] to offsets[i + 1] (the last to
    the section's end)

What is inside a message -- the script's own byte code -- is not this
module's business.

    from aa_mes import Script
    script = Script(rom.file('/mes_all.bin'))
    script.section(1)               # -> [bytes, ...], the English messages

    python3 tools/aa_mes.py --info
    python3 tools/aa_mes.py --dump SECTION ...

--dump writes each named section, unpacked and exactly as the game holds it
in memory, to build/sections/NN.bin for the host harness to run.  That is
the game's script: build/ is never committed.
"""
import os
import struct
import sys

import aa_codec
from aa_arc import Archive, ArcError
from aa_rom import Rom, RomError

ENGLISH = 1


class MesError(Exception):
    """A malformed script file; the message says exactly what."""


class Script:
    def __init__(self, data, language=ENGLISH):
        self.arc = Archive(data, 0)
        if len(self.arc) % 2:
            raise MesError(f'{len(self.arc)} entries: not two per section')
        self.language = language
        self.sections = len(self.arc) // 2

    def raw(self, section):
        """A section, unpacked."""
        if not 0 <= section < self.sections:
            raise MesError(f'no section {section} (there are {self.sections})')
        return aa_codec.decode_as_game(
            self.arc.entry(2 * section + self.language))

    def table(self, section):
        """-> (unpacked section, its table's words)."""
        raw = self.raw(section)
        if len(raw) < 4:
            return raw, []
        count = struct.unpack_from('<I', raw, 0)[0]
        if 4 + 4 * count > len(raw):
            raise MesError(f'section {section}: a table of {count} words '
                           f'does not fit in {len(raw)} bytes')
        return raw, list(struct.unpack_from(f'<{count}I', raw, 4))

    def section(self, section):
        """-> (messages, specials).

        messages: {table index: bytes} for the entries that are offsets;
        each message runs to the next offset (the last to the section's
        end).  The offsets start where the table ends and ascend.

        specials: {table index: word} for the entries at the table's end
        that are not offsets (they exceed the section's size and look like
        two 16-bit halves, e.g. 0x00540002).  What they mean is the script
        interpreter's business and is not decided here."""
        raw, words = self.table(section)
        specials = {i: w for i, w in enumerate(words) if w > len(raw)}
        real = [(i, w) for i, w in enumerate(words) if w <= len(raw)]
        if real:
            offs = [w for _, w in real]
            if offs[0] != 4 + 4 * len(words) or any(
                    a >= b for a, b in zip(offs, offs[1:])):
                raise MesError(f'section {section}: the offsets do not start '
                               f'at the table\'s end and ascend')
            if any(i > j for (i, _), j in zip(real, sorted(specials)[:1])):
                raise MesError(f'section {section}: an offset follows a '
                               f'special entry')
        ends = [w for _, w in real[1:]] + [len(raw)]
        messages = {i: raw[w:e] for (i, w), e in zip(real, ends)}
        return messages, specials


def info(script):
    lines = [f'{script.sections} sections, language {script.language}']
    total = messages = special = 0
    for s in range(script.sections):
        msgs, specials = script.section(s)
        size = sum(len(m) for m in msgs.values())
        total += size
        messages += len(msgs)
        special += len(specials)
        packed = len(script.arc.entry(2 * s + script.language))
        note = ''
        if specials:
            words = ' '.join(f'{w:08x}' for w in list(specials.values())[:4])
            more = ' ...' if len(specials) > 4 else ''
            note = f'  + {len(specials):2d} special: {words}{more}'
        lines.append(f'  section {s:2d}: {len(msgs):4d} messages, '
                     f'{size:7d} bytes ({packed:6d} packed){note}')
    lines.append(f'  total: {messages} messages, {total} bytes of script, '
                 f'{special} special table entries')
    return '\n'.join(lines)


def dump(script, sections):
    here = os.path.dirname(os.path.abspath(__file__))
    out = os.path.join(os.path.dirname(here), 'build', 'sections')
    os.makedirs(out, exist_ok=True)
    for s in sections:
        raw = script.raw(s)
        path = os.path.join(out, f'{s:02d}.bin')
        with open(path, 'wb') as fh:
            fh.write(raw)
        print(f'{path}: {len(raw)} bytes')


def main(argv):
    if argv != ['--info'] and not (len(argv) >= 2 and argv[0] == '--dump'):
        print('usage: aa_mes.py --info | --dump SECTION ...', file=sys.stderr)
        return 2
    try:
        script = Script(Rom.open().file('/mes_all.bin'))
        if argv[0] == '--dump':
            dump(script, [int(a, 0) for a in argv[1:]])
        else:
            print(info(script))
    except (RomError, ArcError, MesError, aa_codec.CodecError) as e:
        print(f'aa_mes: {e}', file=sys.stderr)
        return 1
    return 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
