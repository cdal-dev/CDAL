"""Who found each ID: found_by in db/symbols and in the generated catalogs."""

import json
from pathlib import Path

import pytest

from cdal_tools import catalog, credits, sourcedb


def make_db(tmp_path, symbols, file="test.json"):
    root = tmp_path / "db"
    (root / "symbols").mkdir(parents=True)
    (root / "builds").mkdir()
    (root / "symbols" / file).write_text(json.dumps({"symbols": symbols}))
    (root / "builds" / "test-1.json").write_text(json.dumps({
        "build": "test-1", "pe_timestamp": 1, "size_of_image": 0x3000,
        "values": {str(s["id"]): {"value": hex(0x1000 + s["id"]), "status": "resolved"} for s in symbols},
    }))
    sourcedb.write_lock(sourcedb.load(root))
    return sourcedb.load(root)


def sig(source):
    return [{"pattern": "48 8B C4", "ops": [], "source": source}]


def test_found_by_cdal_mod_and_unrecorded(tmp_path):
    db = make_db(tmp_path, [
        {"id": 1, "name": "A::Ours", "kind": "function", "found_by": "cdal",
         "signatures": sig("cdal research 2026-11-14 (1.0.0.3663)")},
        {"id": 2, "name": "A::FromMod", "kind": "function", "signatures": sig("Some Mod (byte pattern, cdal request on 1.0.0.3576)")},
        {"id": 3, "name": "A::Unknown", "kind": "function", "signatures": sig("old research")},
    ])
    assert sourcedb.validate(db) == []
    assert [sourcedb.found_by(s) for s in db.symbols] == ["cdal", "mod", ""]
    ids = {i["id"]: i for i in json.loads(catalog.catalog_json(db))["ids"]}
    assert ids[1]["credit"] == {"found_by": "cdal"}
    assert ids[2]["credit"] == {"found_by": "mod", "patterns": ["Some Mod"]}
    assert "credit" not in ids[3]
    md = catalog.catalog_md(db)
    assert "**Found by:** CDAL, from the game's own code" in md
    assert "**Checked with:** Some Mod (pattern)" in md
    assert "**Found by:** unlisted (see credits.md)" in md
    for word in ("Helped by", "led to", "took"):
        assert word not in md


def test_helped_by_names_research_hooks_and_projects(tmp_path):
    db = make_db(tmp_path, [
        {"id": 1, "name": "A::Pattern", "kind": "function", "description": "Used by Mod A, Mod B (byte pattern; name ...).",
         "signatures": sig("cdal request signature on 1.0.0.3576 (from a mod byte pattern)")},
        {"id": 2, "name": "A::Hook", "kind": "code", "description": "Used by Mod C (in-game hook seen by the lab collector).",
         "signatures": sig("cdal request signature on 1.0.0.3576 (from an in-game hook site)")},
        {"id": 3, "name": "A::Repo", "kind": "function", "signatures": sig("someone/project@1234abc src/x.h:12") +
         sig("Ratty123/Crimson-FastLoad@2aca8d6 src/game.cpp:1")},
        {"id": 4, "name": "A::Note", "kind": "function",
         "signatures": sig("CDAL, from a dump; Outfit Loadouts (lucsOli, Nexus 3767) named the site")},
        {"id": 5, "name": "A::Own", "kind": "function", "signatures": sig("Crimson FastLoad (byte pattern, cdal request on 1.0.0.3576)")},
    ], file="mod_gaps.json")
    h = {s.id: sourcedb.helped_by(s) for s in db.symbols}
    assert (h[1].research, h[1].hooks) == (["Mod A", "Mod B"], [])
    assert (h[2].research, h[2].hooks) == ([], ["Mod C"])
    assert h[3].research == ["someone/project"]
    assert h[4].research == ["Outfit Loadouts"]
    assert not h[5]  # the maintainer's own mod is not outside help
    md = credits.credits_md(db)
    assert "| [someone/project](https://github.com/someone/project) | someone | 1: 3 |" in md
    assert "| Mod C |  |  | 1: 2 |" in md
    assert "**Found by CDAL**" in md and "| All active IDs | 5 |" in md
    assert "**Independently proven from the game's own code (`game_code`)**" in md
    assert "## Unlisted" in md
    assert "Not recorded yet" not in md


def test_authors_come_from_credits_json_not_from_the_scan_records(tmp_path):
    """The public repository has no db/compat, and generates the same files as the work repository."""
    db = make_db(tmp_path, [
        {"id": 1, "name": "A::Pattern", "kind": "function", "signatures": sig("Some Mod (byte pattern, cdal request on 1.0)")},
        {"id": 2, "name": "A::Scan", "kind": "function", "signatures": sig("cdal, from the review of Nexus mods' addresses")},
        {"id": 3, "name": "A::Twice", "kind": "code",
         "description": "Used by hooks on 1 to identify saves. Used by Some Mod (byte pattern; x).",
         "signatures": sig("cdal")},
    ])
    before = (credits.credits_md(db), catalog.catalog_md(db), catalog.catalog_json(db))
    link = "https://www.nexusmods.com/crimsondesert/mods/7"
    (db.root / "compat").mkdir()
    (db.root / "compat" / "7-some-mod.json").write_text(json.dumps({
        "cdal_compat": 2, "nexus_id": 7, "key": "7-some-mod", "name": "Some Mod", "author": "Ann", "nexus": link,
        "ids": [{"name": "A::Scan"}]}))
    assert (credits.credits_md(db), catalog.catalog_md(db), catalog.catalog_json(db)) == before
    assert "Some Mod" not in json.dumps(json.loads(before[2])["ids"][1])
    missing = credits.missing_authors(db)
    assert len(missing) == 1 and link in missing[0] and "Ann" in missing[0]
    (db.root / "credits.json").write_text(json.dumps({"mods": [{"name": "Some Mod", "author": "Ann", "link": link}]}))
    assert credits.missing_authors(db) == []
    assert f"| [Some Mod]({link}) | Ann | 2: 1, 3 |  |" in credits.credits_md(db)


def test_id_texts_name_no_unpublished_file(tmp_path):
    from cdal_tools import publish

    db = make_db(tmp_path, [
        {"id": 1, "name": "A::Bad", "kind": "function", "description": "See bsx/lua/recipes/r1-interact.md.", "signatures": sig("x")},
        {"id": 2, "name": "A::BadSource", "kind": "function", "signatures": sig("offline; bsx/STATUS.md")},
        {"id": 3, "name": "A::Fine", "kind": "function", "description": "See bsx/lua/README.md.", "signatures": sig("x")},
    ])
    errors = publish.unpublished_references(db)
    assert len(errors) == 2 and "r1-interact.md" in errors[0] and "bsx/STATUS.md" in errors[1]


def test_mod_gaps_used_by_counts_as_mod(tmp_path):
    db = make_db(tmp_path, [{"id": 1, "name": "A::Gap", "kind": "function",
                             "description": "Used by Some Mod.", "signatures": sig("cdal research")}],
                 file="mod_gaps.json")
    assert sourcedb.found_by(db.symbols[0]) == "mod"


@pytest.mark.parametrize("value", ["CDAL", "us", "other"])
def test_found_by_rejects_unknown_values(tmp_path, value):
    db = make_db(tmp_path, [{"id": 1, "name": "A::B", "kind": "function", "found_by": value}])
    assert any("found_by must be one of" in e for e in sourcedb.validate(db))


@pytest.mark.parametrize("source", ["X (from a mod byte pattern)", "X (from an in-game hook site)",
                                    "X (byte pattern, cdal request on 2026-01-01)"])
def test_found_by_cdal_refused_when_a_mod_led_to_it(tmp_path, source):
    db = make_db(tmp_path, [{"id": 1, "name": "A::B", "kind": "function", "found_by": "cdal",
                             "signatures": sig("cdal repair (1.0.0.3663)") + sig(source)}])
    assert any("another mod led to it" in e for e in sourcedb.validate(db))


def test_shipped_condition_ids_are_ours_and_clean():
    db = sourcedb.load(Path(__file__).resolve().parents[2] / "db")
    ours = {s.id for s in db.symbols if s.found_by == "cdal"}
    assert set(range(3167, 3286)) <= ours
    assert set(range(3451, 4057)) <= ours
    assert not any(sourcedb.from_mod(s) for s in db.symbols if s.id in ours)


def test_a_github_source_with_a_licence_but_no_commit_is_refused(tmp_path):
    # PF-042: "owner/repo (MIT) Name" had no @commit, so the credit parser missed it and the ID showed as not recorded.
    db = make_db(tmp_path, [
        {"id": 1, "name": "A::NoCommit", "kind": "function", "signatures": sig("someone/Tools (MIT) VisualThing")},
        {"id": 2, "name": "A::WithCommit", "kind": "function",
         "signatures": sig("someone/Tools@9964525 (MIT) src/a.hpp:3 (VisualThing)")},
    ])
    errors = sourcedb.validate(db)
    assert any("A::NoCommit" in e and "someone/Tools@<commit>" in e for e in errors)
    assert not any("A::WithCommit" in e for e in errors)
    assert sourcedb.found_by(db.by_id()[2]) == "mod"



def test_function_twins_must_name_each_other(tmp_path):
    """PF-044: a function ID whose address another function or code ID has must say so, and so must the other."""
    db = make_db(tmp_path, [
        {"id": 1, "name": "A::One", "kind": "function", "description": "Does a thing.", "signatures": sig("cdal")},
        {"id": 2, "name": "A::Two", "kind": "code", "description": "First instruction of A::One.", "signatures": sig("cdal")},
        {"id": 3, "name": "A::Three", "kind": "function", "description": "Other.", "signatures": sig("cdal")},
    ])
    for b in db.builds:
        b.values[2] = b.values[1]
    errors = sourcedb.unnamed_twins(db)
    assert len(errors) == 2 and all("PF-044" in e for e in errors)
    assert "id 1 (A::One)" in errors[0] and "id 2 (A::Two)" in errors[1]
    by = db.by_id()
    by[1].description += " Same function as A::Two (2)."
    by[2].description += " Same function as A::One (1)."
    assert sourcedb.unnamed_twins(db) == []


def test_database_function_twins_name_each_other():
    """The real database: every pair of IDs on one function says so in both descriptions (PF-044)."""
    db = sourcedb.load(Path(__file__).resolve().parents[2] / "db")
    assert sourcedb.unnamed_twins(db) == []


def test_found_by_cdal_refused_when_the_record_names_a_known_mod(tmp_path):
    # PF-047: a mod named in free text ("the inspected Flight Freedom ASI") isn't read as a credit, so found_by cdal
    # must not hide it. Naming a mod only to point at another ID's site is fine.
    db = make_db(tmp_path, [
        {"id": 1, "name": "A::Named", "kind": "function", "found_by": "cdal",
         "description": "The place Horseback Weapon Placement hooked moved here.", "signatures": sig("cdal research")},
        {"id": 2, "name": "A::Pointer", "kind": "function", "found_by": "cdal",
         "description": "ID 3 (a site Horseback Weapon Placement uses) is the same address.", "signatures": sig("cdal")},
        {"id": 3, "name": "A::Own", "kind": "function", "found_by": "cdal",
         "description": "Crimson FastLoad sets it at start.", "signatures": sig("cdal research")},
    ])
    (db.root / "compat").mkdir()
    for n, name in enumerate(["Horseback Weapon Placement", "Crimson FastLoad"]):
        (db.root / "compat" / f"{n}.json").write_text(json.dumps({"name": name}))
    errors = sourcedb.validate(db)
    assert [e for e in errors if "PF-047" in e] == [
        "test.json: A::Named: found_by cdal, but the record names Horseback Weapon Placement; credit it in one of the "
        "forms in docs/agents/ID_FINDING.md#recording-who-found-an-id, or leave found_by out (PF-047)"]


def test_found_by_cdal_refused_on_the_successor_of_a_mod_credited_id(tmp_path):
    db = make_db(tmp_path, [
        {"id": 1, "name": "A::Old", "kind": "function", "description": "Used by Some Mod (byte pattern).",
         "signatures": sig("cdal research")},
        {"id": 2, "name": "A::New", "kind": "function", "found_by": "cdal",
         "description": "Successor of A::Old (1) on 1.0.0.3663.", "signatures": sig("cdal research")},
    ])
    assert any("successor of A::Old (1), which a mod helped find" in e for e in sourcedb.validate(db))
    assert sourcedb.found_by(db.by_id()[2]) == "cdal"
