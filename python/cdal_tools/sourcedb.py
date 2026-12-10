"""The human-edited source database under db/: symbols, per-build values and the ID lock."""

from __future__ import annotations

import json
import re
from dataclasses import dataclass, field
from pathlib import Path

from . import binfmt
from .pattern import PatternError, is_rtti, parse_ops, produces_value, recipe_text, signature_text
from .pattern import uses_func_ops as _uses_func_ops

NAME_RE = re.compile(r"^[A-Za-z_][A-Za-z0-9_]*(::[A-Za-z_][A-Za-z0-9_]*)*$")
BUILD_RE = re.compile(r"^[0-9A-Za-z._-]{1,23}$")
KINDS = ("function", "code", "data", "vtable", "offset")
VALUE_STATUSES = ("resolved", "verified")
SIGNATURES_BUILD = "signatures"
PROTOTYPE_TYPES = ("ptr", "u8", "u16", "u32", "u64", "i8", "i16", "i32", "i64", "f32", "f64", "bool", "out-pointer")
RETURN_REGISTERS = {
    "void": "none", "ptr": "RAX", "u8": "AL", "i8": "AL", "bool": "AL",
    "u16": "EAX", "i16": "EAX", "u32": "EAX", "i32": "EAX",
    "u64": "RAX", "i64": "RAX", "f32": "XMM0", "f64": "XMM0",
}


@dataclass
class Signature:
    pattern: str
    ops: list[str] = field(default_factory=list)
    index: int | None = None
    source: str = ""


@dataclass
class Symbol:
    id: int
    name: str
    kind: str
    description: str = ""
    signatures: list[Signature] = field(default_factory=list)
    retired: bool = False
    file: str = ""
    prototype: dict | None = None
    found_by: str = ""
    game_code: dict | None = None
    # Builds on which someone re-read this ID and found it right (the audit's sign-off, instead of a sentence in
    # the description), and the contract a check can test against the code: struct offsets the ID's users read,
    # the argument registers a function takes and the register it returns in. Both optional (FORMAT.md).
    rechecked_builds: list[str] = field(default_factory=list)
    contract: dict | None = None


@dataclass
class BuildValue:
    value: int
    status: str = "resolved"


@dataclass
class Build:
    build: str
    pe_timestamp: int
    size_of_image: int
    values: dict[int, BuildValue]
    meta: dict
    file: str = ""


@dataclass
class SourceDB:
    root: Path
    symbols: list[Symbol]
    builds: list[Build]
    lock: dict[int, dict]

    def by_id(self) -> dict[int, Symbol]:
        return {s.id: s for s in self.symbols}

    def by_name(self) -> dict[str, Symbol]:
        return {s.name: s for s in self.symbols}

    def next_id(self) -> int:
        used = set(self.lock) | {s.id for s in self.symbols}
        return max(used, default=0) + 1


def _hex(v: str | int) -> int:
    return v if isinstance(v, int) else int(v, 0)


def load(root: str | Path) -> SourceDB:
    root = Path(root)
    symbols: list[Symbol] = []
    for f in sorted((root / "symbols").glob("*.json")):
        doc = json.loads(f.read_text(encoding="utf-8"))
        for s in doc.get("symbols", []):
            sigs = [Signature(g["pattern"], list(g.get("ops", [])), g.get("index"), g.get("source", ""))
                    for g in s.get("signatures", [])]
            symbols.append(Symbol(s["id"], s["name"], s["kind"], s.get("description", ""), sigs,
                                  bool(s.get("retired", False)), f.name, s.get("prototype"),
                                  s.get("found_by", ""), s.get("game_code"), s.get("rechecked_builds", []),
                                  s.get("contract")))
    builds: list[Build] = []
    for f in sorted((root / "builds").glob("*.json")):
        doc = json.loads(f.read_text(encoding="utf-8"))
        values = {int(k): BuildValue(_hex(v["value"]), v.get("status", "resolved"))
                  for k, v in doc.get("values", {}).items()}
        meta = {k: v for k, v in doc.items() if k not in ("build", "pe_timestamp", "size_of_image", "values")}
        builds.append(Build(doc["build"], _hex(doc["pe_timestamp"]), _hex(doc["size_of_image"]), values, meta, f.name))
    lock_path = root / "ids.lock.json"
    lock = {}
    if lock_path.exists():
        lock = {int(k): v for k, v in json.loads(lock_path.read_text(encoding="utf-8"))["ids"].items()}
    return SourceDB(root, symbols, builds, lock)


def _validate_prototype(s: Symbol, db: SourceDB) -> list[str]:
    p = s.prototype
    if p is None:
        return []
    errors = []
    if s.kind != "function" or s.retired:
        errors.append("prototype is only allowed on active function IDs")
    fields = {"calling_convention", "return_type", "arguments", "stack_argument_count", "return_register", "checked_builds"}
    if not isinstance(p, dict) or set(p) != fields:
        return errors + ["prototype must be an object with exactly: " + ", ".join(sorted(fields))]
    if p["calling_convention"] != "win64":
        errors.append("prototype.calling_convention must be win64")
    ret = p["return_type"]
    if not isinstance(ret, str) or ret not in RETURN_REGISTERS:
        errors.append("prototype.return_type must be void or a scalar type (not out-pointer)")
    elif p["return_register"] != RETURN_REGISTERS[ret]:
        errors.append(f"prototype.return_register must be {RETURN_REGISTERS[ret]} for {ret}")
    args = p["arguments"]
    if not isinstance(args, list):
        errors.append("prototype.arguments must be an ordered list")
    else:
        names = set()
        for i, arg in enumerate(args):
            if not isinstance(arg, dict) or set(arg) != {"name", "type"}:
                errors.append(f"prototype.arguments[{i}] must have exactly name and type")
                continue
            name = arg["name"]
            if not isinstance(name, str) or not re.fullmatch(r"[A-Za-z_][A-Za-z0-9_]*", name):
                errors.append(f"prototype.arguments[{i}].name must be an identifier")
            elif name in names:
                errors.append(f"prototype.arguments[{i}].name is duplicated: {name}")
            else:
                names.add(name)
            if arg["type"] not in PROTOTYPE_TYPES:
                errors.append(f"prototype.arguments[{i}].type must be one of {', '.join(PROTOTYPE_TYPES)}")
        count = p["stack_argument_count"]
        if type(count) is not int or count != max(0, len(args) - 4):
            errors.append("prototype.stack_argument_count must equal max(0, number of arguments - 4)")
    builds = p["checked_builds"]
    if not isinstance(builds, list) or not builds or any(not isinstance(b, str) for b in builds):
        errors.append("prototype.checked_builds must be a nonempty list of build names")
    else:
        if len(set(builds)) != len(builds):
            errors.append("prototype.checked_builds must not repeat a build")
        known = {b.build: b for b in db.builds}
        for b in builds:
            if b not in known or s.id not in known[b].values:
                errors.append(f"prototype.checked_builds: {b} must have a stored value for this ID")
    return errors


# Where an address first came from. "cdal": CDAL found it from the game's own code (strings, RTTI, the call graph,
# disassembly), without another mod's patterns, source, names or hooks; set by hand in db/symbols. "mod": another
# mod's or project's work helped (its byte pattern or published research, or a hook CDAL saw it place in game);
# worked out by helped_by() from the signature sources and the description. "" = not recorded.
FOUND_BY = ("cdal", "mod")
FOUND_BY_WORDS = {
    "cdal": "CDAL, from the game's own code alone",
    "mod": "another mod's or project's work helped (named below or in the description)",
}
OWN_REPOS = ("ratty123/",)  # the CDAL maintainer's own projects are not outside help
OWN_MODS = {"crimson fastload", "crimson live edit"}

# "Used by Outfit Manager, Spouse Overhaul (byte pattern; ...)" or "(in-game hook seen ...)" in a description.
_USED_BY = re.compile(r"Used by (.+?) \((byte pattern|in-game hook|hooked in game)")
# A signature source `cdal request` writes: "<mod> (byte pattern, cdal request on ...)".
_REQUEST = re.compile(r"^(.+?) \(byte pattern, cdal request on")
_GITHUB = re.compile(r"\b([A-Za-z0-9][\w.-]*/[\w.-]+)@[0-9a-f]{7}")
# "owner/repo (MIT) ..." without "@commit": the credit parser can't read it, so the ID showed as not recorded (PF-042).
_GITHUB_NO_COMMIT = re.compile(r"(?<![\w./-])([A-Za-z0-9][\w.-]*/[\w.-]+) \((?:MIT|GPL[\w.-]*|Apache[\w .-]*|BSD[\w .-]*|MPL[\w .-]*)\)")
_NEXUS_PATTERN = re.compile(r"([A-Z][\w' -]*? \([\w-]+\)) pattern on Nexus")
# Free-text notes: "Outfit Loadouts (lucsOli, Nexus 3767)", "Khione95's Character Creator 9.1.21 (Nexus 837)",
# "tkhquang's EquipVisCheck patterns", "the Trinity mods (Nexus ...)".
_NEXUS_REF = re.compile(r"((?:[A-Z][\w'.-]*)(?: (?:[A-Z][\w'.-]*|and|Any|of))*?)(?: [\d.]+)? \((?:[\w-]+, )?Nexus [\d, ]+\)")
_AUTHOR_PATTERNS = re.compile(r"\b([\w-]+)'s \w+ patterns\b")
_AUTHOR_MODS = re.compile(r"\bthe ([A-Z][\w-]+) mods\b")
_PATTERN_SOURCE = re.compile(r"\(from a mod byte pattern\)")
_HOOK_SOURCE = re.compile(r"\(from an in-game hook (?:site|record)\)")
_GAP_REVIEW = re.compile(r"Nexus mods'")
# Other source notes that say a mod's work helped, without a name this parser can take.
_MOD_HINT = re.compile(r"\bmods?\b|\bpatterns? find\b|\bnamed the site\b|\bNexus \d+", re.I)


@dataclass
class Help:
    research: list[str] = field(default_factory=list)  # mods or projects whose patterns or research led to it
    hooks: list[str] = field(default_factory=list)     # mods CDAL saw hook here in game
    review: bool = False                               # from CDAL's review of the addresses Nexus mods use
    unnamed: bool = False                              # a source note says a mod helped (named or not)

    def __bool__(self) -> bool:
        return bool(self.research or self.hooks or self.review or self.unnamed)


def _add(names: list[str], text: str) -> None:
    for n in (x.strip() for x in text.split(", ")):
        if n and n not in names:
            names.append(n)


def helped_by(s: Symbol) -> Help:
    """Whose work the database says helped find this address: see FOUND_BY."""
    h = Help()
    pattern_src = hook_src = False
    for g in s.signatures:
        src = g.source
        if (m := _REQUEST.match(src)):
            _add(h.research, m.group(1))
        pattern_src |= bool(_PATTERN_SOURCE.search(src))
        hook_src |= bool(_HOOK_SOURCE.search(src))
        repos = [r for r in _GITHUB.findall(src) if not r.lower().startswith(OWN_REPOS)]
        for r in repos:
            _add(h.research, r)
        for m in _NEXUS_PATTERN.finditer(src):
            _add(h.research, m.group(1))
        for m in _NEXUS_REF.finditer(src):
            for n in m.group(1).split(" and "):
                _add(h.research, n)
        for m in _AUTHOR_PATTERNS.finditer(src):
            _add(h.research, m.group(1))
        for m in _AUTHOR_MODS.finditer(src):
            _add(h.research, m.group(1) + " mods")
        if _GAP_REVIEW.search(src):
            h.review = True
        elif _MOD_HINT.search(_GITHUB.sub("", src)):
            h.unnamed = True
    for m in _USED_BY.finditer(s.description):
        _add(h.hooks if m.group(2) != "byte pattern" else h.research, m.group(1))
    own = [n for n in h.research + h.hooks if n.lower() in OWN_MODS]
    h.research = [n for n in h.research if n not in own]
    h.hooks = [n for n in h.hooks if n not in own]
    if not own or h.research or h.hooks:
        h.unnamed |= pattern_src or hook_src or (Path(s.file).stem == "mod_gaps" and "Used by " in s.description)
    return h


def from_mod(s: Symbol) -> bool:
    """True when the database itself says another mod's or project's work helped find this address."""
    return bool(helped_by(s))


def found_by(s: Symbol) -> str:
    """'cdal', 'mod' or '' (not recorded): see FOUND_BY."""
    return s.found_by or ("mod" if from_mod(s) else "")


# How the game's own code re-finds an ID, apart from who first found it (found_by keeps that credit). "signature"
# is the index of CDAL's own signature that finds it from a game-code anchor, "how" says what in the code proves
# the address, "checked_builds" the builds its value was checked on and "agreed_runs" how many independent runs
# found the same address. Every ID from GAME_CODE_REQUIRED_FROM on must have one. "tools" (optional before
# TOOLS_REQUIRED_FROM) lists the research tools the runs used; from TOOLS_REQUIRED_FROM on it is required and must
# be a non-empty list of tool names (maintainer AI research runs use "rea" per docs/pitfalls/README.md PF-050,
# while external contributors list their own tooling).
GAME_CODE_REQUIRED_FROM = 5665
TOOLS_REQUIRED_FROM = 5712
REA_REQUIRED_FROM = TOOLS_REQUIRED_FROM
GAME_CODE_FIELDS = {"signature", "how", "checked_builds", "agreed_runs"}
GAME_CODE_OPTIONAL = {"tools"}


def game_code_signature(s: Symbol) -> Signature | None:
    """The signature that re-finds this ID from the game's own code, when the symbol records one."""
    g = s.game_code
    if isinstance(g, dict) and type(g.get("signature")) is int and 0 <= g["signature"] < len(s.signatures):
        return s.signatures[g["signature"]]
    return None


def proven_by_game_code(s: Symbol) -> bool:
    """True when an active ID records how the game's own code re-finds it."""
    return not s.retired and game_code_signature(s) is not None


def _validate_game_code(s: Symbol, db: SourceDB) -> list[str]:
    g = s.game_code
    if g is None:
        if not s.retired and s.id >= GAME_CODE_REQUIRED_FROM:
            return [f"a new ID (from {GAME_CODE_REQUIRED_FROM} on) needs a game_code record: how the game's own "
                    "code re-finds it (docs/agents/ID_FINDING.md#proving-an-id-from-game-code)"]
        return []
    if s.retired:
        return ["game_code is only allowed on active IDs"]
    if not isinstance(g, dict) or not GAME_CODE_FIELDS <= set(g) <= GAME_CODE_FIELDS | GAME_CODE_OPTIONAL:
        return ["game_code must be an object with exactly: " + ", ".join(sorted(GAME_CODE_FIELDS))
                + " (and optionally " + ", ".join(sorted(GAME_CODE_OPTIONAL)) + ")"]
    errors = []
    tools = g.get("tools")
    if tools is None:
        if s.id >= TOOLS_REQUIRED_FROM:
            errors.append(
                f"game_code.tools: an ID from {TOOLS_REQUIRED_FROM} on must list the tools used, such as "
                "[\"ida\"], [\"ghidra\"] or [\"rea\", \"cdal disasm\"] "
                "(docs/agents/ID_FINDING.md#proving-an-id-from-game-code)"
            )
    elif not isinstance(tools, list) or not tools or any(not isinstance(t, str) or not t.strip() for t in tools):
        errors.append('game_code.tools must be a nonempty list of tool names, such as ["ida"], ["ghidra"] or ["rea", "cdal disasm"]')
    sig = game_code_signature(s)
    if sig is None:
        errors.append("game_code.signature must be the index of one of the ID's signatures")
    elif helped_by(Symbol(s.id, s.name, s.kind, "", [sig], file=s.file)):
        errors.append("game_code.signature: that signature's source names a mod; it must be CDAL's own, "
                      "written from the game's code")
    if not isinstance(g["how"], str) or len(g["how"].strip()) < 20:
        errors.append("game_code.how must say what in the game's code proves the address (a string, a class "
                      "and slot, a caller)")
    if type(g["agreed_runs"]) is not int or g["agreed_runs"] < 1:
        errors.append("game_code.agreed_runs must be a positive integer: how many independent runs found the "
                      "same address")
    builds = g["checked_builds"]
    if not isinstance(builds, list) or not builds or any(not isinstance(b, str) for b in builds) \
            or len(set(builds)) != len(builds):
        errors.append("game_code.checked_builds must be a nonempty list of different build names")
    else:
        known = {b.build: b for b in db.builds}
        for b in builds:
            if b not in known or s.id not in known[b].values:
                errors.append(f"game_code.checked_builds: {b} must have a stored value for this ID")
    return errors


# "ID 3123 (a site Outfit Manager uses) is the same address": a mod named only to point at another ID.
_SITE_OF_OTHER_ID = re.compile(r"\(a site [^)]* uses\)")


def known_mod_names(db: SourceDB) -> set[str]:
    """Mods and projects CDAL knows: the Nexus titles in db/compat and the projects already credited by owner/repo."""
    names: set[str] = set()
    for f in (db.root / "compat").glob("*.json"):
        name = json.loads(f.read_text(encoding="utf-8")).get("name", "")
        if len(name) >= 6:
            names.add(name)
    for s in db.symbols:
        for g in s.signatures:
            names.update(r for r in _GITHUB.findall(g.source) if not r.lower().startswith(OWN_REPOS))
    return {n for n in names if n.lower() not in OWN_MODS}


def names_known_mod(s: Symbol, mods: set[str] | re.Pattern) -> str:
    """The first known mod or project a record names in free text, '' when none (PF-047)."""
    if not isinstance(mods, re.Pattern):
        mods = mod_name_pattern(mods)
    text = _SITE_OF_OTHER_ID.sub("", " ".join([s.description] + [g.source for g in s.signatures]))
    m = mods.search(text)
    return m.group(1) if m else ""


def mod_name_pattern(mods: set[str]) -> re.Pattern:
    alts = "|".join(re.escape(n) for n in sorted(mods, key=len, reverse=True)) or "(?!)"
    return re.compile(r"(?<![\w-])(" + alts + r")(?![\w-])")


_SUCCESSOR_OF = re.compile(r"\bSuccessor of ([\w:~<>]+) \((?:ID )?(\d+)\)")


def _credited_predecessor(s: Symbol, by_id: dict[int, Symbol]) -> Symbol | None:
    """The ID this one succeeds ("Successor of Name (id)") when that ID's credit is a mod's, else None."""
    for name, num in _SUCCESSOR_OF.findall(s.description):
        p = by_id.get(int(num))
        if p is not None and p.name == name and p.id != s.id and found_by(p) == "mod":
            return p
    return None


CONTRACT_FIELDS = ("offsets", "arg_regs", "ret_reg")
ARG_REGISTERS = ("rcx", "rdx", "r8", "r9", "xmm0", "xmm1", "xmm2", "xmm3")
RET_REGISTERS = ("rax", "eax", "ax", "al", "xmm0", "none")
_OFFSET_TEXT = re.compile(r"^0x[0-9A-Fa-f]+$")


def _validate_structured(s: Symbol) -> list[str]:
    """The optional `rechecked_builds` and `contract` fields (docs/reference/FORMAT.md)."""
    errors = []
    rb = s.rechecked_builds
    if not isinstance(rb, list) or any(not isinstance(b, str) or not BUILD_RE.match(b) for b in rb):
        errors.append("rechecked_builds must be a list of build names")
    elif rb != sorted(set(rb), key=_build_key):
        errors.append("rechecked_builds must be unique and sorted by build number")
    c = s.contract
    if c is None:
        return errors
    if not isinstance(c, dict) or not c or set(c) - set(CONTRACT_FIELDS):
        return errors + [f"contract must be an object with some of: {', '.join(CONTRACT_FIELDS)}"]
    if "offsets" in c:
        offs = c["offsets"]
        if not isinstance(offs, list) or not offs or any(not isinstance(o, str) or not _OFFSET_TEXT.match(o) for o in offs):
            errors.append('contract.offsets must be a non-empty list of hex strings ("0x28")')
        elif [int(o, 16) for o in offs] != sorted({int(o, 16) for o in offs}):
            errors.append("contract.offsets must be unique and in numeric order")
    if "arg_regs" in c:
        regs = c["arg_regs"]
        if s.kind != "function":
            errors.append("contract.arg_regs is only for function IDs")
        if not isinstance(regs, list) or not regs or any(r not in ARG_REGISTERS for r in regs) \
                or len(set(regs)) != len(regs):
            errors.append(f"contract.arg_regs must be a non-empty list of unique registers from {', '.join(ARG_REGISTERS)}")
    if "ret_reg" in c:
        if s.kind != "function":
            errors.append("contract.ret_reg is only for function IDs")
        if c["ret_reg"] not in RET_REGISTERS:
            errors.append(f"contract.ret_reg must be one of {', '.join(RET_REGISTERS)}")
    return errors


def _build_key(b: str):
    """1.0.0.3732 before 1.0.0.3840: numeric parts compare as numbers."""
    return [(0, int(p), "") if p.isdigit() else (1, 0, p) for p in re.split(r"[._-]", b)]


def _validate_quarantined(b: Build, by_id: dict[int, Symbol], held: list, unavailable: dict) -> list[str]:
    """`quarantined`: IDs a patch day is still checking on this build, ID number -> why, in words. They have no
    value, so the runtime reports them unavailable; unlike `unavailable` (the game changed or removed the thing)
    the next resolve that stores a value takes them off the list."""
    q = b.meta.get("quarantined", {})
    if not isinstance(q, dict):
        return [f"{b.file}: quarantined must be an object of ID number -> reason"]
    errors = []
    keys = list(q)
    if any(not str(k).isdigit() for k in keys) or keys != sorted(keys, key=lambda k: int(k) if str(k).isdigit() else -1):
        errors.append(f"{b.file}: quarantined must list numeric IDs in numeric order")
    for k, why in q.items():
        i = int(k) if str(k).isdigit() else None
        if i is None or i not in by_id or by_id[i].retired or i in b.values or i in held \
                or str(k) in unavailable:
            errors.append(f"{b.file}: quarantined {k}: must be an active ID without a stored value on this build, "
                          "and not in bsx_held or unavailable")
        if not isinstance(why, str) or not why.strip():
            errors.append(f"{b.file}: quarantined {k}: the reason must be a non-empty string")
    return errors


def validate(db: SourceDB, need_fallback: bool = True) -> list[str]:
    """need_fallback: refuse an ID whose every signature uses func_start or find_in_func (CDAL 0.8). Site packs turn
    it off: a pack that needs 0.8 says so on its mod page."""
    errors: list[str] = []
    mods = mod_name_pattern(known_mod_names(db))
    by_id = db.by_id()
    seen_ids: dict[int, str] = {}
    seen_names: dict[str, int] = {}
    for s in db.symbols:
        where = f"{s.file}: {s.name or s.id}"
        if not isinstance(s.id, int) or not 0 < s.id <= 0xFFFFFFFF:
            errors.append(f"{where}: id must be an integer in 1..2^32-1")
        if s.id in seen_ids:
            errors.append(f"{where}: duplicate id {s.id} (also {seen_ids[s.id]})")
        seen_ids[s.id] = s.name
        if not NAME_RE.match(s.name):
            errors.append(f"{where}: name must look like Class::member")
        if s.name in seen_names:
            errors.append(f"{where}: duplicate name")
        seen_names[s.name] = s.id
        if s.kind not in KINDS:
            errors.append(f"{where}: kind must be one of {', '.join(KINDS)}")
        errors.extend(f"{where}: {e}" for e in _validate_prototype(s, db))
        errors.extend(f"{where}: {e}" for e in _validate_game_code(s, db))
        errors.extend(f"{where}: {e}" for e in _validate_structured(s))
        if s.found_by and s.found_by not in FOUND_BY:
            errors.append(f"{where}: found_by must be one of {', '.join(FOUND_BY)}")
        if s.found_by == "cdal" and from_mod(s):
            errors.append(f"{where}: found_by cdal, but a signature source or the description says another mod led to it")
        elif s.found_by == "cdal" and (named := names_known_mod(s, mods)):
            errors.append(f"{where}: found_by cdal, but the record names {named}; credit it in one of the forms in "
                          "docs/agents/ID_FINDING.md#recording-who-found-an-id, or leave found_by out (PF-047)")
        elif s.found_by == "cdal" and (p := _credited_predecessor(s, by_id)) is not None:
            errors.append(f"{where}: found_by cdal, but it is the successor of {p.name} ({p.id}), which a mod helped "
                          "find; a repair keeps the credit, so leave found_by out (PF-047)")
        for i, g in enumerate(s.signatures):
            if (m := _GITHUB_NO_COMMIT.search(g.source)):
                errors.append(f"{where}: signature {i}: source names {m.group(1)} without a commit; write it as "
                              f"{m.group(1)}@<commit> so the credit is read (docs/agents/ID_FINDING.md)")
            try:
                signature_text(g.pattern)
                ops = parse_ops(g.ops)
            except PatternError as e:
                errors.append(f"{where}: signature {i}: {e}")
                continue
            # A vtable itself, or (ops that start with ptr) a function or code in one of its slots.
            if is_rtti(g.pattern) and (g.index is not None or (s.kind == "vtable") == bool(ops)
                                       or (ops and ops[0].kind != "ptr")):
                errors.append(f"{where}: signature {i}: an rtti signature needs kind vtable and no ops, or ops that start with 'ptr'; and no index")
            if s.kind == "offset" and not produces_value(ops):
                errors.append(f"{where}: signature {i}: offset entries must end with a 'read' op")
            if s.kind != "offset" and produces_value(ops):
                errors.append(f"{where}: signature {i}: only offset entries may use 'read'")
            if g.index is not None and (not isinstance(g.index, int) or not 0 <= g.index < 1 << 31):
                errors.append(f"{where}: signature {i}: index must be an integer from 0 to 2147483647")
        # cdal.dll before 0.8 skips a signature with func_start or find_in_func: keep one it can run.
        if need_fallback and s.signatures and not s.retired and all(_uses_func_ops(g.ops) for g in s.signatures):
            errors.append(f"{where}: every signature uses func_start or find_in_func, which cdal.dll before 0.8 "
                          "can't run; keep a signature without them as the fallback")

    # A name used as a namespace for other names cannot also be a symbol (generated headers would clash).
    names = set(seen_names)
    for n in names:
        parts = n.split("::")
        for k in range(1, len(parts)):
            if "::".join(parts[:k]) in names:
                errors.append(f"{n}: '{'::'.join(parts[:k])}' is both a symbol and a namespace")

    # Distinct names must stay distinct in the generated headers: C++ adds _ to keywords, C joins with _.
    from .headergen import cpp_name, c_name  # here: headergen imports this module
    for gen, what in ((cpp_name, "ids.hpp"), (c_name, "ids.h")):
        owner: dict[str, str] = {}
        for n in sorted(names):
            g = gen(n)
            if g in owner and owner[g] != n:
                errors.append(f"{n}: becomes {g} in {what}, the same as {owner[g]}; rename one")
            owner.setdefault(g, n)

    for lid, info in db.lock.items():
        if lid not in seen_ids:
            errors.append(f"ids.lock.json: id {lid} ({info.get('name')}) was removed; mark it retired instead")
            continue
        sym = db.by_id()[lid]
        if sym.kind != info.get("kind"):
            errors.append(f"{sym.name}: kind changed from {info.get('kind')} to {sym.kind}; ids never change meaning")
    for sid in seen_ids:
        if sid not in db.lock:
            errors.append(f"id {sid} ({seen_ids[sid]}) is not in ids.lock.json; run `cdal lock`")

    kinds = {s.id: s.kind for s in db.symbols}
    by_id = db.by_id()
    seen_builds: set[str] = set()
    fingerprints: set[tuple[int, int]] = set()
    for b in db.builds:
        checked = b.meta.get("checked_ids", [])
        if not isinstance(checked, list) or any(type(i) is not int for i in checked):
            errors.append(f"{b.file}: checked_ids must be a list of integer IDs")
        elif checked != sorted(set(checked)) or any(i not in b.values or i not in by_id or by_id[i].retired for i in checked):
            errors.append(f"{b.file}: checked_ids must be sorted unique active IDs with stored values")
        bsx_checked = b.meta.get("bsx_checked")
        if bsx_checked is not None and (not isinstance(bsx_checked, str) or not bsx_checked.strip()):
            errors.append(f"{b.file}: bsx_checked must say, in words, which game session or comparison checked BSX "
                          "on this build (bsx/STATUS.md)")
        held = b.meta.get("bsx_held", [])
        if not isinstance(held, list) or any(type(i) is not int for i in held):
            errors.append(f"{b.file}: bsx_held must be a list of integer IDs")
        elif held != sorted(set(held)) or any(i in b.values or i not in by_id or by_id[i].retired for i in held):
            errors.append(f"{b.file}: bsx_held must be sorted unique active IDs without a stored value on this build")
        unavailable = b.meta.get("unavailable", {})
        if not isinstance(unavailable, dict):
            errors.append(f"{b.file}: unavailable must be an object of ID number -> reason")
        else:
            keys = list(unavailable)
            if keys != sorted(keys, key=lambda k: int(k) if str(k).isdigit() else -1):
                errors.append(f"{b.file}: unavailable must list its IDs in numeric order")
            for k, why in unavailable.items():
                i = int(k) if str(k).isdigit() else None
                if i is None or i not in by_id or by_id[i].retired or i in b.values or i in held:
                    errors.append(f"{b.file}: unavailable {k}: must be an active ID without a stored value on this "
                                  "build and not in bsx_held")
                if why not in UNAVAILABLE_REASONS:
                    errors.append(f"{b.file}: unavailable {k}: reason must be one of {', '.join(UNAVAILABLE_REASONS)}")
        errors.extend(_validate_quarantined(b, by_id, held if isinstance(held, list) else [],
                                            unavailable if isinstance(unavailable, dict) else {}))
        where = b.file
        if not BUILD_RE.match(b.build) or b.build == SIGNATURES_BUILD:
            errors.append(f"{where}: build name must be 1-23 chars of [0-9A-Za-z._-] and not '{SIGNATURES_BUILD}'")
        if b.file != f"{b.build}.json":
            errors.append(f"{where}: file must be named {b.build}.json")
        if b.build in seen_builds:
            errors.append(f"{where}: duplicate build")
        seen_builds.add(b.build)
        fp = (b.pe_timestamp, b.size_of_image)
        if fp in fingerprints:
            errors.append(f"{where}: another build has the same fingerprint")
        fingerprints.add(fp)
        for vid, v in b.values.items():
            if vid not in seen_ids:
                errors.append(f"{where}: value for unknown id {vid}")
            if v.status not in VALUE_STATUSES:
                errors.append(f"{where}: id {vid}: status must be one of {', '.join(VALUE_STATUSES)}")
            if not 0 <= v.value <= 0xFFFFFFFFFFFFFFFF:
                errors.append(f"{where}: id {vid}: value out of range")
            elif kinds.get(vid, "offset") != "offset" and v.value >= b.size_of_image:
                errors.append(f"{where}: id {vid}: address 0x{v.value:X} is outside the image (SizeOfImage "
                              f"0x{b.size_of_image:X})")
    errors.extend(dropped_decisions(db))
    return errors


def unnamed_twins(db: SourceDB) -> list[str]:
    """Function IDs whose address another active function or code ID also has on a build, without each
    description naming the other ("Same function as <name> (<id>)", PF-044): otherwise the two look like two
    places, and a mod hooking both hooks one function twice. One line per ID and twin set, at the first build
    that shows it. `python/tests/test_found_by.py` runs it on db/."""
    by_id = db.by_id()
    seen: set[tuple[int, tuple[int, ...]]] = set()
    out: list[str] = []
    for b in db.builds:
        at: dict[int, list[Symbol]] = {}
        for vid, v in b.values.items():
            s = by_id.get(vid)
            if s is not None and not s.retired and s.kind in ("function", "code"):
                at.setdefault(v.value, []).append(s)
        for value, group in sorted(at.items()):
            if len(group) < 2 or not any(s.kind == "function" for s in group):
                continue
            for s in group:
                missing = tuple(t.id for t in group if t is not s and f"({t.id})" not in s.description)
                if missing and (s.id, missing) not in seen:
                    seen.add((s.id, missing))
                    out.append(f"{b.file}: id {s.id} ({s.name}) has the address 0x{value:X} of "
                               + ", ".join(map(str, missing)) + '; say "Same function as <name> (<id>)" in its '
                               "description (PF-044)")
    return out


def collapsed_addresses(db: SourceDB) -> list[tuple[Build, str]]:
    """Distinct address IDs that share one value on a build although they had different values on the build
    before it (by PE timestamp): a signature then found the wrong place for at least one of them. On
    1.0.0.3663, 97 EquipGroupInfoManager::sInstance and 98 sEmptyRow got one value this way. `cdal validate`
    refuses it; it isn't part of validate() so resolve and gen still run while the signature is fixed."""
    kinds = {s.id: s.kind for s in db.symbols}
    builds = sorted(db.builds, key=lambda b: b.pe_timestamp)
    out = []
    for prev, b in zip(builds, builds[1:]):
        by_value: dict[int, list[int]] = {}
        for vid, v in b.values.items():
            if kinds.get(vid, "offset") != "offset":
                by_value.setdefault(v.value, []).append(vid)
        for value, ids in sorted(by_value.items()):
            before = {prev.values[i].value for i in ids if i in prev.values}
            if len(before) > 1:
                out.append((b, f"ids {', '.join(map(str, sorted(ids)))} all have 0x{value:X} here but had different "
                               f"values in {prev.build}: at least one signature found the wrong place"))
    return out


# Why an ID has no value on a build. A build file names the first two in `unavailable`; IDs in `bsx_held` are
# "held", IDs in `quarantined` are "quarantined" (a patch day is still checking them), and any other ID without a
# value is "not-found" (nothing matched yet).
UNAVAILABLE_REASONS = ("changed-meaning", "removed")
MISSING_REASONS = ("held", "quarantined", "changed-meaning", "removed", "not-found")
MISSING_WORDS = {"held": "held for BSX", "quarantined": "quarantined (under review)",
                 "changed-meaning": "changed meaning", "removed": "removed by the game", "not-found": "not found"}


# Reasons patch-analyze writes for a quarantined ID (repair.py): the ID is still under review.
_REVIEW_PREFIXES = ("no signature matches", "flagged by the audit", "auto-repair reverted")


def quarantine_reason(text) -> str:
    """What a `quarantined` entry's reason says, as a missing reason. A maintainer who checked the ID on the build
    and kept it quarantined writes why: "changed meaning on <build>: ..." (the game changed what the code does there;
    a mod needs a new ID), "removed ..." (the game removed it), or a reason that holds it for BSX ("held ...", "BSX
    hardcodes ..."). Those are not under review any more. Every other reason, and every reason patch-analyze writes,
    is "quarantined": a patch day is still checking it."""
    t = str(text or "").strip().lower()
    if t.startswith(_REVIEW_PREFIXES):
        return "quarantined"
    if t.startswith("changed meaning"):
        return "changed-meaning"
    if t.startswith("removed"):
        return "removed"
    if t.startswith("held") or "bsx hardcodes" in t or re.search(r"[;,.]\s+held (?:with|for|until)\b", t):
        return "held"
    return "quarantined"


def missing_reason(b: Build, sid: int) -> str | None:
    """Why ID `sid` has no value on build `b`, or None when it has one. A quarantined ID counts by its reason
    (quarantine_reason)."""
    if sid in b.values:
        return None
    if sid in b.meta.get("bsx_held", []):
        return "held"
    q = b.meta.get("quarantined", {})
    if str(sid) in q:
        return quarantine_reason(q[str(sid)])
    return b.meta.get("unavailable", {}).get(str(sid), "not-found")


def carried_unavailable(prev: "Build | None") -> dict[int, str]:
    """IDs a newer build inherits as unavailable from `prev`, the build before it, with the reason: prev's own
    `unavailable`, and prev's `quarantined` entries a maintainer labelled changed meaning or removed
    (quarantine_reason). The game rarely brings back what it changed or removed, so a new build starts with the
    same record instead of counting those IDs as not found. _write_build drops one that has a value on the new
    build, is held for BSX there, or that the new build itself records as unavailable or quarantined."""
    if prev is None:
        return {}
    out = {int(k): why for k, why in prev.meta.get("unavailable", {}).items()
           if str(k).isdigit() and why in UNAVAILABLE_REASONS}
    for k, why in prev.meta.get("quarantined", {}).items():
        label = quarantine_reason(why)
        if str(k).isdigit() and label in UNAVAILABLE_REASONS:
            out.setdefault(int(k), label)
    return dict(sorted(out.items()))


def carried_held(prev: "Build | None") -> dict[int, str]:
    """IDs a newer build inherits as quarantined from `prev`, with prev's reason word for word: prev's `quarantined`
    entries a maintainer labelled held (quarantine_reason), such as an ID waiting for a maintainer to pick which of
    two shapes it keeps. A new resolve that finds no value must not turn that decision into "not found" (PF-084).
    An entry still under review on `prev` is not carried: the new build's resolve and audit check it again."""
    if prev is None:
        return {}
    return {int(k): why for k, why in sorted(prev.meta.get("quarantined", {}).items(), key=lambda kv: int(kv[0]))
            if str(k).isdigit() and quarantine_reason(why) == "held"}


def dropped_decisions(db: "SourceDB") -> list[str]:
    """Each build, in PE timestamp order (as _write_build finds the build before), against the one before it: an ID
    the earlier build records as changed meaning, removed or held in its quarantine (a maintainer's decision) that
    has no value and no record on the later one. Patch day lost six held IDs this way on 1.0.0.3850 (PF-084)."""
    by_id = db.by_id()
    builds = sorted(db.builds, key=lambda b: b.pe_timestamp)
    errors = []
    for prev, b in zip(builds, builds[1:]):
        decided = set(carried_unavailable(prev)) | set(carried_held(prev))
        for sid in sorted(decided):
            s = by_id.get(sid)
            if s is not None and not s.retired and missing_reason(b, sid) == "not-found":
                errors.append(f"{b.file}: {sid} {s.name} is {missing_reason(prev, sid)} on {prev.build} but has no "
                              f"value and no record here; carry the record over (quarantined or unavailable) or "
                              f"store a value (PF-084)")
    return errors


def withheld(b: Build) -> set[int]:
    """IDs this build's .cdal file carries without signatures: unavailable, held for BSX or quarantined. cdal.dll
    then reports them missing at once instead of scanning, which on this exact build could only find the wrong
    place (or the place a patch day is still checking)."""
    return ({int(k) for k in b.meta.get("unavailable", {}) if str(k).isdigit()}
            | {i for i in b.meta.get("bsx_held", []) if type(i) is int}
            | {int(k) for k in b.meta.get("quarantined", {}) if str(k).isdigit()})


_SUCCESSOR = re.compile(r"\b[Uu]se ([A-Za-z_][\w:]*) \((?:ID )?(\d+)\)")


def successor(s: Symbol, by_id: dict[int, Symbol]) -> Symbol | None:
    """The ID that took over from `s` after the game changed what its code does there, as its description names it
    ("From 1.0.0.3663 on, use Name (id)" or "Use Name (id) there"), or None. The last such name whose number is an
    active ID of that name counts, so a mention of another ID in passing doesn't."""
    out = None
    for name, num in _SUCCESSOR.findall(s.description):
        t = by_id.get(int(num))
        if t is not None and t.name == name and not t.retired and t.id != s.id:
            out = t
    return out


def replacement(b: Build, s: Symbol, by_id: dict[int, Symbol]) -> Symbol | None:
    """The ID a mod switches to on build `b` because the game changed what the code of `s` does there, or None. The
    build's own quarantine reason names it first ("changed meaning on <build>: ... Use Name (id)"), then the ID's
    description (successor). None when `s` has a value on `b`, or no value for another reason, or when the named
    ID has no value on `b` either: then a mod update alone can't bring the feature back."""
    if missing_reason(b, s.id) != "changed-meaning":
        return None
    out = None
    for name, num in _SUCCESSOR.findall(str(b.meta.get("quarantined", {}).get(str(s.id), ""))):
        t = by_id.get(int(num))
        if t is not None and t.name == name and not t.retired and t.id != s.id:
            out = t
    out = out or successor(s, by_id)
    return out if out is not None and out.id in b.values else None


def replaced_pairs(db: "SourceDB") -> dict[str, str]:
    """{old name: new name} for every ID that changed meaning on some build and names the ID that took over from it
    (that build's quarantine reason "... Use Name (id)", else the ID's description: successor). A mod that lists
    both in one feature uses whichever the running build has (mods.status)."""
    by_id = db.by_id()
    out = {}
    for s in db.symbols:
        if s.retired:
            continue
        new = None
        for b in db.builds:
            if missing_reason(b, s.id) == "changed-meaning":
                for name, num in _SUCCESSOR.findall(str(b.meta.get("quarantined", {}).get(str(s.id), ""))):
                    t = by_id.get(int(num))
                    if t is not None and t.name == name and not t.retired and t.id != s.id:
                        new = t
        new = new or successor(s, by_id)
        if new is not None:
            out[s.name] = new.name
    return out


def write_lock(db: SourceDB) -> dict:
    """Adds new ids to ids.lock.json and takes renames. Refuses a changed kind: ids never change meaning."""
    lock = dict(db.lock)
    changed = [f"{s.name} (id {s.id}): kind changed from {lock[s.id].get('kind')} to {s.kind}"
               for s in db.symbols if s.id in lock and lock[s.id].get("kind") != s.kind]
    if changed:
        raise ValueError("; ".join(changed) + "; ids never change meaning, so give it a new id")
    for s in db.symbols:
        lock[s.id] = {"name": s.name, "kind": s.kind}
    doc = {"comment": "Every id ever assigned. Ids are never reused or removed. Maintained by `cdal lock`.",
           "ids": {str(k): lock[k] for k in sorted(lock)}}
    (db.root / "ids.lock.json").write_text(json.dumps(doc, indent=2) + "\n", encoding="utf-8")
    return lock


def _entries(db: SourceDB, build: Build | None) -> list[binfmt.Entry]:
    """The entries of one .cdal file. A build's own file leaves out the signatures of the IDs it withholds
    (withheld()), so cdal.dll fails closed on them; cdal-signatures.cdal (build None) keeps every signature, so a
    build nobody has resolved yet still scans for all of them."""
    out = []
    skip = withheld(build) if build is not None else set()
    for s in sorted(db.symbols, key=lambda s: s.id):
        sigs = [] if s.id in skip else [
            binfmt.Sig(signature_text(g.pattern), recipe_text(parse_ops(g.ops)), -1 if g.index is None else g.index)
            for g in s.signatures]
        e = binfmt.Entry(s.id, s.name, s.kind, sigs=sigs)
        if build and s.id in build.values:
            e.status = build.values[s.id].status
            e.value = build.values[s.id].value
        out.append(e)
    return out


# How many game builds the player packages carry (the data release and the release zip): the newest
# and the two before it. Older builds keep their own data-<build> release as it was, and otherwise scan.
SHIPPED_BUILDS = 3


def newest_builds(db: SourceDB, count: int | None) -> list[Build]:
    """The `count` newest builds by PE timestamp (the order the runtime uses), newest first; all with None."""
    builds = sorted(db.builds, key=lambda b: b.pe_timestamp, reverse=True)
    return builds if count is None else builds[:count]


def compile_all(db: SourceDB, out_dir: str | Path, latest: int | None = None) -> list[Path]:
    """One .cdal per known build (or only the `latest` newest), plus cdal-signatures.cdal for builds nobody
    has resolved yet."""
    out_dir = Path(out_dir)
    out_dir.mkdir(parents=True, exist_ok=True)
    written = []
    files = [(f"cdal-{SIGNATURES_BUILD}.cdal",
              binfmt.CdalFile(SIGNATURES_BUILD, 0, 0, 0, _entries(db, None)))]
    keep = {b.build for b in newest_builds(db, latest)}
    for b in [b for b in db.builds if b.build in keep]:
        files.append((f"cdal-{b.build}.cdal",
                      binfmt.CdalFile(b.build, b.pe_timestamp, b.size_of_image,
                                      binfmt.FLAG_HAS_VALUES | (binfmt.FLAG_BSX_CHECKED if b.meta.get("bsx_checked") else 0),
                                      _entries(db, b), b.meta.get("checked_ids", []))))
    for name, f in files:
        p = out_dir / name
        p.write_bytes(binfmt.write(f))
        written.append(p)
    return written
