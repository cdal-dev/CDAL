import importlib.util
import json
from pathlib import Path

import pytest


ROOT = Path(__file__).resolve().parents[2]
SPEC = importlib.util.spec_from_file_location("lua_ids", ROOT / "bsx/lua/generate_ids.py")
generator = importlib.util.module_from_spec(SPEC)
SPEC.loader.exec_module(generator)


def test_editor_catalog_is_current_and_names_only():
    catalog = json.loads((ROOT / "docs/reference/ids.json").read_text(encoding="utf-8"))
    text = generator.generate(catalog)
    assert (ROOT / "bsx/lua/ids.lua").read_text(encoding="utf-8") == text
    for entry in catalog["ids"]:
        declaration = f'["{entry["name"]}"] = "{entry["name"]}"'
        assert (declaration in text) == (not entry.get("retired", False))


def test_generator_ignores_numeric_ids_and_sorts():
    catalog = {"ids": [{"name": "Z::z", "id": 998}, {"name": "A::a", "id": 999},
                       {"name": "Old::x", "id": 1, "retired": True}]}
    text = generator.generate(catalog)
    assert text.index('"A::a"') < text.index('"Z::z"')
    assert "998" not in text and "999" not in text and "Old::x" not in text


@pytest.mark.parametrize("names", [["Bad\"Name"], ["Same::ID", "Same::ID"]])
def test_generator_rejects_unsafe_or_duplicate_names(names):
    with pytest.raises(ValueError):
        generator.generate({"ids": [{"name": name} for name in names]})


def test_cpp_header_has_one_line_comments():
    # A newline in a description ends the // comment in ids.hpp and breaks the C++ build.
    header = (ROOT / "include/cdal/ids.hpp").read_text(encoding="utf-8")
    starts = ("//", "#", "namespace ", "inline constexpr ", "}",
              # the argument lists after the constants (cdal::function_of)
              "template <", "struct function_of", "using type = ", "static constexpr bool listed = ")
    stray = [line for line in header.splitlines() if line.strip() and not line.lstrip().startswith(starts)]
    assert stray == []
    catalog = json.loads((ROOT / "docs/reference/ids.json").read_text(encoding="utf-8"))
    assert [e["name"] for e in catalog["ids"] if "\n" in (e.get("description") or "")] == []


def test_headergen_lua_editor_ids_matches_generate_ids():
    from cdal_tools import headergen, sourcedb

    catalog = json.loads((ROOT / "docs/reference/ids.json").read_text(encoding="utf-8"))
    db = sourcedb.load(ROOT / "db")
    assert headergen.lua_editor_ids(db) == generator.generate(catalog)
