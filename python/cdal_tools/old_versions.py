"""One small zip per known game version, for the "Older game versions" release (`cdal old-versions`).

Update CDAL.cmd and CDAL Companion take the zip for an older game from it, and players can download one by hand. The zips are compiled from the current database, never
copied from an old release, so a value corrected since then is right in them too.

The release has a tag of its own (TAG). It must not start with `data-`: Update CDAL.cmd and CDAL Companion take the
most recently published `data-*` release when they don't know a game version, so an old build published today would
reach players on a new one.
"""

from __future__ import annotations

import tempfile
import zipfile
from pathlib import Path

from . import sourcedb

TAG = "old-versions"
ZIP_TIME = (2020, 1, 1, 0, 0, 0)  # fixed, so the same data gives the same bytes and SHA-256
NOTICES = ("LICENSE", "THIRD_PARTY_NOTICES.md", "docs/reference/known-problems.txt")


def zip_name(build: str) -> str:
    return f"CDAL-data-{build}.zip"


def notes(db: sourcedb.SourceDB, source: str = "") -> str:
    """The release's text: how to install a zip, and which one belongs to which game version."""
    rows = []
    for b in sourcedb.newest_builds(db, None):
        rows.append(f"| {b.meta.get('game_version') or 'unknown'} | `{b.build}` | {b.meta.get('steam_build_id') or 'unknown'} "
                    f"| {len(b.values):,} | `{zip_name(b.build)}` |")
    made = f"\nMade from commit {source[:7]}.\n" if source else ""
    return f"""CDAL data for every game version CDAL knows, one zip each. This is for people who stay on an older game version. \
On an up-to-date game you don't need it: `Update CDAL.cmd` gets the right data by itself. From CDAL 0.11 it does that on \
an older game too, and CDAL Companion lets you choose a version under **Settings**.

By hand:

1. Find your version: right-click `CrimsonDesert.exe` in the game's `bin64` folder, **Properties**, **Details**, **File version**.
2. Download the zip with that number from **Assets** below.
3. Close the game and unzip it into `bin64`, next to `CrimsonDesert.exe`. Replace the files in `CDAL\\`.
4. `cdal.dll` isn't in these zips. If you don't have it, get it from the [latest CDAL release](https://github.com/cdal-dev/CDAL/releases/latest).

The oldest versions have fewer addresses. A mod switches off a feature when CDAL can't find its address.

| Game version | Executable | Steam build | Addresses | File |
|---|---|---|---:|---|
{chr(10).join(rows)}

The zips are made from CDAL's current database and replaced when it changes.
{made}"""


def write(db: sourcedb.SourceDB, repo: Path, out: Path, source: str = "") -> list[Path]:
    """Write every build's zip and `notes.md` into `out`. Returns the zips, newest game version first."""
    out.mkdir(parents=True, exist_ok=True)
    written = []
    with tempfile.TemporaryDirectory() as tmp:
        compiled = {p.name: p for p in sourcedb.compile_all(db, tmp)}
        shared = [compiled[f"cdal-{sourcedb.SIGNATURES_BUILD}.cdal"], *(repo / n for n in NOTICES)]
        for b in sourcedb.newest_builds(db, None):
            path = out / zip_name(b.build)
            with zipfile.ZipFile(path, "w", zipfile.ZIP_DEFLATED) as z:
                for f in sorted([compiled[f"cdal-{b.build}.cdal"], *shared], key=lambda f: f.name):
                    info = zipfile.ZipInfo(f"CDAL/{f.name}", ZIP_TIME)
                    info.compress_type = zipfile.ZIP_DEFLATED
                    info.external_attr = 0o644 << 16
                    z.writestr(info, f.read_bytes())
            written.append(path)
    (out / "notes.md").write_text(notes(db, source), encoding="utf-8", newline="\n")
    return written
