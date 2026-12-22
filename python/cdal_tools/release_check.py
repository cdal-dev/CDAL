"""Checks the assembled release packages the way players and mod authors meet them.

The updater already in a player's game folder installs a new release. It can't be changed after it shipped, and
the ones before 0.10.1 refuse a whole release when a zip holds a file they don't know (PF-198). So the file
lists of released updaters are kept here, and release.yml checks the new zips against each of them.

Also checks the links between the Markdown files of the SDK folder, which holds only part of the repository.
"""
from __future__ import annotations

import re
import zipfile
from pathlib import Path, PurePosixPath
from urllib.parse import unquote

_CORE_EXT = {".cdal", ".lua", ".md", ".txt", ".cmd", ".ps1", ""}
_BSX_EXT = {".ini", ".md", ".txt", ".cmd", ".ps1", ""}
_BSX_FILES = {"BSX.asi", "BSX/plugins/BSX.Lua.dll", "BSX/plugins/BSX.Overlay.dll", "BSX/plugins/BSX.Overlay.dll.ini"}


def _core(name: str) -> bool:
    return name == "cdal.dll" or bool(re.fullmatch(r"CDAL/[^/]+", name)) and _ext(name) in _CORE_EXT


def _bsx(name: str) -> bool:
    return name in _BSX_FILES or bool(re.fullmatch(r"BSX/(scripts/|licenses/)?[^/]+", name)) and _ext(name) in _BSX_EXT


def _bsx_0_10_0(name: str) -> bool:
    return _bsx(name) or name in ("BSX/Approve_BSX_scripts.sh", "BSX/bsx-approve.py")


def _ext(name: str) -> str:
    return PurePosixPath(name).suffix.lower()


# What the updater of each release accepts, copied from Install-Release in its tools/update-data.ps1. Never change
# or remove an entry: players still have these. Add one only when Install-Release's lists change. Before 0.8.0 the
# updater knew no .cmd files or overlay, so those players install a release by hand once (QUICKSTART.md).
UPDATERS: dict[str, tuple] = {
    "0.8.0 to 0.9.2": (_core, _bsx),
    "0.10.0": (_core, _bsx_0_10_0),
}


def refused(names: list[str], bsx: bool) -> list[str]:
    """One line for each file in a zip that the updater of an earlier release refuses."""
    out = []
    for name in sorted(n.replace("\\", "/") for n in names if not n.endswith(("/", "\\"))):
        who = [v for v, rules in UPDATERS.items() if not rules[1 if bsx else 0](name)]
        if who:
            out.append(f"{name}: refused by the updater of CDAL {' and '.join(who)}")
    return out


def zip_names(path: Path) -> list[str]:
    with zipfile.ZipFile(path) as z:
        return z.namelist()


def dead_links(root: Path) -> list[str]:
    """Relative links in the folder's Markdown files that lead to no file."""
    root = Path(root).resolve()
    out = []
    for f in sorted(root.rglob("*.md")):
        text = re.sub(r"```.*?```", "", f.read_text(encoding="utf-8", errors="replace"), flags=re.S)
        text = re.sub(r"`[^`\n]*`", "", text)
        for target in re.findall(r"\]\(<?([^)\s>#]+)", text):
            if re.match(r"[a-z][a-z0-9+.-]*:", target, re.IGNORECASE) or not re.search(r"[./]", target):
                continue  # a web address, or code such as `table[2](rcx, 2)` in an ID description
            if not (f.parent / unquote(target)).exists():
                out.append(f"{f.relative_to(root).as_posix()} -> {target}")
    return sorted(set(out))


def problems(game: Path | None = None, bsx: Path | None = None, sdk: Path | None = None) -> list[str]:
    out = []
    if game:
        out += [f"{Path(game).name}: {p}" for p in refused(zip_names(game), bsx=False)]
    if bsx:
        out += [f"{Path(bsx).name}: {p}" for p in refused(zip_names(bsx), bsx=True)]
    if sdk:
        out += [f"dead link in the SDK: {p}" for p in dead_links(sdk)]
    return out
