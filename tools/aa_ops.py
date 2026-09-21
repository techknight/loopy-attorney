#!/usr/bin/env python3
# Loopy Attorney
# Copyright (C) 2026 Derek Quenneville
# SPDX-License-Identifier: GPL-2.0-or-later
"""The script interpreter's opcode table, and a first reading of each
opcode's length, from the user's ROM and the Ghidra export of its ARM9.

The script is a stream of 16-bit tokens (sub_020249E8): a token of 0x80 or
more is a text character; one below 0x80 is an opcode, dispatched through
the 128-entry table at OPCODE_TABLE.  A handler reads its arguments as the
16-bit words after the opcode and advances the script pointer itself --
`context[3] += 2 * (1 + arguments)` -- so the amounts a handler adds to
context[3] say how long its opcodes are.

    python3 tools/aa_ops.py            # the table, one line per opcode

For each opcode: its handler, how many opcodes share that handler, and what
the handler adds to the script pointer.  A handler may advance in steps (2,
read an argument, 2 more), so in straight-line code the length is the sum
of the steps.  Where the handler branches, the steps are listed instead and
it has to be read: the length may depend on the path, the opcode or an
argument.  No advance at all means the handler jumps, ends the message, or
leaves the pointer for a later frame.
This is a reading aid: the interpreter proper cites each handler it
re-implements.

Needs build/decomp/arm9/all.c (tools/ghidra/import.ps1).
"""
import collections
import os
import re
import struct
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.dirname(HERE)
sys.path.insert(0, HERE)

from aa_facts import facts                # noqa: E402
from aa_rom import Rom, RomError          # noqa: E402

# OPCODE_TABLE (tools/aa_facts.py) is sub_020249E8's literal pool.
OPCODES = 0x80

HEAD = re.compile(r'^// ---- (\S+) @ ([0-9A-F]{8}) \((\d+) bytes\)')
# The ways the decompiler writes "script pointer += N".  The pointer is the
# context's word 3 (offset 0xc); what it looks like depends on the type the
# decompiler gave the context parameter and the pointer:
#   param_1[3] = param_1[3] + 4;
#   *(int *)(param_1 + 0xc) = *(int *)(param_1 + 0xc) + 4;
#   *(short **)(param_1 + 0xc) = *(short **)(param_1 + 0xc) + 1;   (2 bytes)
#   param_1[3] = (uint)((ushort *)param_1[3] + 1);                  (2 bytes)
#   piVar3 = (int *)(param_1 + 0xc); ... *piVar3 = *piVar3 + 2;
# N may be negative ("+ -2": a handler stepping back to re-run next frame).
NUM = r'(-?(?:0x[0-9a-f]+|\d+))'
SIZES = {'char': 1, 'byte': 1, 'undefined1': 1, 'short': 2, 'ushort': 2,
         'undefined2': 2, 'int': 4, 'uint': 4, 'undefined4': 4}
FORMS = [
    (re.compile(r'param_1\[3\] = param_1\[3\] \+ ' + NUM + r';'), None),
    (re.compile(r'\*\(int \*\)\(param_1 \+ 0xc\) = '
                r'\*\(int \*\)\(param_1 \+ 0xc\) \+ ' + NUM + r';'), None),
    (re.compile(r'\*\((\w+) \*\*\)\(param_1 \+ 0xc\) = '
                r'\*\(\1 \*\*\)\(param_1 \+ 0xc\) \+ ' + NUM + r';'), 'typed'),
    (re.compile(r'param_1\[3\] = \(uint\)\(\((\w+) \*\)param_1\[3\] \+ '
                + NUM + r'\);'), 'typed'),
]
ALIAS = re.compile(r'(\w+) = \(int \*\)\(param_1 \+ 0xc\);')
# Any assignment to the pointer at all, to catch a form not listed above.
WRITE = re.compile(r'(?:param_1\[3\]|\*\(\w+ \**\)\(param_1 \+ 0xc\)) = ')


def advance(line, aliases):
    """-> bytes this line adds to the script pointer, 0 if it does not
    touch it, or None if it writes the pointer in a way not understood
    (a jump, or a form this tool does not know)."""
    for rx, kind in FORMS:
        m = rx.search(line)
        if m:
            if kind == 'typed':
                if m.group(1) not in SIZES:
                    return None
                return SIZES[m.group(1)] * int(m.group(2), 0)
            return int(m.group(1), 0)
    for name in aliases:
        m = re.search(r'\*' + name + r' = \*' + name + r' \+ ' + NUM + r';', line)
        if m:
            return int(m.group(1), 0)
        if re.search(r'\*' + name + r' = ', line):
            return None
    if WRITE.search(line):
        return None
    return 0


def handlers(rom):
    arm9 = rom.arm9()
    at = facts(rom)['OPCODE_TABLE'] - rom.arm9_base
    return list(struct.unpack_from(f'<{OPCODES}I', arm9, at))


def load_export():
    path = os.path.join(REPO, 'build', 'decomp', 'arm9', 'all.c')
    funcs = {}
    cur = None
    with open(path, encoding='utf-8', errors='replace') as fh:
        for line in fh:
            m = HEAD.match(line)
            if m:
                cur = int(m.group(2), 16)
                funcs[cur] = [m.group(1), []]
            elif cur is not None:
                funcs[cur][1].append(line)
    return {a: (name, ''.join(body)) for a, (name, body) in funcs.items()}


def report(rom):
    table = handlers(rom)
    funcs = load_export()
    shared = collections.Counter(table)
    lines = []
    tally = collections.Counter()
    for op, h in enumerate(table):
        if h not in funcs:
            lines.append(f'{op:02X}  {h:08X}  (not in the export)')
            tally['missing'] += 1
            continue
        name, body = funcs[h]
        # An advance at the function's own indentation (two spaces) happens
        # on every path; one nested deeper happens on some.
        always, sometimes, unknown = [], [], 0
        aliases = set(ALIAS.findall(body))
        for line in body.splitlines():
            step = advance(line, aliases)
            if step is None:
                unknown += 1
            elif step:
                depth = len(line) - len(line.lstrip(' '))
                (always if depth == 2 else sometimes).append(step)
        loops = re.search(r'\b(?:while|do|for|goto)\b', body)
        if unknown:
            kind = (f'read it: {unknown} other write(s) to the pointer '
                    f'(a jump?); always {sum(always)}'
                    + (', on some paths ' + ', '.join(str(s) for s in sometimes)
                       if sometimes else ''))
            key = 'several'
        elif not always and not sometimes:
            kind, key = 'no advance', 'none'
        elif not sometimes and not loops:
            total = sum(always)
            kind = f'length {total // 2} words ({total // 2 - 1} args)'
            key = 'one'
        else:
            kind = (f'read it: always {sum(always)}, on some paths '
                    + ', '.join(str(s) for s in sometimes)
                    + (' (loops)' if loops else ''))
            key = 'several'
        tally[key] += 1
        size = len(body.splitlines())
        lines.append(f'{op:02X}  {h:08X}  x{shared[h]:<2d} {size:4d} lines  {kind}')
    head = (f'opcode table at {facts(rom)["OPCODE_TABLE"]:#010x}: '
            f'{len(set(table))} handlers; '
            f'straight-line with a length {tally["one"]}, branching '
            f'{tally["several"]}, no advance {tally["none"]}, missing '
            f'{tally["missing"]}')
    return '\n'.join([head] + lines)


def main(argv):
    try:
        print(report(Rom.open()))
    except RomError as e:
        print(f'aa_ops: {e}', file=sys.stderr)
        return 1
    except FileNotFoundError as e:
        print(f'aa_ops: {e.filename} is missing; run tools/ghidra/import.ps1',
              file=sys.stderr)
        return 1
    return 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
