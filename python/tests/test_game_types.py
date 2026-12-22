"""db/layouts.json and the typed classes in include/cdal/game.hpp made from it."""
import copy
import json
import re
from pathlib import Path

import pytest

from cdal_tools import layouts, sourcedb

REPO = Path(__file__).resolve().parents[2]


@pytest.fixture(scope="module")
def db():
    return sourcedb.load(REPO / "db")


@pytest.fixture
def edited(db, tmp_path):
    """CDAL's IDs and builds with a changed copy of its layouts."""
    doc = json.loads((REPO / "db" / "layouts.json").read_text(encoding="utf-8"))

    def make(change):
        new = copy.deepcopy(doc)
        change(new)
        (tmp_path / "layouts.json").write_text(json.dumps(new), encoding="utf-8")
        return sourcedb.SourceDB(tmp_path, db.symbols, db.builds, db.lock)
    return make


def test_layouts_are_valid_and_the_header_is_current(db):
    assert layouts.errors(db) == []
    assert layouts.cpp_header(db) == (REPO / "include" / "cdal" / "game.hpp").read_text(encoding="utf-8")


def test_header_has_no_offsets_of_its_own(db):
    # An offset in the header would be right on one game build only.
    code = [ln for ln in layouts.cpp_header(db).splitlines() if not ln.strip().startswith("//")]
    assert not [ln for ln in code if "0x" in ln]


def test_offsets_come_from_the_build(db):
    actor = layouts.load(db.root)["Actor"]
    got = layouts.offsets(db, actor, "1.0.0.4090")
    assert got["components"] == 0x68 and got["key"] == 0x60
    # A field without a value on a build is left out, not guessed.
    manager = layouts.load(db.root)["ClientActorManager"]
    assert "control_roster" not in layouts.offsets(db, manager, "1.0.0.3999")
    assert "control_roster" in layouts.offsets(db, manager, "1.0.0.4090")


def field(doc, cls, name):
    return next(f for f in doc[cls]["fields"] if f["name"] == name)


@pytest.mark.parametrize("change, says", [
    (lambda d: field(d, "Actor", "key").update(id="Actor::NoSuchField"), "is not an active offset ID"),
    (lambda d: field(d, "Actor", "key").update(id="Inventory::GetItem"), "is not an active offset ID"),
    (lambda d: field(d, "Actor", "key").update(type="u24"), "neither a plain type"),
    (lambda d: field(d, "Actor", "components").update(type="Components*"), "nor a class with a layout"),
    (lambda d: field(d, "Actor", "components").update(name="key"), "two fields with this name"),
    (lambda d: field(d, "Actor", "key").update(name="max"), "can't be a field name"),
    (lambda d: field(d, "Actor", "key").update(id="ActorComponents::Status"), "is already the field"),
    (lambda d: field(d, "ActorComponents", "ai").update(vtable="Actor::Key"), "is not an active vtable ID"),
    (lambda d: field(d, "ClientActorRegistry", "actors").update(type="u64"), "an array with a count holds pointers"),
    (lambda d: field(d, "StatusComponent", "stat_entry").update(type="StatEntry*"), "an array with a stride holds records"),
    (lambda d: field(d, "Actor", "key").update(offset="0x60"), "a field needs name, id and type"),
    (lambda d: d["WorldSystem"].update(instance="WorldSystem::ActorManager"), "is not an active data ID"),
    (lambda d: d["ClientTransformSyncActorComponent"].update(extends="Nothing"), "has no layout"),
    (lambda d: d.update(vec={"about": "x", "fields": []}), "can't be a class name"),
    (lambda d: d["Actor"].pop("about"), "needs about and fields"),
])
def test_mistakes_are_named(edited, change, says):
    assert any(says in e for e in layouts.errors(edited(change))), layouts.errors(edited(change))


def test_a_type_that_is_too_wide_overlaps_the_next_field(edited):
    # +0x10 u16 tag, +0x12 u16 used slots: a 4-byte tag can't be right.
    errors = layouts.errors(edited(lambda d: field(d, "InventoryBucket", "tag").update(type="u32")))
    assert len(errors) == 1 and "tag" in errors[0] and "used_slot_count" in errors[0] and "overlap on" in errors[0]


def test_a_missing_file_means_no_layouts(tmp_path):
    empty = sourcedb.SourceDB(tmp_path, [], [], {})
    assert layouts.load(tmp_path) == {} and layouts.errors(empty) == []


def test_lua_table_and_field_list_are_generated_from_the_layouts(db):
    for path, text in (("bsx/lua/game_layouts.lua", layouts.lua_table(db)),
                       ("docs/reference/game_types.md", layouts.markdown(db))):
        assert (REPO / path).read_text(encoding="utf-8") == text
    table = layouts.lua_table(db)
    client = table.split("c.ClientTransformSyncActorComponent = ")[1].split("}}")[0]
    assert "transform_snapshot = {" in client and "owner = {" in client  # a base class's fields are copied


def test_lua_types_name_every_class(db):
    meta = (REPO / "bsx/lua/types/bsx.lua").read_text(encoding="utf-8")
    alias = meta.split("---@alias BsxGameClass\n")[1].split("\n\n")[0]
    assert re.findall(r"'\"(\w+)\"'", alias) == list(layouts.load(db.root))


def test_the_guides_examples_list_every_id_they_need(db):
    """The Lua example's needs_ids is exactly what its path needs, and the C++ one requires what its chain reads."""
    guide = (REPO / "docs/guides/GAME_TYPES.md").read_text(encoding="utf-8")
    known = layouts.load(db.root)

    def ids_of(start, path):
        need, at = {known[start].instance}, start
        for name in path:
            f = next(f for f in known[at].fields if f.name == name)
            need |= set(f.ids) | ({f.vtable} if f.vtable else set())
            at = f.target
        return need

    lua = guide.split("```lua\n")[1].split("```")[0]
    path = re.search(r'read\("([\w.]+)"\)', lua)[1].split(".")
    assert set(re.findall(r'"([\w:]+::\w+)"', lua)) == ids_of("WorldSystem", path)
    cpp = guide.split("```cpp\n")[1].split("```")[0]
    required = {n.replace("::", ".") for n in re.findall(r"ids::([\w:]+)", cpp.split("require({")[1].split("})")[0])}
    chain = "actor_manager controlled_actor components status stat_container stat_entry current".split()
    assert required == {n.replace("::", ".") for n in ids_of("WorldSystem", chain)}
