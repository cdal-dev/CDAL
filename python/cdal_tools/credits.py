"""Who found each ID, and which other mods it was checked against. Generates docs/reference/credits.md and the
per-ID lines that docs/reference/ids.md and ids.json show.

All read from db/ (sourcedb.helped_by):
- Found by CDAL: `"found_by": "cdal"` on the symbol, set by hand only when the game's own code alone gave it.
- Checked against a mod's pattern: the mod's published byte pattern, source or notes find the same address (the
  signature sources, `Used by <mod> (byte pattern ...)` in a description, or a source note naming the mod).
- Checked against a mod's hook location: CDAL saw the mod hook there in game.
- Mod scan: CDAL found the address while scanning which addresses Nexus mods use. No mod is named: which mod uses
  which address is scan data, and stays in the work repository.
Everything else is "unlisted": successors of earlier IDs, or records that don't name a source.
Authors and links come from db/credits.json, never from db/compat, so the public repository, which has no db/compat,
generates the same files. `missing_authors` says which entry to add there.
The wording stays plain: a credit says the address was checked against a mod's work, nothing more.
"""

from __future__ import annotations

import json
import re
from dataclasses import dataclass, field
from pathlib import Path

from . import mdsafe
from .sourcedb import SourceDB, Symbol, credited_mods, found_by, helped_by, proven_by_game_code


@dataclass
class Who:
    name: str
    author: str = ""
    link: str = ""
    research: list[int] = field(default_factory=list)
    hooks: list[int] = field(default_factory=list)


def missing_authors(db: SourceDB) -> list[str]:
    """Credited mods whose author and page the scan records know but db/credits.json doesn't. Always empty in the
    public repository, which has no scan records."""
    from . import compat

    out = compat.opt_outs(db)
    scanned = {m["name"].strip().lower(): m for m in compat.load(db) if not compat.opted_out(m, out)}
    errors = []
    for w in Credits(db).who.values():
        m = scanned.get(w.name.lower())
        if m and not w.link:
            line = json.dumps({"name": w.name, "author": m.get("author") or "", "link": m.get("nexus") or ""},
                              ensure_ascii=False)
            errors.append(f"db/credits.json: {w.name} is credited in db/symbols without its author; add {line}")
    return errors


def _references() -> dict[str, tuple[str, str]]:
    from .site_references import REFERENCES

    return {title.strip().lower(): (author, link) for author, title, link, _ in REFERENCES}


class Credits:
    def __init__(self, db: SourceDB):
        self.db = db
        self.mods = {m["name"].strip().lower(): m for m in credited_mods(db)}
        self.refs = _references()
        self.who: dict[str, Who] = {}
        self.per_id: dict[int, dict] = {}
        for s in db.symbols:
            if not s.retired:
                self.per_id[s.id] = self._one(s)

    def _find(self, key: str) -> tuple[str, str] | None:
        if m := self.mods.get(key):
            return m.get("author", ""), m.get("link", "")
        return self.refs.get(key)

    def _person(self, name: str) -> Who:
        name = name.strip()
        author = ""
        if "/" in name and " " not in name:  # a GitHub owner/repo
            found = (name.split("/")[0], f"https://github.com/{name}")
        else:
            found = self._find(name.lower())
            # "Quick Save and Reload (Nostyx)", "Khione95's Character Creator", "tkhquang", "Trinity mods"
            if found is None and (m := re.fullmatch(r"(.+) \(([\w-]+)\)", name)):
                name, author = m.group(1), m.group(2)
            elif found is None and (m := re.fullmatch(r"([\w-]+)'s (.+)", name)):
                author, name = m.group(1), m.group(2)
            elif found is None and (m := re.fullmatch(r"([\w-]+)(?: mods)?", name)):
                author = m.group(1)
            if found is None and author:
                found = self._find(name.lower())
                if found and found[0] and found[0].lower() != author.lower():
                    found = None
        key = name.lower()
        if key not in self.who:
            w = Who(name)
            w.author, w.link = found if found else (author, "")
            self.who[key] = w
        return self.who[key]

    def _one(self, s: Symbol) -> dict:
        fb = found_by(s)
        if fb == "cdal":
            return {"found_by": "cdal"}
        h = helped_by(s)
        for n in h.research:
            self._person(n).research.append(s.id)
        for n in h.hooks:
            self._person(n).hooks.append(s.id)
        out: dict = {"found_by": fb} if fb else {}
        if h.research:
            out["patterns"] = h.research
        if h.hooks:
            out["hooks"] = h.hooks
        if h.review:
            out["mod_scan"] = True
        if h.unnamed and not (h.research or h.hooks or h.review):
            out["unnamed"] = True
        return out

    def line(self, i: int) -> str:
        """The credit line for one ID in ids.md."""
        c = self.per_id.get(i, {})
        if c.get("found_by") == "cdal":
            return "**Found by:** CDAL, from the game's own code"
        if not c.get("found_by"):
            return "**Found by:** unlisted (see credits.md)"
        names = lambda k: ", ".join(mdsafe.text(n) for n in c[k])  # noqa: E731
        parts = []
        if c.get("patterns"):
            parts.append(f"{names('patterns')} (pattern)")
        if c.get("hooks"):
            parts.append(f"{names('hooks')} (hook location)")
        if c.get("mod_scan"):
            parts.append("the mod scan")
        if c.get("unnamed"):
            parts.append("a mod named in the description")
        return "**Checked with:** " + "; ".join(parts)

    def counts(self) -> dict[str, int]:
        c = {"cdal": 0, "patterns": 0, "hooks": 0, "mod_scan": 0, "unnamed": 0, "mod": 0, "": 0}
        for v in self.per_id.values():
            c[v.get("found_by", "")] += 1
            for k in ("patterns", "hooks", "mod_scan", "unnamed"):
                c[k] += k in v
        return c


def _ranges(ids: list[int]) -> str:
    ids = sorted(set(ids))
    out, i = [], 0
    while i < len(ids):
        j = i
        while j + 1 < len(ids) and ids[j + 1] == ids[j] + 1:
            j += 1
        out.append(str(ids[i]) if i == j else f"{ids[i]}-{ids[j]}")
        i = j + 1
    return ", ".join(out)


def credits_md(db: SourceDB, cr: Credits | None = None) -> str:
    cr = cr or Credits(db)
    c = cr.counts()
    total = len(cr.per_id)
    active_syms = [s for s in db.symbols if not s.retired]
    proven = sum(proven_by_game_code(s) for s in active_syms)
    top_build = max(
        db.builds,
        key=lambda b: tuple(int(p) if p.isdigit() else 0 for p in b.build.split(".")),
    ) if db.builds else None
    here = sum(s.id in top_build.values for s in active_syms) if top_build else 0
    proven_here = sum(proven_by_game_code(s) and s.id in top_build.values for s in active_syms) if top_build else 0
    gc_detail = (
        f"{proven} of {total} ({proven_here} of {here} with an address on {top_build.build})"
        if top_build and here
        else f"{proven} of {total}"
    )
    ours = sorted(i for i, v in cr.per_id.items() if v.get("found_by") == "cdal")
    unrecorded = sorted(i for i, v in cr.per_id.items() if not v.get("found_by"))
    unnamed = sorted(i for i, v in cr.per_id.items() if v.get("unnamed"))
    scanned = sorted(i for i, v in cr.per_id.items() if v.get("mod_scan"))
    out = [
        "# Who found each ID",
        "",
        "Generated by `cdal gen` from `db/`; do not edit. CDAL does not use or include any code from other mods. For "
        "a mod, CDAL only checks whether it hooks a place in the game, or whether its published pattern points at "
        "an address, yes or no. It does this so mods keep working together and after game updates: the shared hook "
        "manager lets several mods hook the same function without overwriting each other, and after a patch CDAL "
        "can tell which mods are affected. This page names the mods each address was checked with, so their "
        "authors are credited. A credit doesn't mean the author worked with CDAL or endorses it. [ids.md](ids.md) "
        "shows the same on each row, and [ids.json](ids.json) has it as `credit` (historical origin) and `game_code` "
        "(independent game-code proof).",
        "",
        "| Where an ID came from | Active IDs |",
        "|---|---|",
        f"| **Found by CDAL**: originally discovered from the game's own code alone (strings in Korean and English, "
        f"RTTI, vtables, the call graph, disassembly) | {c['cdal']} |",
        f"| **Checked with other mods**: historical credit when first added (pattern or hook location); stays even "
        f"after CDAL proves the ID from game code | {c['mod']} |",
        f"| &nbsp;&nbsp;with a mod's pattern | {c['patterns']} |",
        f"| &nbsp;&nbsp;with a mod's hook location | {c['hooks']} |",
        f"| &nbsp;&nbsp;from CDAL's scan of the addresses Nexus mods use | {c['mod_scan']} |",
        f"| **Unlisted**: successors of earlier IDs, or records that don't name a source | {c['']} |",
        f"| All active IDs | {total} |",
        f"| **Independently proven from the game's own code (`game_code`)** | {gc_detail} |",
        "",
        "An ID can be checked with more than one mod. Proving an ID from the game's own code (`game_code`) or "
        "repairing it after a game patch keeps its original historical credit. "
        "[Recording who found an ID](../agents/ID_FINDING.md#recording-who-found-an-id) has the rules.",
        "",
        "## Found by CDAL",
        "",
        f"{len(ours)} IDs: {_ranges(ours) or 'none yet'}.",
        "",
        "## Checked with other mods",
        "",
        "Each mod or project, its author where CDAL's records have one, and the IDs checked with it. **Pattern**: its "
        "published byte pattern or source finds the same address. **Hook location**: CDAL saw it hook there in "
        "game.",
        "",
        "| Mod or project | Author | Pattern | Hook location |",
        "|---|---|---|---|",
    ]
    for w in sorted(cr.who.values(), key=lambda w: (-len(set(w.research + w.hooks)), w.name.lower())):
        name = mdsafe.text(w.name)
        if w.link.startswith(("https://www.nexusmods.com/", "https://github.com/")):
            name = f"[{name}]({w.link})"
        cells = [f"{len(set(x))}: {_ranges(x)}" if x else "" for x in (w.research, w.hooks)]
        out.append(f"| {name} | {mdsafe.text(w.author)} | " + " | ".join(cells) + " |")
    out += [
        "",
        f"Also checked with a mod that is named only in the ID's description: {_ranges(unnamed) or 'none'}. "
        f"From CDAL's scan of the addresses Nexus mods use: {_ranges(scanned) or 'none'}.",
        "",
        "## Unlisted",
        "",
        f"{len(unrecorded)} active IDs have no named credit: successors of earlier mod-checked IDs, and records "
        "that don't name a source. They are not marked as found by CDAL alone, "
        f"even when CDAL has independently proven them from the game's own code: {_ranges(unrecorded) or 'none'}.",
        "",
    ]
    return "\n".join(out)


def generated(db: SourceDB, d: Path) -> dict[Path, str]:
    return {d / "credits.md": credits_md(db)}

