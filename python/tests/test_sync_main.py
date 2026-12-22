"""`cdal sync-main`: clashes in generated files are written again, clashes in other files wait for a person."""
import subprocess
from pathlib import Path
from types import SimpleNamespace

import pytest

from cdal_tools import cli, docs_check, sourcedb, sync_main

REPO = Path(__file__).resolve().parents[2]
IDS = "docs/reference/ids.md"


def git(repo: Path, *args: str) -> str:
    return subprocess.run(["git", "-C", str(repo), "-c", "user.name=t", "-c", "user.email=t@users.noreply.github.com",
                           "-c", "commit.gpgsign=false", *args], check=True, capture_output=True, text=True).stdout


def write(repo: Path, files: dict[str, str], message: str) -> None:
    for name, text in files.items():
        (repo / name).parent.mkdir(parents=True, exist_ok=True)
        (repo / name).write_text(text, encoding="utf-8")
    git(repo, "add", "-A")
    git(repo, "commit", "-q", "-m", message)


@pytest.fixture
def repo(tmp_path: Path) -> Path:
    git(tmp_path, "init", "-q", "-b", "main")
    git(tmp_path, "config", "user.name", "t")
    git(tmp_path, "config", "user.email", "t@users.noreply.github.com")
    git(tmp_path, "config", "commit.gpgsign", "false")
    write(tmp_path, {IDS: "0\n", "notes.md": "0\n", "db/a.json": "a\n"}, "Start")
    git(tmp_path, "switch", "-q", "-c", "topic")
    return tmp_path


def regenerate(repo: Path) -> None:
    names = sorted(p.stem for p in (repo / "db").glob("*.json"))
    (repo / IDS).write_text(" ".join(names) + "\n", encoding="utf-8")


def sync(repo: Path) -> bool:
    return sync_main.sync(repo, "main", fetch=False, regenerate=regenerate, log=lambda _: None)


def test_the_list_is_what_gen_writes():
    db = sourcedb.load(REPO / "db")
    written = {p.resolve().relative_to(REPO).as_posix()
               for p in cli._generated(db, SimpleNamespace(include=str(REPO / "include" / "cdal")))}
    assert written == sync_main.GENERATED
    assert set(docs_check.GENERATED) - sync_main.GENERATED == {"studio/app/src/lib/bsx_api_catalog.ts"}


def test_a_clash_in_a_generated_file_is_written_again(repo):
    write(repo, {IDS: "a mine\n", "db/mine.json": "m\n"}, "Mine")
    git(repo, "switch", "-q", "main")
    write(repo, {IDS: "a theirs\n", "db/theirs.json": "t\n"}, "Theirs")
    git(repo, "switch", "-q", "topic")
    assert sync(repo)
    assert (repo / IDS).read_text(encoding="utf-8") == "a mine theirs\n"
    assert not git(repo, "status", "--porcelain")
    assert len(git(repo, "log", "-1", "--format=%P").split()) == 2
    assert not sync(repo)   # nothing left to merge


def test_a_clash_in_another_file_waits_for_a_person(repo):
    write(repo, {IDS: "a mine\n", "notes.md": "mine\n"}, "Mine")
    git(repo, "switch", "-q", "main")
    write(repo, {IDS: "a theirs\n", "notes.md": "theirs\n"}, "Theirs")
    git(repo, "switch", "-q", "topic")
    with pytest.raises(sync_main.SyncError, match="notes.md") as e:
        sync(repo)
    assert IDS not in str(e.value)
    (repo / "notes.md").write_text("both\n", encoding="utf-8")
    git(repo, "add", "notes.md")
    assert sync(repo)
    assert (repo / IDS).read_text(encoding="utf-8") == "a\n"
    assert git(repo, "show", "HEAD:notes.md") == "both\n"


def test_uncommitted_work_is_left_alone(repo):
    (repo / "notes.md").write_text("changed\n", encoding="utf-8")
    with pytest.raises(sync_main.SyncError, match="uncommitted"):
        sync(repo)
