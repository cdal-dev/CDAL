"""Does a change need CI's native build? Answers for ci.yml's job on the maintainer's PC.

The Python tests always run. The MSVC build of cdal.dll, BSX, BSX Lua and BSX Overlay and their C++ tests take
about ten minutes on the runner, and most pull requests (the Nexus mod list, the status page, docs, database values)
change nothing they read. So the build is skipped when every changed file is one the native build and its tests can't
read. Anything else, a path this module doesn't know, or a base commit it can't find, means build.

Run from the repository root: python -m cdal_tools.ci_scope --base <commit>   (PYTHONPATH=python)
It prints why, and writes native=true|false to $GITHUB_OUTPUT when that is set.

With --match "<glob>;<glob>" it answers a narrower question for one job: did any changed file match one of the
patterns? It writes run=true|false; an unknown base means true. scripts.yml uses it so the report-tool and
update-tool jobs run only when their own files change."""

from __future__ import annotations

import argparse
import ast
import fnmatch
import os
import subprocess
import sys
from pathlib import Path

# cdal_tools modules the native tests run: CMake's fixture step (and the files it lists as DEPENDS), check_dump.py
# and BSX Lua's run_integration.py. Everything these import, at any depth, counts as native too.
NATIVE_ENTRY = ("fixture", "binfmt", "pack", "sourcedb", "pe", "pattern")

# Files the native build and its tests never read. db/ is safe: the C++ tests make their own synthetic database,
# and a change to db/symbols regenerates include/cdal/ids.hpp, which is native.
SAFE = ("docs/*", "db/*", "studio/*", "command-center/*", "python/tests/*", "tests/powershell/*", "*.md", "llms.txt", "LICENSE",
        "python/cdal_tools/site_locales/*",  # the status page's texts, read only by site.py
        "Cargo.toml", "Cargo.lock", "rust-toolchain.toml", "rustfmt.toml",
        ".github/actions/*", ".github/ISSUE_TEMPLATE/*", ".github/pull_request_template.md", ".github/copilot-instructions.md")
# Workflows other than ci.yml, and the maintainer's scripts directly in tools/ (its subfolders hold native tools).
SAFE_WORKFLOW = ".github/workflows/"
SAFE_TOOLS = (".ps1", ".cmd", ".txt")


def _imports(path: Path) -> set[str]:
    """cdal_tools modules one file imports, at any place in it (also inside functions)."""
    out: set[str] = set()
    for node in ast.walk(ast.parse(path.read_text(encoding="utf-8"), str(path))):
        if isinstance(node, ast.ImportFrom):
            if node.level == 1 or node.module == "cdal_tools" or (node.module or "").startswith("cdal_tools."):
                base = (node.module or "").removeprefix("cdal_tools").lstrip(".")
                if base:
                    out.add(base.split(".")[0])
                else:
                    out.update(a.name for a in node.names)  # from . import x / from cdal_tools import x
        elif isinstance(node, ast.Import):
            out.update(a.name.split(".")[1] for a in node.names if a.name.startswith("cdal_tools."))
    return out


def native_modules(package: Path) -> set[str]:
    """NATIVE_ENTRY and every cdal_tools module they import, directly or not, plus the package's __init__."""
    seen: set[str] = {"__init__"}
    todo = list(NATIVE_ENTRY)
    while todo:
        name = todo.pop()
        file = package / f"{name}.py"
        if name in seen or not file.is_file():
            continue
        seen.add(name)
        todo.extend(_imports(file))
    return seen


def needs_native(paths: list[str], package: Path) -> tuple[bool, list[str]]:
    """(True, the files that need it) when any path may change what the native build or its tests do."""
    native = native_modules(package)
    reasons = []
    for p in paths:
        p = p.replace("\\", "/")
        if p.startswith("python/cdal_tools/") and p.endswith(".py") and p.count("/") == 2:
            if Path(p).stem in native:
                reasons.append(p)
            continue
        if any(fnmatch.fnmatchcase(p, g) for g in SAFE):
            continue
        if p.startswith(SAFE_WORKFLOW) and p != ".github/workflows/ci.yml" and p.count("/") == 2:
            continue
        if p.startswith("tools/") and p.count("/") == 1 and p.endswith(SAFE_TOOLS):
            continue
        reasons.append(p)
    return bool(reasons), reasons


def _git(*args: str) -> subprocess.CompletedProcess:
    return subprocess.run(["git", *args], capture_output=True, text=True)


def changed_files(base: str) -> list[str] | None:
    """Files that differ between base and HEAD, fetching base if this shallow checkout lacks it. None: unknown."""
    if not base or set(base) == {"0"}:
        return None
    if _git("cat-file", "-e", f"{base}^{{commit}}").returncode:
        _git("fetch", "--no-tags", "--depth=1", "origin", base)
    r = _git("diff", "--name-only", base, "HEAD")
    return [line for line in r.stdout.splitlines() if line] if r.returncode == 0 else None


def main(argv: list[str] | None = None) -> int:
    ap = argparse.ArgumentParser(prog="python -m cdal_tools.ci_scope", description=__doc__.splitlines()[0])
    # nargs="?": Windows PowerShell drops an empty argument, so a manual run, which has no base, passes a bare --base.
    ap.add_argument("--base", nargs="?", default="", const="", help="commit to compare HEAD with; empty means build")
    ap.add_argument("--match", default="", help="';'-separated globs: report run=true when a changed file matches one")
    args = ap.parse_args(argv)
    files = changed_files(args.base)
    if args.match:
        globs = [g.strip() for g in args.match.split(";") if g.strip()]
        hits = None if files is None else [f for f in files if any(fnmatch.fnmatchcase(f, g) for g in globs)]
        run = hits is None or bool(hits)
        print(f"run: {'yes' if run else 'skipped'}")
        for line in (hits or [f"can't tell what changed since {args.base or '(no base)'}"] if run else
                     [f"{len(files)} changed file(s), none of {', '.join(globs)}"])[:20]:
            print(f"  {line}")
        if os.environ.get("GITHUB_OUTPUT"):
            with open(os.environ["GITHUB_OUTPUT"], "a", encoding="utf-8") as f:
                f.write(f"run={'true' if run else 'false'}\n")
        return 0
    if files is None:
        native, why = True, [f"can't tell what changed since {args.base or '(no base)'}"]
    else:
        native, why = needs_native(files, Path(__file__).parent)
        if not native:
            why = [f"{len(files)} changed file(s), none read by the native build"]
    print(f"native build: {'yes' if native else 'skipped'}")
    for line in why[:20]:
        print(f"  {line}")
    if os.environ.get("GITHUB_OUTPUT"):
        with open(os.environ["GITHUB_OUTPUT"], "a", encoding="utf-8") as f:
            f.write(f"native={'true' if native else 'false'}\n")
    return 0


if __name__ == "__main__":
    sys.exit(main())
