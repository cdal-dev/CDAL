import json

import pytest

from cdal_tools import cli, fixture, idcheck, pe, sourcedb
from cdal_tools.sourcedb import Signature, Symbol

F = fixture.MATCH_FUNCTIONS
BUILD = "fixture-2.0"


def _db(tmp_path):
    small, big = F["Small"][1], F["Big"][1]
    syms = [
        Symbol(1, "M::Small", "function", signatures=[Signature("48 8B 05", source=f"cdal suggest, {BUILD}")]),
        Symbol(2, "M::Big_call", "code"),
        Symbol(3, "M::Thing::sInstance", "data", "Address of the global Thing pointer (dereference once)."),
        Symbol(4, "M::Small_inside", "function"),
        Symbol(5, "M::Small_mid", "code"),
        Symbol(6, "M::Small_ret", "code"),
        Symbol(7, "M::Same_as_small", "function"),
        Symbol(8, "M::Field", "offset"),
        Symbol(9, "M::Big", "function"),
        Symbol(10, "M::Big_sub", "code"),
        Symbol(11, "M::Group::sInstance", "data", "Dereference once."),
    ]
    values = {1: small, 2: big + 9, 3: fixture.MATCH_GLOBAL[1], 4: small + 7, 5: small + 2, 6: small + 11,
              7: small, 8: 0x38, 9: big, 10: big + 1, 11: fixture.MATCH_GLOBAL[1] + 8}
    b = sourcedb.Build(BUILD, fixture.MATCH_NEW_TIMESTAMP, fixture.SIZE_OF_IMAGE,
                       {k: sourcedb.BuildValue(v) for k, v in values.items()}, {}, file=f"{BUILD}.json")
    return sourcedb.SourceDB(tmp_path, syms, [b], {})


@pytest.fixture
def image():
    pytest.importorskip("capstone")
    return pe.map_image(fixture.build_match_image(True))


def test_plan_hooks_only_safe_places(tmp_path, image):
    p = idcheck.plan(_db(tmp_path), image, log=lambda s: None)
    by = {i.id: i for i in p.items}
    assert p.build == BUILD and 8 not in by  # offsets are checked offline, not in game
    assert by[1].check == "hook" and by[1].first  # repaired on this build: first
    assert p.items[0].id == 1
    assert by[2].check == "hook"
    assert (by[3].check, by[3].deref, by[3].expect) == ("watch", 1, "Thing")
    assert by[4].check == "skipped" and "not at a function start" in by[4].note
    assert by[5].check == "skipped" and "not at the start of an instruction" in by[5].note
    assert by[6].check == "skipped" and "too short" in by[6].note
    # two IDs at one address share one hook
    assert by[1].label == by[7].label == "id1+id7"
    # hooks whose bytes overlap (Big+0 and Big+1) go into separate game runs
    assert p.runs == 2 and by[9].run != by[10].run and by[1].run == by[7].run == by[2].run == 1
    assert by[3].run == 1 and by[3].known_class is False  # the image has no class named Thing
    text = idcheck.probe_txt(p)
    assert f"build 0x{fixture.MATCH_NEW_TIMESTAMP:X} 0x{fixture.SIZE_OF_IMAGE:X}" in text
    assert text.count(f"0x{F['Small'][1]:X} id1+id7") == 1
    assert f"watch 0x{fixture.MATCH_GLOBAL[1]:X} id3 deref 1" in text
    assert "hits 1" in text and "batch 50" in text


def test_plan_limit_and_unknown_build(tmp_path, image):
    p = idcheck.plan(_db(tmp_path), image, limit=1, log=lambda s: None)
    assert [i.id for i in p.items if i.check != "skipped"] == [1] and p.left_out == 6
    p = idcheck.plan(_db(tmp_path), image, log=lambda s: None)
    assert p.left_out == 0  # without a limit no ID is left out
    p = idcheck.plan(_db(tmp_path), image, per_run=1, log=lambda s: None)
    assert p.runs == 4 and sorted({i.run for i in p.items if i.check == "hook"}) == [1, 2, 3, 4]
    assert all(f"0x{i.value:X}" in idcheck.probe_txt(p, i.run) for i in p.items if i.check == "hook")
    assert "id2" not in idcheck.probe_txt(p, 1)
    other = pe.map_image(fixture.build_match_image(False))
    with pytest.raises(ValueError, match="no build"):
        idcheck.plan(_db(tmp_path), other, log=lambda s: None)


def test_deref_and_class_from_the_description():
    def d(text, name="M::X"):
        return idcheck.deref_count(Symbol(1, name, "data", text))
    assert d("Dereference once.") == 1
    assert d("(dereference twice: the global holds a pointer to a wrapper)") == 2
    assert d("Dereference this slot once to obtain the manager") == 1
    assert d("read directly (no pointer dereference)") == 0
    assert d("do not dereference it as a pointer") == 0
    assert d("one dereference gives the object") == 1
    assert d("A float.") == 0 and d("", "M::sInstance") == 1
    assert idcheck.class_matches(".?AVClientActorManager@pa@@", "ClientActorManager")
    assert idcheck.class_matches(".?AVItemGroupInfoManager@pa@@", "ItemGroupInfo")
    assert not idcheck.class_matches(".?AVWorldSystem@pa@@", "ClientActorManager")


LOG = """\
10:00:01.000  id1+id7 at 0x1100: hooked
10:00:01.001  id2 at 0x1189: not hooked: CDAL.Other already patched this address
10:00:01.100  batch done: 2 of 3 sites
10:00:02.000  all sites done: 1 hooked, 1 not hooked
10:00:02.001  watching 1 globals every 5 s
10:00:02.002  watch id3: null
10:00:07.000  watch id3: 0x2B0001000 class .?AVOther@pa@@
10:00:09.000  id1+id7 #1
"""
LOG2 = """10:00:01.000  id9 #1
10:00:01.000  id9 at 0x1180: hooked
10:00:01.001  id10 at 0x1181: not hooked: SafetyHook could not place a mid hook at exe+0x1181
10:00:02.000  all sites done: 1 hooked, 1 not hooked
"""


def test_report_says_what_the_game_showed(tmp_path, image):
    p = idcheck.plan(_db(tmp_path), image, log=lambda s: None)
    thing = next(i for i in p.items if i.id == 3)
    thing.known_class = True  # as if the game had a class named Thing
    results, other = idcheck.report(p, [LOG, LOG2])
    by = {r.item.id: r for r in results}
    assert by[9].status == "ok"  # its hit was logged before the line that says it is hooked
    assert by[10].status == "unknown" and "SafetyHook" in by[10].says
    assert (by[1].status, by[7].status) == ("ok", "ok") and "ran" in by[1].says
    assert by[2].status == "problem" and "CDAL.Other" in by[2].says
    assert by[3].status == "problem" and "not a Thing" in by[3].says
    assert by[4].status == "problem" and by[5].status == "not checked"
    doc = idcheck.report_json(p, results, other)
    assert doc["problems"] == 3 and doc["probe_notes"] == []
    md = idcheck.markdown(p, results, other)
    assert "## Problems (3)" in md and "Probe, 2 of 2 game run(s): 1 hooked, 1 not hooked; 1 hooked" in md
    # the right class, a hook that never ran, a game that closed before the hooks were all placed
    log = LOG.replace("Other@pa", "Thing@pa").replace("10:00:09.000  id1+id7 #1\n", "")
    by = {r.item.id: r for r in idcheck.report(p, [log, ""])[0]}
    assert by[3].status == "ok" and by[1].status == "unknown"
    assert by[10].status == "not checked" and by[10].says == "game run 2 wasn't made, or left no probe log"
    thing.known_class = False  # no class of that name: the ID's name may just be another word for it
    by = {r.item.id: r for r in idcheck.report(p, [LOG, LOG2])[0]}
    assert by[3].status == "unknown" and "no class named Thing" in by[3].says
    by = {r.item.id: r for r in idcheck.report(p, "10:00:01.000  id1+id7 at 0x1100: hooked\n")[0]}
    assert by[2].status == "problem" and "closed while the hooks were placed" in by[2].says
    assert by[3].status == "unknown"


def test_cli_plan_and_report(tmp_path, image, capsys):
    db = tmp_path / "db"
    (db / "symbols").mkdir(parents=True)
    (db / "builds").mkdir()
    (db / "symbols" / "m.json").write_text(json.dumps({"symbols": [
        {"id": 1, "name": "M::Small", "kind": "function", "signatures": [{"pattern": "48 8B 05"}]},
        {"id": 3, "name": "M::Thing::sInstance", "kind": "data", "description": "Dereference once.",
         "signatures": [{"pattern": "48 8B 05"}]}]}))
    (db / "ids.lock.json").write_text(json.dumps({"ids": {"1": {"name": "M::Small", "kind": "function"},
                                                          "3": {"name": "M::Thing::sInstance", "kind": "data"}}}))
    (db / "builds" / f"{BUILD}.json").write_text(json.dumps({
        "build": BUILD, "pe_timestamp": hex(fixture.MATCH_NEW_TIMESTAMP), "size_of_image": hex(fixture.SIZE_OF_IMAGE),
        "values": {"1": {"value": hex(F["Small"][1]), "status": "resolved"},
                   "3": {"value": hex(fixture.MATCH_GLOBAL[1]), "status": "resolved"}}}))
    exe = tmp_path / "new.exe"
    exe.write_bytes(fixture.build_match_image(True))
    out = tmp_path / "run"
    assert cli.main(["--db", str(db), "idcheck", "plan", str(exe), "-o", str(out), "--batch", "10"]) == 0
    assert "batch 10" in (out / "probe-1.txt").read_text() and not (out / "probe-2.txt").exists()
    assert "1 hooks in 1 game run(s), 1 readings" in capsys.readouterr().out
    (out / "probe-1.log").write_text("10:00:01.000  id1 at 0x1100: hooked\n10:00:02.000  all sites done: 1 hooked, "
                                     "0 not hooked\n10:00:03.000  watch id3: unreadable\n")
    assert cli.main(["idcheck", "report", str(out), "--strict"]) == 1
    printed = capsys.readouterr().out
    assert "1 problems" in printed and "problem: 3 M::Thing::sInstance" in printed
    doc = json.loads((out / "report.json").read_text())
    assert doc["counts"] == {"ok": 0, "problem": 1, "unknown": 1, "not checked": 0}
    assert (out / "report.md").exists()
    assert cli.main(["idcheck", "report", str(out)]) == 0
