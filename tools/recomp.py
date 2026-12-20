#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 Tommy McLeroy. Part of cps2recomp.
# Modified for s16recomp, 2026-12-20: taken from cps2recomp (see cpu/COMMIT); the generated files' header names s16recomp;
# --interpret
"""Translates the game's 68000 program to C++.

  recomp.py --program work/<id>/program.bin --entries work/<id>/entries.txt --out work/<id>/gen

The program is the deciphered ROM (the port writes it: --dump-program). Starting from the reset vector and
the addresses in the entries file (places the game was seen to reach by computed jumps, interrupts and
returns; the port adds to it with --record-entries), every instruction that can be reached by fixed branches
and calls is decoded. The instructions are cut into blocks (a block starts wherever control can arrive) and
the blocks gathered into routines: a call's target starts one, and it takes in what its branches reach.
Each routine becomes a C++ function (runtime/native.h says how they are written).

Output: native_NNN.cpp (the routines), native_decl.h, native_table.cpp (which block is in which routine).
"""

import argparse
import os
import re
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import guess as guesser  # noqa: E402
import m68k  # noqa: E402


def path_list(value):
    """A list of paths as build.mk joins them, with ':' (on Windows the native Python's os.pathsep is ';', so take both).
    A drive's colon, one letter at a path's start (F:/Dev, F:\\Dev), is not a separator; any other ':' is, so macOS and
    Linux paths, absolute ones too (/opt/a:/opt/b), split as os.pathsep splits them."""
    paths, path = [], ""
    for ch in value or "":
        if ch == ";" or (ch == ":" and not (len(path) == 1 and path.isalpha())):
            paths.append(path)
            path = ""
        else:
            path += ch
    paths.append(path)
    return paths


ROUTINE_BLOCKS = 600      # a routine takes in at most this many blocks
FILE_LINES = 12000        # about this many lines to a generated file


def find_tables(mem, insns, limit):
    """Jump tables the compiler's switch idiom leaves: 'move.w T(pc,dN.w),dM' followed by 'jmp T(pc,dM.w)' (or
    'jsr', a call by the table), the table of 16-bit offsets from T. The table runs up to the first place it sends to."""
    found = []
    for addr, insn in insns.items():
        if not (insn.flow == "jump" and insn.text.startswith("jmp $") or insn.flow == "calli" and insn.text.startswith("jsr $")) \
                or "(pc," not in insn.text:
            continue
        base = int(insn.text[5:insn.text.index("(")], 16)
        targets = []
        at = base
        end = limit
        while at + 2 <= end and len(targets) < 512:
            offset = (mem[at] << 8) | mem[at + 1]
            target = base + m68k.sext16(offset)
            if target & 1 or target < base or target >= limit or target - base > 0x4000:
                break
            targets.append(target)
            end = min(end, target)
            at += 2
        # (one entry is a table too when it sends to just after itself)
        if len(targets) >= 2 or targets == [base + 2]:
            found += targets
    return found


def discover(mem, entries, limit, tables=True, stop=()):
    """Decodes everything reachable. Returns (insns by address, block starts, call targets). Nothing is followed into
    the places in `stop` (but for the entries)."""
    insns = {}
    starts = set()
    calls = set()
    work = []
    stop = set(stop) - set(entries)

    def start(addr):
        if addr < limit and not addr & 1 and addr not in starts and addr not in stop:
            starts.add(addr)
            work.append(addr)

    for e in entries:
        start(e)
    seen_tables = set()
    while True:
        while work:
            addr = work.pop()
            while addr not in insns:  # (until it runs into code already decoded)
                insn = insns[addr] = m68k.decode(mem, addr)
                nxt = addr + insn.length
                if insn.flow in ("next", "cond", "dbcc"):
                    if insn.flow != "next":
                        start(insn.target)
                    if nxt >= limit:
                        start(nxt)
                        break
                    addr = nxt
                    continue
                if insn.flow == "branch":
                    start(insn.target)
                elif insn.flow == "call":
                    start(insn.target)
                    if insn.target < limit:
                        calls.add(insn.target)
                    start(nxt)
                elif insn.flow in ("calli", "end"):
                    start(nxt)
                break
        if not tables:
            break
        fresh = [t for t in find_tables(mem, insns, limit) if t not in seen_tables]
        if not fresh:
            break
        for t in fresh:
            seen_tables.add(t)
            start(t)
    return insns, starts, calls


class Block:
    def __init__(self, addr):
        self.addr = addr
        self.insns = []
        self.end = addr
        self.succ = []       # blocks control goes to within a routine (branches, running on, after a call)
        self.routine = None


def make_blocks(insns, starts):
    blocks = {}
    for s in sorted(starts):
        if s not in insns:
            continue
        block = Block(s)
        addr = s
        while True:
            insn = insns[addr]
            block.insns.append(insn)
            nxt = addr + insn.length
            block.end = nxt
            if insn.flow in ("cond", "dbcc"):
                block.succ.append(insn.target)
            if insn.flow in ("next", "cond", "dbcc"):
                if nxt in starts or nxt not in insns:
                    block.succ.append(nxt)
                    break
                addr = nxt
                continue
            if insn.flow == "branch":
                block.succ.append(insn.target)
            elif insn.flow in ("call", "calli", "end"):
                block.succ.append(nxt)
            break
        blocks[s] = block
    return blocks


def make_routines(blocks, first, rest):
    """Each block goes to one routine. first: the addresses that start routines whatever reaches them (call
    targets); rest: the other places control arrives, which start one only if no routine took them in."""
    routines = []
    pending = list(first) + list(rest)
    done = set()
    for head in first:
        if head in blocks:
            blocks[head].routine = head
    i = 0
    while i < len(pending):
        head = pending[i]
        i += 1
        if head not in blocks or head in done:
            continue
        done.add(head)
        if blocks[head].routine is None:
            blocks[head].routine = head
        elif blocks[head].routine != head:
            continue
        members = [head]
        work = [head]
        while work:
            block = blocks[work.pop()]
            for s in block.succ:
                target = blocks.get(s)
                if target is None or target.routine is not None:
                    continue
                if len(members) >= ROUTINE_BLOCKS:
                    # (too big: what is left starts a routine of its own)
                    target.routine = s
                    pending.append(s)
                    continue
                target.routine = head
                members.append(s)
                work.append(s)
        routines.append((head, sorted(members)))
    return routines


def liveness(block, patches=()):
    """For each instruction of the block, whether the flags it sets are wanted. At the block's end and at
    every way out of it all flags are (the state must be whole wherever the routine can be left)."""
    live = m68k.ALL
    wanted = [True] * len(block.insns)
    for n in range(len(block.insns) - 1, -1, -1):
        insn = block.insns[n]
        if insn.flow != "next" or insn.interp:
            live = m68k.ALL
        wanted[n] = bool(insn.defs & live)
        live = (live & ~insn.kills) | insn.uses
        if insn.interp or insn.addr in patches:
            live = m68k.ALL  # (the interpreter goes on from here: at once, or with a patched set)
    return wanted



def directly(insn, mem, nxt):
    """C++ for the few instructions the translator has no emitter for but that need no interpreter: traps,
    the return from an exception, a constant moved to the status register. None for any other."""
    if not insn.interp or insn.text == "?":
        return None
    op = (mem[insn.addr] << 8) | mem[insn.addr + 1]
    # (rte and move to sr are privileged: in user mode the interpreter takes the privilege violation)
    if op == 0x4E73:  # rte
        return ["if (!c.supervisor) {", "    c.Interpret(0x%Xu);" % insn.addr, "    return;", "}",
                "c.ReturnFromException();", "c.cycles += 20;"]
    if op & 0xFFF0 == 0x4E40:  # trap #n
        return ["c.Trap(%d, 0x%Xu);" % (op & 15, nxt), "c.cycles += 38;"]
    if op == 0x46FC:  # move #value,sr
        value = (mem[insn.addr + 2] << 8) | mem[insn.addr + 3]
        # (the 68000 fetches its next word again after a change of SR: a wait more, M68K's MOVE to SR)
        return ["if (!c.supervisor) {", "    c.Interpret(0x%Xu);" % insn.addr, "    return;", "}",
                "c.pc = 0x%Xu;" % nxt, "c.MoveToSR(0x%04X);" % value, "c.cycles += 16 + c.busWait;"]
    return None

def emit_routine(out, head, members, blocks, mem, hooks=(), watches=(), sound_bus=False, patches=(), moved=False, version=None):
    """moved: the game has a set whose code is this moved (the routine finds its block by ENTRY). version: (s16recomp)
    (program, delta, decode) of such a set that has this routine `delta` on: the same routine written with that set's
    numbers, everything else decided by the translated program's instructions (for the comparison that makes K(n))"""
    vmem, delta, vdecode = version if version else (mem, 0, None)

    def own(insn):
        """The instruction the set has where the translated program has insn"""
        return vdecode(insn.addr + delta) if version else insn

    def A(addr):
        return addr + delta

    def label(addr):
        return "L_%06X" % addr

    def inside(addr):
        return addr in blocks and blocks[addr].routine == head

    def go(addr, there=None):
        """Control to the block at addr (the translated program's; there: the set's)"""
        there = A(addr) if there is None else there
        if inside(addr):
            return "GOTO(%s, 0x%Xu);" % (label(addr), there)
        return "LEAVE(0x%Xu);" % there

    out.append("void fn_%06X(M68K &c) {" % head)
    out.append("    switch (%s) {" % ("ENTRY(c)" if moved else "c.pc"))
    for addr in members:
        out.append("    case 0x%X: goto %s;" % (addr, label(addr)))
    if moved:
        out.append("    default: NOT_HERE(0x%Xu);" % head)
    else:
        out.append("    default: cps2recomp::native::NotHere(c, 0x%Xu);" % head)
    out.append("    }")
    for index, addr in enumerate(members):
        block = blocks[addr]
        out.append("    BLOCK(%s, 0x%Xu)" % (label(addr), A(addr)))
        if addr in hooks:
            out.append("    HOOK(0x%Xu)" % A(addr))
        # (the board's bus waits, when the machine counts them: one a word of each instruction, as the interpreter's
        # fetches have them, and a word more where a one-word instruction goes elsewhere, as the 68000 then fetches
        # two words there (M68K::RefillWait); added up over the instructions that run on, and charged before one that
        # may go elsewhere, and at the block's end; the instructions left to the interpreter count their own)
        fetched = 0
        wanted = liveness(block, patches)
        ended = False
        for n, insn in enumerate(block.insns):
            nxt = insn.addr + insn.length
            mine = own(insn)
            words = " ".join("%04X" % ((mem[a] << 8) | mem[a + 1]) for a in range(insn.addr, nxt, 2))
            out.append("    // %06X: %-22s %s" % (insn.addr, insn.text, words))
            if insn.addr in patches:
                if fetched:
                    out.append("    c.cycles += c.busWait * %du;" % fetched)
                    fetched = 0
                out.append("    PATCHED(0x%Xu)" % A(insn.addr))
            if insn.addr in watches and not insn.interp:
                out.append("    WATCH(0x%Xu)" % insn.addr)  # (one the interpreter does tells it itself)
            lines = [] if insn.interp else mine.emit(wanted[n])
            if sound_bus and any(re.search(r"\b[RW](8|16|32)\(c,", line) for line in lines):
                # (the QSound's shared memory and a CPS-2's object RAM answer by when they are asked: the time the
                # instruction starts at, as the interpreter has it, M68K::accessAt)
                if fetched:
                    out.append("    c.cycles += c.busWait * %du;" % fetched)
                    fetched = 0
                out.append("    c.accessAt = c.cycles;")
            if not (insn.interp and not directly(mine, vmem, A(nxt))):
                jumps = insn.flow in ("branch", "call", "jump", "calli", "return")
                fetched += insn.length // 2 + (1 if jumps and insn.length == 2 else 0)
            if fetched and (insn.flow != "next" or insn.interp):
                out.append("    c.cycles += c.busWait * %du;" % fetched)
                fetched = 0
            if insn.interp:
                # (the block ends here either way, as it does for the interpreter)
                direct = directly(mine, vmem, A(nxt))
                if direct:
                    out.extend("    " + line for line in direct)
                    if insn.length == 2:  # (a trap or rte: the refetch where it goes, as the interpreter has it, M68K::RefillWait)
                        out.append("    c.cycles += c.busWait;")
                else:
                    out.append("    c.Interpret(0x%Xu);" % A(insn.addr))
                if insn.flow in ("stop", "end"):
                    out.append("    return;")
                    ended = True
                else:
                    out.append("    if (c.pc != 0x%Xu) {" % A(nxt))
                    out.append("        return;")
                    out.append("    }")
                continue
            if insn.flow == "cond":
                out.append("    if (%s) {" % insn.cond)
                out.append("        c.cycles += %d;" % insn.taken)
                if insn.length == 2:
                    out.append("        c.cycles += c.busWait;")
                out.append("        %s" % go(insn.target, mine.target))
                out.append("    }")
                out.append("    c.cycles += %d;" % insn.not_taken)
                continue
            if insn.flow == "dbcc":
                r = insn.reg
                out.append("    if (%s) {" % insn.cond)
                out.append("        c.cycles += 12;")
                out.append("    } else {")
                out.append("        const uint32_t count = (c.d[%d] - 1) & 0xFFFF;" % r)
                out.append("        Set16(c.d[%d], count);" % r)
                out.append("        if (count != 0xFFFF) {")
                out.append("            c.cycles += 10;")
                out.append("            %s" % go(insn.target, mine.target))
                out.append("        }")
                # (the count run out: the 68000 reads a word more, its prefetch again, 14(3/0): a wait more)
                out.append("        c.cycles += 14 + c.busWait;")
                out.append("    }")
                continue
            out.append("    {")
            for line in lines:
                out.append("        " + line)
            if insn.flow == "branch":
                out.append("        %s" % go(insn.target, mine.target))
                ended = True
            elif insn.flow == "call":
                target = blocks.get(insn.target)
                if target is None:
                    out.append("        LEAVE(0x%Xu);" % mine.target)
                elif inside(nxt):
                    out.append("        CALL(fn_%06X, 0x%Xu, %s, 0x%Xu);" % (target.routine, mine.target, label(nxt), A(nxt)))
                else:
                    out.append("        CALL_AWAY(fn_%06X, 0x%Xu);" % (target.routine, mine.target))
                ended = True
            elif insn.flow in ("jump", "calli", "return"):
                out.append("        LEAVE(to);")
                ended = True
            out.append("    }")
        if fetched:
            out.append("    c.cycles += c.busWait * %du;" % fetched)
        if not ended:
            nxt = block.end
            following = members[index + 1] if index + 1 < len(members) else None
            if nxt == following and inside(nxt):
                out.append("    FALL(0x%Xu);" % A(nxt))
            else:
                out.append("    %s" % go(nxt))
    out.append("}")
    out.append("")


# (s16recomp) A number in a line of C++ written for an instruction (not one inside a name: R16, fn_001234, L_001234)
NUMBER = re.compile(r"(?<![\w.])(?:0x[0-9A-Fa-f]+|\d+)u?(?![\w.])")


def number_value(token):
    token = token.rstrip("u")
    return int(token, 16) if token.lower().startswith("0x") else int(token)


def find_moved(mem, other, routines, blocks):
    """(s16recomp) Where another set has each translated routine: {head: delta} for those it has whole, `delta` on (the same
    instructions, but for the numbers in them), with no two of them on the same place of its program"""
    by_word = {}
    for p in range(0, len(other) - 1, 2):
        by_word.setdefault(other[p:p + 2], []).append(p)
    decoded = {}

    def vdecode(a):
        if a not in decoded:
            decoded[a] = m68k.decode(other, a)
        return decoded[a]

    taken = bytearray(len(other) + 16)
    found = {}
    last = 0
    for head, members in routines:
        insns = [i for b in members for i in blocks[b].insns]
        if any(i.text == "?" for i in insns):
            continue
        words = [(i.addr, mem[i.addr:i.addr + 2]) for i in insns]
        tried = sorted(by_word.get(mem[head:head + 2], ()), key=lambda p: abs(p - head - last))
        for p in tried:
            d = p - head
            if any(other[a + d:a + d + 2] != w for a, w in words):
                continue
            if any(a + d < 0 or a + d + i.length > len(other) or taken[a + d] for a, i in ((i.addr, i) for i in insns)):
                continue
            ok = True
            for b in members:
                for i in blocks[b].insns:
                    v = vdecode(i.addr + d)
                    if (v.length != i.length or v.flow != i.flow or v.interp != i.interp
                            or other[i.addr + d:i.addr + d + i.length] != mem[i.addr:i.addr + i.length] and i.interp
                            and not directly(i, mem, i.addr + i.length)):
                        ok = False
                    elif i.target is not None and i.target in blocks and blocks[i.target].routine == head \
                            and v.target != i.target + d:
                        ok = False
                    if not ok:
                        break
                if not ok:
                    break
            if not ok:
                continue
            found[head] = d
            last = d
            for i in insns:
                for x in range(i.length):
                    taken[i.addr + d + x] = 1
            break
    return found, vdecode


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--program", required=True)
    ap.add_argument("--entries", default=None)
    ap.add_argument("--out", required=True)
    ap.add_argument("--limit", default=None, help="the end of the code (hex); default: the whole program")
    ap.add_argument("--no-tables", action="store_true", help="do not look for jump tables")
    ap.add_argument("--guess", default=None,
                    help="also translate code found by looking at the program (guess.py); the guesses are kept in this file")
    ap.add_argument("--data", default=None, help="the program as data (the port writes it beside the program)")
    ap.add_argument("--list", default=None, help="write the disassembly of everything decoded here")
    ap.add_argument("--hook-sources", default=None,
                    help="the game's sources (folders, with %s between): translated code stops by for a hook wherever they say "
                         "AddHook(0x...) or AddRewrite(0x...)" % os.pathsep)
    ap.add_argument("--hooks", default=None,
                    help="more places translated code stops by for a hook (files of them, hex, one a line, with %s between)" % os.pathsep)
    ap.add_argument("--watches", default=None,
                    help="instructions with a watch (lift.h, AddWatch): told before they run, with no block started there "
                         "(files of them, hex, one a line, with %s between)" % os.pathsep)
    ap.add_argument("--patches", default=None,
                    help="instructions another set of the game has changed (game.cfg's patched_at): with that set, the interpreter "
                         "does the block from there on; no block is started there (files of them, as --watches)")
    ap.add_argument("--other-programs", nargs="*", default=[],
                    help="(s16recomp) the programs of the game's other sets (game.cfg's other_set), as --program is: each translated "
                         "instruction whose bytes differ in one of them is patched, as with --patches")
    ap.add_argument("--places", default=None,
                    help="for sources shared with another game: the list of where the places they name as At(0x...) are in "
                         "this one (a game's family.h: {0x..., 0x...} pairs)")
    ap.add_argument("--interpret", default=None,
                    help="instructions left to the interpreter, which keeps the PC as it goes: one that reads an address "
                         "nothing answers, whose open bus is the next instruction's word (files of them, as --watches)")
    ap.add_argument("--sound-bus", action="store_true",
                    help="keep the time each instruction that reads or writes memory starts at (a QSound's shared memory and a CPS-2's "
                         "object RAM answer by when they are asked)")
    args = ap.parse_args()

    mem = open(args.program, "rb").read()
    limit = int(args.limit, 16) if args.limit else len(mem)
    reset = int.from_bytes(mem[4:8], "big")
    entries = [reset]
    if args.entries and os.path.exists(args.entries):
        for line in open(args.entries):
            line = line.split("#")[0].strip()
            if line:
                entries.append(int(line, 16))
    hooks = set()
    folders = [d for d in path_list(args.hook_sources) if d and os.path.isdir(d)]
    if folders:
        # AddHook(0x1234, ...), AddRewrite(kName, ...) or HookAt(0x1234), with "kName = 0x1234" somewhere in the sources;
        # a place may be At(0x1234): where that place of the game the sources were written for is in this one
        places = {}
        if args.places and os.path.exists(args.places):
            # (the list is between the lines "places: begin" and "places: end"; none: the sources' own game)
            text = open(args.places).read()
            if "places: begin" in text and "places: end" in text:
                text = text.split("places: begin", 1)[1].split("places: end", 1)[0]
                places = {int(a, 16): int(b, 16) for a, b in
                          re.findall(r"\{\s*0x([0-9A-Fa-f]+),\s*0x([0-9A-Fa-f]+)\s*\}", text)}

        def at(wrapped, value):
            if not wrapped or not places:
                return value
            if value not in places:
                sys.exit("recomp: the sources name At(0x%06X), and %s does not say where that is" % (value, args.places))
            return places[value]
        texts = [open(os.path.join(d, name)).read() for d in folders for name in sorted(os.listdir(d))
                 if name.endswith((".cpp", ".h"))]
        names = {}
        if args.places and os.path.exists(args.places):
            # (a game's family.h may name places of its own, written as they are: hooks the sources make there)
            names.update((n, int(v, 0)) for n, v in
                         re.findall(r"\b(k\w+)\s*=\s*(0x[0-9A-Fa-f]+|\d+)\b", open(args.places).read()))
        for text in texts:
            names.update((n, at(w, int(v, 16))) for n, w, v in
                         re.findall(r"\b(k\w+)\s*=\s*(?:\w+::)?(At\(\s*)?0x([0-9A-Fa-f]+)", text))
        for text in texts:
            for wrapped, where in re.findall(r"(?:Add(?:Hook|Rewrite)|HookAt)\(\s*(?:HookAt\(\s*)?(?:\w+::)?(At\(\s*)?(0x[0-9A-Fa-f]+|k\w+)",
                                             text):
                if where.startswith("0x"):
                    hooks.add(at(wrapped, int(where, 16)))
                elif where in names:
                    hooks.add(names[where])
                else:
                    sys.exit("recomp: the sources hook %s, and nothing says where that is" % where)
    for path in path_list(args.hooks):
        if path and os.path.exists(path):
            hooks |= {int(line, 16) for line in open(path).read().split()}
    hooks = sorted(hooks - {0})  # (0: a place the game does not have, lift.h's kNoPlace)
    watches = set()
    for path in path_list(args.watches):
        if path and os.path.exists(path):
            watches |= {int(line, 16) for line in open(path).read().split()}
    patches = set()
    for path in path_list(args.patches):
        if path and os.path.exists(path):
            patches |= {int(line, 16) for line in open(path).read().split()}
    interpret = set()
    for path in path_list(args.interpret):
        if path and os.path.exists(path):
            interpret |= {int(line, 16) for line in open(path).read().split()}
    entries += hooks  # (a hook's place is a place to translate from)
    entries = [e for e in dict.fromkeys(entries) if e < limit and not e & 1]

    insns, starts, calls = discover(mem, entries, limit, not args.no_tables)
    seen = len(insns)
    guessed = []
    if args.guess:
        # (guessing takes a minute or two, so the guesses are kept, and made again when the entries change)
        import hashlib
        key = hashlib.sha1(("%d " % limit + " ".join("%X" % e for e in sorted(entries))).encode()).hexdigest()
        lines = open(args.guess).read().split() if os.path.exists(args.guess) else []
        if lines and lines[0] == key:
            guessed = [int(v, 16) for v in lines[1:]]
        else:
            data = open(args.data, "rb").read() if args.data and os.path.exists(args.data) else mem
            code_end = max(insns) + 0x100 if insns else limit
            guessed = guesser.guess(mem, data, insns, 0x400, min(limit, code_end))
            with open(args.guess, "w") as f:
                f.write(key + "\n" + "".join("%06X\n" % g for g in guessed))
        insns, starts, calls = discover(mem, entries + guessed, limit, not args.no_tables)
    # (another set's program: what it has changed among the translated instructions; with that set, the interpreter does
    # those, as with a patched set's. Unless most of them are changed: then its code is taken as this moved, below)
    same_place, moved_sets = [], []
    for path in args.other_programs:
        if path:
            other = open(path, "rb").read()
            name = os.path.basename(path)
            set_name = name[len("program_"):-len(".bin")] if name.startswith("program_") and name.endswith(".bin") else name
            changed = {a for a, i in insns.items() if other[a:a + i.length] != mem[a:a + i.length]}
            if len(changed) <= len(insns) // 10:
                print("recomp: %s changes %d of the translated instructions" % (name, len(changed)))
                patches |= changed
                same_place.append(set_name)
            else:
                moved_sets.append((set_name, other))
    for address in sorted(interpret):
        if address in insns:
            insns[address].interp = True
        elif any(a < address < a + i.length for a, i in insns.items()):
            sys.exit("recomp: interpret %06X is inside an instruction, not at its start" % address)
    blocks = make_blocks(insns, starts)
    for address in sorted(patches):
        # (a patched set's changed instruction has to be one of the translation's, or the old one would run unseen)
        if address not in insns and any(b.addr <= address < b.end for b in blocks.values()):
            sys.exit("recomp: patched_at %06X is inside an instruction, not at its start" % address)
    # Routines start at the reset entry and at call targets; then at whatever else nothing took in
    first = [reset] + sorted(calls - {reset})
    routines = make_routines(blocks, first, [e for e in entries + guessed if e not in calls] + sorted(starts))
    leftover = [b.addr for b in blocks.values() if b.routine is None]
    assert not leftover, leftover[:8]

    # (s16recomp) The sets whose code is this moved: which routines each has whole, and where
    moved = []
    for set_name, other in moved_sets:
        found, vdecode = find_moved(mem, other, routines, blocks)
        moved.append((set_name, other, found, vdecode))
    knumbers = {}  # (the translated program's number, each moved set's) -> n of K(n)
    kvalues = []

    def routine_lines(head, members):
        lines = []
        emit_routine(lines, head, members, blocks, mem, set(hooks), watches, args.sound_bus, patches, bool(moved))
        mine = [(n, vd, found[head]) for n, (set_name, other, found, vd) in enumerate(moved) if head in found]
        if not mine:
            return lines
        theirs = {}
        for n, vd, d in mine:
            them = []
            emit_routine(them, head, members, blocks, mem, set(hooks), watches, args.sound_bus, patches, True, (moved[n][1], d, vd))
            theirs[n] = them
        # (each set's lines are the translated program's but for numbers, or the set does not have the routine after all)
        for n in list(theirs):
            them = theirs[n]
            if len(them) != len(lines) or any(NUMBER.sub("#", a) != NUMBER.sub("#", b) for a, b in zip(lines, them)
                                              if not a.lstrip().startswith("//")):
                del moved[n][2][head]
                del theirs[n]
        out = []
        for index, line in enumerate(lines):
            if line.lstrip().startswith("//") or line.lstrip().startswith("case ") or not theirs:
                out.append(line)
                continue
            tokens = NUMBER.findall(line)
            others = {n: NUMBER.findall(them[index]) for n, them in theirs.items()}
            parts = NUMBER.split(line)
            text = parts[0]
            for t, token in enumerate(tokens):
                values = tuple(number_value(others[n][t]) if n in others else None for n in range(len(moved)))
                own_value = number_value(token)
                if all(v is None or v == own_value for v in values):
                    text += token
                else:
                    key = (own_value, values)
                    if key not in knumbers:
                        knumbers[key] = len(kvalues)
                        kvalues.append(key)
                    text += "K(%d)" % knumbers[key]
                text += parts[t + 1]
            out.append(text)
        return out

    os.makedirs(args.out, exist_ok=True)
    written = set()

    def write(name, text):
        path = os.path.join(args.out, name)
        written.add(name)
        if not os.path.exists(path) or open(path).read() != text:
            with open(path, "w") as f:
                f.write(text)

    header = ['// Generated by s16recomp/tools/recomp.py from the game\'s program. Not for the repository.',
              '#include "native.h"', '#include "native_decl.h"', "",
              "using namespace cps2recomp;", "using namespace cps2recomp::native;", ""]
    files = []
    current = list(header)
    for head, members in routines:
        current += routine_lines(head, members)
        if len(current) > FILE_LINES:
            files.append(current)
            current = list(header)
    if len(current) > len(header):
        files.append(current)
    for n, lines in enumerate(files):
        write("native_%03d.cpp" % n, "\n".join(lines) + "\n")

    decl = ["// Generated by s16recomp/tools/recomp.py", "#pragma once", '#include "native.h"', ""]
    decl += ["void fn_%06X(cps2recomp::M68K &c);" % head for head, _ in routines]
    write("native_decl.h", "\n".join(decl) + "\n")

    table = ["// Generated by s16recomp/tools/recomp.py", '#include "native.h"', '#include "native_decl.h"', "",
             "namespace cps2recomp {", "", "static const NativeEntry kEntries[] = {"]
    for addr in sorted(blocks):
        table.append("    {0x%X, fn_%06X}," % (addr, blocks[addr].routine))
    table += ["};", "", "static const NativeRange kRanges[] = {"]
    for addr in sorted(blocks):
        table.append("    {0x%X, 0x%X}," % (addr, blocks[addr].end))
    table += ["};", "", "static const uint32_t kHooks[] = {" + "".join("0x%X, " % h for h in hooks) + "0};", ""]
    if moved or same_place:
        # (s16recomp) the numbers of K(n): the translated program's, and each moved set's (its own where it has the routine)
        def numbers(name, which):
            row = ["static const uint32_t %s[] = {" % name]
            values = [own if which is None or v[which] is None else v[which] for own, v in kvalues] or [0]
            for at in range(0, len(values), 8):
                row.append("    " + " ".join("0x%Xu," % v for v in values[at:at + 8]))
            return row + ["};", ""]
        table += numbers("kNumbers", None)
        sets = []
        for n, (set_name, other, found, vd) in enumerate(moved):
            table += numbers("kNumbers%d" % n, n)
            table += ["static const NativeShift kShifts%d[] = {" % n]
            table += ["    {0x%X, %d}," % (head, d) for head, d in sorted(found.items())] + ["};", ""]
            sets.append('    {"%s", kNumbers%d, kShifts%d, %d},' % (set_name, n, n, len(found)))
            shared = sum(len(blocks[b].insns) for h, m in routines if h in found for b in m)
            print("recomp: %s has the translated code moved: %d of %d routines, %d of %d instructions (%d%%); %d numbers its own"
                  % (set_name, len(found), len(routines), shared, len(insns), 100 * shared // max(1, len(insns)),
                     sum(1 for own, v in kvalues if v[n] is not None and v[n] != own)))
        for set_name in same_place:
            sets.append('    {"%s", kNumbers, nullptr, 0},' % set_name)
        table += ["static const NativeSet kSets[] = {"] + sets + ["};", ""]
        table += ["const NativeCode kNativeCode = {kEntries, sizeof(kEntries) / sizeof(kEntries[0]), kRanges,",
                  "                                sizeof(kRanges) / sizeof(kRanges[0]), kHooks, %d, nullptr," % len(hooks),
                  "                                kNumbers, kSets, %d};" % len(sets), ""]
    else:
        table += ["const NativeCode kNativeCode = {kEntries, sizeof(kEntries) / sizeof(kEntries[0]), kRanges,",
                  "                                sizeof(kRanges) / sizeof(kRanges[0]), kHooks, %d};" % len(hooks), ""]
    table += ["} // namespace cps2recomp"]
    write("native_table.cpp", "\n".join(table) + "\n")

    for name in os.listdir(args.out):
        if name.startswith("native_") and name not in written:
            os.remove(os.path.join(args.out, name))

    if args.list:
        with open(args.list, "w") as f:
            for addr in sorted(insns):
                insn = insns[addr]
                mark = ">" if addr in starts else " "
                f.write("%s%06X  %s%s\n" % (mark, addr, insn.text, "   ; interpreter" if insn.interp else ""))

    count = len(insns)
    by_interp = sum(1 for i in insns.values() if i.interp and not directly(i, mem, i.addr + i.length))
    not_code = sum(1 for i in insns.values() if i.interp and i.text == "?")
    size = sum(i.length for i in insns.values())
    print("recomp: %d entries -> %d instructions (%d bytes) in %d blocks, %d routines, %d files; %d left to the interpreter%s"
          % (len(entries), count, size, len(blocks), len(routines), len(files), by_interp,
             " (%d of them not instructions: data a guess took for code)" % not_code if not_code else ""))
    if args.guess:
        print("        of those, %d instructions from %d guessed entries" % (count - seen, len(guessed)))


if __name__ == "__main__":
    main()
