"""Did a pull request's CI already pass on exactly the files that are on main now? Answers for ci.yml.

A squash or rebase merge puts the files on main that the pull request's CI tested, unless main moved in between.
The Windows job ends with a note of what it tested (`note`): the Git tree of the checkout, which is a hash of every
file, and whether the native build ran. After a push to main, `check` looks for that note on the pull request the
commit came from. Only the same tree, in a run of ci.yml that passed for a pull request from this repository in the
last day, counts. Anything else, an error included, means: run the checks on main.

Run from the repository root (PYTHONPATH=python):
  python -m cdal_tools.ci_tested note --native true      as the last step of the job
  python -m cdal_tools.ci_tested check                   on main; writes tested=true|false to $GITHUB_OUTPUT"""

from __future__ import annotations

import argparse
import json
import os
import re
import subprocess
import sys
import time
import urllib.parse
import urllib.request
from collections.abc import Callable
from datetime import datetime, timedelta, timezone
from pathlib import Path

from . import ci_scope

TITLE = "Tested files"
JOB = "Windows (maintainer's PC)"   # ci.yml's job on the PC
WORKFLOW = ".github/workflows/ci.yml"
MAX_AGE = timedelta(days=1)   # the PC's compiler and Python can change; an old pass says less about them
NOTE = re.compile(r"tree=([0-9a-f]{40}) native=(true|false)")

Api = Callable[[str], object]


def _git(*args: str) -> str:
    return subprocess.run(["git", *args], capture_output=True, text=True, check=True).stdout.strip()


def note(native: bool) -> str:
    """The workflow command that leaves the note on the job, where the check-run API can read it."""
    return f"::notice title={TITLE}::tree={_git('rev-parse', 'HEAD^{tree}')} native={'true' if native else 'false'}"


def _passed_run(api: Api, repo: str, check: dict, now: datetime) -> bool:
    """The check is this repository's ci.yml, run for one of its own pull requests, and it passed in the last day."""
    if check.get("conclusion") != "success" or (check.get("app") or {}).get("slug") != "github-actions":
        return False
    done = datetime.fromisoformat(check["completed_at"].replace("Z", "+00:00"))
    if now - done > MAX_AGE:
        return False
    job = api(f"/repos/{repo}/actions/jobs/{check['id']}")   # a job and its check run have the same ID
    run = api(f"/repos/{repo}/actions/runs/{job['run_id']}")
    return (run["event"] == "pull_request" and run["path"].split("@")[0] == WORKFLOW
            and (run.get("head_repository") or {}).get("full_name") == repo)


def find(api: Api, repo: str, sha: str, tree: str, needs_native: Callable[[], bool], now: datetime) -> tuple[bool, str]:
    """(True, the pull request that proves it) or (False, why main has to be checked)."""
    why = "this commit came from no merged pull request"
    for pull in api(f"/repos/{repo}/commits/{sha}/pulls"):
        if not pull.get("merged_at") or pull["base"]["ref"] != "main":
            continue
        number, head = pull["number"], pull["head"]["sha"]
        why = f"no run of the Windows checks that passed for pull request {number} in the last day tested these files"
        name = urllib.parse.quote(JOB, safe="")
        checks = api(f"/repos/{repo}/commits/{head}/check-runs?check_name={name}&filter=all&per_page=100")["check_runs"]
        for check in checks:
            if not _passed_run(api, repo, check, now):
                continue
            notes = api(f"/repos/{repo}/check-runs/{check['id']}/annotations?per_page=100")
            # The job's last step writes the note, so the last one counts.
            found = [m for n in notes if n.get("title") == TITLE and (m := NOTE.fullmatch(n.get("message") or ""))]
            if not found or found[-1][1] != tree:
                continue
            if found[-1][2] != "true" and needs_native():
                why = f"pull request {number} passed with these files, but without the native build that main needs"
                continue
            return True, f"pull request {number} passed the Windows checks with exactly these files (tree {tree[:12]})"
    return False, why


def _api(token: str) -> Api:
    base = os.environ.get("GITHUB_API_URL", "https://api.github.com")

    def get(path: str) -> object:
        request = urllib.request.Request(base + path, headers={
            "Authorization": f"Bearer {token}", "Accept": "application/vnd.github+json",
            "X-GitHub-Api-Version": "2022-11-28", "User-Agent": "cdal-ci"})
        with urllib.request.urlopen(request, timeout=20) as r:
            return json.load(r)
    return get


def _main_needs_native(base: str) -> bool:
    files = ci_scope.changed_files(base)
    return files is None or ci_scope.needs_native(files, Path(__file__).parent)[0]


def check(api: Api, repo: str, sha: str, base: str, tries: int = 3, wait: float = 5) -> tuple[bool, str]:
    result = False, "no answer"
    for i in range(tries):   # GitHub links a new commit to its pull request a moment after the merge
        if i:
            time.sleep(wait)
        try:
            result = find(api, repo, sha, _git("rev-parse", f"{sha}^{{tree}}"), lambda: _main_needs_native(base),
                          datetime.now(timezone.utc))
        except Exception as exc:   # whatever goes wrong here, main is checked
            result = False, f"couldn't tell ({type(exc).__name__}: {exc})"
        if result[0]:
            break
    return result


def main(argv: list[str] | None = None) -> int:
    ap = argparse.ArgumentParser(prog="python -m cdal_tools.ci_tested", description=__doc__.splitlines()[0])
    sub = ap.add_subparsers(dest="command", required=True)
    p = sub.add_parser("note")
    p.add_argument("--native", required=True, choices=("true", "false"), help="whether the native build ran")
    sub.add_parser("check")
    args = ap.parse_args(argv)
    if args.command == "note":
        print(note(args.native == "true"))
        return 0
    tested, why = check(_api(os.environ["GITHUB_TOKEN"]), os.environ["GITHUB_REPOSITORY"], os.environ["GITHUB_SHA"],
                        os.environ.get("BASE", ""))
    print(f"already tested: {'yes' if tested else 'no'}: {why}")
    if os.environ.get("GITHUB_OUTPUT"):
        with open(os.environ["GITHUB_OUTPUT"], "a", encoding="utf-8") as f:
            f.write(f"tested={'true' if tested else 'false'}\n")
    if os.environ.get("GITHUB_STEP_SUMMARY"):
        with open(os.environ["GITHUB_STEP_SUMMARY"], "a", encoding="utf-8") as f:
            f.write(("The Windows checks are skipped: " if tested else "The Windows checks run: ") + why + ".\n")
    return 0


if __name__ == "__main__":
    sys.exit(main())
