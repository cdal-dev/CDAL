"""Offsets read from the game's own data loaders (loader_fields.py), on a loader made up here."""
import struct

import pytest

from cdal_tools import audit, cli, loader_fields, pe, sourcedb

pytest.importorskip("numpy")
pytest.importorskip("capstone")

CODE, TEXT, UNWIND, PDATA = 0x1000, 0x3000, 0x3F00, 0x3F80
READ, LOG = 0x2000, 0x2100  # called, never decoded


def _rel(at: int, size: int, target: int) -> bytes:
    return struct.pack("<i", target - (at + size))


def image(fields: list[tuple[str, int, str]], cls: str = "CharacterInfo", timestamp: int = 1) -> pe.Image:
    """One loader: bool Load(reader, row). Each field is (name, offset, how): "direct" reads into the row, "temp" into
    the stack and then stores it, and "shared" reports its failure together with the field before it."""
    data = bytearray(0x4000)
    code = bytearray(bytes.fromhex("4889cb 4889d7"))  # mov rbx, rcx; mov rdi, rdx
    fail: list[tuple[int, int]] = []                  # (where the jump's rel32 is, message)

    def emit(raw: bytes) -> None:
        code.extend(raw)

    def call(target: int) -> None:
        emit(b"\xe8" + _rel(CODE + len(code), 5, target))

    at, messages = TEXT, []
    for name, _, _ in fields:
        text = f"{cls}의 {name}를 읽어들이는데 실패했다. [Line: %d]".encode("utf-8") + b"\0"
        data[at : at + len(text)] = text
        messages.append(at)
        at = (at + len(text) + 16) & ~15
    for n, (_, offset, how) in enumerate(fields):
        emit(bytes.fromhex("488d542420") if how == "temp" else b"\x48\x8d\x97" + struct.pack("<i", offset))  # lea rdx, ...
        emit(bytes.fromhex("41b804000000 4889d9"))    # mov r8d, 4; mov rcx, rbx
        call(READ)
        emit(bytes.fromhex("84c0 0f84"))              # test al, al; je
        fail.append((len(code), n - 1 if how == "shared" else n))
        emit(bytes(4))
        if how == "temp":
            emit(bytes.fromhex("8b442420 8987") + struct.pack("<i", offset))  # mov eax, [rsp+20h]; mov [rdi+offset], eax
    emit(b"\xc3")
    landing = {}
    for n in range(len(fields)):
        landing[n] = len(code)
        emit(b"\x48\x8d\x0d" + _rel(CODE + len(code), 7, messages[n]))  # lea rcx, message
        call(LOG)
        emit(b"\xc3")
    for where, n in fail:
        code[where : where + 4] = struct.pack("<i", landing[n] - (where + 4))
    data[CODE : CODE + len(code)] = code
    struct.pack_into("<I", data, 0x3C, 0x80)
    struct.pack_into("<II", data, 0x80 + 24 + 112 + 24, PDATA, 12)
    struct.pack_into("<III", data, PDATA, CODE, CODE + len(code), UNWIND)
    data[UNWIND] = 1
    return pe.Image(bytes(data), timestamp, len(data), [
        pe.Section(".text", CODE, 0x2000, 0x60000020), pe.Section(".rdata", TEXT, 0x1000, 0x40000040)])


def test_reads_the_offset_of_each_named_field():
    img = image([("_key", 0, "direct"), ("_level", 0x18, "temp"), ("_trapFoodData", 0x330, "direct")])
    assert loader_fields.read(img) == {"CharacterInfo": {"_key": 0, "_level": 0x18, "_trapFoodData": 0x330}}


def test_an_unclear_field_has_no_offset():
    # two reads that lead to one message, and two fields at one place: neither is guessed
    img = image([("_a", 0, "direct"), ("_b", 4, "direct"), ("_c", 8, "shared"), ("_d", 0x10, "direct"), ("_e", 0x10, "temp")])
    assert loader_fields.read(img)["CharacterInfo"] == {"_a": 0, "_b": None, "_c": None, "_d": None, "_e": None}


def _symbol(sid, name, description=""):
    return sourcedb.Symbol(sid, name, "offset", description, [])


def test_game_field_goes_by_name_or_description_and_the_known_value():
    fields = {"CharacterInfo": {"_trapFoodData": 0x328, "_level": 0x18, "_other": None}}
    find = lambda s, v: loader_fields.game_field(s, fields, v)  # noqa: E731
    assert find(_symbol(1, "CharacterInfo::TrapFoodData"), 0x328) == ("CharacterInfo", "_trapFoodData")
    assert find(_symbol(1, "pa::CharacterInfo::TrapFoodData"), 0x328) == ("CharacterInfo", "_trapFoodData")
    assert find(_symbol(1, "CharacterInfo::TrapFoodData"), 0x330) is None
    assert find(_symbol(1, "CharacterInfo::Rank", "The loader calls it _level."), 0x18) == ("CharacterInfo", "_level")
    assert find(_symbol(1, "Actor::Key"), 0) is None


def test_audit_flags_an_offset_that_stayed_while_the_field_moved():
    old = image([("_level", 0x18, "direct"), ("_trapFoodData", 0x328, "direct")])
    new = image([("_level", 0x18, "direct"), ("_dialogs", 0x328, "direct"), ("_trapFoodData", 0x330, "direct")], timestamp=2)
    db = sourcedb.SourceDB(None, [_symbol(1, "CharacterInfo::TrapFoodData"), _symbol(2, "CharacterInfo::Level"),
                                  _symbol(3, "Actor::Key")], [], {})
    prev = sourcedb.Build("1.0.0.1", 1, len(old.data), {n: sourcedb.BuildValue(v, "resolved") for n, v in
                                                       {1: 0x328, 2: 0x18, 3: 0x20}.items()}, {})
    seen = {}
    (f,) = audit.loader_findings(db, {1: 0x328, 2: 0x18, 3: 0x20}, new, prev, old, seen)
    assert f.id == 1 and f.why == ["the game's loader puts CharacterInfo._trapFoodData at 0x330"]
    assert seen == {1: False, 2: True}
    assert audit.loader_findings(db, {1: 0x330, 2: 0x18, 3: 0x20}, new, prev, old, {}) == []
    # a value the old loader doesn't confirm says nothing about the new build
    prev.values[1] = sourcedb.BuildValue(0x100, "resolved")
    assert audit.loader_findings(db, {1: 0x100, 2: 0x18, 3: 0x20}, new, prev, old, {}) == []

    res = audit.audit(db, {1: 0x328, 2: 0x18}, new, sourcedb.Build(
        "1.0.0.1", 1, len(old.data), {1: sourcedb.BuildValue(0x328, "resolved"), 2: sourcedb.BuildValue(0x18, "resolved")}, {}), old,
        log=lambda s: None, build="1.0.0.2", layout=False)
    assert [x.id for x in res.findings] == [1] and res.blockers and res.to_json()["loader_fields"] == {"1": False, "2": True}
    assert "1 of 2 data-table offsets" in audit.markdown("1.0.0.2", res)


def test_fields_command(monkeypatch, tmp_path, capsys):
    monkeypatch.setattr(cli.pe, "load_image", lambda p: image([("_key", 0, "direct"), ("_level", 0x18, "direct")]))
    out = tmp_path / "fields.json"
    assert cli.main(["fields", "game.exe", "level", "--json", str(out)]) == 0
    text = capsys.readouterr().out
    assert "+0x18  _level" in text and "_key" not in text and "1 fields in 1 classes, 1 with an offset" in text
    assert '"offset": "0x18"' in out.read_text(encoding="utf-8")
