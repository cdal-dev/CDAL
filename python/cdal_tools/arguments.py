"""Reads a function's arguments out of the game's own code, to check a stored argument list on a new build.

An ID can keep resolving while the function behind it gains, loses or retypes an argument: the address is right and a
hook or a call written for the old shape crashes (docs/pitfalls/README.md, PF-037, PF-039). This module follows every
path of a function and says what the code does with the registers and stack slots the caller filled in, then does the
same in the functions that call it:

- **the function itself** gives a lower bound: a position it reads before writing is an argument;
- **its callers** give an upper bound: a position that a caller leaves as the previous call left it is not one.

Optimised code hides things (an argument nobody reads, a value only handed on to a call through a pointer), so every
answer is one of four: `same_code` (the code did not change since a build the list was reviewed on), `agrees` (the code
changed, and what it reads and what its callers pass still fit the list), `changed` (something contradicts the list),
`unproven` (the code doesn't say). `unproven` is never treated as a problem with the ID: it only means nobody can
promise the list.
"""

from __future__ import annotations

import heapq
import json
import re
import struct
from dataclasses import dataclass, field

from . import pe

INT_ARGS = ("rcx", "rdx", "r8", "r9")
XMM_ARGS = ("xmm0", "xmm1", "xmm2", "xmm3")
VOLATILE = ("rax", "rcx", "rdx", "r8", "r9", "r10", "r11", "xmm0", "xmm1", "xmm2", "xmm3", "xmm4", "xmm5")
STACK_ARG0 = 0x28            # entry RSP + 0x28 is argument 5
MAX_STACK_ARGS = 16
MAX_INSNS = 12000            # a function longer than this is not followed (its answer is "unproven")
MAX_CALLERS = 12
LEAF_BYTES = 0x1000
MAX_DEPTH = 3                # how far an argument that is only handed on is followed

# What a register or stack slot may hold, as tuples:
#   ("A", i) argument i, still where the caller put it     ("C", i) a copy of argument i
#   ("S", d) the address entry RSP + d                      ("X",)  what a call left behind, or never set
#   ("R", at) / ("F", at) the result of the call at `at`, in RAX / XMM0     ("D", bits) a value written here
# Argument i: 0-3 are the integer registers, 4.. the stack; ("f", 0-3) the XMM registers.
X = ("X",)


@dataclass
class Use:
    """What a function does with one argument."""
    bits: set[int] = field(default_factory=set)      # widths it is read or copied with
    deref: bool = False                              # used as an address
    signed: bool = False                             # sign-extended
    passed: set = field(default_factory=set)         # (callee RVA or None, position) it is handed to on purpose

    @property
    def read(self) -> bool:
        return bool(self.bits or self.deref or self.passed)


@dataclass
class Site:
    """One call, as the function that makes it sees it."""
    at: int
    target: int | None
    given: dict = field(default_factory=dict)        # position -> "set", "unset" or "through"
    stack: set[int] = field(default_factory=set)     # stack argument positions (4..) written for this call
    result_bits: set[int] = field(default_factory=set)
    result_deref: bool = False
    result_float: bool = False
    tail: bool = False


@dataclass
class Facts:
    """What the code of one function says about its arguments."""
    start: int
    uses: dict = field(default_factory=dict)         # argument -> Use
    through: dict = field(default_factory=dict)      # argument -> {(callee RVA or None)}: untouched when a call is made
    returns: set = field(default_factory=set)        # what RAX holds at each return
    returns_float: set = field(default_factory=set)
    tails: set = field(default_factory=set)          # targets of tail jumps (None: through a pointer)
    sites: dict[int, Site] = field(default_factory=dict)
    stack_writes: set[int] = field(default_factory=set)  # stack argument positions it writes to
    problems: list[str] = field(default_factory=list)

    def use(self, arg) -> Use:
        return self.uses.setdefault(arg, Use())


def _family(name: str) -> str:
    from .layout import _family as fam

    name = name.lower()
    return "xmm" + name[3:] if name[:3] in ("xmm", "ymm", "zmm") else fam(name)


class Reader:
    """Reads functions of one image. `funcs` is a pack.CodeMap (or anything with `parts`)."""

    def __init__(self, img: pe.Image, funcs=None, md=None):
        from .pack import CodeMap
        from .request import _disassembler

        self.img = img
        self.funcs = funcs if funcs is not None else CodeMap(img)
        self.md = md or _disassembler()
        if self.md is None:
            raise ImportError("capstone")
        self.md.detail = True
        self._facts: dict[int, Facts | None] = {}
        self._names: dict[int, str] = {}
        self._switches: set[int] = set()

    # --- decoding -----------------------------------------------------------------------------------------------

    def entry(self, start: int) -> int:
        """Past the entry `jmp rel32` thunks, like audit._View.entry."""
        d = self.img.data
        for _ in range(4):
            if not self.img.contains(start, 5) or d[start] != 0xE9:
                break
            target = start + 5 + struct.unpack_from("<i", d, start + 1)[0]
            if not self.img.contains(target, 1) or target == start:
                break
            start = target
        return start

    def parts(self, start: int) -> list[tuple[int, int]]:
        from .pack import _parts

        out = _parts(self.funcs, self.img, start)
        if out or self.funcs.containing(start) not in (None, start) or not self.img.contains(start, 16):
            return out
        # A leaf function that only a jump reaches: up to the padding after it, or as far as its jumps go (only what
        # the code reaches is read, so the junk the protector puts after such a body does no harm).
        end = self.img.data.find(b"\xCC\xCC", start, start + LEAF_BYTES)
        return [(start, end if end > start else min(start + LEAF_BYTES, len(self.img.data)))]

    def _reg(self, r: int) -> str:
        n = self._names.get(r)
        if n is None:
            n = self._names[r] = _family(self.md.reg_name(r) or "")
        return n

    def _table(self, insns: list, inside) -> list[int] | None:
        """The targets of `jmp reg` through a compiler switch table: `mov r32, [base + i*4 + table]` before it."""
        import capstone.x86 as x86

        for insn in reversed(insns[-12:]):
            if insn.mnemonic not in ("mov", "movsxd") or len(insn.operands) != 2:
                continue
            m = insn.operands[1]
            if m.type != x86.X86_OP_MEM or m.mem.index == 0 or m.mem.scale != 4 or m.size != 4:
                continue
            table, base = m.mem.disp, 0
            if table < 0x1000:  # base is the table itself: find its lea
                reg = m.mem.base
                for prior in reversed(insns[-24:]):
                    if prior.address < insn.address and prior.mnemonic == "lea" and prior.operands[0].reg == reg \
                            and prior.operands[1].mem.base == x86.X86_REG_RIP:
                        base = prior.address + prior.size + prior.operands[1].mem.disp
                        table += base
                        break
                else:
                    return None
            out = []
            at = table
            while len(out) < 1024 and self.img.contains(at, 4):
                t = base + struct.unpack_from("<i", self.img.data, at)[0]
                if not inside(t):
                    break
                out.append(t)
                at += 4
            return out or None
        return None

    # --- one function ------------------------------------------------------------------------------------------

    def facts(self, start: int) -> Facts | None:
        """None when `start` is not a function this can follow."""
        if start not in self._facts:
            self._facts[start] = None  # a function that reaches itself
            self._facts[start] = self._read(start)
        return self._facts[start]

    def _read(self, start: int) -> Facts | None:
        import capstone

        parts = self.parts(start)
        if not parts or sum(b - a for a, b in parts) > MAX_INSNS * 8:
            return None
        inside = lambda a: any(lo <= a < hi for lo, hi in parts)  # noqa: E731
        f = Facts(start)
        first: dict = {("r", r): frozenset({("A", i)}) for i, r in enumerate(INT_ARGS)}
        first |= {("r", r): frozenset({("A", ("f", i))}) for i, r in enumerate(XMM_ARGS)}
        first[("r", "rsp")] = frozenset({("S", 0)})
        first[("r", "rax")] = first[("r", "r10")] = first[("r", "r11")] = frozenset({X})
        first |= {("m", STACK_ARG0 + 8 * k): frozenset({("A", 4 + k)}) for k in range(MAX_STACK_ARGS)}
        first[("w",)] = frozenset()
        states: dict[int, dict] = {start: first}
        blocks: dict[int, tuple[list, list[int]]] = {}
        todo, queued = [start], {start}
        rounds = 0
        while todo:
            at = heapq.heappop(todo)  # by address: most loops settle in one pass
            queued.discard(at)
            rounds += 1
            if rounds > 20000:
                f.problems.append("too many paths")
                break
            if at not in blocks:
                blocks[at] = self._block(at, inside, f)
                if sum(len(b[0]) for b in blocks.values()) > MAX_INSNS * 3:
                    f.problems.append("too long")
                    break
            insns, nxt = blocks[at]
            state = dict(states[at])
            for i, insn in enumerate(insns):
                if i and insn.group(capstone.CS_GRP_CALL) and self._probe(insns, i):
                    continue
                self._step(insn, state, f, inside)
            last = insns[-1] if insns else None
            if last is not None and last.group(capstone.CS_GRP_CALL) and nxt and not inside(nxt[0]):
                nxt = []
            for n in nxt:
                old = states.get(n)
                if old is None:
                    states[n] = dict(state)
                else:
                    grown = False
                    for k, v in state.items():
                        o = old.get(k)
                        if o is None:
                            # nothing known on the other path: what may be there now is `v`
                            if v:
                                old[k] = v
                                grown = True
                        elif not v <= o:
                            old[k] = o | v
                            grown = True
                    if not grown:
                        continue
                if n not in queued:
                    heapq.heappush(todo, n)
                    queued.add(n)
        return f

    def _probe(self, insns: list, i: int) -> bool:
        """The stack probe of a big frame (`mov eax, size; call __chkstk; sub rsp, rax`): it keeps every register."""
        before, call = insns[i - 1], insns[i]
        if before.mnemonic != "mov" or not before.op_str.startswith("eax, 0x"):
            return False
        after = next(self.md.disasm(self.img.data[call.address + call.size:call.address + call.size + 15],
                                    call.address + call.size, 1), None)
        return after is not None and after.mnemonic == "sub" and after.op_str == "rsp, rax"

    def _block(self, at: int, inside, f: Facts) -> tuple[list, list[int]]:
        import capstone
        import capstone.x86 as x86

        insns, pos = [], at
        ahead = iter(())
        while True:
            insn = next(ahead, None)
            if insn is None:
                ahead = self.md.disasm(self.img.data[pos:pos + 256], pos)
                insn = next(ahead, None)
            if insn is None:
                f.problems.append(f"no instruction at 0x{pos:X}")
                return insns, []
            insns.append(insn)
            pos += insn.size
            m = insn.mnemonic
            if m in ("int3", "ud2", "hlt") or insn.group(capstone.CS_GRP_RET):
                return insns, []
            if m == "int" and insn.operands and insn.operands[0].imm == 0x29:  # __fastfail
                return insns, []
            if insn.group(capstone.CS_GRP_JUMP):
                op = insn.operands[0]
                if op.type == x86.X86_OP_IMM:
                    out = [op.imm] if inside(op.imm) else []
                    return insns, out if m == "jmp" else out + [pos]
                if op.type == x86.X86_OP_REG:
                    table = self._table(insns, inside)
                    if table:
                        self._switches.add(insn.address)
                        return insns, sorted(set(table))
                return insns, []  # a tail call through a pointer (recorded by _step)
            if insn.group(capstone.CS_GRP_CALL) or not inside(pos):
                return insns, [pos] if inside(pos) and self.img.data[pos] != 0xCC else []

    # --- one instruction ---------------------------------------------------------------------------------------

    @staticmethod
    def _copied(tokens) -> frozenset:
        return frozenset(("C", t[1]) if t[0] == "A" else t for t in tokens)

    def _note(self, f: Facts, tokens, bits: int, deref: bool = False, signed: bool = False) -> None:
        for t in tokens:
            if t[0] in "AC":
                u = f.use(t[1])
                u.bits.add(bits)
                u.deref |= deref
                u.signed |= signed
            elif t[0] == "R":
                f.sites[t[1]].result_bits.add(bits)
                f.sites[t[1]].result_deref |= deref
            elif t[0] == "F":
                f.sites[t[1]].result_float = True

    @staticmethod
    def _delta(tokens) -> int | None:
        d = [t[1] for t in tokens if t[0] == "S"]
        return d[0] if len(d) == 1 and len(tokens) == 1 else None

    def _step(self, insn, st: dict, f: Facts, inside) -> None:
        import capstone
        import capstone.x86 as x86

        m, ops = insn.mnemonic, insn.operands
        reg = self._reg
        empty: frozenset = frozenset()
        get = lambda r: st.get(("r", r), empty)  # noqa: E731

        def slot(op) -> int | None:
            if op.mem.index or op.mem.segment or not op.mem.base:
                return None
            d = self._delta(get(reg(op.mem.base)))
            return None if d is None else d + op.mem.disp

        def address(op) -> None:
            for r in (op.mem.base, op.mem.index):
                if r and r != x86.X86_REG_RIP:
                    self._note(f, get(reg(r)), 64, deref=r == op.mem.base or op.mem.scale == 1)

        def write_slot(off: int, tokens, size: int) -> None:
            st[("m", off)] = tokens
            st[("w",)] = st[("w",)] | {off}
            k = (off - STACK_ARG0) // 8 + 4
            if off >= STACK_ARG0 and k < 4 + MAX_STACK_ARGS:
                f.stack_writes.add(k)

        for op in ops:
            if op.type == x86.X86_OP_MEM and m not in ("lea", "nop"):
                address(op)

        if m == "nop" or m.startswith("prefetch"):
            return
        if insn.group(capstone.CS_GRP_CALL):
            self._call(insn, st, f, tail=False)
            return
        if insn.group(capstone.CS_GRP_RET):
            f.returns.add(get("rax"))
            f.returns_float.add(get("xmm0"))
            return
        if insn.group(capstone.CS_GRP_JUMP):
            if m != "jmp":
                if ops[0].type == x86.X86_OP_IMM and not inside(ops[0].imm):
                    self._call(insn, st, f, tail=True)
                return
            if ops[0].type == x86.X86_OP_IMM:
                if not inside(ops[0].imm):
                    self._call(insn, st, f, tail=True)
            elif ops[0].type == x86.X86_OP_MEM or insn.address not in self._switches:
                self._call(insn, st, f, tail=True)
            return

        # the stack pointer
        if m == "push":
            d = self._delta(get("rsp"))
            t = get(reg(ops[0].reg)) if ops[0].type == x86.X86_OP_REG else empty
            self._note(f, [x for x in t if x[0] in "AC"], 64)
            st[("r", "rsp")] = frozenset({("S", d - 8)}) if d is not None else empty
            if d is not None:
                write_slot(d - 8, self._copied(t), 8)
            return
        if m == "pop":
            d = self._delta(get("rsp"))
            if ops[0].type == x86.X86_OP_REG:
                st[("r", reg(ops[0].reg))] = st.get(("m", d), empty) if d is not None else empty
            st[("r", "rsp")] = frozenset({("S", d + 8)}) if d is not None else empty
            return
        if m in ("add", "sub") and ops[0].type == x86.X86_OP_REG and self._delta(get(reg(ops[0].reg))) is not None:
            r = reg(ops[0].reg)
            d = self._delta(get(r))
            n = None
            if ops[1].type == x86.X86_OP_IMM:
                n = ops[1].imm
            elif ops[1].type == x86.X86_OP_REG:
                k = [t[1] for t in get(reg(ops[1].reg)) if t[0] == "K"]
                n = k[0] if len(k) == 1 else None
            st[("r", r)] = empty if n is None else frozenset({("S", d + n if m == "add" else d - n)})
            if n is None and r == "rsp":
                f.problems.append("stack size not a constant")
            return
        if m == "and" and ops[0].type == x86.X86_OP_REG and reg(ops[0].reg) == "rsp":
            return  # alignment: the frame below is not where argument slots are
        if m == "lea":
            r, op = reg(ops[0].reg), ops[1]
            off = slot(op)
            if off is not None:
                st[("r", r)] = frozenset({("S", off)})
                if STACK_ARG0 <= off < STACK_ARG0 + 8 * MAX_STACK_ARGS:
                    f.stack_writes.add((off - STACK_ARG0) // 8 + 4)
                return
            for x in (op.mem.base, op.mem.index):
                if x and x != x86.X86_REG_RIP:
                    self._note(f, get(reg(x)), 8 * ops[0].size)
            st[("r", r)] = frozenset({("D", 8 * ops[0].size)})
            return

        moves = m.startswith("mov") and len(ops) == 2 and not m.startswith(("movs ", "movmsk"))
        if moves:
            dst, src = ops
            bits = 8 * min(src.size, dst.size) if src.type != x86.X86_OP_IMM else 8 * dst.size
            if m in ("movss", "movd"):
                bits = 32
            elif m in ("movsd", "movq", "movlps", "movlpd"):
                bits = 64
            signed = m in ("movsx", "movsxd")
            t = empty
            if src.type == x86.X86_OP_REG:
                t = self._copied(get(reg(src.reg)))
                # A copy between registers or to the stack: the width counts, a real use comes later.
                if dst.type == x86.X86_OP_MEM and slot(dst) is None:
                    self._note(f, t, bits, signed=signed)
                    t = empty
                else:
                    self._note(f, [x for x in t if x[0] in "CR"], bits, signed=signed)
            elif src.type == x86.X86_OP_MEM:
                off = slot(src)
                if off is not None:
                    t = self._copied(st.get(("m", off), empty))
                    self._note(f, [x for x in t if x[0] == "C"], bits, signed=signed)
            elif src.type == x86.X86_OP_IMM and dst.type == x86.X86_OP_REG:
                t = frozenset({("K", src.imm)})
            if dst.type == x86.X86_OP_REG:
                r = reg(dst.reg)
                if r == "rsp" and self._delta(t) is None:
                    f.problems.append("stack pointer reloaded")
                keep = frozenset(x for x in t if x[0] != "X")
                if src.type == x86.X86_OP_REG and X in t:
                    keep = keep | {X}  # a copy of something no one set is still not set
                st[("r", r)] = keep | {("D", bits)} if self._delta(keep) is None else keep
            elif dst.type == x86.X86_OP_MEM:
                off = slot(dst)
                if off is not None:
                    write_slot(off, frozenset(x for x in t if x[0] in "CSR"), dst.size)
            return

        # everything else: by what capstone says it reads and writes
        same = (m in ("xor", "sub", "sbb", "pxor", "xorps", "xorpd", "vxorps", "vpxor", "pcmpeqd", "pcmpeqb", "psubb")
                and len(ops) >= 2 and ops[-1].type == ops[-2].type == x86.X86_OP_REG and ops[-1].reg == ops[-2].reg)
        if not same:
            seen = set()
            for op in ops:
                if op.type == x86.X86_OP_REG and (op.access & capstone.CS_AC_READ or not op.access):
                    seen.add(reg(op.reg))
                    self._note(f, get(reg(op.reg)), 8 * op.size)
                elif op.type == x86.X86_OP_MEM:
                    for x in (op.mem.base, op.mem.index):
                        if x:
                            seen.add(reg(x))
                    off = slot(op)
                    if off is not None and op.access & capstone.CS_AC_READ:
                        self._note(f, st.get(("m", off), empty), 8 * op.size)
            for r in insn.regs_read:  # implicit: rep movs, cdq, mul, ...
                if reg(r) not in seen and reg(r) not in ("rsp", "eflags", "rflags", ""):
                    self._note(f, get(reg(r)), 64)
        for op in ops:
            if op.type == x86.X86_OP_MEM and op.access & capstone.CS_AC_WRITE:
                off = slot(op)
                if off is not None:
                    write_slot(off, empty, op.size)
        try:
            _, written = insn.regs_access()
        except capstone.CsError:
            f.problems.append(f"{m} at 0x{insn.address:X} not understood")
            return
        for r in written:
            n = reg(r)
            if n in ("eflags", "rflags", "rip"):
                continue
            size = next((op.size for op in ops if op.type == x86.X86_OP_REG and op.reg == r), 8)
            st[("r", n)] = frozenset({("D", 8 * size)})

    def _call(self, insn, st: dict, f: Facts, tail: bool) -> None:
        import capstone.x86 as x86

        op = insn.operands[0]
        empty: frozenset = frozenset()
        target = None
        if op.type == x86.X86_OP_IMM:
            target = op.imm
        elif op.type == x86.X86_OP_REG:
            self._note(f, st.get(("r", self._reg(op.reg)), empty), 64, deref=True)
        s = f.sites.setdefault(insn.address, Site(insn.address, target, tail=tail))
        d = self._delta(st.get(("r", "rsp"), empty))
        for i in range(4):
            for cls, r in (("i", INT_ARGS[i]), ("f", XMM_ARGS[i])):
                arg = i if cls == "i" else ("f", i)
                tokens = st.get(("r", r), empty)
                how = "set"
                if ("A", arg) in tokens:
                    f.through.setdefault(arg, set()).add(target)
                    how = "through"
                if X in tokens:
                    how = "unset"
                for t in tokens:
                    if t[0] == "C":
                        f.use(t[1]).passed.add((target, arg))
                rank = {"set": 0, "through": 1, "unset": 2}
                if rank[how] >= rank.get(s.given.get(arg), -1):
                    s.given[arg] = how
        if tail:
            f.tails.add(target)
            for k in range(MAX_STACK_ARGS):
                if ("A", 4 + k) in st.get(("m", STACK_ARG0 + 8 * k), empty):
                    f.through.setdefault(4 + k, set()).add(target)
            return
        if d is not None:
            for k in range(MAX_STACK_ARGS):
                off = d + 0x20 + 8 * k
                if off in st[("w",)]:
                    s.stack.add(4 + k)
                    for t in st.get(("m", off), empty):
                        if t[0] == "C":
                            f.use(t[1]).passed.add((target, 4 + k))
            for k in list(st):
                if k[0] == "m" and d <= k[1] < d + 0x20:
                    st.pop(k)
        st[("w",)] = empty
        for r in VOLATILE:
            st[("r", r)] = frozenset({X})
        st[("r", "rax")] = frozenset({("R", insn.address)})
        st[("r", "xmm0")] = frozenset({("F", insn.address)})


    # --- what it adds up to ------------------------------------------------------------------------------------

    def reads(self, start: int, arg, depth: int = MAX_DEPTH) -> tuple[str, Use]:
        """("yes" | "no" | "maybe", how) for one argument, following one that is only handed on untouched."""
        f = self.facts(start)
        if f is None:
            return "maybe", Use()
        u = f.uses.get(arg)
        if u is not None and u.read:
            return "yes", u
        answer = "no"
        for target in f.through.get(arg, ()):
            if target is None or depth <= 0:
                answer = "maybe"
                continue
            t = self.entry(target)
            if t == start:
                continue
            got, how = self.reads(t, arg, depth - 1)
            if got == "yes":
                return "yes", how
            if got == "maybe":
                answer = "maybe"
        if f.problems and answer == "no":
            answer = "maybe"
        return answer, Use()

    def body(self, start: int) -> str:
        """Hash of the function's code, all its parts, with what a patch moves (addresses) masked out."""
        from .pack import fingerprint_parts

        return fingerprint_parts(self.md, self.img, self.parts(start))

    def callers(self, targets: set[int]) -> dict[int, list[Site]]:
        """For each function start: up to MAX_CALLERS direct calls (and tail jumps) to it, as the callers see them."""
        from .pack import find_references

        aliases: dict[int, int] = {}
        for t in targets:
            aliases[t] = aliases[self.entry(t)] = self.entry(t)
        refs = find_references(self.md, self.img, set(aliases))
        out: dict[int, list[Site]] = {self.entry(t): [] for t in targets}
        for t, rows in refs.items():
            for at, _off, _size, branch in sorted(rows):
                got = out[aliases[t]]
                if not branch or len(got) >= MAX_CALLERS or self.img.data[at] not in (0xE8, 0xE9):
                    continue
                fn = self.funcs.containing(at)
                if fn is None or fn == aliases[t]:
                    continue
                f = self.facts(fn)
                site = f.sites.get(at) if f is not None else None
                if site is not None and not f.problems:
                    got.append(site)
        return out


POINTERS = ("ptr", "out-pointer")
BITS = {"ptr": 64, "out-pointer": 64, "u64": 64, "i64": 64, "u32": 32, "i32": 32, "u16": 16, "i16": 16, "u8": 8, "i8": 8,
        "bool": 8, "f32": 32, "f64": 64}
ORDINAL = ("first", "second", "third", "fourth", "fifth", "sixth", "seventh", "eighth", "ninth", "tenth", "eleventh",
           "twelfth")


def _nth(i: int, article: bool = False) -> str:
    word = ORDINAL[i] if i < len(ORDINAL) else f"{i + 1}th"
    return word if not article else ("an " if word[0] in "e1" and word[:2] in ("ei", "el", "11", "18") else "a ") + word


@dataclass
class Reading:
    """A stored argument list held against one build's code."""
    against: list[str] = field(default_factory=list)     # what contradicts the list
    open: list[str] = field(default_factory=list)        # what the code leaves open
    unset: set[str] = field(default_factory=set)         # those of `open` about a position no caller fills in on purpose
    extra: list[str] = field(default_factory=list)       # those of `against` that read past the end of the list


def hold_against(reader: Reader, start: int, prototype: dict, callers: list[Site]) -> Reading:
    """What the code at `start` and its callers say about `prototype`."""
    out = Reading()
    f = reader.facts(start)
    if f is None:
        out.open.append("the function could not be followed")
        return out
    if f.problems:
        out.open.append("the function could not be followed: " + f.problems[0])
    types = [a["type"] for a in prototype["arguments"]]
    n = len(types)
    direct = [s for s in callers if not s.tail]

    def left_unset(arg) -> int:
        return sum(1 for s in direct if s.given.get(arg) == "unset")

    for i in range(4 + MAX_STACK_ARGS):
        if i < 4:
            whole, how = reader.reads(start, i)
            floating, fhow = reader.reads(start, ("f", i))
        else:
            (whole, how), (floating, fhow) = reader.reads(start, i), ("no", None)
        if i >= n:
            if "yes" in (whole, floating):
                out.against.append(f"it reads {_nth(i, True)} argument")
                out.extra.append(out.against[-1])
            elif "maybe" in (whole, floating) and i < 4 and not (left_unset(i) and left_unset(("f", i))):
                out.open.append(f"it may hand on {_nth(i, True)} argument")
                if direct and not any("set" in (s.given.get(i), s.given.get(("f", i))) for s in direct):
                    out.unset.add(out.open[-1])
            elif i in f.stack_writes:
                out.against.append(f"it writes to the stack slot of {_nth(i, True)} argument")  # PF-039
            continue
        t = types[i]
        if t in ("f32", "f64") and i < 4:
            if whole == "yes" and floating != "yes":
                out.against.append(f"the {_nth(i)} argument is read as an integer, not as {t}")
                continue
            got, use, arg = floating, fhow, ("f", i)
        else:
            if floating == "yes" and whole != "yes":
                out.against.append(f"the {_nth(i)} argument is read as a floating-point number, not as {t}")
                continue
            got, use, arg = whole, how, i
        if i < 4 and direct and left_unset(arg) * 2 > len(direct):
            out.against.append(f"{left_unset(arg)} of {len(direct)} callers don't set the {_nth(i)} argument")
            continue
        if got != "yes":
            if i in f.stack_writes:
                continue  # a slot the function uses as its own storage: the caller has to leave room for it (PF-039)
            given = [s for s in direct if (s.given.get(arg) == "set" if i < 4 else i in s.stack)]
            if not direct or len(given) < len(direct):
                out.open.append(f"it doesn't read the {_nth(i)} argument itself")
            continue
        widest = max(use.bits, default=64 if use.deref or use.passed else 0)
        if t in POINTERS and widest <= 32 and use.bits and not use.deref:
            out.against.append(f"the {_nth(i)} argument is read as {widest} bits, not as a pointer")
        elif t not in POINTERS and BITS[t] <= 32 and use.deref and min(use.bits, default=64) > 32:
            out.against.append(f"the {_nth(i)} argument is used as a pointer, not as {t}")
    _returns(out, f, prototype["return_type"], direct)
    return out


def _returns(out: Reading, f: Facts, ret: str, callers: list[Site]) -> None:
    bits = {b for s in callers for b in s.result_bits}
    deref = any(s.result_deref for s in callers)
    if ret == "void":
        if bits:
            out.against.append("callers read a result")
        return
    if ret in ("f32", "f64"):
        if bits and not any(s.result_float for s in callers):
            out.against.append(f"callers read an integer result, not {ret}")
        return
    if f.returns and not f.tails and all(t == frozenset({X}) or not t for t in f.returns):
        out.against.append("it no longer sets a result")
    elif deref and BITS[ret] <= 32 and min(bits, default=64) > 32:
        out.against.append(f"callers use the result as a pointer, not as {ret}")
    elif ret == "ptr" and bits and max(bits) <= 32 and not deref:
        out.against.append(f"callers read {max(bits)} bits of the result, not a pointer")


@dataclass
class Verdict:
    result: str                       # "same_code", "agrees", "changed", "unproven"
    why: str = ""


def compare(old: tuple[Reader, int, list[Site]] | None, new: tuple[Reader, int, list[Site]], prototype: dict) -> Verdict:
    """Whether a list that was right for `old` (reader, function start, callers) still fits `new`. Without `old`, only
    an argument past the end of the list counts as a change: anything else may be this check misreading the function."""
    reader, start, callers = new
    now = hold_against(reader, start, prototype, callers)
    before = Reading()
    if old is not None:
        before = hold_against(old[0], old[1], prototype, old[2])
        if not reader.parts(start) or not old[0].parts(old[1]):
            return Verdict("unproven", "the function could not be followed")
        if old[0].body(old[1]) == reader.body(start):
            fresh = [x for x in now.against if x not in before.against]
            if not fresh:
                return Verdict("same_code")
    fresh = [x for x in now.against if x not in before.against]
    if fresh and (old is not None or now.extra):
        return Verdict("changed", "; ".join(fresh if old is not None else now.extra))
    if now.against:
        known = "this check already misreads the reviewed build" if old is not None else "no reviewed build to compare with"
        return Verdict("unproven", f"{known}: " + "; ".join(now.against))
    # A register that is still untouched at a call through a pointer may be an argument of that call. It was the same
    # on the reviewed build, and no caller fills it in: nothing new to settle.
    left = [x for x in now.open if not (x in now.unset and x in before.open)]
    if left:
        return Verdict("unproven", "; ".join(left))
    return Verdict("agrees")


# --- lists read from the code alone (`cdal arguments --derive`) ----------------------------------------------------

MIN_CALLERS = 1
DERIVED_TYPES = ("u64", "f32", "f64")


def derive(reader: Reader, start: int, callers: list[Site]) -> tuple[dict | None, str]:
    """An argument list for a function nobody reviewed, or None and what the code leaves open.

    Only what code can prove goes in: how many arguments there are and which of them are floating point. The function
    has to read every one of them, its callers have to fill them all in and leave the next one alone. Every other
    argument is a whole register (`u64`), because a width or a pointer can't be told for sure; so is the result."""
    f = reader.facts(start)
    if f is None or f.problems:
        return None, "could not be followed"
    direct = [s for s in callers if not s.tail]
    if len(direct) < MIN_CALLERS:
        return None, "too few direct callers"

    def filled(i: int, arg) -> str:
        """How the callers treat one position: "all", "none" or "some" set it."""
        n = sum(1 for s in direct if (s.given.get(arg) == "set" if i < 4 else i in s.stack))
        # A caller that hands on its own argument untouched neither proves nor disproves the position.
        unset = sum(1 for s in direct if (s.given.get(arg) == "unset" if i < 4 else i not in s.stack))
        return "all" if n and not unset else "some" if n else "none"

    types: list[str] = []
    end = None
    scratch = []
    for i in range(4 + MAX_STACK_ARGS):
        whole, _ = reader.reads(start, i)
        floating, use = reader.reads(start, ("f", i)) if i < 4 else ("no", Use())
        if "yes" in (whole, floating):
            if end is not None:
                return None, "it doesn't read an earlier position"
            if whole == floating:
                return None, "it reads both registers of a position"
            if filled(i, i if whole == "yes" else ("f", i)) != "all":
                return None, "a caller doesn't fill a position in"
            types.append("u64" if whole == "yes" else "f64" if max(use.bits, default=0) == 64 else "f32")
            continue
        end = i if end is None else end
        if i < 4:
            if "all" in (filled(i, i), filled(i, ("f", i))):
                return None, "every caller fills in one more"
            if "maybe" in (whole, floating) and "some" in (filled(i, i), filled(i, ("f", i))):
                return None, "it may hand on one more"
        elif whole == "maybe":
            return None, "it may hand on one more"
        elif i == end and filled(i, i) == "all" and i not in f.stack_writes:
            return None, "every caller fills in one more"  # XmlLoader::Load (49) takes a fifth argument it never reads
        elif i in f.stack_writes:
            scratch.append(i)
    if scratch and scratch != list(range(len(types), len(types) + len(scratch))):
        return None, "it writes to a stack slot further on"
    if any(s.result_float for s in direct):
        return None, "a floating-point result"
    # Nobody reads a result: that alone doesn't say that there is none, or that it isn't in XMM0.
    if len(direct) < 3 and not any(s.result_bits for s in direct) and any(t - {X} for t in f.returns_float):
        return None, "the result may be a floating-point number"
    names = [f"arg{i + 1}" for i in range(len(types))]
    names += ["reserved_scratch" + (str(k + 1) if k else "") for k in range(len(scratch))]
    types += ["u64"] * len(scratch)
    return {"calling_convention": "win64", "return_type": "u64",
            "arguments": [{"name": n, "type": t} for n, t in zip(names, types)],
            "stack_argument_count": max(0, len(types) - 4), "return_register": "RAX"}, ""


# --- the record in db/builds (docs/reference/FORMAT.md, "Argument checks") ----------------------------------------

RESULTS = ("same_code", "agrees", "changed", "unproven")
PROVEN = ("same_code", "agrees")


def shape(prototype: dict) -> str:
    """The list in one line, `ptr(ptr, u16)`: kept with each result, so an edited list needs a new check."""
    return f"{prototype['return_type']}({', '.join(a['type'] for a in prototype['arguments'])})"


def record(build, sid: int) -> dict | None:
    return (build.meta.get("arguments") or {}).get(str(sid))


def proven_on(sym, build) -> bool:
    """The list was reviewed by hand on `build`, or this check found it still fits there."""
    p = sym.prototype
    if p is None or sym.id not in build.values:
        return False
    if build.build in p["checked_builds"]:
        return True
    r = record(build, sym.id)
    return bool(r) and r["result"] in PROVEN and r["shape"] == shape(p)


def adapter(sym, build) -> dict | None:
    """The contract adapter that serves the ID on `build` (docs/maintainers/CONTRACT_ADAPTERS.md), or None."""
    return (build.meta.get("adapters") or {}).get(str(sym.id))


def adapter_conflict(spec: dict, old: dict, new: dict) -> str | None:
    """Why an adapter doesn't turn the list `old` (its ID's) into the list `new` (its target's), or None. It compares
    the number of arguments and which are floating point; the adapter passes whole registers, so widths may differ."""
    kinds = lambda p: [a["type"] if a["type"] in ("f32", "f64") else "int" for a in p["arguments"]]
    before, after, params, kind = kinds(old), kinds(new), spec["params"], spec["kind"]
    if kind not in ("insert_arg", "move_arg", "drop_arg", "return_ptr_to_value"):
        return None
    if params["old_arity"] != len(before):
        return f"it counts {params['old_arity']} old arguments and the ID's list has {len(before)}"
    pos = params.get("pos", params.get("out_pos"))
    if kind == "insert_arg" or kind == "return_ptr_to_value" and params["direction"] == "out_ptr_to_scalar":
        want = [*before[:pos], "int", *before[pos:]]
    elif kind == "move_arg":
        want = list(before)
        for i, to in enumerate(params["perm"]):
            want[to] = before[i]
    else:
        want = before[:pos] + before[pos + 1:]
    if len(want) != len(after):
        return f"it passes {len(want)} arguments and the target's list has {len(after)}"
    if want != after:
        i = next(i for i, (x, y) in enumerate(zip(want, after)) if x != y)
        return f"it passes {want[i]} as argument {i + 1} and the target's list has {after[i]} there"
    return None


def adapted(db, sym, build):
    """The function an adapter calls for this ID on `build`, or None."""
    spec = adapter(sym, build)
    return next((s for s in db.symbols if s.id == spec["target"]), None) if spec else None


def settled_on(db, sym, build) -> bool:
    """The list is right for a mod that uses the ID on `build`: proven there, or an adapter turns it into the proven
    list of the function it calls."""
    if proven_on(sym, build):
        return True
    to = adapted(db, sym, build) if sym.prototype else None
    return (to is not None and proven_on(to, build)
            and adapter_conflict(adapter(sym, build), sym.prototype, to.prototype) is None)


def last_checked(db, sym):
    """The newest build the list is known to be right on, or None."""
    return max((b for b in db.builds if settled_on(db, sym, b)), key=lambda b: b.pe_timestamp, default=None)


def state(db, sym, build) -> str:
    """For one ID on one build: "none" (no list), "proven", "changed" or "unproven"."""
    if sym.prototype is None:
        return "none"
    if settled_on(db, sym, build):
        return "proven"
    r = record(build, sym.id)
    return "changed" if r and r["result"] == "changed" and r["shape"] == shape(sym.prototype) else "unproven"


def newest(db, sym):
    """The newest build that has a value or an adapter for the ID, or None."""
    return max((b for b in db.builds if sym.id in b.values or adapter(sym, b)),
               key=lambda b: b.pe_timestamp, default=None)


def checked_text(db, sym) -> str:
    """One line for the catalogs: the last build the list is known to be right on, and what is known since."""
    last, new = last_checked(db, sym), newest(db, sym)
    out = f"Arguments last checked on {last.build}" if last is not None else "Arguments not checked on any build"
    to = adapted(db, sym, last) if last is not None else None
    out += f" (an adapter turns them into those of {to.name} ({to.id}))." if to is not None else "."
    if new is None or new is last:
        return out
    r = record(new, sym.id)
    if state(db, sym, new) == "changed":
        return f"{out} CHANGED on {new.build}: {r['why']}. Don't use this list there."
    return f"{out} Unproven on {new.build}" + (f": {r['why']}." if r else ".")


def to_json(db, sym) -> dict | None:
    """The `arguments` object of one ID in ids.json: the last build its list is known to be right on, and the state
    on every newer build with a value ("changed" or "unproven", with why when a check ran)."""
    if sym.prototype is None:
        return None
    last = last_checked(db, sym)
    since = {}
    for b in sorted(db.builds, key=lambda b: b.pe_timestamp):
        if (sym.id in b.values or adapter(sym, b)) and (last is None or b.pe_timestamp > last.pe_timestamp):
            r = record(b, sym.id)
            since[b.build] = {"state": state(db, sym, b), **({"why": r["why"]} if r and r.get("why") else {})}
    return {"last_checked": last.build if last is not None else None, **({"since": since} if since else {})}


def derive_lists(db, sources, names, log=None) -> dict[int, dict]:
    """New lists for the function IDs in `names` that have none, read from the code of `sources` ([(build, Reader)]).
    A list counts when at least two builds give the same one and no build gives another. ID number -> prototype."""
    todo = [s for s in sorted(db.symbols, key=lambda s: s.id)
            if s.kind == "function" and not s.retired and s.prototype is None and s.name in names
            and sum(s.id in b.values for b, _ in sources) >= 2]
    found: dict[int, list] = {s.id: [] for s in todo}
    for b, r in sorted(sources, key=lambda x: x[0].pe_timestamp):
        here = [s for s in todo if s.id in b.values]
        callers = r.callers({b.values[s.id].value for s in here})
        for s in here:
            start = r.entry(b.values[s.id].value)
            p, why = derive(r, start, callers[start])
            found[s.id].append((b.build, p, why))
    out, reasons = {}, {}
    for s in todo:
        lists = [(b, p) for b, p, _ in found[s.id] if p is not None]
        if len(lists) < 2 or any(p != lists[0][1] for _, p in lists):
            why = next((w for _, p, w in found[s.id] if p is None), "the builds give different lists")
            reasons[why] = reasons.get(why, 0) + 1
            continue
        out[s.id] = {**lists[0][1], "checked_builds": [b for b, _ in lists], "from_code": True}
    if log:
        log(f"{len(out)} of {len(todo)} functions without a list have one now; the rest stay without:")
        for why, n in sorted(reasons.items(), key=lambda x: -x[1]):
            log(f"  {n:>4}  {why}")
    return out


def insert_list(text: str, sid: int, prototype: dict) -> str:
    """`text` (a db/symbols file) with a new `prototype` on one line after the symbol's `kind`; no other line changes."""
    doc = json.loads(text)
    for s in doc["symbols"]:
        if s["id"] == sid:
            s["prototype"] = prototype
    at = re.search(rf'"id": {sid}\b', text)
    kind = re.compile(r'"kind": "function",(\s*)').search(text, at.end()) if at else None
    if kind is not None:
        out = f'{text[:kind.end()]}"prototype": {json.dumps(prototype)},{kind.group(1) or " "}{text[kind.end():]}'
        if json.loads(out) == doc:
            return out
    raise ValueError(f"ID {sid}: can't add a prototype to a file laid out like this")


def recheck(db, build, reader: Reader, baselines=(), log=None) -> dict[str, dict]:
    """Every stored argument list with a value on `build` that nobody reviewed there, held against the code.
    `baselines`: (build, Reader) of older builds whose exe is at hand; each list is compared with the newest one it is
    known to be right on. Returns the build file's `arguments` object."""
    todo = [s for s in sorted(db.symbols, key=lambda s: s.id)
            if s.kind == "function" and not s.retired and s.prototype is not None and s.id in build.values
            and build.build not in s.prototype["checked_builds"]]
    older = [b for b in db.builds if b.pe_timestamp < build.pe_timestamp]
    base_of = {}
    for s in todo:
        ok = [(b, r) for b, r in baselines if b.pe_timestamp < build.pe_timestamp and proven_on(s, b)]
        base_of[s.id] = max(ok, key=lambda x: x[0].pe_timestamp, default=None)
    if log:
        log(f"arguments: {len(todo)} stored lists against the code of {build.build}")
    callers = reader.callers({build.values[s.id].value for s in todo})
    base_callers = {}
    for b, r in baselines:
        mine = {b.values[s.id].value for s in todo if base_of[s.id] is not None and base_of[s.id][0] is b}
        base_callers[b.build] = r.callers(mine) if mine else {}
    out: dict[str, dict] = {}
    for s in todo:
        start = reader.entry(build.values[s.id].value)
        old = None
        if base_of[s.id] is not None:
            b, r = base_of[s.id]
            at = r.entry(b.values[s.id].value)
            old = (r, at, base_callers[b.build][at])
            since = b
        else:
            since = max((b for b in older if proven_on(s, b)), key=lambda b: b.pe_timestamp, default=None)
        v = compare(old, (reader, start, callers[start]), s.prototype)
        row = {"result": v.result, "shape": shape(s.prototype)}
        if since is not None:
            row["from"] = since.build
        if v.why:
            row["why"] = v.why
        out[str(s.id)] = row
        if log and v.result not in PROVEN:
            log(f"  {v.result:<8} {s.id:>6} {s.name:<48} {v.why}")
    return out


def summary(rows: dict[str, dict]) -> str:
    c = {r: sum(row["result"] == r for row in rows.values()) for r in RESULTS}
    return (f"{len(rows)} argument lists checked: {c['same_code']} in unchanged code, {c['agrees']} still fit changed "
            f"code, {c['changed']} changed, {c['unproven']} unproven")


def markdown(rows: dict[str, dict]) -> list[str]:
    """The patch report's section: rows as recheck() gives them, each with the ID's `name`."""
    out = ["### Function arguments", "", summary(rows) + ".", ""]
    changed = [(k, r) for k, r in rows.items() if r["result"] == "changed"]
    open_ = [(k, r) for k, r in rows.items() if r["result"] == "unproven"]
    if changed:
        out += ["**These functions take other arguments now.** The address is right, but a hook or a call written for "
                "the old list can crash. Read the function, correct the ID's `prototype` and description, and tell the "
                "authors of the mods that use it.", "", "| ID | Name | What contradicts the list |", "|---:|---|---|"]
        out += [f"| {k} | `{r['name']}` | {r['why']} |" for k, r in changed] + [""]
    if open_:
        out += ["Unproven (listed only; the code doesn't settle it): "
                + ", ".join(f"`{r['name']}` ({k})" for k, r in open_) + ".", ""]
    return out


def validate(b, by_id: dict, builds: dict) -> list[str]:
    """What is wrong with a build file's `arguments` object."""
    rows = b.meta.get("arguments")
    if rows is None:
        return []
    if not isinstance(rows, dict):
        return [f"{b.file}: arguments must be an object of ID number -> result"]
    errors = []
    keys = list(rows)
    if keys != sorted(keys, key=lambda k: int(k) if str(k).isdigit() else -1):
        errors.append(f"{b.file}: arguments must list its IDs in numeric order")
    for k, r in rows.items():
        where = f"{b.file}: arguments {k}"
        s = by_id.get(int(k)) if str(k).isdigit() else None
        if s is None or s.retired or s.prototype is None or s.id not in b.values:
            errors.append(f"{where}: must be an active function ID with a prototype and a stored value on this build")
            continue
        if not isinstance(r, dict) or set(r) - {"result", "shape", "from", "why"} or not {"result", "shape"} <= set(r):
            errors.append(f"{where}: must have result and shape, and may have from and why")
            continue
        if r["result"] not in RESULTS:
            errors.append(f"{where}: result must be one of {', '.join(RESULTS)}")
        if (r["result"] in PROVEN) == bool(r.get("why")):
            errors.append(f"{where}: why is required for changed and unproven, and only there")
        if r["shape"] != shape(s.prototype):
            errors.append(f"{where}: the prototype is now {shape(s.prototype)}, not {r['shape']}: run `cdal arguments` again")
        elif b.build in s.prototype["checked_builds"]:
            errors.append(f"{where}: this build is in the prototype's checked_builds; one record is enough")
        if "from" in r:
            f = builds.get(r["from"])
            if f is None or f.pe_timestamp >= b.pe_timestamp or not proven_on(s, f):
                errors.append(f"{where}: from must be an older build the list is known to be right on")
        elif r["result"] == "same_code":
            errors.append(f"{where}: same_code needs the build it is the same as (from)")
    return errors
