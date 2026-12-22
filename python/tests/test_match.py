import json

import pytest

from cdal_tools import cli, fixture, match, pe
from cdal_tools.pattern import parse_ops, resolve_signature
from cdal_tools.sourcedb import Signature, Symbol

F = fixture.MATCH_FUNCTIONS


@pytest.fixture
def images():
    pytest.importorskip("capstone")
    pytest.importorskip("numpy")
    return pe.map_image(fixture.build_match_image(False)), pe.map_image(fixture.build_match_image(True))


def test_program_reads_calls_and_utf8_strings(images):
    old = match.load(images[0])
    assert old.callees[F["Root"][0]] == {F["Small"][0], F["Big"][0]}
    assert old.callers[F["Inner"][0]] == {F["Big"][0]}
    # The Korean message survives as UTF-8: it anchors Root like an English one would.
    (text,) = old.strings[F["Root"][0]]
    assert text.decode("utf-8").endswith(fixture.MATCH_KOREAN)


def test_matches_rewritten_functions_from_one_string(images):
    old, new = match.load(images[0]), match.load(images[1])
    logs = []
    m = match.match(old, new, log=logs.append)
    assert {o: p.new for o, p in m.pairs.items()} == {a: b for a, b in F.values()}
    assert m.pairs[F["Root"][0]].how == "string"
    assert all(m.pairs[F[n][0]].how == "calls" for n in ("Small", "Big", "Inner"))
    assert logs[0].startswith("anchors: 1 functions")


def test_known_pairs_are_anchors(images):
    old, new = match.load(images[0]), match.load(images[1])
    m = match.match(old, new, known=[F["Big"]])
    assert m.pairs[F["Big"][0]].how in ("known", "known+string")
    assert m.pairs[F["Inner"][0]].new == F["Inner"][1]


def test_find_places_each_kind(images):
    old, new = match.load(images[0]), match.load(images[1])
    m = match.match(old, new)
    md = match._disassembler()
    f = match.find(md, m, Symbol(1, "M::Small", "function"), F["Small"][0])
    assert (f.value, f.confidence) == (F["Small"][1], "medium")
    # the call in Big: the code around it changed (another register), the call is still the call
    f = match.find(md, m, Symbol(2, "M::Big_call", "code"), F["Big"][0] + 9)
    assert f.value == F["Big"][1] + 9 and "aligned" in f.evidence
    f = match.find(md, m, Symbol(3, "M::sGlobal", "data"), fixture.MATCH_GLOBAL[0])
    assert (f.value, f.confidence) == (fixture.MATCH_GLOBAL[1], "medium")
    assert f.evidence == "1 of 1 matched functions that use it agree"
    # the struct offset moved from 0x30 to 0x38: read from the matching instruction's operand
    sig = Signature("48 8B 05 ?? ?? ?? ?? 48 8B 48 30", ["read u8 10"])
    f = match.find(md, m, Symbol(4, "M::Field", "offset", signatures=[sig]), 0x30)
    assert (f.value, f.site, f.read) == (0x38, F["Small"][1] + 7, "read u8 3")


def test_unmatched_function_says_why(images):
    old, new = match.load(images[0]), match.load(images[1])
    m = match.Matching(old, new)  # nothing matched
    f = match.find(match._disassembler(), m, Symbol(1, "M::Small", "function"), F["Small"][0])
    assert f.value is None and f.confidence == "none" and "no match" in f.evidence


def test_site_in_repeated_code_takes_the_same_occurrence():
    pytest.importorskip("capstone")
    w = ["a", "b", "c"]
    assert match._occurrences(["x", "a", "b", "c", "y", "a", "b", "c"], w) == [1, 5]
    assert match._occurrences(["a", "b"], w) == []


def test_suggest_falls_back_to_the_matcher(tmp_path, capsys, images):
    old_img, new_img = fixture.build_match_image(False), fixture.build_match_image(True)
    ref, new = tmp_path / "ref.exe", tmp_path / "new.exe"
    ref.write_bytes(old_img)
    new.write_bytes(new_img)

    def hexs(b):
        return " ".join(f"{x:02X}" for x in b)

    a = F["Small"][0]
    syms = [
        (1, "Match::Small", "function", hexs(old_img[a:a + 11]), []),
        (2, "Match::sGlobal", "data", "48 8B 05 ?? ?? ?? ?? 48 8B 48 30", ["rip 3 7"]),
        (3, "Match::Field", "offset", "48 8B 05 ?? ?? ?? ?? 48 8B 48 30", ["read u8 10"]),
        (4, "Match::Root", "function", hexs(old_img[F["Root"][0]:F["Root"][0] + 4]) + " 48 8D 0D", []),
    ]
    db = tmp_path / "db"
    (db / "symbols").mkdir(parents=True)
    (db / "builds").mkdir()
    (db / "symbols" / "m.json").write_text(json.dumps({"symbols": [
        {"id": i, "name": n, "kind": k, "signatures": [{"pattern": p, "ops": o}]} for i, n, k, p, o in syms]}))
    (db / "ids.lock.json").write_text(json.dumps({"ids": {str(i): {"name": n, "kind": k} for i, n, k, *_ in syms}}))
    old_values = {1: a, 2: fixture.MATCH_GLOBAL[0], 3: 0x30, 4: F["Root"][0]}
    for build, ts, values in (("fixture-1.0", fixture.TIMESTAMP, old_values),
                              ("fixture-2.0", fixture.MATCH_NEW_TIMESTAMP, {})):
        (db / "builds" / f"{build}.json").write_text(json.dumps({
            "build": build, "pe_timestamp": hex(ts), "size_of_image": hex(fixture.SIZE_OF_IMAGE),
            "values": {str(k): {"value": hex(v), "status": "resolved"} for k, v in values.items()}}))
    js, out = tmp_path / "s.json", tmp_path / "s.md"
    assert cli.main(["--db", str(db), "suggest", str(new), "--previous-image", str(ref), "--ids", "1,2,3",
                     "--json", str(js), "-o", str(out)]) == 0
    printed = capsys.readouterr().out
    assert "pass 3: function matching for 3 IDs" in printed
    got = {s["id"]: s for s in json.loads(js.read_text())}
    assert (got[1]["status"], got[1]["value"], got[1]["confidence"]) == ("matched", F["Small"][1], "medium")
    assert (got[2]["status"], got[2]["value"]) == ("matched", fixture.MATCH_GLOBAL[1])
    assert (got[3]["status"], got[3]["value"]) == ("matched", 0x38)
    img = pe.load_image(new)
    for sid in (1, 2, 3):
        r = resolve_signature(img, got[sid]["pattern"], parse_ops(got[sid]["ops"]))
        assert r.ok and r.value == got[sid]["value"], sid
    text = out.read_text()
    assert "Medium confidence: found at `0x1100` by matching functions between the builds" in text
    # without the matcher, only the bytes are looked for
    assert cli.main(["--db", str(db), "suggest", str(new), "--previous-image", str(ref), "--ids", "1",
                     "--json", str(js), "--no-functions"]) == 0
    assert json.loads(js.read_text())[0]["status"] != "matched"


def test_audit_second_opinion_blocks_a_wrong_value(tmp_path, images):
    from cdal_tools import audit, sourcedb
    db = sourcedb.SourceDB(tmp_path, [Symbol(1, "M::Root", "function"), Symbol(2, "M::Small", "function")], [], {})
    prev = sourcedb.Build("fixture-1.0", fixture.TIMESTAMP, fixture.SIZE_OF_IMAGE,
                          {1: sourcedb.BuildValue(F["Root"][0]), 2: sourcedb.BuildValue(F["Small"][0])}, {})
    # a signature sent Root to Big's place on the new build; Small is right
    values = {1: F["Big"][1], 2: F["Small"][1]}
    res = audit.audit(db, values, images[1], prev, images[0], log=lambda s: None, second_opinion=True)
    assert res.matched and [(d.id, d.matched, d.confidence) for d in res.doubts] == [(1, F["Root"][1], "high")]
    assert res.strong_doubts and res.blockers >= 1
    assert res.to_json()["doubts"][0]["blocks"] is True
    text = audit.markdown("fixture-2.0", res)
    assert "**Second opinion:**" in text and "| 1 | `M::Root` | function | `0x1180` | `0x1300` | high |" in text
    # right values: no doubts
    res = audit.audit(db, {1: F["Root"][1], 2: F["Small"][1]}, images[1], prev, images[0], log=lambda s: None,
                      second_opinion=True)
    assert res.doubts == [] and "It agrees with every function, code and data value it could place." in \
        audit.markdown("fixture-2.0", res)


def test_a_vtable_is_matched_by_its_subobject_not_only_its_place():
    from types import SimpleNamespace as NS

    from cdal_tools import match

    vt = lambda rva, off: NS(rva=rva, offset=off)  # noqa: E731
    cls = lambda *v: [NS(type=".?AVA@@", name="A", vtables=list(v))]  # noqa: E731
    m = lambda new: NS(old=NS(classes=cls(vt(0x10, 0), vt(0x20, 8), vt(0x30, 24))), new=NS(classes=new))  # noqa: E731
    got = lambda new, v: (lambda f: (f.value, f.confidence))(match.find_vtable(m(new), v))  # noqa: E731
    same = cls(vt(0x110, 0), vt(0x120, 8), vt(0x130, 24))
    assert got(same, 0x20) == (0x120, "high")
    # one base gone: the second vtable is now the third one of before
    fewer = cls(vt(0x110, 0), vt(0x130, 24))
    assert got(fewer, 0x20) == (None, "none") and got(fewer, 0x30) == (0x130, "medium")
    # as many as before, but the subobject moved: likely the same one, not sure
    assert got(cls(vt(0x110, 0), vt(0x120, 16), vt(0x130, 24)), 0x20) == (0x120, "medium")
    assert got([], 0x20) == (None, "none")
