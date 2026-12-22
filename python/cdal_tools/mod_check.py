"""`cdal mod-check`: every offline check of a mod's source, in one run.

This is what the GitHub check for mod authors runs (.github/actions/mod-check, docs/guides/MOD_CHECK.md). It puts
together what the author could run one by one:

  * the port scan, and `cdal-studio check` with the "Done means" list (when --studio names the program);
  * comparisons with one exact game build, which switch a feature off on every other build (PF-172);
  * the mod's site packs: valid, signed, and with an address for every site on the newest build in db/ (PF-173);
  * the enrollment: does db/mods/<key>.json still list the IDs the source uses, and what is off on that build.

It reads text only. Nothing in the mod's folder is run, imported or built, so it is safe on a pull request from a
stranger. An "error" is wrong in the source whatever build the game is on. A "warning" depends on the game build or
needs the author's judgement, so a game patch alone never turns an author's check red.
"""

from __future__ import annotations

import json
import os
import re
import secrets
import subprocess
from dataclasses import asdict, dataclass, field
from pathlib import Path

from . import mdsafe, mods, port_scan, sourcedb
from .pack import PACK_FORMAT, PackError, load_spec
from .sourcedb import SourceDB

LEVELS = ("error", "warning", "notice")
FAIL_ON = ("error", "warning", "never")
STUDIO_LEVELS = {"fail": "error", "warn": "warning"}
STUDIO_TIMEOUT = 600
NAMES_SHOWN = 8        # sites or IDs named in one finding
PLACES_SHOWN = 10      # file:line places listed under one finding
ANNOTATIONS = 10       # GitHub shows at most 10 errors and 10 warnings of one step
REPORT_LIMIT = 200_000  # the summary page takes 1 MiB; a longer scan report is left out


@dataclass
class Finding:
    level: str         # "error", "warning" or "notice"
    check: str         # "port", "build", "pack" or "enrollment"
    title: str
    text: str
    at: list[str] = field(default_factory=list)  # "file:line" or "file", below the source folder


@dataclass
class Result:
    findings: list[Finding] = field(default_factory=list)
    build: str = ""    # the newest build in db/
    verdict: str = ""  # cdal-studio check's: "fully", "partly" or "not"; empty when it didn't run
    scan: str = ""     # the port scan's report, in Markdown

    def add(self, level: str, check: str, title: str, text: str, at: list[str] | None = None) -> None:
        self.findings.append(Finding(level, check, title, text, list(at or [])))

    def count(self, level: str) -> int:
        return sum(1 for f in self.findings if f.level == level)

    def failed(self, fail_on: str = "error") -> bool:
        return (fail_on != "never" and self.count("error") > 0) or (fail_on == "warning" and self.count("warning") > 0)


def _names(items) -> str:
    items = list(items)
    more = len(items) - NAMES_SHOWN
    return ", ".join(items[:NAMES_SHOWN]) + (f" and {more} more" if more > 0 else "")


def _n(count: int, what: str) -> str:
    return f"{count} {what}{'' if count == 1 else 'es' if what.endswith('s') else 's'}"


def newest_build(db: SourceDB):
    return max(db.builds, key=lambda b: b.pe_timestamp, default=None)


def _script_manifest(source: Path) -> Path | None:
    """script.json when `source` is a BSX Lua script (its folder, or the file itself)."""
    m = source if source.name == "script.json" else source / "script.json"
    return m if m.is_file() else None


# ---------------------------------------------------------------- the port scan and cdal-studio check

def _studio(studio: str, *args: str) -> str:
    p = subprocess.run([studio, *args], capture_output=True, timeout=STUDIO_TIMEOUT)
    if not p.stdout.strip():
        why = " ".join(p.stderr.decode("utf-8", "replace").split())
        raise ValueError(why or f"it printed nothing and ended with exit code {p.returncode}")
    return p.stdout.decode("utf-8")


def check_port(res: Result, db: SourceDB, source: Path, studio: str | None) -> None:
    """Without cdal-studio the scan is Python's: the same report, much slower on a large mod."""
    script = _script_manifest(source) is not None  # a Lua script has no patterns or hooks to scan for
    if not studio:
        if not script:
            res.scan = port_scan.to_markdown(port_scan.scan(db, source), db)
        res.add("notice", "port", "cdal-studio check did not run",
                "Give its path with --studio to check the \"Done means\" list too.")
        return
    try:
        doc = json.loads(_studio(studio, "check", str(source), "--json"))
        items, res.verdict = doc["items"], str(doc["verdict"])
        if not script:
            res.scan = _studio(studio, "scan", str(source))
    except (OSError, ValueError, KeyError, TypeError, subprocess.TimeoutExpired) as e:
        # Never pass quietly because the checker itself didn't work.
        res.add("error", "port", "cdal-studio check could not run", f"{type(e).__name__}: {e}")
        return
    for i in items:
        level = STUDIO_LEVELS.get(i.get("state"))
        if level:
            res.add(level, "port", str(i.get("title", "")), str(i.get("detail", "")), i.get("at"))


# ---------------------------------------------------------------- one exact game build (PF-172)

_LIT = r"""(?:u8|L)?["']1\.0\.0\.\d{4,5}["'](?:sv|s)?"""
BUILD_COMPARE_RE = re.compile(
    rf"(?:==|!=|~=)\s*(?:(?:std\s*::\s*)?string(?:_view)?\s*[({{]\s*)?{_LIT}"
    rf"|{_LIT}\s*[)}}]?\s*(?:==|!=|~=)"
    rf"|\b(?:strn?cmp|_?strn?icmp|lstrcmpi?A?|memcmp|compare|starts_with)\s*\([^;{{}}]{{0,200}}?{_LIT}")
_STRING = r'"(?:[^"\\\n]|\\.)*"|\'(?:[^\'\\\n]|\\.)*\''
_CPP_TOKENS = re.compile(_STRING + r"|(//[^\n]*|/\*.*?\*/)", re.DOTALL)
_LUA_TOKENS = re.compile(_STRING + r"|(--\[\[.*?\]\]|--[^\n]*)", re.DOTALL)
TEST_DIRS = {"test", "tests"}


def _without_comments(text: str, tokens: re.Pattern) -> str:
    """The text with comments blanked and every line break kept, so line numbers stay right."""
    return tokens.sub(lambda m: re.sub(r"[^\n]", " ", m.group(0)) if m.group(1) else m.group(0), text)


def _in_dirs(root: Path, path: Path, names: set[str]) -> bool:
    return root.is_dir() and any(p.lower() in names for p in path.relative_to(root).parts[:-1])


def build_compares(source: Path) -> list[str]:
    """Where the mod compares something with one exact game build, as "file:line". Tests don't count: they may
    name a build on purpose."""
    root = source.parent if source.is_file() else source
    files = [(p, _CPP_TOKENS) for p in mods._source_files(source) if p.suffix.lower() in mods.SOURCE_EXTS]
    if _script_manifest(source):
        files += [(p, _LUA_TOKENS) for p in sorted(root.rglob("*.lua"))
                  if p.is_file() and not _in_dirs(root, p, mods.SKIP_DIRS)]
    out = []
    for path, tokens in files:
        if _in_dirs(root, path, TEST_DIRS):
            continue
        lines = path.read_text(encoding="utf-8", errors="replace").splitlines()
        if tokens is _CPP_TOKENS:
            dropped, _ = port_scan.left_out(lines)
            lines = ["" if d else line for line, d in zip(lines, dropped)]
        text = _without_comments("\n".join(lines), tokens)
        for m in BUILD_COMPARE_RE.finditer(text):
            out.append(f"{path.relative_to(root).as_posix()}:{text.count(chr(10), 0, m.end()) + 1}")
    return list(dict.fromkeys(out))


def check_build_compares(res: Result, source: Path) -> None:
    at = build_compares(source)
    if at:
        res.add("error", "build", "The mod compares with one exact game build",
                f"{_n(len(at), 'comparison')} with a build number such as \"1.0.0.1234\". The feature behind it goes off, "
                "or uses old values, on every other build. Let require() decide, ask cdal::build_supports() about one "
                "ID, read a changed offset from an offset ID, or ask cdal::check_contract() whether a function or a "
                "layout is the one your code was written for (docs/agents/PORTING.md, step 7).", at)


# ---------------------------------------------------------------- site packs (PF-173)

def find_packs(source: Path) -> list[Path]:
    """Every site pack folder below the source: a pack.json with a "pack" number."""
    out = []
    if source.is_dir():
        for p in sorted(source.rglob("pack.json")):
            parts = p.relative_to(source).parts[:-1]
            if p.parts[-3:-1] == ("db", "symbols"):  # the pack's signed addresses, which the tool writes
                continue
            if any(d.startswith(".") or d.lower() in mods.SKIP_DIRS for d in parts):
                continue
            try:
                text = p.read_text(encoding="utf-8", errors="replace")
            except OSError:
                continue
            try:
                doc = json.loads(text)
                ours = isinstance(doc, dict) and "pack" in doc
            except ValueError:
                ours = '"pack"' in text and '"sites"' in text  # a site pack with a typo: check_pack says where
            if ours:
                out.append(p.parent)
    return out


def check_pack(res: Result, folder: Path, newest, source: Path) -> dict | None:
    """Checks one site pack folder without the game. Returns {"sites", "signed"}, or None when it can't be read."""
    file = folder / "pack.json"
    at = [file.relative_to(source).as_posix()] if source.is_dir() and file.is_relative_to(source) else []
    try:
        spec = load_spec(file)
    except (PackError, OSError, ValueError, KeyError, TypeError, AttributeError) as e:
        why = f"{type(e).__name__}: {e}" if not isinstance(e, PackError) else str(e)
        res.add("error", "pack", "pack.json is not a valid site pack", why.replace(f"{file}: ", ""), at)
        return None
    what = f"Site pack {spec.name}"
    if not (folder / "db" / "symbols" / "pack.json").is_file():
        res.add("error", "pack", f"{what} is not signed",
                "Its addresses have no patterns yet, so CDAL can't find them. Run the pack tool on it "
                "(docs/guides/PACKS.md, step 3), and commit the pack's db folder.", at)
        return {"sites": len(spec.sites), "signed": 0}
    try:
        pdb = sourcedb.load(folder / "db")
        errors = sourcedb.validate(pdb, need_fallback=False)
    except (OSError, ValueError, KeyError, TypeError, AttributeError) as e:
        errors = [f"{type(e).__name__}: {e}"]
    if errors:
        res.add("error", "pack", f"{what} has errors in its db folder", _names(errors), at)
        return None
    live = {s.name: s for s in pdb.symbols if not s.retired}
    unsigned = [s.name for s in spec.sites if s.name not in live or not live[s.name].signatures]
    if unsigned:
        res.add("warning", "pack", f"{what}: {_n(len(unsigned), 'address')} without a pattern",
                f"CDAL can't find {_names(unsigned)} on another build. Sign the pack again "
                "(docs/guides/PACKS.md, step 3).", at)
    numbers = {"sites": len(spec.sites), "signed": len(spec.sites) - len(unsigned)}
    if newest is None:
        return numbers
    # A pack may name a build differently from CDAL, so builds are paired by the exe's own numbers.
    mine = next((b for b in pdb.builds
                 if (b.pe_timestamp, b.size_of_image) == (newest.pe_timestamp, newest.size_of_image)), None)
    if mine is None:
        res.add("warning", "pack", f"{what} has not been checked on {newest.build}",
                "CDAL still scans for its patterns when the game starts, but nobody has looked whether they are found "
                "there. Run the pack tool on that build and ship the new files (docs/guides/PACKS.md, step 6).", at)
        return numbers
    missing = [s.name for s in spec.sites if s.name in live and live[s.name].id not in mine.values]
    if missing and not any(s.id in mine.values for s in live.values()):
        res.add("warning", "pack", f"{what} fails completely on {newest.build}",
                f"None of its {len(spec.sites)} addresses were found there, so every feature that needs the pack is "
                "off. Follow docs/guides/PACKS.md, step 6.", at)
    elif missing:
        res.add("warning", "pack", f"{what}: {len(missing)} of {len(spec.sites)} addresses not found on {newest.build}",
                f"The features that need {_names(missing)} are off there. Follow docs/guides/PACKS.md, step 6.", at)
    return numbers


def check_packs(res: Result, source: Path, packs: list[Path], newest) -> dict | None:
    """Every pack's numbers together, or None when there is no pack or one can't be read."""
    numbers = [check_pack(res, p, newest, source) for p in packs]
    if not numbers or None in numbers:
        return None
    return {k: sum(n[k] for n in numbers) for k in ("sites", "signed")}


# ---------------------------------------------------------------- the enrollment

def source_features(db: SourceDB, source: Path) -> list[mods.Feature]:
    """The features `cdal enroll --source` would record."""
    manifest = _script_manifest(source)
    if manifest is None:
        return mods.scan_source(db, source)[0]
    ids = [*mods.read_script(manifest)["needs_ids"], *mods.scan_lua_runtime_ids(source, db.by_name())]
    return [mods.Feature("Script", list(dict.fromkeys(ids)), core=True)] if ids else []


def check_enrollment(res: Result, db: SourceDB, source: Path, key: str, newest, pack: dict | None) -> None:
    try:
        features = source_features(db, source)
    except (OSError, ValueError) as e:
        res.add("error", "enrollment", "script.json can't be read", str(e), ["script.json"])
        return
    mod = None
    if key:
        path = mods.mods_dir(db) / f"{key}.json"
        if not mods.KEY_RE.match(key) or not path.is_file():
            res.add("error", "enrollment", "No enrolled mod has this key",
                    f"There is no db/mods/{key}.json. The key is the file's name without .json, for example my-mod.")
            return
        mod = mods.from_doc(key, json.loads(path.read_text(encoding="utf-8")), path.name)
        used = {i for f in features for i in f.ids}
        listed = set(mod.ids())
        again = "Enroll the mod again after its release (docs/guides/ENROLL.md)."
        if not used and listed:
            res.add("notice", "enrollment", "The enrolled IDs could not be compared with the source",
                    "No require() call or list of CDAL IDs was found in it.")
        elif new := sorted(used - listed):
            res.add("warning", "enrollment", f"The enrollment misses {_n(len(new), 'ID')} the source uses",
                    f"{_names(new)}. A break in one of them on a game patch would not show in the mod's status. {again}")
        if used and (gone := sorted(listed - used)):
            res.add("warning", "enrollment", f"The enrollment lists {_n(len(gone), 'ID')} the source doesn't use",
                    f"{_names(gone)}. The mod's status can show a feature as off for no reason. {again}")
        if pack and not mod.site_pack:
            res.add("warning", "enrollment", "The enrollment doesn't say that the mod has a site pack", again)
        elif pack and mod.pack and {k: mod.pack.get(k) for k in pack} != pack:
            res.add("warning", "enrollment", "The enrollment has other numbers for the site pack",
                    f"Enrolled: {mod.pack.get('sites')} addresses, {mod.pack.get('signed')} with a pattern. Source: "
                    f"{pack['sites']} and {pack['signed']}. {again}")
    else:
        res.add("notice", "enrollment", "No enrolled mod was given",
                "Enroll the mod to have its status tracked after every game patch (docs/guides/ENROLL.md), then set "
                "its key to compare the two here.")
        mod = mods.Mod("source", "source", features=features)
    if newest is None or not mod.features:
        return
    st = mods.build_statuses(db, [mod], builds=[newest])[mod.key][newest.build]
    if st["off"]:
        res.add("warning", "enrollment",
                f"{len(st['off'])} of {_n(len(mod.features), 'feature')} off on {newest.build}",
                f"{mods.off_text(st)}." + (" The game changed what that code does: switch to the new IDs."
                                           if st.get("mod_update") else ""))


# ---------------------------------------------------------------- everything, and how it is shown

def check(db: SourceDB, source: Path, *, packs: list[Path] | None = None, enrolled: str = "",
          studio: str | None = None) -> Result:
    newest = newest_build(db)
    res = Result(build=newest.build if newest else "")
    if _script_manifest(source) is None and not mods._source_files(source):
        # A wrong folder must not look like a clean mod.
        res.add("error", "port", "No source to check", "There are no C or C++ files and no script.json in this folder.")
        return res
    check_port(res, db, source, studio)
    check_build_compares(res, source)
    numbers = check_packs(res, source, find_packs(source) if packs is None else packs, newest)
    check_enrollment(res, db, source, enrolled, newest, numbers)
    res.findings.sort(key=lambda f: LEVELS.index(f.level))
    return res


def headline(res: Result) -> str:
    n = [_n(res.count(level), level) for level in ("error", "warning") if res.count(level)]
    return " and ".join(n) if n else "nothing to fix"


def to_text(res: Result) -> str:
    out = [f"CDAL mod check: {headline(res)}. Newest game build CDAL has data for: {res.build or 'none'}."]
    for f in res.findings:
        out.append(f"{f.level.upper()} [{f.check}] {f.title}")
        out.append("  " + " ".join(f.text.split()))
        out += [f"  at {a}" for a in f.at[:PLACES_SHOWN]]
        if len(f.at) > PLACES_SHOWN:
            out.append(f"  and {_n(len(f.at) - PLACES_SHOWN, 'more place')}")
    return "\n".join(out) + "\n"


def to_json(res: Result) -> str:
    return json.dumps({"build": res.build, "verdict": res.verdict, "errors": res.count("error"),
                       "warnings": res.count("warning"), "findings": [asdict(f) for f in res.findings]},
                      indent=1, ensure_ascii=False) + "\n"


def to_summary(res: Result) -> str:
    """The run's summary page on GitHub."""
    words = {"error": "❌ Error", "warning": "⚠️ Warning", "notice": "ℹ️ Note"}
    out = ["## CDAL mod check", "", f"**{headline(res).capitalize()}.** Newest game build CDAL has data for: "
           f"{mdsafe.code(res.build) and '`' + mdsafe.code(res.build) + '`' or 'none'}.", ""]
    if res.findings:
        out += ["| | What | Details |", "|---|---|---|"]
        for f in res.findings:
            places = ", ".join(f"`{mdsafe.code(a)}`" for a in f.at[:PLACES_SHOWN])
            if len(f.at) > PLACES_SHOWN:
                places += f" and {len(f.at) - PLACES_SHOWN} more"
            out.append(f"| {words[f.level]} | {mdsafe.text(f.title)} | {mdsafe.text(f.text)}"
                       + (f"<br>{places}" if places else "") + " |")
        out.append("")
    if res.scan and len(res.scan.encode("utf-8")) <= REPORT_LIMIT:
        out += ["<details><summary>The port scan's report</summary>", "", res.scan, "", "</details>", ""]
    elif res.scan:
        out += ["The port scan's report is too long to show here. `cdal-studio scan <source>` writes it.", ""]
    return "\n".join(out)


def _escape(text: str, prop: bool = False) -> str:
    text = text.replace("%", "%25").replace("\r", "%0D").replace("\n", "%0A")
    return text.replace(":", "%3A").replace(",", "%2C") if prop else text


def to_annotations(res: Result, prefix: str = "") -> list[str]:
    """GitHub's ::error and ::warning lines, each at the finding's first place. `prefix` is the source folder's path
    in the repository, because GitHub wants paths from its root."""
    out = []
    for level in ("error", "warning"):
        for f in [f for f in res.findings if f.level == level][:ANNOTATIONS]:
            props = []
            if f.at:
                file, _, line = f.at[0].replace("\\", "/").rpartition(":")
                if not file or not line.isdigit():
                    file, line = f.at[0].replace("\\", "/"), ""
                props = [f"file={_escape(prefix + file, True)}"] + ([f"line={line}"] if line else [])
            more = f" ({_n(len(f.at) - 1, 'more place')} in the run's summary.)" if len(f.at) > 1 else ""
            props.append(f"title={_escape('CDAL: ' + f.title, True)}")
            out.append(f"::{level} {','.join(props)}::{_escape(f.text + more)}")
    return out


def write_github(res: Result, source: Path) -> None:
    """The report and its annotations on standard output, and the summary page in the file GitHub names."""
    base = source if source.is_dir() else source.parent
    root = Path(os.environ.get("GITHUB_WORKSPACE") or ".").resolve()
    rel = base.resolve().relative_to(root).as_posix() if base.resolve().is_relative_to(root) else "."
    # GitHub reads commands from the log. The report holds text from the mod's files, so commands are off around it.
    token = secrets.token_hex(16)
    print(f"::stop-commands::{token}\n{to_text(res)}::{token}::")
    print("\n".join(to_annotations(res, "" if rel == "." else rel + "/")))
    if summary := os.environ.get("GITHUB_STEP_SUMMARY"):
        with open(summary, "a", encoding="utf-8", newline="\n") as f:
            f.write(to_summary(res) + "\n")
