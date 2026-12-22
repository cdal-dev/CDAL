"""Pitfalls register parser and enrolled-mod matcher (`docs/pitfalls/README.md` and `docs/pitfalls/entries/`).

Used by `cdal patch-day` (`patch_day.py`) and `cdal enrolled-pitfalls` (`cli.py`) so open, investigating,
workaround, and not-fixable-yet pitfalls affecting enrolled mods are surfaced automatically on every game patch
instead of hiding behind a passing CDAL ID check.

`known_problems` also turns the entries that carry a crash signature into `docs/reference/known-problems.txt`, which
players get as `CDAL\\known-problems.txt` and the report tool compares with a crash note's `Signature:` line.
"""

from __future__ import annotations

import re
from dataclasses import dataclass
from pathlib import Path

from . import mods, sourcedb

HEADING_RE = re.compile(r"^### (PF-(\d{3})): (.+)$", re.MULTILINE)
# Entries after PF-238 have a file each, numbered after the pull request that adds them (a letter tells two of one
# pull request apart), so two pull requests never take the same number or edit the same lines.
LAST_IN_REGISTER = 238
ENTRIES_DIR = "entries"
ENTRY_FILE_RE = re.compile(r"(PF-(\d{3,})[a-z]?)-[a-z0-9]+(?:-[a-z0-9]+)*\.md")
ENTRY_HEADING_RE = re.compile(r"# (PF-(\d{3,})[a-z]?): (.+)")
# The register's section about those files. known-problems.txt links to it, because the report tools players already
# have only open headings of the register's page.
ENTRIES_ANCHOR = "entries-in-their-own-files"
FIELD_RE = re.compile(r"^- \*\*([^*]+):\*\* (.+)$", re.MULTILINE)
ACTIVE_STATUSES = frozenset({"open", "investigating", "workaround", "not fixable yet"})

# The optional fields of an entry a crash note can be matched with, always all three.
CRASH_FIELDS = ("Crash signatures", "Fixed in", "For players")
KNOWN_PROBLEMS_FILE = "known-problems.txt"
KNOWN_PROBLEMS_HEADER = "# CDAL known problems, format 1"
# A note's Signature line without cdal= and bsx=, spelled as write_note() in src/cdal_hooks.cpp writes it.
CRASH_SIGNATURE_RE = re.compile(r"(?:build=(?P<build>\d+(?:\.\d+){3}) )?exc=0x[0-9A-F]{8} "
                                r"at=(?P<module>[^+=`\t]+)\+0x(?:0|[1-9A-F][0-9A-F]*)"
                                r"(?: pe=(?P<pe>[0-9A-F]{8}:[0-9A-F]{8}))?")
FIXED_IN_RE = re.compile(r"(CDAL|BSX) (\d+\.\d+\.\d+)")
MAX_PLAYER_TEXT = 200


@dataclass(frozen=True)
class Entry:
    code: str
    number: int
    title: str
    status: str
    kind: str
    reported: str
    builds: str
    ids: tuple[int, ...]
    what_broke: str
    root_cause: str
    fix: str
    check: str
    lessons: str
    crash_signatures: str = ""
    fixed_in: str = ""
    for_players: str = ""
    file: str = ""      # the entry's own file name in entries/, empty for one in the register's page

    @property
    def searchable_text(self) -> str:
        return "\n".join((self.title, self.what_broke, self.root_cause, self.fix, self.check, self.lessons))


@dataclass(frozen=True)
class EnrolledPitfall:
    entry: Entry
    mods: tuple[str, ...]
    named_mods: tuple[str, ...]
    shared_ids: dict[str, tuple[int, ...]]


def default_register(repo_root: Path | None = None) -> Path:
    root = repo_root if repo_root is not None else Path(__file__).resolve().parents[2]
    return root / "docs" / "pitfalls" / "README.md"


def _parse_ids(raw: str) -> tuple[int, ...]:
    text = raw.strip()
    if not text or text.lower() == "none":
        return ()
    out: list[int] = []
    for part in text.split(","):
        token = part.strip()
        if token.isdigit():
            out.append(int(token))
    return tuple(out)


def sections(path: Path | None = None) -> list[tuple[str, int, str, str, str]]:
    """(code, number, title, body, own file name or "") of every entry: the register's page, then the entry files by
    number. ValueError for an entry file whose name or first line has the wrong shape."""
    reg = path if path is not None else default_register()
    if not reg.is_file():
        return []
    text = reg.read_text(encoding="utf-8")
    heads = list(HEADING_RE.finditer(text))
    out = [(m[1], int(m[2]), m[3].strip(), text[m.end():end], "")
           for m, end in zip(heads, [h.start() for h in heads[1:]] + [len(text)])]
    own = []
    for p in sorted((reg.parent / ENTRIES_DIR).glob("*.md")):
        name = ENTRY_FILE_RE.fullmatch(p.name)
        if not name:
            raise ValueError(f"{ENTRIES_DIR}/{p.name}: name the file PF-<pull request number>-<short-title>.md")
        first, _, body = p.read_text(encoding="utf-8").partition("\n")
        head = ENTRY_HEADING_RE.fullmatch(first.rstrip())
        if not head or head[1] != name[1]:
            raise ValueError(f"{ENTRIES_DIR}/{p.name}: the first line must be `# {name[1]}: <title>`")
        own.append((head[1], int(head[2]), head[3].strip(), body, p.name))
    return out + sorted(own, key=lambda e: (e[1], e[0]))


def load(path: Path | None = None) -> list[Entry]:
    """Parse every `PF-` entry of the pitfalls register, its page and its entry files."""
    entries: list[Entry] = []
    for code, number, title, body, file in sections(path):
        fields = dict(FIELD_RE.findall(body))
        entries.append(Entry(
            code=code,
            number=number,
            title=title,
            status=fields.get("Status", "").strip(),
            kind=fields.get("Kind", "").strip(),
            reported=fields.get("Reported", "").strip(),
            builds=fields.get("Builds", "").strip(),
            ids=_parse_ids(fields.get("IDs", "")),
            what_broke=fields.get("What broke", "").strip(),
            root_cause=fields.get("Root cause", "").strip(),
            fix=fields.get("Fix or workaround", "").strip(),
            check=fields.get("Check that catches it now", "").strip(),
            lessons=fields.get("Lessons", "").strip(),
            crash_signatures=fields.get("Crash signatures", "").strip(),
            fixed_in=fields.get("Fixed in", "").strip(),
            for_players=fields.get("For players", "").strip(),
            file=file,
        ))
    return entries


def anchor(entry: Entry) -> str:
    """The heading in the register's page that leads to the entry: its own, or the one about entry files."""
    if entry.file:
        return ENTRIES_ANCHOR
    return re.sub(r"[^a-z0-9 _-]", "", f"{entry.code}: {entry.title}".lower()).replace(" ", "-")


def _crash_signatures(entry: Entry) -> list[str]:
    """The entry's crash signatures; ValueError when one is too loose to tell one crash from another."""
    found = re.findall(r"`([^`]+)`", entry.crash_signatures)
    if not found or ", ".join(f"`{s}`" for s in found) != entry.crash_signatures:
        raise ValueError(f"{entry.code}: write Crash signatures as `...`, `...`")
    for sig in found:
        m = CRASH_SIGNATURE_RE.fullmatch(sig)
        if not m:
            raise ValueError(f"{entry.code}: copy the crash signature from the note's Signature line and leave out "
                             f"only cdal= and bsx=; an address outside every module can't be matched ({sig!r})")
        if m["module"] == "exe" and (not m["build"] or m["pe"]):
            raise ValueError(f"{entry.code}: a game address needs build= and no pe= ({sig!r})")
        if m["module"] != "exe" and not m["pe"]:
            raise ValueError(f"{entry.code}: an address in a mod or DLL needs pe=, which names the exact file ({sig!r})")
    return found


def known_problems(entries: list[Entry]) -> str:
    """`docs/reference/known-problems.txt`: one tab-separated line per crash signature in the register.

    Raises ValueError for an entry whose crash fields can't be used."""
    lines = [
        KNOWN_PROBLEMS_HEADER,
        "# The CDAL report tool compares a crash note's Signature line with this list.",
        "# Generated by `cdal gen` from docs/pitfalls/. Do not edit it.",
        "# entry, crash signature, fixed in, link, what happens (separated by tabs)",
    ]
    owner: dict[str, str] = {}
    for e in entries:
        values = (e.crash_signatures, e.fixed_in, e.for_players)
        if not any(values):
            continue
        if not all(values):
            raise ValueError(f"{e.code}: give all of {', '.join(CRASH_FIELDS)}, or none of them")
        if e.fixed_in != "not fixed" and not FIXED_IN_RE.fullmatch(e.fixed_in):
            raise ValueError(f"{e.code}: Fixed in must be `CDAL X.Y.Z`, `BSX X.Y.Z` or `not fixed` ({e.fixed_in!r})")
        if len(e.for_players) > MAX_PLAYER_TEXT or re.search(r"[`*\t\[\]]", e.for_players):
            raise ValueError(f"{e.code}: For players is plain text without Markdown, at most {MAX_PLAYER_TEXT} characters")
        for sig in _crash_signatures(e):
            if sig in owner:
                raise ValueError(f"{e.code}: {owner[sig]} already has the crash signature {sig!r}")
            owner[sig] = e.code
            lines.append("\t".join((e.code, sig, e.fixed_in, anchor(e), e.for_players)))
    return "\n".join(lines) + "\n"


def search(entries: list[Entry], words: list[str] = (), *, active: bool = False) -> list[Entry]:
    """The entries that hold every word (a number is looked for among the IDs too), newest first."""
    out = []
    for e in entries:
        text = "\n".join((e.code, e.status, e.kind, e.builds, e.searchable_text)).casefold()
        if active and e.status not in ACTIVE_STATUSES:
            continue
        if all(w.casefold() in text or (w.isdigit() and int(w) in e.ids) for w in words):
            out.append(e)
    return out[::-1]


def _mod_aliases(m: mods.Mod) -> list[str]:
    """Distinct names by which a pitfall entry may refer to enrolled mod `m`."""
    raw: list[str] = [m.name, m.key]
    no_parens = re.sub(r"\s*\([^)]*\)\s*", " ", m.name).strip()
    if len(no_parens) >= 6:
        raw.append(no_parens)
    if " - " in m.name:
        lead = m.name.split(" - ", 1)[0].strip()
        if len(lead) >= 6:
            raw.append(lead)
    seen: set[str] = set()
    out: list[str] = []
    for item in raw:
        key = item.casefold()
        if item and key not in seen:
            seen.add(key)
            out.append(item)
    return out


def _mentions_mod(text: str, aliases: list[str]) -> bool:
    for alias in aliases:
        if re.search(rf"(?<![A-Za-z0-9]){re.escape(alias)}(?![A-Za-z0-9])", text, re.IGNORECASE):
            return True
    return False


def enrolled_pitfalls(
    db_root: Path,
    register_path: Path | None = None,
    *,
    include_fixed: bool = False,
) -> list[EnrolledPitfall]:
    """Pitfall entries matching any enrolled mod by name/key or overlapping CDAL IDs.

    By default returns active entries (`open`, `investigating`, `workaround`, `not fixable yet`), newest first
    for patch-day visibility.
    """
    reg = register_path if register_path is not None else default_register(Path(db_root).resolve().parent)
    entries = load(reg)
    if not entries:
        return []
    db = sourcedb.load(db_root)
    if not mods.mods_dir(db).is_dir():
        return []
    enrolled = mods.load(db)
    if not enrolled:
        return []
    by_name = db.by_name()
    mod_meta = [
        (m, _mod_aliases(m), {by_name[n].id for n in m.ids() if n in by_name})
        for m in enrolled
    ]
    out: list[EnrolledPitfall] = []
    for entry in entries:
        if not include_fixed and entry.status not in ACTIVE_STATUSES:
            continue
        blob = entry.searchable_text
        entry_id_set = set(entry.ids)
        named: list[str] = []
        shared: dict[str, tuple[int, ...]] = {}
        matched: set[str] = set()
        for m, aliases, mod_ids in mod_meta:
            hit_name = _mentions_mod(blob, aliases)
            overlap = sorted(entry_id_set & mod_ids)
            if hit_name:
                named.append(m.name)
                matched.add(m.name)
            if overlap:
                shared[m.name] = tuple(overlap)
                matched.add(m.name)
        if matched:
            out.append(EnrolledPitfall(
                entry=entry,
                mods=tuple(sorted(matched, key=str.casefold)),
                named_mods=tuple(sorted(named, key=str.casefold)),
                shared_ids=shared,
            ))
    return sorted(out, key=lambda item: -item.entry.number)


def summary_lines(items: list[EnrolledPitfall], *, limit: int = 25) -> list[str]:
    """Markdown section for patch-day reports and pull request descriptions."""
    if not items:
        return []
    out = [
        "### Enrolled-mod pitfalls to review",
        "",
        "Active entries in `docs/pitfalls/` tied to enrolled mods (verify each on this build before "
        "treating passing CDAL IDs as proof the mod works):",
        "",
    ]
    for item in items[:limit]:
        e = item.entry
        reasons: list[str] = []
        if item.named_mods:
            reasons.append("named: " + ", ".join(item.named_mods))
        id_only = [m for m in item.mods if m not in item.named_mods]
        if id_only:
            reasons.append("shared IDs: " + ", ".join(id_only))
        elif item.shared_ids and not item.named_mods:
            reasons.append("shared IDs: " + ", ".join(sorted(item.shared_ids)))
        note = e.fix or e.what_broke
        if len(note) > 220:
            note = note[:217].rstrip() + "..."
        out.append(f"- **{e.code}** (`{e.status}`, `{e.kind}`): {e.title}")
        if reasons:
            out.append(f"  - Enrolled mods: {'; '.join(reasons)}")
        if note:
            out.append(f"  - Review: {note}")
    if len(items) > limit:
        out.append(f"- ...and {len(items) - limit} more active enrolled-mod pitfall(s) (`cdal enrolled-pitfalls`).")
    out.append("")
    return out


def to_json_list(items: list[EnrolledPitfall]) -> list[dict]:
    return [
        {
            "code": item.entry.code,
            "title": item.entry.title,
            "status": item.entry.status,
            "kind": item.entry.kind,
            "builds": item.entry.builds,
            "ids": list(item.entry.ids),
            "mods": list(item.mods),
            "named_mods": list(item.named_mods),
            "shared_ids": {k: list(v) for k, v in item.shared_ids.items()},
            "fix": item.entry.fix,
        }
        for item in items
    ]
