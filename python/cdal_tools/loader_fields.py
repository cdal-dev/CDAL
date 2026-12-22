"""Struct offsets the game's own data loaders name (`cdal fields`, and a check in the audit).

A loader reads a data table's row one field at a time. When a read fails it reports "<Class>의 _<field>를 읽어들이는데
실패", so the code that leads to that message says which field a read filled, and its arguments say at which offset.
This finds that read for every message and gives the offset within the row.

It covers the classes of the game's data tables (ItemInfo, CharacterInfo, StoreInfo, ...), not live objects such as
actors and components. A field whose read can't be told is left out rather than guessed.
"""

from __future__ import annotations

import collections
import re
from dataclasses import dataclass, field

from . import gamestrings, pe
from .request import Functions, _disassembler

MESSAGE = re.compile(r"(\w+)의 (_\w+)(?:를|을) 읽어들이는데 실패")
_ARGS = ("rcx", "rdx", "r8", "r9")
_VOLATILE = ("rax", "rcx", "rdx", "r8", "r9", "r10", "r11")
_WIDE = {n: w for w, names in {"rax": "eax ax al", "rbx": "ebx bx bl", "rcx": "ecx cx cl", "rdx": "edx dx dl",
                               "rsi": "esi si sil", "rdi": "edi di dil", "rbp": "ebp bp bpl"}.items()
         for n in names.split()} | {f"r{k}{s}": f"r{k}" for k in range(8, 16) for s in "dwb"}

# What a register or stack slot holds: ("ptr", origin, offset) points `offset` bytes into the object that came in as
# argument `origin` or that a call returned; ("stack", offset); ("global", rva); ("number", n).
_Value = tuple


@dataclass
class _Call:
    args: list[_Value | None]
    stores: list[tuple[int, int]] = field(default_factory=list)  # (origin, offset) written before the next call
    next: "_Call | None" = None


def _points(v: _Value | None) -> bool:
    return v is not None and v[0] == "ptr"


class _Loader:
    """One function: follows where pointers go in a straight pass over its code, and finds the call before each message."""

    def __init__(self, md, img: pe.Image, ranges: list[tuple[int, int]], messages: dict[int, tuple[str, str]]):
        from capstone import x86

        self.x86, self.messages = x86, messages
        self.code = [i for a, e in ranges for i in md.disasm(img.data[a:e], a)]
        self.regs: dict[str, _Value] = {r: ("ptr", n, 0) for n, r in enumerate(_ARGS)} | {"rsp": ("stack", 0)}
        self.slots: dict[int, _Value] = {}
        self.last: _Call | None = None
        self.jumps: dict[int, list[_Call | None]] = collections.defaultdict(list)  # target -> the call before each jump
        self.before_jump: dict[int, _Call | None] = {}                             # conditional jump -> the call before it
        self.uses: list[tuple[int, int]] = []                                      # (index in code, message)
        for n, i in enumerate(self.code):
            self._step(n, i)

    def _reg(self, i, op) -> str:
        name = i.reg_name(op.reg)
        return _WIDE.get(name, name)

    def _set(self, reg: str, v: _Value | None) -> None:
        if v is None:
            self.regs.pop(reg, None)
        else:
            self.regs[reg] = v

    def _address(self, i, op) -> _Value | None:
        m = op.mem
        if m.index or not m.base:
            return None
        base = i.reg_name(m.base)
        if base == "rip":
            return ("global", i.address + i.size + m.disp)
        v = self.regs.get(base)
        if _points(v):
            return ("ptr", v[1], v[2] + m.disp)
        return ("stack", v[1] + m.disp) if v and v[0] == "stack" else None

    def _value(self, i, op) -> _Value | None:
        if op.type == self.x86.X86_OP_REG:
            return self.regs.get(self._reg(i, op))
        return ("number", op.imm) if op.type == self.x86.X86_OP_IMM else None

    def _step(self, n: int, i) -> None:
        REG, IMM, MEM = self.x86.X86_OP_REG, self.x86.X86_OP_IMM, self.x86.X86_OP_MEM
        name, ops = i.mnemonic, i.operands
        if name[0] == "j":
            if name != "jmp":
                self.before_jump[i.address] = self.last
            if ops and ops[0].type == IMM:
                self.jumps[ops[0].imm].append(self.last)
        elif name == "lea":
            v = self._address(i, ops[1])
            if v and v[0] == "global" and v[1] in self.messages:
                self.uses.append((n, v[1]))
                v = None
            self._set(self._reg(i, ops[0]), v)
        elif name == "call":
            call = _Call([self.regs.get(r) for r in _ARGS])
            if self.last is not None:
                self.last.next = call
            self.last = call
            for r in _VOLATILE:
                self.regs.pop(r, None)
            self.regs["rax"] = ("ptr", 1000 + i.address, 0)
        elif name == "push":
            self.regs["rsp"] = ("stack", self.regs["rsp"][1] - 8)
        elif name in ("sub", "add") and ops[0].type == REG and i.reg_name(ops[0].reg) == "rsp" and ops[1].type == IMM:
            if name == "sub":  # an `add rsp` ends one path; the code after it belongs to another
                self.regs["rsp"] = ("stack", self.regs["rsp"][1] - ops[1].imm)
        elif name in ("pop", "ret"):
            pass
        elif name.startswith(("mov", "vmov")):
            if ops[0].type == MEM:
                to = self._address(i, ops[0])
                if _points(to) and self.last is not None:
                    self.last.stores.append((to[1], to[2]))
                elif to and to[0] == "stack":
                    v = self._value(i, ops[1])
                    if v is None:
                        self.slots.pop(to[1], None)
                    else:
                        self.slots[to[1]] = v
                return
            v = None
            if name == "mov":
                v = self._value(i, ops[1])
                if ops[1].type == MEM and ops[1].size == 8:
                    at = self._address(i, ops[1])
                    v = self.slots.get(at[1]) if at and at[0] == "stack" else None
            self._set(self._reg(i, ops[0]), v)
        elif name == "xor" and ops[0].type == REG and ops[1].type == REG and ops[0].reg == ops[1].reg:
            self.regs[self._reg(i, ops[0])] = ("number", 0)
        else:
            from capstone import CsError

            try:
                written = i.regs_access()[1]
            except CsError:
                written = []
            for r in written:
                w = _WIDE.get(i.reg_name(r), i.reg_name(r))
                if w != "rsp":
                    self.regs.pop(w, None)

    def reads(self) -> dict[int, _Call | None]:
        """Message -> the call that failed when the game reports it, or None when several could have."""
        out: dict[int, _Call | None] = {}
        for n, message in self.uses:
            code = self.code
            while n > 0 and code[n].address not in self.jumps and code[n - 1].mnemonic[0] != "j" \
                    and code[n - 1].mnemonic != "ret":
                n -= 1
            calls = [c for c in self.jumps.get(code[n].address, []) if c]
            if n > 0 and code[n - 1].mnemonic[0] == "j" and code[n - 1].mnemonic != "jmp":
                c = self.before_jump[code[n - 1].address]
                calls += [c] if c else []
            one = {id(c): c for c in calls}
            out.setdefault(message, next(iter(one.values())) if len(one) == 1 else None)
        return out


def _offsets(reads: dict[int, _Call | None]) -> dict[int, int]:
    """Message -> offset in the row. The reader is the object most reads are called on, the row the one they fill."""
    calls = [c for c in reads.values() if c]
    reader = collections.Counter(c.args[0][1] for c in calls if _points(c.args[0]) and c.args[0][2] == 0).most_common(1)
    reader = reader[0][0] if reader else None
    rows = collections.Counter(next((a[1] for a in c.args[1:3] if _points(a) and a[1] != reader), None) for c in calls)
    rows.pop(None, None)
    if not rows:
        return {}
    row = rows.most_common(1)[0][0]

    def into_row(c: _Call) -> int | None:
        return next((a[2] for a in c.args if _points(a) and a[1] == row), None)

    out = {}
    for message, c in reads.items():
        if c is None:
            continue
        at = into_row(c)
        step: _Call | None = c
        for _ in range(3):  # read into a temporary first, then stored or converted into the row
            if at is not None or step is None:
                break
            at = next((off for origin, off in step.stores if origin == row), None)
            step = step.next
            if at is not None or step is None or (_points(step.args[0]) and step.args[0][1] == reader):
                break
            at = into_row(step)
        if at is not None:
            out[message] = at
    return out


def read(img: pe.Image) -> dict[str, dict[str, int | None]]:
    """{class: {field: offset}} for every field a loader names. None when the offset can't be told, when two loaders
    disagree about it, or when two fields of one loader seem to share it."""
    md = _disassembler()
    if md is None:
        raise ImportError("capstone")
    functions = Functions(img)
    messages: dict[int, tuple[str, str]] = {}
    users: dict[int, set[int]] = collections.defaultdict(set)
    for s in gamestrings.scan(img):
        m = MESSAGE.match(s.text)
        if m:
            messages[s.rva] = (m[1], m[2])
            for r in s.refs:
                f = functions.containing(r)
                if f is not None:
                    users[f].add(s.rva)
    found: dict[tuple[str, str], set[int]] = {key: set() for key in messages.values()}
    for f in sorted(users):
        offsets = _offsets(_Loader(md, img, functions.parts(f), messages).reads())
        at: dict[tuple[str, int], set[str]] = collections.defaultdict(set)
        for m, off in offsets.items():
            at[(messages[m][0], off)].add(messages[m][1])
        for m, off in offsets.items():
            if len(at[(messages[m][0], off)]) == 1:
                found[messages[m]].add(off)
    out: dict[str, dict[str, int | None]] = collections.defaultdict(dict)
    for (cls, name), offs in sorted(found.items()):
        out[cls][name] = next(iter(offs)) if len(offs) == 1 else None
    return dict(out)


def game_field(sym, fields: dict[str, dict[str, int | None]], value: int) -> tuple[str, str] | None:
    """The (class, field) an offset ID stands for: the one with its name, or one its description names, that the
    loader puts at `value`. The value is a build's where the ID is known to be right."""
    if sym.kind != "offset" or "::" not in sym.name:
        return None
    owner, _, member = sym.name.rpartition("::")
    named = fields.get(owner.rpartition("::")[2])
    if not named:
        return None
    wanted = [n for n in named if n.strip("_").lower() == member.lower()]
    wanted += [n for n in re.findall(r"\b_[a-z]\w+", sym.description or "") if n in named]
    return next(((owner.rpartition("::")[2], n) for n in wanted if named[n] == value), None)
