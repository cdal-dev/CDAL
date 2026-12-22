"""Contract numbers: "is this still what I built my mod for?" (docs/reference/FORMAT.md, "Contract numbers").

A subject is a function ID ("131") or a structure layout ("layout:ItemInfo"). Its number goes up when the game changes
its shape or meaning, and only then. db/contracts.json has each subject's history; a build file's `contracts` says
which number the subject has on that build, and lists only subjects with evidence there. Everything else is unproven.

For a function the evidence is one of two things:
- `carry`: two checks agree that nothing moved since a build that has the number. The code of the function and of every
  function it calls directly is the same, addresses aside, and its argument list still fits its code and its callers.
- a review by two independent runs, recorded with `set_number`.
"""

from __future__ import annotations

import json
import re
from pathlib import Path

FILE = "contracts.json"
SUBJECT = re.compile(r"[1-9]\d*|layout:[A-Za-z_][\w:]*", re.ASCII)
MAX_SUBJECT = 95  # the runtime reads names of up to 95 bytes
AGREED_RUNS = 2
FIRST = "First recorded shape."


def _order(subject: str):
    return (0, int(subject), "") if subject.isdigit() else (1, 0, subject)


def load(root: str | Path) -> dict[str, list[dict]]:
    path = Path(root) / FILE
    return json.loads(path.read_text(encoding="utf-8"))["contracts"] if path.exists() else {}


def dump(history: dict[str, list[dict]]) -> str:
    """One line for each number, so that a diff shows what moved."""
    rows = []
    for subject in sorted(history, key=_order):
        entries = ",\n".join("      " + json.dumps(e, ensure_ascii=False) for e in history[subject])
        rows.append(f"    {json.dumps(subject)}: [\n{entries}\n    ]")
    return '{\n  "contracts": {\n' + ",\n".join(rows) + "\n  }\n}\n"


def on(build) -> dict[str, int]:
    """Subject -> number on this build."""
    return build.meta.get("contracts") or {}


def known(db, subject: str) -> list[tuple[str, int]]:
    """(build, number) for each build that has one, oldest first."""
    return [(b.build, on(b)[subject]) for b in sorted(db.builds, key=lambda b: b.pe_timestamp) if subject in on(b)]


# --- evidence -----------------------------------------------------------------------------------------------------


def code(reader, start: int) -> tuple | None:
    """What has to stay the same: the masked code of the function and of each function it calls or jumps to directly,
    in order. None when part of it can't be read."""
    parts = reader.parts(start)
    if not parts:
        return None
    callees = []
    for begin, end in parts:
        for insn in reader.md.disasm(reader.img.data[begin:end], begin):
            if insn.mnemonic not in ("call", "jmp") or not insn.op_str.startswith("0x"):
                continue
            to = int(insn.op_str, 16)
            if not any(a <= to < b for a, b in parts) and to not in callees:
                callees.append(to)
    out = [reader.body(start)]
    for to in callees:
        to = reader.entry(to)
        if not reader.parts(to):
            return None
        out.append(reader.body(to))
    return tuple(out)


def _functions(db, build):
    """The function IDs that can have a number on `build`: a value there and an argument list that is proven there."""
    from . import arguments

    return [s for s in db.symbols if s.kind == "function" and not s.retired and s.id in build.values
            and arguments.proven_on(s, build)]


def carry(db, build, reader, others) -> tuple[dict[str, int], list]:
    """Numbers `build` can take over from `others` ([(Build, Reader)]), and the function IDs that have a number
    elsewhere but whose code isn't the same. Numbers `build` already has are left alone."""
    out, left = {}, []
    near = sorted(others, key=lambda x: abs(x[0].pe_timestamp - build.pe_timestamp))
    fits = {s.id for s in _functions(db, build)}
    for s in sorted(db.symbols, key=lambda s: s.id):
        key = str(s.id)
        if s.kind != "function" or s.retired or s.id not in build.values or key in on(build):
            continue
        have = [(b, r) for b, r in near if key in on(b) and s.id in b.values]
        if not have:
            continue
        mine = code(reader, reader.entry(build.values[s.id].value)) if s.id in fits else None
        same = next((b for b, r in have if mine is not None and code(r, r.entry(b.values[s.id].value)) == mine), None)
        if same is None:
            left.append(s)
        else:
            out[key] = on(same)[key]
    return out, left


def start(db, build) -> list[str]:
    """The function IDs to give their first number on `build`."""
    history = load(db.root)
    return [str(s.id) for s in sorted(_functions(db, build), key=lambda s: s.id) if str(s.id) not in history]


# --- writing ------------------------------------------------------------------------------------------------------


def write_build(root: str | Path, build, numbers: dict[str, int]) -> None:
    """Adds `numbers` to the build file's `contracts`."""
    path = Path(root) / "builds" / build.file
    doc = json.loads(path.read_text(encoding="utf-8"))
    rows = {**doc.pop("contracts", {}), **numbers}
    doc["contracts"] = {k: rows[k] for k in sorted(rows, key=_order)}
    path.write_text(json.dumps(doc, indent=2) + "\n", encoding="utf-8", newline="\n")
    build.meta["contracts"] = doc["contracts"]


def update_since(db, history: dict[str, list[dict]]) -> None:
    """`since` is the oldest build that has the number."""
    for subject, entries in history.items():
        seen = known(db, subject)
        for e in entries:
            first = next((b for b, n in seen if n == e["number"]), None)
            if first is not None:
                e["since"] = first


def save(db, history: dict[str, list[dict]]) -> None:
    update_since(db, history)
    (Path(db.root) / FILE).write_text(dump(history), encoding="utf-8", newline="\n")
    db._contracts = history


def forget(db, build_name: str, kept: dict[str, int]) -> None:
    """The build has only the numbers in `kept` now: the history no longer calls it their oldest or a reviewed build."""
    build = next(b for b in db.builds if b.build == build_name)
    gone = set(on(build)) - set(kept)
    build.meta["contracts"] = kept
    history = load(db.root)
    for subject in gone & set(history):
        for e in history[subject]:
            if e.get("reviewed", {}).pop(build_name, None) is not None and not e["reviewed"]:
                del e["reviewed"]
    save(db, history)


def set_number(db, build_name: str, subject: str, number: int, what: str = "", agreed_runs: int = 0) -> None:
    """Records that `subject` has `number` on a build, after a review. The next number needs `what` changed and at least
    two agreeing runs, and so does an existing number on a build where the tool could not carry it. Used for layouts
    too: db/builds gets the number and db/contracts.json its history. Raises ValueError when the record would be wrong."""
    build = next((b for b in db.builds if b.build == build_name), None)
    if build is None:
        raise ValueError(f"unknown build {build_name}")
    if not SUBJECT.fullmatch(subject):
        raise ValueError(f"{subject!r} is not an ID number or layout:<Name>")
    history = load(db.root)
    entries = history.setdefault(subject, [])
    last = entries[-1]["number"] if entries else 0
    if number > last + 1 or number < 1:
        raise ValueError(f"{subject}: the next number is {last + 1}")
    if entries and agreed_runs < AGREED_RUNS:
        raise ValueError(f"{subject}: a reviewed number needs {AGREED_RUNS} independent runs that agree")
    if number == last + 1:
        if entries and not what.strip():
            raise ValueError(f"{subject}: say what changed")
        entries.append({"number": number, "since": build_name, "what": what.strip() or FIRST})
    if agreed_runs:
        entry = next(e for e in entries if e["number"] == number)
        entry.setdefault("reviewed", {})[build_name] = agreed_runs
    old = on(build).get(subject)
    if old is not None and old != number and agreed_runs < AGREED_RUNS:
        raise ValueError(f"{subject}: {build_name} already has number {old}")
    write_build(db.root, build, {subject: number})
    save(db, history)


# --- reading ------------------------------------------------------------------------------------------------------


def text(db, subject: str) -> str:
    """One line for the catalogs, or ""."""
    entries = load_cached(db).get(subject)
    if not entries:
        return ""
    now, seen = entries[-1], [b for b, n in known(db, subject) if n == entries[-1]["number"]]
    out = f"Contract {now['number']}, proven on {', '.join(seen)}." if seen else f"Contract {now['number']}, not proven on any build."
    return out + (f" Since {now['since']}: {now['what']}" if now["number"] > 1 else "")


def to_json(db, subject: str) -> dict | None:
    entries = load_cached(db).get(subject)
    if not entries:
        return None
    return {"number": entries[-1]["number"], "builds": dict(known(db, subject)),
            **({"history": entries} if len(entries) > 1 else {})}


def load_cached(db) -> dict[str, list[dict]]:
    if getattr(db, "_contracts", None) is None:
        db._contracts = load(db.root)
    return db._contracts


def summary(numbers: dict[str, int], left: list) -> str:
    return (f"{len(numbers)} contract numbers carried over in unchanged code, {len(left)} not proven because the code or "
            "the argument list changed")


def markdown(numbers: dict[str, int], left: list) -> list[str]:
    out = ["### Contract numbers", "", summary(numbers, left) + ".", ""]
    if left:
        out += ["Unproven until two independent runs have compared them: " + ", ".join(f"`{s.name}` ({s.id})" for s in left)
                + ".", ""]
    return out


def validate(db) -> list[str]:
    """What is wrong with db/contracts.json and the build files' `contracts`."""
    try:
        history = load(db.root)
    except (ValueError, KeyError, TypeError) as e:
        return [f"{FILE}: {type(e).__name__}: {e}"]
    if not isinstance(history, dict):
        return [f"{FILE}: contracts must be an object of subject -> list of numbers"]
    errors, by_id, names = [], db.by_id(), {b.build for b in db.builds}
    if list(history) != sorted(history, key=_order):
        errors.append(f"{FILE}: subjects must be in order: ID numbers, then layouts by name")
    for subject, entries in history.items():
        where = f"{FILE}: {subject}"
        if not SUBJECT.fullmatch(subject) or len(subject) > MAX_SUBJECT:
            errors.append(f"{where}: a subject is an ID number or layout:<Name>, up to {MAX_SUBJECT} characters")
            continue
        if subject.isdigit() and (int(subject) not in by_id or by_id[int(subject)].kind != "function"):
            errors.append(f"{where}: must be a function ID")
        if not isinstance(entries, list) or not entries:
            errors.append(f"{where}: needs at least one number")
            continue
        for i, e in enumerate(entries, 1):
            if not isinstance(e, dict) or set(e) - {"reviewed"} != {"number", "since", "what"} or not str(e["what"]).strip():
                errors.append(f"{where}: each number has number, since and what, and may have reviewed")
                break
            if e["number"] != i:
                errors.append(f"{where}: numbers count up from 1 without a gap")
                break
            seen = e.get("reviewed", {})
            if not isinstance(seen, dict) or any(b not in names or type(n) is not int or n < AGREED_RUNS for b, n in seen.items()):
                errors.append(f"{where}: reviewed must be build -> agreeing runs, at least {AGREED_RUNS}")
            elif i > 1 and not seen:
                errors.append(f"{where}: number {i} needs a build in reviewed, with at least {AGREED_RUNS} agreeing runs")
    if errors:
        return errors
    last: dict[str, int] = {}
    for b in sorted(db.builds, key=lambda b: b.pe_timestamp):
        rows = b.meta.get("contracts")
        if rows is None:
            continue
        if not isinstance(rows, dict) or list(rows) != sorted(rows, key=_order):
            errors.append(f"{b.file}: contracts must be an object of subject -> number, in order")
            continue
        for subject, n in rows.items():
            where = f"{b.file}: contracts {subject}"
            if subject not in history or type(n) is not int or not 1 <= n <= len(history[subject]):
                errors.append(f"{where}: {n} is not in {FILE}")
                continue
            if n < last.get(subject, 0):
                errors.append(f"{where}: an older build already has number {last[subject]}")
            entry = history[subject][n - 1]
            if last.get(subject) != n and entry["since"] != b.build:
                errors.append(f"{where}: this is the oldest build with number {n}, but {FILE} says since {entry['since']}")
            last[subject] = n
            if subject.isdigit() and int(subject) not in b.values:
                errors.append(f"{where}: the ID has no value on this build")
            elif subject.isdigit() and b.build not in entry.get("reviewed", {}):
                from .arguments import proven_on

                if not proven_on(by_id[int(subject)], b):
                    errors.append(f"{where}: the ID's argument list isn't proven on this build, so nothing proves the number")
    for subject, entries in history.items():
        for e in entries:
            for build in e.get("reviewed", {}):
                b = next(b for b in db.builds if b.build == build)
                if on(b).get(subject) != e["number"]:
                    errors.append(f"{FILE}: {subject}: reviewed on {build} as number {e['number']}, but that build file doesn't say so")
    return errors
