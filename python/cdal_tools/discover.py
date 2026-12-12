"""What the game has that CDAL has no ID for yet, from the game's code alone (no mod needed).

`cdal discover <exe>` lists:

1. The strings code uses, by encoding (ASCII, UTF-8, UTF-16LE, CP949), and how many are Korean.
2. Topics: the type and member names the game's messages mention (InventoryInfo, _maxSlot, LockOnPreset),
   each with the functions whose messages mention it and how many of those have a CDAL ID.
3. Named condition functions: the game's UTF-16 descriptions "[what it checks] Name(arguments)", each
   returned by a getter in a class's vtable, so a name, a class and the class's other slots come together.
4. Classes with RTTI and how many of their vtable slots hold a CDAL function ID.
5. Candidates: functions with no ID whose messages name a topic, best first (more Korean messages, more
   topics, a class), to research and request as IDs.

Nothing here is a value to ship. A candidate becomes an ID only after the steps in
docs/agents/ID_FINDING.md: read the code, name the contract, sign it on two builds, check it in game.
"""

from __future__ import annotations

import re
import struct
from collections import defaultdict
from dataclasses import dataclass, field

from . import gamestrings, pe

# `[what it checks] Name(arguments)` in the UTF-16 descriptions of the game's condition functions
_CONDITION = re.compile(r"\]\s*([A-Za-z_][A-Za-z0-9_]{2,})\s*\(([^)]*)\)")


@dataclass
class Topic:
    name: str
    functions: set[int] = field(default_factory=set)
    covered: set[int] = field(default_factory=set)
    korean: int = 0


@dataclass
class Condition:
    name: str
    arguments: str
    text: str
    getter: int | None
    classes: list[str]
    id: str | None
    evaluate: int | None = None      # the class's Evaluate (vtable slot 21, +0xA8)
    protected: bool = False          # Evaluate starts with a jump into the protector's code
    calls: list[int] = field(default_factory=list)   # direct calls only this condition (or one other) makes
    evaluate_candidate: int | None = None  # stripped RTTI: evidence from adjacent vtables only
    evaluate_id: str | None = None         # exact ID at Evaluate or its candidate, never the text user's ID


@dataclass
class Candidate:
    function: int
    topics: list[str]
    korean: int
    strings: list[str]
    classes: list[str]
    score: float


@dataclass
class Report:
    build: str | None
    counts: dict
    topics: list[Topic]
    conditions: list[Condition]
    classes: int
    classes_with_ids: int
    slots: int
    slots_with_ids: int
    candidates: list[Candidate]
    covered_functions: int


def covered_functions(owners: gamestrings.Owners, db) -> set[int]:
    """Functions with a CDAL function ID at their start, or a code ID inside, on this build."""
    out = set()
    if db is None or owners.build is None:
        return out
    build = next(b for b in db.builds if b.build == owners.build)
    kinds = {s.id: s.kind for s in db.symbols}
    for i, v in build.values.items():
        k = kinds.get(int(i))
        if v is None or k not in ("function", "code"):
            continue
        f, _ = owners.function(v.value)
        out.add(v.value if k == "function" else f)
    out.discard(None)
    return out


EVALUATE_SLOT = 21   # pa::ConditionData has 21 slots; a condition class adds Evaluate as slot 21 (+0xA8)


def _unique_data_slots(img: pe.Image, targets: set[int]) -> dict[int, int]:
    """Map each function to its sole aligned data pointer. Ambiguous pointers stay out."""
    import numpy as np
    from .pattern import header_base

    if not targets:
        return {}
    base = header_base(img)
    addresses = np.array([base + t for t in targets], dtype="<u8")
    slots = {}
    repeated = set()
    for lo, hi in img.data_ranges():
        lo = (lo + 7) & ~7
        if lo >= hi:
            continue
        data = np.frombuffer(img.data, dtype="<u8", offset=lo, count=(hi - lo) // 8)
        for i in np.flatnonzero(np.isin(data, addresses)).tolist():
            target = int(data[i]) - base
            if target in slots:
                repeated.add(target)
            slots[target] = lo + 8 * i
    return {f: slot for f, slot in slots.items() if f not in repeated}


def _evaluate_candidates(img: pe.Image, getters: set[int]) -> dict[int, int]:
    """Research leads for builds without RTTI. A description getter can also end a 21-slot table.
    Require a second table with the same inherited methods exactly 22 slots after the first.
    Otherwise the following pointer could be the next class's destructor (PF-129)."""
    from .pattern import header_base

    if not getters:
        return {}
    base = header_base(img)
    code = img.scan_ranges()
    ranges = img.data_ranges()
    candidates = {}
    # Slots 3..12 are shared by sibling conditions. Compare pointers within this image only.
    stride = EVALUATE_SLOT + 1
    window = struct.Struct(f"<{stride + 13}Q")
    for getter, slot in _unique_data_slots(img, getters).items():
        start = slot - 8 * (EVALUATE_SLOT - 1)
        if not any(lo <= start and start + window.size <= hi for lo, hi in ranges):
            continue
        table = window.unpack_from(img.data, start)
        if not all(any(lo <= ptr - base < hi for lo, hi in code) for ptr in table):
            continue
        family = table[3:13]
        if len(set(family)) < 2 or family != table[stride + 3:stride + 13]:
            continue
        candidates[getter] = table[EVALUATE_SLOT] - base
    unique = _unique_data_slots(img, set(candidates.values()))
    return {g: f for g, f in candidates.items() if f in unique}


def condition_evaluates(img: pe.Image, classes) -> dict[str, tuple[int, bool, list[int]]]:
    """{class name: (Evaluate, protected?, its direct calls)} for every pa::ConditionData_* class with an
    Evaluate slot. Evaluate(condition, context) reads the actor at context+0x828 and returns 0 when the
    condition holds, 1 when it doesn't and 2 when it can't tell (ID 1012's contract). The calls are where
    the game's own predicate is (ConditionData_CheckBattle calls the actor's in-battle test)."""
    try:
        import capstone
    except ImportError:
        return {}
    from .pattern import header_base

    md = capstone.Cs(capstone.CS_ARCH_X86, capstone.CS_MODE_64)
    base = header_base(img)
    out = {}
    for c in classes:
        if not c.name.startswith("pa::ConditionData_") or c.primary is None or c.primary.slots != EVALUATE_SLOT + 1:
            continue
        a = struct.unpack_from("<Q", img.data, c.primary.rva + 8 * EVALUATE_SLOT)[0] - base
        calls, prot = [], False
        for i, insn in enumerate(md.disasm(img.data[a:a + 0x600], a)):
            if i == 0 and insn.mnemonic == "jmp":
                prot = True
                break
            if insn.mnemonic == "int3" or i > 160:
                break
            if insn.mnemonic == "call" and insn.op_str.startswith("0x"):
                calls.append(int(insn.op_str, 16))
        out[c.name] = (a, prot, calls)
    return out


def run(img: pe.Image, db=None, top: int = 200) -> Report:
    strings = gamestrings.scan(img)
    owners = gamestrings.Owners(img, db)
    covered = covered_functions(owners, db)
    per_func = gamestrings.by_function(strings, owners)

    topics: dict[str, Topic] = {}
    for f, ss in per_func.items():
        names = set()
        k = 0
        for s in ss:
            names.update(gamestrings.topics(s.text))
            k += s.korean
        for n in names:
            t = topics.setdefault(n, Topic(n))
            t.functions.add(f)
            t.korean += k
            if f in covered:
                t.covered.add(f)

    conditions = []
    getters = set()
    for s in strings:
        if s.encoding != "utf-16-le":
            continue
        m = _CONDITION.search(s.text)
        if not m:
            continue
        getter = None
        classes: list[str] = []
        ident = None
        for a in s.refs[:1]:
            d = owners.describe(a)
            getter, classes, ident = d["function"], d["classes"], d["id"]
            # Only a leaf getter returning the referenced string itself (lea rax,[rip+disp32]; ret).
            if (not classes and getter == a and len(s.refs) == 1
                    and img.data[a:a+3] == b"\x48\x8d\x05" and img.data[a+7:a+8] == b"\xc3"):
                getters.add(a)
        conditions.append(Condition(m.group(1), m.group(2).strip(), s.text, getter, classes, ident))
    from . import rtti
    evals = condition_evaluates(img, rtti.dump(img))
    used = defaultdict(int)
    for _, _, calls in evals.values():
        for t in set(calls):
            used[t] += 1
    candidates = _evaluate_candidates(img, getters)
    for c in conditions:
        name = c.classes[0].rsplit(" slot ", 1)[0] if c.classes else ""
        if name in evals:
            a, prot, calls = evals[name]
            c.evaluate, c.protected = a, prot
            c.calls = list(dict.fromkeys(t for t in calls if used[t] <= 2))
        elif c.getter in candidates:
            c.evaluate_candidate = candidates[c.getter]
        entry = c.evaluate if c.evaluate is not None else c.evaluate_candidate
        if entry is not None:
            c.evaluate_id = owners.names.get(entry)

    n_classes = n_with = n_slots = n_slots_with = 0
    by_class: dict[str, list[int]] = defaultdict(list)
    for f, slots in owners.slots.items():
        for c, _ in slots:
            by_class[c].append(f)
    for c, fs in by_class.items():
        n_classes += 1
        n_slots += len(fs)
        hit = sum(1 for f in fs if f in covered)
        n_slots_with += hit
        n_with += hit > 0

    cands = []
    for f, ss in per_func.items():
        if f in covered:
            continue
        names = sorted({n for s in ss for n in gamestrings.topics(s.text)})
        if not names:
            continue
        k = sum(s.korean for s in ss)
        cls = [f"{c} slot {i}" for c, i in owners.slots.get(f, [])[:3]]
        score = 2.0 * min(k, 5) + min(len(names), 6) + (1.5 if cls else 0.0)
        cands.append(Candidate(f, names[:8], k, [s.text for s in ss[:3]], cls, score))
    cands.sort(key=lambda c: (-c.score, c.function))

    # Topics the Korean messages name come first: those are the game's own systems and tables (bone, Havok
    # and shader names only appear in ASCII).
    tlist = sorted((t for t in topics.values() if t.korean),
                   key=lambda t: (-(len(t.functions) - len(t.covered)), t.name))
    return Report(owners.build, gamestrings.counts(strings), tlist, conditions, n_classes, n_with, n_slots,
                  n_slots_with, cands[:top], len(covered))


def _cut(text: str, n: int = 110) -> str:
    text = text.replace("\n", " ").replace("|", "\\|").replace("`", "'")
    return text if len(text) <= n else text[:n] + "..."


def markdown(r: Report, topics: int = 60, conditions: int = 80) -> str:
    out = [f"# What the game has that CDAL has no ID for (build {r.build or 'not in the database'})", ""]
    out += ["Found from the game's code alone: strings the code uses, RTTI classes and their vtables. Nothing "
            "here is a value to ship; see docs/agents/ID_FINDING.md for how a candidate becomes an ID.", ""]
    out += ["## Strings the code uses", "", "| Encoding | Strings | Korean |", "|---|---:|---:|"]
    for e, c in r.counts.items():
        out.append(f"| {e} | {c['all']} | {c['korean']} |")
    out += ["", f"Functions with a CDAL function or code ID on this build: {r.covered_functions}.", ""]
    out += [f"## Classes", "", f"{r.classes} classes with RTTI have {r.slots} vtable slots. "
            f"{r.classes_with_ids} classes have at least one slot with a CDAL ID; {r.slots_with_ids} slots do.", ""]
    out += ["## Topics with the most functions and no ID", "",
            "A topic is a type or member name the game's Korean messages mention.", "",
            "| Topic | Functions | With an ID | Korean messages |", "|---|---:|---:|---:|"]
    for t in r.topics[:topics]:
        out.append(f"| `{t.name}` | {len(t.functions)} | {len(t.covered)} | {t.korean} |")
    named = [c for c in r.conditions]
    with_id = sum(1 for c in named if c.id)
    out += ["", "## Named condition functions", "",
            f"{len(named)} UTF-16 descriptions name a condition function. For {with_id} descriptions, the "
            "function using the text has a CDAL ID. "
            "Where present, Evaluate occupies vtable slot 21 (+0xA8). Evaluate(condition, context) reads the actor at "
            "context+0x828 and returns 0 when the condition holds, 1 when it doesn't, 2 when it can't tell. "
            "\"Own calls\" are the functions only this condition (or one other) calls: usually the game's own "
            "test (ConditionData_CheckBattle calls the actor's in-battle test). \"protected\" means Evaluate "
            "jumps into the protector's code, so read it in a dump.", ""]
    inferred = [c for c in named if c.evaluate_candidate is not None]
    if inferred:
        gaps = [c for c in inferred if not c.evaluate_id]
        out += [f"{len(inferred)} descriptions have a candidate from adjacent tables without RTTI. "
                f"An existing ID matches {len(inferred) - len(gaps)} entries. Check the function and its contract on both builds "
                "before proposing an ID.", ""]
        if gaps:
            out += ["| Description name | Evaluate candidate without an ID |", "|---|---|"]
            out += [f"| `{c.name}` | `0x{c.evaluate_candidate:X}` |" for c in gaps]
            out.append("")
    out += ["| Name | Arguments | Class | Evaluate | ID at entry | Own calls | What it checks |",
            "|---|---|---|---|---|---|---|"]
    for c in named[:conditions]:
        cls = c.classes[0].rsplit(" slot ", 1)[0] if c.classes else ""
        ev = "" if c.evaluate is None else f"0x{c.evaluate:X}" + (" protected" if c.protected else "")
        if c.evaluate_candidate is not None:
            ev = f"0x{c.evaluate_candidate:X} candidate"
        calls = ", ".join(f"0x{t:X}" for t in c.calls[:3])
        desc = c.text.split("]")[0].lstrip("[")
        out.append(f"| `{c.name}` | {_cut(c.arguments, 40)} | {_cut(cls, 60)} | {ev} | "
                   f"{_cut(c.evaluate_id or '')} | {calls} | {_cut(desc, 80)} |")
    if len(named) > conditions:
        out.append(f"\n... {len(named) - conditions} more in the JSON.")
    out += ["", "## Candidates", "", "Functions with no ID whose messages name a topic, best first.", "",
            "| Function | Topics | Korean | Class | A message |", "|---|---|---:|---|---|"]
    for c in r.candidates:
        out.append(f"| 0x{c.function:X} | {', '.join(f'`{t}`' for t in c.topics[:4])} | {c.korean} | "
                   f"{_cut(c.classes[0], 50) if c.classes else ''} | {_cut(c.strings[0])} |")
    return "\n".join(out) + "\n"


def to_json(r: Report) -> dict:
    return {
        "build": r.build,
        "strings": r.counts,
        "covered_functions": r.covered_functions,
        "classes": {"all": r.classes, "with_ids": r.classes_with_ids, "slots": r.slots,
                    "slots_with_ids": r.slots_with_ids},
        "topics": [{"name": t.name, "functions": len(t.functions), "with_id": len(t.covered),
                    "korean": t.korean, "uncovered": [f"0x{f:X}" for f in sorted(t.functions - t.covered)[:50]]}
                   for t in r.topics],
        "conditions": [{"name": c.name, "arguments": c.arguments, "text": c.text,
                        "text_user": None if c.getter is None else f"0x{c.getter:X}", "classes": c.classes, "id": c.id,
                        "evaluate": None if c.evaluate is None else f"0x{c.evaluate:X}", "protected": c.protected,
                        "evaluate_candidate": None if c.evaluate_candidate is None else f"0x{c.evaluate_candidate:X}",
                        "evaluate_id": c.evaluate_id,
                        "own_calls": [f"0x{t:X}" for t in c.calls]}
                       for c in r.conditions],
        "candidates": [{"function": f"0x{c.function:X}", "topics": c.topics, "korean": c.korean,
                        "strings": c.strings, "classes": c.classes, "score": c.score} for c in r.candidates],
    }
