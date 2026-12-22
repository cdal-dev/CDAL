"""`cdal sync-main`: brings a pull request's branch up to date with main in one step.

The generated ID lists clash whenever two pull requests both add IDs, and the right answer is always to write them again
from `db/`. So this merges main, takes any version of a generated file that clashes, and runs `gen` and
`validate --check-generated` before it makes the merge commit. Clashes in files people write stay for a person.
"""

from __future__ import annotations

import os
import subprocess
import sys
from pathlib import Path
from typing import Callable

# What `gen` writes (cli._generated), as paths, because `db/` can't be read while it holds a clash. test_sync_main.py
# compares the two.
GENERATED = {
    "include/cdal/ids.hpp", "include/cdal/ids.h", "include/cdal/game.hpp",
    "docs/reference/ids.md", "docs/reference/ids.json", "docs/reference/builds.md", "docs/reference/mods.md",
    "docs/reference/mods.json", "docs/reference/credits.md", "docs/reference/game_types.md",
    "docs/reference/known-problems.txt", "bsx/lua/ids.lua", "bsx/lua/game_layouts.lua",
    "bsx/overlay/locale_tables.inc",
}


class SyncError(Exception):
    """The branch can't be brought up to date; the message says what to do."""


def _git(repo: Path, *args: str, check: bool = True) -> str:
    r = subprocess.run(["git", "-C", str(repo), *args], capture_output=True, text=True, encoding="utf-8", errors="replace")
    if check and r.returncode:
        raise SyncError(f"git {args[0]} failed: {(r.stderr or r.stdout).strip()}")
    return r.stdout


def _merging(repo: Path) -> bool:
    return bool(_git(repo, "rev-parse", "-q", "--verify", "MERGE_HEAD", check=False).strip())


def _unmerged(repo: Path) -> list[str]:
    return [f for f in _git(repo, "diff", "--name-only", "--diff-filter=U", "-z").split("\0") if f]


def _regenerate(repo: Path) -> None:
    env = {**os.environ, "PYTHONPATH": str(repo / "python"), "PYTHONUTF8": "1"}
    for args in (["gen"], ["validate", "--check-generated"]):
        r = subprocess.run([sys.executable, "-B", "-m", "cdal_tools", *args], cwd=repo, env=env,
                           capture_output=True, text=True, encoding="utf-8", errors="replace")
        if r.returncode:
            raise SyncError(f"`{' '.join(args)}` failed on the merged files. Fix this, `git add` the files, and run "
                            f"`sync-main` again:\n{(r.stdout + r.stderr).strip()}")


def sync(repo: Path, source: str = "origin/main", *, fetch: bool = True,
         regenerate: Callable[[Path], None] = _regenerate, log: Callable[[str], None] = print) -> bool:
    """Merges `source` into the current branch and writes the generated files again. Run again after a clash was
    fixed by hand, it finishes that merge. False when the branch already had everything."""
    resumed = _merging(repo)
    if not resumed:
        if _git(repo, "status", "--porcelain", "--untracked-files=no").strip():
            raise SyncError("There are uncommitted changes. Commit them first.")
        remote, _, branch = source.partition("/")
        if fetch and branch:
            _git(repo, "fetch", "--quiet", remote, branch)
        if _git(repo, "rev-list", "--count", f"HEAD..{source}").strip() == "0":
            log(f"Nothing to do: the branch already has everything in {source}.")
            return False
        _git(repo, "merge", "--no-commit", "--no-ff", source, check=False)
        if not _merging(repo):
            raise SyncError(f"git couldn't start the merge of {source}. Run `git merge {source}` to see why.")
    clashes = _unmerged(repo)
    for f in [f for f in clashes if f in GENERATED]:
        # Which side is taken doesn't matter: `gen` writes the file again below.
        _git(repo, "checkout", "--theirs", "--", f)
        _git(repo, "add", "--", f)
    if by_hand := [f for f in clashes if f not in GENERATED]:
        raise SyncError("These files clash and need a person:\n" + "".join(f"  {f}\n" for f in by_hand)
                        + "Fix them, `git add` them, and run `sync-main` again. `git merge --abort` goes back.")
    regenerate(repo)
    _git(repo, "add", "--", *[f for f in sorted(GENERATED) if (repo / f).exists()])
    _git(repo, "commit", "--quiet", "--no-verify", "-m", f"Merge {source.rpartition('/')[2]}")
    log(f"Merged {source}" + (f", and wrote {len(GENERATED & set(clashes))} clashing generated file(s) again"
                              if GENERATED & set(clashes) else "") + ". Push the branch.")
    return True
