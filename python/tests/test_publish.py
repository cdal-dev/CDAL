"""`cdal publish`: the copy from the work repository's main to the clean repository."""

from __future__ import annotations

import os
import re
import subprocess
from pathlib import Path

import pytest

from cdal_tools import publish
from cdal_tools import cli
from cdal_tools.cli import main

ME = ("Ratty123", "11791151+Ratty123@users.noreply.github.com")


def git(repo: Path, *args: str, env: dict | None = None) -> str:
    e = dict(os.environ)
    e.update({"GIT_CONFIG_GLOBAL": os.devnull, "GIT_CONFIG_SYSTEM": os.devnull})
    e.update(env or {})
    return subprocess.run(["git", "-C", str(repo), *args], check=True, capture_output=True, text=True, env=e).stdout


def commit(repo: Path, message: str, files: dict[str, str | None], who: tuple[str, str] = ME,
           date: str = "2026-11-01T10:00:00+00:00") -> str:
    for name, text in files.items():
        path = repo / name
        if text is None:
            path.unlink()
        else:
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_text(text, encoding="utf-8")
    git(repo, "add", "-A")
    env = {"GIT_AUTHOR_NAME": who[0], "GIT_AUTHOR_EMAIL": who[1], "GIT_AUTHOR_DATE": date,
           "GIT_COMMITTER_NAME": "GitHub", "GIT_COMMITTER_EMAIL": "noreply@github.com", "GIT_COMMITTER_DATE": date}
    git(repo, "commit", "-q", "--allow-empty", "-m", message, env=env)
    return git(repo, "rev-parse", "HEAD").strip()


@pytest.fixture
def repos(tmp_path: Path) -> tuple[Path, Path]:
    work, clean = tmp_path / "work", tmp_path / "clean.git"
    work.mkdir()
    git(work, "init", "-q", "-b", "main")
    subprocess.run(["git", "init", "-q", "--bare", "-b", "main", str(clean)], check=True)
    commit(work, "Old MIT commit (#1)", {"README.md": "old\n", "LICENSE": "MIT\n"})
    commit(work, "Change the licence (#2)", {"README.md": "new\n", "LICENSE": "source-available\n"})
    return work, clean


def log(clean: Path, fmt: str = "%s") -> list[str]:
    return git(clean, "log", f"--format={fmt}", "main").splitlines()


def quiet(_: str) -> None:
    pass


def test_start_makes_one_commit_without_history(repos):
    work, clean = repos
    res = publish.start(work, str(clean), source="main", version="0.7.1", log=quiet)
    assert res.pushed and len(res.copied) == 1
    assert log(clean) == ["CDAL 0.7.1: start of this repository"]
    assert git(clean, "rev-list", "--count", "main").strip() == "1"
    # The same files as the work repository's newest commit, and none of its history.
    assert git(clean, "rev-parse", "main^{tree}") == git(work, "rev-parse", "main^{tree}")
    assert log(clean, "%an <%ae> / %cn <%ce>") == [f"{ME[0]} <{ME[1]}> / {ME[0]} <{ME[1]}>"]
    with pytest.raises(publish.PublishError, match="already has commits"):
        publish.start(work, str(clean), source="main", log=quiet)


def test_sync_needs_a_started_repository(repos):
    work, clean = repos
    with pytest.raises(publish.PublishError, match="--start"):
        publish.sync(work, str(clean), source="main", log=quiet)


def test_sync_copies_each_new_commit_once(repos):
    work, clean = repos
    publish.start(work, str(clean), source="main", log=quiet)
    a = commit(work, "Studio: link hooks to named patterns (#277)\n\nBody line.\n\n"
                     "Co-authored-by: Claude <noreply@anthropic.com>\n"
                     "Claude-Session: https://claude.ai/code/session_x\n", {"a.txt": "a\n"},
               date="2026-11-02T10:00:00+00:00")
    b = commit(work, "Remove a file", {"README.md": None}, date="2026-11-03T10:00:00+00:00")
    res = publish.sync(work, str(clean), source="main", log=quiet)
    assert [w for w, _, _ in res.copied] == [a, b] and res.pushed
    assert log(clean) == ["Remove a file", "Studio: link hooks to named patterns", "CDAL: start of this repository"]
    # Messages keep their body and lose the Claude lines; authors and dates carry over; trees are identical.
    body = git(clean, "show", "-s", "--format=%B", "main~1")
    assert body.strip() == "Studio: link hooks to named patterns\n\nBody line."
    # Compared as seconds: newer Git prints a UTC date with "Z", older with "+00:00".
    assert log(clean, "%at")[:2] == git(work, "log", "-2", "--format=%at", "main").splitlines()
    assert log(clean, "%at")[1] == "1793613600"   # 2026-11-02T10:00:00Z
    assert git(clean, "rev-parse", "main^{tree}") == git(work, "rev-parse", "main^{tree}")
    assert git(clean, "rev-parse", "main~1^{tree}") == git(work, "rev-parse", "main~1^{tree}")
    assert "noreply@github.com" not in "".join(log(clean, "%ce"))
    # Running it again copies nothing.
    again = publish.sync(work, str(clean), source="main", log=quiet)
    assert again.copied == [] and not again.pushed and again.head == res.head
    # And the mapping back works, for a release tag.
    assert publish.sha_for(work, str(clean), a) == git(clean, "rev-parse", "main~1").strip()
    with pytest.raises(publish.PublishError, match="not in the clean repository"):
        publish.sha_for(work, str(clean), "main~3")


def test_another_author_address_stops_the_copy(repos):
    work, clean = repos
    publish.start(work, str(clean), source="main", log=quiet)
    before = log(clean, "%H")
    commit(work, "Fine", {"a.txt": "a\n"})
    commit(work, "Not fine", {"b.txt": "b\n"}, who=("Someone", "someone@example.com"))
    with pytest.raises(publish.PublishError, match="noreply"):
        publish.sync(work, str(clean), source="main", log=quiet)
    assert log(clean, "%H") == before   # nothing half-copied


def test_private_words_stop_the_copy(repos):
    work, clean = repos
    words = publish.private_words("Secretname, x, secret@example.com")
    assert words == ["Secretname", "secret@example.com"]   # too-short entries are ignored
    # In the first commit's files.
    commit(work, "Add a note", {"notes.txt": "written by SECRETNAME\n"})
    with pytest.raises(publish.PublishError, match="notes.txt"):
        publish.start(work, str(clean), source="main", words=words, log=quiet)
    commit(work, "Take it out", {"notes.txt": "written by the maintainer\n"})
    publish.start(work, str(clean), source="main", words=words, log=quiet)
    # Removing the word is fine; adding it, in a line, a file name or a message, is not.
    commit(work, "Mail", {"x.txt": "secret@example.com\n"})
    with pytest.raises(publish.PublishError, match="added line") as e:
        publish.sync(work, str(clean), source="main", words=words, log=quiet)
    assert "secret@example.com" not in str(e.value)        # the error never repeats the word
    commit(work, "Mail removed", {"x.txt": "nothing\n"})
    with pytest.raises(publish.PublishError):                # the commit that added it is still in the way
        publish.sync(work, str(clean), source="main", words=words, log=quiet)


def test_private_word_in_a_message_or_file_name(repos):
    work, clean = repos
    words = ["Secretname"]
    publish.start(work, str(clean), source="main", words=words, log=quiet)
    commit(work, "Thanks secretname", {"a.txt": "a\n"})
    with pytest.raises(publish.PublishError, match="message"):
        publish.sync(work, str(clean), source="main", words=words, log=quiet)
    git(work, "reset", "-q", "--hard", "HEAD~1")
    commit(work, "A file", {"secretname.txt": "a\n"})
    with pytest.raises(publish.PublishError, match="file name"):
        publish.sync(work, str(clean), source="main", words=words, log=quiet)


def test_left_out_paths_never_reach_the_clean_repository(repos):
    work, clean = repos
    commit(work, "Private folder", {"private/notes.md": "x\n", "tools/a.ps1": "a\n"})
    out = ("private/",)
    publish.start(work, str(clean), source="main", exclude=out, log=quiet)
    assert "private" not in git(clean, "ls-tree", "-r", "--name-only", "main")
    commit(work, "Both", {"private/notes.md": "y\n", "tools/a.ps1": "b\n"})
    commit(work, "Only private", {"private/more.md": "z\n"})
    res = publish.sync(work, str(clean), source="main", exclude=out, log=quiet)
    assert [t for _, _, t in res.copied] == ["Both"] and res.skipped == 1   # "Only private" has nothing to copy
    names = git(clean, "ls-tree", "-r", "--name-only", "main").split()
    assert "tools/a.ps1" in names and not [n for n in names if n.startswith("private")]
    assert publish.sync(work, str(clean), source="main", exclude=out, log=quiet).copied == []


def test_maintainer_automation_is_left_out_by_default():
    for path in ("command-center/", "tools/mod-watch.ps1", "tools/patch-watch.ps1", ".github/workflows/publish.yml"):
        assert path in publish.EXCLUDE
    assert () in publish.EXCLUDE_BEFORE          # the clean repository was started with nothing left out
    # What players, authors and contributors use stays.
    for kept in ("tools/", "python/", "docs/", "studio/", "tools/update-data.ps1", ".github/workflows/ci.yml"):
        assert kept not in publish.EXCLUDE


def test_nexus_scan_records_are_left_out(repos, tmp_path):
    """The records of CDAL's scan of other people's mods stay in the work repository; db/credits.json goes along."""
    work, clean = repos
    records = {"db/compat/1-mod.json": "{}\n", "db/compat-code-reviews.json": "{}\n",
               "db/compat-site-reviews.json": "{}\n", "db/nexus-patch.json": "{}\n"}
    commit(work, "Records", {**records, "db/credits.json": '{"mods": []}\n'})
    publish.start(work, str(clean), source="main", log=quiet)
    files = git(clean, "ls-tree", "-r", "--name-only", "main").split()
    assert "db/credits.json" in files and not set(records) & set(files)
    for rel in records:
        p = tmp_path / "sdk" / rel
        p.parent.mkdir(parents=True, exist_ok=True)
        p.write_text("{}", encoding="utf-8")
    assert set(publish.prune_excluded(tmp_path / "sdk")) >= {"db/compat/", "db/nexus-patch.json"}
    assert not list((tmp_path / "sdk" / "db").iterdir())


def test_public_documents_say_nothing_about_who_was_left_out():
    """Documents and ID texts that everyone reads don't mention requests to be left out (docs/maintainers/NEXUS.md)."""
    repo = Path(__file__).resolve().parents[2]
    said = re.compile(r"asked (?:not )?to be (?:left out|named|listed)|opted-out author|excluded author|"
                      r"excluding an author|excluded .{0,20}by request|\"scrub", re.I)
    hits = []
    for rel in git(repo, "ls-files", "*.md", "db/*.json", "docs/*.json").splitlines():
        if rel.startswith(publish.EXCLUDE) or not (repo / rel).is_file():
            continue
        text = (repo / rel).read_text(encoding="utf-8")
        if rel == publish.CHANGELOG:
            text = publish.public_changelog(text)
        hits += [f"{rel}: {m.group(0)}" for m in said.finditer(text)]
    assert not hits, hits


def test_a_commit_that_changes_only_left_out_paths_is_not_copied(repos):
    work, clean = repos
    out = ("private/",)
    commit(work, "Start", {"private/watch.ps1": "1\n", "tools/a.ps1": "a\n"})
    publish.start(work, str(clean), source="main", exclude=out, log=quiet)
    commit(work, "Mod watch: tune it", {"private/watch.ps1": "2\n"})
    res = publish.sync(work, str(clean), source="main", exclude=out, log=quiet)
    assert res.copied == [] and not res.pushed   # its files equal the clean head, so there is nothing to copy
    commit(work, "A real change", {"tools/a.ps1": "b\n"})
    commit(work, "Mod watch: again", {"private/watch.ps1": "3\n"})
    res = publish.sync(work, str(clean), source="main", exclude=out, log=quiet)
    assert [t for _, _, t in res.copied] == ["A real change"] and res.skipped == 1
    assert log(clean) == ["A real change", "CDAL: start of this repository"]
    # Resumes after the skipped commit, and the tag lookup still finds a skipped commit's clean commit.
    assert publish.sync(work, str(clean), source="main", exclude=out, log=quiet).copied == []
    assert publish.sha_for(work, str(clean), "main", exclude=out) == git(clean, "rev-parse", "main").strip()


def test_a_longer_leave_out_list_takes_the_folder_out_of_main(repos):
    work, clean = repos
    commit(work, "Maintainer app", {"command-center/app.rs": "x\n", "tools/a.ps1": "a\n"})
    publish.start(work, str(clean), source="main", exclude=(), log=quiet)
    commit(work, "Copied with the old list", {"tools/a.ps1": "b\n"})
    publish.sync(work, str(clean), source="main", exclude=(), before=(), log=quiet)
    assert "command-center/app.rs" in git(clean, "ls-tree", "-r", "--name-only", "main").split()
    old_tip = git(work, "rev-parse", "main").strip()
    out, before = ("command-center/",), ((),)
    # Nothing new yet: the copy still finds where it is, through the old list.
    assert publish.sync(work, str(clean), source="main", exclude=out, before=before, log=quiet).copied == []
    commit(work, "First under the new list", {"tools/a.ps1": "c\n"})
    res = publish.sync(work, str(clean), source="main", exclude=out, before=before, log=quiet)
    assert len(res.copied) == 1
    names = git(clean, "ls-tree", "-r", "--name-only", "main").split()
    assert "tools/a.ps1" in names and not [n for n in names if n.startswith("command-center")]
    commit(work, "Second", {"tools/a.ps1": "d\n"})
    assert len(publish.sync(work, str(clean), source="main", exclude=out, before=before, log=quiet).copied) == 1
    # A release of a commit from before the change still finds its clean commit.
    assert publish.sha_for(work, str(clean), old_tip, exclude=out, before=before)
    # Without the old list the copy can't tell where it is, which is why EXCLUDE_BEFORE keeps it.
    with pytest.raises(publish.PublishError):
        publish.sha_for(work, str(clean), old_tip, exclude=out, before=())


CHANGES = """# Changelog

## Unreleased

- For players.

### For maintainers

- The mod watch got faster.

### Fixed

- A fix.

## 0.1.0

- First.

### For maintainers

- Old maintainer note.
"""


def test_strip_maintainer_notes():
    out = publish.strip_maintainer_notes(CHANGES)
    assert "mod watch" not in out and "Old maintainer note" not in out
    assert "- For players.\n\n### Fixed\n\n- A fix.\n\n## 0.1.0\n\n- First.\n" in out
    assert publish.strip_maintainer_notes(out) == out


def test_the_clean_changelog_has_no_maintainer_notes(repos):
    work, clean = repos
    commit(work, "Changelog", {"CHANGELOG.md": CHANGES})
    publish.start(work, str(clean), source="main", exclude=(), log=quiet)
    text = git(clean, "show", "main:CHANGELOG.md")
    assert "mod watch" not in text and "- A fix." in text
    assert "mod watch" in (work / "CHANGELOG.md").read_text(encoding="utf-8")   # the work repository keeps them
    commit(work, "Next", {"CHANGELOG.md": CHANGES.replace("- For players.", "- For players.\n- More.")})
    publish.sync(work, str(clean), source="main", exclude=(), log=quiet)
    assert "- More." in git(clean, "show", "main:CHANGELOG.md")


def test_changelog_entries_are_copied_without_their_maintainer_notes(repos):
    work, clean = repos
    commit(work, "Changelog", {"CHANGELOG.md": CHANGES, "changes/README.md": "# Guide\n"})
    publish.start(work, str(clean), source="main", exclude=(), log=quiet)
    start = git(clean, "rev-parse", "main")
    # Only about the maintainer's tools: nothing to copy.
    commit(work, "Tool", {"changes/tool.md": "### For maintainers\n\n- The mod watch.\n"})
    publish.sync(work, str(clean), source="main", exclude=(), log=quiet)
    assert git(clean, "rev-parse", "main") == start
    commit(work, "Both", {"changes/both.md": "- For players.\n\n### For maintainers\n\n- The mod watch.\n",
                          "changes/plain.md": "- Plain.\n"})
    publish.sync(work, str(clean), source="main", exclude=(), log=quiet)
    assert git(clean, "ls-tree", "--name-only", "main", "changes/").split() == \
        ["changes/README.md", "changes/both.md", "changes/plain.md"]
    assert git(clean, "show", "main:changes/both.md") == "- For players.\n"
    assert git(clean, "show", "main:changes/plain.md") == "- Plain.\n"
    assert publish.sync(work, str(clean), source="main", exclude=(), log=quiet).copied == []


def test_the_collected_changelog_is_copied_like_any_commit(repos, tmp_path):
    # What the Publish workflow does after a merge: collect on main, then copy origin/main.
    from cdal_tools import changes

    work, clean = repos
    server = tmp_path / "server.git"
    subprocess.run(["git", "init", "-q", "--bare", "-b", "main", str(server)], check=True)
    git(work, "config", "core.autocrlf", "input")  # the commits hold LF, also when the test runs on Windows
    git(work, "remote", "add", "origin", str(server))
    commit(work, "Changelog", {"CHANGELOG.md": "# Changelog\n\n## Unreleased\n\n## 0.8.0\n\n- Old.\n"})
    publish.start(work, str(clean), source="main", exclude=(), log=quiet)

    def merge_and_publish(title, files):
        commit(work, title, files)
        git(work, "push", "-q", "origin", "main")
        assert changes.collect_on_main(work)
        git(work, "merge", "-q", "--ff-only", "origin/main")
        return publish.sync(work, str(clean), source="origin/main", exclude=(), log=quiet)

    # Only about the maintainer's tools: neither the merge nor the collection leaves anything to copy.
    start = git(clean, "rev-parse", "main")
    merge_and_publish("Tool", {"changes/tool.md": "### For maintainers\n\n- The mod watch.\n"})
    assert git(clean, "rev-parse", "main") == start
    assert "The mod watch" in git(work, "show", "origin/main:CHANGELOG.md")
    merge_and_publish("Both", {"changes/both.md": "- For players.\n\n### For maintainers\n\n- The lab.\n"})
    assert log(clean)[:2] == ["Collect the new changelog entries", "Both"]
    text = git(clean, "show", "main:CHANGELOG.md")
    assert "- For players." in text and "The lab" not in text and "The mod watch" not in text
    assert "changes/" not in git(clean, "ls-tree", "-r", "--name-only", "main")
    assert publish.sync(work, str(clean), source="origin/main", exclude=(), log=quiet).copied == []


def test_a_clean_repository_copied_with_the_notes_takes_the_new_rule(repos):
    work, clean = repos
    commit(work, "Changelog", {"CHANGELOG.md": CHANGES})
    # A copy made before the rule: the whole CHANGELOG.md.
    tree = git(work, "rev-parse", "main^{tree}").strip()
    old = git(work, "commit-tree", tree, "-m", "start", env={"GIT_AUTHOR_NAME": ME[0], "GIT_AUTHOR_EMAIL": ME[1],
              "GIT_AUTHOR_DATE": "2026-11-01T10:00:00+00:00",
              "GIT_COMMITTER_NAME": ME[0], "GIT_COMMITTER_EMAIL": ME[1]}).strip()
    git(work, "push", "-q", "--no-verify", str(clean), f"{old}:refs/heads/main")
    assert publish.sync(work, str(clean), source="main", exclude=(), before=((),), log=quiet).copied == []
    commit(work, "Next", {"a.txt": "a\n"})
    publish.sync(work, str(clean), source="main", exclude=(), before=((),), log=quiet)
    assert "mod watch" not in git(clean, "show", "main:CHANGELOG.md")


def test_nexus_mod_list_commits_are_copied_at_most_once_a_day(repos):
    work, clean = repos
    publish.start(work, str(clean), source="main", exclude=(), log=quiet)

    def mod_list(n: int, when: str) -> None:
        commit(work, f"Nexus mod list: pages {n}", {"docs/reference/compat/a.md": f"{n}\n", "db/compat/a.json": f"{n}\n"},
               date=when)

    def sync():
        return publish.sync(work, str(clean), source="main", exclude=(), log=quiet)

    mod_list(1, "2026-11-15T01:00:00+00:00")
    assert [t for _, _, t in sync().copied] == ["Nexus mod list: pages 1"]   # the first one goes at once
    mod_list(2, "2026-11-15T07:00:00+00:00")
    res = sync()
    assert res.copied == [] and res.waiting == 1 and not res.pushed
    mod_list(3, "2026-11-15T13:00:00+00:00")
    assert sync().copied == []
    mod_list(4, "2026-11-16T02:00:00+00:00")                                 # 25 h after pages 1
    assert [t for _, _, t in sync().copied] == ["Nexus mod list: pages 4"]   # one commit for 2, 3 and 4
    assert git(clean, "show", "main:docs/reference/compat/a.md") == "4\n"
    mod_list(5, "2026-11-16T08:00:00+00:00")
    assert sync().copied == []
    commit(work, "A real change", {"tools/a.ps1": "a\n"}, date="2026-11-16T09:00:00+00:00")
    # A waiting mod list goes first, under its own message, so the real change's commit holds only its own files.
    assert [t for _, _, t in sync().copied] == ["Nexus mod list: pages 5", "A real change"]
    assert git(clean, "diff", "--name-only", "main~1", "main").split() == ["tools/a.ps1"]
    assert git(clean, "show", "main:docs/reference/compat/a.md") == "5\n"
    assert sync().copied == []


def test_release_notes_leave_out_the_maintainer_notes():
    notes = cli.release_notes(CHANGES.replace("## Unreleased", "## 0.2.0"), "v0.2.0")
    assert notes == "- For players.\n\n### Fixed\n\n- A fix.\n"


def test_a_hand_made_commit_in_the_clean_repository_stops_the_copy(repos, tmp_path):
    work, clean = repos
    publish.start(work, str(clean), source="main", log=quiet)
    other = tmp_path / "other"
    subprocess.run(["git", "clone", "-q", str(clean), str(other)], check=True)
    commit(other, "By hand", {"hand.txt": "x\n"})
    git(other, "push", "-q", "origin", "HEAD:main")
    commit(work, "Next", {"a.txt": "a\n"})
    with pytest.raises(publish.PublishError, match=r"'By hand'\) isn't a copy of a commit on main.*take-pr <number>"):
        publish.sync(work, str(clean), source="main", log=quiet)


def _pull_request_merged_there(clean: Path, tmp_path: Path) -> str:
    other = tmp_path / "other"
    subprocess.run(["git", "clone", "-q", str(clean), str(other)], check=True)
    commit(other, "Fix a typo (#48)", {"README.md": "fixed\n"}, who=("A", "1+a@users.noreply.github.com"),
           date="2026-11-05T10:00:00+00:00")
    git(other, "push", "-q", "origin", "HEAD:main")
    return git(other, "rev-parse", "HEAD").strip()


def test_a_pull_request_merged_in_the_clean_repository_is_named_at_once(repos, tmp_path, monkeypatch):
    # PF-202: this took up to 54 minutes, comparing every commit of main by every left-out list there has been
    work, clean = repos
    publish.start(work, str(clean), source="main", log=quiet)
    head = _pull_request_merged_there(clean, tmp_path)
    for i in range(6):
        commit(work, f"Next {i}", {"a.txt": f"{i}\n"}, date=f"2026-11-0{i + 2}T12:00:00+00:00")
    compared = []
    real = publish._candidate_trees
    monkeypatch.setattr(publish, "_candidate_trees", lambda g, rev, lists: compared.append(len(lists)) or real(g, rev, lists))
    monkeypatch.setattr(publish, "RECENT", 3)
    with pytest.raises(publish.PublishError, match=rf"{head[:8]}.*take-pr 48.*rebase"):
        publish.sync(work, str(clean), source="main", log=quiet)
    assert compared == [2, 2, 2]   # only the newest commits, by today's rules
    # Brought to main under another date (a rebased pull request), the copy goes on from there.
    commit(work, "Take the typo fix", {"README.md": "fixed\n", "a.txt": None}, date="2026-11-09T10:00:00+00:00")
    after = commit(work, "Go on", {"b.txt": "b\n"}, date="2026-11-10T10:00:00+00:00")
    res = publish.sync(work, str(clean), source="main", log=quiet)
    assert [w for w, _, _ in res.copied] == [after]


def test_a_left_out_list_that_changed_without_its_history_is_named(repos):
    work, clean = repos
    commit(work, "Two files", {"keep.txt": "k\n", "drop.txt": "d\n"}, date="2026-11-02T10:00:00+00:00")
    publish.start(work, str(clean), source="main", exclude=(), log=quiet)
    commit(work, "Next", {"a.txt": "a\n"}, date="2026-11-03T10:00:00+00:00")
    publish.sync(work, str(clean), source="main", exclude=(), before=(), log=quiet)
    with pytest.raises(publish.PublishError, match="EXCLUDE_BEFORE"):
        publish.sync(work, str(clean), source="main", exclude=("drop.txt",), before=(), log=quiet)


def test_a_credit_line_with_a_private_address_is_not_copied():
    keep = "Co-authored-by: Bob <7+bob@users.noreply.github.com>\nSigned-off-by: dependabot[bot] <support@github.com>"
    text = f"Title\n\nBody\n\nCo-authored-by: Ann <ann@example.com>\n{keep}\nSigned-off-by: Ann <ann@example.com>\n"
    assert publish.clean_message(text) == f"Title\n\nBody\n\n{keep}\n"


def test_a_private_word_or_path_inside_a_binary_file_stops_the_copy(repos):
    work, clean = repos
    publish.start(work, str(clean), source="main", log=quiet)
    path = work / "tool.bin"
    for data, message in ((b"\0\1\2" + "made by SecretName".encode("utf-16-le"), "private word is in tool.bin"),
                          (b"\0\1\2C:\\Users\\someone\\src\\tool.pdb\0", "local path is in tool.bin")):
        path.write_bytes(data)
        commit(work, "Add a tool", {})
        with pytest.raises(publish.PublishError, match=message):
            publish.sync(work, str(clean), source="main", words=["secretname"], log=quiet)
        git(work, "reset", "-q", "--hard", "HEAD~1")
    path.write_bytes(b"\0\1\2 nothing here \0")
    commit(work, "Add a tool", {})
    assert len(publish.sync(work, str(clean), source="main", words=["secretname"], log=quiet).copied) == 1


def test_a_copy_racing_another_copy_job_starts_again(repos, monkeypatch):
    # Publish and Data release both copy after a push that changes db/. When the other job pushes the same
    # commits first, our push is refused; the next try starts from the new head and finds nothing to copy.
    work, clean = repos
    publish.start(work, str(clean), source="main", log=quiet)
    commit(work, "Next", {"a.txt": "a\n"})
    monkeypatch.setattr(publish, "PUSH_WAIT", 0)
    real, raced = publish._Git.run, []

    def run(self, *args, **kw):
        if args[0] == "push" and not raced:
            raced.append(True)
            publish._sync(work, str(clean), source="main", words=None, exclude=publish.EXCLUDE,
                          before=publish.EXCLUDE_BEFORE, token=None, dry_run=False, log=quiet)
            raise publish.PublishError("git push failed: cannot lock ref 'refs/heads/main'")
        return real(self, *args, **kw)

    monkeypatch.setattr(publish._Git, "run", run)
    lines: list[str] = []
    res = publish.sync(work, str(clean), source="main", log=lines.append)
    assert raced and res.copied == [] and not res.pushed
    assert log(clean) == ["Next", "CDAL: start of this repository"]
    assert any("trying again" in line for line in lines)


def test_a_push_that_keeps_failing_still_fails(repos, monkeypatch):
    work, clean = repos
    publish.start(work, str(clean), source="main", log=quiet)
    commit(work, "Next", {"a.txt": "a\n"})
    monkeypatch.setattr(publish, "PUSH_WAIT", 0)
    real, tries = publish._Git.run, []

    def run(self, *args, **kw):
        if args[0] == "push":
            tries.append(True)
            raise publish.PublishError("git push failed: fatal error in commit_refs_rules")
        return real(self, *args, **kw)

    monkeypatch.setattr(publish._Git, "run", run)
    with pytest.raises(publish.PublishError, match="commit_refs_rules"):
        publish.sync(work, str(clean), source="main", log=quiet)
    assert len(tries) == publish.PUSH_TRIES


def test_clean_message():
    assert publish.clean_message("Title (#12)\r\n\r\nBody (#3) stays\r\n\r\n---\r\n"
                                 "_Generated by [Claude Code](https://claude.ai/code)_\r\n") == "Title\n\nBody (#3) stays\n"
    assert publish.clean_message("Title\n\nCo-authored-by: Someone Else <else@users.noreply.github.com>\n") == \
        "Title\n\nCo-authored-by: Someone Else <else@users.noreply.github.com>\n"
    assert publish.remote_url("cdal-dev/CDAL") == "https://github.com/cdal-dev/CDAL.git"
    assert publish.remote_url("/some/path.git") == "/some/path.git"


def test_cli(repos, capsys, monkeypatch):
    work, clean = repos
    monkeypatch.setenv("WORDS", "Secretname")
    base = ["publish", "--repo", str(work), "--to", str(clean), "--source", "main", "--words-env", "WORDS"]
    assert main(base) == 1 and "--start" in capsys.readouterr().err
    assert main(base + ["--start", "--dry-run"]) == 0
    assert "dry run" in capsys.readouterr().out
    assert main(base + ["--start"]) == 0
    capsys.readouterr()
    commit(work, "Next (#9)", {"a.txt": "a\n"})
    assert main(base) == 0
    assert "1 commit(s) copied" in capsys.readouterr().out
    assert main(["publish", "--repo", str(work), "--to", str(clean), "--sha-for", "main"]) == 0
    assert capsys.readouterr().out.strip() == git(clean, "rev-parse", "main").strip()


def test_expanding_exclude_keeps_base_matching_with_stripped_notes_and_removes_newly_excluded(repos):
    work, clean = repos
    commit(work, "Start state", {"CHANGELOG.md": CHANGES, "keep.txt": "1\n", "drop/tool.py": "secret\n"})
    publish.start(work, str(clean), source="main", exclude=(), log=quiet)
    assert "drop/tool.py" in git(clean, "ls-tree", "-r", "--name-only", "main").splitlines()
    commit(work, "Next", {"keep.txt": "2\n"})
    publish.sync(work, str(clean), source="main", exclude=("drop/",), before=((),), log=quiet)
    clean_files = git(clean, "ls-tree", "-r", "--name-only", "main").splitlines()
    assert "drop/tool.py" not in clean_files and "keep.txt" in clean_files
    assert "mod watch" not in git(clean, "show", "main:CHANGELOG.md")


def test_hardcoded_local_paths_stop_the_copy(repos):
    work, clean = repos
    commit(work, "Ok example", {"docs/ex.md": "Use `C:\\Users\\<name>\\AppData`.\n"})
    publish.start(work, str(clean), source="main", log=quiet)
    before = log(clean, "%H")
    for bad in (
        {"a.md": "See C:\\Users\\jdoe\\notes.txt\n"},
        {"b.ps1": '$slot = "D:\\CLAUDETEST\\CDAL\\.work\\GAME-SLOT.txt"\n'},
        {"c.json": '{"result": "Cannot find OneDrive\\Backups\\CDAL\\mod.asi"}\n'},
    ):
        commit(work, "Bad local path", bad)
        with pytest.raises(publish.PublishError, match="hardcoded local path"):
            publish.sync(work, str(clean), source="main", log=quiet)
        assert log(clean, "%H") == before
        git(work, "reset", "--hard", "HEAD~1")
    commit(work, "Allowed test fixture", {".github/workflows/scripts.yml": "path: C:\\Users\\jdoe\\x\n"})
    assert publish.sync(work, str(clean), source="main", log=quiet).pushed


def test_real_public_tree_has_no_local_paths():
    repo = Path(__file__).resolve().parents[2]
    excl = [e.rstrip("/") for e in publish.EXCLUDE]
    tracked = git(repo, "ls-files").splitlines()
    binary_ext = {".png", ".jpg", ".ico", ".svg", ".cdal", ".bin", ".exe", ".dll", ".woff2"}
    hits = []
    for rel in tracked:
        if any(rel == e or rel.startswith(e + "/") for e in excl):
            continue
        if rel.startswith(publish._LOCAL_PATH_SKIP):
            continue
        fp = repo / rel
        if not fp.is_file() or fp.suffix.lower() in binary_ext:
            continue
        text = fp.read_text(encoding="utf-8", errors="replace")
        if rel == publish.CHANGELOG:
            text = publish.strip_maintainer_notes(text)
        for i, line in enumerate(text.splitlines(), 1):
            if publish._LOCAL_PATH.search(line):
                hits.append(f"{rel}:{i}: {line.strip()[:120]}")
    assert not hits, "Hardcoded local paths in files copied to the public repo:\n" + "\n".join(hits)


def test_compat_opt_out_is_excluded_from_public_repo(repos):
    work, clean = repos
    commit(work, "Opt-out list", {"db/compat-opt-out.json": '{"authors":[{"name":"Someone","scrub":true}]}\n',
                                   "db/status-exclusions.json": '{"authors":[],"mods":[1]}\n',
                                   "docs/maintainers/NEXUS.md": "# Internal\n",
                                   "db/keep.json": "{}\n"})
    publish.start(work, str(clean), source="main", log=quiet)
    files = git(clean, "ls-tree", "-r", "--name-only", "main").splitlines()
    assert "db/compat-opt-out.json" not in files
    assert "db/status-exclusions.json" not in files
    assert "docs/maintainers/NEXUS.md" not in files
    assert "db/keep.json" in files
    commit(work, "Opt-out change only", {"db/compat-opt-out.json": '{"authors":[{"name":"Other","scrub":true}]}\n',
                                          "db/status-exclusions.json": '{"authors":["X"],"mods":[]}\n',
                                          "docs/maintainers/NEXUS.md": "# Updated\n"})
    before = log(clean, "%H")
    res = publish.sync(work, str(clean), source="main", log=quiet)
    assert not res.pushed and log(clean, "%H") == before


def test_internal_bsx_docs_are_excluded_from_public_repo(repos):
    work, clean = repos
    internal = {
        "bsx/STATUS.md": "# Status\n",
        "bsx/lua/COVERAGE.md": "# Coverage\n",
        "bsx/lua/recipes/r1-interact.md": "# R1\n",
        "bsx/overlay/TRACE.md": "# Trace\n",
        "bsx/lua/READS_CONTRACT.md": "# Reads\n",
        "bsx/lua/CHANGES_CONTRACT.md": "# Changes\n",
        "bsx/STAT_CHANGE.md": "# Stat\n",
        "bsx/STAT_CHANGE_CALLERS.tsv": "a\tb\n",
        "bsx/STAT_CHANGE_WRAPPERS.tsv": "a\tb\n",
        "bsx/examples/bsx_selftest/TRACE.md": "# Selftest trace\n",
    }
    public = {
        "bsx/README.md": "# BSX\n",
        "bsx/lua/README.md": "# Lua\n",
        "bsx/EVENTS.md": "# Events\n",
        "bsx/COSAVE.md": "# CoSave\n",
        "bsx/overlay/README.md": "# Overlay\n",
    }
    commit(work, "BSX docs", {**internal, **public})
    publish.start(work, str(clean), source="main", log=quiet)
    files = set(git(clean, "ls-tree", "-r", "--name-only", "main").splitlines())
    for path in internal:
        assert path not in files
    for path in public:
        assert path in files
    commit(work, "Internal BSX doc update only", {"bsx/STATUS.md": "# Updated\n", "bsx/lua/COVERAGE.md": "# Updated\n"})
    before = log(clean, "%H")
    res = publish.sync(work, str(clean), source="main", log=quiet)
    assert not res.pushed and log(clean, "%H") == before


def test_pre_public_changelog_sections_are_dropped_in_clean_repo(repos):
    work, clean = repos
    full = (
        "# Changelog\n\nIntro.\n\n## Unreleased\n\n"
        "## 0.8.0\n\n- Public release item.\n\n### For maintainers\n\n- Internal tool.\n\n"
        "## 0.7.8\n\n- Pre-public item.\n\n## 0.2.1\n\n- Earliest.\n"
    )
    commit(work, "Prepare 0.8.0", {"CHANGELOG.md": full})
    publish.start(work, str(clean), source="main", exclude=(), log=quiet)
    pub_text = git(clean, "show", "main:CHANGELOG.md")
    assert "## Unreleased" in pub_text
    assert "## 0.8.0" in pub_text and "- Public release item." in pub_text
    assert "Internal tool." not in pub_text
    assert "## 0.7.8" not in pub_text and "Pre-public item." not in pub_text
    assert "## 0.2.1" not in pub_text and "Earliest." not in pub_text
    assert publish.public_changelog(pub_text) == pub_text
    assert "## 0.7.8" in (work / "CHANGELOG.md").read_text(encoding="utf-8")


def test_external_contributor_noreply_and_human_coauthor_preserve_github_credit(repos):
    work, clean = repos
    publish.start(work, str(clean), source="main", log=quiet)
    alice = ("Alice", "4242+alice@users.noreply.github.com")
    commit(work, "External fix (#44)", {"a.txt": "from alice\n"}, who=alice, date="2026-11-04T10:00:00+00:00")
    commit(
        work,
        "Squash with maintainer polish (#45)\n\n"
        "Co-authored-by: Alice <4242+alice@users.noreply.github.com>\n"
        "Co-authored-by: Claude <noreply@anthropic.com>\n",
        {"b.txt": "polished\n"},
        who=ME,
        date="2026-11-05T10:00:00+00:00",
    )
    res = publish.sync(work, str(clean), source="main", log=quiet)
    assert res.pushed and len(res.copied) == 2
    assert log(clean, "%an <%ae>")[:2] == [f"{ME[0]} <{ME[1]}>", f"{alice[0]} <{alice[1]}>"]
    squashed_msg = git(clean, "show", "-s", "--format=%B", "main")
    assert "Co-authored-by: Alice <4242+alice@users.noreply.github.com>" in squashed_msg
    assert "anthropic.com" not in squashed_msg


def test_private_word_in_author_name_or_email_stops_the_copy(repos):
    work, clean = repos
    words = ["Secretname"]
    publish.start(work, str(clean), source="main", words=words, log=quiet)
    before = log(clean, "%H")
    commit(work, "Ok title", {"a.txt": "a\n"}, who=("Secretname", "99+user@users.noreply.github.com"))
    with pytest.raises(publish.PublishError, match="author contains a private word") as exc:
        publish.sync(work, str(clean), source="main", words=words, log=quiet)
    assert "Secretname" not in str(exc.value)
    assert log(clean, "%H") == before


def test_pr_identities_and_rewrite_patch_authors_produce_publishable_commits(repos):
    work, clean = repos
    publish.start(work, str(clean), source="main", log=quiet)

    # Simulate an external fork branch with non-noreply emails and mixed linked/unlinked commits.
    base_sha = git(work, "rev-parse", "main").strip()
    git(work, "checkout", "-q", "-b", "fork-pr")
    c1 = commit(work, "First PR commit", {"pr1.txt": "1\n"}, who=("Alice Dev", "alice@example.com"),
                date="2026-11-06T10:00:00+00:00")
    c2 = commit(work, "Unlinked local email", {"pr2.txt": "2\n"}, who=("Alice Local", "dev@local"),
                date="2026-11-06T11:00:00+00:00")
    c3 = commit(work, "Second contributor commit", {"pr3.txt": "3\n"}, who=("Bob Helper", "bob@example.org"),
                date="2026-11-06T12:00:00+00:00")
    c4 = commit(work, "Bot formatting", {"pr4.txt": "4\n"}, who=("fmt-bot", "bot@example.com"),
                date="2026-11-06T13:00:00+00:00")
    patch = git(work, "format-patch", "--stdout", f"{base_sha}..HEAD")

    pr_doc = {"number": 77, "title": "Add PR files", "user": {"id": 4242, "login": "alice", "name": "Alice"}}
    commits_doc = [
        {"sha": c1, "author": {"id": 4242, "login": "alice"}, "commit": {"author": {"name": "Alice Dev"}}},
        {"sha": c2, "author": None, "commit": {"author": {"name": "Alice Local"}}},
        {"sha": c3, "author": {"id": 7777, "login": "bob"}, "commit": {"author": {"name": "Bob Helper"}}},
        {"sha": c4, "author": {"id": 9999, "login": "some-bot[bot]"}, "commit": {"author": {"name": "fmt-bot"}}},
    ]
    primary, by_sha, coauthors = publish.pr_identities(pr_doc, commits_doc)
    assert primary == ("Alice Dev", "4242+alice@users.noreply.github.com")
    assert by_sha[c1] == primary
    assert by_sha[c2] == primary
    assert by_sha[c3] == ("Bob Helper", "7777+bob@users.noreply.github.com")
    assert c4 not in by_sha
    assert coauthors == [("Bob Helper", "7777+bob@users.noreply.github.com")]

    rewritten = publish.rewrite_patch_authors(patch, by_sha, primary)
    git(work, "switch", "-q", "main")
    git(work, "switch", "-q", "-c", "take-77", "main")
    subprocess.run(
        ["git", "-C", str(work), "am", "--3way"],
        input=rewritten,
        text=True,
        encoding="utf-8",
        check=True,
        capture_output=True,
        env={**os.environ, "GIT_CONFIG_GLOBAL": os.devnull, "GIT_CONFIG_SYSTEM": os.devnull,
             "GIT_COMMITTER_NAME": ME[0], "GIT_COMMITTER_EMAIL": ME[1]},
    )
    git(work, "switch", "-q", "main")
    git(work, "merge", "-q", "--ff-only", "take-77")

    res = publish.sync(work, str(clean), source="main", log=quiet)
    assert res.pushed and len(res.copied) == 4
    assert log(clean, "%an <%ae>")[:4] == [
        "Alice Dev <4242+alice@users.noreply.github.com>",
        "Bob Helper <7777+bob@users.noreply.github.com>",
        "Alice Dev <4242+alice@users.noreply.github.com>",
        "Alice Dev <4242+alice@users.noreply.github.com>",
    ]


def test_base_deduplicates_redundant_exclude_lists(repos, monkeypatch):
    work, clean = repos
    publish.start(work, str(clean), source="main", log=quiet)
    commit(work, "Plain file", {"a.txt": "1\n"})
    real = publish._Git.run
    read_trees = 0

    def counting_run(self, *args, **kw):
        nonlocal read_trees
        if args and args[0] == "read-tree":
            read_trees += 1
        return real(self, *args, **kw)

    monkeypatch.setattr(publish._Git, "run", counting_run)
    res = publish.sync(work, str(clean), source="main", log=quiet)
    assert len(res.copied) == 1
    assert read_trees == 0


def test_nexus_scanner_modules_and_tests_are_excluded_from_public_repo(repos, tmp_path):
    work, clean = repos
    internal = {
        "python/cdal_tools/nexus.py": "# nexus\n",
        "python/cdal_tools/nexus_cli.py": "# nexus cli\n",
        "python/cdal_tools/mod_review.py": "# mod review\n",
        "python/cdal_tools/code_reviews.py": "# code reviews\n",
        "python/tests/test_nexus.py": "# test nexus\n",
        "python/tests/test_mod_review.py": "# test mod review\n",
        "python/tests/test_code_reviews.py": "# test code reviews\n",
    }
    public = {
        "python/cdal_tools/cli.py": "# cli\n",
        "python/cdal_tools/compat.py": "# compat\n",
        "python/cdal_tools/site.py": "# site\n",
        "python/tests/test_tools.py": "# test tools\n",
    }
    commit(work, "Add Nexus scanner modules", {**internal, **public})
    publish.start(work, str(clean), source="main", log=quiet)
    files = set(git(clean, "ls-tree", "-r", "--name-only", "main").splitlines())
    for path in internal:
        assert path not in files
    for path in public:
        assert path in files
    commit(work, "Nexus scanner change only", {"python/cdal_tools/nexus.py": "# updated\n"})
    before = log(clean, "%H")
    res = publish.sync(work, str(clean), source="main", log=quiet)
    assert not res.pushed and log(clean, "%H") == before

    # SDK staging helper removes all EXCLUDE paths while keeping public files.
    stage = tmp_path / "sdk"
    for rel, text in {**internal, **public, "docs/maintainers/NEXUS.md": "# internal\n"}.items():
        p = stage / rel
        p.parent.mkdir(parents=True, exist_ok=True)
        p.write_text(text, encoding="utf-8")
    removed = publish.prune_excluded(stage)
    assert "python/cdal_tools/nexus.py" in removed
    assert "docs/maintainers/NEXUS.md" in removed
    for path in internal:
        assert not (stage / path).exists()
    for path in public:
        assert (stage / path).exists()
