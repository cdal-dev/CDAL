"""The public catalog separates stored values, adapters and deliberately withheld IDs."""

import json

import pytest

from cdal_tools import catalog
from cdal_tools.sourcedb import Build, BuildValue, SourceDB, Symbol


@pytest.fixture
def db(tmp_path):
    symbols = [Symbol(i, f"Test::Id{i}", "function", file="test.json", retired=i == 10)
               for i in range(1, 11)]
    symbols[8].kind = "offset"
    first = Build("first", 1, 0x3000, {i: BuildValue(0x1000 + i) for i in range(1, 10)}, {})
    second = Build("second", 2, 0x3000, {
        1: BuildValue(0x1000, "verified"),
        9: BuildValue(0),
        10: BuildValue(0x2000, "verified"),  # Retired, even if an old build still has a record.
    }, {
        "game_version": "v2",
        "adapters": {"2": {"target": 1, "kind": "insert_arg"}},
        "bsx_held": [3],
        "quarantined": {"4": "held: shared address", "5": "flagged by the audit"},
        "unavailable": {"6": "changed-meaning", "7": "removed"},
    })
    return SourceDB(tmp_path, symbols, [second, first], {})


def test_coverage_counts_active_values_and_adapters_separately(db):
    md = catalog.catalog_md(db)
    assert "| Coverage | Stored values | Adapted | Verified | Held | Changed or removed | Lost |" in md
    assert "| `first` |  | 9 of 9 | 9 | 0 | 0 | 0 | 0 | 0 |" in md
    assert ("| `second` | v2 | 3 of 5 | 2 | 1 | 1 | 2 | 2 | "
            "6 (2 held, 1 quarantined (under review), 1 changed meaning, 1 removed by the game, 1 not found) |") in md


def test_only_explicit_bsx_holds_get_the_bsx_label(db):
    md = catalog.catalog_md(db)
    rows = {line.split("|")[1].strip(): line for line in md.splitlines() if "| `Test::" in line}
    assert "| none: held for BSX |" in rows["3"]
    assert "| none: held |" in rows["4"]
    assert "| none: quarantined (under review) |" in rows["5"]
    assert "| none |" in rows["8"]

    doc = json.loads(catalog.catalog_json(db))
    ids = {i["id"]: i for i in doc["ids"]}
    assert ids[3]["why_none"] == ids[4]["why_none"] == {"second": "held"}
    assert ids[5]["why_none"] == {"second": "quarantined"}
    assert "why_none" not in ids[8]
    assert "held = deliberately withheld" in doc["comment"]
