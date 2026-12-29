"""The changelog entries in changes/ (cdal_tools.changes): every one can be read, and collecting them for a release
puts each line where it belongs in CHANGELOG.md."""
import subprocess
from pathlib import Path

import pytest

from cdal_tools import changes, docs_check
from cdal_tools.cli import main

REPO = Path(__file__).resolve().parents[2]
LOG = """# Changelog

Intro.

## Unreleased

- First.
- **Database (`1`-`5`)**:
  - Old IDs.
- Last.

### For maintainers

- Old tool.

## 0.1.0

- **Database (`0`)**: start.
"""


def test_the_entries_in_this_repository_can_be_collected():
    assert not changes.problems(REPO)
    folded = changes.fold((REPO / "CHANGELOG.md").read_text(encoding="utf-8"), changes.load(REPO))
    assert not docs_check.duplicate_database_changelog_entries(folded)


def test_only_files_directly_in_the_folder_are_entries():
    assert changes.is_entry("changes/faster-start.md")
    for path in ("changes/README.md", "changes/a/b.md", "docs/changes/a.md", "changes/a.txt"):
        assert not changes.is_entry(path)


def test_each_line_goes_where_it_belongs():
    out = changes.fold(LOG, {
        "changes/b.md": "- Faster start ([guide](../docs/guides/X.md#start)).\n  - Detail.\n\n"
                        "### For maintainers\n\n- New tool.\n",
        "changes/a.md": "- **Database (`6`-`9`)**: new IDs.\n  - One of them.\n- From a.\n",
    })
    assert out == LOG.replace("  - Old IDs.\n", "  - Old IDs.\n  - **`6`-`9`**: new IDs.\n    - One of them.\n") \
        .replace("- Last.\n", "- Last.\n- From a.\n- Faster start ([guide](docs/guides/X.md#start)).\n  - Detail.\n") \
        .replace("- Old tool.\n", "- Old tool.\n- New tool.\n")
    assert not docs_check.duplicate_database_changelog_entries(out)


def test_two_database_entries_become_one_bullet():
    empty = "# Changelog\n\n## Unreleased\n\n## 0.1.0\n\n- a\n"
    out = changes.fold(empty, {"changes/a.md": "- **Database (`6`)**:\n  - Six.\n", "changes/b.md": "- **Database**:\n  - Seven.\n",
                               "changes/c.md": "- **Database:** Eight.\n"})
    assert out == ("# Changelog\n\n## Unreleased\n\n- **Database (`6`)**:\n  - Six.\n  - Seven.\n  - Eight.\n\n"
                   "## 0.1.0\n\n- a\n")


def test_missing_sections_are_added():
    out = changes.fold("# Changelog\n\n## 0.1.0\n\n- a\n", {"changes/a.md": "### For maintainers\n\n- Tool.\n"})
    assert out == "# Changelog\n\n## Unreleased\n\n### For maintainers\n\n- Tool.\n\n## 0.1.0\n\n- a\n"


@pytest.mark.parametrize("name, text, says", [
    ("a.md", "\n", "no entry"),
    ("a.md", "Just text.\n", "write bullets"),
    ("a.md", "- One.\nNot indented.\n", "write bullets"),
    ("a.md", "## Unreleased\n\n- One.\n", "only heading"),
    ("a.md", "- **Database (`1`)**: a.\n- **Database (`2`)**: b.\n", "one `- **Database"),
    ("My Change.md", "- One.\n", "name the file"),
])
def test_a_file_of_the_wrong_shape_is_refused(tmp_path, name, text, says):
    (tmp_path / "changes").mkdir()
    (tmp_path / "changes" / name).write_text(text, encoding="utf-8")
    found = changes.problems(tmp_path)
    assert len(found) == 1 and says in found[0]


def test_the_command_prints_and_collects(tmp_path, capsys):
    (tmp_path / "changes").mkdir()
    (tmp_path / "CHANGELOG.md").write_text(LOG, encoding="utf-8")
    (tmp_path / "changes" / "README.md").write_text("# Guide\n", encoding="utf-8")
    entry = tmp_path / "changes" / "a.md"
    entry.write_text("- From a.\n", encoding="utf-8")
    assert main(["changelog", "--repo", str(tmp_path)]) == 0
    shown = capsys.readouterr().out
    assert "- From a." in shown and "0.1.0" not in shown and entry.exists()
    assert main(["changelog", "--collect", "--repo", str(tmp_path)]) == 0
    assert not entry.exists() and (tmp_path / "changes" / "README.md").exists()
    assert "- Last.\n- From a.\n" in (tmp_path / "CHANGELOG.md").read_text(encoding="utf-8")
    assert main(["changelog", "--collect", "--repo", str(tmp_path)]) == 0


def test_the_release_notes_warn_about_late_entries(tmp_path, capsys, monkeypatch):
    # An entry that Publish collected after the release was prepared has no file in changes/ any more.
    from cdal_tools import __version__

    monkeypatch.delenv("GITHUB_ACTIONS", raising=False)
    log, out = tmp_path / "CHANGELOG.md", tmp_path / "notes.md"
    command = ["notes", "v" + __version__, "--changelog", str(log), "--out", str(out)]
    log.write_text(f"# Changelog\n\n## Unreleased\n\n- Late.\n  - Detail.\n\n## {__version__}\n\n- In time.\n", encoding="utf-8")
    assert main(command) == 0
    assert "1 changelog bullets are still under Unreleased" in capsys.readouterr().err
    log.write_text(f"# Changelog\n\n## Unreleased\n\n## {__version__}\n\n- In time.\n", encoding="utf-8")
    assert main(command) == 0 and "Unreleased" not in capsys.readouterr().err


def _git(repo, *args):
    return subprocess.run(["git", "-C", str(repo), "-c", "user.name=t", "-c", "user.email=t@t", "-c",
                           "core.autocrlf=false", *args], check=True, capture_output=True, text=True,
                          encoding="utf-8").stdout


@pytest.fixture
def cloned(tmp_path):
    """(the repository on the server, a checkout of it) with one entry waiting on main."""
    server, work = tmp_path / "server.git", tmp_path / "work"
    subprocess.run(["git", "init", "-q", "--bare", "-b", "main", str(server)], check=True)
    subprocess.run(["git", "init", "-q", "-b", "main", str(work)], check=True)
    (work / "changes").mkdir()
    (work / "CHANGELOG.md").write_text(LOG, encoding="utf-8", newline="\n")
    (work / "changes" / "README.md").write_text("# Guide\n", encoding="utf-8", newline="\n")
    (work / "changes" / "a.md").write_text("- From a, \u2705.\n", encoding="utf-8", newline="\n")
    _git(work, "add", "-A")
    _git(work, "commit", "-q", "-m", "Start")
    _git(work, "remote", "add", "origin", str(server))
    _git(work, "push", "-q", "origin", "main")
    return server, work


def test_a_merge_fills_unreleased_on_main(cloned, capsys):
    server, work = cloned
    before = _git(work, "rev-parse", "HEAD")
    assert main(["changelog", "--push-main", "--repo", str(work)]) == 0
    assert "collected 1" in capsys.readouterr().out
    assert _git(server, "show", "main:CHANGELOG.md") == changes.fold(LOG, {"changes/a.md": "- From a, \u2705.\n"})
    assert _git(server, "ls-tree", "-r", "--name-only", "main").split() == ["CHANGELOG.md", "changes/README.md"]
    # Publish copies origin/main next; the checkout itself is untouched.
    assert _git(work, "rev-parse", "origin/main") == _git(server, "rev-parse", "main") != before
    assert _git(work, "rev-parse", "HEAD") == before and not _git(work, "status", "--porcelain")
    # Nothing is waiting any more: no empty commit.
    assert main(["changelog", "--push-main", "--repo", str(work)]) == 0
    assert _git(server, "rev-list", "--count", "main").strip() == "2"


def test_a_merge_during_the_collection_is_kept(cloned, tmp_path, monkeypatch):
    server, work = cloned
    monkeypatch.setattr(changes.time, "sleep", lambda s: None)
    other = tmp_path / "other"
    subprocess.run(["git", "clone", "-q", str(server), str(other)], check=True)
    fold, folds = changes.fold, []

    def fold_while_something_is_merged(text, entries):
        if not folds:
            (other / "changes" / "b.md").write_text("- From b.\n", encoding="utf-8", newline="\n")
            _git(other, "add", "-A")
            _git(other, "commit", "-q", "-m", "Another merge")
            _git(other, "push", "-q", "origin", "main")
        folds.append(list(entries))
        return fold(text, entries)

    monkeypatch.setattr(changes, "fold", fold_while_something_is_merged)
    assert changes.collect_on_main(work) == ["changes/a.md", "changes/b.md"]
    assert folds == [["changes/a.md"], ["changes/a.md", "changes/b.md"]]
    assert _git(server, "log", "--format=%s", "main").split("\n")[1] == "Another merge"


def test_a_refused_push_leaves_origin_main_alone(cloned, monkeypatch):
    # Publish copies origin/main even when this step failed: it must not hold a commit that main lacks.
    from cdal_tools.publish import PublishError

    server, work = cloned
    monkeypatch.setattr(changes.time, "sleep", lambda s: None)
    hook = server / "hooks" / "pre-receive"
    hook.parent.mkdir(exist_ok=True)
    hook.write_text("#!/bin/sh\nexit 1\n", encoding="utf-8", newline="\n")
    hook.chmod(0o755)
    with pytest.raises(PublishError):
        changes.collect_on_main(work)
    assert _git(work, "rev-parse", "origin/main") == _git(server, "rev-parse", "main") == _git(work, "rev-parse", "HEAD")


def test_the_docs_check_takes_a_new_entry(monkeypatch):
    def fake_git(*args):
        if "--name-only" in args:
            return "changes/a.md\ntools/x.ps1\n"
        return "@@ -0,0 +1 @@\n+- From a.\n" if args[-1] == "changes/a.md" else ""
    monkeypatch.setattr(docs_check, "_git", fake_git)
    assert docs_check.has_changelog_entry("base", "head")
    # Removing one, as a release does, is not an entry.
    monkeypatch.setattr(docs_check, "_git", lambda *a: "changes/a.md\n" if "--name-only" in a else "@@ -1 +0,0 @@\n-- From a.\n")
    assert not docs_check.has_changelog_entry("base", "head")
