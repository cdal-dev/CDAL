"""Contract numbers: what proves one, what never does, and what the compiled database says.
CDAL and BSX Source-Available License; see LICENSE."""

import json

import pytest

pytest.importorskip("capstone")

from cdal_tools import arguments, binfmt, catalog, cli, contracts, fixture, headergen, pe, repair, sourcedb
from test_arguments import FOUR, OTHER, THREE, THREE_MOVED, db_root, image  # noqa: F401 (db_root is a fixture)

NEW = fixture.TIMESTAMP + 1
# sub rsp, 28h; the three arguments; call OTHER; add rsp, 28h; ret
CALLS = "48 83 EC 28 8B 01 01 D0 44 01 C0 E8 F0 00 00 00 48 83 C4 28 C3"


def with_other(img: pe.Image, code: str) -> pe.Image:
    data = bytearray(img.data)
    raw = bytes.fromhex(code)
    data[OTHER:OTHER + len(raw)] = raw
    return pe.map_image(bytes(data))


def number(db_root, build: str) -> dict:
    return json.loads((db_root / "builds" / f"{build}.json").read_text()).get("contracts", {})


def errors(db_root) -> list[str]:
    return sourcedb.validate(sourcedb.load(db_root), need_fallback=False)


def analyze(db_root, old: pe.Image, new: pe.Image):
    return repair._check_arguments(db_root, "test-2", new, old, "test-1", None, lambda _: None)


def first(db_root) -> None:
    contracts.set_number(sourcedb.load(db_root), "test-1", "1", 1)


def test_a_number_carries_over_in_unchanged_code_only(db_root):  # noqa: F811
    first(db_root)
    _, numbers, left = analyze(db_root, image(THREE), image(THREE, stamp=NEW))
    assert (numbers, left) == ({"1": 1}, []) and number(db_root, "test-2") == {"1": 1}
    assert errors(db_root) == []


def test_new_code_leaves_the_number_unproven_although_the_arguments_fit(db_root):  # noqa: F811
    first(db_root)
    rows, numbers, left = analyze(db_root, image(THREE), image(THREE_MOVED, stamp=NEW))
    assert rows["1"]["result"] == "agrees" and numbers == {} and [s.id for s in left] == [1]
    assert number(db_root, "test-2") == {}
    text = repair.markdown(repair.Analysis(build="test-2", previous="test-1", contracts=numbers, contracts_left=left))
    assert "### Contract numbers" in text and "`Test::Call` (1)" in text


def test_a_change_in_a_function_it_calls_leaves_the_number_unproven(db_root):  # noqa: F811
    old = image(CALLS)
    a, same = arguments.Reader(old), arguments.Reader(image(CALLS, stamp=NEW))
    other = arguments.Reader(with_other(image(CALLS, stamp=NEW), "31 C0 C3"))
    start = 0x1100
    assert len(contracts.code(a, start)) == 2
    assert contracts.code(a, start) == contracts.code(same, start) != contracts.code(other, start)
    assert a.body(start) == other.body(start)  # its own code is the same
    first(db_root)
    assert analyze(db_root, old, with_other(image(CALLS, stamp=NEW), "31 C0 C3"))[1] == {}


def test_a_changed_argument_list_never_keeps_the_number(db_root):  # noqa: F811
    first(db_root)
    rows, numbers, left = analyze(db_root, image(THREE), image(FOUR, passes=4, stamp=NEW))
    assert rows["1"]["result"] == "changed" and numbers == {} and [s.id for s in left] == [1]


def test_the_next_number_needs_two_runs_and_a_reason(db_root):  # noqa: F811
    first(db_root)
    args = ("test-2", "1", 2)
    for more, why in ((("It takes a fourth argument.", 1), "2 independent runs"), (("", 2), "say what changed")):
        with pytest.raises(ValueError, match=why):
            contracts.set_number(sourcedb.load(db_root), *args, *more)
    with pytest.raises(ValueError, match="the next number is 2"):
        contracts.set_number(sourcedb.load(db_root), "test-2", "1", 3, "x", 2)
    with pytest.raises(ValueError, match="2 independent runs"):  # an old number on a build that was not carried
        contracts.set_number(sourcedb.load(db_root), "test-2", "1", 1)
    assert number(db_root, "test-2") == {} and errors(db_root) == []
    db = sourcedb.load(db_root)
    contracts.load_cached(db)
    contracts.set_number(db, *args, "It takes a fourth argument.", 2)
    assert contracts.to_json(db, "1")["number"] == 2  # not what was read before the change
    assert errors(db_root) == []
    db = sourcedb.load(db_root)
    assert "Contract 2, proven on test-2. Since test-2: It takes a fourth argument." in catalog.catalog_md(db)
    row = json.loads(catalog.catalog_json(db))["ids"][0]["contract"]
    assert row["number"] == 2 and row["builds"] == {"test-1": 1, "test-2": 2}
    assert "// Contract 2, proven on test-2." in headergen.cpp_header(db)


def test_layouts_have_numbers_too(db_root, capsys):  # noqa: F811
    run = ["--db", str(db_root), "contracts", "--set", "layout:ItemInfo"]
    assert cli.main([*run, "1", "--build", "test-1"]) == 0
    assert cli.main([*run, "2", "--build", "test-2", "--what", "ItemInfo::price is 8 bytes.", "--agreed-runs", "2"]) == 0
    assert "layout:ItemInfo has contract 2 on test-2" in capsys.readouterr().out
    assert errors(db_root) == []
    with pytest.raises(SystemExit, match="not an ID number"):
        cli.main(["--db", str(db_root), "contracts", "--set", "ItemInfo", "1", "--build", "test-1"])


def test_first_numbers_and_older_builds_from_the_command(db_root, tmp_path):  # noqa: F811
    old, new = tmp_path / "old.bin", tmp_path / "new.bin"
    old.write_bytes(bytes(image(THREE).data))
    new.write_bytes(bytes(image(THREE, stamp=NEW).data))
    analyze(db_root, image(THREE), image(THREE, stamp=NEW))
    assert number(db_root, "test-2") == {}  # nothing starts by itself
    assert cli.main(["--db", str(db_root), "contracts", str(new), "--start", "--write"]) == 0
    assert number(db_root, "test-2") == {"1": 1}  # ID 2 has no argument list
    assert cli.main(["--db", str(db_root), "contracts", str(old), "--compare-image", str(new), "--write"]) == 0
    assert number(db_root, "test-1") == {"1": 1}
    assert contracts.load(db_root)["1"][0]["since"] == "test-1" and errors(db_root) == []


def test_a_new_value_drops_the_number(db_root):  # noqa: F811
    first(db_root)
    contracts.set_number(sourcedb.load(db_root), "test-1", "layout:A", 1)
    for value, kept in ((0x1100, {"1": 1, "layout:A": 1}), (OTHER, {"layout:A": 1})):
        cli._write_build(sourcedb.load(db_root), "test-1", fixture.TIMESTAMP, fixture.SIZE_OF_IMAGE,
                         {1: value, 2: OTHER}, {"source": "t"}, replace=True)
        assert number(db_root, "test-1") == kept
        assert errors(db_root) == []


def test_a_dropped_number_leaves_the_history(db_root):  # noqa: F811
    first(db_root)
    for build, n, what in (("test-1", 1, ""), ("test-2", 2, "x")):
        contracts.set_number(sourcedb.load(db_root), build, "1", n, what, 2)
    cli._write_build(sourcedb.load(db_root), "test-1", fixture.TIMESTAMP, fixture.SIZE_OF_IMAGE,
                     {1: OTHER, 2: 0x1100}, {"source": "t"}, replace=True)
    old, new = contracts.load(db_root)["1"]
    assert "reviewed" not in old and new["reviewed"] == {"test-2": 2} and errors(db_root) == []


@pytest.mark.parametrize("change,fragment", [
    (lambda h, b: b.update({"1": 2}), "2 is not in contracts.json"),
    (lambda h, b: b.update({"1": True}), "is not in contracts.json"),
    (lambda h, b: b.update({"2": 1}), "2: 1 is not in contracts.json"),
    (lambda h, b: h["1"].append({"number": 3, "since": "test-2", "what": "x"}), "without a gap"),
    (lambda h, b: h["1"].append({"number": 2, "since": "test-2", "what": "x"}), "at least 2 agreeing runs"),
    (lambda h, b: h["1"].append({"number": 2, "since": "test-2", "what": "x", "reviewed": {"test-2": 1}}), "at least 2"),
    (lambda h, b: h["1"].append({"number": 2, "since": "test-2", "what": "x", "reviewed": {"test-2": 2}}), "doesn't say so"),
    (lambda h, b: h["1"][0].update(since="test-2"), "says since test-2"),
    (lambda h, b: h.update({"9": [{"number": 1, "since": "test-1", "what": "x"}]}), "must be a function ID"),
    (lambda h, b: h.update({"Layout": [{"number": 1, "since": "test-1", "what": "x"}]}), "a subject is"),
])
def test_validate_refuses_a_bad_record(db_root, change, fragment):  # noqa: F811
    first(db_root)
    history = json.loads((db_root / "contracts.json").read_text())
    build = json.loads((db_root / "builds" / "test-1.json").read_text())
    change(history["contracts"], build["contracts"])
    (db_root / "contracts.json").write_text(json.dumps(history))
    (db_root / "builds" / "test-1.json").write_text(json.dumps(build))
    assert any(fragment in e for e in errors(db_root)), errors(db_root)


def test_an_older_build_never_has_a_higher_number(db_root):  # noqa: F811
    contracts.set_number(sourcedb.load(db_root), "test-2", "layout:A", 1)
    contracts.set_number(sourcedb.load(db_root), "test-1", "layout:A", 2, "x", 2)
    assert any("an older build already has number 2" in e for e in errors(db_root))


def test_the_compiled_file_has_the_numbers(db_root, tmp_path):  # noqa: F811
    first(db_root)
    contracts.set_number(sourcedb.load(db_root), "test-1", "layout:A", 1)
    sourcedb.compile_all(sourcedb.load(db_root), tmp_path / "out")
    read = {f.build: f for f in (binfmt.read(p.read_bytes()) for p in (tmp_path / "out").glob("*.cdal"))}
    assert read["test-1"].contracts == {"1": 1, "layout:A": 1} and read["test-1"].flags & binfmt.FLAG_HAS_CONTRACTS
    assert len(read) == 3 and not any(f.flags & binfmt.FLAG_HAS_CONTRACTS for n, f in read.items() if n != "test-1")


def test_a_damaged_chunk_is_refused():
    raw = fixture.exact_db()
    assert binfmt.read(raw).contracts == {"2": 1, "layout:Actor": 2}
    end = len(raw)  # this file has no checked IDs, so the string table ends it
    for at, value in ((end - 4, 0), (end - 4, 24), (end - 32, 0), (end - 28, 2), (end - 24, 3), (end - 16, 0)):
        bad = bytearray(raw)
        bad[at:at + 4] = value.to_bytes(4, "little")
        with pytest.raises(ValueError, match="contract"):
            binfmt.read(bytes(bad))
    with pytest.raises(ValueError, match="count from 1"):
        binfmt.write(binfmt.CdalFile("x", 1, 1, binfmt.FLAG_HAS_VALUES, [], contracts={"1": 0}))
