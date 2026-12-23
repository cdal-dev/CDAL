"""`cdal publish`: copy finished commits on `main` to the clean repository that authors and players see.

The work repository holds everything: the full history, pull requests, branches and build logs. The clean
repository holds one line of commits on `main` and nothing else. This module is the only thing that writes
commits there:

  * `start` makes the clean repository's first commit: today's files, no parent, no history.
  * `sync` copies each commit that `main` gained since, one for one: the same files, author, date and message.
    A commit that changes only left-out paths (EXCLUDE) isn't copied at all, one that changes only BATCHED
    paths at most once a day, and CHANGELOG.md is copied without its "For maintainers" sections.
  * `sha_for` says which clean commit holds the files of a work commit (for a release tag).

Which work commit the clean repository is at is not stored anywhere: it is the newest commit on `main` whose
files equal the clean repository's newest commit. So a copy can be repeated or resumed, and nothing in a
commit message points back at the work repository.

Guards, before anything is pushed:
  * the author must use a GitHub noreply address;
  * Claude co-author and session lines are removed from the message, and the "(#123)" pull request number
    is removed from its title (the number means another issue in the clean repository);
  * a word from the private list (given through an environment variable, never stored) in a message, a
    file name or an added line stops the copy.
A refused commit stops the whole run; the clean repository is pushed once, at the end, or not at all.
"""

from __future__ import annotations

import base64
import json
import os
import re
import shutil
import subprocess
import tempfile
import time
from dataclasses import dataclass, field
from datetime import datetime, timedelta
from pathlib import Path
from typing import Callable, Iterator

from . import changes

# Paths left out of the copy, relative to the repository root ("folder/" or a file). Empty: copy everything.
# Only the maintainer's own automation: what runs on his PCs or in the work repository's Actions, plus the Nexus
# scan's records, settings and docs, and internal BSX QA status/coverage/trace/contract docs. Players, testers and
# mod authors have no use for them, so they would only be noise there. Everything they run, build or read stays,
# and so do the tests and the public docs. MAINTAINING.md, "The two repositories", lists these for readers.
EXCLUDE: tuple[str, ...] = (
    "tools/ghidra/",                             # Ghidra and REA in WSL for research and patch-day Version Tracking
    "command-center/",                           # the Command Center: the maintainer's control app for his PCs
    "tools/backup-cdal.ps1",                     # the automation host's daily backup
    "tools/mod-watch.ps1",                       # the mod watch (Nexus checks, patch reports, AI review)
    "tools/nexus-mods.ps1",                      # the Nexus mod library download and scan
    "tools/mod-lab.ps1",                         # running Nexus mods in the game, unattended
    "tools/patch-watch.ps1",                     # the scheduled task that starts patch day
    "tools/patch-status.ps1",                    # patch day's status for the status page and the Discord bot
    "tools/setup-patch-pc.ps1",                  # setting up a spare PC for patch day
    "tools/auto-repair-ai.ps1",                  # patch day's unattended AI repairs of the repair queue
    "tools/auto-repair-ai.py",                   # the same, the runner itself
    ".github/workflows/publish.yml",             # this copy
    ".github/workflows/release-mirror.yml",      # copies clean releases back to the work repository
    ".github/workflows/release.yml",             # builds releases into the clean repository
    ".github/workflows/data-release.yml",        # the same for data releases
    ".github/workflows/old-versions.yml",        # the same for the older game versions
    ".github/workflows/steam-watch.yml",         # watches Steam for game updates
    ".github/workflows/site.yml",                # publishes the mod status page
    ".github/workflows/public-issue-labels.yml", # labels the clean repository's issues from the work repository
    ".github/workflows/issue-labels.yml",        # labels the work repository's own issues
    ".github/workflows/enroll-intake.yml",       # turns the clean repository's enroll issues into pull requests
    "tools/research/",                           # internal offline research helper scripts
    "tools/bsx-lab.ps1",                         # automated BSX lab runner
    "tools/lab-world.ps1",                       # automated in-world lab harness
    "tools/lab-play.ps1",                        # automated fast-travel/menu-quit runner
    "tools/lab-play/",                           # reference screenshots for lab-play.ps1
    "db/compat-opt-out.json",                    # the mod scan's settings
    "db/status-exclusions.json",                 # the mod status page's settings
    "docs/maintainers/NEXUS.md",                 # internal Nexus scan and lab procedures
    "bsx/STATUS.md",                             # internal BSX in-game QA ledger and playtest runbook
    "bsx/lua/COVERAGE.md",                       # internal Nexus-mod Lua parity matrix and lua-bytes log
    "bsx/lua/recipes/",                          # internal per-mod Lua rule port recipes
    "bsx/examples/bsx_selftest/TRACE.md",        # internal self-test trace checklist
    "bsx/overlay/TRACE.md",                      # internal overlay crash and input trace diary
    "bsx/lua/READS_CONTRACT.md",                 # internal offline read-layout research contract
    "bsx/lua/CHANGES_CONTRACT.md",               # internal offline change-command research contract
    "bsx/STAT_CHANGE.md",                        # internal STAT_CHANGE caller/wrapper research
    "bsx/STAT_CHANGE_CALLERS.tsv",               # internal STAT_CHANGE caller witness table
    "bsx/STAT_CHANGE_WRAPPERS.tsv",              # internal STAT_CHANGE wrapper witness table
    "python/cdal_tools/nexus.py",                # Nexus Mods API client, archive download and scan
    "python/cdal_tools/nexus_cli.py",            # `cdal nexus` subcommands (work repository only)
    "python/cdal_tools/mod_review.py",           # mod watch settings and AI review of new mods
    "python/cdal_tools/code_reviews.py",         # mod watch AI code reviews
    "python/tests/test_nexus.py",                # tests for nexus.py and `cdal nexus`
    "python/tests/test_mod_review.py",           # tests for mod_review.py
    "python/tests/test_code_reviews.py",         # tests for code_reviews.py
    "db/compat/",                                # scan records of other people's Nexus mods
    "db/compat-code-reviews.json",               # reviews of those mods
    "db/compat-site-reviews.json",
    "db/nexus-patch.json",                       # patch day's results for those mods
    "prototypes/",                               # private test plugins (Traveling Party)
)

# Every leave-out list used before EXCLUDE, newest first. The copy finds where the clean repository is by
# comparing files, so after the list changes it must still recognise commits copied with an older list.
# Add the old list here whenever EXCLUDE changes; never remove an entry.
EXCLUDE_BEFORE: tuple[tuple[str, ...], ...] = (
    (  # until the older game versions workflow was left out
        "tools/ghidra/",
        "command-center/",
        "tools/backup-cdal.ps1",
        "tools/mod-watch.ps1",
        "tools/nexus-mods.ps1",
        "tools/mod-lab.ps1",
        "tools/patch-watch.ps1",
        "tools/patch-status.ps1",
        "tools/setup-patch-pc.ps1",
        "tools/auto-repair-ai.ps1",
        "tools/auto-repair-ai.py",
        ".github/workflows/publish.yml",
        ".github/workflows/release-mirror.yml",
        ".github/workflows/release.yml",
        ".github/workflows/data-release.yml",
        ".github/workflows/steam-watch.yml",
        ".github/workflows/site.yml",
        ".github/workflows/public-issue-labels.yml",
        ".github/workflows/issue-labels.yml",
        ".github/workflows/enroll-intake.yml",
        "tools/research/",
        "tools/bsx-lab.ps1",
        "tools/lab-world.ps1",
        "tools/lab-play.ps1",
        "tools/lab-play/",
        "db/compat-opt-out.json",
        "db/status-exclusions.json",
        "docs/maintainers/NEXUS.md",
        "bsx/STATUS.md",
        "bsx/lua/COVERAGE.md",
        "bsx/lua/recipes/",
        "bsx/examples/bsx_selftest/TRACE.md",
        "bsx/overlay/TRACE.md",
        "bsx/lua/READS_CONTRACT.md",
        "bsx/lua/CHANGES_CONTRACT.md",
        "bsx/STAT_CHANGE.md",
        "bsx/STAT_CHANGE_CALLERS.tsv",
        "bsx/STAT_CHANGE_WRAPPERS.tsv",
        "python/cdal_tools/nexus.py",
        "python/cdal_tools/nexus_cli.py",
        "python/cdal_tools/mod_review.py",
        "python/cdal_tools/code_reviews.py",
        "python/tests/test_nexus.py",
        "python/tests/test_mod_review.py",
        "python/tests/test_code_reviews.py",
        "db/compat/",
        "db/compat-code-reviews.json",
        "db/compat-site-reviews.json",
        "db/nexus-patch.json",
        "prototypes/",
    ),
    (  # until the private test plugins were left out
        "tools/ghidra/",
        "command-center/",
        "tools/backup-cdal.ps1",
        "tools/mod-watch.ps1",
        "tools/nexus-mods.ps1",
        "tools/mod-lab.ps1",
        "tools/patch-watch.ps1",
        "tools/patch-status.ps1",
        "tools/setup-patch-pc.ps1",
        "tools/auto-repair-ai.ps1",
        "tools/auto-repair-ai.py",
        ".github/workflows/publish.yml",
        ".github/workflows/release-mirror.yml",
        ".github/workflows/release.yml",
        ".github/workflows/data-release.yml",
        ".github/workflows/steam-watch.yml",
        ".github/workflows/site.yml",
        ".github/workflows/public-issue-labels.yml",
        ".github/workflows/issue-labels.yml",
        ".github/workflows/enroll-intake.yml",
        "tools/research/",
        "tools/bsx-lab.ps1",
        "tools/lab-world.ps1",
        "tools/lab-play.ps1",
        "tools/lab-play/",
        "db/compat-opt-out.json",
        "db/status-exclusions.json",
        "docs/maintainers/NEXUS.md",
        "bsx/STATUS.md",
        "bsx/lua/COVERAGE.md",
        "bsx/lua/recipes/",
        "bsx/examples/bsx_selftest/TRACE.md",
        "bsx/overlay/TRACE.md",
        "bsx/lua/READS_CONTRACT.md",
        "bsx/lua/CHANGES_CONTRACT.md",
        "bsx/STAT_CHANGE.md",
        "bsx/STAT_CHANGE_CALLERS.tsv",
        "bsx/STAT_CHANGE_WRAPPERS.tsv",
        "python/cdal_tools/nexus.py",
        "python/cdal_tools/nexus_cli.py",
        "python/cdal_tools/mod_review.py",
        "python/cdal_tools/code_reviews.py",
        "python/tests/test_nexus.py",
        "python/tests/test_mod_review.py",
        "python/tests/test_code_reviews.py",
        "db/compat/",
        "db/compat-code-reviews.json",
        "db/compat-site-reviews.json",
        "db/nexus-patch.json",
    ),
    (  # until the Nexus scan records were left out
        "tools/ghidra/",
        "command-center/",
        "tools/backup-cdal.ps1",
        "tools/mod-watch.ps1",
        "tools/nexus-mods.ps1",
        "tools/mod-lab.ps1",
        "tools/patch-watch.ps1",
        "tools/patch-status.ps1",
        "tools/setup-patch-pc.ps1",
        "tools/auto-repair-ai.ps1",
        "tools/auto-repair-ai.py",
        ".github/workflows/publish.yml",
        ".github/workflows/release-mirror.yml",
        ".github/workflows/release.yml",
        ".github/workflows/data-release.yml",
        ".github/workflows/steam-watch.yml",
        ".github/workflows/site.yml",
        ".github/workflows/public-issue-labels.yml",
        ".github/workflows/issue-labels.yml",
        ".github/workflows/enroll-intake.yml",
        "tools/research/",
        "tools/bsx-lab.ps1",
        "tools/lab-world.ps1",
        "tools/lab-play.ps1",
        "tools/lab-play/",
        "db/compat-opt-out.json",
        "db/status-exclusions.json",
        "docs/maintainers/NEXUS.md",
        "bsx/STATUS.md",
        "bsx/lua/COVERAGE.md",
        "bsx/lua/recipes/",
        "bsx/examples/bsx_selftest/TRACE.md",
        "bsx/overlay/TRACE.md",
        "bsx/lua/READS_CONTRACT.md",
        "bsx/lua/CHANGES_CONTRACT.md",
        "bsx/STAT_CHANGE.md",
        "bsx/STAT_CHANGE_CALLERS.tsv",
        "bsx/STAT_CHANGE_WRAPPERS.tsv",
        "python/cdal_tools/nexus.py",
        "python/cdal_tools/nexus_cli.py",
        "python/cdal_tools/mod_review.py",
        "python/cdal_tools/code_reviews.py",
        "python/tests/test_nexus.py",
        "python/tests/test_mod_review.py",
        "python/tests/test_code_reviews.py",
    ),
    (  # until Nexus mod-scanning and AI mod-review Python modules/tests were left out
        "tools/ghidra/",
        "command-center/",
        "tools/backup-cdal.ps1",
        "tools/mod-watch.ps1",
        "tools/nexus-mods.ps1",
        "tools/mod-lab.ps1",
        "tools/patch-watch.ps1",
        "tools/patch-status.ps1",
        "tools/setup-patch-pc.ps1",
        "tools/auto-repair-ai.ps1",
        "tools/auto-repair-ai.py",
        ".github/workflows/publish.yml",
        ".github/workflows/release-mirror.yml",
        ".github/workflows/release.yml",
        ".github/workflows/data-release.yml",
        ".github/workflows/steam-watch.yml",
        ".github/workflows/site.yml",
        ".github/workflows/public-issue-labels.yml",
        ".github/workflows/issue-labels.yml",
        ".github/workflows/enroll-intake.yml",
        "tools/research/",
        "tools/bsx-lab.ps1",
        "tools/lab-world.ps1",
        "tools/lab-play.ps1",
        "tools/lab-play/",
        "db/compat-opt-out.json",
        "db/status-exclusions.json",
        "docs/maintainers/NEXUS.md",
        "bsx/STATUS.md",
        "bsx/lua/COVERAGE.md",
        "bsx/lua/recipes/",
        "bsx/examples/bsx_selftest/TRACE.md",
        "bsx/overlay/TRACE.md",
        "bsx/lua/READS_CONTRACT.md",
        "bsx/lua/CHANGES_CONTRACT.md",
        "bsx/STAT_CHANGE.md",
        "bsx/STAT_CHANGE_CALLERS.tsv",
        "bsx/STAT_CHANGE_WRAPPERS.tsv",
    ),
    (  # until internal BSX status/coverage/trace/contract docs were left out
        "tools/ghidra/",
        "command-center/",
        "tools/backup-cdal.ps1",
        "tools/mod-watch.ps1",
        "tools/nexus-mods.ps1",
        "tools/mod-lab.ps1",
        "tools/patch-watch.ps1",
        "tools/patch-status.ps1",
        "tools/setup-patch-pc.ps1",
        "tools/auto-repair-ai.ps1",
        "tools/auto-repair-ai.py",
        ".github/workflows/publish.yml",
        ".github/workflows/release-mirror.yml",
        ".github/workflows/release.yml",
        ".github/workflows/data-release.yml",
        ".github/workflows/steam-watch.yml",
        ".github/workflows/site.yml",
        ".github/workflows/public-issue-labels.yml",
        ".github/workflows/issue-labels.yml",
        ".github/workflows/enroll-intake.yml",
        "tools/research/",
        "tools/bsx-lab.ps1",
        "tools/lab-world.ps1",
        "tools/lab-play.ps1",
        "tools/lab-play/",
        "db/compat-opt-out.json",
        "db/status-exclusions.json",
        "docs/maintainers/NEXUS.md",
    ),
    (  # until docs/maintainers/NEXUS.md and db/status-exclusions.json were left out
        "tools/ghidra/",
        "command-center/",
        "tools/backup-cdal.ps1",
        "tools/mod-watch.ps1",
        "tools/nexus-mods.ps1",
        "tools/mod-lab.ps1",
        "tools/patch-watch.ps1",
        "tools/patch-status.ps1",
        "tools/setup-patch-pc.ps1",
        "tools/auto-repair-ai.ps1",
        "tools/auto-repair-ai.py",
        ".github/workflows/publish.yml",
        ".github/workflows/release-mirror.yml",
        ".github/workflows/release.yml",
        ".github/workflows/data-release.yml",
        ".github/workflows/steam-watch.yml",
        ".github/workflows/site.yml",
        ".github/workflows/public-issue-labels.yml",
        ".github/workflows/issue-labels.yml",
        ".github/workflows/enroll-intake.yml",
        "tools/research/",
        "tools/bsx-lab.ps1",
        "tools/lab-world.ps1",
        "tools/lab-play.ps1",
        "tools/lab-play/",
        "db/compat-opt-out.json",
    ),
    (  # until db/compat-opt-out.json was left out
        "tools/ghidra/",
        "command-center/",
        "tools/backup-cdal.ps1",
        "tools/mod-watch.ps1",
        "tools/nexus-mods.ps1",
        "tools/mod-lab.ps1",
        "tools/patch-watch.ps1",
        "tools/patch-status.ps1",
        "tools/setup-patch-pc.ps1",
        "tools/auto-repair-ai.ps1",
        "tools/auto-repair-ai.py",
        ".github/workflows/publish.yml",
        ".github/workflows/release-mirror.yml",
        ".github/workflows/release.yml",
        ".github/workflows/data-release.yml",
        ".github/workflows/steam-watch.yml",
        ".github/workflows/site.yml",
        ".github/workflows/public-issue-labels.yml",
        ".github/workflows/issue-labels.yml",
        ".github/workflows/enroll-intake.yml",
        "tools/research/",
        "tools/bsx-lab.ps1",
        "tools/lab-world.ps1",
        "tools/lab-play.ps1",
        "tools/lab-play/",
    ),
    (  # until tools/research/ and lab-runner scripts were left out
        "tools/ghidra/",
        "command-center/",
        "tools/backup-cdal.ps1",
        "tools/mod-watch.ps1",
        "tools/nexus-mods.ps1",
        "tools/mod-lab.ps1",
        "tools/patch-watch.ps1",
        "tools/patch-status.ps1",
        "tools/setup-patch-pc.ps1",
        "tools/auto-repair-ai.ps1",
        "tools/auto-repair-ai.py",
        ".github/workflows/publish.yml",
        ".github/workflows/release-mirror.yml",
        ".github/workflows/release.yml",
        ".github/workflows/data-release.yml",
        ".github/workflows/steam-watch.yml",
        ".github/workflows/site.yml",
        ".github/workflows/public-issue-labels.yml",
        ".github/workflows/issue-labels.yml",
        ".github/workflows/enroll-intake.yml",
    ),
    (  # until tools/auto-repair-ai.ps1 and .py were added
        "tools/ghidra/",
        "command-center/",
        "tools/backup-cdal.ps1",
        "tools/mod-watch.ps1",
        "tools/nexus-mods.ps1",
        "tools/mod-lab.ps1",
        "tools/patch-watch.ps1",
        "tools/patch-status.ps1",
        "tools/setup-patch-pc.ps1",
        ".github/workflows/publish.yml",
        ".github/workflows/release-mirror.yml",
        ".github/workflows/release.yml",
        ".github/workflows/data-release.yml",
        ".github/workflows/steam-watch.yml",
        ".github/workflows/site.yml",
        ".github/workflows/public-issue-labels.yml",
        ".github/workflows/issue-labels.yml",
        ".github/workflows/enroll-intake.yml",
    ),
    (  # until tools/ghidra/ was added
        "command-center/",
        "tools/backup-cdal.ps1",
        "tools/mod-watch.ps1",
        "tools/nexus-mods.ps1",
        "tools/mod-lab.ps1",
        "tools/patch-watch.ps1",
        "tools/patch-status.ps1",
        "tools/setup-patch-pc.ps1",
        ".github/workflows/publish.yml",
        ".github/workflows/release-mirror.yml",
        ".github/workflows/release.yml",
        ".github/workflows/data-release.yml",
        ".github/workflows/steam-watch.yml",
        ".github/workflows/site.yml",
        ".github/workflows/public-issue-labels.yml",
        ".github/workflows/issue-labels.yml",
        ".github/workflows/enroll-intake.yml",
    ),
    (  # until patch-status.ps1 was added
        "command-center/",
        "tools/backup-cdal.ps1",
        "tools/mod-watch.ps1",
        "tools/nexus-mods.ps1",
        "tools/mod-lab.ps1",
        "tools/patch-watch.ps1",
        "tools/setup-patch-pc.ps1",
        ".github/workflows/publish.yml",
        ".github/workflows/release-mirror.yml",
        ".github/workflows/release.yml",
        ".github/workflows/data-release.yml",
        ".github/workflows/steam-watch.yml",
        ".github/workflows/site.yml",
        ".github/workflows/public-issue-labels.yml",
        ".github/workflows/issue-labels.yml",
        ".github/workflows/enroll-intake.yml",
    ),
    (  # until enroll-intake.yml was added
        "command-center/",
        "tools/backup-cdal.ps1",
        "tools/mod-watch.ps1",
        "tools/nexus-mods.ps1",
        "tools/mod-lab.ps1",
        "tools/patch-watch.ps1",
        "tools/setup-patch-pc.ps1",
        ".github/workflows/publish.yml",
        ".github/workflows/release-mirror.yml",
        ".github/workflows/release.yml",
        ".github/workflows/data-release.yml",
        ".github/workflows/steam-watch.yml",
        ".github/workflows/site.yml",
        ".github/workflows/public-issue-labels.yml",
        ".github/workflows/issue-labels.yml",
    ),
    (),
)

# The CHANGELOG.md sections headed "### For maintainers" are about the maintainer's own tools: the clean
# repository's CHANGELOG.md and changelog entries (changes/) leave them out (strip_maintainer_notes). Pre-public release sections below
# PUBLIC_CHANGELOG_MIN (0.8.0) are also omitted from the clean repository when 0.8.0+ is present. Copies made
# under an EXCLUDE_BEFORE list or earlier rule kept them, which base detection knows.
CHANGELOG = "CHANGELOG.md"
MAINTAINER_NOTES = "### For maintainers"
PUBLIC_CHANGELOG_MIN: tuple[int, int, int] = (0, 8, 0)
_VERSION_HEADING = re.compile(r"^## (\d+)\.(\d+)\.(\d+)\b")

# Commits that change only these paths (the mod watch's "Nexus mod list" pull requests, several a day) are
# copied at most once per BATCH_HOURS: until then they wait, and the next copy takes their files with it. A
# commit with other changes copies the waiting ones first, as one commit.
BATCHED: tuple[str, ...] = ("db/compat/", "docs/reference/compat/")
BATCH_HOURS = 24

# How far back in the clean repository to look for the copy of a work commit (sha_for).
WALK_LIMIT = 5000
# How many of main's newest commits are compared by their files when none has the author and date of the clean
# repository's newest commit: after a repair that brought a commit made there back to main under another date.
RECENT = 30

NOREPLY = "@users.noreply.github.com"
_PR_SUFFIX = re.compile(r"\s*\(#\d+\)\s*$")
_DROP_LINE = re.compile(
    r"^\s*(co-authored-by:.*(claude|anthropic)|claude-session:|.*claude\.ai/code|.*generated (with|by) \[?claude code)",
    re.IGNORECASE)
# A credit line at the end of a message that carries an address. One that isn't GitHub's own is left out of the copy:
# main's history can't be changed afterwards, so refusing the commit would only stop every later copy.
_CREDIT_LINE = re.compile(r"^\s*[A-Za-z][A-Za-z-]*-by:.*<([^<>\s]+@[^<>\s]+)>\s*$", re.IGNORECASE)
_GITHUB_ADDRESS = re.compile(r"@(?:users\.noreply\.)?github\.com$", re.IGNORECASE)
_LOCAL_PATH = re.compile(
    r"[A-Za-z]:[/\\]+(?:Users[/\\]+(?!(?:<|your|alice|bob|me|name|user|username|public)[/\\>])[^/\\\s\"'`<>|)]+[/\\]+|CLAUDETEST[/\\]+)[^\s\"'`<>|)]*|OneDrive[/\\]+Backups(?:[/\\]+[^\s\"'`<>|)]*)?",
    re.IGNORECASE,
)
_LOCAL_PATH_SKIP = (".github/workflows/scripts.yml", "python/tests/")
_REF = "refs/cdal-publish/main"


class PublishError(Exception):
    """The copy can't go on; the message says what to do."""


@dataclass
class Result:
    head: str | None = None                # the clean repository's newest commit after the run
    copied: list[tuple[str, str, str]] = field(default_factory=list)   # (work sha, clean sha, title)
    skipped: int = 0                       # commits left out because they change only left-out paths
    waiting: int = 0                       # 1 when a Nexus mod list commit waits for the next daily copy
    pushed: bool = False


def remote_url(to: str) -> str:
    """`owner/name` becomes its github.com address; a path or URL is used as it is."""
    if re.fullmatch(r"[A-Za-z0-9_.-]+/[A-Za-z0-9_.-]+", to) and not Path(to).exists():
        return f"https://github.com/{to}.git"
    return to


def private_words(text: str | None) -> list[str]:
    """The private list from its environment value: comma or newline separated, short entries ignored."""
    words = [w.strip() for w in re.split(r"[,\n]", text or "")]
    return [w for w in words if len(w) >= 3]


def clean_message(message: str) -> str:
    lines = message.replace("\r\n", "\n").split("\n")
    if lines:
        lines[0] = _PR_SUFFIX.sub("", lines[0]).rstrip()
    lines = [ln for ln in lines if not _DROP_LINE.match(ln)]
    lines = [ln for ln in lines if not ((m := _CREDIT_LINE.match(ln)) and not _GITHUB_ADDRESS.search(m[1]))]
    while lines and not lines[-1].strip():
        lines.pop()
    # A removed trailer can leave "---" or a blank run at the end.
    while lines and lines[-1].strip() in ("---", ""):
        lines.pop()
    return "\n".join(lines) + "\n"


class _Git:
    def __init__(self, repo: Path, token: str | None = None):
        self.repo = Path(repo)
        self.auth: list[str] = []
        if token:
            basic = base64.b64encode(f"x-access-token:{token}".encode()).decode()
            # No credential helper (a runner under a service account has no window to ask in), and no header
            # left over from another checkout: only this token.
            self.auth = ["-c", "credential.helper=", "-c", "http.extraheader=",
                         "-c", f"http.extraheader=Authorization: Basic {basic}"]

    def run(self, *args: str, env: dict | None = None, check: bool = True, net: bool = False) -> str:
        cmd = ["git", "-C", str(self.repo), *(self.auth if net else []), *args]
        e = dict(os.environ)
        e.update({"GIT_TERMINAL_PROMPT": "0"})
        if env:
            e.update(env)
        p = subprocess.run(cmd, capture_output=True, text=True, encoding="utf-8", errors="replace", env=e)
        if check and p.returncode:
            shown = " ".join(args)
            raise PublishError(f"git {shown} failed: {p.stderr.strip() or p.stdout.strip()}")
        return p.stdout

    def blob(self, sha: str) -> bytes:
        return subprocess.run(["git", "-C", str(self.repo), "cat-file", "blob", sha], capture_output=True,
                              check=True).stdout

    def ok(self, *args: str) -> bool:
        return subprocess.run(["git", "-C", str(self.repo), *args], capture_output=True).returncode == 0


def unpublished_references(db) -> list[str]:
    """ID descriptions and signature sources that send a reader to a file only the work repository has. Both end up
    in docs/reference/ids.md and ids.json, which everyone reads."""
    paths = re.compile("|".join(re.escape(p) + (r"[\w./-]*" if p.endswith("/") else r"(?![\w-])") for p in EXCLUDE))
    errors = []
    for s in db.symbols:
        for text in (s.description, *(g.source for g in s.signatures)):
            if m := paths.search(text):
                errors.append(f"{s.file}: {s.name}: names {m.group(0)}, which isn't in the public repository or the "
                              "SDK; say what matters in the text instead")
    return errors


def prune_excluded(root: Path, exclude: tuple[str, ...] = EXCLUDE) -> list[str]:
    """Remove any EXCLUDE paths present under a staged tree (such as pkg/sdk in release.yml)."""
    removed: list[str] = []
    base = Path(root).resolve()
    for rel in exclude:
        clean = rel.rstrip("/")
        if not clean:
            continue
        target = (base / clean).resolve()
        try:
            target.relative_to(base)
        except ValueError:
            continue
        if target.is_dir() and not target.is_symlink():
            shutil.rmtree(target)
            removed.append(rel)
        elif target.exists() or target.is_symlink():
            target.unlink()
            removed.append(rel)
    return removed


def strip_maintainer_notes(text: str) -> str:
    """CHANGELOG.md without its "### For maintainers" sections (each runs to the next ## or ### heading)."""
    out, skipping = [], False
    for line in text.splitlines(keepends=True):
        if line.startswith("## ") or line.startswith("### "):
            skipping = line.rstrip() == MAINTAINER_NOTES
        if not skipping:
            out.append(line)
    result = "".join(out)
    # A removed section can leave two blank lines where one was.
    return re.sub(r"\n{3,}", "\n\n", result)


def public_changelog(text: str, *, min_version: tuple[int, int, int] | None = PUBLIC_CHANGELOG_MIN) -> str:
    """CHANGELOG.md for the public repository and SDK: maintainer notes removed, and pre-public sections
    (< `min_version`) dropped whenever the changelog already contains a section >= `min_version`."""
    cleaned = strip_maintainer_notes(text)
    if min_version is None:
        return cleaned
    has_min = False
    for line in cleaned.splitlines():
        m = _VERSION_HEADING.match(line)
        if m and tuple(int(g) for g in m.groups()) >= min_version:
            has_min = True
            break
    if not has_min:
        return cleaned
    out, skipping = [], False
    for line in cleaned.splitlines(keepends=True):
        if line.startswith("## "):
            m = _VERSION_HEADING.match(line)
            skipping = bool(m and tuple(int(g) for g in m.groups()) < min_version)
        if not skipping:
            out.append(line)
    result = re.sub(r"\n{3,}", "\n\n", "".join(out)).rstrip("\n") + "\n"
    return result


def _candidate_trees(git: _Git, rev: str, lists: list[tuple[tuple[str, ...], bool, bool]]) -> Iterator[str]:
    """Yield each distinct tree `rev` produces across `(exclude, notes, pre_public)` tuples in order."""
    all_paths = {p.rstrip("/") for ex, _, _ in lists for p in ex if p.rstrip("/")}
    check_cl = any(not notes for _, notes, _ in lists)
    specs = sorted(all_paths | ({CHANGELOG, changes.FOLDER} if check_cl else set()))
    present: dict[str, str] = {}
    if specs:
        raw_ls = git.run("ls-tree", "-r", "-z", rev, "--", *specs)
        for entry in raw_ls.split("\0"):
            if not entry:
                continue
            meta, path = entry.split("\t", 1)
            present[path] = meta.split()[2]

    orig_cl: str | None = None
    stripped_cl: str | None = None
    pub_cl: str | None = None
    if check_cl and CHANGELOG in present:
        orig_cl = git.run("cat-file", "blob", present[CHANGELOG])
        stripped_cl = strip_maintainer_notes(orig_cl)
        pub_cl = public_changelog(orig_cl)

    # The changelog entries that aren't in CHANGELOG.md yet lose their maintainer notes too; one that has nothing
    # else is left out, so a commit about the maintainer's own tools still leaves nothing to copy.
    entries: dict[str, str] = {}
    if check_cl:
        for path in filter(changes.is_entry, sorted(present)):
            text = git.run("cat-file", "blob", present[path])
            if MAINTAINER_NOTES in text:
                entries[path] = strip_maintainer_notes(text).strip()

    seen: set[tuple[frozenset[str], str | None, bool]] = set()
    raw_tree: str | None = None
    tmp_dir: tempfile.TemporaryDirectory[str] | None = None
    blob_cache: dict[str, str] = {}
    try:
        for ex, notes, pre_public in lists:
            ex_clean = [p.rstrip("/") for p in ex if p.rstrip("/")]
            eff_ex = sorted({p for p in ex_clean if any(f == p or f.startswith(p + "/") for f in present)})
            removed = frozenset(f for f in present if any(f == p or f.startswith(p + "/") for p in eff_ex))
            if notes or orig_cl is None:
                cl_text = None
            else:
                cand = stripped_cl if pre_public else pub_cl
                cl_text = cand if cand != orig_cl else None
            texts = {} if notes else {f: t for f, t in entries.items() if f not in removed}
            key = (removed, cl_text, bool(texts))
            if key in seen:
                continue
            seen.add(key)
            if not removed and cl_text is None and not texts:
                if raw_tree is None:
                    raw_tree = git.run("rev-parse", f"{rev}^{{tree}}").strip()
                yield raw_tree
                continue
            if tmp_dir is None:
                tmp_dir = tempfile.TemporaryDirectory()
            index_path = Path(tmp_dir.name) / "index"
            index_path.unlink(missing_ok=True)
            env = {"GIT_INDEX_FILE": str(index_path)}
            git.run("read-tree", rev, env=env)
            if eff_ex:
                git.run("rm", "--cached", "-r", "-q", "-f", "--ignore-unmatch", "--", *eff_ex, env=env)
            if cl_text is not None:
                texts = {**texts, CHANGELOG: cl_text}
            for path, text in texts.items():
                if not text:
                    git.run("rm", "--cached", "-q", "-f", "--", path, env=env)
                    continue
                if path != CHANGELOG:
                    text += "\n"
                if text not in blob_cache:
                    src = Path(tmp_dir.name) / "changelog"
                    src.write_bytes(text.encode("utf-8"))
                    blob_cache[text] = git.run("hash-object", "-w", "--", str(src)).strip()
                git.run("update-index", "--cacheinfo", f"100644,{blob_cache[text]},{path}", env=env)
            yield git.run("write-tree", env=env).strip()
    finally:
        if tmp_dir is not None:
            tmp_dir.cleanup()


def public_tree(git: _Git, commit: str, exclude: tuple[str, ...] = EXCLUDE, notes: bool = False,
                pre_public: bool = False) -> str:
    """The tree a work commit has in the clean repository: its own tree, minus the excluded paths, and with
    the maintainer notes in CHANGELOG.md and changes/ (and pre-public sections unless `pre_public`) left out unless
    `notes`."""
    return next(_candidate_trees(git, commit, [(exclude, notes, pre_public)]))


def _meta(git: _Git, commit: str) -> tuple[str, str, str, str]:
    out = git.run("show", "-s", "--format=%an%x00%ae%x00%aI%x00%B", commit)
    name, email, date, message = out.split("\x00", 3)
    return name, email, date, message


def _hits(text: str, words: list[str]) -> list[str]:
    low = text.lower()
    return [w for w in words if w.lower() in low]


def _binary_hits(git: _Git, old_tree: str | None, new_tree: str, words: list[str]) -> tuple[list[str], list[str]]:
    """(changed binary files with a private word in them, those with a local path): text checks skip a binary file, but
    a program carries the path it was built in and an image its author. Reads each as ASCII and as UTF-16. Words under
    five letters are left out here: in a few megabytes of compressed data one turns up by chance."""
    empty = git.run("hash-object", "-t", "tree", "--stdin").strip() if old_tree is None else old_tree
    long_words = [w for w in words if len(w) >= 5]
    named, local = [], []
    for row in git.run("diff", "--no-renames", "--numstat", "-z", empty, new_tree).split("\0"):
        if not row.startswith("-\t-\t"):
            continue
        name = row[4:]
        entry = git.run("ls-tree", "-z", new_tree, "--", name).split("\t", 1)[0].split()
        if not entry:
            continue  # deleted
        data = git.blob(entry[2])
        texts = [data.decode("latin-1")] + [data[k:].decode("utf-16-le", errors="replace") for k in (0, 1)]
        if long_words and any(_hits(t, long_words) for t in texts):
            named.append(name)
        if not name.startswith(_LOCAL_PATH_SKIP) and any(_LOCAL_PATH.search(t) for t in texts):
            local.append(name)
    return named, local


def _check(git: _Git, commit: str, old_tree: str | None, new_tree: str, message: str, name: str, email: str,
           words: list[str]) -> None:
    short = commit[:7]
    if not email.lower().endswith(NOREPLY):
        raise PublishError(
            f"{short}: its author address is not a GitHub noreply address. The clean repository only takes "
            f"commits whose author is one. For an external pull request, take it with "
            f"'python -m cdal_tools take-pr <number>' (or rewrite the author / Co-authored-by to "
            f"<id>+<login>@users.noreply.github.com). Nothing was copied.")
    local_hits: list[str] = []
    if old_tree is None:
        out = git.run("grep", "-I", "-i", "-E", r"[A-Za-z]:[/\\]+(Users|CLAUDETEST)[/\\]|OneDrive[/\\]+Backups", new_tree, check=False)
        for ln in out.splitlines():
            rest = ln.split(":", 1)[-1]
            fname, _, line_text = rest.partition(":")
            if not fname.startswith(_LOCAL_PATH_SKIP) and _LOCAL_PATH.search(line_text):
                local_hits.append(fname)
    else:
        diff = git.run("diff", "--no-color", "-U0", old_tree, new_tree)
        cur_file = ""
        for ln in diff.splitlines():
            if ln.startswith("+++ b/"):
                cur_file = ln[6:]
            elif ln.startswith("+") and not ln.startswith("+++ ") and not cur_file.startswith(_LOCAL_PATH_SKIP):
                if _LOCAL_PATH.search(ln[1:]):
                    local_hits.append(cur_file or "an added line")
    named, local = _binary_hits(git, old_tree, new_tree, words)
    local_hits += local
    if local_hits:
        raise PublishError(
            f"{short}: a hardcoded local path is in {', '.join(sorted(set(local_hits))[:8])}. Remove it on main first. "
            f"Nothing was copied.")
    if not words:
        return
    if found := _hits(f"{name} <{email}>", words):
        raise PublishError(f"{short}: its author contains a private word ({len(found)} found). Nothing was copied.")
    found = _hits(message, words)
    if found:
        raise PublishError(f"{short}: its message contains a private word ({len(found)} found). Nothing was copied.")
    if old_tree is None:
        names = git.run("ls-tree", "-r", "--name-only", new_tree)
        where = ["a file name"] if _hits(names, words) else []
        for w in words:
            out = git.run("grep", "-I", "-i", "-l", "-F", "-e", w, new_tree, check=False)
            where += [ln.split(":", 1)[-1] for ln in out.splitlines()]
    else:
        added = "\n".join(ln[1:] for ln in diff.splitlines()
                          if ln.startswith("+") and not ln.startswith("+++ "))
        names = "\n".join(ln[6:] for ln in diff.splitlines() if ln.startswith("+++ b/"))
        where = ["an added line"] if _hits(added, words) else []
        where += ["a file name"] if _hits(names, words) else []
    where += named
    if where:
        raise PublishError(
            f"{short}: a private word is in {', '.join(sorted(set(where))[:8])}. Take it out on main first. "
            f"Nothing was copied.")


def _commit(git: _Git, tree: str, parent: str | None, name: str, email: str, date: str, message: str) -> str:
    env = {"GIT_AUTHOR_NAME": name, "GIT_AUTHOR_EMAIL": email, "GIT_AUTHOR_DATE": date,
           "GIT_COMMITTER_NAME": name, "GIT_COMMITTER_EMAIL": email, "GIT_COMMITTER_DATE": date}
    with tempfile.NamedTemporaryFile("w", encoding="utf-8", newline="\n", suffix=".msg", delete=False) as f:
        f.write(message)
        path = f.name
    try:
        args = ["commit-tree", tree, "-F", path] + (["-p", parent] if parent else [])
        return git.run(*args, env=env).strip()
    finally:
        os.unlink(path)


def _remote_head(git: _Git, url: str) -> str | None:
    """Fetch the clean repository's main into a private ref; None when it has no main yet."""
    out = git.run("ls-remote", url, "refs/heads/main", net=True)
    if not out.strip():
        return None
    git.run("fetch", "--quiet", "--no-tags", url, f"+refs/heads/main:{_REF}", net=True)
    return git.run("rev-parse", _REF).strip()


def _lists(exclude: tuple[str, ...],
           before: tuple[tuple[str, ...], ...]) -> list[tuple[tuple[str, ...], bool, bool]]:
    """(left-out paths, keep the maintainer notes, keep pre-public sections) for today's rules, then earlier lists."""
    out = [(exclude, False, False), (exclude, False, True)]
    for old in before:
        for notes in (False, True):
            for pre_public in (True, False):
                if (old, notes, pre_public) not in out:
                    out.append((old, notes, pre_public))
    return out


def _date(iso: str) -> datetime:
    return datetime.fromisoformat(iso.strip().replace("Z", "+00:00"))


def _only_batched(git: _Git, old_tree: str, new_tree: str) -> bool:
    names = git.run("diff", "--name-only", old_tree, new_tree).split("\n")
    names = [n for n in names if n]
    return bool(names) and all(any(n.startswith(p) for p in BATCHED) for n in names)


def _last_batch_date(git: _Git, head: str, limit: int = 300) -> datetime | None:
    """The author date of the clean repository's newest commit that changed only BATCHED paths."""
    for line in git.run("log", "--first-parent", f"--max-count={limit}", "--format=%H %P %aI", head).splitlines():
        parts = line.split()
        if len(parts) < 3:          # the first commit: no parent
            continue
        sha, first_parent, date = parts[0], parts[1], parts[-1]
        if _only_batched(git, f"{first_parent}^{{tree}}", f"{sha}^{{tree}}"):
            return _date(date)
    return None


def _base(git: _Git, source: str, head: str, exclude: tuple[str, ...],
          before: tuple[tuple[str, ...], ...] = EXCLUDE_BEFORE) -> str:
    """The commit of `source` the clean repository is at. A copy keeps its commit's author address and date, so only
    commits with those are compared file by file, by every list of left-out paths there has been. Comparing all of
    main that way took 5 to 54 minutes before it could say that nothing matches (PF-202)."""
    want = git.run("rev-parse", f"{head}^{{tree}}").strip()
    at, email, title = git.run("show", "-s", "--format=%at%x00%ae%x00%s", head).strip("\n").split("\0")
    main = [row.split("\0") for row in
            git.run("log", "--first-parent", "--format=%H%x00%at%x00%ae%x00%s", source).splitlines()]
    same = [row for row in main if row[1:3] == [at, email]]
    for row in same:
        if any(tree == want for tree in _candidate_trees(git, row[0], _lists(exclude, before))):
            return row[0]
    for row in main[:RECENT]:
        if any(tree == want for tree in _candidate_trees(git, row[0], _lists(exclude, ()))):
            return row[0]
    origin = next((row for row in same if clean_message(row[3]).strip() == title), None)
    if origin:
        raise PublishError(
            f"The clean repository's newest commit {head[:8]} is a copy of {origin[0][:8]} on main, but its files differ "
            f"from what the left-out list gives now. EXCLUDE changed without the list before it added to EXCLUDE_BEFORE. "
            f"Add it; nothing was copied.")
    pr = re.search(r"\(#(\d+)\)\s*$", title)
    take = f"python -m cdal_tools take-pr {pr[1]}" if pr else "python -m cdal_tools take-pr <number>"
    raise PublishError(
        f"The clean repository's newest commit {head[:8]} ({title!r}) isn't a copy of a commit on main: someone pushed "
        f"or merged a pull request there. Bring it to main first ('{take}', then a pull request merged with a rebase; "
        f"docs/maintainers/MAINTAINING.md, \"When a commit was made in the clean repository\"). Nothing was copied.")


def start(repo: Path, to: str, *, source: str = "origin/main", version: str = "", words: list[str] | None = None,
          exclude: tuple[str, ...] = EXCLUDE, token: str | None = None, dry_run: bool = False,
          log: Callable[[str], None] = print) -> Result:
    """Make the clean repository's first commit from the files of `source`. Refuses when it already has one."""
    git, url = _Git(repo, token), remote_url(to)
    if _remote_head(git, url):
        raise PublishError("The clean repository already has commits. Run without --start to copy the new ones.")
    name, email, date, _ = _meta(git, source)
    tree = public_tree(git, source, exclude)
    title = f"CDAL {version}".strip() + ": start of this repository"
    _check(git, git.run("rev-parse", source).strip(), None, tree, title, name, email, words or [])
    new = _commit(git, tree, None, name, email, date, title + "\n")
    res = Result(head=new, copied=[(git.run("rev-parse", source).strip(), new, title)])
    log(f"first commit {new[:7]}: {title}")
    if not dry_run:
        git.run("push", "--quiet", url, f"{new}:refs/heads/main", net=True)
        res.pushed = True
    return res


class _PushFailed(PublishError):
    """The push to the clean repository failed after every commit was made and checked."""


PUSH_TRIES = 3          # sync() starts again from the clean repository's new head after a failed push
PUSH_WAIT = 10.0        # seconds before the next try, times the try number


def sync(repo: Path, to: str, *, source: str = "origin/main", words: list[str] | None = None,
         exclude: tuple[str, ...] = EXCLUDE, before: tuple[tuple[str, ...], ...] = EXCLUDE_BEFORE,
         token: str | None = None, dry_run: bool = False, log: Callable[[str], None] = print) -> Result:
    """Copy every commit `source` gained since the clean repository's newest commit.

    After the leave-out list changes, the first commit copied also removes the newly left-out paths from
    the clean repository's `main` (older clean commits keep them). A commit that changes only BATCHED paths
    waits while the clean repository's newest such commit is less than BATCH_HOURS older than it.

    Publish and Data release both copy after a push to main that changes db/, so two copies can run at once.
    The copies are the same commits (same files, parent, author and date), so when the push fails because
    the other job got there first, or GitHub refuses it once, this starts again from the clean repository's
    new head: that run finds nothing left to copy, or copies only what is still missing."""
    for attempt in range(1, PUSH_TRIES + 1):
        try:
            return _sync(repo, to, source=source, words=words, exclude=exclude, before=before, token=token,
                         dry_run=dry_run, log=log)
        except _PushFailed as e:
            if attempt == PUSH_TRIES:
                raise
            log(f"{e}\nThe clean repository changed while copying (another copy job?) or GitHub refused the "
                f"push; trying again from its new head ({attempt + 1} of {PUSH_TRIES}).")
            time.sleep(PUSH_WAIT * attempt)
    raise AssertionError("unreachable")


def _sync(repo: Path, to: str, *, source: str, words: list[str] | None, exclude: tuple[str, ...],
          before: tuple[tuple[str, ...], ...], token: str | None, dry_run: bool,
          log: Callable[[str], None]) -> Result:
    git, url = _Git(repo, token), remote_url(to)
    head = _remote_head(git, url)
    if not head:
        raise PublishError("The clean repository has no commits yet. Run once with --start.")
    base = _base(git, source, head, exclude, before)
    pending = git.run("rev-list", "--first-parent", "--reverse", f"{base}..{source}").split()
    res = Result(head=head)
    parent, parent_tree = head, git.run("rev-parse", f"{head}^{{tree}}").strip()
    skipped = 0
    last_batch = _last_batch_date(git, head)
    held: tuple | None = None      # the newest batched commit that waits: (rev, tree, name, email, date, message)

    def copy(rev: str, tree: str, name: str, email: str, date: str, message: str) -> None:
        nonlocal parent, parent_tree
        _check(git, rev, parent_tree, tree, message, name, email, words or [])
        parent = _commit(git, tree, parent, name, email, date, message)
        parent_tree = tree
        title = message.split("\n", 1)[0]
        res.copied.append((rev, parent, title))
        log(f"{rev[:7]} -> {parent[:7]}  {title}")

    for rev in pending:
        name, email, date, raw = _meta(git, rev)
        message = clean_message(raw)
        tree = public_tree(git, rev, exclude)
        if tree == parent_tree:
            # Only left-out paths changed (the mod watch, the Command Center, ...): nothing for the clean
            # repository, and its title would only be noise there.
            skipped += 1
            log(f"{rev[:7]} skipped: it changes only left-out paths")
            continue
        if _only_batched(git, parent_tree, tree):
            when = _date(date)
            if last_batch is None or when - last_batch >= timedelta(hours=BATCH_HOURS):
                copy(rev, tree, name, email, date, message)
                last_batch, held = when, None
            else:
                held = (rev, tree, name, email, date, message)
                log(f"{rev[:7]} waits: the clean repository got a Nexus mod list commit less than {BATCH_HOURS} h before it")
            continue
        if held:
            copy(*held)                 # the waiting mod list first, under its own message
            last_batch, held = _date(held[4]), None
        copy(rev, tree, name, email, date, message)
    res.head = parent
    res.skipped = skipped
    res.waiting = 1 if held else 0
    if not res.copied:
        log("up to date: nothing to copy" if not pending else "nothing to copy now: the new commits change only "
            "left-out paths or wait for the next daily Nexus mod list copy")
    elif not dry_run:
        try:
            git.run("push", "--quiet", url, f"{parent}:refs/heads/main", net=True)
        except PublishError as e:
            raise _PushFailed(str(e)) from e
        res.pushed = True
    return res


def sha_for(repo: Path, to: str, rev: str, *, exclude: tuple[str, ...] = EXCLUDE,
            before: tuple[tuple[str, ...], ...] = EXCLUDE_BEFORE, token: str | None = None) -> str:
    """The clean repository's commit that holds the files of work commit `rev`."""
    git, url = _Git(repo, token), remote_url(to)
    head = _remote_head(git, url)
    if not head:
        raise PublishError("The clean repository has no commits yet.")
    wants = set(_candidate_trees(git, rev, _lists(exclude, before)))
    for line in git.run("log", "--first-parent", f"--max-count={WALK_LIMIT}", "--format=%H %T", head).splitlines():
        sha, tree = line.split()
        if tree in wants:
            return sha
    raise PublishError(f"{rev[:12]} is not in the clean repository yet. Copy main first (cdal publish).")


def github_noreply(user_id: int, login: str) -> str:
    """GitHub's noreply address for a user id and login, so commits pass publish checks and credit the author."""
    return f"{user_id}+{login}@users.noreply.github.com"


def pr_identities(
    pr: dict, commits: list[dict]
) -> tuple[tuple[str, str], dict[str, tuple[str, str]], list[tuple[str, str]]]:
    """Map PR commits to `(name, <id>+<login>@users.noreply.github.com)` identities.

    Returns `(primary_author, by_sha, coauthors)` where `coauthors` lists distinct non-primary human authors.
    """
    user = pr.get("user") or {}
    pr_uid = user.get("id")
    pr_login = (user.get("login") or "").strip()
    if not isinstance(pr_uid, int) or not pr_login:
        raise PublishError("The pull request has no GitHub author.")

    by_sha: dict[str, tuple[str, str]] = {}
    primary_name = ""
    unlinked: list[str] = []
    for item in commits:
        sha = (item.get("sha") or "").strip()
        raw_name = (((item.get("commit") or {}).get("author") or {}).get("name") or "").strip()
        author = item.get("author")
        if author is None:
            if sha:
                unlinked.append(sha)
            continue
        uid = author.get("id")
        login = (author.get("login") or "").strip()
        if isinstance(uid, int) and login and not login.endswith("[bot]"):
            display_name = raw_name or login
            if not primary_name and login.casefold() == pr_login.casefold():
                primary_name = display_name
            if sha:
                by_sha[sha] = (display_name, github_noreply(uid, login))

    if not primary_name:
        primary_name = (user.get("name") or "").strip() or pr_login
    primary = (primary_name, github_noreply(pr_uid, pr_login))
    for sha in unlinked:
        by_sha[sha] = primary

    coauthors: list[tuple[str, str]] = []
    seen_emails = {primary[1].casefold()}
    for name, email in by_sha.values():
        key = email.casefold()
        if key not in seen_emails:
            seen_emails.add(key)
            coauthors.append((name, email))
    return primary, by_sha, coauthors


_MBOX_FROM = re.compile(r"(?m)^From ([0-9a-f]{40}) ")


def _format_mbox_from(name: str, email: str) -> str:
    safe_name = name.replace("\r", "").replace("\n", "").strip()
    if not safe_name:
        safe_name = email.split("@", 1)[0]
    if any(ch in safe_name for ch in '<>," :'):
        escaped = safe_name.replace("\\", "\\\\").replace('"', '\\"')
        safe_name = f'"{escaped}"'
    return f"From: {safe_name} <{email}>"


def _rewrite_section_header(section: str, author: tuple[str, str]) -> str:
    newline = "\r\n" if "\r\n" in section else "\n"
    sep = f"{newline}{newline}"
    if sep in section:
        header, rest = section.split(sep, 1)
        has_body = True
    else:
        header, rest = section, ""
        has_body = False

    lines = header.splitlines()
    out: list[str] = []
    from_line = _format_mbox_from(*author)
    replaced = False
    i = 0
    while i < len(lines):
        line = lines[i]
        if not replaced and line.startswith("From:"):
            out.append(from_line)
            replaced = True
            i += 1
            while i < len(lines) and lines[i][:1] in (" ", "\t"):
                i += 1
            continue
        out.append(line)
        i += 1
    if not replaced:
        insert_at = 1 if out else 0
        out.insert(insert_at, from_line)

    new_header = newline.join(out)
    return f"{new_header}{sep}{rest}" if has_body else new_header


def rewrite_patch_authors(
    patch: str, by_sha: dict[str, tuple[str, str]], default_author: tuple[str, str]
) -> str:
    """Rewrite the `From:` header of every commit in an mbox patch to its GitHub noreply identity."""
    matches = list(_MBOX_FROM.finditer(patch))
    if not matches:
        return patch
    parts = [patch[: matches[0].start()]]
    for idx, match in enumerate(matches):
        end = matches[idx + 1].start() if idx + 1 < len(matches) else len(patch)
        sha = match.group(1)
        section = patch[match.start() : end]
        parts.append(_rewrite_section_header(section, by_sha.get(sha, default_author)))
    return "".join(parts)


@dataclass
class TakePrResult:
    branch: str
    number: int
    title: str
    primary_author: tuple[str, str]
    coauthors: list[tuple[str, str]]
    commits: int


def _run_gh(*args: str) -> str:
    p = subprocess.run(["gh", *args], capture_output=True, text=True, encoding="utf-8", errors="replace")
    if p.returncode:
        raise PublishError(f"gh {' '.join(args)} failed: {p.stderr.strip() or p.stdout.strip()}")
    return p.stdout


def _parse_json_list(text: str) -> list[dict]:
    """Parse one or more concatenated JSON arrays returned by `gh api --paginate`."""
    decoder = json.JSONDecoder()
    idx = 0
    length = len(text)
    out: list[dict] = []
    while idx < length:
        while idx < length and text[idx].isspace():
            idx += 1
        if idx >= length:
            break
        chunk, idx = decoder.raw_decode(text, idx)
        if isinstance(chunk, list):
            out.extend(chunk)
        else:
            out.append(chunk)
    return out


def take_pr(
    repo: Path,
    number: int,
    *,
    from_repo: str = "cdal-dev/CDAL",
    base: str = "origin/main",
    branch: str | None = None,
    log: Callable[[str], None] = print,
) -> TakePrResult:
    """Apply an external PR onto a new branch, rewriting commit authors to GitHub noreply addresses."""
    git = _Git(repo)
    if git.run("status", "--porcelain", "--untracked-files=no").strip():
        raise PublishError("The working tree has uncommitted changes to tracked files. Commit or stash them first.")
    pr = json.loads(_run_gh("api", f"repos/{from_repo}/pulls/{number}"))
    commits = _parse_json_list(_run_gh("api", "--paginate", f"repos/{from_repo}/pulls/{number}/commits"))
    patch = _run_gh("pr", "diff", str(number), "--repo", from_repo, "--patch")
    primary, by_sha, coauthors = pr_identities(pr, commits)
    rewritten = rewrite_patch_authors(patch, by_sha, primary)
    target_branch = branch or f"take-{number}"
    git.run("switch", "-c", target_branch, base)
    am = subprocess.run(
        ["git", "-C", str(repo), "am", "--3way"],
        input=rewritten,
        text=True,
        encoding="utf-8",
        errors="replace",
        capture_output=True,
    )
    if am.returncode:
        subprocess.run(["git", "-C", str(repo), "am", "--abort"], capture_output=True)
        raise PublishError(f"git am failed: {am.stderr.strip() or am.stdout.strip()}")
    count = int(git.run("rev-list", "--count", f"{base}..HEAD").strip())
    log(f"applied {count} commit(s) from {from_repo}#{number} onto {target_branch}")
    return TakePrResult(
        branch=target_branch,
        number=number,
        title=(pr.get("title") or "").strip(),
        primary_author=primary,
        coauthors=coauthors,
        commits=count,
    )
