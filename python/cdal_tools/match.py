"""Cross-build function matching: where a function of one game build is in another, from the game's code alone.

Byte signatures stop matching when the compiler rewrites a function, even though it is still the same
function doing the same thing. On 1.0.0.3663 that lost 335 IDs at once. This module matches functions
the way BinDiff does, with nothing but the two executables:

1. Anchors that survive a recompile: classes by their RTTI name (vtable to vtable, slot i to slot i; a
   vtable that grew or shrank is aligned slot by slot, see `align_vtable_slots`), strings that only one
   function uses on both builds, and any pairs the caller already knows (IDs that resolved on both builds).
2. Propagation through the call graph: an unmatched function next to a matched pair (a caller or a
   callee of it) is matched to the function in the same place next to its partner, when it clearly
   scores best both ways (shared matched neighbours, shared strings, similar size).

Inside a matched pair, the two functions' instructions are aligned, which moves a code site, the
instruction that holds a struct offset, or an instruction that reads a global onto the new build.

Every pair carries how it was found; nothing here is a guess the caller can't check.
"""

from __future__ import annotations

import bisect
import difflib
import re
import struct
import threading
from collections import Counter, defaultdict
from dataclasses import dataclass, field

from . import gamestrings, pe, rtti
from .request import Functions

# A neighbour with more callers or callees than this (an allocator, a logging helper) says nothing about
# which of its callers a function is, so it doesn't propose candidates.
_HUB = 64
_MIN_STRING = 4
# Printable ASCII and UTF-8 (the game's developer messages and type descriptions are Korean UTF-8:
# about 11,000 of them on 1.0.0.3663, each usually used by one function).
_STRING = re.compile(rb"[\x20-\x7E\t\r\n\x80-\xF4]{%d,512}\x00" % _MIN_STRING)


def _text(m) -> bytes | None:
    b = m.group()[:-1]
    if max(b) >= 0x80:
        try:
            b.decode("utf-8")
        except UnicodeDecodeError:
            return None
    return b


def _numpy():
    import numpy as np
    return np


@dataclass
class Program:
    """One build's functions and the facts the matcher compares: calls, strings, sizes."""

    img: pe.Image
    funcs: Functions
    starts: list[int]                              # primary function starts, sorted
    size: dict[int, int]
    callees: dict[int, set[int]]
    callers: dict[int, set[int]]
    call_order: dict[int, list[int]]               # callees in the order the calls appear
    strings: dict[int, frozenset[bytes]]
    string_users: dict[bytes, set[int]]
    classes: list | None = None                    # rtti.dump, once it is needed
    slot_bodies: dict = field(default_factory=dict)  # vtable slot function -> its masked instructions
    slot_maps: dict = field(default_factory=dict)    # (rtti type, other build) -> vtable_slot_map result

    def containing(self, rva: int) -> int | None:
        return self.funcs.containing(rva)


def _code_ranges(img: pe.Image, funcs: Functions) -> list[tuple[int, int]]:
    """The executable sections that hold functions of the exception table (not the protector's own)."""
    np = _numpy()
    begins = np.array(funcs.begins, dtype=np.int64)
    out = []
    for s in img.sections:
        if not s.executable:
            continue
        lo, hi = s.rva, min(s.rva + s.size, len(img.data))
        n = int(((begins >= lo) & (begins < hi)).sum())
        if n:
            out.append((lo, hi))
    return out


def load(img: pe.Image, wide: bool = True) -> Program:
    np = _numpy()
    funcs = Functions(img)
    begins = np.array(funcs.begins, dtype=np.int64)
    ends = np.array(funcs.ends, dtype=np.int64)
    primary = np.array(funcs.primary, dtype=np.int64)
    starts = sorted(set(funcs.primary))
    start_arr = np.array(starts, dtype=np.int64)
    size: dict[int, int] = defaultdict(int)
    for b, e, p in zip(funcs.begins, funcs.ends, funcs.primary):
        size[p] += e - b

    def owner(pos):
        i = np.searchsorted(begins, pos, side="right") - 1
        ok = (i >= 0) & (pos < ends[np.maximum(i, 0)])
        return np.where(ok, primary[np.maximum(i, 0)], -1)

    data = img.data
    callees: dict[int, set[int]] = defaultdict(set)
    callers: dict[int, set[int]] = defaultdict(set)
    order: dict[int, list[int]] = defaultdict(list)
    str_refs: dict[int, set[bytes]] = defaultdict(set)
    code = _code_ranges(img, funcs)
    readonly = [(s.rva, min(s.rva + s.size, len(data))) for s in img.sections if not s.executable]

    def in_readonly(t):
        m = np.zeros(len(t), dtype=bool)
        for lo, hi in readonly:
            m |= (t >= lo) & (t < hi)
        return m

    for lo, hi in code:
        buf = np.frombuffer(data, dtype=np.uint8, count=hi - lo, offset=lo)
        # call rel32 / jmp rel32 to a function start
        for op in (0xE8, 0xE9):
            pos = np.nonzero(buf[: len(buf) - 5] == op)[0].astype(np.int64)
            if not len(pos):
                continue
            rel = np.frombuffer(data, dtype=np.uint8, count=0, offset=0)  # placeholder for typing
            idx = pos[:, None] + np.arange(1, 5)
            rel = buf[idx].astype(np.int64)
            rel = rel[:, 0] | (rel[:, 1] << 8) | (rel[:, 2] << 16) | (rel[:, 3] << 24)
            rel = np.where(rel >= 1 << 31, rel - (1 << 32), rel)
            at = pos + lo
            tgt = at + 5 + rel
            j = np.searchsorted(start_arr, tgt)
            hit = (j < len(start_arr)) & (start_arr[np.minimum(j, len(start_arr) - 1)] == tgt)
            at, tgt = at[hit], tgt[hit]
            src = owner(at)
            keep = (src >= 0) & (src != tgt)
            for s, t in zip(src[keep].tolist(), tgt[keep].tolist()):
                if t not in callees[s]:
                    order[s].append(t)
                callees[s].add(t)
                callers[t].add(s)
        # lea r64, [rip+disp32] (REX.W 8D, mod 00 rm 101): string references
        pos = np.nonzero(buf[1 : len(buf) - 6] == 0x8D)[0].astype(np.int64) + 1
        rex = buf[pos - 1]
        modrm = buf[pos + 1]
        pos = pos[((rex == 0x48) | (rex == 0x4C)) & ((modrm & 0xC7) == 0x05)]
        if len(pos):
            idx = pos[:, None] + np.arange(2, 6)
            d = buf[idx].astype(np.int64)
            d = d[:, 0] | (d[:, 1] << 8) | (d[:, 2] << 16) | (d[:, 3] << 24)
            d = np.where(d >= 1 << 31, d - (1 << 32), d)
            at = pos - 1 + lo
            tgt = at + 7 + d
            ok = in_readonly(tgt)
            at, tgt = at[ok], tgt[ok]
            src = owner(at)
            keep = src >= 0
            for s, t in zip(src[keep].tolist(), tgt[keep].tolist()):
                if t and data[t - 1] != 0:
                    continue
                m = _STRING.match(data, t, min(t + 513, len(data)))
                txt = _text(m) if m else None
                if txt is None and wide:
                    # UTF-16LE text (L"..."): the condition and editor descriptions, ~1,200 of them Korean
                    w = gamestrings._wide_at(data, t)
                    if w is not None:
                        txt = b"w:" + w.encode("utf-8")
                if txt:
                    str_refs[s].add(txt)
    strings = {f: frozenset(v) for f, v in str_refs.items()}
    users: dict[bytes, set[int]] = defaultdict(set)
    for f, ss in strings.items():
        for s in ss:
            users[s].add(f)
    return Program(img, funcs, starts, dict(size), dict(callees), dict(callers), dict(order), strings, dict(users))


@dataclass
class Pair:
    new: int
    how: str           # anchor kind or "calls"
    score: float = 0.0
    margin: float = 0.0
    twin: bool = False  # the old function has a lookalike, so callers alone told them apart


@dataclass
class Matching:
    old: Program
    new: Program
    pairs: dict[int, Pair] = field(default_factory=dict)       # old function start -> its pair
    back: dict[int, int] = field(default_factory=dict)         # new function start -> old
    conflicts: set[int] = field(default_factory=set)            # old functions anchors disagreed on
    twins: set[int] = field(default_factory=set)                # old functions with a lookalike (same calls, size)

    def add(self, o: int, n: int, how: str, score: float = 0.0, margin: float = 0.0) -> bool:
        if o in self.pairs or n in self.back or o in self.conflicts:
            return False
        self.pairs[o] = Pair(n, how, score, margin)
        self.back[n] = o
        return True


def _anchor_pairs(old: Program, new: Program, md=None) -> dict[str, list[tuple[int, int]]]:
    out: dict[str, list[tuple[int, int]]] = {"string": [], "rtti": [], "rtti-aligned": []}
    # strings only one function uses, on both builds
    for s, users in old.string_users.items():
        if len(users) == 1:
            nu = new.string_users.get(s)
            if nu and len(nu) == 1:
                out["string"].append((next(iter(users)), next(iter(nu))))
    # the same string set, unique on both builds
    def by_set(p: Program):
        c: dict[frozenset, list[int]] = defaultdict(list)
        for f, ss in p.strings.items():
            if len(ss) >= 2:
                c[ss].append(f)
        return {k: v[0] for k, v in c.items() if len(v) == 1}
    os_, ns_ = by_set(old), by_set(new)
    for k, f in os_.items():
        if k in ns_:
            out["string"].append((f, ns_[k]))
    # vtable slots, class by class: slot i to slot i where the vtable kept its size, else the slots a
    # per-class alignment pairs without doubt (align_vtable_slots)
    known = dict(out["string"])
    oc = {c.type: c for c in _classes(old)}
    nc = {c.type: c for c in _classes(new)}
    ostart, nstart = set(old.starts), set(new.starts)
    for t, c in oc.items():
        d = nc.get(t)
        if d is None or len(c.vtables) != len(d.vtables):
            continue
        for va, vb in zip(c.vtables, d.vtables):
            if va.offset != vb.offset:
                continue
            if va.slots == vb.slots:
                for a, b in zip(_slot_targets(old, va), _slot_targets(new, vb)):
                    if a in ostart and b in nstart:
                        out["rtti"].append((a, b))
                continue
            if md is None:
                md = _disassembler()
            for s in align_vtable_slots(old, new, va, vb, md, known):
                if s.confident and s.old_func in ostart and s.new_func in nstart:
                    out["rtti-aligned"].append((s.old_func, s.new_func))
    return out


# --- Vtables that grew or shrank -----------------------------------------------------------------------

@dataclass
class SlotMatch:
    """Slot `old` of a vtable on the old build is slot `new` of the class's vtable on the new build."""

    old: int
    new: int
    old_func: int
    new_func: int
    how: str            # "same size" | "same code" | "string" | "aligned"
    score: float        # 0..1, how alike the two slot functions are
    margin: float       # score minus the best other candidate for either slot (1.0 for an exact anchor)

    @property
    def confident(self) -> bool:
        """Unambiguous enough to anchor the call-graph matcher, and for `cdal patch-analyze --apply-safe`."""
        return self.how in ("same size", "same code", "string") or (self.score >= 0.9 and self.margin >= 0.25)


_SLOT_TOKENS = 160   # instructions of a slot function compared (the start is what tells near copies apart)
_SLOT_BAND = 6       # extra slots on either side of the shift the neighbouring anchors allow


def _slot_targets(p: Program, vt) -> list[int]:
    base = rtti.header_base(p.img)
    return [struct.unpack_from("<Q", p.img.data, vt.rva + 8 * k)[0] - base for k in range(vt.slots)]


def _slot_body(md, p: Program, f: int) -> tuple[str, ...]:
    """A slot function's instructions with addresses taken out (`_token`). A function without .pdata (most
    stubs) ends at the first int3, or at a ret that padding or another function follows."""
    hit = p.slot_bodies.get(f)
    if hit is not None:
        return hit
    parts = p.funcs.parts(f)
    toks: list[str] = []
    if parts:
        for lo, hi in parts:
            for insn in md.disasm(p.img.data[lo:hi], lo):
                toks.append(_token(insn))
                if len(toks) >= 4 * _SLOT_TOKENS:
                    break
    else:
        starts = set(p.starts)
        for insn in md.disasm(p.img.data[f:f + 0x400], f):
            if insn.mnemonic == "int3":
                break
            toks.append(_token(insn))
            end = insn.address + insn.size
            if insn.mnemonic.startswith("ret") and (p.img.data[end:end + 1] == b"\xCC" or end in starts):
                break
            if insn.mnemonic == "jmp" and not insn.op_str.startswith("qword") and len(toks) == 1:
                break  # a thunk
    out = p.slot_bodies[f] = tuple(toks)
    return out


def _slot_sim(md, old: Program, new: Program, a: int, b: int, known: dict[int, int], cache: dict) -> float:
    """How alike old slot function `a` and new slot function `b` are: their masked instructions, sizes,
    strings and the callees already paired. 1.0 for the same masked code."""
    key = (a, b)
    hit = cache.get(key)
    if hit is not None:
        return hit
    ta, tb = _slot_body(md, old, a), _slot_body(md, new, b)
    if ta and ta == tb:
        cache[key] = 1.0
        return 1.0
    if not ta or not tb:
        cache[key] = 0.0
        return 0.0
    code = difflib.SequenceMatcher(None, ta[:_SLOT_TOKENS], tb[:_SLOT_TOKENS], autojunk=False).ratio()
    sa, sb = len(ta), len(tb)
    size = min(sa, sb) / max(sa, sb)
    xa, xb = old.strings.get(a, frozenset()), new.strings.get(b, frozenset())
    strings = len(xa & xb) / len(xa | xb) if xa or xb else code
    ca, cb = old.callees.get(a, set()), new.callees.get(b, set())
    paired = [known[x] for x in ca if x in known]
    calls = sum(1 for y in paired if y in cb) / len(paired) if paired else code
    s = 0.97 * (0.55 * code + 0.15 * size + 0.15 * strings + 0.15 * calls)  # below 1.0: not the same code
    cache[key] = s
    return s


def _increasing(pairs: list[tuple[int, int]]) -> list[tuple[int, int]]:
    """The longest chain of (old slot, new slot) pairs increasing in both."""
    pairs = sorted(set(pairs))
    tails: list[int] = []
    idx: list[int] = []
    prev = [-1] * len(pairs)
    for k, (_, j) in enumerate(pairs):
        pos = bisect.bisect_left(tails, j)
        if pos == len(tails):
            tails.append(j)
            idx.append(k)
        else:
            tails[pos] = j
            idx[pos] = k
        prev[k] = idx[pos - 1] if pos else -1
    out = []
    k = idx[-1] if idx else -1
    while k >= 0:
        out.append(pairs[k])
        k = prev[k]
    return out[::-1]


def align_vtable_slots(old: Program, new: Program, va, vb, md, known: dict[int, int] | None = None) -> list[SlotMatch]:
    """Which slot of vtable `vb` (new build) each slot of `va` (old build, the same class and subobject) became.

    A vtable of the same size keeps its slots 1:1. Otherwise: first the slots whose function has masked code
    that occurs once in each vtable, or a string that only one slot function of each vtable uses; the longest
    chain of those that keeps the slot order is kept. Between those anchors, the remaining slots are aligned
    in order (a monotonic alignment: a dynamic program over how alike the slot functions are, see
    `_slot_sim`), within a band around the shift the anchors on either side allow. Each aligned slot says how
    sure it is (`margin`: how much better it fits than the next best candidate for either slot), and only
    `confident` ones are used as anchors."""
    a, b = _slot_targets(old, va), _slot_targets(new, vb)
    if va.slots == vb.slots:
        return [SlotMatch(k, k, x, y, "same size", 1.0, 1.0) for k, (x, y) in enumerate(zip(a, b))]
    known = known or {}
    cache: dict = {}
    # 1. exact anchors: unique masked code, unique strings, functions already paired
    anchors: dict[tuple[int, int], str] = {}
    ca = Counter(_slot_body(md, old, f) for f in a)
    cb = Counter(_slot_body(md, new, f) for f in b)
    body_at_b = {}
    for j, f in enumerate(b):
        body_at_b.setdefault(_slot_body(md, new, f), j)
    for i, f in enumerate(a):
        body = _slot_body(md, old, f)
        if len(body) >= 2 and ca[body] == 1 and cb.get(body) == 1:
            anchors[(i, body_at_b[body])] = "same code"
    sa: dict[bytes, list[int]] = defaultdict(list)
    sb: dict[bytes, list[int]] = defaultdict(list)
    for i, f in enumerate(a):
        for s in old.strings.get(f, ()):
            sa[s].append(i)
    for j, f in enumerate(b):
        for s in new.strings.get(f, ()):
            sb[s].append(j)
    for s, iis in sa.items():
        jj = sb.get(s)
        if len(iis) == 1 and jj and len(jj) == 1:
            anchors.setdefault((iis[0], jj[0]), "string")
    pos_b = defaultdict(list)
    for j, f in enumerate(b):
        pos_b[f].append(j)
    for i, f in enumerate(a):
        g = known.get(f)
        if g is not None and len(pos_b.get(g, ())) == 1 and a.count(f) == 1:
            anchors.setdefault((i, pos_b[g][0]), "string")
    chain = _increasing(list(anchors))
    out: dict[int, SlotMatch] = {}
    for i, j in chain:
        out[i] = SlotMatch(i, j, a[i], b[j], anchors[(i, j)], 1.0, 1.0)
    # 2. the gaps between anchors, in order
    bounds = [(-1, -1)] + chain + [(len(a), len(b))]
    for (i0, j0), (i1, j1) in zip(bounds, bounds[1:]):
        gi, gj = list(range(i0 + 1, i1)), list(range(j0 + 1, j1))
        if not gi or not gj:
            continue
        lo = min(j0 - i0, j1 - i1) - _SLOT_BAND
        hi = max(j0 - i0, j1 - i1) + _SLOT_BAND

        def sim(i, j):
            if not lo <= j - i <= hi:
                return 0.0
            return _slot_sim(md, old, new, a[i], b[j], known, cache)

        n, m = len(gi), len(gj)
        dp = [[0.0] * (m + 1) for _ in range(n + 1)]
        for x in range(n - 1, -1, -1):
            for y in range(m - 1, -1, -1):
                s = sim(gi[x], gj[y])
                take = dp[x + 1][y + 1] + s if s >= 0.5 else -1.0
                dp[x][y] = max(take, dp[x + 1][y], dp[x][y + 1])
        x = y = 0
        while x < n and y < m:
            s = sim(gi[x], gj[y])
            if s >= 0.5 and dp[x][y] == dp[x + 1][y + 1] + s:
                i, j = gi[x], gj[y]
                rivals = [sim(i, jj) for jj in gj if jj != j] + [sim(ii, j) for ii in gi if ii != i]
                margin = s - max(rivals, default=0.0)
                out[i] = SlotMatch(i, j, a[i], b[j], "aligned", s, margin)
                x += 1
                y += 1
            elif dp[x][y] == dp[x + 1][y]:
                x += 1
            else:
                y += 1
    return [out[i] for i in sorted(out)]


def _class(p: Program, rtti_type: str):
    by = p.slot_maps.get("classes")
    if by is None:
        by = p.slot_maps["classes"] = {c.type: c for c in _classes(p)}
    return by.get(rtti_type)


def primary_slot_map(old: Program, new: Program, rtti_type: str, md=None) -> dict[int, SlotMatch]:
    """`vtable_slot_map` for the class's offset-0 vtable, the one an `rtti` signature resolves to."""
    c = _class(old, rtti_type)
    maps = vtable_slot_map(old, new, rtti_type, md)
    if c is None or not maps:
        return {}
    k = next((i for i, v in enumerate(c.vtables) if v.offset == 0), None)
    return maps[k] if k is not None else {}


def vtable_slot_map(old: Program, new: Program, rtti_type: str, md=None) -> list[dict[int, SlotMatch]]:
    """For the class with decorated name `rtti_type`, one {old slot: SlotMatch} per vtable (in rtti.dump
    order): where each slot of the old build's vtable is on the new build. Empty when the class is missing
    on either build or has a different number of vtables."""
    key = (rtti_type, id(new))
    hit = old.slot_maps.get(key)
    if hit is not None:
        return hit
    c, d = _class(old, rtti_type), _class(new, rtti_type)
    out: list[dict[int, SlotMatch]] = []
    if c is not None and d is not None and len(c.vtables) == len(d.vtables):
        md = md or _disassembler()
        kkey = ("unique strings", id(new))
        known = old.slot_maps.get(kkey)
        if known is None:
            known = old.slot_maps[kkey] = dict(_unique_string_pairs(old, new))
        for va, vb in zip(c.vtables, d.vtables):
            out.append({s.old: s for s in align_vtable_slots(old, new, va, vb, md, known)}
                       if va.offset == vb.offset else {})
    old.slot_maps[key] = out
    return out


def _unique_string_pairs(old: Program, new: Program) -> list[tuple[int, int]]:
    out = []
    for s, users in old.string_users.items():
        if len(users) == 1:
            nu = new.string_users.get(s)
            if nu and len(nu) == 1:
                out.append((next(iter(users)), next(iter(nu))))
    return out


def match(old: Program, new: Program, known: list[tuple[int, int]] = (), rounds: int = 12, log=None,
          md=None) -> Matching:
    """Matches the functions of `old` to `new`. `known` are (old start, new start) pairs taken as given."""
    m = Matching(old, new)
    votes: dict[int, Counter] = defaultdict(Counter)
    kinds: dict[tuple[int, int], set[str]] = defaultdict(set)
    anchors = _anchor_pairs(old, new, md)
    anchors["known"] = list(known)
    for how, lst in anchors.items():
        for a, b in lst:
            votes[a][b] += 1
            kinds[(a, b)].add(how)
    ostart, nstart = set(old.starts), set(new.starts)
    # an old function every anchor sends to one place (and nothing else sends there) is matched
    claimed: dict[int, set[int]] = defaultdict(set)
    for a, c in votes.items():
        for b in c:
            claimed[b].add(a)
    for a, c in votes.items():
        if a not in ostart:
            continue
        if len(c) == 1:
            b = next(iter(c))
            if b in nstart and len(claimed[b]) == 1:
                m.add(a, b, "+".join(sorted(kinds[(a, b)])), 1.0, 1.0)
        else:
            m.conflicts.add(a)
    if log:
        log(f"anchors: {len(m.pairs)} functions ({', '.join(f'{k} {len(v)}' for k, v in anchors.items())}), "
            f"{len(m.conflicts)} conflicting")
    m.twins = _twins(old)
    v = _Votes()
    fresh = [(a, p.new) for a, p in m.pairs.items()]
    for r in range(rounds):
        fresh = _propagate(m, v, fresh)
        if log:
            log(f"round {r + 1}: {len(fresh)} more, {len(m.pairs)} matched")
        if not fresh:
            break
    for o, p in m.pairs.items():
        p.twin = o in m.twins
    return m


def extend(m: Matching, known: list[tuple[int, int]], rounds: int = 12, log=None) -> Matching:
    """A copy of `m` with the `known` pairs added (where neither function is paired yet) and propagated
    through the call graph again. `m` itself is left as it was: the audit's second opinion keeps using the
    matcher's own answer, without the IDs' values as anchors."""
    e = Matching(m.old, m.new, {o: Pair(p.new, p.how, p.score, p.margin, p.twin) for o, p in m.pairs.items()},
                 dict(m.back), set(m.conflicts), set(m.twins))
    ostart, nstart = set(m.old.starts), set(m.new.starts)
    added = sum(1 for a, b in known if a in ostart and b in nstart and e.add(a, b, "known", 1.0, 1.0))
    v = _Votes()
    fresh = [(a, p.new) for a, p in e.pairs.items()]
    for r in range(rounds):
        fresh = _propagate(e, v, fresh)
        if log:
            log(f"with {added} known pairs, round {r + 1}: {len(fresh)} more, {len(e.pairs)} matched")
        if not fresh:
            break
    for o, p in e.pairs.items():
        p.twin = o in e.twins
    return e


@dataclass
class Shared:
    """Both builds loaded once, for `cdal patch-analyze`: the images, the matcher's view of each (Program),
    pack.CodeMap of each, one capstone and one Matching made without any ID's value as an anchor.
    `audit.audit`, `suggest.suggest` and `pack.sign` take it instead of loading the same things again."""

    old_img: pe.Image
    new_img: pe.Image
    md: object
    old_prog: Program
    new_prog: Program
    old_codemap: object
    new_codemap: object
    matching: Matching
    old_refs: dict[int, list] = field(default_factory=dict)
    new_refs: dict[int, list] = field(default_factory=dict)

    def refs_cache(self, img: pe.Image) -> dict[int, list] | None:
        if img is self.old_img:
            return self.old_refs
        if img is self.new_img:
            return self.new_refs
        return None

    @classmethod
    def build(cls, old_img: pe.Image, new_img: pe.Image, log=None) -> "Shared":
        from .pack import CodeMap

        say = log or (lambda s: None)
        md = _disassembler()
        say("indexing both builds' functions, calls and strings")
        old_p, new_p = load(old_img), load(new_img)
        say("matching functions (vtables that changed size are aligned slot by slot)")
        m = match(old_p, new_p, log=log, md=md)
        say("mapping leaf functions of both builds")
        return cls(old_img, new_img, md, old_p, new_p, CodeMap(old_img), CodeMap(new_img), m)


def _neighbours(p: Program, f: int):
    return p.callers.get(f, ()), p.callees.get(f, ())


def _score(m: Matching, o: int, n: int, votes: int) -> float:
    old, new = m.old, m.new
    so, sn = old.size.get(o, 1), new.size.get(n, 1)
    size = min(so, sn) / max(so, sn)
    a, b = old.strings.get(o, frozenset()), new.strings.get(n, frozenset())
    strings = len(a & b) / len(a | b) if a or b else 0.5
    co, cn = len(old.callees.get(o, ())), len(new.callees.get(n, ()))
    calls = min(co, cn) / max(co, cn) if co or cn else 1.0
    ko, kn = len(old.callers.get(o, ())), len(new.callers.get(n, ()))
    called = min(ko, kn) / max(ko, kn) if ko or kn else 1.0
    ins, outs = _neighbours(old, o)
    matched = sum(1 for u in ins if u in m.pairs) + sum(1 for u in outs if u in m.pairs)
    nb = votes / matched if matched else 0.0
    return 2.0 * nb + size + strings + 0.5 * calls + 0.5 * called + 0.05 * min(votes, 10)


class _Votes:
    """Votes for (old, new) candidate pairs from matched neighbours, added as pairs get matched."""

    def __init__(self):
        self.fwd: dict[int, Counter] = defaultdict(Counter)

    def add_pair(self, m: Matching, a: int, b: int) -> None:
        old, new = m.old, m.new
        for oa, nb in ((old.callees.get(a, ()), new.callees.get(b, ())),
                       (old.callers.get(a, ()), new.callers.get(b, ()))):
            if not oa or not nb or len(oa) > _HUB or len(nb) > _HUB:
                continue
            ua = [x for x in oa if x not in m.pairs and x not in m.conflicts]
            ub = [y for y in nb if y not in m.back]
            if not ua or not ub:
                continue
            for x in ua:
                c = self.fwd[x]
                for y in ub:
                    c[y] += 1


def _propagate(m: Matching, votes: _Votes, fresh: list[tuple[int, int]]) -> list[tuple[int, int]]:
    for a, b in fresh:
        votes.add_pair(m, a, b)
    best: dict[int, tuple[int, float, float]] = {}
    rev: dict[int, list[tuple[float, int]]] = defaultdict(list)
    for o in list(votes.fwd):
        if o in m.pairs:
            del votes.fwd[o]
            continue
        c = votes.fwd[o]
        for y in [y for y in c if y in m.back]:
            del c[y]
        if not c:
            continue
        scored = sorted(((_score(m, o, n, v), n) for n, v in c.most_common(32)), reverse=True)
        top, n = scored[0]
        second = scored[1][0] if len(scored) > 1 else 0.0
        best[o] = (n, top, top - second)
        for s, x in scored[:4]:
            rev[x].append((s, o))
    added = []
    for o, (n, s, margin) in best.items():
        if margin < 0.25 or s < 2.2:
            continue
        others = sorted(rev[n], reverse=True)
        if others[0][1] != o or (len(others) > 1 and others[0][0] - others[1][0] < 0.25):
            continue
        if m.add(o, n, "calls", s, margin):
            added.append((o, n))
    return added


# --- Inside a matched function ------------------------------------------------------------------------

def _disassembler():
    from capstone import CS_ARCH_X86, CS_MODE_64, Cs
    md = Cs(CS_ARCH_X86, CS_MODE_64)
    md.detail = True
    return md


_HEX = re.compile(r"0x[0-9a-f]+")
_RIP_OP = re.compile(r"rip \+ 0x[0-9a-f]+|rip - 0x[0-9a-f]+")
_LITE_MD = threading.local()


def _lite_disassembler():
    md = getattr(_LITE_MD, "md", None)
    if md is None:
        from capstone import CS_ARCH_X86, CS_MODE_64, Cs
        md = Cs(CS_ARCH_X86, CS_MODE_64)
        md.detail = False
        _LITE_MD.md = md
    return md


def _token_parts(mnemonic: str, op_str: str) -> str:
    """The instruction with addresses and large numbers taken out: what survives a relink."""
    ops = op_str
    if "rip" in ops:
        ops = _RIP_OP.sub("rip", ops)
    if mnemonic.startswith(("call", "j")):
        ops = "x"
    ops = _HEX.sub(lambda h: h.group() if int(h.group(), 16) < 0x10000 else "N", ops)
    return f"{mnemonic} {ops}"


def _token(insn) -> str:
    """The instruction with addresses and large numbers taken out: what survives a relink."""
    return _token_parts(insn.mnemonic, insn.op_str)


_INSNS: dict[tuple[int, int], list] = {}
_LITE_INSNS: dict[tuple[int, int], list[tuple[int, int, str, str]]] = {}
_LITE_TOKENS: dict[tuple[int, int], list[str]] = {}


def instructions(md, img: pe.Image, funcs: Functions, start: int) -> list:
    key = (id(img), start)
    hit = _INSNS.get(key)
    if hit is not None:
        return hit
    if len(_INSNS) > 4096:
        _INSNS.clear()
    out = _INSNS[key] = []
    for lo, hi in funcs.parts(start) or [(start, start + 0x1000)]:
        out.extend(md.disasm(img.data[lo:hi], lo))
    return out


def _lite_instructions(img: pe.Image, funcs: Functions, start: int) -> list[tuple[int, int, str, str]]:
    """Lightweight disassembly (`(address, size, mnemonic, op_str)`) without `CsInsn` or detail copies."""
    key = (id(img), start)
    hit = _LITE_INSNS.get(key)
    if hit is not None:
        return hit
    if len(_LITE_INSNS) > 16384:
        _LITE_INSNS.clear()
    md_lite = _lite_disassembler()
    out = _LITE_INSNS[key] = []
    for lo, hi in funcs.parts(start) or [(start, start + 0x1000)]:
        out.extend(md_lite.disasm_lite(img.data[lo:hi], lo))
    return out


def _lite_tokens(img: pe.Image, start: int, insns: list[tuple[int, int, str, str]]) -> list[str]:
    key = (id(img), start)
    hit = _LITE_TOKENS.get(key)
    if hit is None or len(hit) != len(insns):
        if len(_LITE_TOKENS) > 16384:
            _LITE_TOKENS.clear()
        hit = _LITE_TOKENS[key] = [_token_parts(m, o) for _, _, m, o in insns]
    return hit


@dataclass
class SiteMatch:
    old: int
    new: int | None
    how: str = ""          # "same instruction", "aligned", "nearest"
    note: str = ""


def map_site(md, m: Matching, old_func: int, site: int) -> SiteMatch:
    """Where the instruction at `site` (inside old function `old_func`) is in that function's partner."""
    p = m.pairs.get(old_func)
    if p is None:
        return SiteMatch(site, None, note="its function is not matched")
    a = _lite_instructions(m.old.img, m.old.funcs, old_func)
    b = _lite_instructions(m.new.img, m.new.funcs, p.new)
    idx = next((i for i, x in enumerate(a) if x[0] == site), None)
    if idx is None:
        return SiteMatch(site, None, note="no instruction of its function starts there")
    ta, tb = _lite_tokens(m.old.img, old_func, a), _lite_tokens(m.new.img, p.new, b)
    # The instructions around the site, as a window: where it occurs once in both functions, that is the
    # site; where it occurs the same number of times in both, the same occurrence is.
    before = min(idx, 6)
    w = ta[idx - before: idx + 7]
    occ_a = _occurrences(ta, w)
    occ_b = _occurrences(tb, w)
    if len(occ_a) == 1 and len(occ_b) == 1:
        return SiteMatch(site, b[occ_b[0] + before][0], "same instruction")
    if len(occ_a) == len(occ_b) > 1:
        k = occ_a.index(idx - before)
        return SiteMatch(site, b[occ_b[k] + before][0], "same instruction",
                         f"occurrence {k + 1} of {len(occ_a)} of the same code in both functions")
    for tag, i1, i2, j1, j2 in _alignment(m, old_func, p.new, ta, tb, idx):
        if i1 <= idx < i2:
            if tag == "equal" and occ_b:
                return SiteMatch(site, b[j1 + idx - i1][0], "repeated instruction",
                                 f"the code around it occurs {len(occ_a)} times in the old function and "
                                 f"{len(occ_b)} in the new one")
            if tag == "equal":
                return SiteMatch(site, b[j1 + idx - i1][0], "aligned", "the code around it changed")
            if tag == "replace" and i2 - i1 == j2 - j1:
                return SiteMatch(site, b[j1 + idx - i1][0], "aligned",
                                 f"{ta[idx]} -> {tb[j1 + idx - i1]}")
            return SiteMatch(site, None, note=f"its instruction ({ta[idx]}) has no counterpart")
    return SiteMatch(site, None, note="no counterpart")


_OPCODES: dict[tuple, list] = {}
_WHOLE = 4_000_000   # token pairs above which only a window around the site is aligned (difflib is quadratic)
_WINDOW = 400


def _alignment(m: Matching, old_func: int, new_func: int, ta: list[str], tb: list[str], idx: int) -> list:
    """difflib opcodes aligning the two functions' instructions, in whole-function indexes. Cached per pair, so
    every site and global in one function shares it. In a big function only the instructions within _WINDOW of
    the site (and around the same relative place in the new one) are aligned: aligning two functions of 20,000
    instructions each took minutes per site, and the audit asks about thousands of sites."""
    if len(ta) * len(tb) <= _WHOLE:
        key = (id(m.old.img), old_func, id(m.new.img), new_func, len(ta), len(tb))
        hit = _OPCODES.get(key)
        if hit is None:
            if len(_OPCODES) > 4096:
                _OPCODES.clear()
            hit = _OPCODES[key] = difflib.SequenceMatcher(None, ta, tb, autojunk=False).get_opcodes()
        return hit
    lo, hi = max(0, idx - _WINDOW), min(len(ta), idx + _WINDOW)
    centre = idx * len(tb) // max(len(ta), 1)
    jlo, jhi = max(0, centre - 2 * _WINDOW), min(len(tb), centre + 2 * _WINDOW)
    ops = difflib.SequenceMatcher(None, ta[lo:hi], tb[jlo:jhi], autojunk=False).get_opcodes()
    return [(tag, i1 + lo, i2 + lo, j1 + jlo, j2 + jlo) for tag, i1, i2, j1, j2 in ops]


_TOKENS: dict[tuple[int, int], list[str]] = {}


def _tokens(img: pe.Image, start: int, insns: list) -> list[str]:
    key = (id(img), start)
    hit = _TOKENS.get(key)
    if hit is None or len(hit) != len(insns):
        if len(_TOKENS) > 4096:
            _TOKENS.clear()
        hit = _TOKENS[key] = [_token(x) for x in insns]
    return hit


def _occurrences(seq: list[str], w: list[str]) -> list[int]:
    n = len(w)
    first = w[0]
    return [k for k in range(len(seq) - n + 1) if seq[k] == first and seq[k:k + n] == w]


def rip_target(insn) -> int | None:
    from capstone import x86
    for op in insn.operands:
        if op.type == x86.X86_OP_MEM and op.mem.base == x86.X86_REG_RIP:
            return insn.address + insn.size + op.mem.disp
    return None


# --- Finding an ID's value on the new build -----------------------------------------------------------

@dataclass
class Found:
    value: int | None
    confidence: str            # high | medium | low | none
    evidence: str
    candidates: list[int] = field(default_factory=list)   # other values the evidence also pointed at
    site: int | None = None    # offset: the instruction that holds it on the new build
    read: str = ""             # offset: the recipe op that reads it there


def _pair_confidence(p: Pair) -> str:
    if p.how != "calls":
        return "high"
    c = "high" if p.margin >= 1.0 else "medium" if p.margin >= 0.5 else "low"
    return _lower(c, "medium") if p.twin else c


def _twins(p: Program) -> set[int]:
    """Functions that call exactly the same functions as another one of about the same size: template
    copies (a `Send` per message type) that only their callers tell apart."""
    groups: dict[tuple, list[int]] = defaultdict(list)
    for f, cs in p.callees.items():
        if cs:
            groups[(frozenset(cs), p.size.get(f, 0) // 32)].append(f)
    return {f for g in groups.values() if len(g) > 1 for f in g}


def _rank(c: str) -> int:
    return {"high": 3, "medium": 2, "low": 1}.get(c, 0)


def _lower(a: str, b: str) -> str:
    return a if _rank(a) <= _rank(b) else b


def _site_confidence(p: Pair, s: SiteMatch) -> str:
    if s.how == "same instruction":
        return _pair_confidence(p)
    if s.how == "repeated instruction":
        return "low"
    return _lower(_pair_confidence(p), "medium")


def _describe(p: Pair) -> str:
    if p.how == "calls":
        return (f"matched through its callers and callees (score {p.score:.2f}, margin {p.margin:.2f})"
                + (", and it has a lookalike that calls the same functions" if p.twin else ""))
    return f"matched by {p.how.replace('+', ' and ')} anchor"


def find_function(m: Matching, v: int) -> Found:
    f = m.old.containing(v)
    if f is None or f != v:
        return Found(None, "none", "the old value is not the start of a function in the exception table")
    p = m.pairs.get(f)
    if p is None:
        return Found(None, "none", "its function has no match on the new build"
                     + (" (anchors disagreed)" if f in m.conflicts else ""))
    return Found(p.new, _pair_confidence(p), _describe(p))


def find_code(md, m: Matching, v: int) -> Found:
    f = m.old.containing(v)
    if f is None:
        return Found(None, "none", "the old value is in no function of the exception table")
    p = m.pairs.get(f)
    if p is None:
        return Found(None, "none", "its function has no match on the new build")
    s = map_site(md, m, f, v)
    if s.new is None:
        return Found(None, "none", f"its function was matched ({_describe(p)}), but {s.note}")
    conf = _site_confidence(p, s)
    return Found(s.new, conf, f"{_describe(p)}; {s.how} at +0x{s.new - p.new:X} (was +0x{v - f:X})"
                 + (f" ({s.note})" if s.note else ""))


_DATA_USERS = 64  # matched functions asked about one global, at most


def find_data(md, m: Matching, v: int, references: dict[int, list] | None = None) -> Found:
    """A global, through the instructions of matched functions that use it: they have to agree."""
    from .pack import find_references
    refs = (references or find_references(md, m.old.img, {v})).get(v, [])
    votes: Counter = Counter()
    best: dict[int, str] = {}
    users = 0
    for at, off, _len, branch in refs:
        if branch:
            continue
        if users >= _DATA_USERS:
            break  # a global thousands of functions use (a singleton): this many already agree or don't
        f = m.old.containing(at)
        if f is None or f not in m.pairs:
            continue
        # the instruction of the function's own code that holds the displacement (a reference found by its
        # bytes can read as a shorter instruction starting inside the real one)
        hit = next((x for x in _lite_instructions(m.old.img, m.old.funcs, f)
                    if x[0] <= at + off < x[0] + x[1]), None)
        if hit is None:
            continue
        real = next(md.disasm(m.old.img.data[hit[0]:hit[0] + 15], hit[0], 1), None)
        if real is None or rip_target(real) != v:
            continue
        at = real.address
        users += 1
        s = map_site(md, m, f, at)
        t = None
        if s.new is not None:
            insn = next(md.disasm(m.new.img.data[s.new:s.new + 15], s.new, 1), None)
            t = rip_target(insn) if insn is not None else None
            conf = _site_confidence(m.pairs[f], s)
        if t is None:
            # the instruction changed; the globals the two functions use, in order, may still line up
            t = _same_global(md, m, f, v)
            conf = "low"
        if t is None:
            continue
        votes[t] += 1
        conf = _lower(_pair_confidence(m.pairs[f]), conf)
        if _rank(conf) > _rank(best.get(t, "")):
            best[t] = conf
    if not votes:
        return Found(None, "none", f"none of the {len(refs)} instructions that use it is in a matched function"
                     if refs else "no instruction uses it through a RIP-relative address")
    (t, n), *rest = votes.most_common()
    others = [x for x, _ in rest]
    agree = f"{n} of {users} matched functions that use it agree"
    if rest and rest[0][1] * 2 >= n:
        return Found(t, "low", agree + f"; others say {', '.join(hex(x) for x in others[:3])}", others)
    conf = best[t] if n >= 2 else _lower(best[t], "medium")
    if rest:
        conf = _lower(conf, "medium")
    return Found(t, conf, agree, others)


def _globals(md, img: pe.Image, funcs: Functions, start: int) -> list[int]:
    """The globals (outside executable sections) a function reads or writes RIP-relatively, in order of first use."""
    exe = [(x.rva, x.rva + x.size) for x in img.sections if x.executable]
    out: list[int] = []
    for insn in instructions(md, img, funcs, start):
        t = rip_target(insn)
        if t is not None and t not in out and not any(lo <= t < hi for lo, hi in exe):
            out.append(t)
    return out


def _same_global(md, m: Matching, f: int, v: int) -> int | None:
    a = _globals(md, m.old.img, m.old.funcs, f)
    b = _globals(md, m.new.img, m.new.funcs, m.pairs[f].new)
    if v in a and len(a) == len(b):
        return b[a.index(v)]
    return None


def _operand_value(insn, v: int) -> int | None:
    """Which operand of `insn` holds `v`, as a displacement or an immediate: its index and kind."""
    from capstone import x86
    for i, op in enumerate(insn.operands):
        if op.type == x86.X86_OP_MEM and op.mem.base != x86.X86_REG_RIP and op.mem.disp == v:
            return i
        if op.type == x86.X86_OP_IMM and (op.imm == v or op.imm & 0xFFFFFFFF == v):
            return i
    return None


def _operand(insn, i: int) -> int | None:
    from capstone import x86
    if i >= len(insn.operands):
        return None
    op = insn.operands[i]
    if op.type == x86.X86_OP_MEM and op.mem.base != x86.X86_REG_RIP:
        return op.mem.disp
    if op.type == x86.X86_OP_IMM:
        return op.imm
    return None


def _read_op(insn, i: int, value: int) -> str:
    from capstone import x86
    op = insn.operands[i]
    if op.type == x86.X86_OP_MEM:
        at, size = insn.disp_offset, insn.disp_size
    else:
        at, size = insn.imm_offset, insn.imm_size
    return f"read {'i' if value < 0 else 'u'}{8 * size} {at}"


def find_offset(md, m: Matching, img_old: pe.Image, sym, v: int) -> Found:
    from .pattern import run_ops
    from .suggest import _offset_anchor
    site, op = _offset_anchor(img_old, sym, v)
    if site is None:
        return Found(None, "none", "no signature of it leads to its value on the old build, so its instruction is unknown")
    f = m.old.containing(site)
    if f is None or f not in m.pairs:
        return Found(None, "none", "the function with the instruction that holds it has no match")
    # the recipe reads `op.a` bytes past where its pattern leads: the instruction that holds those bytes
    holder = next((x for x in instructions(md, m.old.img, m.old.funcs, f)
                   if x.address <= site + op.a < x.address + x.size), None)
    if holder is not None and op.kind == "read":
        op = type(op)(op.kind, site + op.a - holder.address, op.b, op.width, op.signed)
        site = holder.address
    s = map_site(md, m, f, site)
    if s.new is None:
        return Found(None, "none", f"its instruction's function was matched, but {s.note}")
    a = next(md.disasm(m.old.img.data[site:site + 15], site), None)
    b = next(md.disasm(m.new.img.data[s.new:s.new + 15], s.new), None)
    k = _operand_value(a, v) if a is not None else None
    if k is not None:
        if b is None or b.mnemonic != a.mnemonic or len(b.operands) != len(a.operands):
            return Found(None, "none", f"the matched instruction at 0x{s.new:X} is another instruction")
        value = _operand(b, k)
        if value is None:
            return Found(None, "none", f"the matched instruction at 0x{s.new:X} has no offset in that operand")
        read = _read_op(b, k, value)
    else:
        # a recipe the instruction doesn't show directly (a hidden constant): same encoding only
        if b is None or a is None or b.bytes[:len(a.bytes)] != a.bytes[:len(a.bytes)] and _token(a) != _token(b):
            return Found(None, "none", f"its recipe reads a constant the matched instruction at 0x{s.new:X} doesn't have")
        r = run_ops(m.new.img, s.new, [op])
        if not r.ok:
            return Found(None, "none", f"the matched instruction at 0x{s.new:X} doesn't hold an offset ({r.error})")
        value, read = r.value, str(op)
    p = m.pairs[f]
    conf = _site_confidence(p, s)
    return Found(value, conf, site=s.new, read=read, evidence=f"the instruction that holds it, at 0x{s.new:X}: {_describe(p)}, {s.how}")


def _classes(p: Program) -> list:
    if p.classes is None:
        p.classes = rtti.dump(p.img)
    return p.classes


def find_vtable(m: Matching, v: int) -> Found:
    """The vtable of the same class and subobject. A class with several bases has one vtable per subobject, told apart
    by the subobject's offset in its locator; their order alone doesn't, once the class gained or lost a base. Sure
    ("high") only when the class has as many vtables as before and the one in that place kept its offset."""
    old = next((c for c in _classes(m.old) if any(t.rva == v for t in c.vtables)), None)
    if old is None:
        return Found(None, "none", "the old value is no vtable with RTTI")
    k = next(i for i, t in enumerate(old.vtables) if t.rva == v)
    offset = old.vtables[k].offset
    new = next((c for c in _classes(m.new) if c.type == old.type), None)
    if new is None or not new.vtables:
        return Found(None, "none", "its class has no vtable on the new build")
    if len(new.vtables) == len(old.vtables):
        t = new.vtables[k]
        if t.offset == offset:
            return Found(t.rva, "high", f"the vtable of the same class ({new.name})")
        return Found(t.rva, "medium", f"the same place among the {len(new.vtables)} vtables of its class ({new.name}), "
                                      f"but the subobject moved from +0x{offset:X} to +0x{t.offset:X}")
    same = [t for t in new.vtables if t.offset == offset]
    if len(same) == 1 and sum(t.offset == offset for t in old.vtables) == 1:
        return Found(same[0].rva, "medium", f"the vtable at +0x{offset:X} of the same class ({new.name}), which had "
                                            f"{len(old.vtables)} vtables and now has {len(new.vtables)}")
    return Found(None, "none", f"its class had {len(old.vtables)} vtables and now has {len(new.vtables)}, and none is "
                               f"the only one at +0x{offset:X}", [t.rva for t in same or new.vtables])


def find(md, m: Matching, sym, v: int, references=None) -> Found:
    if sym.kind == "function":
        return find_function(m, v)
    if sym.kind == "code":
        return find_code(md, m, v)
    if sym.kind == "data":
        return find_data(md, m, v, references)
    if sym.kind == "offset":
        return find_offset(md, m, m.old.img, sym, v)
    if sym.kind == "vtable":
        return find_vtable(m, v)
    return Found(None, "none", f"kind {sym.kind} isn't matched")


# --- A second opinion on values found by signatures ---------------------------------------------------

@dataclass
class Doubt:
    id: int
    name: str
    kind: str
    value: int                 # what the signature found
    matched: int               # where the matcher puts it
    confidence: str
    evidence: str


def second_opinion(db, values: dict[int, int], prev, prev_img: pe.Image, img: pe.Image, log=None,
                   shared: Shared | None = None, agreed: dict[int, str] | None = None) -> list[Doubt]:
    """Every function, code and data ID whose value a signature found on the new build, checked against
    where matching the two builds' functions puts it. Pairs from the IDs themselves are not used as
    anchors, so the matcher's answer is its own. Code IDs are compared by the function they are in.
    `shared`: both builds already loaded and matched (its Matching has no ID anchors either).
    `agreed` gets ID -> confidence for each value the matcher puts at the same place. An ID that is in neither
    result is one the matcher couldn't place: no doubt, but no support either."""
    if shared is not None:
        old_p, new_p, m, md = shared.old_prog, shared.new_prog, shared.matching, shared.md
    else:
        old_p, new_p = load(prev_img), load(img)
        md = _disassembler()
        m = match(old_p, new_p, log=log, md=md)
    ids = db.by_id()
    todo = [sid for sid in sorted(values) if sid in prev.values and sid in ids
            and ids[sid].kind in ("function", "code", "data")]
    datas = {prev.values[sid].value for sid in todo if ids[sid].kind == "data"}
    from .pack import cached_references
    cache = shared.refs_cache(prev_img) if shared is not None and hasattr(shared, "refs_cache") else None
    refs = cached_references(md, prev_img, datas, cache) if datas else {}
    data_cache = m.__dict__.setdefault("_second_opinion_data", {}) if shared is not None else None
    out = []
    for sid in todo:
        sym, v, old_v = ids[sid], values[sid], prev.values[sid].value
        if sym.kind == "code":
            of, nf = old_p.containing(old_v), new_p.containing(v)
            p = m.pairs.get(of) if of is not None else None
            if p is None or nf is None or p.new == nf:
                if agreed is not None and p is not None and p.new == nf:
                    agreed[sid] = _pair_confidence(p)
                continue
            out.append(Doubt(sid, sym.name, sym.kind, v, p.new, _pair_confidence(p),
                             f"its function 0x{of:X} matches 0x{p.new:X} ({_describe(p)}), but the value is in 0x{nf:X}"))
            continue
        if sym.kind == "function":
            f = find_function(m, old_v)
        elif data_cache is not None:
            f = data_cache.get(old_v)
            if f is None:
                f = data_cache[old_v] = find_data(md, m, old_v, refs)
        else:
            f = find_data(md, m, old_v, refs)
        if f.value is not None and f.value != v:
            out.append(Doubt(sid, sym.name, sym.kind, v, f.value, f.confidence, f.evidence))
        elif f.value is not None and agreed is not None:
            agreed[sid] = f.confidence
    return out
