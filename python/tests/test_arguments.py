"""The argument check (`cdal arguments`): what a function and its callers say about a stored list, how two builds are
compared, and what the database and the catalogs keep. CDAL and BSX Source-Available License; see LICENSE."""

import json
import struct
from pathlib import Path

import pytest

pytest.importorskip("capstone")

from cdal_tools import arguments as A
from cdal_tools import catalog, cli, fixture, headergen, mods, pe, repair, sourcedb

CALLEE, OTHER, CALLER, CALLER2 = 0x1100, 0x1200, 0x1300, 0x1400
GLOBAL = 0x2040


def rel(at: int, size: int, target: int) -> bytes:
    return struct.pack("<i", target - (at + size))


def image(callee: str, passes: int = 3, stack: int = 0, reads_result: bool = True, floats: str = "", stamp: int = 0) -> pe.Image:
    """CALLEE with the given body, and two callers that call something else first, then fill in `passes` registers
    (one of them in XMM1 with `floats` = "1") and `stack` stack slots."""
    data = bytearray(fixture.build_image())
    data[0x1000:0x2000] = b"\xCC" * 0x1000

    def put(at: int, code: bytes) -> int:
        data[at:at + len(code)] = code
        return at + len(code)

    rows = [(CALLEE, put(CALLEE, bytes.fromhex(callee))), (OTHER, put(OTHER, bytes.fromhex("33 C0 C3")))]
    for start in (CALLER, CALLER2):
        at = put(start, bytes.fromhex("48 83 EC 48"))                          # sub rsp, 48h
        at = put(at, b"\xE8" + rel(at, 5, OTHER))
        sets = [b"\x48\x8D\x0D" + rel(at, 7, GLOBAL),                          # lea rcx, [rip+x]
                b"\xF3\x0F\x10\x0D" + rel(at + 7, 8, GLOBAL) if floats else b"\xBA\x01\0\0\0",  # movss xmm1 / mov edx, 1
                bytes.fromhex("41 B8 02 00 00 00"), bytes.fromhex("41 B9 03 00 00 00")]          # mov r8d, 2; mov r9d, 3
        for code in sets[:passes]:
            at = put(at, code)
        for k in range(stack):                                                 # mov qword [rsp+20h+8k], 5
            at = put(at, b"\x48\xC7\x44\x24" + bytes([0x20 + 8 * k]) + b"\x05\0\0\0")
        at = put(at, b"\xE8" + rel(at, 5, CALLEE))
        if reads_result:
            at = put(at, b"\x89\x05" + rel(at, 6, GLOBAL))                     # mov [rip+x], eax
        rows.append((start, put(at, bytes.fromhex("48 83 C4 48 C3"))))
    data[0x2700:0x2800] = bytes(0x100)
    data[0x2780] = 1                                                           # UNWIND_INFO without codes
    struct.pack_into(f"<{3 * len(rows)}I", data, 0x2700, *(x for a, b in rows for x in (a, b, 0x2780)))
    lfanew = struct.unpack_from("<I", data, 0x3C)[0]
    struct.pack_into("<II", data, lfanew + 24 + 112 + 3 * 8, 0x2700, 12 * len(rows))
    if stamp:
        struct.pack_into("<I", data, lfanew + 8, stamp)
    return pe.map_image(data)


def proto(*types: str, ret: str = "u32") -> dict:
    return {"calling_convention": "win64", "return_type": ret,
            "arguments": [{"name": f"a{i}", "type": t} for i, t in enumerate(types)],
            "stack_argument_count": max(0, len(types) - 4), "return_register": sourcedb.RETURN_REGISTERS[ret],
            "checked_builds": ["test-1"]}


def side(img: pe.Image):
    r = A.Reader(img)
    return r, CALLEE, r.callers({CALLEE})[CALLEE]


THREE = "8B 01 01 D0 44 01 C0 C3"              # mov eax, [rcx]; add eax, edx; add eax, r8d; ret
THREE_MOVED = "90 " + THREE                    # the same after a nop: other code, same arguments
FOUR = "8B 01 01 D0 44 01 C0 44 01 C8 C3"      # and add eax, r9d
TWO = "8B 01 01 D0 C3"
SCRATCH = "8B 01 01 D0 44 01 C0 48 89 44 24 28 C3"   # and mov [rsp+28h], rax
FIFTH = "8B 01 01 D0 44 01 C0 03 44 24 28 C3"        # and add eax, [rsp+28h]
HANDS_ON = "48 8B 01 03 D2 FF 20"              # mov rax, [rcx]; add edx, edx; jmp [rax]
FLOAT = "F3 0F 2C C1 03 01 C3"                 # cvttss2si eax, xmm1; add eax, [rcx]; ret
LIST = proto("ptr", "u32", "u32")


def test_reads_registers_stack_and_what_is_written_there():
    r, start, callers = side(image(FIFTH, stack=1))
    assert [r.reads(start, i)[0] for i in range(5)] == ["yes", "yes", "yes", "no", "yes"]
    assert r.reads(start, 0)[1].deref and r.reads(start, 1)[1].bits == {32}
    assert len(callers) == 2
    assert all(s.given[2] == "set" and s.given[3] == "unset" and 4 in s.stack and s.result_bits == {32} for s in callers)
    assert A.Reader(image(SCRATCH)).facts(CALLEE).stack_writes == {4}


@pytest.mark.parametrize("new,result,why", [
    (image(THREE, stamp=7), "same_code", ""),
    (image(THREE_MOVED), "agrees", ""),
    (image(FOUR, passes=4), "changed", "it reads a fourth argument"),
    (image(FIFTH, stack=1), "changed", "it reads a fifth argument"),
    (image(SCRATCH), "changed", "it writes to the stack slot of a fifth argument"),
    (image(TWO, passes=2), "changed", "2 of 2 callers don't set the third argument"),
    (image(TWO), "agrees", ""),        # an argument it ignores, that every caller still passes
    (image(FLOAT, passes=3, floats="1"), "changed", "the second argument is read as a floating-point number, not as u32"),
    (image(HANDS_ON, passes=4), "unproven", "it may hand on a fourth argument"),
])
def test_compares_two_builds(new, result, why):
    v = A.compare(side(image(THREE)), side(new), LIST)
    assert v.result == result, v
    assert why in v.why


def test_without_a_reviewed_build_only_an_extra_argument_counts_as_changed():
    assert A.compare(None, side(image(FOUR, passes=4)), LIST).result == "changed"
    v = A.compare(None, side(image(TWO, passes=2)), LIST)
    assert v.result == "unproven" and "no reviewed build" in v.why


def test_a_register_nobody_fills_in_was_open_on_the_reviewed_build_too():
    two = proto("ptr", "u32", ret="u64")
    old, new = image(HANDS_ON, passes=2), image("90 " + HANDS_ON, passes=2)
    assert A.compare(side(old), side(new), two).result == "agrees"
    # The same call with r8 filled in by the callers could be a new argument.
    assert A.compare(side(old), side(image("90 " + HANDS_ON, passes=3)), two).result == "unproven"


@pytest.mark.parametrize("img,types", [
    (image(THREE), ["u64", "u64", "u64"]),
    (image(FIFTH, passes=3, stack=1), None),                  # r9 is never read
    (image("8B 01 01 D0 44 01 C0 44 01 C8 03 44 24 28 C3", passes=4, stack=1), ["u64"] * 5),
    (image(FLOAT, passes=2, floats="1"), ["u64", "f32"]),
    (image(TWO, passes=3), None),                             # every caller passes one more
    (image(HANDS_ON, passes=3), None),
    (image(SCRATCH), None),                                   # storage after a position nobody reads
])
def test_derives_a_list_only_when_function_and_callers_agree(img, types):
    p, why = A.derive(*side(img))
    assert (None if p is None else [a["type"] for a in p["arguments"]]) == types, why
    if p is not None:
        assert p["return_type"] == "u64" and p["stack_argument_count"] == max(0, len(types) - 4)


def test_derived_list_names_the_slot_the_function_uses_as_storage():
    p, _ = A.derive(*side(image("8B 01 01 D0 44 01 C0 44 01 C8 48 89 44 24 28 C3", passes=4)))
    assert [a["name"] for a in p["arguments"]] == ["arg1", "arg2", "arg3", "arg4", "reserved_scratch"]


# --- the database and the pages ------------------------------------------------------------------------------------

@pytest.fixture
def db_root(tmp_path):
    root = tmp_path / "db"
    for d in ("symbols", "builds", "mods"):
        (root / d).mkdir(parents=True)
    (tmp_path / "docs").mkdir()
    (root / "symbols" / "test.json").write_text(json.dumps({"symbols": [
        {"id": 1, "name": "Test::Call", "kind": "function", "prototype": LIST, "description": "A call."},
        {"id": 2, "name": "Test::Other", "kind": "function"},
    ]}, indent=2) + "\n")
    for n, stamp in ((1, fixture.TIMESTAMP), (2, fixture.TIMESTAMP + 1)):
        (root / "builds" / f"test-{n}.json").write_text(json.dumps({
            "build": f"test-{n}", "pe_timestamp": hex(stamp), "size_of_image": hex(fixture.SIZE_OF_IMAGE),
            "values": {"1": {"value": hex(CALLEE), "status": "resolved"}, "2": {"value": hex(OTHER), "status": "resolved"}},
        }))
    (root / "mods" / "some-mod.json").write_text(json.dumps(
        {"name": "Some Mod", "author": "A", "features": [{"name": "F", "core": True, "ids": ["Test::Call", "Test::Other"]}]}))
    sourcedb.write_lock(sourcedb.load(root))
    return root


def run(db_root, new: pe.Image, tmp_path, *more) -> dict:
    old = image(THREE)
    a, b = tmp_path / "old.bin", tmp_path / "new.bin"
    a.write_bytes(bytes(old.data))
    b.write_bytes(bytes(new.data))
    assert cli.main(["--db", str(db_root), "arguments", str(b), "--previous-image", str(a), "--write", *more]) == 0
    return json.loads((db_root / "builds" / "test-2.json").read_text()).get("arguments", {})


def test_command_keeps_a_proven_list_and_the_pages_say_where_it_was_checked(db_root, tmp_path):
    rows = run(db_root, image(THREE_MOVED, stamp=fixture.TIMESTAMP + 1), tmp_path)
    assert rows == {"1": {"result": "agrees", "shape": "u32(ptr, u32, u32)", "from": "test-1"}}
    db = sourcedb.load(db_root)
    assert sourcedb.validate(db, need_fallback=False) == []
    s = db.by_id()[1]
    assert A.last_checked(db, s).build == "test-2"
    assert "Arguments last checked on test-2." in catalog.catalog_md(db)
    assert "// Arguments last checked on test-2." in headergen.cpp_header(db)
    ids = json.loads(catalog.catalog_json(db))["ids"]
    assert ids[0]["arguments"] == {"last_checked": "test-2"} and "arguments" not in ids[1]


def test_command_reports_a_changed_list_without_touching_the_value(db_root, tmp_path, capsys):
    rows = run(db_root, image(FOUR, passes=4, stamp=fixture.TIMESTAMP + 1), tmp_path)
    assert rows["1"]["result"] == "changed"
    assert "1 changed" in capsys.readouterr().out
    db = sourcedb.load(db_root)
    assert sourcedb.validate(db, need_fallback=False) == [] and db.builds[1].values[1].value == CALLEE
    assert "**changed** on test-2: it reads a fourth argument" in catalog.catalog_md(db)
    ids = json.loads(catalog.catalog_json(db))["ids"]
    assert ids[0]["arguments"] == {"last_checked": "test-1", "since": {
        "test-2": {"state": "changed", "why": "it reads a fourth argument"}}}
    all_mods = mods.load(db)
    assert mods.argument_states(db, all_mods[0]) == {
        "build": "test-2", "proven": 0, "changed": ["Test::Call"], "unproven": [], "no_list": ["Test::Other"]}
    text = mods.mods_md(db, all_mods)
    assert "| Some Mod | 0 | ⚠️ `Test::Call` | none | 1 |" in text
    assert mods.build_statuses(db, all_mods)["some-mod"]["test-2"]["status"] == "ok"
    report = "\n".join(A.markdown({"1": {"name": "Test::Call", **rows["1"]}}))
    assert "| 1 | `Test::Call` | it reads a fourth argument |" in report


def test_command_writes_a_list_two_builds_agree_on(db_root, tmp_path):
    path = db_root / "symbols" / "test.json"
    doc = json.loads(path.read_text())
    del doc["symbols"][0]["prototype"]
    path.write_text(json.dumps(doc, indent=2) + "\n")
    before = path.read_text().splitlines()
    run(db_root, image(THREE_MOVED, stamp=fixture.TIMESTAMP + 1), tmp_path, "--derive")
    after = path.read_text().splitlines()
    assert len(after) == len(before) + 1 and [x for x in after if x not in before] == [
        x for x in after if '"from_code": true' in x]
    db = sourcedb.load(db_root)
    assert sourcedb.validate(db, need_fallback=False) == []
    p = db.by_id()[1].prototype
    assert p["checked_builds"] == ["test-1", "test-2"] and A.shape(p) == "u64(u64, u64, u64)"
    assert "read from the code alone" in catalog.catalog_md(db)
    assert db.by_id()[2].prototype is None


@pytest.mark.parametrize("change,fragment", [
    (lambda r: r.update(result="fine"), "result must be one of"),
    (lambda r: r.update(result="changed"), "why is required"),
    (lambda r: r.update(why="x"), "why is required"),
    (lambda r: r.update(shape="u32(ptr)"), "run `cdal arguments` again"),
    (lambda r: r.update({"from": "test-2"}), "from must be an older build"),
    (lambda r: r.update(extra=1), "must have result and shape"),
])
def test_validate_refuses_a_bad_record(db_root, change, fragment):
    path = db_root / "builds" / "test-2.json"
    doc = json.loads(path.read_text())
    row = {"result": "agrees", "shape": "u32(ptr, u32, u32)", "from": "test-1"}
    doc["arguments"] = {"1": row}
    path.write_text(json.dumps(doc))
    assert sourcedb.validate(sourcedb.load(db_root), need_fallback=False) == []
    change(row)
    path.write_text(json.dumps(doc))
    assert any(fragment in e for e in sourcedb.validate(sourcedb.load(db_root), need_fallback=False))


def test_a_new_value_drops_the_check_made_at_the_old_address(db_root, tmp_path):
    run(db_root, image(THREE_MOVED, stamp=fixture.TIMESTAMP + 1), tmp_path)
    for value, kept in ((CALLEE, True), (OTHER, False)):
        db = sourcedb.load(db_root)
        cli._write_build(db, "test-2", fixture.TIMESTAMP + 1, fixture.SIZE_OF_IMAGE, {1: value, 2: OTHER}, {"source": "t"},
                         replace=True)
        assert ("arguments" in json.loads((db_root / "builds" / "test-2.json").read_text())) == kept


def test_patch_analysis_stores_the_check_with_the_build(db_root):
    old, new = image(THREE), image(FOUR, passes=4, stamp=fixture.TIMESTAMP + 1)
    log = []
    rows, _, _ = repair._check_arguments(db_root, "test-2", new, old, "test-1", None, log.append)
    assert rows["1"]["name"] == "Test::Call" and rows["1"]["result"] == "changed"
    assert json.loads((db_root / "builds" / "test-2.json").read_text())["arguments"]["1"]["result"] == "changed"
    assert any("1 changed" in x for x in log)


def test_a_check_that_fails_is_named_in_the_report():
    a = repair.Analysis(build="test-2", previous="test-1", arguments_error="ImportError: capstone is missing")
    text = repair.markdown(a)
    assert "**not checked** (ImportError: capstone is missing)" in text and "cdal arguments" in text


def _list(*types):
    return {"arguments": [{"name": f"a{i}", "type": t} for i, t in enumerate(types)]}


@pytest.mark.parametrize("kind, params, old, new, why", [
    ("insert_arg", {"pos": 1, "old_arity": 2}, ("ptr", "f32"), ("u64", "u64", "f32"), None),
    ("insert_arg", {"pos": 1, "old_arity": 2}, ("ptr", "f32"), ("ptr", "f32"), "it passes 3 arguments"),
    ("insert_arg", {"pos": 2, "old_arity": 2}, ("ptr", "f32"), ("ptr", "ptr", "f32"), "it passes f32 as argument 2"),
    ("insert_arg", {"pos": 1, "old_arity": 3}, ("ptr", "f32"), ("ptr", "ptr", "f32"), "it counts 3 old arguments"),
    ("drop_arg", {"pos": 0, "old_arity": 2}, ("ptr", "f32"), ("f32",), None),
    ("move_arg", {"old_arity": 2, "perm": [1, 0]}, ("ptr", "f32"), ("f32", "ptr"), None),
    ("move_arg", {"old_arity": 2, "perm": [0, 1]}, ("ptr", "f32"), ("f32", "ptr"), "it passes int as argument 1"),
    ("return_ptr_to_value", {"out_pos": 1, "old_arity": 1, "direction": "out_ptr_to_scalar"}, ("ptr",), ("ptr", "ptr"), None),
    ("return_ptr_to_value", {"out_pos": 1, "old_arity": 2, "direction": "scalar_to_out_ptr"}, ("ptr", "ptr"), ("ptr",), None),
])
def test_an_adapter_has_to_turn_the_old_list_into_the_new_one(kind, params, old, new, why):
    got = A.adapter_conflict({"kind": kind, "params": params}, _list(*old), _list(*new))
    assert got is None if why is None else why in got


def test_an_adapted_id_keeps_its_old_list_and_counts_as_proven_with_its_target():
    db = sourcedb.load(Path(__file__).resolve().parents[2] / "db")
    b = max((b for b in db.builds if "39" in b.meta.get("adapters", {})), key=lambda b: b.pe_timestamp)
    old, new = db.by_id()[39], db.by_id()[6322]
    assert old.id not in b.values and A.proven_on(new, b)
    assert A.state(db, old, b) == "proven" and "6322" in A.checked_text(db, old)
    new.prototype = {**new.prototype, "arguments": new.prototype["arguments"][:2]}
    assert A.state(db, old, b) == "unproven"
    assert any("adapter 39: doesn't fit the argument lists" in e for e in sourcedb.validate(db))
