"""The in-game ID check: hook every function and code ID of a build and read every data ID, in the running game.

The offline tools say where an ID is; only the running game says whether that place behaves like the
ID's description. `plan` writes a probe.txt for CDAL.Probe.asi (tools/probe) that

* puts a mid hook, which only counts hits, at each function and code ID: placing it proves the bytes
  there decode as instructions and can be hooked, and a hit proves the code runs;
* reads each data ID every few seconds: after the dereferences its description names, the object's
  RTTI class (a manager's `sInstance` should hold that manager), or the raw bytes.

Before anything goes into probe.txt, the site is checked against the exe on disk, so the probe never
patches a place that could break the game: a function ID must start a function of the exe's function
table, a code ID must start an instruction, and no jump may land inside the 5 bytes a hook replaces.
What fails these checks is reported without starting the game.

`report` reads the probe's log back and says, for each ID, what the game showed. tools/id-check.ps1
runs the whole thing: it starts the game with only cdal.dll, the probe and Crimson FastLoad (which loads
the newest save), waits in the world, closes the game and writes the report.
"""

from __future__ import annotations

import bisect
import json
import re
from dataclasses import asdict, dataclass, field

from . import pe
from .request import Functions

# Kinds the game can check: hooks for code, readings for data. Offsets and vtables are checked offline
# (by the audit), so they are left out.
HOOK_KINDS = ("function", "code")
WATCH_KINDS = ("data",)

_DEREF_WORDS = {"none": 0, "zero": 0, "once": 1, "one": 1, "twice": 2, "two": 2, "three": 3, "thrice": 3}
_DEREF = re.compile(r"dereferenc\w*\s+(?:(?:it|this|the|that)\s+(?:[\w-]+\s+)?)?"
                    r"(none|zero|once|one|twice|two|three|thrice|\d)\b", re.IGNORECASE)
_NO_DEREF = re.compile(r"no (?:pointer )?dereferenc|without dereferenc|read directly|dereference none|"
                       r"(?:do not|don't|never) dereferenc", re.IGNORECASE)
_ONE_DEREF = re.compile(r"one dereference|dereferenc\w* (?:the|this) (?:slot|pointer|global)", re.IGNORECASE)


@dataclass
class Item:
    id: int
    name: str
    kind: str
    value: int
    check: str              # "hook", "watch" or "skipped"
    label: str = ""
    deref: int = 0
    expect: str = ""        # class name a watched object should have ("" when the name doesn't say)
    note: str = ""          # why it was skipped, or what the offline check saw
    first: bool = False     # repaired on this build: checked first
    run: int = 0            # which game run checks it (1, 2, ...; 0: none)
    known_class: bool = True  # the game has a class named `expect` (or `expect`Manager)


@dataclass
class Plan:
    build: str
    pe_timestamp: int
    size_of_image: int
    items: list[Item] = field(default_factory=list)
    left_out: int = 0       # over the limit
    runs: int = 1           # game runs: cdal.dll has 512 mid hook sites per process

    def to_json(self) -> dict:
        return {"build": self.build, "pe_timestamp": hex(self.pe_timestamp), "size_of_image": hex(self.size_of_image),
                "left_out": self.left_out, "runs": self.runs, "items": [asdict(i) | {"value": hex(i.value)} for i in self.items]}

    @classmethod
    def from_json(cls, d: dict) -> "Plan":
        items = [Item(**(i | {"value": int(i["value"], 16)})) for i in d["items"]]
        return cls(d["build"], int(d["pe_timestamp"], 16), int(d["size_of_image"], 16), items, d.get("left_out", 0),
                   d.get("runs", 1))


def deref_count(sym) -> int:
    """How many pointer reads a data ID's description asks for (1 when it doesn't say and the name is a
    singleton, else 0: the bytes at the address are read as they are)."""
    text = sym.description or ""
    if _NO_DEREF.search(text):
        return 0
    m = _DEREF.search(text)
    if m:
        w = m.group(1).lower()
        return int(w) if w.isdigit() else _DEREF_WORDS[w]
    if _ONE_DEREF.search(text):
        return 1
    return 1 if sym.name.split("::")[-1] in ("sInstance", "Instance", "sSingleton") else 0


def expected_class(sym) -> str:
    """`Foo::sInstance` should hold a Foo (or a class derived from it, which RTTI names instead)."""
    parts = sym.name.split("::")
    if len(parts) >= 2 and parts[-1] in ("sInstance", "Instance", "sSingleton"):
        return parts[-2]
    return ""


def _class(rtti_name: str) -> str:
    return rtti_name[4:].split("@", 1)[0] if rtti_name.startswith(".?A") else rtti_name


def class_matches(rtti_name: str, expect: str) -> bool:
    """`.?AVClientActorManager@pa@@` is a ClientActorManager; the namespace doesn't matter. The game names
    most tables' managers `<Name>Manager`, so `ItemGroupInfo::sInstance` holding an ItemGroupInfoManager
    matches too."""
    first = _class(rtti_name).lower()
    return first in (expect.lower(), expect.lower() + "manager")


def _disassembler():
    from capstone import CS_ARCH_X86, CS_MODE_64, Cs
    md = Cs(CS_ARCH_X86, CS_MODE_64)
    md.detail = True
    return md


_PATCH = 5  # bytes a hook replaces: a rel32 jmp


def _branch_targets(md, img: pe.Image, funcs: Functions, primary: int) -> set[int]:
    out: set[int] = set()
    for lo, hi in funcs.parts(primary):
        for x in md.disasm(img.data[lo:hi], lo):
            if (x.mnemonic.startswith("j") or x.mnemonic.startswith("loop")) and x.operands and x.operands[0].type == 2:
                out.add(x.operands[0].imm)
    return out


def hook_safety(md, img: pe.Image, funcs: Functions, kind: str, rva: int) -> str:
    """"" when a mid hook at `rva` can't break the game, else why not."""
    return hook_span(md, img, funcs, kind, rva)[0]


def hook_span(md, img: pe.Image, funcs: Functions, kind: str, rva: int) -> tuple[str, int]:
    """(why not, "" when safe; the end of the bytes a hook at `rva` replaces: whole instructions)."""
    i = bisect.bisect_right(funcs.begins, rva) - 1
    inside = i >= 0 and rva < funcs.ends[i]
    if not inside:
        # Leaf functions have no entry in the function table. Hook only when the first instructions
        # decode cleanly over the 5 bytes and none of them ends the code.
        insns = list(md.disasm(img.data[rva:rva + 32], rva))
        end = rva
        for x in insns:
            if end >= rva + _PATCH:
                break
            if x.mnemonic in ("ret", "int3", "jmp", "ud2") and x.address + x.size < rva + _PATCH:
                return "too short to hook (the code ends within 5 bytes)", rva
            end = x.address + x.size
        if end < rva + _PATCH:
            return "the bytes there don't decode as instructions", rva
        return "", end
    lo, hi, primary = funcs.begins[i], funcs.ends[i], funcs.primary[i]
    if kind == "function" and rva != primary and rva != lo:
        return f"inside the function at 0x{primary:X}, not at a function start", rva
    starts, ends = [], []
    for x in md.disasm(img.data[lo:hi], lo):
        starts.append(x.address)
        ends.append(x.address + x.size)
    k = bisect.bisect_left(starts, rva)
    if k == len(starts) or starts[k] != rva:
        return "not at the start of an instruction (fine for a byte patch, not for a hook)", rva
    end = rva
    while k < len(starts) and end < rva + _PATCH:
        end = ends[k]
        k += 1
    if end < rva + _PATCH:
        return "too short to hook (the function ends within 5 bytes)", rva
    if any(rva < t < end for t in _branch_targets(md, img, funcs, primary)):
        return "a jump lands inside the 5 bytes a hook would replace", rva
    return "", end


def _repaired_here(sym, build: str) -> bool:
    return any(build in (s.source or "") for s in sym.signatures)


# cdal.dll keeps a mid hook's site (and its slot) until the game closes, and has 512 slots: one run hooks at
# most this many places, leaving room for the mods that stay loaded (Crimson FastLoad).
PER_RUN = 450
# Two hooks whose replaced bytes (whole instructions, 5 bytes or more) overlap go into different runs:
# cdal.dll refuses a hook that overlaps another one.


def plan(db, img: pe.Image, ids: set[int] | None = None, limit: int = 0, per_run: int = PER_RUN,
         log=print) -> Plan:
    """What to check for the build `img` is, from its values in the database. A `limit` of 0 means every ID."""
    ts, size = img.timestamp, img.size_of_image
    build = next((b for b in db.builds if b.pe_timestamp == ts and b.size_of_image == size), None)
    if build is None:
        raise ValueError(f"the database has no build with PE timestamp 0x{ts:X} and SizeOfImage 0x{size:X}")
    syms = db.by_id()
    rows = []
    for sid, bv in sorted(build.values.items()):
        sym = syms.get(sid)
        if sym is None or sym.retired or sym.kind not in HOOK_KINDS + WATCH_KINDS:
            continue
        if ids is not None and sid not in ids:
            continue
        rows.append((not _repaired_here(sym, build.build), sid, sym, bv.value))
    rows.sort(key=lambda r: (r[0], r[1]))
    funcs = Functions(img)
    md = _disassembler()
    out = Plan(build.build, ts, size)
    spans: dict[int, int] = {}
    for later, sid, sym, value in rows:
        it = Item(sid, sym.name, sym.kind, value, "skipped", first=not later)
        if sym.kind in HOOK_KINDS:
            why, end = hook_span(md, img, funcs, sym.kind, value)
            spans[value] = end
            if why:
                it.note = why
            else:
                it.check = "hook"
        else:
            it.check, it.deref, it.expect = "watch", deref_count(sym), expected_class(sym)
        out.items.append(it)
    live = [i for i in out.items if i.check != "skipped"]
    for it in live[limit:] if limit > 0 else []:
        it.check, it.note = "skipped", "over the --limit of IDs to check"
        out.left_out += 1
    # One hook or reading per address: two IDs at the same place share it.
    labels: dict[tuple[str, int], list[Item]] = {}
    for it in out.items:
        if it.check != "skipped":
            labels.setdefault((it.check, it.value), []).append(it)
    for same in labels.values():
        label = "+".join(f"id{i.id}" for i in same)
        for i in same:
            i.label = label
    # Hooks into as few runs as fit, spread evenly, never two whose bytes overlap in one run.
    unique = len({i.value for i in out.items if i.check == "hook"})
    runs: list[list[tuple[int, int]]] = [[] for _ in range(-(-unique // per_run))]
    placed: dict[int, int] = {}
    for it in out.items:
        if it.check != "hook":
            continue
        if it.value in placed:
            it.run = placed[it.value]
            continue
        free = [k for k, addrs in enumerate(runs)
                if len(addrs) < per_run and not _overlaps(addrs, it.value, spans[it.value])]
        if free:
            k = min(free, key=lambda j: len(runs[j]))
        else:
            runs.append([])
            k = len(runs) - 1
        bisect.insort(runs[k], (it.value, spans[it.value]))
        it.run = placed[it.value] = k + 1
    out.runs = max(1, len(runs))
    watched = [i for i in out.items if i.check == "watch"]
    for it in watched:
        it.run = 1
    if any(i.expect for i in watched):
        from . import rtti
        names = {_class(n).lower() for n in rtti.type_descriptors(img).values()}
        for it in watched:
            if it.expect:
                it.known_class = it.expect.lower() in names or it.expect.lower() + "manager" in names
    n = {k: sum(i.check == k for i in out.items) for k in ("hook", "watch", "skipped")}
    log(f"{build.build}: {n['hook']} hooks in {out.runs} game run(s), {n['watch']} readings, {n['skipped']} not "
        f"checked in game ({sum(i.first for i in out.items)} IDs repaired on this build go first)")
    return out


def _overlaps(spans: list[tuple[int, int]], lo: int, hi: int) -> bool:
    """Whether [lo, hi) overlaps one of the sorted, non-overlapping spans."""
    i = bisect.bisect_left(spans, (lo, hi))
    return (i < len(spans) and spans[i][0] < hi) or (i > 0 and spans[i - 1][1] > lo)


def probe_txt(p: Plan, run: int = 1, delay: int = 20, batch: int = 50, every: int = 5) -> str:
    lines = [f"# CDAL.Probe sites for {p.build}, game run {run} of {p.runs}, written by cdal_tools idcheck plan. "
             "Hooks only count hits.",
             f"build 0x{p.pe_timestamp:X} 0x{p.size_of_image:X}", f"delay {delay}", f"batch {batch}",
             f"every {every}", "hits 1"]
    seen = set()
    for it in p.items:
        if it.check == "skipped" or it.run != run or (it.check, it.value) in seen:
            continue
        seen.add((it.check, it.value))
        if it.check == "hook":
            lines.append(f"0x{it.value:X} {it.label}")
        else:
            lines.append(f"watch 0x{it.value:X} {it.label} deref {it.deref}")
    return "\n".join(lines) + "\n"


# --- reading the probe's log back ------------------------------------------------------------------------

_LINE = re.compile(r"^\d\d:\d\d:\d\d\.\d{3}  (.*)$")


@dataclass
class Seen:
    hooked: bool | None = None   # None: no line (the probe never got to it)
    error: str = ""
    hits: int = 0
    readings: list[str] = field(default_factory=list)


def read_log(text: str) -> tuple[dict[str, Seen], list[str]]:
    seen: dict[str, Seen] = {}
    other: list[str] = []
    for raw in text.splitlines():
        m = _LINE.match(raw.strip())
        msg = m.group(1) if m else raw.strip()
        if not msg:
            continue
        if msg.startswith("watch ") and ": " in msg:
            label, reading = msg[6:].split(": ", 1)
            seen.setdefault(label, Seen()).readings.append(reading)
            continue
        hm = re.match(r"^(\S+) at 0x[0-9A-Fa-f]+: (hooked|not hooked: (.*))$", msg)
        if hm:
            s = seen.setdefault(hm.group(1), Seen())
            s.hooked = hm.group(2) == "hooked"
            s.error = hm.group(3) or ""
            continue
        nm = re.match(r"^(id\d\S*) #(\d+)", msg)
        if nm:  # a hit can be logged before the line that says the hook is in
            hs = seen.setdefault(nm.group(1), Seen())
            hs.hits = max(hs.hits, int(nm.group(2)))
            continue
        other.append(msg)
    return seen, other


@dataclass
class Result:
    item: Item
    status: str     # "ok", "problem", "unknown" (the run didn't show either way), "not checked"
    says: str


def _judge(it: Item, s: Seen | None, finished: bool | None) -> Result:
    """`finished`: the probe placed all of its run's hooks; None when that run left no log at all."""
    if it.check == "skipped":
        bad = it.kind == "function" and "not at a function start" in it.note
        return Result(it, "problem" if bad else "not checked", it.note)
    if s is None and finished is None:
        return Result(it, "not checked", f"game run {it.run} wasn't made, or left no probe log")
    if it.check == "hook":
        if s is None or s.hooked is None:
            why = "the probe never got to it" + ("" if finished else " (the game closed while the hooks were placed)")
            return Result(it, "problem" if not finished else "unknown", why)
        if not s.hooked:
            # cdal.dll's own limits say nothing about the value: SafetyHook can't relocate every
            # instruction, another loaded mod may hook the same bytes, and a process has 512 mid hook sites.
            if any(w in s.error for w in ("SafetyHook could not", "overlaps", "too many mid hook sites")):
                return Result(it, "unknown", f"couldn't be hooked here: {s.error}")
            return Result(it, "problem", f"the hook could not be placed: {s.error}")
        if s.hits:
            return Result(it, "ok", "hooked, and it ran")
        return Result(it, "unknown", "hooked, but it didn't run during the check (that part of the game wasn't used)")
    if s is None or not s.readings:
        return Result(it, "unknown", "never read (the game closed first)")
    last = s.readings[-1]
    if last == "unreadable":
        return Result(it, "problem", "the memory there can't be read" + (f" after {it.deref} dereference(s)" if it.deref else ""))
    if last == "null":
        return Result(it, "unknown", "held 0 the whole time" if len(s.readings) == 1 else "0 at the end of the check")
    if last.startswith("bytes "):
        return Result(it, "ok", f"read: {last[6:]}" + (f" ({len(s.readings)} different values)" if len(s.readings) > 1 else ""))
    cls = last.split(" class ", 1)[1] if " class " in last else ""
    if not cls:
        return Result(it, "unknown", "points to an object with no RTTI class")
    if it.expect and not class_matches(cls, it.expect):
        if not it.known_class:
            return Result(it, "unknown", f"points to a `{cls}`; the game has no class named {it.expect}, so check "
                                         "that the ID's name means this one")
        return Result(it, "problem", f"points to a `{cls}`, not a {it.expect}")
    return Result(it, "ok", f"points to a `{cls}`")


def report(p: Plan, logs: list[str] | str) -> tuple[list[Result], list[str]]:
    """`logs[k]` is the probe's log of game run k+1 ("" for a run that didn't happen)."""
    if isinstance(logs, str):
        logs = [logs]
    seen: dict[str, Seen] = {}
    other: list[str] = []
    finished: dict[int, bool] = {}
    for k, text in enumerate(logs, 1):
        s, o = read_log(text)
        seen.update(s)
        other += o
        finished[k] = any(x.startswith("all sites done:") for x in o) if text.strip() else None
    results = [_judge(it, seen.get(it.label), finished.get(it.run)) for it in p.items]
    return results, other


def report_json(p: Plan, results: list[Result], other: list[str]) -> dict:
    counts = {k: sum(r.status == k for r in results) for k in ("ok", "problem", "unknown", "not checked")}
    return {"build": p.build, "counts": counts, "problems": counts["problem"],
            "results": [{"id": r.item.id, "name": r.item.name, "kind": r.item.kind, "value": hex(r.item.value),
                         "status": r.status, "says": r.says, "repaired_here": r.item.first} for r in results],
            "probe_notes": [o for o in other if not o.startswith(("batch done:", "all sites done:", "watching "))]}


def markdown(p: Plan, results: list[Result], other: list[str]) -> str:
    c = report_json(p, results, other)["counts"]
    lines = [f"# In-game ID check, {p.build}", "",
             f"{c['ok']} IDs behaved as described, {c['problem']} have a problem, {c['unknown']} the run couldn't "
             f"tell, {c['not checked']} weren't checked in game.", "",
             "A function or code ID is right when its hook was placed and ran; a data ID when its reading is "
             "readable and, for a `sInstance`, holds an object of that class. \"Couldn't tell\" is usually code "
             "for a part of the game the check didn't use, or a global that is still empty in the world.", ""]
    done = [o[len("all sites done: "):] for o in other if o.startswith("all sites done:")]
    if done:
        lines += [f"Probe, {len(done)} of {p.runs} game run(s): " + "; ".join(done) + ".", ""]
    for title, status in (("Problems", "problem"), ("Couldn't tell", "unknown"), ("Not checked in game", "not checked")):
        rows = [r for r in results if r.status == status]
        if not rows:
            continue
        lines += [f"## {title} ({len(rows)})", "", "| ID | Name | Kind | Value | What the game showed |", "|---|---|---|---|---|"]
        for r in rows[:400]:
            rep = " (repaired on this build)" if r.item.first else ""
            lines.append(f"| {r.item.id} | `{r.item.name}` | {r.item.kind} | `0x{r.item.value:X}` | {r.says}{rep} |")
        if len(rows) > 400:
            lines.append(f"| | | | | and {len(rows) - 400} more (see the JSON) |")
        lines.append("")
    notes = report_json(p, results, other)["probe_notes"]
    if notes:
        lines += ["## Probe messages", ""] + [f"- {n}" for n in notes[:50]] + [""]
    return "\n".join(lines)


def save_plan(p: Plan, path) -> None:
    with open(path, "w", encoding="utf-8") as f:
        json.dump(p.to_json(), f, indent=1)


def load_plan(path) -> Plan:
    with open(path, encoding="utf-8") as f:
        return Plan.from_json(json.load(f))
