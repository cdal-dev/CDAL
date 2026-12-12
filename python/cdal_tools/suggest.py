"""Repair suggestions for IDs that broke on a new game build.

An ID breaks when none of its signatures matches the new executable. Its address in the previous
build is still known, and so is that build's code (a copy of its executable or a dump). Each broken ID
is looked for in four passes, the strongest evidence first, and each pass only gets the IDs the passes
before it didn't place:

1. String anchors: an ID with a `str`/`wstr` signature whose string's one use is still there. A function
   ID is the function around that use (its .pdata range); a code or offset ID is the same instruction
   in it, by aligning the two functions' instructions. When the string itself is gone from the new build
   (2.06 removed about 127 `<Class>의 _<field>` keys), another string only that function used on the old
   build, still used by one function on the new build, stands in for it (`str-sibling`).
2. RTTI anchors: an ID with an `rtti ... ptr` slot signature. The class's vtable on both builds is
   aligned slot by slot (match.vtable_slot_map), so a slot that moved in a vtable that grew is followed;
   a recipe that walks into the slot function is followed by aligning its instructions.
3. Function matching (match.py): the two builds' functions matched by their callers, callees, strings
   and vtable slots, the IDs that resolved on both builds taken as known pairs. A code site the
   instruction alignment can't place is looked for once more inside its high-confidence partner, with the
   memory and stack displacements of the instructions around it taken out (`masked`): exactly one place
   must match, or none is suggested.
4. Bytes: what is left becomes a site of a throwaway site pack on the previous build: `pack.sign` writes
   the signatures the pack tool would, and `pack.resolve` looks for them in the new build, checking
   whether the function's code stayed the same.

Each place found gets a fresh signature written on the new build, checked to lead to it, as a suggestion
for the maintainer to check and add (`cdal patch-analyze --apply-safe` adds the safe ones itself).
"""

from __future__ import annotations

import json
import re
import tempfile
from dataclasses import dataclass, field
from pathlib import Path

from . import pack, pe, sourcedb
from .pattern import STR, WSTR, is_rtti, is_str, parse_ops, resolve_signature, rtti_name, run_ops

# pack site kind for each CDAL kind. An offset is found through the instruction that holds it, and a
# vtable through the code that uses it (its constructors): a vtable whose RTTI name still matches
# doesn't break in the first place.
_SITE_KIND = {"function": "function", "code": "code", "data": "data", "vtable": "data", "offset": "code"}


@dataclass
class Suggestion:
    id: int
    name: str
    kind: str
    old_value: int
    status: str                 # same-code | code-changed | found | matched | not-found
    value: int | None = None
    pattern: str = ""
    ops: list[str] = field(default_factory=list)
    note: str = ""
    confidence: str = ""        # matched: high | medium | low (cdal_tools/match.py)
    how: str = ""               # the pass that placed it: str | str-sibling | rtti | match | masked | bytes
    exact_body: bool = False    # the function around it has the same masked code on both builds
    protector_same: bool = False  # the function changed only by the protector's noise (protector.py)
    collision: str = ""         # another ID already has this value, or another suggestion gives it too
    slot: str = ""              # rtti pass: "old slot -> new slot" of the vtable
    similar: float = 0.0        # how alike the old and new function are (masked instructions, 0..1)
    size_ratio: float = 0.0     # the smaller function's size over the bigger one's
    site_same: bool = False     # code: the instruction at the place is the same masked instruction
    # A second signature for cdal.dll 0.8 and later, from passes 1 and 2: the string or the vtable slot, then
    # func_start and find_in_func instead of byte distances inside the function. The first one stays the fallback.
    func_pattern: str = ""
    func_ops: list[str] = field(default_factory=list)
    anchor: tuple[str, list[str]] | None = field(default=None, repr=False)  # (pattern, ops) of pass 1 or 2


def _quiet(_msg: str) -> None:
    pass


def _offset_anchor(img: pe.Image, sym: sourcedb.Symbol, value: int):
    """For an offset ID: where its first working signature points before the final `read`, and that read."""
    for g in sym.signatures:
        ops = parse_ops(g.ops)
        if not ops or ops[-1].kind != "read":
            continue
        r = resolve_signature(img, g.pattern, ops, g.index)
        if r.ok and r.value == value:
            at = resolve_signature(img, g.pattern, ops[:-1], g.index)
            if at.ok:
                return at.value, ops[-1]
    return None, None


def _sign(name: str, build: str, img: pe.Image, sites: list[dict], root: Path, log, md=None,
          funcs=None) -> pack.SignResult:
    """Signs a throwaway pack of `sites` on `img` in `root`, and writes its database there."""
    root.mkdir(parents=True, exist_ok=True)
    doc = {"pack": pack.PACK_FORMAT, "name": name,
           "reference": {"build": build, "pe_timestamp": f"0x{img.timestamp:08X}",
                         "size_of_image": f"0x{img.size_of_image:X}"},
           "sites": sites}
    (root / "pack.json").write_text(json.dumps(doc), encoding="utf-8")
    spec = pack.load_spec(root / "pack.json")
    res = pack.sign(spec, img, log=log, md=md, funcs=funcs)
    pack.write_signed(spec, res)
    return res


def suggest(db: sourcedb.SourceDB, old: sourcedb.Build, old_img: pe.Image, new_img: pe.Image,
            new_build: str, ids: list[int], log=_quiet, new_values: dict[int, int] | None = None,
            functions: bool = True, progress=_quiet, shared=None, collision_ids: tuple[int, ...] = ()) -> list[Suggestion]:
    """A suggestion for each of `ids` (IDs with a value in `old` and none on `new_img`, or one the audit
    doubts). The four passes of the module's docstring; `functions` False leaves out the three that need the
    function matcher (numpy), so only the bytes are looked for. `new_values` are the IDs that did resolve on
    the new build: the matcher takes them as known pairs, and a suggestion that gives another ID's value is
    marked as a collision. `shared` (match.Shared) has both builds loaded already. Place `collision_ids`
    as well, but skip writing and checking their new signatures. These deferred addresses still veto a
    tier 0 candidate landing on the same address."""
    if (old_img.timestamp, old_img.size_of_image) != (old.pe_timestamp, old.size_of_image):
        raise ValueError(f"the previous image is not build {old.build} (timestamp 0x{old_img.timestamp:08X}, "
                         f"SizeOfImage 0x{old_img.size_of_image:X})")
    by_id = db.by_id()
    deferred = frozenset(collision_ids)
    all_ids = dict.fromkeys([*ids, *collision_ids])
    new_values = {k: v for k, v in (new_values or {}).items() if k not in all_ids}
    items = {sid: Suggestion(sid, by_id[sid].name, by_id[sid].kind, old.values[sid].value, "not-found")
             for sid in all_ids}
    if functions and any(s.kind in _SITE_KIND for s in items.values()):
        from . import match

        if shared is None:
            progress(f"loading {old.build} and {new_build} for the function matcher")
            shared = match.Shared.build(old_img, new_img, log=progress)
        todo = [s for s in items.values() if s.kind in _SITE_KIND]
        placed: list[tuple[Suggestion, int, str]] = []
        progress(f"pass 1: string anchors for {len(todo)} IDs")
        placed += _by_strings(db, old_img, new_img, todo, shared)
        todo = [s for s in todo if s.value is None]
        progress(f"pass 1b: other strings of the same function for {len(todo)} IDs")
        placed += _by_sibling_strings(db, old_img, new_img, todo, shared)
        todo = [s for s in todo if s.value is None]
        progress(f"pass 2: vtable slots for {len(todo)} IDs")
        placed += _by_slots(db, old_img, new_img, todo, shared)
        todo = [s for s in todo if s.value is None]
        progress(f"pass 3: function matching for {len(todo)} IDs")
        placed += _by_functions(db, old, new_build, todo, new_values, shared, progress)
        placed = [p for p in placed if p[0].id not in deferred]
        progress(f"writing and checking signatures for {len(placed)} places on {new_build}")
        _write_signatures(new_build, new_img, placed, shared, log)
        _func_signatures(new_img, placed, shared)
        progress("comparing the functions' code around each place")
        _body_checks(placed, shared)
    rest = [sid for sid, s in items.items() if s.value is None]
    if rest:
        progress(f"pass 4: the old bytes around {len(rest)} IDs")
        for s in _by_bytes(db, old, old_img, new_img, new_build, rest, log, shared, deferred):
            s.how = "bytes" if s.value is not None else ""
            items[s.id] = s
    _collisions(db, list(items.values()), new_values, new_build)
    return [items[i] for i in ids]


def _known_pairs(db: sourcedb.SourceDB, old: sourcedb.Build, new_values: dict[int, int], old_p, new_p):
    """(old function, new function) for every function or code ID with a value on both builds."""
    out = []
    for s in db.symbols:
        if s.kind not in ("function", "code") or s.id not in old.values or s.id not in new_values:
            continue
        a, b = old_p.containing(old.values[s.id].value), new_p.containing(new_values[s.id])
        if a is not None and b is not None:
            out.append((a, b))
    return out


def _overlay(shared, of: int, nf: int, how: str):
    """A Matching that pairs only old function `of` with new function `nf`, so match.find can place a site
    inside them by their instructions."""
    from . import match

    m = match.Matching(shared.old_prog, shared.new_prog)
    m.add(of, nf, how, 1.0, 1.0)
    return m


def _place(s: Suggestion, f, how: str, note: str) -> tuple[Suggestion, int, str] | None:
    if f.value is None:
        return None
    s.status, s.value, s.confidence, s.how = "matched", f.value, f.confidence, how
    s.note = note + "; " + f.evidence if note else f.evidence
    site = f.site if s.kind == "offset" else f.value
    return s, site, f.read


def _str_uses(img: pe.Image, texts: set[str]) -> dict[str, int]:
    """For each `str`/`wstr` signature text: the one `lea` that loads its string, when the string is in the image
    once and one lea loads it (what `resolve_signature(img, text, [])` gives). One scan of the code for all of
    them: resolving each on its own scanned every lea of the exe again (20 minutes for 1,470 IDs on 1.0.0.3840)."""
    from .pattern import PatternError, _string_rvas, lea_references, string_bytes

    at: dict[str, int] = {}
    for text in texts:
        try:
            key, align = string_bytes(text)
        except PatternError:
            continue
        where = _string_rvas(img, key, align)
        if len(where) == 1:
            at[text] = where[0]
    refs = lea_references(img, set(at.values())) if at else {}
    return {text: refs[r][0] for text, r in at.items() if len(refs.get(r, ())) == 1}


def _by_strings(db, old_img: pe.Image, new_img: pe.Image, items: list[Suggestion], shared) -> list:
    """Pass 1: through a `str`/`wstr` signature whose string has one use on both builds."""
    from . import match

    by_id = db.by_id()
    texts = {g.pattern for s in items for g in by_id[s.id].signatures if is_str(g.pattern)}
    if not texts:
        return []
    old_use, new_use = _str_uses(old_img, texts), _str_uses(new_img, texts)
    out = []
    for s in items:
        sym = by_id[s.id]
        if s.kind not in ("function", "code", "offset"):
            continue
        for g in sym.signatures:
            if not is_str(g.pattern):
                continue
            a, b = old_use.get(g.pattern), new_use.get(g.pattern)
            if a is None or b is None:
                continue
            of, nf = shared.old_codemap.containing(a), shared.new_codemap.containing(b)
            if of is None or nf is None:
                continue
            if s.kind == "function" and of != s.old_value:
                continue  # the recipe leaves the function that uses the string: nothing to align
            m = _overlay(shared, of, nf, "string")
            f = match.find(shared.md, m, sym, s.old_value)
            where = f"the one use of `{g.pattern}` is at 0x{b:X}, in the function at 0x{nf:X}"
            r = _place(s, f, "str", where)
            if r:
                s.anchor = (g.pattern, ["func_start"])
                out.append(r)
                break
    return out


def _string_text(t: bytes) -> str | None:
    """The `str`/`wstr` signature text of a string match.Program recorded (`w:` marks a UTF-16LE one)."""
    try:
        wide = t.startswith(b"w:")
        text = (t[2:] if wide else t).decode("utf-8")
    except UnicodeDecodeError:
        return None
    if not text or text != text.strip() or "\0" in text:
        return None
    return (WSTR if wide else STR) + text


_KEY_PREFIX = re.compile(r"^(?:w?str )(.*?의 _)")  # `<Class>의 _`, the start of the game's field keys


def _gone(img: pe.Image, text: str) -> bool:
    from .pattern import PatternError, _string_rvas, string_bytes

    try:
        key, align = string_bytes(text)
    except PatternError:
        return False
    return not _string_rvas(img, key, align)


def _by_sibling_strings(db, old_img: pe.Image, new_img: pe.Image, items: list[Suggestion], shared) -> list:
    """Pass 1b: a function or code ID whose `str` signature's string is gone from the new build, through another
    string its function used on the old build. That string must be used by that function only on the old build
    and by one function on the new build, have one use (one lea) on both, and every such string must point at
    the same new function; a string sharing the gone one's `<Class>의 _` prefix is preferred as the anchor."""
    from . import match

    by_id = db.by_id()
    op, np_ = shared.old_prog, shared.new_prog
    wanted: list[tuple[Suggestion, int, str, list[str]]] = []
    for s in items:
        if s.kind not in ("function", "code"):
            continue
        gone = [g.pattern for g in by_id[s.id].signatures if is_str(g.pattern) and _gone(new_img, g.pattern)]
        if not gone:
            continue
        of = s.old_value if s.kind == "function" else shared.old_codemap.containing(s.old_value)
        pf = op.containing(of) if of is not None else None
        if pf is None or pf != of:
            continue
        texts = []
        for t in op.strings.get(pf, ()):
            if op.string_users.get(t) != {pf} or len(np_.string_users.get(t, ())) != 1:
                continue
            text = _string_text(t)
            if text is not None:
                texts.append(text)
        if texts:
            wanted.append((s, of, gone[0], texts))
    if not wanted:
        return []
    every = {t for _s, _of, _g, ts in wanted for t in ts}
    old_use, new_use = _str_uses(old_img, every), _str_uses(new_img, every)
    out = []
    for s, of, gone, texts in wanted:
        hits: dict[str, int] = {}
        for text in texts:
            a, b = old_use.get(text), new_use.get(text)
            if a is None or b is None or shared.old_codemap.containing(a) != of:
                continue
            nf = shared.new_codemap.containing(b)
            if nf is not None:
                hits[text] = nf
        if not hits:
            continue
        if len(set(hits.values())) != 1:
            s.note = (f"`{gone}` is gone from the new build, and the other strings of its function point at "
                      f"{len(set(hits.values()))} different functions")
            continue
        nf = next(iter(hits.values()))
        pm = _KEY_PREFIX.match(gone)
        prefix = pm.group(1) if pm else None
        anchor = sorted(hits, key=lambda t: (not (prefix and t.split(" ", 1)[1].startswith(prefix)), len(t), t))[0]
        m = _overlay(shared, of, nf, "string")
        f = match.find(shared.md, m, by_id[s.id], s.old_value)
        where = (f"`{gone}` is gone from the new build; `{anchor}`, which only its function used, is used once, "
                 f"in the function at 0x{nf:X}" + (f" ({len(hits)} such strings agree)" if len(hits) > 1 else ""))
        r = _place(s, f, "str-sibling", where)
        if r:
            s.anchor = (anchor, ["func_start"])
            out.append(r)
    return out


def _slot_signature(g) -> tuple[str, int, list[str]] | None:
    """(class, slot, the ops after the slot's `ptr`) of an `rtti <class>` + `ptr N` signature."""
    if not is_rtti(g.pattern) or not g.ops:
        return None
    first = str(g.ops[0]).split()
    if first[0] != "ptr" or len(first) != 2:
        return None
    n = int(first[1], 0)
    if n % 8:
        return None
    return rtti_name(g.pattern), n // 8, [str(o) for o in g.ops[1:]]


def slot_value(prog, cls: str, ops: list[str]) -> int | None:
    """What an `rtti <cls>` signature with `ops` gives on the build of `prog` (match.Program), read from its class
    list (rtti.dump, made once) instead of looking for the type name in the whole image again for each ID."""
    from . import match

    tables = prog.__dict__.setdefault("primary_tables", {})
    if not tables:
        for c in match._classes(prog):
            p = [v for v in c.vtables if v.offset == 0]
            if len(p) == 1:
                tables[c.type] = p[0].rva
    at = tables.get(cls)
    if at is None:
        return None
    r = run_ops(prog.img, at, parse_ops(ops))
    return r.value if r.ok else None


def _by_slots(db, old_img: pe.Image, new_img: pe.Image, items: list[Suggestion], shared) -> list:
    """Pass 2: through an `rtti ... ptr` slot signature, following the slot through the class's aligned
    vtables (match.primary_slot_map)."""
    from . import match

    by_id = db.by_id()
    out = []
    refs: dict = {}  # the code that uses each data ID's old global: one scan for all of them, when first needed
    for s in items:
        sym = by_id[s.id]
        if s.kind not in ("function", "code", "offset", "data"):
            continue
        for g in sym.signatures:
            slot = _slot_signature(g)
            if slot is None:
                continue
            cls, k, tail = slot
            if slot_value(shared.old_prog, cls, [str(o) for o in g.ops]) != s.old_value:
                continue  # this signature didn't lead to the old value: it says nothing
            sm = match.primary_slot_map(shared.old_prog, shared.new_prog, cls, shared.md).get(k)
            if sm is None or not sm.confident:
                if sm is not None:
                    s.note = (f"slot {k} of {cls} is probably slot {sm.new} on the new build, but not surely "
                              f"(score {sm.score:.2f}, margin {sm.margin:.2f})")
                continue
            where = (f"slot {k} of {cls} is slot {sm.new} on the new build ({sm.how}, score {sm.score:.2f}, "
                     f"margin {sm.margin:.2f})")
            if s.kind == "function" and not tail:
                f = match.Found(sm.new_func, "high", "its slot function")
            elif s.kind in ("code", "offset", "data") or s.old_value != sm.old_func:
                m = _overlay(shared, sm.old_func, sm.new_func, "rtti-aligned")
                if s.kind == "data" and not refs:
                    refs.update(pack.find_references(shared.md, shared.old_img,
                                                     {x.old_value for x in items if x.kind == "data"}))
                f = match.find(shared.md, m, sym, s.old_value, refs)
            else:
                continue
            placed = _place(s, f, "rtti", where)
            if placed:
                s.anchor = (g.pattern, [f"ptr {8 * sm.new:#x}"])
                s.slot = f"{k} -> {sm.new}"
                if sm.how == "aligned":
                    s.confidence = match._lower(s.confidence, "high")
                out.append(placed)
                break
    return out


def _by_functions(db: sourcedb.SourceDB, old: sourcedb.Build, new_build: str, items: list[Suggestion],
                  new_values: dict[int, int], shared, progress) -> list:
    """Pass 3: by matching the two builds' functions, with the IDs that resolved on both as known pairs."""
    from . import match

    if not items:
        return []
    m = match.extend(shared.matching, _known_pairs(db, old, new_values, shared.old_prog, shared.new_prog),
                     log=progress)
    progress(f"{len(m.pairs)} of {len(shared.old_prog.starts)} functions matched; placing {len(items)} IDs")
    by_id = db.by_id()
    datas = {s.old_value for s in items if s.kind == "data"}
    refs = pack.find_references(shared.md, shared.old_img, datas) if datas else {}
    out = []
    for s in items:
        f = match.find(shared.md, m, by_id[s.id], s.old_value, refs)
        how = "match"
        if s.kind == "code" and (f.value is None or f.confidence != "high"):
            at, why = masked_site(shared.md, m, s.old_value)
            if at is not None and (f.value is None or f.value == at):
                f, how = match.Found(at, "high", why), "masked"
            elif at is not None:
                f.evidence += f"; with displacements masked it is at 0x{at:X} instead"
        if f.value is None:
            s.note = (s.note + "; the function matcher: " if s.note else "the function matcher: ") + f.evidence
            continue
        out.append(_place(s, f, how, ""))
    return out


# A memory or stack operand's displacement ([rcx + 0x1a8], [rsp + 0x20]): what a changed struct or frame moves.
_DISP = re.compile(r"([+-] )0x[0-9a-f]+\]")
_MASK_WINDOWS = ((2, 2), (1, 1))  # instructions before and after the site: 5, then 3


def masked_token(insn) -> str:
    """match._token with memory and stack displacements taken out too: the same mnemonic, registers and operand
    shapes."""
    from . import match

    return _DISP.sub(r"\1D]", match._token(insn))


def masked_site(md, m, site: int) -> tuple[int | None, str]:
    """Where code site `site` is in the partner of its function, when that pair is high confidence: the site's
    instruction with the ones around it, displacements masked, must occur once in the old function and exactly
    once in the new one (5 instructions, then 3). (None, why) otherwise: 0 or 2 and more places fail closed."""
    from . import match

    of = m.old.containing(site)
    p = m.pairs.get(of) if of is not None else None
    if p is None:
        return None, "its function has no match on the new build"
    if match._pair_confidence(p) != "high":
        return None, "its function's match is not high confidence"
    a = match.instructions(md, m.old.img, m.old.funcs, of)
    b = match.instructions(md, m.new.img, m.new.funcs, p.new)
    idx = next((i for i, x in enumerate(a) if x.address == site), None)
    if idx is None or not b:
        return None, "no instruction of its function starts there"
    ta, tb = [masked_token(x) for x in a], [masked_token(x) for x in b]
    for before, after in _MASK_WINDOWS:
        lo, hi = max(0, idx - before), min(len(ta), idx + after + 1)
        if hi - lo < 3:
            continue
        w = ta[lo:hi]
        occ_a, occ_b = match._occurrences(ta, w), match._occurrences(tb, w)
        if len(occ_a) != 1 or len(occ_b) > 1:
            return None, f"with displacements masked, the code around it occurs {len(occ_a)} times in the old " \
                         f"function and {len(occ_b)} in the new one"
        if len(occ_b) == 1:
            at = b[occ_b[0] + idx - lo].address
            return at, (f"its function matched ({match._describe(p)}); with displacements masked, the {hi - lo} "
                        f"instructions around it occur once in both functions, at +0x{at - p.new:X} "
                        f"(was +0x{site - of:X})")
    return None, "with displacements masked, the code around it is not in the new function"


def _write_signatures(new_build: str, new_img: pe.Image, placed: list, shared, log) -> None:
    """A signature for each place the first three passes found, written on the new build and checked to
    lead back to it."""
    if not placed:
        return
    with tempfile.TemporaryDirectory() as tmp:
        docs = [{"name": s.name, "rva": hex(site), "kind": _SITE_KIND[s.kind]} for s, site, _ in placed]
        signed = _sign("cdal-repair", new_build, new_img, docs, Path(tmp), log, shared.md, shared.new_codemap)
        failed = dict(signed.failed)
        by_name = {sym["name"]: sym for sym in signed.symbols}
        for s, _site, read in placed:
            sym = by_name.get(s.name)
            if not sym or not sym["signatures"]:
                s.note += f"; no signature could be written for it on {new_build}: {failed.get(s.name, 'no unique pattern')}"
                continue
            g = sym["signatures"][0]
            ops = list(g["ops"]) + ([read] if s.kind == "offset" else [])
            r = resolve_signature(new_img, g["pattern"], parse_ops(ops))
            if r.ok and r.value == s.value:
                s.pattern, s.ops = g["pattern"], ops
            else:
                s.note += "; the written signature doesn't lead back to it"


def _func_signatures(new_img: pe.Image, placed: list, shared) -> None:
    """For each place passes 1 and 2 found through a string or a vtable slot: that anchor, then `func_start` (a
    function the string's code is in) or `find_in_func` with the bytes at the place, checked to lead back to it."""
    from .request import function_pattern

    for s, site, read in placed:
        if s.anchor is None or s.kind not in ("function", "code", "offset"):
            continue
        pattern, ops = s.anchor
        if ops[0].startswith("ptr") and s.kind == "function" and site == s.value:
            continue  # rtti + ptr is already the whole signature (slot_fixes moves it)
        if not (ops == ["func_start"] and site == s.value and s.kind == "function"):
            p = function_pattern(shared.md, new_img, site)
            if p is None:
                continue
            ops = ops + [f"find_in_func {p}"]
        if s.kind == "offset":
            ops = ops + [read]
        r = resolve_signature(new_img, pattern, parse_ops(ops))
        if r.ok and r.value == s.value:
            s.func_pattern, s.func_ops = pattern, ops


_SIMILAR_MAX = 3000  # instructions of each function compared for `similar`


def _body_checks(placed: list, shared) -> None:
    """Whether the function around each place has the same masked code as the old one around the old value
    (`exact_body`), or differs only by the protector's noise (`protector_same`): the evidence
    `cdal patch-analyze --apply-safe` needs for a place found through a string or a vtable slot."""
    from . import protector

    import difflib

    from . import match

    md = shared.md
    for s, _site, _read in placed:
        if s.kind not in ("function", "code"):
            continue  # an offset is a number and a global has no code: neither has a body to compare
        a = s.old_value if s.kind == "function" else shared.old_codemap.containing(s.old_value)
        b = s.value if s.kind == "function" else shared.new_codemap.containing(s.value)
        if a is None or b is None:
            continue
        ra, rb = pack._body(shared.old_codemap, shared.old_img, a), pack._body(shared.new_codemap, shared.new_img, b)
        if ra is None or rb is None:
            continue
        # how alike the two functions are, the test a person used on 1.0.0.3840 (masked instructions, size)
        ta = [match._token(x) for x in md.disasm(shared.old_img.data[ra[0]:ra[1]], ra[0])]
        tb = [match._token(x) for x in md.disasm(shared.new_img.data[rb[0]:rb[1]], rb[0])]
        if ta and tb:
            s.similar = difflib.SequenceMatcher(None, ta[:_SIMILAR_MAX], tb[:_SIMILAR_MAX], autojunk=False).ratio()
        sa, sb = ra[1] - ra[0], rb[1] - rb[0]
        s.size_ratio = min(sa, sb) / max(sa, sb) if sa and sb else 0.0
        if s.kind == "code":
            ia = next(md.disasm(shared.old_img.data[s.old_value:s.old_value + 15], s.old_value), None)
            ib = next(md.disasm(shared.new_img.data[s.value:s.value + 15], s.value), None)
            tok = masked_token if s.how == "masked" else match._token
            s.site_same = ia is not None and ib is not None and tok(ia) == tok(ib)
            if s.old_value - a != s.value - b:
                continue  # moved inside its function: the bodies can't be the same
        if pack.fingerprint(md, shared.old_img, *ra) == pack.fingerprint(md, shared.new_img, *rb):
            s.exact_body = True
        elif protector.compare(md, shared.old_img, ra, shared.new_img, rb).same:
            s.protector_same = True


def _collisions(db: sourcedb.SourceDB, items: list[Suggestion], new_values: dict[int, int], new_build: str) -> None:
    """Marks each suggestion whose value another ID already has on the new build, or another suggestion
    gives too (offset IDs are numbers and can share one)."""
    kinds = {s.id: s.kind for s in db.symbols}
    taken: dict[int, list[int]] = {}
    for sid, v in new_values.items():
        if kinds.get(sid, "offset") != "offset":
            taken.setdefault(v, []).append(sid)
    mine: dict[int, list[int]] = {}
    for s in items:
        if s.value is not None and s.kind != "offset":
            mine.setdefault(s.value, []).append(s.id)
    for s in items:
        if s.value is None or s.kind == "offset":
            continue
        others = [i for i in taken.get(s.value, []) if i != s.id]
        twins = [i for i in mine.get(s.value, []) if i != s.id]
        why = []
        if others:
            why.append(f"ID {', '.join(map(str, others))} already has this value on {new_build}")
        if twins:
            why.append(f"the suggestion for ID {', '.join(map(str, twins))} gives this value too")
        s.collision = "; ".join(why)
        if s.collision and s.confidence in ("high", "medium"):
            s.note = (s.note + "; " if s.note else "") + "but " + s.collision
            s.confidence = "low"


def _by_bytes(db: sourcedb.SourceDB, old: sourcedb.Build, old_img: pe.Image, new_img: pe.Image,
              new_build: str, ids: list[int], log, shared=None, deferred=frozenset()) -> list[Suggestion]:
    """Pass 4: each ID a site of a throwaway pack signed on the old build and resolved on the new one."""
    md = shared.md if shared is not None else None
    old_map = shared.old_codemap if shared is not None else None
    new_map = shared.new_codemap if shared is not None else None
    by_id = db.by_id()
    out: dict[int, Suggestion] = {}
    sites, reads = [], {}
    for sid in ids:
        sym = by_id[sid]
        v = old.values[sid].value
        s = out[sid] = Suggestion(sid, sym.name, sym.kind, v, "not-found")
        site = v
        if sym.kind == "offset":
            site, op = _offset_anchor(old_img, sym, v)
            if site is None:
                s.note = f"no signature of it matches {old.build} any more, so the instruction that holds it is unknown"
                continue
            reads[sid] = op
        if sym.kind not in _SITE_KIND:
            s.note = f"kind {sym.kind} has no suggestions"
            continue
        site_doc = {"name": sym.name, "rva": hex(site), "kind": _SITE_KIND[sym.kind]}
        if site_doc["kind"] in ("function", "code"):
            site_doc["verify"] = "body"
        sites.append(site_doc)
    if not sites:
        return [out[i] for i in ids]

    with tempfile.TemporaryDirectory() as tmp:
        old_root = Path(tmp) / "old"
        signed = _sign("cdal-repair", old.build, old_img, sites, old_root, log, md, old_map)
        why = dict(signed.failed)
        names = {sym["name"]: sym["id"] for sym in signed.symbols}
        res = pack.resolve(old_root / "db", new_img)
        found: dict[str, tuple[int, str]] = {}
        for name, pid in names.items():
            for status, values in (("same-code", res.verified), ("code-changed", res.changed), ("found", res.found),
                                   ("code-changed", res.unverified)):
                if pid in values:
                    found[name] = (values[pid], status)
        for s in out.values():
            if s.name in found or s.name not in names:
                continue  # found, or never a site (its note says why)
            pid = names[s.name]
            if pid not in signed.values:
                s.note = f"no signature could be written for it on {old.build}: {why.get(s.name, 'no unique pattern')}"
            else:
                s.note = f"none of the code around it in {old.build} is in {new_build}: {res.failed.get(pid, 'no match')}"

        # A signature for each found site, written on the new build.
        new_sites = []
        for sid, s in out.items():
            if s.name not in found:
                continue
            site, s.status = found[s.name]
            if sid not in deferred:
                new_sites.append({"name": s.name, "rva": hex(site), "kind": _SITE_KIND[s.kind]})
            s.value = site
            if sid in reads:
                op = reads[sid]
                r = run_ops(new_img, site, [op])
                s.value = r.value if r.ok else None
        if not new_sites:
            return [out[i] for i in ids]
        resigned = _sign("cdal-repair", new_build, new_img, new_sites, Path(tmp) / "new", log, md, new_map)
        failed_new = dict(resigned.failed)
        for sym in resigned.symbols:
            s = next(x for x in out.values() if x.name == sym["name"])
            if not sym["signatures"]:
                s.note = f"found, but no signature could be written for it on {new_build}: " \
                         f"{failed_new.get(s.name, 'no unique pattern')}"
                continue
            g = sym["signatures"][0]
            ops = list(g["ops"]) + ([str(reads[s.id])] if s.id in reads else [])
            r = resolve_signature(new_img, g["pattern"], parse_ops(ops))
            if r.ok and r.value == s.value:
                s.pattern, s.ops = g["pattern"], ops
            else:
                s.note = "found, but the written signature doesn't lead back to it"
    return [out[i] for i in ids]


_STATUS = {
    "same-code": "the same code is {where}",
    "code-changed": "found {where}, but the function's code changed: check that it still does the same thing",
    "code-changed+": "{confidence} confidence: found {where}; the function's code changed, but matching functions "
                     "between the builds puts it in the same place",
    "found": "found {where} through the code that uses it",
    "matched": "{confidence} confidence: found {where} {how}",
    "not-found": "not found",
}
_HOW = {"str": "through the one use of its string", "rtti": "through its class's aligned vtable slots",
        "match": "by matching functions between the builds",
        "str-sibling": "through another string of its function, its own string being gone",
        "masked": "inside its matched function, with the displacements around it masked"}
_OFFSET_STATUS = {
    "same-code": "the instruction that holds it is unchanged and holds {value}",
    "code-changed": "the instruction that holds it holds {value}, but the function's code changed: check it",
    "found": "the instruction that holds it holds {value}",
    "matched": "{confidence} confidence: the matching instruction on the new build holds {value}",
}


def markdown(old_build: str, new_build: str, items: list[Suggestion]) -> str:
    """The pull request's section on what to do about each broken ID."""
    if not items:
        return ""
    ok = [s for s in items if s.pattern]
    out = ["### Repair suggestions", "",
           f"The code around each broken ID in {old_build}, looked for in {new_build} (`cdal suggest`): first through "
           "the one use of a string it has a signature for, then through its class's vtable slots aligned between "
           "the builds, then by matching functions between the builds (callers, callees, strings, vtable slots), "
           "and last by its old bytes. A matched value says how sure it is: high has been right every time it was "
           "tested, check medium and low in a disassembler first. "
           f"{len(ok)} of {len(items)} have a suggested signature. For each one: check the place in a disassembler, "
           "then add the signature as the first entry of the ID's `signatures` in `db/symbols` "
           "(docs/maintainers/MAINTAINING.md, \"When a signature fails\") and run `resolve` again.", ""]
    for s in items:
        if s.kind == "offset" and s.value is not None:
            what = _OFFSET_STATUS[s.status].format(value=f"`0x{s.value:X}`", confidence=s.confidence.capitalize())
        else:
            key = "code-changed+" if s.status == "code-changed" and s.confidence else s.status
            what = _STATUS[key].format(where=f"at `0x{s.value:X}`" if s.value is not None else "",
                                       confidence=s.confidence.capitalize(), how=_HOW.get(s.how, _HOW["match"]))
        line = f"- **{s.id}** `{s.name}` ({s.kind}, `0x{s.old_value:X}` in {old_build}): {what}."
        if s.note:
            line += f" {s.note[0].upper() + s.note[1:]}."
        out.append(line)
        if s.pattern:
            sig = {"pattern": s.pattern, "ops": s.ops, "source": f"cdal suggest, {new_build}"}
            out += ["", "  ```json", "  " + json.dumps(sig), "  ```", ""]
            if s.func_pattern:
                sig = {"pattern": s.func_pattern, "ops": s.func_ops, "source": f"cdal suggest, {new_build}"}
                out += ["  With it, for CDAL 0.8 and later (no byte distances inside the function):", "",
                        "  ```json", "  " + json.dumps(sig, ensure_ascii=False), "  ```", ""]
    out.append("")
    return "\n".join(out)
