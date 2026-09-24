#!/usr/bin/env python3
# Loopy Attorney
# Copyright (C) 2026 Derek Quenneville
# SPDX-License-Identifier: GPL-2.0-or-later
"""Bake the investigation's per-section room code.

    python3 tools/aa_section_gen.py            # writes src/aa_gen/aa_section_gen.h
    python3 tools/aa_section_gen.py --check    # verify without writing
    python3 tools/aa_section_gen.py --dump     # print every tree, for reading

Game state 4 runs two per-section routines (notes\\docs\\frame.md): **B**,
"enter a room" (table 0x020B444C, from `[0]` and `[5]`), and **C**, once
a frame (table 0x020B44D8). Together they are the whole of what makes
one investigation different from another, and they are **code**: eight
B routines of 1.1 to 2.4 KB, each a switch on the room and then, per
room, a tree of story-flag tests choosing the first-visit message, the
character standing there, the music, and **which hotspot table to
install** -- a room's hotspots change with the story, which is why
`tools/aa_spot_gen.py` keys tables by address and not by room.

Their vocabulary is tiny, and that is what makes them bakeable rather
than transcribed by hand:

    sub_0201A144(group, n)         test a flag
    sub_0201A170(group, n, v)      set one
    sub_02028878(msg, flag)        set `flag`, go to `msg`, slide the
                                   window in (kind 3), stop the music
    sub_0202884C(msg, flag)        the same without the music stop
    sub_02025874(track)            start the music
    sub_020288A8(who, talk, idle)  put the character up (two sites
                                   inline it: the same five stores)
    sub_02022328(id)               make an object by animation ID
    sub_02007498(src, 0x020CE888, n)   install a hotspot table
    sub_0200744C(-1, 0x020CE888, 0x280) clear the hotspot list

This walks each routine's ARM code **symbolically**: registers are
tracked, the room is given, and at every flag test the walk forks --
once with the flag set, once clear -- so what comes out is each room's
decision tree, with the calls as its leaves. Anything outside the forty
instruction forms these routines use, any call not in the list above,
any store to an address the port does not model, **refuses the build**
rather than guessing: a routine that grew a new trick would fail here,
not run wrong on the console.

The trees are emitted as a small bytecode that `src/aa_section.c`
interprets, citing the same routines. Sections 17 and up are the fifth
case's and are not walked (DIFFERENCES.md, Content).

The output is derived from the user's ROM: it goes under src/aa_gen/,
which is never committed, and carries the stamp the commit guard refuses.
"""
import os
import struct
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.dirname(HERE)
sys.path.insert(0, HERE)

import aa_room_gen
from aa_facts import facts                          # noqa: E402
import aa_spot_gen                          # noqa: E402
from aa_rom import Rom, RomError            # noqa: E402

OUT = os.path.join(REPO, 'src', 'aa_gen', 'aa_section_gen.h')

# Set for the image by bind() from tools/aa_facts.py: ROOM_B_TABLE,
# ROOM_C_TABLE, FN_STUB, RAM_GLOBALS, RAM_SPOT_LIST, RAM_INVEST (the
# investigation's 0x18-byte block) and the FN_ routines below.
B_TABLE = C_TABLE = STUB = GLOBALS = SPOT_LIST = INVEST = None
ANIM_TALK = ANIM_IDLE = None
SPOT_LIST_SIZE = 0x280
ROOM_BYTE = 0x68
MAX_STEPS = 4000

# The routines the walk knows by address (USA: sub_0201A144 flag,
# sub_0201A170 setflag, sub_02028878 msg, sub_0202884C msgq, sub_02025874
# music, sub_020288A8 char, sub_02022328 object, sub_02007498 copy,
# sub_0200744C fill, sub_0202252C charat, sub_0203640C nop).
CALL_NAMES = {
    'FN_FLAG': 'flag', 'FN_SETFLAG': 'setflag', 'FN_MSG': 'msg', 'FN_MSGQ': 'msgq',
    'FN_MUSIC': 'music', 'FN_CHAR': 'char', 'FN_OBJECT': 'object',
    'FN_COPY': 'copy', 'FN_FILL': 'fill', 'FN_CHARAT': 'charat', 'FN_NOP': 'nop',
}
CALLS = {}


def bind(rom):
    """The addresses above, for the image `rom` is (tools/aa_facts.py)."""
    global B_TABLE, C_TABLE, STUB, GLOBALS, SPOT_LIST, INVEST, ANIM_TALK, ANIM_IDLE
    f = facts(rom)
    B_TABLE, C_TABLE, STUB = f['ROOM_B_TABLE'], f['ROOM_C_TABLE'], f['FN_STUB']
    GLOBALS, SPOT_LIST, INVEST = f['RAM_GLOBALS'], f['RAM_SPOT_LIST'], f['RAM_INVEST']
    ANIM_TALK, ANIM_IDLE = GLOBALS + 0x6C, GLOBALS + 0x6E
    CALLS.clear()
    CALLS.update({f[k]: v for k, v in CALL_NAMES.items()})

# The bytecode (src/aa_section.h says the same in C).
OP_END, OP_TEST, OP_CLEAR, OP_SPOTS, OP_MSG, OP_MSGQ = 0, 1, 2, 3, 4, 5
OP_MUSIC, OP_CHAR, OP_OBJECT, OP_SETFLAG = 6, 7, 8, 9


class Refuse(Exception):
    pass


def word(arm9, base, at):
    return struct.unpack_from('<I', arm9, at - base)[0]


class Walk:
    """One symbolic walk of a routine from `entry` with the room known."""

    def __init__(self, arm9, base, room, md):
        self.arm9, self.base, self.room, self.md = arm9, base, room, md
        self.cache = {}

    def insn(self, pc):
        if pc not in self.cache:
            raw = self.arm9[pc - self.base:pc - self.base + 4]
            got = list(self.md.disasm(raw, pc))
            if not got:
                raise Refuse(f'{pc:#010x}: undecodable instruction')
            self.cache[pc] = got[0]
        return self.cache[pc]

    def run(self, pc, regs, slot, known, cmp_):
        """-> a list of actions, the last of which may be a fork."""
        out = []
        steps = 0
        while True:
            steps += 1
            if steps > MAX_STEPS:
                raise Refuse(f'{pc:#010x}: no return after {MAX_STEPS} steps')
            ins = self.insn(pc)
            m, op = ins.mnemonic, ins.op_str
            cond = None
            for suffix in ('eq', 'ne', 'ls', 'pl'):
                if m.endswith(suffix) and m not in ('mvn',):
                    base_m = m[:-2]
                    if base_m in ('b', 'bx', 'add', 'ldm', 'pop', 'mov'):
                        cond, m = suffix, base_m
                    break

            def take(c):
                if c is None:
                    return True
                if c == 'pl':
                    raise Refuse(f'{pc:#010x}: pl outside the switch')
                if cmp_ is None:
                    raise Refuse(f'{pc:#010x}: {ins.mnemonic} with no compare')
                v, imm = cmp_
                if c == 'eq':
                    return v == imm
                if c == 'ne':
                    return v != imm
                if c == 'ls':
                    return v <= imm
                raise Refuse(f'{pc:#010x}: condition {c}')

            if m in ('push', 'pop', 'stmdb', 'ldm', 'sub', 'add') and (
                    m not in ('add',) or op.startswith('sp')):
                if m in ('pop', 'ldm') and cond and take(cond):
                    pass                    # the return that follows decides
                pc += 4
                continue
            if m == 'bx':
                if op != 'lr':
                    raise Refuse(f'{pc:#010x}: bx {op}')
                if take(cond):
                    return out
                pc += 4
                continue
            if m == 'mov':
                if cond:
                    raise Refuse(f'{pc:#010x}: conditional mov')
                rd, src = [s.strip() for s in op.split(',')]
                regs[rd] = int(src[1:], 0) if src.startswith('#') else regs.get(src)
                pc += 4
                continue
            if m == 'mvn':
                rd, src = [s.strip() for s in op.split(',')]
                regs[rd] = (~int(src[1:], 0)) & 0xFFFFFFFF
                pc += 4
                continue
            if m == 'ldr':
                rd, rest = [s.strip() for s in op.split(',', 1)]
                if rest.startswith('[pc, #'):
                    off = int(rest[len('[pc, #'):-1], 0)
                    regs[rd] = word(self.arm9, self.base, pc + 8 + off)
                elif rest == '[sp]':
                    regs[rd] = slot
                else:
                    raise Refuse(f'{pc:#010x}: ldr {op}')
                pc += 4
                continue
            if m == 'str':
                rs, rest = [s.strip() for s in op.split(',', 1)]
                if rest != '[sp]':
                    raise Refuse(f'{pc:#010x}: str {op}')
                slot = regs.get(rs)
                pc += 4
                continue
            if m == 'ldrb':
                rd, rest = [s.strip() for s in op.split(',', 1)]
                rb, off = rest[1:-1].split(', #')
                if regs.get(rb) == GLOBALS and int(off, 0) == ROOM_BYTE:
                    regs[rd] = self.room
                else:
                    raise Refuse(f'{pc:#010x}: ldrb {op} (base {regs.get(rb)})')
                pc += 4
                continue
            if m in ('strh', 'strb'):
                rs, rest = [s.strip() for s in op.split(',', 1)]
                rb, off = rest[1:-1].split(', #')
                at = regs.get(rb)
                if not isinstance(at, int):
                    raise Refuse(f'{pc:#010x}: {m} {op}: base unknown')
                out.append(('store', at + int(off, 0), regs.get(rs)))
                pc += 4
                continue
            if m == 'cmp':
                rd, src = [s.strip() for s in op.split(',')]
                if rd != 'r0' or not src.startswith('#'):
                    raise Refuse(f'{pc:#010x}: cmp {op}')
                if not isinstance(regs.get('r0'), int):
                    raise Refuse(f'{pc:#010x}: cmp on an unknown r0')
                cmp_ = (regs['r0'], int(src[1:], 0))
                pc += 4
                continue
            if m == 'b':
                target = int(op[1:], 0)
                if take(cond):
                    pc = target
                else:
                    pc += 4
                continue
            if m == 'add' and op.startswith('pc, pc,'):
                # `addls pc, pc, r0, lsl #2`: the room switch.
                if cond != 'ls' or cmp_ is None:
                    raise Refuse(f'{pc:#010x}: {ins.mnemonic} {op}')
                if take('ls'):
                    pc = pc + 8 + regs['r0'] * 4
                else:
                    pc += 4
                continue
            if m == 'bl':
                target = int(op[1:], 0)
                name = CALLS.get(target)
                if name is None:
                    raise Refuse(f'{pc:#010x}: bl {target:#010x} is not in the list')
                a = [regs.get(r) for r in ('r0', 'r1', 'r2', 'r3')]
                for r in ('r1', 'r2', 'r3', 'ip'):
                    regs[r] = None
                regs['r0'] = None
                if name == 'flag':
                    key = (a[0], a[1])
                    if None in key:
                        raise Refuse(f'{pc:#010x}: flag test with unknown args')
                    if key in known:
                        regs['r0'] = known[key]
                    else:
                        yes = dict(known)
                        yes[key] = 1
                        no = dict(known)
                        no[key] = 0
                        r_yes = dict(regs)
                        r_yes['r0'] = 1
                        r_no = dict(regs)
                        r_no['r0'] = 0
                        then = self.run(pc + 4, r_yes, slot, yes, cmp_)
                        other = self.run(pc + 4, r_no, slot, no, cmp_)
                        out.append(('test', key[0], key[1], then, other))
                        return out
                elif name == 'nop':
                    pass
                else:
                    out.append((name,) + tuple(a))
                pc += 4
                continue
            raise Refuse(f'{pc:#010x}: {ins.mnemonic} {op}')


def fold(actions, tables):
    """Turn the walk's raw actions into bytecode actions, checking each
    against what the port models. The two inlined character placements
    are five stores and a call; they fold to one CHAR."""
    out = []
    i = 0
    while i < len(actions):
        a = actions[i]
        kind = a[0]
        if kind == 'test':
            out.append(('test', a[1], a[2], fold(a[3], tables),
                        fold(a[4], tables)))
            i += 1
            continue
        if kind == 'fill':
            if a[1:4] != (0xFFFFFFFF, SPOT_LIST, SPOT_LIST_SIZE):
                raise Refuse(f'fill {a[1:]}: not the hotspot list')
            out.append(('clear',))
        elif kind == 'copy':
            if a[2] != SPOT_LIST:
                raise Refuse(f'copy to {a[2]:#010x}: not the hotspot list')
            if (a[1], a[3]) not in tables:
                raise Refuse(f'hotspot table {a[1]:#010x} x {a[3]:#x} is '
                             'not one aa_spot_gen.py found')
            out.append(('spots', tables[(a[1], a[3])]))
        elif kind in ('msg', 'msgq'):
            if a[1] is None or a[2] is None or a[1] > 0xFFFF or a[2] > 0xFF:
                raise Refuse(f'{kind} {a[1:]}')
            out.append((kind, a[1], a[2]))
        elif kind == 'music':
            if a[1] is None or a[1] > 0xFF:
                raise Refuse(f'music {a[1:]}')
            out.append(('music', a[1]))
        elif kind == 'char':
            if None in a[1:4]:
                raise Refuse(f'char {a[1:]}')
            out.append(('char', a[1], a[2], a[3]))
        elif kind == 'object':
            out.append(('object', a[1]))
        elif kind == 'setflag':
            if None in a[1:4] or a[3] not in (0, 1):
                raise Refuse(f'setflag {a[1:]}')
            out.append(('setflag', a[1], a[2], a[3]))
        elif kind == 'store':
            # sub_020288A8 inlined: anim_talk, anim_idle, the call,
            # character_shown. Exactly that shape or nothing.
            want = actions[i:i + 4]
            ok = (len(want) == 4
                  and want[0][:2] == ('store', ANIM_TALK)
                  and want[1][:2] == ('store', ANIM_IDLE)
                  and want[2][0] == 'charat' and want[2][2] == 0
                  and want[2][4] == 0 and want[2][3] == want[0][2] == want[1][2]
                  and want[3] == ('store', INVEST + 5, 1))
            if not ok:
                raise Refuse(f'stores at {a[1]:#010x}: not the inlined '
                             'character placement')
            out.append(('char', want[2][1], want[0][2], want[1][2]))
            i += 4
            continue
        elif kind == 'charat':
            raise Refuse(f'charat {a[1:]} outside the inlined placement')
        else:
            raise Refuse(f'action {kind}')
        i += 1
    return out


def encode(tree, code):
    for a in tree:
        k = a[0]
        if k == 'test':
            then = []
            encode(a[3], then)
            then.append(OP_END)
            code += [OP_TEST, a[1], a[2], len(then) & 0xFF, len(then) >> 8]
            code += then
            encode(a[4], code)
        elif k == 'clear':
            code.append(OP_CLEAR)
        elif k == 'spots':
            code += [OP_SPOTS, a[1] & 0xFF, a[1] >> 8]
        elif k in ('msg', 'msgq'):
            code += [OP_MSG if k == 'msg' else OP_MSGQ, a[1] & 0xFF,
                     a[1] >> 8, a[2]]
        elif k == 'music':
            code += [OP_MUSIC, a[1]]
        elif k == 'char':
            code += [OP_CHAR, a[1] & 0xFF, a[1] >> 8, a[2] & 0xFF, a[2] >> 8,
                     a[3] & 0xFF, a[3] >> 8]
        elif k == 'object':
            code += [OP_OBJECT, a[1]]
        elif k == 'setflag':
            code += [OP_SETFLAG, a[1], a[2], a[3]]
        else:
            raise Refuse(f'encode {k}')


def show(tree, depth=0):
    pad = '    ' * depth
    for a in tree:
        if a[0] == 'test':
            print(f'{pad}if flag({a[1]}, {a[2]:#x}):')
            show(a[3], depth + 1)
            print(f'{pad}else:')
            show(a[4], depth + 1)
        else:
            print(pad + ' '.join(
                f'{x:#x}' if isinstance(x, int) else str(x) for x in a))


def walk_all(rom):
    """-> (trees, tables): trees[(section, room)] = (enter, frame)."""
    from capstone import Cs, CS_ARCH_ARM, CS_MODE_ARM
    bind(rom)
    arm9, base = rom.arm9(), rom.arm9_base
    md = Cs(CS_ARCH_ARM, CS_MODE_ARM)
    tables = {(t.at, t.size): i for i, t in enumerate(aa_spot_gen.tables(rom))}
    rooms = aa_room_gen.rooms_per_section(rom)
    trees = {}
    used = set()
    for sec in sorted(aa_room_gen.SCOPE):
        count = rooms.get(sec, 0)
        if not count:
            raise Refuse(f'section {sec} has no room table')
        b = word(arm9, base, B_TABLE + 4 * sec)
        c = word(arm9, base, C_TABLE + 4 * sec)
        for room in range(count):
            enter = frame = None
            for kind, entry in (('enter', b), ('frame', c)):
                if entry == STUB:
                    continue
                w = Walk(arm9, base, room, md)
                regs = {'r0': GLOBALS}
                try:
                    raw = w.run(entry, regs, None, {}, None)
                    tree = fold(raw, tables)
                except Refuse as e:
                    raise Refuse(f'section {sec} room {room} {kind} '
                                 f'({entry:#010x}): {e}')
                for t in flatten(tree):
                    if t[0] == 'spots':
                        used.add(t[1])
                if kind == 'enter':
                    enter = tree
                else:
                    frame = tree
            trees[(sec, room)] = (enter, frame)
    unused = set(tables.values()) - used
    if unused:
        raise Refuse('hotspot tables no room installs: '
                     + ', '.join(f'{i}' for i in sorted(unused)))
    return trees, tables


def flatten(tree):
    for a in tree:
        if a[0] == 'test':
            yield from flatten(a[3])
            yield from flatten(a[4])
        else:
            yield a


PARTS = 0x20


def part_states(rom):
    """The byte a part starts the next section's game state with, from the
    table game state 10's sub-state 5 indexes by the part (0x02027198)."""
    at = facts(rom)['PART_STATE_TABLE'] - rom.arm9_base
    data = rom.arm9()[at:at + PARTS]
    if len(data) != PARTS or any(b not in (3, 4) for b in data):
        raise Refuse('the part-state table is not 3s and 4s')
    return list(data)


def emit(trees, parts):
    code = []
    index = []
    for (sec, room), (enter, frame) in sorted(trees.items()):
        e_at = f_at = 0xFFFF
        if enter is not None:
            e_at = len(code)
            encode(enter, code)
            code.append(OP_END)
        if frame is not None:
            f_at = len(code)
            encode(frame, code)
            code.append(OP_END)
        index.append((sec, room, e_at, f_at))
    if len(code) >= 0xFFFF:
        raise Refuse('bytecode over 64 KB')
    stamp = 'DO NOT' + ' COMMIT:'
    lines = [
        f"// {stamp} generated from the user's ROM by tools/aa_section_gen.py.",
        '',
        '#ifndef __AA_SECTION_GEN_H__',
        '#define __AA_SECTION_GEN_H__',
        '',
        '#include <stdint.h>',
        '',
        "// The investigation's per-section room code, as decision trees",
        '// (tools/aa_section_gen.py; src/aa_section.h has the opcodes).',
        f'#define AA_SECTION_ROOMS {len(index)}u',
        f'#define AA_SECTION_CODE {len(code)}u',
        '#define AA_SECTION_NONE 0xFFFFu',
        '',
        'typedef struct AaSectionRoom {',
        '\tuint8_t section, room;',
        '\tuint16_t enter;                 // B: "enter a room", or AA_SECTION_NONE',
        '\tuint16_t frame;                 // C: once a frame, or AA_SECTION_NONE',
        '} AaSectionRoom;',
        '',
        f'static const AaSectionRoom aa_section_room[{len(index)}] = {{',
    ]
    for sec, room, e, f in index:
        lines.append(f'\t{{ {sec}u, {room}u, {e}u, {f}u }},')
    lines += ['};', '', f'static const uint8_t aa_section_code[{len(code)}] = {{']
    for i in range(0, len(code), 16):
        lines.append('\t' + ', '.join(f'{b}' for b in code[i:i + 16]) + ',')
    lines += ['};', '',
              "// The game state each part begins in -- 3 the dialogue, 4 the",
              "// investigation -- which game state 10's sub-state 5 (0x02027198)",
              "// writes whole into globals + 8 after a part's ending.",
              f'#define AA_PARTS {len(parts)}u',
              f'static const uint8_t aa_part_state[{len(parts)}] = {{']
    for i in range(0, len(parts), 16):
        lines.append('\t' + ', '.join(f'{b}' for b in parts[i:i + 16]) + ',')
    lines += ['};', '', '#endif', '']
    return '\n'.join(lines)


def main(argv):
    check = '--check' in argv
    dump = '--dump' in argv
    try:
        rom = Rom.open()
    except RomError as e:
        print(f'aa_section_gen: {e}', file=sys.stderr)
        return 1
    try:
        trees, tables = walk_all(rom)
        text = emit(trees, part_states(rom))
    except Refuse as e:
        print(f'aa_section_gen: REFUSED: {e}', file=sys.stderr)
        return 1
    if dump:
        for (sec, room), (enter, frame) in sorted(trees.items()):
            print(f'== section {sec} room {room}: enter')
            show(enter or [])
            if frame:
                print(f'== section {sec} room {room}: frame')
                show(frame)
        return 0
    leaves = sum(1 for t in trees.values() for k in t if k
                 for _ in flatten(k))
    if not check:
        os.makedirs(os.path.dirname(OUT), exist_ok=True)
        with open(OUT, 'w', encoding='utf-8', newline='\n') as fh:
            fh.write(text)
    print(f'{OUT}: {len(trees)} rooms in {len(aa_room_gen.SCOPE)} sections, '
          f'{leaves} actions, {len(tables)} hotspot tables all installed '
          f'somewhere{" (check only)" if check else ""}')
    return 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
