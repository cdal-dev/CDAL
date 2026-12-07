"""`cdal request`: turn what a mod does in the game into a ready-to-file request for new CDAL IDs.

Inputs, all from the mod author's own PC:
- the game's CrimsonDesert.exe (its code on disk equals the clean game's code in memory, apart from a
  few protector pages, so no dump is needed);
- the mod's DLL/ASI files: byte patterns written as text ("48 8B 05 ?? ?? ?? ??") are read out of them
  and scanned on the exe; a Cheat Engine table (.ct) gives the patterns of its aobscan calls;
- hooks-*.json from CDAL.Collector.asi: every place in the game's code that a loaded module changed,
  with the module the jump leads to.

For every site it finds, it checks whether a CDAL ID already has that address on this build, and for
the ones that don't, writes a proposed db/symbols entry with a signature that matches exactly once.
Output: request.json (machine-readable, read by `cdal request-import`) and request.md (the issue text).
"""

from __future__ import annotations

import bisect
import json
import re
import struct
from dataclasses import dataclass, field
from pathlib import Path

from . import pe, sourcedb
from .pattern import Pattern, PatternError, header_base, parse_ops, resolve_signature
from .rtti import _read_name

REQUEST_FORMAT = 1
COLLECT_FORMAT = 1
REPO_SLUG = "cdal-dev/CDAL"
ISSUE_TEMPLATE = "request-id.yml"

# Sections the game's protector rewrites at run time on its own. Measured on 1.0.0.2976 (2026-10-27):
# against the exe on disk, a clean game at the main menu differs only in .xtls (14 pages), .shared,
# .rdata and .xdata. A change there that doesn't jump into a mod is the protector, not a mod.
PROTECTOR_SECTIONS = (".xtls", ".shared")
# Section names are scrambled on every build, so the name alone misses it. On 1.0.0.3446 (2026-10-31) the
# protector's section is the one that is writable as well as executable (".debug" there), and the bytes
# it rewrites lie outside every function in the exception table.
IMAGE_SCN_MEM_WRITE = 0x80000000


def protector_code(img: pe.Image, funcs: "Functions"):
    """A test for a change the protector makes to itself: in a writable code section, in no function."""
    rwx = [(s.rva, s.rva + s.size) for s in img.sections
           if s.executable and s.characteristics & IMAGE_SCN_MEM_WRITE]

    def test(rva: int) -> bool:
        return any(lo <= rva < hi for lo, hi in rwx) and funcs.containing(rva) is None
    return test


# --- The exe's function table (.pdata) --------------------------------------------------------------

class Functions:
    """Function ranges from the exception directory, with chained (split) functions folded to their start."""

    def __init__(self, img: pe.Image):
        d = img.data
        lfanew = struct.unpack_from("<I", d, 0x3C)[0]
        rva, size = struct.unpack_from("<II", d, lfanew + 24 + 112 + 3 * 8)
        self.begins: list[int] = []
        self.ends: list[int] = []
        self.primary: list[int] = []
        if not rva or rva + size > len(d):
            return
        entries = [struct.unpack_from("<III", d, o) for o in range(rva, rva + size - 11, 12)]
        entries.sort()
        for b, e, unwind in entries:
            if b == 0 or e <= b:
                continue
            self.begins.append(b)
            self.ends.append(e)
            self.primary.append(self._primary(d, b, unwind))

    @staticmethod
    def _primary(d: bytes, begin: int, unwind: int) -> int:
        # Bit-0 indirection and UNW_FLAG_CHAININFO: this range is a fragment; follow up to 8 links.
        for _ in range(8):
            if unwind & 1:
                rf_at = unwind & ~1
                if rf_at + 12 > len(d):
                    return begin
                begin, _, unwind = struct.unpack_from("<III", d, rf_at)
                continue
            if unwind + 4 > len(d) or not (d[unwind] >> 3) & 4:
                return begin
            count = d[unwind + 2]
            at = unwind + 4 + 2 * ((count + 1) & ~1)
            if at + 12 > len(d):
                return begin
            begin, _, unwind = struct.unpack_from("<III", d, at)
        return begin

    def __len__(self) -> int:
        return len(self.begins)

    def containing(self, rva: int) -> int | None:
        i = bisect.bisect_right(self.begins, rva) - 1
        if i >= 0 and rva < self.ends[i]:
            return self.primary[i]
        return None

    def bounds(self, start: int) -> tuple[int, int] | None:
        i = bisect.bisect_left(self.begins, start)
        if i < len(self.begins) and self.begins[i] == start:
            return start, self.ends[i]
        return None

    def parts(self, start: int) -> list[tuple[int, int]]:
        """Every range of the function that starts at `start`: its own first, then the chained parts the
        compiler split off (cold code, often far away), by address. Empty if no range starts there."""
        own = self.bounds(start)
        if own is None:
            return []
        if not hasattr(self, "_chained"):
            self._chained: dict[int, list[tuple[int, int]]] = {}
            for b, e, p in zip(self.begins, self.ends, self.primary):
                if p != b:
                    self._chained.setdefault(p, []).append((b, e))
        return [own] + self._chained.get(start, [])


# --- Byte patterns written as text inside a mod's DLL -------------------------------------------------

_TOKEN = rb"(?:[0-9A-Fa-f]{2}|\?\??)"
_AOB = re.compile(_TOKEN + rb"(?:[ ]" + _TOKEN + rb"){5,}")
_UTF16 = re.compile(rb"(?:[\x20-\x7e]\x00){17,}")


# The same patterns in the forms mods also keep them: hex with no spaces ("488B05????????"), C escapes written out
# as text (backslash-x48 backslash-x8B ...), and a raw byte array next to a mask string ("xxx????xx", FindPattern style).
_NOSPACE = re.compile(rb"(?<![0-9A-Za-z?])(?:[0-9A-Fa-f]{2}|\?\?){6,}(?![0-9A-Za-z?])")
_ESCAPED = re.compile(rb"(?:\\x[0-9A-Fa-f]{2}){6,}")
_MASK = re.compile(rb"(?<![A-Za-z?])(?=[x?]*x)(?=[x?]*\?)[x?]{6,}(?![A-Za-z?])")
_HASH_LENGTHS = {32, 40, 64, 128}  # MD5, SHA-1, SHA-256 and SHA-512 written in hex
MASK_REACH = 1024  # bytes around a mask string where its byte array is looked for


def _plausible(tokens: list) -> bool:
    """At least 6 tokens and 4 fixed bytes, of at least 4 different values: code, not padding or a counter."""
    fixed = [t for t in tokens if t is not None]
    return len(tokens) >= 6 and len(fixed) >= 4 and len(set(fixed)) >= 4


# Bytes that open or fill most x64 instructions (REX prefixes, mov, lea, call, jmp, jcc, ret, int3 ...).
_X64 = frozenset((0x48, 0x4C, 0x49, 0x4D, 0x8B, 0x89, 0xE8, 0xE9, 0xFF, 0x0F, 0x83, 0xC3, 0xCC, 0x8D, 0x85, 0x74,
                  0x75, 0xEB, 0x33, 0xC7))
NOSPACE_MIN = 10  # tokens a no-space hex string without a wildcard needs (shorter ones are mostly ids and keys)


def _code_like(tokens: list) -> bool:
    """Hex with no spaces is often something else (an id, a key, a colour table). It counts as code when it has a
    wildcard, or has 10+ tokens of which a quarter are common x64 opcode bytes; never with a run of 7+ equal bytes."""
    run = best = 0
    for k, t in enumerate(tokens):
        run = run + 1 if k and t == tokens[k - 1] else 1
        best = max(best, run)
    if best > 6:
        return False
    if None in tokens:
        return True
    return len(tokens) >= NOSPACE_MIN and sum(1 for t in tokens if t in _X64) * 4 >= len(tokens)


def _nospace(text: bytes) -> list | None:
    if len(text) % 2 or (b"??" not in text and len(text) in _HASH_LENGTHS):
        return None
    if text.lower().startswith(b"0123456789abcdef"):
        return None
    tokens = [None if text[i:i + 2] == b"??" else int(text[i:i + 2], 16) for i in range(0, len(text), 2)]
    return tokens if _code_like(tokens) else None


def _masked_arrays(blob: bytes) -> list[list]:
    """For each mask string, the byte array it describes: a string literal of the same length near it (after a
    NUL, ended by one), whose mask-'x' bytes look like code. The nearest such literal wins."""
    out = []
    for m in _MASK.finditer(blob):
        mask, at, n = m.group(0), m.start(), len(m.group(0))
        best = None
        for p in range(max(1, at - MASK_REACH), min(len(blob) - n - 1, at + MASK_REACH)):
            if p == at or blob[p - 1] != 0 or blob[p + n] != 0 or blob[p] == 0:
                continue
            win = blob[p:p + n]
            if all(0x20 <= c < 0x7f for c in win):  # another string, not bytes
                continue
            fixed = [win[k] for k in range(n) if mask[k:k + 1] == b"x"]
            if sum(1 for c in fixed if c) * 2 < len(fixed):
                continue
            if best is None or abs(p - at) < abs(best - at):
                best = p
        if best is not None:
            win = blob[best:best + n]
            out.append([win[k] if mask[k:k + 1] == b"x" else None for k in range(n)])
    return out


_NUMERIC_START = re.compile(rb"(?=\xff[\x00\xff]{7}|\x01[\x00\x01]{7})")
_NUMERIC_MAX = 256  # tokens


def _numeric_masks(blob: bytes) -> list[list]:
    """A raw byte array followed by a mask of numbers instead of a string: 0xFF or 0x01 for a fixed byte, 0 for a
    wildcard. Both start on an 8-byte boundary, so the mask begins right after the array's length rounded up to 8."""
    out = []
    for m in _NUMERIC_START.finditer(blob):
        s = m.start()
        if s % 8:  # aligned in the file: sections start at multiples of 512
            continue
        v = blob[s]
        before = blob[max(0, s - 8):s]
        if any(before) and not before.strip(bytes((0, v))):
            continue  # the middle of a longer mask
        end = s
        while end < len(blob) and end - s < _NUMERIC_MAX and blob[end] in (0, v):
            end += 1
        mask = blob[s:end].rstrip(b"\x00")
        n = len(mask)
        at = s - (n + 7) // 8 * 8
        if n < 8 or not 0 < mask.count(0) <= n // 2 or at < 0:
            continue
        tokens = [c if mask[k] else None for k, c in enumerate(blob[at:at + n])]
        fixed = [t for t in tokens if t is not None]
        if len(fixed) >= 8 and len(set(fixed)) >= 6 and sum(1 for c in fixed if c in _X64) * 4 >= len(fixed):
            out.append(tokens)
    return out


def _spaced(blob: bytes) -> list[list]:
    texts = [m.group(0) for m in _AOB.finditer(blob)]
    for m in _UTF16.finditer(blob):
        texts += [t.group(0) for t in _AOB.finditer(m.group(0).decode("utf-16-le").encode("ascii"))]
    found: list[list] = []
    for t in texts:
        try:
            found.append(list(Pattern.parse(t.decode("ascii")).tokens))
        except PatternError:
            continue
    return found


def spaced_patterns(blob: bytes) -> set[str]:
    """The patterns of find_patterns written as spaced text: the form mods use for the game version they run on.
    The other forms also hold tables of patterns for several game versions, so one of those that finds nothing on
    a build says little: pattern_sites leaves it out of the counts (PF-054)."""
    return {str(Pattern(tuple(t))) for t in _spaced(blob) if _plausible(t)}


def find_patterns(blob: bytes) -> list[str]:
    """Byte patterns (6+ tokens, 4+ fixed bytes) in a binary, in file order: spaced text, ASCII or UTF-16 (the
    usual form), then hex with no spaces, backslash-x escapes written as text, and raw byte arrays with a mask
    string or a mask of numbers."""
    found = _spaced(blob)
    for m in _NOSPACE.finditer(blob):
        if (tokens := _nospace(m.group(0))) is not None:
            found.append(tokens)
    for m in _ESCAPED.finditer(blob):
        found.append([int(x, 16) for x in re.findall(rb"\\x([0-9A-Fa-f]{2})", m.group(0))])
    found += _masked_arrays(blob)
    found += _numeric_masks(blob)
    out, seen = [], set()
    for tokens in found:
        if not _plausible(tokens):
            continue
        s = str(Pattern(tuple(tokens)))
        if s not in seen:
            seen.add(s)
            out.append(s)
    return out


# Cheat Engine tables (.ct) find code with aobscan(name, pattern), aobscanmodule(name, module, pattern) and
# aobscanregion(name, start, end, pattern) in their scripts. Their patterns use * or ? for a wildcard and may
# be written without spaces ("488B05????????").
_CT_SCAN = re.compile(r"aobscan(?:module|region)?\s*\(([^)]*)\)", re.IGNORECASE)


def ct_patterns(text: str) -> list[str]:
    """Byte patterns from a Cheat Engine table's aobscan calls, in CDAL's form, in file order."""
    out, seen = [], set()
    for m in _CT_SCAN.finditer(text):
        raw = m.group(1).split(",")[-1].strip()
        toks = raw.split() if " " in raw else [raw[i:i + 2] for i in range(0, len(raw), 2)]
        toks = ["??" if ("?" in t or "*" in t or t.lower() in ("x", "xx")) else t for t in toks]
        try:
            p = Pattern.parse(" ".join(toks))
        except PatternError:
            continue
        s = str(p)
        if s not in seen and sum(x is not None for x in p.tokens) >= 4:
            seen.add(s)
            out.append(s)
    return out


# --- Instructions (capstone, optional) ----------------------------------------------------------------

def _disassembler():
    try:
        import capstone
    except ImportError:
        return None
    md = capstone.Cs(capstone.CS_ARCH_X86, capstone.CS_MODE_64)
    md.detail = True
    return md


_STACK_REGS: frozenset | None = None


def _stack_regs() -> frozenset:
    global _STACK_REGS
    if _STACK_REGS is None:
        from capstone import x86
        _STACK_REGS = frozenset((x86.X86_REG_RSP, x86.X86_REG_RBP, x86.X86_REG_ESP, x86.X86_REG_EBP))
    return _STACK_REGS


_SHORT_JUMPS = frozenset(range(0x70, 0x80)) | {0xEB}


def _wild_ranges(insn, *, wild_rel8: bool = True, wild_stack: bool = True,
                 wild_struct_disp: bool = False) -> list[tuple[int, int]]:
    """Byte ranges (offsets in the instruction) that move between builds: rel32 branch targets,
    RIP-relative displacements and 64-bit absolute values. Also, by default:

    - `wild_rel8`: the 1-byte distance of a short jump (`70`..`7F`, `EB`), which changes whenever the code
      between the jump and its target grows or shrinks;
    - `wild_stack`: stack frame sizes (`sub rsp, imm` and `add rsp, imm`) and displacements from RSP or RBP,
      which change whenever the compiler gives a function another local.

    `wild_struct_disp` also takes out displacements from any other base register (struct fields). It is off by
    default, because a code or offset site's signature keeps a field's displacement as fixed bytes so it breaks
    when the layout moves (docs/pitfalls/README.md, PF-005). `make_signature` uses it only as a fallback for
    function and data sites.

    Masked bodies (`pack.fingerprint`) and rel32 reference scans call this with `wild_rel8=False,
    wild_stack=False` (`_insn_tokens`' default), so their results are the same as before these were added."""
    from capstone import x86

    out = []
    groups = set(insn.groups)
    if groups & {x86.X86_GRP_JUMP, x86.X86_GRP_CALL, x86.X86_GRP_BRANCH_RELATIVE} and insn.imm_size == 4:
        out.append((insn.imm_offset, 4))
    if wild_rel8 and x86.X86_GRP_BRANCH_RELATIVE in groups and insn.imm_size == 1 \
            and insn.bytes[0] in _SHORT_JUMPS:
        out.append((insn.imm_offset, 1))
    mems = [o for o in insn.operands if o.type == x86.X86_OP_MEM]
    if insn.disp_size == 4 and any(o.mem.base == x86.X86_REG_RIP for o in mems):
        out.append((insn.disp_offset, 4))
    elif insn.disp_size and mems:
        stack = any(o.mem.base in _stack_regs() for o in mems)
        if (wild_stack and stack) or (wild_struct_disp and not stack):
            out.append((insn.disp_offset, insn.disp_size))
    if insn.imm_size == 8:
        out.append((insn.imm_offset, 8))
    elif wild_stack and insn.imm_size and insn.mnemonic in ("sub", "add") and len(insn.operands) == 2 \
            and insn.operands[0].type == x86.X86_OP_REG and insn.operands[0].reg == x86.X86_REG_RSP \
            and insn.operands[1].type == x86.X86_OP_IMM:
        out.append((insn.imm_offset, insn.imm_size))
    return out


def _insn_tokens(insn, *, wild_rel8: bool = False, wild_stack: bool = False,
                 wild_struct_disp: bool = False) -> list[int | None]:
    """The instruction's bytes with `_wild_ranges` as wildcards. The default masks only what a relink moves
    (the masked bodies of `pack.fingerprint` keep their meaning); `make_signature` asks for more."""
    toks: list[int | None] = list(insn.bytes)
    for off, n in _wild_ranges(insn, wild_rel8=wild_rel8, wild_stack=wild_stack, wild_struct_disp=wild_struct_disp):
        for k in range(off, off + n):
            toks[k] = None
    return toks


def references(md, img: pe.Image, at: int, length: int) -> list[int]:
    """Targets of calls, jumps and RIP-relative operands in the instructions at img[at:at+length]."""
    if md is None:
        return []
    from capstone import x86

    out = []
    for insn in md.disasm(img.data[at : at + length + 15], at):
        if insn.address >= at + length:
            break
        for off, n in _wild_ranges(insn, wild_rel8=False, wild_stack=False):
            if n != 4:
                continue
            rel = struct.unpack_from("<i", insn.bytes, off)[0]
            out.append(insn.address + insn.size + rel)
        if insn.id == x86.X86_INS_INT3:
            break
    return out


@dataclass
class Signature:
    pattern: str
    ops: list[str]
    note: str = ""


def _count(img: pe.Image, toks: list[int | None], limit: int = 2) -> int:
    p = Pattern(tuple(toks))
    n = 0
    for start, end in img.scan_ranges():
        n += len(p.find(img.data, start, end, limit - n))
        if n >= limit:
            break
    return n


def make_signature(md, img: pe.Image, rva: int, funcs: Functions | None = None,
                   min_len: int = 12, max_len: int = 64, struct_fallback: bool = False,
                   func_ops: bool = False) -> Signature | None:
    """A pattern that matches exactly once and leads to `rva`: from `rva` itself, else from an
    instruction up to 64 bytes before it in the same function, with an `add` op.

    With `func_ops`, first a signature that needs no byte distance inside the function (`func_signature`): the
    function's one string use or its first bytes, then `func_start` and `find_in_func`. Those need CDAL 0.8, so a
    caller that keeps one signature for older cdal.dll asks for both.

    Short jump distances and stack frame sizes and displacements are wildcards (`_wild_ranges`), so a
    signature survives a patch that only gave the function another local or moved a branch target a few bytes.
    Struct field displacements stay fixed bytes (PF-005). With `struct_fallback` (function and data sites
    only, never code or offset sites), a second pass also takes those out when the first finds no unique
    pattern."""
    if md is None:
        return None
    if func_ops and (sig := func_signature(md, img, rva, funcs)) is not None:
        return sig
    anchors = [rva]
    start = funcs.containing(rva) if funcs else None
    if start is not None and start < rva:
        bounds = [i.address for i in md.disasm(img.data[start:rva], start)]
        anchors += [a for a in reversed(bounds) if rva - 64 <= a < rva]
    for struct_disp in ((False, True) if struct_fallback else (False,)):
        for a in anchors:
            toks: list[int | None] = []
            for insn in md.disasm(img.data[a : a + max_len + 15], a):
                t = _insn_tokens(insn, wild_rel8=True, wild_stack=True, wild_struct_disp=struct_disp)
                if len(toks) + len(t) > max_len:
                    break
                toks += t
                fixed = sum(x is not None for x in toks)
                if len(toks) >= min_len and fixed >= 8 and toks[0] is not None and _count(img, toks) == 1:
                    while toks and toks[-1] is None:
                        toks.pop()
                    ops = [] if a == rva else [f"add {rva - a:#x}"]
                    note = "" if a == rva else f"anchored {rva - a} bytes before the site"
                    if struct_disp:
                        note = (note + "; " if note else "") + "struct displacements wildcarded"
                    return Signature(str(Pattern(tuple(toks))), ops, note)
                if insn.mnemonic in ("ret", "int3", "jmp") and a + len(toks) > rva:
                    break  # don't run into the next function
    return None


FUNC_PATTERN_FIXED = 6  # fixed bytes a find_in_func pattern needs, at least


def function_pattern(md, img: pe.Image, rva: int, max_len: int = 64) -> str | None:
    """The shortest pattern of whole instructions from `rva` that matches once in the function holding it (its
    .pdata parts, as find_in_func scans them), with what a relink moves as wildcards; None if there is none."""
    if md is None:
        return None
    from .pattern import Pattern, function_parts

    parts, why = function_parts(img, rva)
    if why or not any(lo <= rva < hi for lo, hi in parts):
        return None
    hi = next(h for lo, h in parts if lo <= rva < h)
    toks: list[int | None] = []
    for insn in md.disasm(img.data[rva:min(hi, rva + max_len + 15)], rva):
        t = _insn_tokens(insn, wild_rel8=True)
        if len(toks) + len(t) > max_len:
            break
        toks += t
        while toks and toks[-1] is None:
            toks.pop()
        if toks and toks[0] is not None and sum(x is not None for x in toks) >= FUNC_PATTERN_FIXED:
            p = Pattern(tuple(toks))
            hits: list[int] = []
            for lo, h in parts:
                hits += p.find(img.data, lo, h, 2 - len(hits))
                if len(hits) >= 2:
                    break
            if hits == [rva]:
                return str(p)
        if insn.mnemonic in ("ret", "int3"):
            break
    return None


def string_anchor(img: pe.Image, start: int) -> str | None:
    """A `str` signature whose `func_start` leads to the function at `start`: a string the function loads with a
    lea, in the image once and loaded by that one lea. The earliest such lea wins; None if there is none."""
    from .pattern import _LEA_RIP, function_parts, prefetch_strings, resolve_signature, string_bytes

    parts, why = function_parts(img, start)
    if why:
        return None
    d = img.data
    texts: list[str] = []
    for lo, hi in parts:
        for m in _LEA_RIP.finditer(d, lo, hi):
            t = m.start() + 7 + struct.unpack_from("<i", d, m.start() + 3)[0]
            if not 0 <= t < len(d) or m.start() + 7 > hi:
                continue
            end = d.find(b"\0", t, t + 1025)
            if end - t < 8:
                continue
            try:
                text = d[t:end].decode("utf-8")
            except UnicodeDecodeError:
                continue
            if text != text.strip() or not text.isprintable():
                continue
            try:
                string_bytes("str " + text)
            except PatternError:
                continue
            texts.append("str " + text)
    if not texts:
        return None
    prefetch_strings(img, texts)
    for text in texts:
        r = resolve_signature(img, text, parse_ops(["func_start"]))
        if r.ok and r.value == start:
            return text
    return None


def func_signature(md, img: pe.Image, rva: int, funcs: Functions | None = None) -> Signature | None:
    """A signature that reaches `rva` without a byte distance inside its function: the function's one string use
    (`str ...; func_start`) or a pattern at its start, then `find_in_func` to the instruction at `rva` when that is
    not the start. Checked to resolve to `rva`; None when there is none. Needs CDAL 0.8."""
    from .pattern import func_start

    start, why = func_start(img, rva)
    if why:
        return None
    ops: list[str] = []
    text = string_anchor(img, start)
    if text is not None:
        pattern, ops, note = text, ["func_start"], "through the function's one string use"
    else:
        sig = make_signature(md, img, start, funcs)
        if sig is None or sig.ops:
            return None
        pattern, note = sig.pattern, "from the function's start"
    if rva != start:
        p = function_pattern(md, img, rva)
        if p is None:
            return None
        ops = ops + [f"find_in_func {p}"]
        note += ", then the one match of its bytes in the function"
    r = resolve_signature(img, pattern, parse_ops(ops))
    if not r.ok or r.value != rva:
        return None
    return Signature(pattern, ops, note)


# --- Sites --------------------------------------------------------------------------------------------

@dataclass
class Site:
    rva: int
    how: str                    # hook | patch | pattern
    mod: str                    # the file the site belongs to
    detail: str = ""            # jump kind, detour, or the pattern
    function: int | None = None
    refs: list[int] = field(default_factory=list)
    clean: str = ""
    pattern: str = ""           # the mod's own pattern, for pattern sites
    covered: list[dict] = field(default_factory=list)   # existing ids at this address
    inside: dict | None = None  # existing function id whose body holds the site
    proposal: dict | None = None
    slot_at: int | None = None  # how "slot": the pointer the mod swapped, in a vtable or table of callbacks


def _hexs(b: bytes) -> str:
    return " ".join(f"{x:02X}" for x in b)


def load_collect(paths: list[Path]) -> tuple[dict, list[dict]]:
    """Merges hooks-*.json files from CDAL.Collector.asi. Returns (first header, sites)."""
    head, sites, seen = None, [], set()
    for p in paths:
        doc = json.loads(p.read_text(encoding="utf-8-sig"))
        if doc.get("cdal_collect") != COLLECT_FORMAT:
            raise ValueError(f"{p}: not a CDAL.Collector file (cdal_collect {COLLECT_FORMAT})")
        if head and (doc["pe_timestamp"], doc["size_of_image"]) != (head["pe_timestamp"], head["size_of_image"]):
            raise ValueError(f"{p}: from a different game build than {paths[0]}")
        head = head or doc
        for s in doc.get("sites", []):
            key = (s["rva"], s.get("owner"))
            if key not in seen:
                seen.add(key)
                sites.append(s)
    return head or {}, sites


def collect_sites(collected: list[dict], mods: list[str], all_owners: bool,
                  protector=None) -> tuple[list[Site], dict]:
    """Sites from the collector that belong to the mod. Changes no module claims are kept unless the
    protector makes them (see PROTECTOR_SECTIONS and protector_code, passed as `protector`) or they
    were there before any mod could hook."""
    names = {Path(m).name.lower() for m in mods}
    out, skipped = [], {"other_mods": 0, "protector": 0, "early": 0}
    for s in collected:
        owner = s.get("owner") or ""
        cdal_owners = s.get("cdal_owners") or []
        mine = all_owners or owner.lower() in names or any(o.lower() in names for o in cdal_owners)
        unowned = not owner or owner.lower() in ("crimsondesert.exe", "game")
        if unowned and not all_owners:
            at = (int(s["rva"], 0), int(s.get("jump_at") or s["rva"], 0))
            if s.get("section") in PROTECTOR_SECTIONS or (protector and all(protector(a) for a in at)):
                skipped["protector"] += 1
                continue
            if s.get("early"):
                skipped["early"] += 1
                continue
            mine = True  # a byte patch: with only this mod installed, it is this mod's
        if not mine:
            skipped["other_mods"] += 1
            continue
        rva = int(s.get("jump_at") or s["rva"], 0)
        detail = s.get("jump") or "bytes changed"
        if owner and not unowned:
            detail += f" to {owner}" + (f"+{s['owner_offset']}" if s.get("owner_offset") else "")
        if cdal_owners:
            detail += " (through cdal.dll, owner " + ", ".join(cdal_owners) + ")"
        if s.get("slot"):
            # The site is the game function the slot held; which table and slot is filled in by classify.
            out.append(Site(int(s["target"], 0), "slot", owner if not unowned else "?", detail, slot_at=rva))
            continue
        out.append(Site(rva, "hook" if s.get("jump") else "patch", owner if not unowned else "?",
                        detail, clean=s.get("clean", "")))
    return out, skipped


def _code_pointer(img: pe.Image, at: int) -> int | None:
    """The code RVA the 8 bytes at `at` point to, or None."""
    if not img.contains(at, 8):
        return None
    t = struct.unpack_from("<Q", img.data, at)[0] - header_base(img)
    return t if any(lo <= t < hi for lo, hi in img.scan_ranges()) else None


def table_of(img: pe.Image, slot_at: int) -> tuple[int, int, str | None]:
    """(table start, slot number, the class's decorated name or None) for the pointer at `slot_at`: the
    run of code pointers it is in, and the class whose RTTI complete object locator sits before it."""
    q = slot_at
    while slot_at - q < 8 * 4096 and _code_pointer(img, q - 8) is not None:
        q -= 8
    name = None
    if img.contains(q - 8, 8):
        col = struct.unpack_from("<Q", img.data, q - 8)[0] - header_base(img)
        if img.contains(col, 24):
            sig, offset, _, td, _, self_rva = struct.unpack_from("<6I", img.data, col)
            if (sig, offset, self_rva) == (1, 0, col):
                name = _read_name(img.data, td)
    return q, (slot_at - q) // 8, name


def _class_part(decorated: str) -> str:
    """`.?AVPlayerFrame@ui@pa@@` -> `PlayerFrame`, for a proposed name."""
    core = decorated[4:].split("@")[0] if decorated.startswith(".?A") else decorated
    return re.sub(r"[^A-Za-z0-9_]", "_", core) or "Class"


_RIP_MODRM = frozenset((0x05, 0x0D, 0x15, 0x1D, 0x25, 0x2D, 0x35, 0x3D))
SAME_TARGET_MAX = 400  # matches looked at


def _loaded_at(tokens: list) -> int | None:
    """Where a pattern's only load or store of a 64-bit register at a wildcarded RIP-relative address keeps its
    4-byte displacement, or None when it has none or several."""
    at = [k for k in range(3, len(tokens) - 3)
          if tokens[k:k + 4] == [None] * 4 and tokens[k - 1] in _RIP_MODRM and tokens[k - 2] in (0x8B, 0x8D, 0x89)
          and tokens[k - 3] is not None and 0x48 <= tokens[k - 3] <= 0x4F and (k + 4 == len(tokens) or tokens[k + 4] is not None)]
    return at[0] if len(at) == 1 else None


def same_target(img: pe.Image, text: str) -> tuple[int, int] | None:
    """(address, matches) when a pattern matches more than once and every match loads the same one address, so it
    doesn't matter which match the mod takes (PF-061). None otherwise."""
    p = Pattern.parse(text)
    k = _loaded_at(list(p.tokens))
    if k is None:
        return None
    hits: list[int] = []
    for a, b in img.scan_ranges():
        hits += p.find(img.data, a, b, SAME_TARGET_MAX)
    if not 2 <= len(hits) < SAME_TARGET_MAX:
        return None
    to = {x + k + 4 + int.from_bytes(img.data[x + k:x + k + 4], "little", signed=True) for x in hits}
    target = next(iter(to))
    return (target, len(hits)) if len(to) == 1 and 0 <= target < len(img.data) else None


def pattern_sites(img: pe.Image, md, mod: Path) -> tuple[list[Site], list[dict]]:
    """Scans every byte pattern written in the mod's file. Returns (unique sites, other outcomes)."""
    out, other = [], []
    blob = mod.read_bytes()
    texts = find_patterns(blob)
    counted = spaced_patterns(blob)
    if mod.suffix.lower() == ".ct":
        ct = ct_patterns(blob.decode("utf-8", "replace"))
        texts += [p for p in ct if p not in texts]
        counted |= set(ct)
    for text in texts:
        r = resolve_signature(img, text, [])
        if not r.ok and r.error == "pattern is not unique" and (same := same_target(img, text)):
            out.append(Site(same[0], "pattern", mod.name, f"{text}; all {same[1]} matches load this address", pattern=text))
            continue
        if not r.ok:
            if text not in counted:
                continue  # hex with no spaces, an escape or a masked array: maybe another game version's (PF-054)
            n = r.matches
            if r.error == "pattern is not unique":
                p = Pattern.parse(text)
                n = sum(len(p.find(img.data, a, b, 50)) for a, b in img.scan_ranges())
            other.append({"pattern": text, "result": r.error, "matches": n})
            continue
        at = r.value
        refs = [x for x in references(md, img, at, len(Pattern.parse(text))) if 0 <= x < len(img.data)]
        out.append(Site(at, "pattern", mod.name, text, refs=refs, pattern=text))
    return out, other


def _values_by_address(build: sourcedb.Build, db: sourcedb.SourceDB) -> dict[int, list[dict]]:
    ids = db.by_id()
    out: dict[int, list[dict]] = {}
    for sid, v in build.values.items():
        s = ids.get(sid)
        if s and s.kind != "offset" and not s.retired:
            out.setdefault(v.value, []).append({"id": sid, "name": s.name, "kind": s.kind})
    return out


def classify(sites: list[Site], img: pe.Image, md, funcs: Functions, db: sourcedb.SourceDB,
             build: sourcedb.Build | None, mod_name: str, reuse: dict[int, dict] | None = None) -> None:
    """Which ids cover each site, and a proposal for each site none does. `reuse`: proposals already
    written for these sites on this exe (by address), kept instead of looking for a signature again."""
    by_addr = _values_by_address(build, db) if build else {}
    used_names = {s.name for s in db.symbols}
    reuse = reuse or {}
    for s in sites:
        s.function = funcs.containing(s.rva)
        if not s.clean:
            s.clean = _hexs(img.data[s.rva : s.rva + 16])
        table = slot = cls = None
        if s.slot_at is not None:
            table, slot, cls = table_of(img, s.slot_at)
            vt = [h for h in by_addr.get(table, []) if h["kind"] == "vtable"]
            where = f"slot {slot} of " + (f"the vtable of {cls}" if cls else f"the table at 0x{table:X}")
            if vt:
                where += f" (CDAL id {vt[0]['id']} `{vt[0]['name']}`)"
            if where not in s.detail:
                s.detail += f": {where}, pointer at 0x{s.slot_at:X}"
        hits = list(by_addr.get(s.rva, []))
        for r in s.refs:
            hits += [h for h in by_addr.get(r, []) if h["kind"] in ("function", "data", "vtable")]
        s.covered = hits
        if s.function is not None and s.function != s.rva:
            fn = [h for h in by_addr.get(s.function, []) if h["kind"] == "function"]
            s.inside = {**fn[0], "offset": f"0x{s.rva - s.function:X}"} if fn else None
        if hits:
            continue
        if s.rva in reuse and reuse[s.rva]["name"] not in used_names:
            s.proposal = reuse[s.rva]
            used_names.add(s.proposal["name"])
            continue
        kind = "function" if s.function == s.rva or s.slot_at is not None else "code"
        sig = None
        if cls:
            # A virtual function: its class's vtable, then the slot, like CDAL's other slot-based ids.
            ops = [f"ptr {8 * slot:#x}"]
            r = resolve_signature(img, "rtti " + cls, parse_ops(ops))
            if r.ok and r.value == s.rva:
                sig = Signature("rtti " + cls, ops, f"slot {slot} of the vtable of {cls}")
        # A pattern written for this build with the right bytes wildcarded; the mod's own pattern otherwise.
        sig = sig or make_signature(md, img, s.rva, funcs)
        if not sig and s.pattern:
            sig = Signature(s.pattern, [], "the mod's own pattern")
        # A second signature without byte distances inside the function, for cdal.dll 0.8 and later; the first one
        # stays the fallback for older ones (validate wants one).
        extra = func_signature(md, img, s.rva, funcs) if sig and (sig.ops or sig.note.startswith("the mod")) else None
        base = f"Sub_{s.function:X}" if s.function is not None else "Site"
        if cls:
            base = f"{_class_part(cls)}_Slot{slot}"
        elif s.slot_at is not None:
            base = f"Sub_{s.rva:X}"
        name = f"Unnamed::{base}" if kind == "function" else f"Unnamed::{base}_{s.rva:X}"
        while name in used_names:
            name += "_"
        used_names.add(name)
        where = (f"in {s.inside['name']} +{s.inside['offset']}" if s.inside else
                 f"in the function at 0x{s.function:X} +0x{s.rva - s.function:X}" if s.function is not None
                 and s.function != s.rva else "")
        s.proposal = {
            "name": name,
            "kind": kind,
            "description": "",
            "evidence": f"{s.how} by {mod_name} ({s.mod}): {s.detail}" + (f", {where}" if where else ""),
            "rva": f"0x{s.rva:X}",
            "function": f"0x{s.function:X}" if s.function is not None else None,
            "signatures": ([{"pattern": sig.pattern, "ops": sig.ops, "source": f"{mod_name} (cdal request)"}]
                           + ([{"pattern": extra.pattern, "ops": extra.ops, "source": f"{mod_name} (cdal request)"}]
                              if extra else []))
            if sig else [],
            "note": sig.note if sig else "no unique signature found; a maintainer writes one",
        }


# --- The request ------------------------------------------------------------------------------------

def build_request(db: sourcedb.SourceDB, image: Path | pe.Image, mods: list[Path], collect: list[Path], mod_name: str,
                  author: str = "", all_owners: bool = False) -> dict:
    img = image if isinstance(image, pe.Image) else pe.load_image(image)
    md = _disassembler()
    funcs = Functions(img)
    build = next((b for b in db.builds if (b.pe_timestamp, b.size_of_image) == (img.timestamp, img.size_of_image)),
                 None)
    head, collected = load_collect(collect) if collect else ({}, [])
    if head and (int(head["pe_timestamp"], 0), int(head["size_of_image"], 0)) != (img.timestamp, img.size_of_image):
        raise ValueError("the collector ran on a different CrimsonDesert.exe than the one given with --image")
    sites, skipped = collect_sites(collected, [m.name for m in mods], all_owners, protector_code(img, funcs))
    unmatched: list[dict] = []
    for m in mods:
        found, other = pattern_sites(img, md, m)
        sites += found
        unmatched += [{**o, "mod": m.name} for o in other]
    # One entry per address; a hook and the mod's pattern for the same place are the same request.
    merged: dict[int, Site] = {}
    for s in sites:
        if s.rva in merged:
            prev = merged[s.rva]
            prev.detail += f"; {s.how}: {s.detail}"
            if s.how == "pattern":
                prev.pattern, prev.refs, prev.how = s.pattern, s.refs, "pattern" if prev.how == "pattern" else prev.how
            continue
        merged[s.rva] = s
    sites = sorted(merged.values(), key=lambda s: s.rva)
    classify(sites, img, md, funcs, db, build, mod_name)
    return {
        "cdal_request": REQUEST_FORMAT,
        "mod": mod_name,
        "author": author,
        "files": [m.name for m in mods],
        "build": build.build if build else None,
        "pe_timestamp": f"0x{img.timestamp:08X}",
        "size_of_image": f"0x{img.size_of_image:X}",
        "collector": {"used": bool(collect), "modules": head.get("modules", []), "skipped": skipped,
                      "seconds": head.get("seconds")} if collect else {"used": False},
        "disassembler": md is not None,
        "sites": [_site_json(s) for s in sites],
        "unmatched_patterns": unmatched,
    }


def _site_json(s: Site) -> dict:
    return {
        "rva": f"0x{s.rva:X}", "how": s.how, "mod": s.mod, "detail": s.detail,
        "function": f"0x{s.function:X}" if s.function is not None else None,
        "clean": s.clean, "covered": s.covered, "inside": s.inside, "proposal": s.proposal,
        "pattern": s.pattern, "refs": [f"0x{r:X}" for r in s.refs],
        **({"slot": f"0x{s.slot_at:X}"} if s.slot_at is not None else {}),
    }


def recover(db: sourcedb.SourceDB, img: pe.Image, req: dict, funcs: Functions | None = None, md=None) -> dict:
    """The same request against a newer CDAL database, without scanning the mod's patterns again: the
    addresses they found on this exe stay the same, only which ids cover them changes. A site that an id
    covers now loses its proposal; one that lost its id gets a proposal (and a signature) again. `req` is a
    request `build_request` wrote for the same files and the same exe."""
    if (req.get("pe_timestamp"), req.get("size_of_image")) != (f"0x{img.timestamp:08X}", f"0x{img.size_of_image:X}"):
        raise ValueError("the request was made on another CrimsonDesert.exe")
    md = md if md is not None else _disassembler()
    funcs = funcs or Functions(img)
    build = next((b for b in db.builds if (b.pe_timestamp, b.size_of_image) == (img.timestamp, img.size_of_image)),
                 None)
    sites, old = [], {}
    for j in req["sites"]:
        s = Site(int(j["rva"], 16), j["how"], j["mod"], j.get("detail", ""), clean=j.get("clean", ""),
                 slot_at=int(j["slot"], 16) if j.get("slot") else None)
        if "refs" in j:
            s.pattern, s.refs = j.get("pattern", ""), [int(r, 16) for r in j["refs"]]
        elif s.how == "pattern":
            # Written before requests kept the pattern: it is the detail (the last one when two patterns
            # found the same place), and the references are read again from the code it covers.
            s.pattern = s.detail.rsplit("; pattern: ", 1)[-1]
            try:
                n = len(Pattern.parse(s.pattern))
            except PatternError:
                n = 0
            s.refs = [x for x in references(md, img, s.rva, n) if 0 <= x < len(img.data)] if n else []
        sites.append(s)
        if j.get("proposal"):
            old[s.rva] = j["proposal"]
    classify(sites, img, md, funcs, db, build, req.get("mod", ""), reuse=old)
    return {**req, "build": build.build if build else None, "sites": [_site_json(s) for s in sites]}


def markdown(req: dict) -> str:
    """The issue text: what is covered already, what is new, and the entries to add."""
    sites = req["sites"]
    new = [s for s in sites if s["proposal"]]
    covered = [s for s in sites if s["covered"]]
    out = [f"### ID request for {req['mod']}" + (f" by {req['author']}" if req.get("author") else ""), ""]
    out.append(f"Game exe: {req['build'] or 'a build CDAL does not know yet'} (PE timestamp `{req['pe_timestamp']}`, "
               f"SizeOfImage `{req['size_of_image']}`). Files: {', '.join(f'`{f}`' for f in req['files']) or '-'}.")
    col = req["collector"]
    if col.get("used"):
        sk = col.get("skipped", {})
        out.append(f"In-game collector: ran {col.get('seconds') or '?'} s; ignored {sk.get('other_mods', 0)} changes by "
                   f"other mods and {sk.get('protector', 0) + sk.get('early', 0)} by the game's protector.")
    else:
        out.append("In-game collector: not used (patterns from the mod's files only).")
    out += ["", f"**{len(new)} new** {'ID' if len(new) == 1 else 'IDs'} needed, "
                f"**{len(covered)}** already in CDAL.", ""]
    if covered:
        out += ["#### Already in CDAL", "", "| Address | How the mod uses it | CDAL ID |", "|---|---|---|"]
        for s in covered:
            ids = ", ".join(f"{c['id']} `{c['name']}`" for c in s["covered"])
            out.append(f"| `{s['rva']}` | {s['how']}: {_cell(s['detail'])} | {ids} |")
        out.append("")
    if new:
        out += ["#### New", "", "| Address | Kind | How the mod uses it | Where | Signature |", "|---|---|---|---|---|"]
        for s in new:
            p = s["proposal"]
            where = (f"{s['inside']['name']} +{s['inside']['offset']}" if s["inside"] else
                     f"function `{s['function']}`" if s["function"] and s["function"] != s["rva"] else "")
            sig = p["signatures"][0] if p["signatures"] else None
            sig_text = f"`{sig['pattern']}`" + (f" {'; '.join(sig['ops'])}" if sig and sig["ops"] else "") if sig \
                else p["note"]
            out.append(f"| `{s['rva']}` | {p['kind']} | {s['how']}: {_cell(s['detail'])} | {where} | {sig_text} |")
        out.append("")
    if req["unmatched_patterns"]:
        bad = req["unmatched_patterns"]
        out += [f"<details><summary>{len(bad)} patterns in the mod's files did not give one address</summary>", "",
                "| Pattern | Result |", "|---|---|"]
        for u in bad[:60]:
            out.append(f"| `{u['pattern']}` | {u['result']} ({u['matches']} matches) |")
        out += ["", "</details>", ""]
    out += ["<details><summary>request.json (read by <code>cdal request-import</code>)</summary>", "", "```json",
            json.dumps(req, indent=1), "```", "", "</details>"]
    return "\n".join(out) + "\n"


def _cell(text: str) -> str:
    return text.replace("|", "/").replace("\n", " ")


# Field ids and labels of .github/ISSUE_TEMPLATE/request-id.yml, and its "Kind" options.
FORM_LABELS = {
    "what": "What the address is",
    "kind": "Kind",
    "game": "Game version",
    "pattern": "Your byte pattern (if you have one)",
    "rva": "Address on that game version (if you have it)",
    "mod": "Your mod",
    "tool_output": "Output of the ID request tool (if you ran it)",
}
KIND_OPTIONS = {
    "function": "function (a function's first byte, to call or hook it)",
    "code": "code (an instruction inside a function, for a mid-function hook or a byte patch)",
    "data": "data (a global variable, often a pointer to a manager object)",
    "vtable": "vtable (a class's virtual function table)",
    "offset": "offset (a number, usually a field offset inside a struct)",
}


def issue_title(req: dict) -> str:
    new = sum(1 for s in req["sites"] if s["proposal"])
    return f"ID request: {req['mod']} ({new} new {'ID' if new == 1 else 'IDs'})"


def issue_fields(req: dict) -> dict[str, str]:
    """Values for the request-id.yml issue form, by field id. tool_output is request.md."""
    new = [s for s in req["sites"] if s["proposal"]]
    kinds = sorted({s["proposal"]["kind"] for s in new})
    lines = []
    for s in new:
        p = s["proposal"]
        desc = p["description"] or "(please describe)"
        lines.append(f"- {s['rva']} ({p['kind']}): {desc}")
    sigs = [f"{s['rva']}: {p['signatures'][0]['pattern']}" + (f" ; {'; '.join(p['signatures'][0]['ops'])}"
                                                            if p["signatures"][0]["ops"] else "")
            for s in new for p in [s["proposal"]] if p["signatures"]]
    return {
        "what": "\n".join([f"{len(new)} new {'ID' if len(new) == 1 else 'IDs'} for {req['mod']}, found by the ID "
                            "request tool:"] + lines),
        "kind": KIND_OPTIONS[kinds[0]] if len(kinds) == 1 else "not sure",
        "game": f"exe {req['build']}" if req["build"] else
                f"unknown exe (PE timestamp {req['pe_timestamp']}, SizeOfImage {req['size_of_image']})",
        "pattern": "\n".join(sigs),
        "rva": ", ".join(s["rva"] for s in new),
        "mod": req["mod"] + (f" by {req['author']}" if req.get("author") else ""),
    }


def issue_body(req: dict) -> str:
    """The whole issue as the form would have written it: one section per field."""
    fields = {**issue_fields(req), "tool_output": markdown(req)}
    out = []
    for fid, label in FORM_LABELS.items():
        value = fields.get(fid) or "_No response_"
        if fid == "pattern" and fields.get(fid):
            value = "```text\n" + value + "\n```"
        out += [f"### {label}", "", value, ""]
    return "\n".join(out)


# --- Maintainer side: request.json into db/symbols --------------------------------------------------

def import_request(db: sourcedb.SourceDB, req: dict, into: str, names: dict[str, str] | None = None) -> list[dict]:
    """Adds every proposed entry as a new symbol in db/symbols/<into>, and its address to the build file
    of the exe the request was made on. Checks each signature still gives that address. Returns the
    entries written."""
    if req.get("cdal_request") != REQUEST_FORMAT:
        raise ValueError("not a CDAL request (cdal_request 1)")
    names = names or {}
    path = db.root / "symbols" / into
    doc = json.loads(path.read_text(encoding="utf-8")) if path.exists() else {"symbols": []}
    taken = {s.name for s in db.symbols} | {s["name"] for s in doc["symbols"]}
    next_id = db.next_id()
    build = next((b for b in db.builds if b.build == req.get("build")), None)
    if build and "pe_timestamp" in req:
        # The addresses belong to the exe the request was made on: never file them under another one.
        fp = (int(str(req["pe_timestamp"]), 0), int(str(req["size_of_image"]), 0))
        if fp != (build.pe_timestamp, build.size_of_image):
            raise ValueError(f"the request names build {build.build}, but its exe (PE timestamp {req['pe_timestamp']}, "
                             f"SizeOfImage {req['size_of_image']}) is not that build's")
    written = []
    for s in req["sites"]:
        p = s.get("proposal")
        if not p:
            continue
        name = names.get(s["rva"], p["name"])
        if name in taken:
            raise ValueError(f"name {name} is already in the database")
        if not sourcedb.NAME_RE.match(name):
            raise ValueError(f"bad name {name}: use Class::member")
        taken.add(name)
        desc = p.get("description") or ""
        evidence = p.get("evidence") or ""
        entry = {"id": next_id, "name": name, "kind": p["kind"],
                 "description": (desc + (" " if desc else "") + f"[{evidence}]").strip(),
                 "seen_in": req.get("build") or "", "signatures": p.get("signatures", [])}
        doc["symbols"].append(entry)
        written.append({**entry, "rva": s["rva"]})
        next_id += 1
    path.write_text(json.dumps(doc, indent=2) + "\n", encoding="utf-8", newline="\n")
    if build and written:
        bpath = db.root / "builds" / build.file
        bdoc = json.loads(bpath.read_text(encoding="utf-8"))
        for w in written:
            bdoc["values"][str(w["id"])] = {"value": w["rva"], "status": "resolved"}
        bdoc["values"] = dict(sorted(bdoc["values"].items(), key=lambda kv: int(kv[0])))
        bpath.write_text(json.dumps(bdoc, indent=2) + "\n", encoding="utf-8", newline="\n")
    return written
