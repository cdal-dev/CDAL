"""The pitfalls register keeps its shape, so every entry can be found and read the same way: every field, a known
status, and IDs that exist. The entries up to PF-238 are in docs/pitfalls/README.md, numbered in order with an index row
that matches. Later ones have a file each in docs/pitfalls/entries/, numbered after their pull request."""

import json
import re
from pathlib import Path

import pytest

from cdal_tools import pitfalls

REPO = Path(__file__).resolve().parents[2]
REGISTER = REPO / "docs" / "pitfalls" / "README.md"
FIELDS = ["Status", "Kind", "Reported", "Builds", "IDs", "What broke", "Root cause", "Fix or workaround",
          "Check that catches it now", "Lessons"]
CRASH_FIELDS = list(pitfalls.CRASH_FIELDS)  # optional, after Lessons, all three or none
STATUSES = {"fixed", "workaround", "investigating", "open", "not fixable yet"}
KINDS = {"layout", "value", "contract", "hook", "tool", "process", "other mod"}


def _text() -> str:
    return REGISTER.read_text(encoding="utf-8")


def _entries() -> list[tuple[str, int, str, str]]:
    """(PF-NNN, number, title, body) for each entry of the page and of entries/, in order."""
    return [e[:4] for e in pitfalls.sections(REGISTER)]


def _page() -> list[tuple[str, int, str, str]]:
    return [e[:4] for e in pitfalls.sections(REGISTER) if not e[4]]


def _fields(body: str) -> list[tuple[str, str]]:
    return re.findall(r"^- \*\*([^*]+):\*\* (.+)$", body, re.MULTILINE)


def _anchor(heading: str) -> str:
    return re.sub(r"[^a-z0-9 -]", "", heading.lower()).replace(" ", "-")


def test_the_page_is_numbered_in_order_and_takes_no_new_entries():
    assert [n for _, n, _, _ in _page()] == list(range(1, pitfalls.LAST_IN_REGISTER + 1)), \
        "a new entry goes in its own file, docs/pitfalls/entries/PF-<pull request number>-<short-title>.md"


def test_entry_files_have_their_own_number():
    own = [e for e in pitfalls.sections(REGISTER) if e[4]]
    codes = [e[0] for e in own]
    assert len(codes) == len(set(codes)), "two entry files have the same number; add a letter to one (PF-820b)"
    assert all(e[1] > pitfalls.LAST_IN_REGISTER for e in own), "number the file after the pull request in the work repository"


def test_entry_files_are_read_after_the_page(tmp_path):
    (tmp_path / "entries").mkdir()
    page = tmp_path / "README.md"
    page.write_text("# Register\n\n### PF-001: One\n\n- **Status:** fixed\n", encoding="utf-8")
    for name, head in (("PF-1200-later.md", "PF-1200: Later"), ("PF-820b-second.md", "PF-820b: Second"),
                       ("PF-820-first.md", "PF-820: First")):
        (tmp_path / "entries" / name).write_text(f"# {head}\n\n- **Status:** open\n- **IDs:** 7\n", encoding="utf-8")
    entries = pitfalls.load(page)
    assert [e.code for e in entries] == ["PF-001", "PF-820", "PF-820b", "PF-1200"]
    assert entries[1].status == "open" and entries[1].ids == (7,)
    assert pitfalls.anchor(entries[0]) == "pf-001-one" and pitfalls.anchor(entries[1]) == pitfalls.ENTRIES_ANCHOR
    assert [e.code for e in pitfalls.search(entries, ["7"], active=True)] == ["PF-1200", "PF-820b", "PF-820"]
    assert [e.code for e in pitfalls.search(entries, ["first"])] == ["PF-820"]
    (tmp_path / "entries" / "PF-820-first.md").write_text("# PF-821: First\n", encoding="utf-8")
    with pytest.raises(ValueError, match="# PF-820: <title>"):
        pitfalls.load(page)
    (tmp_path / "entries" / "PF-820-first.md").rename(tmp_path / "entries" / "first.md")
    with pytest.raises(ValueError, match="pull request number"):
        pitfalls.load(page)


def test_every_entry_has_every_field():
    for pf, _, _, body in _entries():
        names = [k for k, _ in _fields(body)]
        assert names in (FIELDS, FIELDS + CRASH_FIELDS), \
            f"{pf}: give these fields in this order: {', '.join(FIELDS)}, then {', '.join(CRASH_FIELDS)} or none of those (has {names})"
        values = dict(_fields(body))
        assert values["Status"] in STATUSES, f"{pf}: status must be one of {sorted(STATUSES)}"
        assert values["Kind"] in KINDS, f"{pf}: kind must be one of {sorted(KINDS)}"
        assert all(v.strip() for v in values.values()), f"{pf}: a field is empty"


def test_the_index_matches_the_entries():
    text = _text()
    rows = re.findall(r"^\| \[(PF-\d{3})\]\(#([^)]+)\) \| (.+?) \| (.+?) \| (.+?) \|$", text, re.MULTILINE)
    entries = _page()
    assert [r[0] for r in rows] == [pf for pf, _, _, _ in entries], "the index needs one row per entry, in order"
    for (pf, anchor, title, kind, status), (_, _, heading, body) in zip(rows, entries):
        values = dict(_fields(body))
        assert title == heading, f"{pf}: the index title differs from the heading"
        assert anchor == _anchor(f"{pf}: {heading}"), f"{pf}: the index link should be #{_anchor(pf + ': ' + heading)}"
        assert (kind, status) == (values["Kind"], values["Status"]), f"{pf}: the index kind or status differs"


def test_named_ids_exist():
    lock = json.loads((REPO / "db" / "ids.lock.json").read_text(encoding="utf-8"))["ids"]
    for pf, _, _, body in _entries():
        ids = dict(_fields(body))["IDs"]
        if ids == "none":
            continue
        for part in ids.split(","):
            n = part.strip()
            assert n.isdigit(), f"{pf}: list IDs as numbers separated by commas, or write none ({n!r})"
            assert n in lock, f"{pf}: ID {n} isn't in db/ids.lock.json"


def test_no_local_paths_or_people():
    text = "\n".join([_text(), *(f"{title}\n{body}" for _, _, title, body in _entries())])
    assert not re.search(r"[A-Za-z]:\\\\|[A-Za-z]:\\[A-Za-z]|/mnt/|/home/|%TEMP%", text), \
        "keep local paths out of the register (lab provenance belongs in the PR, not the docs)"
    assert "@" not in text, "name people by their role (a mod author, a beta tester), not by handle or email"


GAME_SIG = "`build=1.0.0.4014 exc=0xC0000005 at=exe+0xB49B213`"


def _register(tmp_path: Path, *crash: tuple[str, str, str]) -> list[pitfalls.Entry]:
    text = "# Register\n"
    for i, values in enumerate(crash, 1):
        text += f"\n### PF-{i:03}: Entry {i}, one\n\n- **Status:** fixed\n- **Lessons:** x\n"
        text += "".join(f"- **{k}:** {v}\n" for k, v in zip(CRASH_FIELDS, values) if v)
    path = tmp_path / "README.md"
    path.write_text(text, encoding="utf-8")
    return pitfalls.load(path)


def test_known_problems_lists_each_crash_signature(tmp_path):
    text = pitfalls.known_problems(_register(
        tmp_path, (GAME_SIG, "BSX 0.7.1", "It crashes."), ("", "", ""),
        ("`exc=0xC0000005 at=My Mod.asi+0x10 pe=AABBCCDD:00010000`, `build=1.0.0.4090 exc=0xC0000094 at=exe+0x0`",
         "not fixed", "Remove My Mod.")))
    lines = text.splitlines()
    assert lines[0] == pitfalls.KNOWN_PROBLEMS_HEADER
    assert [x.split("\t") for x in lines if not x.startswith("#")] == [
        ["PF-001", GAME_SIG.strip("`"), "BSX 0.7.1", "pf-001-entry-1-one", "It crashes."],
        ["PF-003", "exc=0xC0000005 at=My Mod.asi+0x10 pe=AABBCCDD:00010000", "not fixed", "pf-003-entry-3-one", "Remove My Mod."],
        ["PF-003", "build=1.0.0.4090 exc=0xC0000094 at=exe+0x0", "not fixed", "pf-003-entry-3-one", "Remove My Mod."]]


@pytest.mark.parametrize("values, error", [
    ((GAME_SIG, "", "It crashes."), "give all of"),
    (("exc=0xC0000005 at=exe+0x10", "not fixed", "x"), "write Crash signatures as"),
    (("`exc=0xC0000005 at=exe+0x10`", "not fixed", "x"), "needs build="),
    (("`build=1.0.0.4014 exc=0xC0000005 at=Mod.asi+0x10`", "not fixed", "x"), "needs pe="),
    (("`build=1.0.0.4014 exc=0xC0000005 at=outside`", "not fixed", "x"), "outside every module"),
    (("`build=1.0.0.4014 cdal=0.9.0/0123456789ab bsx=none exc=0xC0000005 at=exe+0x10`", "not fixed", "x"), "leave out"),
    (("`build=1.0.0.4014 exc=0xC0000005 at=exe+0x0010`", "not fixed", "x"), "copy the crash signature"),
    ((GAME_SIG, "0.7.1", "x"), "Fixed in must be"),
    ((GAME_SIG, "not fixed", "See [this](x)."), "plain text"),
    ((GAME_SIG, "not fixed", "x" * 201), "at most 200"),
])
def test_a_loose_crash_signature_is_refused(tmp_path, values, error):
    with pytest.raises(ValueError, match=error):
        pitfalls.known_problems(_register(tmp_path, values))


def test_two_entries_cant_share_a_crash_signature(tmp_path):
    one = (GAME_SIG, "not fixed", "x")
    with pytest.raises(ValueError, match="PF-001 already has"):
        pitfalls.known_problems(_register(tmp_path, one, one))


def test_the_known_problems_file_is_up_to_date_and_links_exist():
    text = pitfalls.known_problems(pitfalls.load(REGISTER))
    assert (REPO / "docs" / "reference" / pitfalls.KNOWN_PROBLEMS_FILE).read_text(encoding="utf-8") == text
    anchors = set(re.findall(r"^\| \[PF-\d{3}\]\(#([^)]+)\)", _text(), re.MULTILINE))
    assert "\n## Entries in their own files\n" in _text() and _anchor("Entries in their own files") == pitfalls.ENTRIES_ANCHOR
    anchors.add(pitfalls.ENTRIES_ANCHOR)
    assert {x.split("\t")[3] for x in text.splitlines() if not x.startswith("#")} <= anchors


def test_players_get_the_known_problems_file():
    # A signature the game writes and the report tool reads: the same names in the same order.
    writer = (REPO / "src" / "cdal_hooks.cpp").read_text(encoding="utf-8")
    assert 'Signature: build=%s cdal=%s%s%s bsx=%s exc=0x%08lX at=%s%s"' in writer
    for name in ("release.yml", "data-release.yml"):  # not in the public repository
        flow = REPO / ".github" / "workflows" / name
        if flow.is_file():
            assert "docs/reference/known-problems.txt" in flow.read_text(encoding="utf-8"), name
    assert "'known-problems.txt'" in (REPO / "tools" / "update-data.ps1").read_text(encoding="utf-8"), \
        "Uninstall CDAL must remove the file too"
