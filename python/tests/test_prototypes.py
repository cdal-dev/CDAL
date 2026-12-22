"""Prototype metadata tests. CDAL and BSX Source-Available License; see LICENSE."""

import copy
import json
from pathlib import Path

import pytest

from cdal_tools import catalog, cli, headergen, sourcedb


def prototype():
    return {
        "calling_convention": "win64", "return_type": "ptr",
        "arguments": [{"name": n, "type": t} for n, t in
                      [("self", "ptr"), ("result", "out-pointer"), ("delta", "f32"),
                       ("mode", "u8"), ("tag", "u16")]],
        "stack_argument_count": 1, "return_register": "RAX", "checked_builds": ["test-1"],
    }


@pytest.fixture
def db_root(tmp_path):
    root = tmp_path / "db"
    (root / "symbols").mkdir(parents=True)
    (root / "builds").mkdir()
    (tmp_path / "docs").mkdir()
    (root / "symbols" / "test.json").write_text(json.dumps({"symbols": [
        {"id": 1, "name": "Test::Call", "kind": "function", "prototype": prototype()},
        {"id": 2, "name": "Test::Unknown", "kind": "function"},
    ]}))
    (root / "builds" / "test-1.json").write_text(json.dumps({
        "build": "test-1", "pe_timestamp": 1, "size_of_image": 0x3000,
        "values": {"1": {"value": "0x1000", "status": "resolved"}},
    }))
    sourcedb.write_lock(sourcedb.load(root))
    return root


@pytest.mark.parametrize("ret,reg", [
    ("void", "none"), ("ptr", "RAX"), ("u8", "AL"), ("i8", "AL"), ("bool", "AL"),
    ("u16", "EAX"), ("i16", "EAX"), ("u32", "EAX"), ("i32", "EAX"),
    ("u64", "RAX"), ("i64", "RAX"), ("f32", "XMM0"), ("f64", "XMM0"),
])
def test_prototype_types_and_result_registers(db_root, ret, reg):
    db = sourcedb.load(db_root)
    p = db.symbols[0].prototype
    p.update(return_type=ret, return_register=reg)
    types = ["ptr", "u8", "u16", "u32", "u64", "i8", "i16", "i32", "i64", "f32", "f64", "bool", "out-pointer"]
    p["arguments"] = [{"name": f"arg{i}", "type": t} for i, t in enumerate(types)]
    p["stack_argument_count"] = len(p["arguments"]) - 4
    assert sourcedb.validate(db) == []
    p["return_register"] = "RAX" if reg != "RAX" else "EAX"
    assert any("return_register" in e for e in sourcedb.validate(db))


@pytest.mark.parametrize("count", [0, 1, 4, 5, 8, 11])
def test_prototype_stack_arguments_use_positions_not_register_classes(db_root, count):
    db = sourcedb.load(db_root)
    p = db.symbols[0].prototype
    p["arguments"] = [{"name": f"arg{i}", "type": "f64"} for i in range(count)]
    p["stack_argument_count"] = max(0, count - 4)
    assert sourcedb.validate(db) == []
    p["stack_argument_count"] += 1
    assert any("stack_argument_count" in e for e in sourcedb.validate(db))


@pytest.mark.parametrize("field,value,fragment", [
    ("calling_convention", "sysv", "calling_convention"),
    ("return_type", "out-pointer", "return_type"),
    ("return_type", [], "return_type"),
    ("return_type", "long", "return_type"),
    ("return_register", "XMM1", "return_register"),
    ("arguments", {}, "ordered list"),
    ("arguments", ["ptr"], "name and type"),
    ("arguments", [{"name": "x", "type": "void"}], ".type"),
    ("arguments", [{"name": "x", "type": []}], ".type"),
    ("arguments", [{"name": "x\n//", "type": "ptr"}], "identifier"),
    ("arguments", [{"name": "x", "type": "ptr"}, {"name": "x", "type": "ptr"}], "duplicated"),
    ("arguments", [{"name": "x", "type": "ptr", "nullable": True}], "name and type"),
    ("stack_argument_count", True, "stack_argument_count"),
    ("stack_argument_count", -1, "stack_argument_count"),
    ("stack_argument_count", 1.0, "stack_argument_count"),
    ("checked_builds", [], "nonempty list"),
    ("checked_builds", "test-1", "nonempty list"),
    ("checked_builds", [{}], "nonempty list"),
    ("checked_builds", ["test-1", "test-1"], "repeat"),
    ("checked_builds", ["test-2"], "stored value"),
])
def test_prototype_rejects_malformed_fields(db_root, field, value, fragment):
    db = sourcedb.load(db_root)
    db.symbols[0].prototype[field] = value
    errors = sourcedb.validate(db)
    assert any(fragment in e for e in errors), errors
    assert all("test.json: Test::Call:" in e for e in errors)


@pytest.mark.parametrize("value", [[], "ptr()", False, 7, {}, {**prototype(), "extra": 1}])
def test_prototype_rejects_shape(db_root, value):
    db = sourcedb.load(db_root)
    db.symbols[0].prototype = value
    assert any("exactly" in e for e in sourcedb.validate(db))


@pytest.mark.parametrize("kind,retired", [("code", False), ("offset", False), ("data", False),
                                          ("vtable", False), ("function", True)])
def test_prototype_only_on_active_functions(db_root, kind, retired):
    db = sourcedb.load(db_root)
    db.symbols[0].kind, db.symbols[0].retired = kind, retired
    assert any("active function" in e for e in sourcedb.validate(db))


def test_prototype_checked_build_needs_the_function_value(db_root):
    db = sourcedb.load(db_root)
    db.builds[0].values.clear()
    assert any("stored value" in e for e in sourcedb.validate(db))


def test_null_prototype_is_unknown_and_omitted(db_root):
    path = db_root / "symbols" / "test.json"
    source = json.loads(path.read_text())
    source["symbols"][0]["prototype"] = None
    path.write_text(json.dumps(source))
    db = sourcedb.load(db_root)
    assert sourcedb.validate(db) == []
    assert all("prototype" not in s for s in json.loads(catalog.catalog_json(db))["ids"])
    assert "Prototype:" not in headergen.cpp_header(db)
    assert "**Prototype:**" not in catalog.catalog_md(db)


def test_prototype_generation_and_no_runtime_abi_change(db_root, tmp_path, capsys):
    db = sourcedb.load(db_root)
    assert db.symbols[0].prototype == prototype()
    assert db.symbols[1].prototype is None
    before = copy.deepcopy(db)
    before.symbols[0].prototype = None
    old_files = sourcedb.compile_all(before, tmp_path / "before")
    new_files = sourcedb.compile_all(db, tmp_path / "after")
    assert [p.read_bytes() for p in old_files] == [p.read_bytes() for p in new_files]
    assert headergen.c_header(before) == headergen.c_header(db)
    assert headergen.lua_table(before) == headergen.lua_table(db)
    # The constants stay the same; the list adds its comment and the entry cdal/functions.hpp reads.
    code = lambda text: [line for line in text.split("namespace cdal {")[0].splitlines() if not line.lstrip().startswith("//")]
    assert code(headergen.cpp_header(before)) == code(headergen.cpp_header(db))
    assert "struct function_of<" not in headergen.cpp_header(before)
    header = headergen.cpp_header(db)
    assert header.count("struct function_of<") == 1
    assert f"struct function_of<{db.symbols[0].id}> {{\n    using type = void* (*)(void*, void*, float, std::uint8_t, std::uint16_t);\n" in header
    assert "listed = true, proven = true, exact = true;" in header
    assert "function_of" not in headergen.cpp_header(db, "cdal::packs::my_mod")
    doc = json.loads(catalog.catalog_json(db))
    assert doc["ids"][0]["prototype"] == prototype()
    assert "prototype" not in doc["ids"][1]
    rendered = "win64 ptr (ptr self, out-pointer result, f32 delta, u8 mode, u16 tag); stack arguments: 1; result: RAX; checked: test-1"
    assert "// Prototype: " + rendered in headergen.cpp_header(db)
    assert "**Prototype:** `" + rendered + "`" in catalog.catalog_md(db)
    inc = tmp_path / "include"
    argv = ["--db", str(db_root)]
    assert cli.main(argv + ["gen", "--include", str(inc)]) == 0
    assert cli.main(argv + ["validate", "--check-generated", "--include", str(inc)]) == 0
    symbol_file = db_root / "symbols" / "test.json"
    source = json.loads(symbol_file.read_text())
    source["symbols"][0]["prototype"]["arguments"][0]["name"] = "owner"
    symbol_file.write_text(json.dumps(source))
    assert cli.main(argv + ["validate", "--check-generated", "--include", str(inc)]) == 1
    assert "out of date" in capsys.readouterr().err
    source["symbols"][0]["prototype"]["stack_argument_count"] = 0
    symbol_file.write_text(json.dumps(source))
    old_header = (inc / "ids.hpp").read_bytes()
    assert cli.main(argv + ["gen", "--include", str(inc)]) == 1
    assert (inc / "ids.hpp").read_bytes() == old_header


@pytest.fixture(scope="module")
def repo_db():
    return sourcedb.load(Path(__file__).resolve().parents[2] / "db")


@pytest.fixture(scope="module")
def repo_catalog_symbols(repo_db):
    return {s["id"]: s for s in json.loads(catalog.catalog_json(repo_db))["ids"]}


@pytest.mark.parametrize("symbol_id,slot,name,kind", [
    (10, 2, "time", "u64"),
    (10, 4, "source_actor", "ptr"),
    (45, 0, "actor", "ptr"),
    (77, 4, "snapshot", "out-pointer"),
    (145, 2, "quantity", "i64"),
    (146, 2, "actor", "ptr"),
    (146, 4, "extra_slots", "i16"),
    (146, 5, "output", "out-pointer"),
    (168, 0, "actor", "ptr"),
    (260, 3, "slot", "i16"),
    (261, 4, "amount", "i64"),
    (293, 3, "flat_delta", "ptr"),
    (294, 3, "rate_delta", "i64"),
])
def test_reviewed_contract_survives_catalog_generation(repo_catalog_symbols, symbol_id, slot, name, kind):
    """Guard reviewed ABI distinctions; tests do not replace binary verification."""
    p = repo_catalog_symbols[symbol_id]["prototype"]
    assert p["arguments"][slot] == {"name": name, "type": kind}
    assert p["checked_builds"] == ["1.0.0." + n for n in ("2976", "3392", "3424", "3446", "3460")]


def test_reviewed_clock_small_result_and_incompatible_contracts(repo_catalog_symbols):
    clock = repo_catalog_symbols[250]["prototype"]
    assert (clock["arguments"], clock["stack_argument_count"], clock["return_type"], clock["return_register"]) == ([], 0, "i64", "RAX")
    slot = repo_catalog_symbols[282]["prototype"]
    assert (slot["return_type"], slot["return_register"]) == ("u16", "EAX")
    for symbol_id in (78, 218, 224, 225, 247, 290):
        assert "prototype" not in repo_catalog_symbols[symbol_id]
    # No result contract was ever established for 216, so its list is the one read from the code: whole registers.
    solver = repo_catalog_symbols[216]["prototype"]
    assert solver["from_code"] is True and [a["type"] for a in solver["arguments"]] == ["u64", "f32"] + ["u64"] * 5


def test_client_equipment_equip_reserves_sixth_stack_slot(repo_db):
    """PF-039: ClientEquipment::Equip (ID 34) reserves the sixth stack slot (entry RSP+0x30)."""
    p = repo_db.by_id()[34].prototype
    assert p is not None
    assert p["stack_argument_count"] == 2
    assert len(p["arguments"]) == 6
    assert p["arguments"][5] == {"name": "reserved_scratch", "type": "u64"}
    assert "1.0.0.3850" in p["checked_builds"]


def test_overrun_stack_slots_catches_pf039_and_clean_function_passes():
    """audit.overrun_stack_slots flags frame accesses beyond stack_argument_count (PF-039)."""
    import struct
    from cdal_tools import audit, fixture, pe
    from cdal_tools.request import _disassembler

    capstone = pytest.importorskip("capstone")
    _ = capstone
    data = bytearray(fixture.build_image())
    # Build a synthetic .pdata + UNWIND_INFO + function at 0x1300:
    # push rbp (1B); lea rbp, [rsp-0x17] (5B); sub rsp, 0x20 (4B) -> pro_sz = 10
    # body: lea rdx, [rbp + 0x4F] (entry RSP+0x30) + ret
    fn_rva = 0x1300
    code = (
        b"\x55"                          # push rbp        (rsp_delta = -8)
        b"\x48\x8D\x6C\x24\xE9"          # lea rbp,[rsp-17] (rbp_delta = -0x1F)
        b"\x48\x83\xEC\x20"              # sub rsp, 0x20    (rsp_delta = -0x28)
        b"\x48\x8D\x55\x4F"              # lea rdx,[rbp+4F] -> entry RSP + 0x30!
        b"\xC3"                          # ret
    )
    data[fn_rva:fn_rva + len(code)] = code
    unwind_rva = 0x2100
    data[unwind_rva:unwind_rva + 4] = struct.pack("<BBBB", 1, 10, 0, 0)
    pdata_rva = 0x2120
    struct.pack_into("<III", data, pdata_rva, fn_rva, fn_rva + len(code), unwind_rva)
    lfanew = struct.unpack_from("<I", data, 0x3C)[0]
    struct.pack_into("<II", data, lfanew + 24 + 112 + 3 * 8, pdata_rva, 12)
    img = pe.map_image(data)
    md = _disassembler()
    md.detail = True
    assert audit.overrun_stack_slots(md, img, fn_rva, 1) == [0x30]
    assert audit.overrun_stack_slots(md, img, fn_rva, 2) == []
