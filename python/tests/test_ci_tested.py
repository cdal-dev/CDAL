"""ci.yml skips the Windows run on main only for files that a pull request's run has just passed with."""
from __future__ import annotations

import re
import subprocess
from datetime import datetime, timedelta, timezone
from pathlib import Path

import pytest

from cdal_tools import ci_tested

ROOT = Path(__file__).resolve().parents[2]
REPO, NOW, TREE, OTHER = "me/work", datetime(2026, 1, 2, 12, tzinfo=timezone.utc), "a" * 40, "b" * 40


class GitHub:
    """The few answers `find` reads, for one merged pull request whose Windows run passed an hour ago."""

    def __init__(self, tree=TREE, native="true"):
        self.pulls = [{"number": 7, "merged_at": "2026-01-02T11:30:00Z", "base": {"ref": "main"}, "head": {"sha": "head"}}]
        self.check = {"id": 5, "conclusion": "success", "completed_at": "2026-01-02T11:00:00Z",
                      "app": {"slug": "github-actions"}}
        self.run = {"event": "pull_request", "path": ".github/workflows/ci.yml", "head_repository": {"full_name": REPO}}
        self.notes = [{"title": "", "message": "a warning of the runner's"},
                      {"title": "Tested files", "message": f"tree={tree} native={native}"}]

    def __call__(self, path):
        path = path.split("?")[0].removeprefix(f"/repos/{REPO}/")
        return {"commits/new/pulls": self.pulls, "commits/head/check-runs": {"check_runs": [self.check]},
                "actions/jobs/5": {"run_id": 9}, "actions/runs/9": self.run, "check-runs/5/annotations": self.notes}[path]


def skips(api, needs_native=True):
    return ci_tested.find(api, REPO, "new", TREE, lambda: needs_native, NOW)[0]


def test_the_same_files_are_not_tested_twice():
    assert skips(GitHub())


def test_other_files_are_tested():
    assert not skips(GitHub(tree=OTHER))   # main moved between the pull request's run and the merge


def test_a_run_without_the_native_build_counts_only_when_main_needs_none():
    assert not skips(GitHub(native="false"), needs_native=True)
    assert skips(GitHub(native="false"), needs_native=False)


def test_the_last_note_counts():
    api = GitHub()
    api.notes.append({"title": "Tested files", "message": f"tree={OTHER} native=true"})
    assert not skips(api)


@pytest.mark.parametrize("change", [
    lambda a: a.pulls.clear(),                                          # pushed straight to main
    lambda a: a.pulls[0].update(merged_at=None),
    lambda a: a.pulls[0].update(base={"ref": "other"}),
    lambda a: a.check.update(conclusion="failure"),
    lambda a: a.check.update(conclusion="skipped"),                     # a draft
    lambda a: a.check.update(app={"slug": "someone-else"}),
    lambda a: a.check.update(completed_at=(NOW - timedelta(days=2)).isoformat()),
    lambda a: a.run.update(event="workflow_dispatch"),
    lambda a: a.run.update(path=".github/workflows/other.yml"),
    lambda a: a.run.update(head_repository={"full_name": "fork/work"}),
    lambda a: a.notes.clear(),                                          # a run from before the note existed
    lambda a: a.notes[1].update(message=f"tree={TREE}"),
])
def test_anything_else_is_tested(change):
    api = GitHub()
    change(api)
    assert not skips(api)


def test_an_error_means_the_checks_run(monkeypatch):
    monkeypatch.setattr(ci_tested, "_git", lambda *a: TREE)

    def broken(path):
        raise OSError("GitHub is down")
    done, why = ci_tested.check(broken, REPO, "new", "old", tries=2, wait=0)
    assert not done and "GitHub is down" in why


def test_a_pull_request_linked_a_moment_later_is_found(monkeypatch):
    monkeypatch.setattr(ci_tested, "_git", lambda *a: TREE)
    api = GitHub()
    api.check["completed_at"] = datetime.now(timezone.utc).isoformat()
    answers = iter([[], api.pulls])
    assert ci_tested.check(lambda p: next(answers) if p.endswith("/pulls") else api(p), REPO, "new", "old", wait=0)[0]


def test_the_note_names_the_tree_of_the_checkout():
    if subprocess.run(["git", "rev-parse", "HEAD"], cwd=ROOT, capture_output=True).returncode:
        pytest.skip("not a git checkout")
    tree = subprocess.run(["git", "rev-parse", "HEAD^{tree}"], cwd=ROOT, capture_output=True, text=True, check=True).stdout.strip()
    line = ci_tested.note(True)
    assert line == f"::notice title={ci_tested.TITLE}::tree={tree} native=true"
    assert ci_tested.NOTE.fullmatch(line.rsplit("::", 1)[1])


def test_ci_yml_runs_the_checks_unless_the_proof_is_there():
    text = (ROOT / ci_tested.WORKFLOW).read_text(encoding="utf-8")
    first, home = re.search(r"(?ms)^  already-tested:\n(.*?)^  home:\n(.*?)^  database:\n", text).groups()
    assert f"name: {ci_tested.JOB}\n" in home
    # !cancelled() lets it run after a skipped or failed first job; an output that never came isn't 'true'.
    assert "!cancelled()" in home and "needs.already-tested.outputs.tested != 'true'" in home
    assert "github.event_name == 'push'" in first and "write" not in first
    # The note is the job's last step, so only a job that passed everything before it leaves one.
    last = home.rstrip().split("\n      - ")[-1]
    assert "cdal_tools.ci_tested note" in last and "if:" not in last
