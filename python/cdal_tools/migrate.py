"""`cdal migrate-signatures`: moves fragile signatures to func_start and find_in_func, once, checked on every dump.

Two kinds of signature break when the compiler moves code inside a function, though the anchor they start from is
still there:

- a `function` ID's `str`/`wstr` signature with `add -N` from the string's lea back to the function's start: the
  lea moves whenever the code before it changes. `func_start` finds the start from .pdata instead, and an
  `expect` of the prologue right after it is dropped (a changed stack frame would fail it at the right entry).
- an `rtti` signature that reaches a function through a vtable slot (or a call), then walks `add N; expect P` to an
  instruction in it: any change before that instruction moves it. `find_in_func P` finds P in the function instead,
  when it is there once.

A signature is moved only when the new one gives the stored value on every build in `dumps/` where the old one
did, and gives no other value on any build with a stored value. It keeps its place in `signatures` (a
`game_code.signature` index still names it). cdal.dll before 0.8 skips a signature it can't parse, so an ID keeps
at least one byte-pattern signature it can run: when it has none, one is written on the newest dump with a value
(`request.make_signature`) and checked the same way, and without one the ID is left as it is.
"""

from __future__ import annotations

import copy
import json
import re
import time
from dataclasses import dataclass, field
from pathlib import Path

from . import pe, sourcedb
from .pattern import (PatternError, is_rtti, is_str, parse_ops, prefetch_strings, resolve_signature, use_rtti_index,
                      uses_find_ptr, uses_func_ops, uses_store32)

_NEG_ADD = re.compile(r"add -(0x[0-9a-fA-F]+|\d+)$")
_POS_ADD = re.compile(r"add (0x[0-9a-fA-F]+|\d+)$")
_ENTRY_OPS = ("ptr", "rip", "call", "func_start")  # after these the cursor is at a function's start
MIN_FIXED = 6  # fixed bytes an expect needs to become a find_in_func


@dataclass
class Candidate:
    id: int
    name: str
    kind: str
    index: int                           # the signature's place in `signatures`
    pattern: str
    ops: list[str]
    variants: list[list[str]]            # new ops to try, best first
    results: dict[str, dict] = field(default_factory=dict)  # build -> {"old": value|None, "new": [value|None, ...]}


def _fixed(expect: str) -> int:
    return sum(t not in ("?", "??") for t in expect.split()[1:])


def _at_start(ops: list[str], i: int) -> bool:
    """True if the cursor before ops[i] is where a ptr, rip, call or func_start left it (an expect doesn't move it)."""
    j = i - 1
    while j >= 0 and ops[j].startswith("expect "):
        j -= 1
    return j >= 0 and ops[j].split()[0] in _ENTRY_OPS


def _tail(ops: list[str], i: int) -> int | None:
    """For the pair `add N; expect P` at ops[i]: 1 when the next op is `add -N` back to where the pair started (it
    becomes `func_start`), 0 when the ops after it stay inside P's bytes until they leave through a ptr, rip or call
    (or end), and None when they move by a distance from P: after find_in_func that distance would be stale, so
    the pair stays as it is."""
    n = int(ops[i].split()[1], 0)
    width = len(ops[i + 1].split()) - 1
    rest = ops[i + 2:]
    if rest and (m := _NEG_ADD.match(rest[0])) and int(m.group(1), 0) == n:
        return 1
    at = 0
    for o in rest:
        w = o.split()
        if w[0] in ("ptr", "rip", "call", "func_start", "find_in_func", "find_ptr"):
            off = int(w[1], 0) if w[0] in ("ptr", "rip") else 0
            return 0 if 0 <= at + off < width else None
        if w[0] == "add":
            at += int(w[1], 0)
        elif w[0] == "read":
            off = int(w[-1], 0)
            return 0 if 0 <= at + off < width else None
        elif w[0] != "expect":
            return None
    return 0 if 0 <= at < width else None


def _variants(kind: str, pattern: str, ops: list[str]) -> list[list[str]]:
    """The new ops to try for one signature, the one that moves the most first; [] when nothing applies."""
    out: list[list[str]] = []
    if is_str(pattern) and kind == "function" and ops and _NEG_ADD.match(ops[0]):
        # The one use of a unique string plus .pdata already proves the entry; an `expect` of the prologue right
        # after it only breaks when the stack frame or saved registers change (patch day's audit checks the body).
        # Kept when other ops follow it.
        if all(o.startswith("expect ") for o in ops[1:]):
            out.append(["func_start"])
        out.append(["func_start"] + ops[1:])
    if is_rtti(pattern) or is_str(pattern):
        pairs = [i for i in range(1, len(ops) - 1)
                 if _POS_ADD.match(ops[i]) and ops[i + 1].startswith("expect ") and _fixed(ops[i + 1]) >= MIN_FIXED
                 and _at_start(ops, i) and _tail(ops, i) is not None]
        for chosen in ([pairs] if len(pairs) > 1 else []) + [[i] for i in pairs]:
            new: list[str] = []
            i = 0
            while i < len(ops):
                if i in chosen:
                    new.append("find_in_func " + ops[i + 1][len("expect "):])
                    back = _tail(ops, i)
                    if back:  # `add -N` back to the function's start: func_start, which needs no distance
                        new.append("func_start")
                    i += 2 + back
                else:
                    new.append(ops[i])
                    i += 1
            out.append(new)
    good = []
    for v in out:
        try:
            parse_ops(v)
        except PatternError:
            continue
        if v not in good:
            good.append(v)
    return good


def candidates(db: sourcedb.SourceDB) -> list[Candidate]:
    out = []
    for s in sorted(db.symbols, key=lambda s: s.id):
        if s.retired:
            continue
        for i, g in enumerate(s.signatures):
            if g.index is not None or uses_func_ops(g.ops) or uses_find_ptr(g.ops) or uses_store32(g.ops):
                continue
            v = _variants(s.kind, g.pattern, list(g.ops))
            if v:
                out.append(Candidate(s.id, s.name, s.kind, i, g.pattern, list(g.ops), v))
    return out


def dump_images(dumps: Path, builds: list[str]) -> dict[str, Path]:
    """The exe (else the .cddump) in `dumps` for each build that has one."""
    out = {}
    for b in builds:
        for name in (f"{b}.exe", f"{b}.cddump"):
            if (dumps / name).is_file():
                out[b] = dumps / name
                break
    return out


def _value(r, kind: str) -> int | None:
    return r.value if r.ok and r.is_value == (kind == "offset") else None


def check(db: sourcedb.SourceDB, cands: list[Candidate], images: dict[str, Path], log=print,
          extra: dict[int, dict] | None = None) -> None:
    """Resolves every candidate's old and new signatures on each image, one image at a time, into `results`.
    `extra` (id -> signature dict) are fallback byte signatures to check the same way, into their "fallback" key."""
    builds = {b.build: b for b in db.builds}
    for build, path in images.items():
        t0 = time.monotonic()
        img = pe.load_image(path)
        use_rtti_index(img)
        prefetch_strings(img, {c.pattern for c in cands if is_str(c.pattern)})
        values = builds[build].values
        for c in cands:
            if c.id not in values:
                continue
            old = _value(resolve_signature(img, c.pattern, parse_ops(c.ops), allow_hooked=False), c.kind)
            new = [_value(resolve_signature(img, c.pattern, parse_ops(v), allow_hooked=False), c.kind)
                   for v in c.variants]
            c.results[build] = {"stored": values[c.id].value, "old": old, "new": new}
        for sid, g in (extra or {}).items():
            if sid in values:
                kind = db.by_id()[sid].kind
                r = resolve_signature(img, g["pattern"], parse_ops(g.get("ops", [])), allow_hooked=False)
                g.setdefault("results", {})[build] = {"stored": values[sid].value, "value": _value(r, kind)}
        del img
        log(f"  {build}: {len(cands)} signatures checked in {time.monotonic() - t0:.0f} s")


def choose(c: Candidate) -> int | None:
    """The first variant that is never wrong and gives the stored value wherever the old signature did."""
    if not c.results:
        return None
    for k in range(len(c.variants)):
        ok = True
        for res in c.results.values():
            new = res["new"][k]
            if new is not None and new != res["stored"]:
                ok = False  # a wrong value
            if res["old"] == res["stored"] and new != res["stored"]:
                ok = False  # it would lose a build the old one had
        if ok and any(res["new"][k] == res["stored"] for res in c.results.values()):
            return k
    return None


def is_classic(g) -> bool:
    """A byte-pattern signature that a cdal.dll before 0.8 can run."""
    pattern = g["pattern"] if isinstance(g, dict) else g.pattern
    ops = g.get("ops", []) if isinstance(g, dict) else g.ops
    return not (is_str(pattern) or is_rtti(pattern) or uses_func_ops(ops) or uses_find_ptr(ops) or uses_store32(ops))


def fallback_signature(db: sourcedb.SourceDB, sym: sourcedb.Symbol, images: dict[str, Path], cache: dict) -> dict | None:
    """A byte signature written on the newest dump where the ID has a value, or None."""
    from .request import Functions, _disassembler, make_signature

    builds = sorted((b for b in db.builds if b.build in images and sym.id in b.values),
                    key=lambda b: [int(x) for x in b.build.split(".")])
    if not builds or sym.kind not in ("function", "code"):
        return None
    b = builds[-1]
    if b.build not in cache:
        img = pe.load_image(images[b.build])
        cache.clear()
        cache[b.build] = (img, Functions(img), _disassembler())
    img, funcs, md = cache[b.build]
    sig = make_signature(md, img, b.values[sym.id].value, funcs)
    if sig is None:
        return None
    return {"pattern": sig.pattern, "ops": sig.ops,
            "source": f"cdal migrate-signatures, written on {b.build} as the fallback for cdal.dll before 0.8"}


def fallback_ok(g: dict) -> bool:
    res = g.get("results", {})
    return (any(r["value"] == r["stored"] for r in res.values())
            and all(r["value"] in (None, r["stored"]) for r in res.values()))


def migrate(db: sourcedb.SourceDB, dumps: Path, write: bool, log=print, ids: set[int] | None = None) -> dict:
    """Finds, checks and (with `write`) applies the migration. Returns the report."""
    from .repair import _replace_symbol

    cands = [c for c in candidates(db) if ids is None or c.id in ids]
    images = dump_images(dumps, [b.build for b in db.builds])
    log(f"{len(cands)} signatures of {len({c.id for c in cands})} IDs to check on {len(images)} dumps: "
        + ", ".join(images))
    check(db, cands, images, log)
    by_id = db.by_id()
    chosen: dict[int, list[tuple[Candidate, int]]] = {}
    report: dict = {"migrated": [], "kept": [], "no_fallback": [], "strict": 0}
    for c in cands:
        k = choose(c)
        if k is None:
            lost = sorted(b for b, r in c.results.items() if r["old"] == r["stored"]
                          and all(n != r["stored"] for n in r["new"]))
            report["kept"].append({"id": c.id, "signature": c.index, "ops": c.ops,
                                   "why": "no new form gives the stored value on " + ", ".join(lost) if lost
                                   else "a new form gives another value on some build, or none gives a value"})
            continue
        chosen.setdefault(c.id, []).append((c, k))
    # Every ID keeps a signature cdal.dll before 0.8 can run.
    need: dict[int, dict] = {}
    cache: dict = {}
    for sid in list(chosen):
        sym = by_id[sid]
        if any(is_classic(g) for g in sym.signatures):
            continue
        g = fallback_signature(db, sym, images, cache)
        if g is None:
            report["no_fallback"].append({"id": sid, "why": "no byte signature could be written for it"})
            del chosen[sid]
        else:
            need[sid] = g
    cache.clear()
    if need:
        log(f"checking {len(need)} fallback byte signatures written for IDs that had none")
        check(db, [], images, log, extra=need)
        for sid, g in need.items():
            if not fallback_ok(g):
                report["no_fallback"].append({"id": sid, "why": "the byte signature written for it isn't right on "
                                                                "every dump"})
                del chosen[sid]
    # Apply.
    by_file: dict[str, dict[int, dict]] = {}
    for sid, picks in sorted(chosen.items()):
        sym = by_id[sid]
        doc = _symbol_doc(db, sym)
        for c, k in picks:
            g = doc["signatures"][c.index]
            assert g["pattern"] == c.pattern and list(g.get("ops", [])) == c.ops
            g["ops"] = c.variants[k]
            builds = sorted(b for b, r in c.results.items() if r["new"][k] == r["stored"])
            g["source"] = (g.get("source", "") + "; moved to " + ("func_start" if "func_start" in c.variants[k]
                           and "func_start" not in c.ops else "find_in_func") + " by cdal migrate-signatures, "
                           f"checked on {len(builds)} builds").lstrip("; ")
            strict = all(r["new"][k] == r["stored"] for r in c.results.values())
            report["strict"] += strict
            report["migrated"].append({"id": sid, "name": sym.name, "signature": c.index, "pattern": c.pattern,
                                       "old": c.ops, "new": c.variants[k], "builds": builds,
                                       "every_build": strict})
        if sid in need:
            g = {k: v for k, v in need[sid].items() if k != "results"}
            doc["signatures"].append(g)
            report.setdefault("fallbacks", []).append({"id": sid, **g})
        by_file.setdefault(sym.file, {})[sid] = doc
    if write:
        for name, docs in by_file.items():
            path = db.root / "symbols" / name
            text = path.read_text(encoding="utf-8")
            for sid, doc in docs.items():
                text = _replace_symbol(text, sid, doc)
            path.write_text(text, encoding="utf-8", newline="\n")
    report["summary"] = {"candidates": len(cands), "migrated": len(report["migrated"]),
                         "ids": len({m["id"] for m in report["migrated"]}), "kept": len(report["kept"]),
                         "no_fallback": len(report["no_fallback"]), "fallbacks_written": len(report.get("fallbacks", [])),
                         "dumps": list(images)}
    return report


def _symbol_doc(db: sourcedb.SourceDB, sym: sourcedb.Symbol) -> dict:
    doc = json.loads((db.root / "symbols" / sym.file).read_text(encoding="utf-8"))
    return copy.deepcopy(next(s for s in doc["symbols"] if s["id"] == sym.id))
