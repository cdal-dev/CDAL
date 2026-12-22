"""The changelog entries in changes/ (cdal_tools.changes): every one can be read, and collecting them for a release
puts each line where it belongs in CHANGELOG.md."""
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
