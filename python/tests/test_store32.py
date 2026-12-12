"""Instruction-boundary and error cases for the EAX field-store reader."""

import pytest

from cdal_tools import fixture, pattern, pe, sourcedb


def _read(hex_bytes, offset=0, cursor=0):
    data = bytes.fromhex(hex_bytes)
    img = pe.Image(data, 0, len(data))
    return pattern.run_ops(img, cursor, pattern.parse_ops(f"read store32 {offset}"))


def test_store32_is_a_terminal_value_read():
    ops = pattern.parse_ops("add 1; read store32 -1")
    assert pattern.recipe_text(ops) == "add 0x1; read store32 -0x1"
    assert pattern.produces_value(ops) and ops[-1].kind == "readstore32"
    assert pattern.uses_store32(ops) and pattern.uses_store32(["add 1", "read  store32  -1"])
    assert not pattern.uses_store32(["read u32 0"])
    for bad in ("read store32", "read store32 1 2", "read store32 N", "read store32 0; add 1"):
        with pytest.raises(pattern.PatternError):
            pattern.parse_ops(bad)
    result = _read("90 89 47 04", offset=-1, cursor=2)
    assert result.ok and result.is_value and result.value == 4


@pytest.mark.parametrize("base", [6, 7])
@pytest.mark.parametrize("mode, disp, expected", [
    (0, "", 0), (1, "00", 0), (1, "7F", 127),
    (2, "00 00 00 00", 0), (2, "80 00 00 00", 128), (2, "FF FF FF 7F", 0x7FFFFFFF),
])
def test_store32_reads_only_the_instruction(base, mode, disp, expected):
    result = _read(f"89 {mode << 6 | base:02X} {disp}")
    assert result.ok and result.is_value and result.value == expected


def test_store32_rejects_nonmatching_opcodes_and_addressing_modes():
    for modrm in set(range(256)) - {0x06, 0x07, 0x46, 0x47, 0x86, 0x87}:
        result = _read(f"89 {modrm:02X} 00 00 00 00")
        assert not result.ok and result.error == "read store32: expected mov [rsi/rdi + disp], eax"
    for raw in ("8B 06", "88 07", "48 89 06", "66 89 07", "67 89 06"):
        result = _read(raw)
        assert not result.ok and result.error == "read store32: expected mov [rsi/rdi + disp], eax"


def test_store32_rejects_negative_and_truncated_displacements():
    for raw in ("89 46 80", "89 47 FF", "89 86 00 00 00 80", "89 87 FF FF FF FF"):
        result = _read(raw)
        assert not result.ok and result.error == "read store32: negative displacement"
    for raw in ("", "89", "89 46", "89 87", "89 87 01", "89 87 01 00", "89 87 01 00 00"):
        result = _read(raw)
        assert not result.ok and result.error == "read out of image"
    for offset in (-1, 1, -(1 << 63), (1 << 63) - 1):
        result = _read("89 07", offset)
        assert not result.ok and result.error == "read out of image"


def test_store32_hook_overlap_accounts_for_the_longest_store():
    data = bytes.fromhex("89 86 00 00 00 E9 00 00 00 00")
    img = pe.Image(data, 0, len(data))
    assert pattern._recipe_reads_hooked(pattern.parse_ops("read store32 -5"), img, 5)
    assert not pattern._recipe_reads_hooked(pattern.parse_ops("read store32 -6"), img, 5)


def test_store32_needs_a_compatible_fallback(tmp_path):
    from cdal_tools import migrate

    fixture.write_source_db(tmp_path)
    db = sourcedb.load(tmp_path)
    symbol = db.by_name()["Test::StoreImplicit"]
    store, legacy = symbol.signatures
    assert not migrate.is_classic(store)
    assert migrate.is_classic(legacy)
    symbol.signatures = [store]
    assert any("read store32" in e for e in sourcedb.validate(db))
    assert not sourcedb.validate(db, need_fallback=False)
    for op in ("find_ptr", "func_start", "find_in_func 89"):
        symbol.signatures = [store, sourcedb.Signature("8B 03", [op, "read u8 0"])]
        assert any("read store32" in e for e in sourcedb.validate(db))
    symbol.signatures = [store, legacy]
    assert not sourcedb.validate(db)
