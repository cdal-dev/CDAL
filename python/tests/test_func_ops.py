"""func_start and find_in_func: the recipe ops that find a function through the exception directory (.pdata)."""

import struct

import pytest

from cdal_tools import fixture, pe, sourcedb
from cdal_tools.pattern import (PatternError, Pattern, _recipe_reads_hooked, find_in_func, find_ptr, func_start,
                                parse_ops, recipe_text, resolve_signature, uses_find_ptr, uses_func_ops)


def _img(data: bytes | bytearray | None = None) -> pe.Image:
    return pe.map_image(bytes(data if data is not None else fixture.build_image()))


def test_the_ops_parse_and_print():
    ops = parse_ops(["func_start", "find_in_func 48 8b ?? 05", "expect 90"])
    assert recipe_text(ops) == "func_start; find_in_func 48 8B ?? 05; expect 90"
    assert ops[1].tokens == (0x48, 0x8B, None, 0x05)
    assert uses_func_ops(ops) and uses_func_ops(["add 4", "find_in_func 90"]) and not uses_func_ops(["add 4"])
    for bad in ("func_start 1", "find_in_func", "find_in_func ?? ??", "find_in_func 4G",
                "find_in_func " + " ".join(["90"] * 256), "read u8 0; func_start"):
        with pytest.raises(PatternError):
            parse_ops(bad)
    assert len(parse_ops("find_in_func " + " ".join(["90"] * 255))[0].tokens) == 255


@pytest.mark.parametrize("sym", fixture.FUNC_SYMBOLS, ids=[s[1] for s in fixture.FUNC_SYMBOLS])
def test_fixture_symbols(sym):
    _, _, _, pattern, ops, index, expected = sym
    r = resolve_signature(_img(), pattern, parse_ops(ops), index)
    assert (r.value if r.ok else None) == expected, r.error


def test_func_start_follows_chained_parts():
    img = _img()
    assert func_start(img, 0x1300) == (0x1300, "")
    assert func_start(img, 0x130F) == (0x1300, "")
    assert func_start(img, 0x1604) == (0x1300, "")  # one link
    assert func_start(img, 0x1706) == (0x1300, "")  # two links
    assert func_start(img, 0x1100) == (0x1100, "")
    for outside in (0x1000, 0x110D, 0x1727, 0x2040):
        assert func_start(img, outside)[1] == "func_start: no function in the exception directory holds the cursor"


def test_unreadable_unwind_information_fails_closed():
    data = bytearray(fixture.build_image())
    struct.pack_into("<I", data, 0x2700 + 9 * 4 + 8, 0x7FFFFFF0)  # 0x1600's unwind info: outside the image
    img = _img(data)
    assert func_start(img, 0x1604)[1] == "func_start: the function's unwind information is unreadable"
    assert find_in_func(img, Pattern.parse("8B 81"), 0x1604)[1] == \
        "find_in_func: the function's unwind information is unreadable"
    assert func_start(img, 0x1300) == (0x1300, "")  # the others still work
    # 0x1700 still leads to Direct (its own record names 0x1600's unwind info as it was); 0x1600 is skipped.
    assert find_in_func(img, Pattern.parse("8B 81 ?? 01 00 00"), 0x1300) == (0x1700, "")


def test_a_chain_longer_than_eight_links_fails_closed():
    data = bytearray(fixture.build_image())
    # Nine chained unwind records at 0x2B00..., each pointing to the next; the last one is not chained.
    base = 0x2B00
    for i in range(10):
        at = base + i * 16
        if i < 9:
            data[at:at + 16] = bytes([1 | 4 << 3, 0, 0, 0]) + struct.pack("<III", 0x1700, 0x1710, at + 16)
        else:
            data[at:at + 4] = bytes([1, 0, 0, 0])
    struct.pack_into("<I", data, 0x2700 + 12 * 4 + 8, base)  # 0x1700's unwind info
    assert func_start(_img(data), 0x1706)[1] == "func_start: the function's unwind information is unreadable"
    struct.pack_into("<I", data, 0x2700 + 12 * 4 + 8, base + 16)  # eight links: still fine
    assert func_start(_img(data), 0x1706) == (0x1700, "")


def test_find_in_func_scans_only_the_function():
    img = _img()
    assert find_in_func(img, Pattern.parse("48 83 C4 20"), 0x1300) == (0x130A, "")
    assert find_in_func(img, Pattern.parse("8B 81 A8 01"), 0x1302) == (0x1600, "")  # in a chained part
    assert find_in_func(img, Pattern.parse("8B 81 A8 01"), 0x1706) == (0x1600, "")  # from a chained part too
    # 0x1100's bytes, which are outside Direct.
    assert find_in_func(img, Pattern.parse("48 8B 48 30"), 0x1300)[1] == "find_in_func: the pattern is not in the function"
    assert find_in_func(img, Pattern.parse("8B 81 ?? 01 00 00"), 0x1300)[1] == \
        "find_in_func: the pattern is not unique in the function"
    assert find_in_func(img, Pattern.parse("90"), 0x1727)[1] == \
        "find_in_func: no function in the exception directory holds the cursor"


def test_find_in_func_refuses_a_function_over_512_kb(monkeypatch):
    from cdal_tools import pattern
    monkeypatch.setattr(pattern, "FIND_IN_FUNC_MAX", 0x20)  # Direct and its parts are 0x29 bytes
    assert find_in_func(_img(), Pattern.parse("48 83 C4 20"), 0x1300)[1] ==         "find_in_func: the function is larger than 512 KB"
    monkeypatch.undo()
    data = bytearray(fixture.build_image())
    struct.pack_into("<I", data, 0x2700 + 6 * 4 + 4, 0x1300 + 512 * 1024)  # Direct's end, far past the image
    assert find_in_func(_img(data), Pattern.parse("48 83 C4 20"), 0x1300)[1] == \
        "find_in_func: the function lies outside the image"


def test_a_match_another_mod_hooked_is_not_found():
    """Another mod's hook jump over the bytes find_in_func looks for: it fails closed rather than finding them
    somewhere else. (CDAL's own hooks are put back first in cdal.hpp; tests/cpp/test_core.cpp checks that.)"""
    data = bytearray(fixture.build_image())
    data[0x130A:0x130F] = b"\xE9\x00\x00\x00\x00"
    assert find_in_func(_img(data), Pattern.parse("48 83 C4 20"), 0x1300)[1] == \
        "find_in_func: the pattern is not in the function"


def test_a_hooked_match_refuses_recipes_that_read_after_func_start():
    data = bytearray(fixture.build_image())
    data[0x1300:0x1305] = b"\xE9\x00\x00\x00\x00"
    img = _img(data)
    assert not _recipe_reads_hooked(parse_ops(["func_start"]), img, 0x1300)
    assert _recipe_reads_hooked(parse_ops(["func_start", "read u8 0x20"]), img, 0x1300)
    assert _recipe_reads_hooked(parse_ops(["func_start", "add 0x40"]), img, 0x1300)
    assert _recipe_reads_hooked(parse_ops(["add 0x40", "find_in_func 5B C3"]), img, 0x1300)
    assert not _recipe_reads_hooked(parse_ops(["add 0x40"]), img, 0x1300)


def _db(tmp_path, sigs):
    import json
    root = tmp_path / "db"
    (root / "symbols").mkdir(parents=True)
    (root / "builds").mkdir()
    (root / "symbols" / "t.json").write_text(json.dumps({"symbols": [
        {"id": 1, "name": "T::F", "kind": "function", "signatures": sigs}]}), encoding="utf-8")
    (root / "ids.lock.json").write_text(json.dumps({"ids": {"1": {"name": "T::F", "kind": "function"}}}))
    return sourcedb.load(root)


def test_validate_wants_a_signature_older_cdal_can_run(tmp_path):
    only = [{"pattern": "str abc", "ops": ["func_start"]}]
    db = _db(tmp_path, only)
    assert any("cdal.dll before 0.8" in e for e in sourcedb.validate(db))
    assert not any("cdal.dll before 0.8" in e for e in sourcedb.validate(db, need_fallback=False))
    db = _db(tmp_path / "2", only + [{"pattern": "40 53 48 83 EC 20 8B D9", "ops": []}])
    assert not any("cdal.dll before 0.8" in e for e in sourcedb.validate(db))


def test_request_writes_signatures_without_byte_distances():
    pytest.importorskip("capstone")
    from cdal_tools import request

    img = _img()
    md, funcs = request._disassembler(), request.Functions(img)
    text = "str " + fixture.STR_TEXT
    sig = request.func_signature(md, img, 0x1300, funcs)
    assert (sig.pattern, sig.ops) == (text, ["func_start"])
    sig = request.func_signature(md, img, 0x130A, funcs)
    assert (sig.pattern, sig.ops) == (text, ["func_start", "find_in_func 48 83 C4 20 5B C3"])
    sig = request.func_signature(md, img, 0x1600, funcs)  # in a chained part
    assert sig.ops == ["func_start", "find_in_func 8B 81 A8 01 00 00"]
    assert request.func_signature(md, img, 0x1727, funcs) is None  # in no function
    # make_signature asks for it only with func_ops; by default it stays a plain byte signature.
    assert not request.make_signature(md, img, 0x130A, funcs).pattern.startswith("str ")
    assert request.make_signature(md, img, 0x130A, funcs, func_ops=True).ops[-1].startswith("find_in_func")


def test_migration_variants():
    from cdal_tools import migrate

    v = migrate._variants("function", "str abc", ["add -0x19", "expect 48 8B C4"])
    assert v == [["func_start"], ["func_start", "expect 48 8B C4"]]  # the prologue's expect dropped first
    v = migrate._variants("function", "str abc", ["add -0x19", "expect 48 8B C4", "add 4"])
    assert v == [["func_start", "expect 48 8B C4", "add 4"]]  # other ops follow: kept
    assert migrate._variants("code", "str abc", ["add -0x19", "expect 48 8B C4"]) == []
    ops = ["ptr 0x38", "add 0x10", "expect 48 89 5C 24 08 57", "call", "expect 40 53", "add 0x8",
           "expect 8B 81 A8 01 00 00", "add 0x2"]
    v = migrate._variants("code", "rtti .?AVX@@", ops)
    assert v[0] == ["ptr 0x38", "find_in_func 48 89 5C 24 08 57", "call", "expect 40 53",
                    "find_in_func 8B 81 A8 01 00 00", "add 0x2"]  # both pairs, then each alone
    assert len(v) == 3
    # An expect with too few fixed bytes, or an add that doesn't start at a function's start, stays.
    assert migrate._variants("code", "rtti .?AVX@@", ["ptr 0x8", "add 0x10", "expect E8 ?? ?? ?? ??"]) == []
    assert migrate._variants("code", "rtti .?AVX@@", ["ptr 0x8", "add 0x10", "rip 1 5", "add 0x4",
                                                       "expect 48 89 5C 24 08 57"]) == [
        ["ptr 0x8", "add 0x10", "rip 1 5", "find_in_func 48 89 5C 24 08 57"]]


def test_migration_keeps_every_build_the_old_signature_had():
    from cdal_tools import migrate

    c = migrate.Candidate(1, "T", "function", 0, "str abc", ["add -0x10"], [["func_start"], ["func_start", "x"]])
    c.results = {"a": {"stored": 5, "old": 5, "new": [5, 5]}, "b": {"stored": 7, "old": None, "new": [None, 7]}}
    assert migrate.choose(c) == 0  # b had nothing before either
    c.results["b"]["new"] = [9, 7]
    assert migrate.choose(c) == 1  # the first gives a wrong value on b
    c.results["a"]["new"] = [5, None]
    assert migrate.choose(c) is None  # the second loses a


def test_migration_never_keeps_a_distance_from_the_found_bytes():
    """`add N; expect P; add -N` (a check of the slot's function, then back to its start) becomes `find_in_func P;
    func_start`; any other move by a distance from P after it would be stale once P moved, so the pair stays."""
    from cdal_tools import migrate

    p = "expect E8 ?? ?? ?? ?? 90 48 8B 45 ?? 48 8B 48 68"
    assert migrate._variants("function", "rtti .?AVX@@", ["ptr 0x120", "add 0x29A", p, "add -0x29A"]) == [
        ["ptr 0x120", "find_in_func " + p[len("expect "):], "func_start"]]
    assert migrate._variants("function", "rtti .?AVX@@", ["ptr 0x120", "add 0x29A", p, "add -0x200"]) == []
    assert migrate._variants("code", "rtti .?AVX@@", ["ptr 0x120", "add 0x29A", p, "add 0x40"]) == []
    assert migrate._variants("offset", "rtti .?AVX@@", ["ptr 0x120", "add 0x29A", p, "read u8 13"]) == [
        ["ptr 0x120", "find_in_func " + p[len("expect "):], "read u8 13"]]
    assert migrate._variants("function", "rtti .?AVX@@", ["ptr 0x120", "add 0x29A", p, "call"]) == [
        ["ptr 0x120", "find_in_func " + p[len("expect "):], "call"]]


def test_bit0_indirect_pdata_entries_work_and_fail_closed():
    from cdal_tools import request

    data = bytearray(fixture.build_image())
    # Point 0x1700's .pdata unwind field indirectly (bit 0) to a RUNTIME_FUNCTION at 0x2C00
    # that chains back to 0x1600's unwind info (which chains to 0x1300).
    rf_orig_unwind = struct.unpack_from("<I", data, 0x2700 + 12 * 4 + 8)[0]
    struct.pack_into("<III", data, 0x2C00, 0x1700, 0x1710, rf_orig_unwind)
    struct.pack_into("<I", data, 0x2700 + 12 * 4 + 8, 0x2C00 | 1)
    img = _img(data)
    assert func_start(img, 0x1706) == (0x1300, "")
    assert find_in_func(img, Pattern.parse("8B 81 ?? 01 00 00"), 0x1706)[1] == \
        "find_in_func: the pattern is not unique in the function"
    assert find_in_func(img, Pattern.parse("48 83 C4 20"), 0x1706) == (0x130A, "")
    assert find_in_func(img, Pattern.parse("8B 81 A8 01 00 00"), 0x1302) == (0x1600, "")
    assert request.Functions(img).containing(0x1706) == 0x1300

    # Too many indirect hops fail closed (> 8 hops).
    chain_base = 0x2B00
    for i in range(9):
        nxt = (chain_base + (i + 1) * 12) | 1 if i < 8 else rf_orig_unwind
        struct.pack_into("<III", data, chain_base + i * 12, 0x1700, 0x1710, nxt)
    struct.pack_into("<I", data, 0x2700 + 12 * 4 + 8, chain_base | 1)
    assert func_start(_img(data), 0x1706)[1] == "func_start: the function's unwind information is unreadable"

    # Unreadable bit-0 indirect target fails closed.
    struct.pack_into("<I", data, 0x2700 + 12 * 4 + 8, 0x7FFFFFF1)
    assert func_start(_img(data), 0x1706)[1] == "func_start: the function's unwind information is unreadable"


def test_find_ptr_parse_lookup_fallback_and_hooked(tmp_path, monkeypatch):
    import sys

    ops = parse_ops(["find_ptr", "add -0x10"])
    assert recipe_text(ops) == "find_ptr; add -0x10"
    assert uses_find_ptr(ops) and uses_find_ptr(["find_ptr"]) and not uses_find_ptr(["func_start"])
    for bad in ("find_ptr 1", "read u8 0; find_ptr"):
        with pytest.raises(PatternError):
            parse_ops(bad)

    img = _img()
    assert find_ptr(img, 0x1100) == (0x2548, "")
    assert find_ptr(img, 0x1200) == (0x2550, "")
    assert find_ptr(img, 0x1400)[1] == "find_ptr: no pointer to the cursor in data sections"
    assert find_ptr(img, 0x999999)[1] == "find_ptr: no pointer to the cursor in data sections"
    assert find_ptr(img, 0x1300)[1] == "find_ptr: pointer to the cursor is not unique in data sections"

    # Non-numpy _offsets fallback must give identical results.
    monkeypatch.setitem(sys.modules, "numpy", None)
    assert find_ptr(img, 0x1100) == (0x2548, "")
    assert find_ptr(img, 0x1400)[1] == "find_ptr: no pointer to the cursor in data sections"
    assert find_ptr(img, 0x1300)[1] == "find_ptr: pointer to the cursor is not unique in data sections"

    # Hooked-start checks mirror C++.
    data = bytearray(fixture.build_image())
    data[0x1300:0x1305] = b"\xE9\x00\x00\x00\x00"
    jimg = _img(data)
    assert not _recipe_reads_hooked(parse_ops(["find_ptr", "ptr 8"]), jimg, 0x1300)
    assert _recipe_reads_hooked(parse_ops(["func_start", "find_ptr"]), jimg, 0x1300)

    # Validation requires a fallback without find_ptr or func_start/find_in_func.
    only_fp = [{"pattern": "40 53 48 83 EC 20 8B D9", "ops": ["find_ptr"]}]
    db = _db(tmp_path / "fp1", only_fp)
    assert any("cdal.dll before 0.9" in e for e in sourcedb.validate(db))
    assert not any("cdal.dll before 0.9" in e for e in sourcedb.validate(db, need_fallback=False))
    db_mixed = _db(tmp_path / "fp2", only_fp + [{"pattern": "str abc", "ops": ["func_start"]}])
    assert any("cdal.dll before 0.9" in e for e in sourcedb.validate(db_mixed))
    db_ok = _db(tmp_path / "fp3", only_fp + [{"pattern": "40 53 48 83 EC 20 8B D9", "ops": []}])
    assert not any("cdal.dll before 0.9" in e for e in sourcedb.validate(db_ok))

