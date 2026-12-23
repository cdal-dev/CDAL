"""The "Older game versions" release: its zips and text, and the workflow with a stand-in for gh."""
import os
import subprocess
import textwrap
import zipfile
from pathlib import Path

import pytest

from cdal_tools import binfmt, old_versions, sourcedb

REPO = Path(__file__).resolve().parents[2]
WORKFLOW = REPO / ".github/workflows/old-versions.yml"


@pytest.fixture(scope="module")
def db():
    return sourcedb.load(REPO / "db")


def test_every_known_build_gets_a_zip_with_its_own_data(db, tmp_path):
    zips = old_versions.write(db, REPO, tmp_path / "a", "1234567" + "a" * 33)
    assert {p.name for p in zips} == {f"CDAL-data-{b.build}.zip" for b in db.builds}
    text = (tmp_path / "a/notes.md").read_text(encoding="utf-8")
    assert "commit 1234567." in text
    for b in db.builds:
        with zipfile.ZipFile(tmp_path / "a" / f"CDAL-data-{b.build}.zip") as z:
            assert set(z.namelist()) == {f"CDAL/cdal-{b.build}.cdal", "CDAL/cdal-signatures.cdal", "CDAL/LICENSE",
                                         "CDAL/THIRD_PARTY_NOTICES.md", "CDAL/known-problems.txt"}
            f = binfmt.read(z.read(f"CDAL/cdal-{b.build}.cdal"))
        assert (f.build, f.pe_timestamp, f.size_of_image) == (b.build, b.pe_timestamp, b.size_of_image)
        assert f"`{b.build}`" in text and f"`CDAL-data-{b.build}.zip`" in text
    # The same data gives the same bytes, so the weekly run uploads nothing when nothing changed.
    again = old_versions.write(db, REPO, tmp_path / "b")
    assert [p.read_bytes() for p in zips] == [p.read_bytes() for p in again]


def test_the_tag_is_never_taken_for_a_data_release():
    # Update CDAL.cmd and Companion use the newest published data-* release for a game version they don't know.
    assert not old_versions.TAG.startswith(("data-", "v"))


GH = r'''
sha() { sha256sum "$1" | cut -d' ' -f1; }
git() { echo "$SHA"; }
python() {
  echo "python $*" >> "$CALLS"
  case "$*" in *old-versions*) mkdir -p old-versions; echo one > old-versions/a.zip; echo two > old-versions/b.zip
    echo notes > old-versions/notes.md;; *--sha-for*) echo "clean$SHA";; esac
}
gh() {
  echo "gh[$GH_REPO] $*" >> "$CALLS"
  case "$1 $2" in
    api*) if [ "${API_FAILS:-}" = 1 ]; then echo "HTTP 502" >&2; return 1; fi
      [ -f state ] || return 0
      case "$*" in *.draft) cat state;; *) for f in held/*; do [ -f "$f" ] && echo "sha256:$(sha "$f") $(basename "$f")"; done; return 0;; esac;;
    "release create") echo true > state;;
    "release upload") shift 3; mkdir -p held; for f in "$@"; do [ "$f" = --clobber ] || [ "${UPLOAD_FAILS:-}" = 1 ] || cp "$f" held/; done;;
    "release edit") case "$*" in *--draft=false*) echo false > state;; esac;;
  esac
}
'''


@pytest.fixture
def run(tmp_path):
    if not WORKFLOW.is_file():
        pytest.skip("old-versions.yml is only in the work repository")
    git_bash = Path(os.environ.get("ProgramFiles", "C:/Program Files")) / "Git/bin/bash.exe"
    bash = str(git_bash) if os.name == "nt" and git_bash.is_file() else "bash"
    script = textwrap.dedent(WORKFLOW.read_text(encoding="utf-8").split("        run: |\n", 1)[1])

    def go(**env):
        calls = tmp_path / "calls"
        calls.write_text("")
        base = {"SHA": "abc", "CALLS": calls.as_posix(), "GITHUB_REPOSITORY": "o/work", "PUBLIC_REPO": "o/clean",
                "SCHEDULED": "false", "PUBLISH": "false"}
        try:
            res = subprocess.run([bash, "-c", GH + script], cwd=tmp_path, env={**os.environ, **base, **env},
                                 text=True, capture_output=True, timeout=60)
        except FileNotFoundError:
            pytest.skip("needs bash")
        return res, calls.read_text()
    return go


def test_first_a_draft_then_public_then_only_what_changed(run, tmp_path):
    res, calls = run()
    assert res.returncode == 0, res.stderr
    assert "gh[o/clean] release create old-versions --draft --latest=false --target cleanabc" in calls
    assert "upload old-versions old-versions/a.zip old-versions/b.zip --clobber" in calls
    assert "--draft=false" not in calls and "[o/work]" not in calls
    res, calls = run(PUBLISH="true")
    assert res.returncode == 0, res.stderr
    assert "release create" not in calls and "release upload" not in calls
    assert "release edit old-versions --draft=false --latest=false" in calls   # never GitHub's "latest"
    (tmp_path / "held/b.zip").write_text("older\n")
    res, calls = run(SCHEDULED="true", PUBLISH="")
    assert res.returncode == 0, res.stderr
    assert "upload old-versions old-versions/b.zip --clobber" in calls and "--draft=false" not in calls


@pytest.mark.parametrize("state", [None, "true"])
def test_the_weekly_run_leaves_an_unpublished_release_alone(run, tmp_path, state):
    if state:
        (tmp_path / "state").write_text(state + "\n")
    res, calls = run(SCHEDULED="true", PUBLISH="")
    assert res.returncode == 0, res.stderr
    assert "gh[o/clean] release" not in calls and "python" not in calls


def test_a_failed_request_or_upload_fails_the_run_and_publishes_nothing(run):
    res, calls = run(API_FAILS="1", PUBLISH="true")
    assert res.returncode != 0 and "gh[o/clean] release" not in calls
    res, calls = run(UPLOAD_FAILS="1", PUBLISH="true")
    assert res.returncode != 0 and "Run this workflow again" in res.stdout and "--draft=false" not in calls
