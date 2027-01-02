"""`cdal docs-check`: a pull request that changes code also changes the guides that describe it.

Four rules. The first two are checked on the files a pull request changes:

1. Code changed: the pull request adds a changelog entry, a file in `changes/` (or, in a release, a new version section
   in `CHANGELOG.md`; a line under `## Unreleased` there counts too).
2. Code in an area with its own guide changed (for example `pack.py` and docs/guides/PACKS.md): that guide,
   or the README, changes too.

3. No guide says that a game build is the "current", "latest" or "newest" one, or that "the game is on"
   a build. That sentence is true on the day it is written and wrong after the next game patch, with
   nothing to remind anyone. Link `docs/reference/builds.md` (which `gen` keeps up to date), and
   keep dated testing notes in `CDAL-dev`'s `bsx/STATUS.md`, the changelog, or `docs/pitfalls/`.
   This rule reads every tracked guide, not only the changed ones (`stale_claims`).

4. Each release section in `CHANGELOG.md` (including `## Unreleased`) has at most one top-level
   `- **Database...**` bullet: merge new database ID ranges into the existing `Database` entry with
   sub-bullets instead of listing separate `Database (...)` bullets (`duplicate_database_changelog_entries`).
   The entries in `changes/` must be readable for `cdal changelog --collect`, which keeps to this (`changes.problems`).

Data (`db/`), tests, lockfiles (`Cargo.lock`, `package-lock.json`) and generated files don't count as code:
patch-day, ID request and lockfile-only pull requests pass without guide changes. Pull requests opened by
`dependabot[bot]` skip rules 1 and 2 (rule 3 still runs). A pull request that really needs no change says
so in its description, with a reason, on a line of its own: `No changelog needed: <reason>` for rule 1,
`No guide change needed: <reason>` for rule 2.
"""

from __future__ import annotations

import fnmatch
import os
import re
import subprocess
from dataclasses import dataclass, field
from pathlib import Path

from . import changes

REPO = Path(__file__).resolve().parents[2]

GENERATED = ["include/cdal/ids.hpp", "include/cdal/ids.h", "include/cdal/game.hpp",
             "docs/reference/ids.md", "docs/reference/ids.json",
             "docs/reference/mods.md", "docs/reference/mods.json", "docs/reference/credits.md", "docs/reference/builds.md",
             "docs/reference/known-problems.txt", "bsx/lua/ids.lua",
             "bsx/lua/game_layouts.lua", "docs/reference/game_types.md",
             "studio/app/src/lib/bsx_api_catalog.ts"]
GUIDES = ["README.md", "CONTRIBUTING.md", "AGENTS.md", "CLAUDE.md", "llms.txt", "THIRD_PARTY_NOTICES.md",
          "LICENSE", "SECURITY.md", "ROADMAP.md", "docs/*.md", "docs/*/*.md", "docs/research/witnesses/*.tsv", "bsx/*.md",
          ".github/copilot-instructions.md", "command-center/README.md",
          ".github/pull_request_template.md"]
# Changes to these don't change what anyone does with CDAL, so they need no guide change.
EXEMPT = ["db/*", "tests/*", "python/tests/*", "python/cdal_tools/fixture.py", "bsx/tests/*",
          "docs/brand/*", ".gitignore", "Cargo.lock", "*/Cargo.lock", "package-lock.json", "*/package-lock.json"]
BOT_AUTHORS = {"dependabot[bot]"}

# Area -> the guides that describe it. Any one of them, or the README, satisfies rule 2.
AREAS: list[tuple[list[str], list[str]]] = [
    (["python/cdal_tools/pack.py", "tools/pack.ps1"], ["docs/guides/PACKS.md", "docs/reference/FORMAT.md"]),
    (["python/cdal_tools/pack_review.py"], ["docs/guides/PACK_REVIEWS.md", "docs/reference/FORMAT.md"]),
    (["python/cdal_tools/mods.py"], ["docs/guides/ENROLL.md", "docs/reference/ENROLLMENT.md", "docs/maintainers/MAINTAINING.md"]),
    (["python/cdal_tools/request.py", "tools/request-ids.ps1", "tools/collector/*"], ["docs/guides/REQUEST_IDS.md"]),
    (["python/cdal_tools/nexus.py", "python/cdal_tools/nexus_cli.py", "python/cdal_tools/mod_review.py",
      "python/cdal_tools/code_reviews.py", "python/cdal_tools/compat.py", "tools/nexus-mods.ps1",
      "tools/mod-lab.ps1", "tools/lab-world.ps1", "tools/lab-play.ps1"], ["docs/maintainers/NEXUS.md"]),
    (["python/cdal_tools/layouts.py"], ["docs/guides/GAME_TYPES.md", "docs/reference/FORMAT.md", "docs/maintainers/MAINTAINING.md"]),
    (["python/cdal_tools/mod_check.py", ".github/actions/mod-check/*"],
     ["docs/guides/MOD_CHECK.md", "docs/agents/MAINTAINER_NOTES.md"]),
    (["python/cdal_tools/port_scan.py"], ["docs/agents/PORTING.md", "AGENTS.md"]),
    (["python/cdal_tools/pattern.py", "python/cdal_tools/sourcedb.py", "python/cdal_tools/binfmt.py",
      "python/cdal_tools/headergen.py", "python/cdal_tools/catalog.py", "python/cdal_tools/rtti.py"],
     ["docs/reference/FORMAT.md", "docs/maintainers/MAINTAINING.md", "docs/agents/API.md", "docs/agents/PORTING.md"]),
    (["tools/cdal-diagnostics.ps1", "tools/Collect report.cmd"], ["docs/guides/REPORTING.md"]),
    (["python/cdal_tools/cli.py", "python/cdal_tools/publish.py", "python/cdal_tools/audit.py",
      "python/cdal_tools/match.py", "python/cdal_tools/suggest.py", "python/cdal_tools/idcheck.py",
      "python/cdal_tools/layout.py", "python/cdal_tools/scan.py", "python/cdal_tools/ci_scope.py",
      "python/cdal_tools/ci_tested.py",
      "python/cdal_tools/pitfalls.py", "tools/id-check.ps1", "tools/backup-cdal.ps1"],
     ["docs/maintainers/MAINTAINING.md", "docs/agents/MAINTAINER_NOTES.md"]),
    (["python/cdal_tools/loader_fields.py"], ["docs/agents/ID_FINDING.md", "docs/maintainers/MAINTAINING.md"]),
    (["python/cdal_tools/bsx_events.py"], ["docs/maintainers/MAINTAINING.md", "docs/agents/MAINTAINER_NOTES.md",
                                           "bsx/README.md"]),
    (["python/cdal_tools/delivery.py"], ["docs/maintainers/MAINTAINING.md", "docs/maintainers/STATUS_SITE.md"]),
    (["tools/update-data.ps1", "tools/Update CDAL.cmd", "tools/Keep CDAL updated.cmd", "tools/Uninstall CDAL.cmd"], ["docs/guides/QUICKSTART.md", "docs/maintainers/MAINTAINING.md"]),
    (["tools/patch-day.ps1", "tools/patch-watch.ps1", "tools/import-report.ps1", "tools/setup-patch-pc.ps1",
      "tools/auto-repair-ai.ps1", "tools/auto-repair-ai.py", "tools/patch-status.ps1", "tools/patch-progress.pyw",
      "tools/game-slot.ps1", "python/cdal_tools/patch_day.py", "python/cdal_tools/patch_delivery.py",
      "python/cdal_tools/patch_preview.py", "python/cdal_tools/repair.py",
      "tools/resolver/*", "tools/dumper/*"], ["docs/maintainers/MAINTAINING.md"]),
    (["tools/ghidra/*", "python/cdal_tools/ghidra_compare.py"], ["docs/maintainers/GHIDRA.md"]),
    (["tools/probe/*"], ["docs/guides/MOD_AUTHORS.md", "docs/maintainers/MAINTAINING.md"]),
    (["tools/clashlab/*"], ["docs/maintainers/MAINTAINING.md"]),
    ([".github/workflows/*"], ["docs/maintainers/MAINTAINING.md", "CONTRIBUTING.md"]),
    ([".github/ISSUE_TEMPLATE/*"], ["docs/guides/REPORTING.md", "docs/guides/REQUEST_IDS.md", "docs/guides/ENROLL.md",
                                    "docs/guides/MOD_AUTHORS.md", "CONTRIBUTING.md"]),
    (["include/cdal/*", "src/*"], ["docs/agents/API.md", "docs/agents/PORTING.md", "docs/guides/MOD_AUTHORS.md",
                                   "docs/guides/PACKS.md", "docs/guides/QUICKSTART.md", "docs/reference/FORMAT.md"]),
    (["examples/*"], ["docs/guides/MOD_AUTHORS.md", "docs/guides/QUICKSTART.md", "docs/agents/PORTING.md"]),
    (["bsx/*"], ["bsx/README.md", "ROADMAP.md"]),
    (["studio/*", "Cargo.toml", "rust-toolchain.toml"], ["docs/guides/STUDIO.md"]),
    (["command-center/*"], ["command-center/README.md"]),
    (["python/cdal_tools/i18n.py", "python/cdal_tools/site_locales/*", "studio/locales/*"],
     ["docs/maintainers/TRANSLATING.md"]),
    (["python/cdal_tools/site.py", "python/cdal_tools/site_hub.py",
      "python/cdal_tools/site_cookbook.py", "python/cdal_tools/site_docs.py"],
     ["docs/maintainers/STATUS_SITE.md", "docs/maintainers/TRANSLATING.md"]),
]

# The reason must be the author's own words, on the same line: the template's "<reason>" placeholder
# doesn't count, and neither does the next line of the description.
NO_CHANGELOG = re.compile(r"^[ \t]*(?:[-*][ \t]*)?no changelog needed:[ \t]*(?!<reason>)([^<\s][^\n]*)$",
                          re.IGNORECASE | re.MULTILINE)
NO_GUIDE = re.compile(r"^[ \t]*(?:[-*][ \t]*)?no guide change needed:[ \t]*(?!<reason>)([^<\s][^\n]*)$",
                      re.IGNORECASE | re.MULTILINE)


def _match(path: str, patterns: list[str]) -> bool:
    # fnmatch's * crosses "/", so "tools/collector/*" also covers files in subfolders.
    return any(fnmatch.fnmatchcase(path, p) for p in patterns)


def classify(path: str) -> str:
    """'generated', 'guide', 'exempt' or 'code'."""
    if path in GENERATED:
        return "generated"
    if path == "CHANGELOG.md" or path.startswith(f"{changes.FOLDER}/") or _match(path, GUIDES):
        return "guide"
    if _match(path, EXEMPT):
        return "exempt"
    return "code"


@dataclass
class Result:
    errors: list[str] = field(default_factory=list)
    notes: list[str] = field(default_factory=list)


def check(files: list[str], changelog_entry: bool, body: str = "", author: str = "") -> Result:
    """Checks one pull request: the files it changes, whether it adds a changelog entry (a file in changes/, or a
    line in CHANGELOG's Unreleased section), and its description (for the explicit "no change needed" lines)."""
    r = Result()
    code = [f for f in files if classify(f) == "code"]
    guides = {f for f in files if classify(f) == "guide" and f != "CHANGELOG.md"}
    if not code:
        r.notes.append("No code changed (only guides, data, tests or generated files): nothing to check.")
        return r
    if author.strip().lower() in BOT_AUTHORS:
        r.notes.append(f"Automated dependency pull request ({author.strip()}): changelog and guide checks skipped.")
        return r

    skip = NO_CHANGELOG.search(body or "")
    if changelog_entry:
        r.notes.append("Changelog: has a new entry.")
    elif skip:
        r.notes.append(f"Changelog: no entry, because: {skip.group(1).strip()}")
    else:
        r.errors.append("Code changed but the pull request has no changelog entry. Add a file changes/<topic>.md that "
                        "says what changed for players, mod authors or the maintainer (CONTRIBUTING.md, \"The changelog "
                        "entry\"; it moves into CHANGELOG.md by itself after the merge), or put a line "
                        "'No changelog needed: <reason>' in the pull request description.")

    skip = NO_GUIDE.search(body or "")
    for patterns, wanted in AREAS:
        hit = [f for f in code if _match(f, patterns)]
        if not hit:
            continue
        if guides & set(wanted + ["README.md"]):
            r.notes.append(f"{', '.join(hit)}: guide updated ({', '.join(sorted(guides & set(wanted + ['README.md'])))}).")
        elif skip:
            r.notes.append(f"{', '.join(hit)}: no guide change, because: {skip.group(1).strip()}")
        else:
            r.errors.append(f"{', '.join(hit)} changed, but none of the guides that describe it did: "
                            f"{', '.join(wanted + ['README.md'])}. Update the one that covers the change, or put a "
                            f"line 'No guide change needed: <reason>' in the pull request description.")
    return r


# Rule 3. History (CHANGELOG, pitfalls, research notes, trace logs) and generated pages are left out:
# there a build named as the current one is a dated record, not a claim about today.
CLAIM_SKIP = ["CHANGELOG.md", "changes/*", "docs/pitfalls/*", "docs/research/*", "docs/reference/*", "docs/brand/*",
              "bsx/examples/*/TRACE.md", "*/CHANGELOG.md"]
BUILD = r"(?:1\.0\.0\.\d{4}|2\.\d\d(?:\.\d\d)?)"
CLAIMS = [
    re.compile(rf"\b(?:current|latest|newest)\b[^.\n`]{{0,30}}?\b{BUILD}\b", re.IGNORECASE),
    re.compile(rf"\bgame (?:is|was) (?:now )?on (?:build |game |version )?{BUILD}\b", re.IGNORECASE),
    re.compile(rf"\b{BUILD}\b,? (?:is|as) the (?:current|latest|newest)\b", re.IGNORECASE),
]


def stale_claims(files: list[str] | None = None) -> list[str]:
    """Rule 3: lines in tracked guides that name a game build as the current one. Inline code and code
    blocks are ignored (`--latest-game-version 1.0.0.3663` is an example, not a claim)."""
    if files is None:
        files = _git("ls-files", "*.md", "*.txt").splitlines()
    found = []
    for path in files:
        if _match(path, CLAIM_SKIP) or not (REPO / path).is_file():
            continue
        text = re.sub(r"```.*?```", lambda m: "\n" * m.group(0).count("\n"),
                      (REPO / path).read_text(encoding="utf-8", errors="replace"), flags=re.DOTALL)
        for n, line in enumerate(text.splitlines(), 1):
            plain = re.sub(r"`[^`\n]*`", "``", line)
            for claim in CLAIMS:
                m = claim.search(plain)
                if m:
                    found.append(f"{path}:{n}: \"{m.group(0)}\"")
                    break
    return found


_CHANGELOG_DATABASE_BULLET = re.compile(r"^[-*] (?:\*\*)?Database\b", re.IGNORECASE)


def duplicate_database_changelog_entries(text: str | None = None) -> list[str]:
    """Rule 4: each release section (`## ...`) in CHANGELOG.md may have at most one top-level
    `- **Database...**` bullet so database ID ranges stay merged under a single entry."""
    if text is None:
        p = REPO / "CHANGELOG.md"
        if not p.is_file():
            return []
        text = p.read_text(encoding="utf-8", errors="replace")
    section = ""
    hits: dict[str, list[int]] = {}
    for n, line in enumerate(text.splitlines(), 1):
        if line.startswith("## "):
            section = line.strip()
            continue
        if section and _CHANGELOG_DATABASE_BULLET.match(line):
            hits.setdefault(section, []).append(n)
    out = []
    for sec, lines in hits.items():
        if len(lines) > 1:
            joined = ", ".join(str(x) for x in lines)
            out.append(f"CHANGELOG.md:{lines[1]}: section '{sec}' has {len(lines)} separate top-level "
                       f"'Database' bullets (lines {joined}); merge them into one '- **Database (...)**' "
                       "entry with sub-bullets.")
    return out


def _git(*args: str) -> str:
    return subprocess.run(["git", *args], cwd=REPO, capture_output=True, text=True, encoding="utf-8",
                          check=True).stdout


def changed_files(base: str, head: str) -> list[str]:
    return [f for f in _git("diff", "--name-only", "--no-renames", f"{base}...{head}").splitlines() if f]


def unreleased_lines(changelog: str) -> range:
    """1-based line numbers of the Unreleased section's body."""
    lines = changelog.splitlines()
    start = next((i for i, l in enumerate(lines, 1) if l.strip().lower() == "## unreleased"), None)
    if start is None:
        return range(0)
    end = next((i for i, l in enumerate(lines, 1) if i > start and l.startswith("## ")), len(lines) + 1)
    return range(start + 1, end)


def added_lines(diff: str) -> list[int]:
    """New-side line numbers of the added, non-empty lines of a unified diff of one file."""
    out, n = [], 0
    for line in diff.splitlines():
        m = re.match(r"^@@ -\d+(?:,\d+)? \+(\d+)(?:,\d+)? @@", line)
        if m:
            n = int(m.group(1))
            continue
        if line.startswith("+++") or line.startswith("---"):
            continue
        if line.startswith("+"):
            if line[1:].strip():
                out.append(n)
            n += 1
        elif not line.startswith("-"):
            n += 1
    return out


def has_changelog_entry(base: str, head: str) -> bool:
    for f in changed_files(base, head):
        if changes.is_entry(f) and added_lines(_git("diff", "-U0", f"{base}...{head}", "--", f)):
            return True
    try:
        text = _git("show", f"{head}:CHANGELOG.md")
    except subprocess.CalledProcessError:
        return False
    section = unreleased_lines(text)
    diff = _git("diff", "-U0", f"{base}...{head}", "--", "CHANGELOG.md")
    # A release: Unreleased became a new version section, the newest one in the file.
    newest = re.search(r"^## (\d+\.\d+\.\d+)\s*$", text, re.MULTILINE)
    if newest and re.search(rf"^\+## {re.escape(newest.group(1))}\s*$", diff, re.MULTILINE):
        return True
    return any(n in section for n in added_lines(diff))


def run(base: str, head: str, body: str, author: str = "") -> int:
    files = changed_files(base, head)
    r = check(files, has_changelog_entry(base, head), body, author)
    claims = stale_claims()
    for c in claims:
        r.errors.append(f"{c} names a game build as the current one, which goes stale at the next game patch. "
                        "Link docs/reference/builds.md, and keep dated test notes in CHANGELOG.md, "
                        "docs/pitfalls/, or CDAL-dev's bsx/STATUS.md.")
    if not claims:
        r.notes.append("No guide names a game build as the current one.")
    dup_db = duplicate_database_changelog_entries()
    r.errors.extend(dup_db)
    if not dup_db:
        r.notes.append("CHANGELOG.md keeps at most one top-level Database bullet per release section.")
    r.errors.extend(changes.problems(REPO))
    gha = os.environ.get("GITHUB_ACTIONS") == "true"
    for n in r.notes:
        print(f"ok    {n}")
    for e in r.errors:
        print(f"::error::{e}" if gha else f"FAIL  {e}")
    summary = os.environ.get("GITHUB_STEP_SUMMARY")
    if summary:
        with open(summary, "a", encoding="utf-8") as f:
            f.write("## Guides\n\n")
            f.writelines(f"- :x: {e}\n" for e in r.errors)
            f.writelines(f"- {n}\n" for n in r.notes)
    if not r.errors:
        print("Guides and changelog are in step with the code.")
    return 1 if r.errors else 0
