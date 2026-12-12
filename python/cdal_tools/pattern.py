"""Byte patterns ("48 8B 05 ?? ?? ?? ??") and resolution recipes. Mirrors cdal.hpp."""

from __future__ import annotations

import re
import struct
from dataclasses import dataclass

from . import byteindex
from .pe import Image


class PatternError(ValueError):
    pass


@dataclass(frozen=True)
class Pattern:
    tokens: tuple[int | None, ...]

    @classmethod
    def parse(cls, text: str) -> "Pattern":
        toks: list[int | None] = []
        for t in text.split():
            if t in ("?", "??"):
                toks.append(None)
            elif len(t) == 2 and all(c in "0123456789abcdefABCDEF" for c in t):
                toks.append(int(t, 16))
            else:
                raise PatternError(f"bad pattern token '{t}'")
        if not toks:
            raise PatternError("empty pattern")
        if all(t is None for t in toks):
            raise PatternError("pattern has no fixed bytes")
        return cls(tuple(toks))

    def __str__(self) -> str:
        return " ".join("??" if t is None else f"{t:02X}" for t in self.tokens)

    def __len__(self) -> int:
        return len(self.tokens)

    @property
    def regex(self) -> re.Pattern[bytes]:
        parts = [b"." if t is None else re.escape(bytes([t])) for t in self.tokens]
        return re.compile(b"".join(parts), re.DOTALL)

    def fixed_from(self, start: int) -> int:
        return sum(t is not None for t in self.tokens[start:])

    def iter_matches(self, data: bytes, start: int, end: int):
        """Every match in data[start:end], overlapping ones included."""
        rx = self.regex
        index = byteindex.active_for(data)
        found = index.iter_matches(self.tokens, rx, start, end) if index else None
        if found is not None:
            yield from found
            return
        pos = start
        while True:
            m = rx.search(data, pos, end)
            if not m:
                return
            yield m.start()
            pos = m.start() + 1

    def find(self, data: bytes, start: int, end: int, limit: int) -> list[int]:
        out: list[int] = []
        if limit <= 0:
            return out
        for at in self.iter_matches(data, start, end):
            out.append(at)
            if len(out) >= limit:
                break
        return out

    def find_hooked(self, data: bytes, start: int, end: int, limit: int) -> list[int]:
        """Matches with a hook jump over the pattern's start. Same rule as find_hooked in cdal.hpp."""
        n = len(self.tokens)
        longest = 0
        for j in HOOK_JUMPS:
            if n > j + MAX_INSN - 1 and self.fixed_from(j + MAX_INSN - 1) >= HOOKED_TAIL_FIXED:
                longest = j
        out: list[int] = []
        frm = longest + MAX_INSN - 1
        if not longest or limit <= 0 or end - start <= frm:
            return out
        for t in Pattern(self.tokens[frm:]).iter_matches(data, start + frm, end):
            s = t - frm
            j = hook_jump(data, s, start, end)
            if not j or j > longest:
                continue
            ok = True
            for i in range(j, frm):
                b, tok = data[s + i], self.tokens[i]
                own = tok is None or b == tok
                if not (own or (i < j + MAX_INSN - 1 and b in (0x90, 0xCC))):
                    ok = False
                    break
            if ok:
                out.append(s)
                if len(out) >= limit:
                    break
        return out


# Hooked starts: inline hooks (MinHook, SafetyHook, Detours, ...) replace a function's first instructions
# with a jump and leave the rest alone. The bytes they took end on an instruction boundary at most
# MAX_INSN - 1 bytes past the jump, padded with NOP or INT3 or left as they were. Mirrors cdal.hpp.
MAX_INSN = 15
HOOKED_TAIL_FIXED = 10
HOOK_JUMPS = (2, 5, 6, 12, 14)
HOT_PATCH = 5


def hook_jump(data: bytes, s: int, lo: int, hi: int) -> int:
    """Length of the hook jump at data[s], 0 if none. data[lo:hi] is the readable range."""
    after, before = hi - s, s - lo
    if after >= 14 and data[s] == 0xFF and data[s + 1] == 0x25 and data[s + 2 : s + 6] == bytes(4):
        return 14  # jmp [rip+0]; dq target
    if after >= 6 and data[s] == 0xFF and data[s + 1] == 0x25:
        return 6  # jmp [rip+disp32]
    if after >= 12 and data[s] == 0x48 and data[s + 1] == 0xB8 and data[s + 10] == 0xFF and data[s + 11] == 0xE0:
        return 12  # mov rax, imm64; jmp rax
    if after >= 5 and data[s] == 0xE9:
        return 5  # jmp rel32
    if after >= 2 and before >= HOT_PATCH and data[s] == 0xEB and data[s + 1] == 0xF9 and data[s - 5] == 0xE9:
        return 2  # MinHook hot patch: jmp short to a jmp rel32 just before the start
    return 0


_READ_TYPES = {"u8": (1, False), "u16": (2, False), "u32": (4, False), "u64": (8, False),
               "i8": (1, True), "i16": (2, True), "i32": (4, True), "i64": (8, True)}


def _int(s: str) -> int:
    try:
        v = int(s, 0)
    except ValueError:
        raise PatternError(f"bad number '{s}'") from None
    if not -(1 << 63) <= v < 1 << 63:  # cdal.dll reads recipe numbers as int64
        raise PatternError(f"number '{s}' out of range")
    return v


@dataclass(frozen=True)
class Op:
    kind: str  # add | rip | read | readxor32 | readsub32 | readstore32 | ptr | expect | func_start | find_in_func | find_ptr
    a: int = 0
    b: int = 0
    width: int = 0
    signed: bool = False
    tokens: tuple[int | None, ...] = ()  # expect: the bytes that must be at the cursor; find_in_func: the pattern

    def __str__(self) -> str:
        if self.kind == "readxor32":
            return f"read xor32 {self.a:#x}"
        if self.kind == "readsub32":
            return f"read sub32 {self.a:#x}"
        if self.kind == "readstore32":
            return f"read store32 {self.a:#x}"
        if self.kind == "add":
            return f"add {self.a:#x}" if self.a >= 0 else f"add -{-self.a:#x}"
        if self.kind == "rip":
            return "call" if (self.a, self.b) == (1, 5) else f"rip {self.a} {self.b}"
        if self.kind == "ptr":
            return f"ptr {self.a:#x}"
        if self.kind == "expect":
            return f"expect {Pattern(self.tokens)}"
        if self.kind == "func_start":
            return "func_start"
        if self.kind == "find_in_func":
            return f"find_in_func {Pattern(self.tokens)}"
        if self.kind == "find_ptr":
            return "find_ptr"
        t = ("i" if self.signed else "u") + str(self.width * 8)
        return f"read {t} {self.a:#x}"


_VALUE_OPS = ("read", "readxor32", "readsub32", "readstore32")  # terminal ops that produce a value


def parse_ops(ops: list[str] | str) -> list[Op]:
    if isinstance(ops, str):
        ops = ops.split(";")
    out: list[Op] = []
    for raw in ops:
        w = raw.split()
        if not w:
            continue
        if out and out[-1].kind in _VALUE_OPS:
            raise PatternError("'read' must be the last op")
        if w[0] == "add" and len(w) == 2:
            out.append(Op("add", _int(w[1])))
        elif w[0] == "rip" and len(w) == 3:
            out.append(Op("rip", _int(w[1]), _int(w[2])))
        elif w[0] == "call" and len(w) == 1:
            out.append(Op("rip", 1, 5))
        elif w[0] == "ptr" and len(w) == 2:
            out.append(Op("ptr", _int(w[1]), width=8))
        elif w[0] == "expect" and len(w) >= 2:
            toks = Pattern.parse(" ".join(w[1:])).tokens
            if len(toks) > 255:  # cdal.dll's limit
                raise PatternError("expect takes at most 255 bytes")
            out.append(Op("expect", width=len(toks), tokens=toks))
        elif w[0] == "func_start" and len(w) == 1:
            out.append(Op("func_start"))
        elif w[0] == "find_in_func" and len(w) >= 2:
            toks = Pattern.parse(" ".join(w[1:])).tokens
            if len(toks) > 255:  # cdal.dll's limit
                raise PatternError("find_in_func takes at most 255 bytes")
            out.append(Op("find_in_func", width=len(toks), tokens=toks))
        elif w[0] == "find_ptr" and len(w) == 1:
            out.append(Op("find_ptr"))
        elif w[0] == "read" and len(w) == 3 and w[1] == "xor32":
            out.append(Op("readxor32", _int(w[2]), width=11))
        elif w[0] == "read" and len(w) == 3 and w[1] == "sub32":
            out.append(Op("readsub32", _int(w[2]), width=12))
        elif w[0] == "read" and len(w) == 3 and w[1] == "store32":
            out.append(Op("readstore32", _int(w[2]), width=6))  # maximum length for the hooked-byte check
        elif w[0] == "read" and len(w) == 3 and w[1] in _READ_TYPES:
            width, signed = _READ_TYPES[w[1]]
            out.append(Op("read", _int(w[2]), width=width, signed=signed))
        else:
            raise PatternError(f"bad recipe op '{raw.strip()}'")
    return out


def recipe_text(ops: list[Op]) -> str:
    return "; ".join(str(o) for o in ops)


def produces_value(ops: list[Op]) -> bool:
    return bool(ops) and ops[-1].kind in _VALUE_OPS


FUNC_OPS = ("func_start", "find_in_func")  # ops a cdal.dll before 0.8 rejects (it skips that signature)
FIND_PTR_OPS = ("find_ptr",)  # ops a cdal.dll before 0.9 rejects (it skips that signature)


def uses_func_ops(ops: list[Op] | list[str]) -> bool:
    """True if a recipe uses func_start or find_in_func."""
    return any((o.kind if isinstance(o, Op) else (o.split() or [""])[0]) in FUNC_OPS for o in ops)


def uses_find_ptr(ops: list[Op] | list[str]) -> bool:
    """True if a recipe uses find_ptr."""
    return any((o.kind if isinstance(o, Op) else (o.split() or [""])[0]) in FIND_PTR_OPS for o in ops)


def uses_store32(ops: list[Op] | list[str]) -> bool:
    """True if a recipe needs the store displacement reader."""
    return any(o.kind == "readstore32" if isinstance(o, Op) else o.split()[:2] == ["read", "store32"] for o in ops)


@dataclass
class Resolution:
    ok: bool
    value: int = 0
    is_value: bool = False
    matches: int = 0
    match_rvas: tuple[int, ...] = ()
    error: str = ""
    hooked: bool = False  # matched past a hook jump that another mod wrote over the pattern's start


def _recipe_reads_hooked(ops: list[Op], img: Image, at: int) -> bool:
    j = hook_jump(img.data, at, 0, len(img.data))
    lo, hi = (-HOT_PATCH if j == 2 else 0), j + MAX_INSN - 1
    off = 0
    unknown = False  # after func_start the cursor may be the hooked start itself, at an unknown offset
    for op in ops:
        if op.kind == "find_in_func":
            return True  # it reads the whole function, the hooked bytes too
        if op.kind == "func_start":
            unknown = True
            continue
        if unknown:
            return True
        if op.kind == "find_ptr":
            return False  # scans data sections, not the hooked bytes at the cursor
        if op.kind == "add":
            off += op.a
            continue
        first = off + op.a
        width = 4 if op.kind == "rip" else op.width
        if op.kind == "expect":
            if first < hi and first + width > lo:
                return True
            continue  # it doesn't move the cursor
        return first < hi and first + width > lo  # later ops follow the pointer out of the pattern
    return False


def resolve(img: Image, pattern: Pattern, ops: list[Op], index: int | None = None,
            allow_hooked: bool = True) -> Resolution:
    """`allow_hooked` False skips the search past another mod's hook jump: a clean offline image (the exe on disk,
    a dump of the game without mods) has no such jumps, so a match there could only be the wrong place."""
    want = 2 if index is None else index + 1
    hits: list[int] = []
    for start, end in img.scan_ranges():
        hits += pattern.find(img.data, start, end, want - len(hits))
        if len(hits) >= want:
            break
    hooked = False
    if not hits and index is None and allow_hooked:
        for start, end in img.scan_ranges():
            hits += pattern.find_hooked(img.data, start, end, want - len(hits))
            if len(hits) >= want:
                break
        hooked = bool(hits)
    r = Resolution(False, matches=len(hits), match_rvas=tuple(hits), hooked=hooked)
    if not hits:
        r.error = "pattern not found"
        return r
    if hooked and len(hits) == 1 and _recipe_reads_hooked(ops, img, hits[0]):
        r.error = "pattern start is hooked by another mod and the recipe reads the hooked bytes"
        return r
    if index is None and len(hits) > 1:
        r.error = "pattern is not unique"
        return r
    if index is not None and len(hits) <= index:
        r.error = "pattern matched fewer than index+1 times"
        return r
    return run_ops(img, hits[0 if index is None else index], ops, r)


def run_ops(img: Image, cur: int, ops: list[Op], r: Resolution | None = None) -> Resolution:
    """Runs a recipe from a match (or a vtable) at `cur`."""
    if r is None:
        r = Resolution(False, matches=1, match_rvas=(cur,))
    r.ok = False
    for op in ops:
        if op.kind == "add":
            cur += op.a
        elif op.kind == "rip":
            at = cur + op.a
            if not img.contains(at, 4):
                r.error = "rip operand out of image"
                return r
            cur = cur + op.b + struct.unpack_from("<i", img.data, at)[0]
        elif op.kind == "expect":
            if not img.contains(cur, op.width) or any(
                    t is not None and img.data[cur + i] != t for i, t in enumerate(op.tokens)):
                r.error = "expect: the bytes there differ"
                return r
        elif op.kind == "func_start":
            cur, why = func_start(img, cur)
            if why:
                r.error = why
                return r
        elif op.kind == "find_in_func":
            cur, why = find_in_func(img, Pattern(op.tokens), cur)
            if why:
                r.error = why
                return r
        elif op.kind == "find_ptr":
            cur, why = find_ptr(img, cur)
            if why:
                r.error = why
                return r
        elif op.kind == "ptr":
            at = cur + op.a
            if not img.contains(at, 8):
                r.error = "ptr operand out of image"
                return r
            cur = struct.unpack_from("<Q", img.data, at)[0] - header_base(img)
            if not 0 <= cur < len(img.data):
                r.error = "ptr points outside the image"
                return r
        else:
            at = cur + op.a
            if not img.contains(at, 2 if op.kind == "readstore32" else op.width):
                r.error = "read out of image"
                return r
            if op.kind == "readxor32":
                if img.data[at] != 0xB9 or img.data[at+5:at+7] != b"\x33\x0d":
                    r.error = "read xor32: expected mov ecx, imm32; xor ecx, [rip+disp32]"
                    return r
                target = at + 11 + struct.unpack_from("<i", img.data, at + 7)[0]
                if not img.contains(target, 4):
                    r.error = "read xor32 operand out of image"
                    return r
                v = struct.unpack_from("<I", img.data, at+1)[0] ^ struct.unpack_from("<I", img.data, target)[0]
            elif op.kind == "readsub32":
                if img.data[at:at+2] != b"\x8b\x0d" or img.data[at+6:at+8] != b"\x81\xe9":
                    r.error = "read sub32: expected mov ecx, [rip+disp32]; sub ecx, imm32"
                    return r
                target = at + 6 + struct.unpack_from("<i", img.data, at + 2)[0]
                if not img.contains(target, 4):
                    r.error = "read sub32 operand out of image"
                    return r
                v = (struct.unpack_from("<I", img.data, target)[0] - struct.unpack_from("<I", img.data, at+8)[0]) & 0xFFFFFFFF
            elif op.kind == "readstore32":
                # ModR/M: reg = EAX, r/m = RSI or RDI. Only memory modes 00, 01 and 10.
                modrm = img.data[at + 1]
                mode = modrm >> 6
                if img.data[at] != 0x89 or (modrm & 0x3E) != 0x06 or mode == 3:
                    r.error = "read store32: expected mov [rsi/rdi + disp], eax"
                    return r
                n = (0, 1, 4)[mode]
                if not img.contains(at + 2, n):
                    r.error = "read out of image"
                    return r
                v = int.from_bytes(img.data[at + 2:at + 2 + n], "little", signed=True)
                if v < 0:
                    r.error = "read store32: negative displacement"
                    return r
            else:
                v = int.from_bytes(img.data[at : at + op.width], "little", signed=op.signed)
            r.ok, r.is_value, r.value = True, True, v & 0xFFFFFFFFFFFFFFFF
            return r
    if not 0 <= cur < len(img.data):
        r.error = "result outside image"
        return r
    r.ok, r.value = True, cur
    return r


# func_start and find_in_func: functions as the exception directory (.pdata) lists them. Mirrors cdal.hpp.
CHAIN_HOPS = 8  # UNW_FLAG_CHAININFO links followed, as request.Functions
FIND_IN_FUNC_MAX = 512 * 1024  # bytes find_in_func scans in one function at most


def _pdata_table(img: Image) -> tuple[int, int]:
    """(RVA, entry count) of the exception directory, (0, 0) without one. The same checks as Image::from_mapped."""
    got = getattr(img, "_pdata_tab", None)
    if got is not None:
        return got
    d = img.data
    out = (0, 0)
    if len(d) >= 0x40:
        pe = struct.unpack_from("<I", d, 0x3C)[0]
        opt = pe + 24
        if pe + 24 <= len(d):
            opt_size = struct.unpack_from("<H", d, pe + 20)[0]
            if opt_size >= 112 + 4 * 8 and opt + 112 + 4 * 8 <= len(d) and struct.unpack_from("<I", d, opt + 108)[0] > 3:
                rva, size = struct.unpack_from("<II", d, opt + 112 + 3 * 8)
                if rva and size >= 12 and img.contains(rva, size):
                    out = (rva, size // 12)
    img._pdata_tab = out
    return out


def _pdata_entry(img: Image, rva: int) -> tuple[int, int, int] | None:
    """The .pdata entry (begin, end, unwind) whose range holds rva. The entries are sorted by start."""
    t, count = _pdata_table(img)
    if not count:
        return None
    d = img.data
    lo, hi = 0, count  # first entry that starts after rva
    while lo < hi:
        mid = (lo + hi) // 2
        if struct.unpack_from("<I", d, t + mid * 12)[0] <= rva:
            lo = mid + 1
        else:
            hi = mid
    if lo == 0:
        return None
    e = struct.unpack_from("<III", d, t + (lo - 1) * 12)
    return e if rva < e[1] else None


def _chain_primary(img: Image, f: tuple[int, int, int]) -> tuple[int, int, int] | None:
    """Follows indirect (bit-0) RUNTIME_FUNCTION entries and UNW_FLAG_CHAININFO from f to the function it is a
    part of (f when it is not chained), at most CHAIN_HOPS links. None when unreadable or deeper."""
    d = img.data
    hop = 0
    while True:
        if f[2] & 1:
            if hop == CHAIN_HOPS:
                return None
            rf_at = f[2] & ~1
            if not img.contains(rf_at, 12):
                return None
            f = struct.unpack_from("<III", d, rf_at)
            hop += 1
            continue
        u = f[2]
        if not img.contains(u, 4):
            return None
        if not (d[u] >> 3) & 4:
            return f
        if hop == CHAIN_HOPS:
            return None
        at = u + 4 + 2 * ((d[u + 2] + 1) & ~1)
        if not img.contains(at, 12):
            return None
        f = struct.unpack_from("<III", d, at)
        hop += 1


def _chained_parts(img: Image) -> dict[int, list[tuple[int, int]]]:
    """Chained parts by the start of the function they belong to, in .pdata order. Built once per image."""
    got = getattr(img, "_chained_parts", None)
    if got is not None:
        return got
    out: dict[int, list[tuple[int, int]]] = {}
    t, count = _pdata_table(img)
    d = img.data
    for b, e, unwind in struct.iter_unpack("<III", d[t:t + count * 12]) if count else ():
        if e <= b:
            continue
        if not (unwind & 1):
            if not img.contains(unwind, 4) or not (d[unwind] >> 3) & 4:
                continue
        p = _chain_primary(img, (b, e, unwind))
        if p is not None and p[0] != b:
            out.setdefault(p[0], []).append((b, e))
    img._chained_parts = out
    return out


def func_start(img: Image, cur: int) -> tuple[int, str]:
    """The start of the primary function holding cur, and "" (or cur and why not)."""
    f = _pdata_entry(img, cur)
    if f is None:
        return cur, "func_start: no function in the exception directory holds the cursor"
    p = _chain_primary(img, f)
    if p is None:
        return cur, "func_start: the function's unwind information is unreadable"
    return p[0], ""


def function_parts(img: Image, cur: int) -> tuple[list[tuple[int, int]], str]:
    """The ranges of the function holding cur: its primary range, then each chained part in .pdata order."""
    f = _pdata_entry(img, cur)
    if f is None:
        return [], "find_in_func: no function in the exception directory holds the cursor"
    p = _chain_primary(img, f)
    if p is None:
        return [], "find_in_func: the function's unwind information is unreadable"
    own = _pdata_entry(img, p[0])
    if own is None or own[0] != p[0]:
        return [], "find_in_func: the function's start is not in the exception directory"
    return [(own[0], own[1])] + _chained_parts(img).get(own[0], []), ""


def find_in_func(img: Image, pat: Pattern, cur: int) -> tuple[int, str]:
    """The one match of pat inside the function holding cur, and "" (or cur and why not)."""
    parts, why = function_parts(img, cur)
    if why:
        return cur, why
    if any(hi <= lo or not img.contains(lo, hi - lo) for lo, hi in parts):
        return cur, "find_in_func: the function lies outside the image"
    if sum(hi - lo for lo, hi in parts) > FIND_IN_FUNC_MAX:
        return cur, "find_in_func: the function is larger than 512 KB"
    hits: list[int] = []
    for lo, hi in parts:
        hits += pat.find(img.data, lo, hi, 2 - len(hits))
        if len(hits) >= 2:
            return cur, "find_in_func: the pattern is not unique in the function"
    if not hits:
        return cur, "find_in_func: the pattern is not in the function"
    return hits[0], ""


def find_ptr(img: Image, cur: int) -> tuple[int, str]:
    """The one 8-aligned 64-bit pointer to `cur` in readable data sections, and "" (or cur and why not)."""
    if not 0 <= cur < len(img.data):
        return cur, "find_ptr: no pointer to the cursor in data sections"
    d = img.data
    ranges = img.data_ranges()
    target = header_base(img) + cur
    if not (0 <= target < (1 << 64)):
        return cur, "find_ptr: no pointer to the cursor in data sections"
    hits: list[int] = []
    try:
        import numpy as np
        u64 = np.frombuffer(d, dtype="<u8", count=len(d) // 8)
        for k in np.flatnonzero(u64 == target).tolist():
            q = k * 8
            if any(lo <= q and q + 8 <= hi for lo, hi in ranges):
                hits.append(q)
                if len(hits) >= 2:
                    break
    except ImportError:
        for q in _offsets(d, struct.pack("<Q", target), 8, ranges, 8):
            if q not in hits:
                hits.append(q)
                if len(hits) >= 2:
                    break
    if not hits:
        return cur, "find_ptr: no pointer to the cursor in data sections"
    if len(hits) > 1:
        return cur, "find_ptr: pointer to the cursor is not unique in data sections"
    return hits[0], ""


# RTTI signatures ("rtti .?AVName@ns@@") find a class's primary vtable through MSVC x64 RTTI instead of
# code bytes: the TypeDescriptor holding the decorated name, the CompleteObjectLocator for offset 0
# that points to it, and the vtable whose slot -1 points to that locator. Mirrors cdal.hpp.
RTTI = "rtti "
RTTI_NAME = re.compile(r"\.\?A[UV][\x21-\x7E]{1,250}@@")


def is_rtti(text: str) -> bool:
    return text.startswith(RTTI)


def rtti_name(text: str) -> str:
    name = text[len(RTTI):].strip()
    if not RTTI_NAME.fullmatch(name):
        raise PatternError(f"bad RTTI type name '{name}': expected a decorated name like .?AVClass@ns@@")
    return name


def signature_text(text: str) -> str:
    """The canonical form stored in a compiled database."""
    if is_rtti(text):
        return RTTI + rtti_name(text)
    if is_str(text):
        string_bytes(text)  # checks it
        return text
    return str(Pattern.parse(text))


# String signatures ("str <text>" for a UTF-8 string, "wstr <text>" for UTF-16LE) find the one `lea r64,
# [rip+disp32]` in the game's code that loads the address of that NUL-terminated string. The recipe runs from
# the start of that lea, so `add`/`expect`/`rip`/`read` reach the instruction or field the ID names by where it
# sits relative to the string's use, whatever the bytes in between. Mirrors cdal.hpp.
STR, WSTR = "str ", "wstr "
STR_MAX = 1024  # bytes of the encoded string, without its terminator


def is_str(text: str) -> bool:
    return text.startswith(STR) or text.startswith(WSTR)


def string_bytes(text: str) -> tuple[bytes, int]:
    """The bytes a str/wstr signature looks for (the string and its terminator) and their alignment."""
    wide = text.startswith(WSTR)
    s = text[len(WSTR if wide else STR):]
    if not s or s != s.strip():
        raise PatternError("a str signature needs the exact string after 'str ' or 'wstr ', without spaces at "
                           "either end")
    if "\0" in s:
        raise PatternError("a str signature's string can't contain a NUL")
    b = s.encode("utf-16-le") if wide else s.encode("utf-8")
    if len(b) > STR_MAX:
        raise PatternError(f"a str signature's string is at most {STR_MAX} bytes")
    return (b + b"\0\0", 2) if wide else (b + b"\0", 1)


def _string_rvas(img: Image, key: bytes, align: int) -> list[int]:
    """Where the whole string sits, inside one section (the whole image without sections): the terminated bytes,
    at the start of the section or preceded by a terminator (not the tail of another). As cdal.hpp finds them."""
    out = set()
    d = img.data
    zero = b"\0" * align
    for lo, hi in ([(s.rva, min(s.rva + s.size, len(d))) for s in img.sections] or [(0, len(d))]):
        i = d.find(key, lo, hi)
        while i != -1:
            if i % align == 0 and (i < align or i - lo < align or d[i - align:i] == zero):
                out.add(i)
            i = d.find(key, i + 1, hi)
    return sorted(out)


def lea_references(img: Image, targets: set[int]) -> dict[int, list[int]]:
    """Every `lea r64, [rip+disp32]` (REX.W 8D, mod 00, r/m 101) in the executable sections, by target: the RVA
    of each lea that loads one of `targets`."""
    out: dict[int, list[int]] = {}
    d = img.data
    for start, end in img.scan_ranges():
        for m in _LEA_RIP.finditer(d, start, min(end, len(d))):
            p = m.start()
            t = p + 7 + struct.unpack_from("<i", d, p + 3)[0]
            if t in targets:
                out.setdefault(t, []).append(p)
    for v in out.values():
        v.sort()
    return out


# lea r64, [rip+disp32]: REX.W (48 or 4C), 8D, ModRM with mod 00 and r/m 101, then disp32. A lookahead, so
# overlapping candidates are all seen; no numpy, so it also runs where the tests run without it.
_LEA_RIP = re.compile(rb"(?=[\x48\x4C]\x8D[\x05\x0D\x15\x1D\x25\x2D\x35\x3D][\x00-\xFF]{4})")


def resolve_str(img: Image, text: str, ops: list[Op], index: int | None = None) -> Resolution:
    key, align = string_bytes(text)
    where = _string_rvas(img, key, align)
    if not where:
        return Resolution(False, error="string not found")
    if len(where) > 1:
        return Resolution(False, matches=len(where), error="string is not unique")
    cache = getattr(img, "lea_cache", None)
    if cache is not None and where[0] in cache:
        refs = cache[where[0]]
    else:
        refs = lea_references(img, {where[0]}).get(where[0], [])
    r = Resolution(False, matches=len(refs), match_rvas=tuple(refs))
    if not refs:
        r.error = "no lea loads the string"
        return r
    if index is None and len(refs) > 1:
        r.error = "the string is loaded by more than one lea"
        return r
    if index is not None and len(refs) <= index:
        r.error = "the string is loaded by fewer than index+1 leas"
        return r
    return run_ops(img, refs[0 if index is None else index], ops, r)


def prefetch_strings(img: Image, texts) -> None:
    """Finds the leas that load the strings of all these str/wstr signatures in one pass over the code, so
    resolve_str doesn't scan the whole code again for each one (on 1.0.0.3840 that took about 4 seconds per
    signature). The result is the same: resolve_str reads `img.lea_cache` for each string it covers."""
    targets: set[int] = set()
    for text in texts:
        if not is_str(text):
            continue
        try:
            key, align = string_bytes(text)
        except PatternError:
            continue
        where = _string_rvas(img, key, align)
        if len(where) == 1:
            targets.add(where[0])
    refs = lea_references(img, targets) if targets else {}
    cache = getattr(img, "lea_cache", None) or {}
    cache.update({t: refs.get(t, []) for t in targets})
    img.lea_cache = cache


def _offsets(data: bytes, key: bytes, align: int, ranges, word: int):
    """Aligned places of `key` whose first `word` bytes lie in one of `ranges` (the key may run past it), as
    cdal.hpp's for_each_word reads them."""
    for lo, hi in ranges:
        end = min(len(data), hi - word + len(key))
        i = data.find(key, lo, end)
        while i != -1:
            if i % align == 0:
                yield i
            i = data.find(key, i + 1, end)


def header_base(img: Image) -> int:
    """OptionalHeader.ImageBase. A loaded module and a cdal-dump hold the address it was loaded at."""
    d = img.data
    lfanew = struct.unpack_from("<I", d, 0x3C)[0]
    return struct.unpack_from("<Q", d, lfanew + 24 + 24)[0]


class RttiIndex:
    """Every RTTI type name, complete object locator and vtable pointer in an image's data sections, found in one
    pass, so resolve_rtti doesn't search them three times for each class (about 0.4 seconds per rtti signature on
    1.0.0.3840, 22 minutes for the database's 3,041). Gives what the searches give."""

    def __init__(self, img: Image):
        import numpy as np

        d = img.data
        ranges = img.data_ranges()
        self.names: dict[bytes, list[int]] = {}
        self.cols: dict[int, list[int]] = {}
        self.refs: dict[int, list[int]] = {}
        if len(d) < 24:  # no room for a complete object locator (24 bytes): nothing to index
            return
        for lo, hi in ranges:
            i = d.find(b".?A", lo, hi)
            while i != -1:
                if i % 8 == 0 and i + 8 <= hi:
                    e = d.find(b"\0", i)
                    if e != -1:
                        self.names.setdefault(d[i:e], []).append(i)
                i = d.find(b".?A", i + 1, hi)
        u32 = np.frombuffer(d, dtype="<u4", count=len(d) // 4)
        n = len(u32) - 5
        if n > 0:
            at = np.arange(n, dtype=np.int64) * 4
            hit = np.flatnonzero((u32[:n] == 1) & (u32[1:n + 1] == 0) & (u32[5:n + 5].astype(np.int64) == at))
            for k in hit.tolist():
                field = k * 4 + 12  # the locator's TypeDescriptor field: the word for_each_word reads
                if any(lo <= field and field + 4 <= hi for lo, hi in ranges):
                    self.cols.setdefault(int(u32[k + 3]), []).append(k * 4)
        base = header_base(img)
        u64 = np.frombuffer(d, dtype="<u8", count=len(d) // 8)
        wanted = np.array(sorted({base + p for ps in self.cols.values() for p in ps}), dtype=np.uint64)
        for k in np.flatnonzero(np.isin(u64, wanted)).tolist():
            q = k * 8
            if q + 8 < len(d) and any(lo <= q and q + 8 <= hi for lo, hi in ranges):
                self.refs.setdefault(int(u64[k]) - base, []).append(q)


def use_rtti_index(img: Image) -> None:
    """Makes resolve_rtti use an RttiIndex for this image (needs numpy; without it, nothing changes)."""
    try:
        img.rtti_index = RttiIndex(img)
    except ImportError:
        pass


def resolve_rtti(img: Image, name: str) -> Resolution:
    d = img.data
    ranges = img.data_ranges()
    index: RttiIndex | None = getattr(img, "rtti_index", None)
    if index is not None:
        tds = [i - 16 for i in index.names.get(name.encode("ascii"), []) if i >= 16]
    else:
        tds = [i - 16 for i in _offsets(d, name.encode("ascii") + b"\0", 8, ranges, 8) if i >= 16]
    if not tds:
        return Resolution(False, error="RTTI type name not found")
    cols = []
    for td in tds:
        if index is not None:
            cols += index.cols.get(td, [])
            continue
        for j in _offsets(d, struct.pack("<I", td), 4, ranges, 4):
            p = j - 12
            if p < 0 or p + 24 > len(d):
                continue
            signature, offset, _, _, _, self_rva = struct.unpack_from("<6I", d, p)
            if signature == 1 and offset == 0 and self_rva == p:
                cols.append(p)
    if not cols:
        return Resolution(False, error="RTTI complete object locator not found")
    base = header_base(img)
    if index is not None:
        vts = sorted({q + 8 for col in cols for q in index.refs.get(col, [])})
    else:
        vts = sorted({q + 8 for col in cols for q in _offsets(d, struct.pack("<Q", base + col), 8, ranges, 8)
                      if q + 8 < len(d)})
    r = Resolution(False, matches=len(vts), match_rvas=tuple(vts))
    if not vts:
        r.error = "RTTI vtable not found"
    elif len(vts) > 1:
        r.error = "RTTI vtable is not unique"
    else:
        r.ok, r.value = True, vts[0]
    return r


def resolve_signature(img: Image, text: str, ops: list[Op], index: int | None = None,
                      allow_hooked: bool = True) -> Resolution:
    if is_rtti(text):
        r = resolve_rtti(img, rtti_name(text))
        return run_ops(img, r.value, ops, r) if r.ok and ops else r
    if is_str(text):
        return resolve_str(img, text, ops, index)
    return resolve(img, Pattern.parse(text), ops, index, allow_hooked)


GUARD_FIXED_BYTES = 12
_GUARD_CHECKS = ("expect ", "find_in_func ")


def signature_guarded(g) -> bool:
    """A signature that checks the bytes of the place it lands, so on its own it still says the place is right:

    - a `str`/`wstr` signature (it starts from the one use of that string);
    - one whose recipe follows an indirection (`ptr`, `rip`, `call`, `find_ptr`) and then checks the target with an
      `expect` or a `find_in_func` (the bytes it finds are in that function, once);
    - a direct byte pattern with at least GUARD_FIXED_BYTES fixed bytes whose recipe follows no indirection and
      either lands inside the matched bytes (no op, or only `add N` within the pattern) or checks with an `expect`.

    Unguarded: an indirection without an `expect` after it, a bare `rtti ... ptr` slot, or a pattern with fewer
    than GUARD_FIXED_BYTES fixed bytes and no `expect`."""
    if is_str(g.pattern):
        return True
    ops = [str(o).strip() for o in g.ops]
    jumps = [i for i, o in enumerate(ops) if o.split()[0] in ("ptr", "rip", "call", "find_ptr")]
    if jumps:
        return any(o.startswith(_GUARD_CHECKS) for o in ops[jumps[-1] + 1:])
    if is_rtti(g.pattern):
        return False  # a vtable itself: nothing in it is checked
    if any(o.startswith(_GUARD_CHECKS) for o in ops):
        return True
    try:
        pat = Pattern.parse(g.pattern)
    except PatternError:
        return False
    if pat.fixed_from(0) < GUARD_FIXED_BYTES:
        return False
    at = 0
    for o in ops:
        if o.startswith("add "):
            at += int(o.split()[1], 0)
        elif not o.startswith("expect "):
            return False  # a read (offset IDs) or anything else that leaves the pattern
    return 0 <= at < len(pat)
