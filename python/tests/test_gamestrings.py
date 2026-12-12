import json
import struct

import pytest

from cdal_tools import cli, discover, fixture, gamestrings, match, pe, sourcedb

F = fixture.MATCH_FUNCTIONS
KOREAN = fixture.MATCH_KOREAN


def _image(text: bytes, new: bool = False) -> pe.Image:
    """The function-matching fixture with Root's string replaced by `text` (already encoded, NUL-terminated)."""
    raw = bytearray(fixture.build_match_image(new))
    s = fixture.MATCH_STRING[new]
    raw[s : s + 0x60] = bytes(0x60)
    raw[s : s + len(text)] = text
    return pe.map_image(bytes(raw))


@pytest.fixture(autouse=True)
def _numpy():
    pytest.importorskip("numpy")


def test_looks_korean_tells_text_from_noise():
    assert gamestrings.looks_korean("아이템 정보를 찾을 수 없다")
    assert gamestrings.looks_korean("[기믹이 하우징 모드 상태인지] IsGimmickHousingMode()")
    # random syllables from packed data, and a lookup table of the alphabet, are not messages
    assert not gamestrings.looks_korean("⼄瑭퐄쿿℆")
    assert not gamestrings.looks_korean("꺐꺘꺠꺨꺰꺸껀껈")
    assert not gamestrings.looks_korean("abc")


@pytest.mark.parametrize("encoding,raw", [
    ("utf-8", KOREAN.encode("utf-8") + b"\0"),
    ("utf-16-le", KOREAN.encode("utf-16-le") + b"\0\0"),
    ("cp949", KOREAN.encode("cp949") + b"\0"),
    ("ascii", b"InventoryInfo _maxSlot\0"),
    ("utf-16-le", "InventoryInfo".encode("utf-16-le") + b"\0\0"),
])
def test_scan_reads_every_encoding_code_points_at(encoding, raw):
    img = _image(raw)
    (s,) = gamestrings.scan(img)
    assert s.encoding == encoding
    assert s.rva == fixture.MATCH_STRING[0]
    assert s.refs == [F["Root"][0] + 4]  # the lea in Root
    assert s.korean == (encoding not in ("ascii",) and "Inventory" not in s.text)


def test_text_nothing_points_at_does_not_count():
    raw = bytearray(fixture.build_match_image(False))
    t = "아무도 쓰지 않는 문자열입니다".encode("utf-16-le") + b"\0\0"
    raw[0x2600 : 0x2600 + len(t)] = t
    img = pe.map_image(bytes(raw))
    assert [s.rva for s in gamestrings.scan(img)] == [fixture.MATCH_STRING[0]]


def test_search_takes_korean_words_and_filters():
    img = _image(KOREAN.encode("utf-16-le") + b"\0\0")
    ss = gamestrings.scan(img)
    assert gamestrings.search(ss, ["아이템"]) == ss
    assert gamestrings.search(ss, ["inventory"]) == []
    assert gamestrings.search(ss, [], encodings=("utf-8",)) == []
    assert gamestrings.search(ss, [], korean_only=True) == ss


def test_topics_are_type_and_member_names():
    assert gamestrings.topics("InventoryInfo의 _maxSlot를 읽어들이는데 실패했다. [Line: %#]") == ["InventoryInfo", "_maxSlot"]


def test_matcher_anchors_on_utf16_strings():
    pytest.importorskip("capstone")
    text = KOREAN.encode("utf-16-le") + b"\0\0"
    old, new = match.load(_image(text)), match.load(_image(text, True))
    (s,) = old.strings[F["Root"][0]]
    assert s.startswith(b"w:") and s[2:].decode("utf-8") == KOREAN
    m = match.match(old, new)
    assert m.pairs[F["Root"][0]].how == "string" and m.pairs[F["Root"][0]].new == F["Root"][1]
    # without UTF-16 the rewritten functions have no anchor at all
    assert not match.match(match.load(_image(text), wide=False), match.load(_image(text, True), wide=False)).pairs


def test_strings_command(tmp_path, capsys):
    exe = tmp_path / "game.exe"
    raw = bytearray(fixture.build_match_image(False))
    t = KOREAN.encode("utf-16-le") + b"\0\0"
    s = fixture.MATCH_STRING[0]
    raw[s : s + 0x60] = bytes(0x60)
    raw[s : s + len(t)] = t
    exe.write_bytes(bytes(raw))
    out = tmp_path / "s.json"
    assert cli.main(["--db", str(tmp_path / "nodb"), "strings", str(exe), "아이템", "--json", str(out)]) == 0
    text = capsys.readouterr().out
    assert "utf-16-le 1 (1 Korean)" in text and KOREAN in text and "no CDAL ID" in text
    got = json.loads(out.read_text(encoding="utf-8"))
    assert got["total"] == 1 and got["strings"][0]["users"][0]["function"] == F["Root"][0]


def test_discover_reports_topics_and_candidates(tmp_path):
    img = _image("InventoryInfo의 _maxSlot를 읽어들이는데 실패했다".encode("utf-8") + b"\0")
    r = discover.run(img, None)
    assert r.counts["utf-8"] == {"all": 1, "korean": 1}
    assert {t.name for t in r.topics} == {"InventoryInfo", "_maxSlot"}
    (c,) = r.candidates
    assert c.function == F["Root"][0] and c.korean == 1
    md = discover.markdown(r)
    assert "`InventoryInfo`" in md and "## Named condition functions" in md
    assert discover.to_json(r)["candidates"][0]["function"] == f"0x{F['Root'][0]:X}"


def _condition_image(*, slots=22, duplicate=None, leaf=True, changed=False):
    """Two sibling tables without RTTI. A 21-slot table ends with the text getter."""
    data = bytearray(fixture.build_match_image(False))
    text = "[전투중인지 체크] CheckBattle()".encode("utf-16-le") + b"\0\0"
    s = fixture.MATCH_STRING[0]
    data[s:s + len(text)] = text
    getter, evaluate = F["Root"][0], F["Big"][0]
    data[getter:getter + 8] = b"\x48\x8d\x05" + struct.pack("<i", s - getter - 7) + (b"\xc3" if leaf else b"\x90")
    shared = [F["Small"][0], F["Inner"][0]] * 10
    following = shared.copy()
    if slots == 21:
        following[0] = evaluate  # Unique destructor at the exact position of a tempting false positive.
    if changed:
        following[5] = following[4]
    entries = (shared + [getter, evaluate])[:slots] + following
    if duplicate is not None:
        entries.append(entries[duplicate])
    for i, addr in enumerate(entries):
        struct.pack_into("<Q", data, 0x2100 + 8 * i, fixture.IMAGE_BASE + addr)
    return pe.map_image(bytes(data))


def test_discover_separates_stripped_condition_candidates_from_rtti_and_getter_ids(tmp_path):
    img = _condition_image()
    db = sourcedb.SourceDB(tmp_path, [sourcedb.Symbol(1, "Test::Getter", "function"),
                                    sourcedb.Symbol(2, "Test::Evaluate", "function")],
                           [sourcedb.Build("test", img.timestamp, img.size_of_image,
                                           {1: sourcedb.BuildValue(F["Root"][0])}, {})], {})
    report = discover.run(img, db)
    (c,) = discover.to_json(report)["conditions"]
    assert c["id"] == "ID 1 Test::Getter"
    assert c["evaluate"] is None and c["evaluate_candidate"] == "0x1300" and c["evaluate_id"] is None
    assert "| `CheckBattle` | `0x1300` |" in discover.markdown(report, conditions=0)
    db.builds[0].values[2] = sourcedb.BuildValue(F["Big"][0])
    report = discover.run(img, db)
    assert report.conditions[0].evaluate_id == "ID 2 Test::Evaluate"
    assert "Evaluate candidate without an ID" not in discover.markdown(report)


@pytest.mark.parametrize("kwargs", [
    {"slots": 21}, {"duplicate": 20}, {"duplicate": 21}, {"leaf": False}, {"changed": True},
])
def test_discover_rejects_ambiguous_or_nonmatching_condition_tables(kwargs):
    (c,) = discover.run(_condition_image(**kwargs)).conditions
    assert c.evaluate is None and c.evaluate_candidate is None and c.evaluate_id is None
