"""Contract adapter schema, binary format, catalog, mod-status, and repair carry-forward tests."""

from pathlib import Path
from types import SimpleNamespace
import json
import struct

import pytest

from cdal_tools import audit, binfmt, catalog, cli, mods, repair, site, site_hub, sourcedb, suggest


def _entry(eid: int, name: str, kind: str = "function", status: str = "missing", value: int = 0) -> binfmt.Entry:
    return binfmt.Entry(eid, name, kind, status, value, [])


def test_binfmt_adapter_roundtrip_all_kinds():
    entries = [
        _entry(10, "Old::InsertOut", kind="function"),
        _entry(11, "Old::InsertConst", kind="function"),
        _entry(12, "Old::MoveArg", kind="function"),
        _entry(13, "Old::DropArg", kind="function"),
        _entry(14, "Old::RetPtrScalar", kind="function"),
        _entry(15, "Old::ScalarRetPtr", kind="function"),
        _entry(16, "Old::RegAlias", kind="code"),
        _entry(17, "Old::RetAddr", kind="code"),
        _entry(100, "New::Target1", kind="function", status="verified", value=0x1110),
        _entry(101, "New::Target2", kind="function", status="resolved", value=0x2220),
        _entry(102, "New::TargetCode", kind="code", status="verified", value=0x3330),
    ]
    p_move = bytes([2, 0, 1]) + b"\x00" * 13
    p_alias = bytes([binfmt.ADAPTER_REGS["rdi"], binfmt.ADAPTER_REGS["rbx"]]) + b"\x00" * 14
    p_ret = bytes([binfmt.ADAPTER_REGS["rsi"], binfmt.ADAPTER_REGS["r12"]]) + b"\x00" * 14
    adapters = [
        binfmt.Adapter(10, 100, "insert_arg",
                       binfmt.ADAPTER_FLAG_CHECKED | binfmt.ADAPTER_FLAG_RETURNS_OUT_PTR,
                       2, 1, 4, (0x12345678).to_bytes(8, "little") + b"\x00" * 8),
        binfmt.Adapter(11, 101, "insert_arg",
                       binfmt.ADAPTER_FLAG_SOURCE_CONST,
                       2, 0, 8, (0xCAFEBABE00000001).to_bytes(8, "little") + b"\x00" * 8),
        binfmt.Adapter(12, 100, "move_arg", binfmt.ADAPTER_FLAG_CHECKED, 3, 0, 0, p_move),
        binfmt.Adapter(13, 100, "drop_arg", 0, 3, 2, 0, (0x7).to_bytes(8, "little") + b"\x00" * 8),
        binfmt.Adapter(14, 100, "return_ptr_to_value", 0, 2, 1, 4, b"\x00" * 16),
        binfmt.Adapter(15, 101, "return_ptr_to_value", binfmt.ADAPTER_FLAG_SCALAR_TO_OUT_PTR, 3, 1, 8, b"\x00" * 16),
        binfmt.Adapter(16, 102, "reg_alias", binfmt.ADAPTER_FLAG_CHECKED, 0, 1, 0, p_alias),
        binfmt.Adapter(17, 102, "return_address_map", 0, 0, 5, 1, p_ret),
    ]
    cf = binfmt.CdalFile(
        build="1.0.0.9999",
        pe_timestamp=0x12345678,
        size_of_image=0x200000,
        flags=binfmt.FLAG_HAS_VALUES,
        entries=entries,
        checked_ids=[100, 102],
        adapters=adapters,
    )
    raw = binfmt.write(cf)
    rt = binfmt.read(raw)
    assert rt.flags & binfmt.FLAG_HAS_ADAPTERS
    assert rt.flags & binfmt.FLAG_CHECKED_IDS
    assert rt.checked_ids == [100, 102]
    assert rt.adapters == adapters

    # CHKD remains at exact EOF, right after strings table.
    magic, _, _, _, _, _, _, _, _, stoff, stsize, _ = binfmt.HEADER.unpack_from(raw)
    assert magic == binfmt.MAGIC
    chkd_off = stoff + stsize
    assert raw[chkd_off:chkd_off + 4] == b"CHKD"


def test_binfmt_rejects_invalid_adapters():
    entries = [
        _entry(1, "Old::A", kind="function"),
        _entry(2, "New::B", kind="function", status="verified", value=0x1000),
        _entry(3, "New::C", kind="function", status="verified", value=0x2000),
        _entry(4, "Old::Code", kind="code"),
        _entry(5, "New::Code", kind="code", status="verified", value=0x3000),
    ]
    ad = binfmt.Adapter(1, 2, "insert_arg", 0, 2, 1, 4, b"\x00" * 16)
    with pytest.raises(ValueError, match="build database"):
        binfmt.write(binfmt.CdalFile("scan", 0, 0, 0, entries, [], [ad]))
    with pytest.raises(ValueError, match="checked"):
        binfmt.write(binfmt.CdalFile("1.0", 1, 0x10000, binfmt.FLAG_HAS_VALUES, entries, [],
                                     [binfmt.Adapter(1, 2, "insert_arg", binfmt.ADAPTER_FLAG_CHECKED, 2, 1, 4, b"\x00" * 16)]))
    # Target cannot itself be adapted (no adapter chains).
    chain = [
        binfmt.Adapter(1, 2, "insert_arg", 0, 2, 1, 4, b"\x00" * 16),
        binfmt.Adapter(2, 3, "drop_arg", 0, 2, 1, 0, b"\x00" * 16),
    ]
    with pytest.raises(ValueError, match="missing with no signatures"):
        binfmt.write(binfmt.CdalFile("1.0", 1, 0x10000, binfmt.FLAG_HAS_VALUES, entries, [], chain))
    # Invalid move_arg permutation.
    with pytest.raises(ValueError, match="bijection"):
        binfmt.write(binfmt.CdalFile("1.0", 1, 0x10000, binfmt.FLAG_HAS_VALUES, entries, [],
                                     [binfmt.Adapter(1, 2, "move_arg", 0, 2, 0, 0, b"\x00" * 16)]))
    # Duplicate register alias.
    dup_alias = bytes([binfmt.ADAPTER_REGS["rbx"], binfmt.ADAPTER_REGS["rdi"],
                       binfmt.ADAPTER_REGS["rbx"], binfmt.ADAPTER_REGS["rsi"]]) + b"\x00" * 12
    with pytest.raises(ValueError, match="duplicate register"):
        binfmt.write(binfmt.CdalFile("1.0", 1, 0x10000, binfmt.FLAG_HAS_VALUES, entries, [],
                                     [binfmt.Adapter(4, 5, "reg_alias", 0, 0, 2, 0, dup_alias)]))
    # Cross-class register alias (GPR -> XMM) rejected.
    cross_alias = bytes([binfmt.ADAPTER_REGS["rdi"], binfmt.ADAPTER_REGS["xmm0"]]) + b"\x00" * 14
    with pytest.raises(ValueError, match="invalid or duplicate register alias"):
        binfmt.write(binfmt.CdalFile("1.0", 1, 0x10000, binfmt.FLAG_HAS_VALUES, entries, [],
                                     [binfmt.Adapter(4, 5, "reg_alias", 0, 0, 1, 0, cross_alias)]))


def test_binfmt_rejects_malformed_adpt_chunk():
    entries = [_entry(1, "Old::A", kind="code"), _entry(2, "New::B", kind="code", status="verified", value=0x1000)]
    ad = binfmt.Adapter(1, 2, "reg_alias", 0, 0, 1, 0,
                        bytes([binfmt.ADAPTER_REGS["rdi"], binfmt.ADAPTER_REGS["rbx"]]) + b"\x00" * 14)
    raw = bytearray(binfmt.write(binfmt.CdalFile("1.0", 1, 0x10000, binfmt.FLAG_HAS_VALUES, entries, [], [ad])))
    _, _, _, _, _, n, eoff, nsig, soff, stoff, stsize, _ = binfmt.HEADER.unpack_from(raw)
    adpt_off = soff + nsig * binfmt.SIG.size
    assert raw[adpt_off:adpt_off + 4] == b"ADPT"
    bad = bytearray(raw)
    bad[adpt_off:adpt_off + 4] = b"BAD!"
    with pytest.raises(ValueError, match="invalid adapter chunk"):
        binfmt.read(bytes(bad))
    # Header strings_offset (byte offset 32) overlapping ADPT must be rejected.
    bad_stoff = bytearray(raw)
    struct.pack_into("<I", bad_stoff, 32, adpt_off + 4)
    with pytest.raises(ValueError):
        binfmt.read(bytes(bad_stoff))


def _make_source_db(tmp_path: Path, adapters: dict | None = None, *, checked: list[int] | None = None) -> Path:
    root = tmp_path / "db"
    (root / "symbols").mkdir(parents=True)
    (root / "builds").mkdir(parents=True)
    (root / "mods").mkdir(parents=True)
    gc_prev = {
        "signature": 0,
        "how": "synthetic unit-test game_code proof",
        "checked_builds": ["1.0.0.3850"],
        "agreed_runs": 2,
        "tools": ["Ghidra"],
    }
    gc_new = {
        "signature": 0,
        "how": "synthetic unit-test game_code proof",
        "checked_builds": ["1.0.0.3999"],
        "agreed_runs": 2,
        "tools": ["Ghidra"],
    }
    syms = {
        "group": "LoadingManager",
        "symbols": [
            {
                "id": 39,
                "name": "LoadingManager::QueueRequest",
                "kind": "function",
                "description": "fn(manager RCX, request RDX)",
                "signatures": [{"pattern": "48 89 5C 24 08 57 48 83 EC 20", "ops": []}],
            },
            {
                "id": 43,
                "name": "SaveGame::LoadSlot_QueueCall",
                "kind": "code",
                "description": "call site in LoadSlot",
                "signatures": [{"pattern": "48 8B C8 48 8B D6 E8 ?? ?? ?? ??", "ops": ["add 6"]}],
            },
            {
                "id": 44,
                "name": "LoadingManager::OldAlt",
                "kind": "function",
                "description": "extra test symbol for chain validation",
                "signatures": [{"pattern": "40 53 48 83 EC 20 33 DB", "ops": []}],
            },
            {
                "id": 5665,
                "name": "LoadingManager::Finish_StateWrite_Store",
                "kind": "code",
                "description": "RDI holds manager",
                "signatures": [{"pattern": "C6 87 54 02 00 00 19", "ops": ["expect C6 87"]}],
                "game_code": gc_prev,
            },
            {
                "id": 6322,
                "name": "LoadingManager::QueueRequestOut",
                "kind": "function",
                "description": "u32* fn(manager RCX, u32* out RDX, request R8)",
                "signatures": [{"pattern": "48 89 5C 24 08 57 48 83 EC 30", "ops": ["expect 48 89"]}],
                "game_code": gc_new,
            },
            {
                "id": 6323,
                "name": "SaveGame::LoadSlot_QueueRequestOutCall",
                "kind": "code",
                "description": "call site inside LoadSlot",
                "signatures": [{"pattern": "48 8B C8 4C 8B C6 E8 ?? ?? ?? ?? 90", "ops": ["expect 48 8B", "add 6"]}],
                "game_code": gc_new,
            },
            {
                "id": 6325,
                "name": "LoadingManager::Finish_StateWrite_StoreRbx",
                "kind": "code",
                "description": "RBX holds manager",
                "signatures": [{"pattern": "C6 83 54 02 00 00 19", "ops": ["expect C6 83"]}],
                "game_code": gc_new,
            },
        ],
    }
    (root / "symbols" / "loading.json").write_text(json.dumps(syms, indent=2) + "\n", encoding="utf-8")
    lock = {
        "comment": "test lock",
        "ids": {str(s["id"]): {"name": s["name"], "kind": s["kind"]} for s in syms["symbols"]},
    }
    (root / "ids.lock.json").write_text(json.dumps(lock, indent=2) + "\n", encoding="utf-8")
    prev_doc = {
        "build": "1.0.0.3850",
        "pe_timestamp": 1774000000,
        "size_of_image": 0x10000000,
        "bsx_checked": "synthetic baseline build",
        "checked_ids": [39],
        "values": {
            "39": {"status": "verified", "value": "0x800000"},
            "43": {"status": "verified", "value": "0x810000"},
            "44": {"status": "resolved", "value": "0x1000"},
            "5665": {"status": "verified", "value": "0x820000"},
        },
    }
    (root / "builds" / "1.0.0.3850.json").write_text(json.dumps(prev_doc, indent=2) + "\n", encoding="utf-8")
    build_doc = {
        "build": "1.0.0.3999",
        "pe_timestamp": 1775647855,
        "size_of_image": 0x10000000,
        "checked_ids": checked if checked is not None else [6322, 6323, 6325],
        "bsx_checked": "synthetic checked build",
        "values": {
            "44": {"status": "resolved", "value": "0x1000"},
            "6322": {"status": "verified", "value": "0x8d8fb0"},
            "6323": {"status": "verified", "value": "0x94a1353"},
            "6325": {"status": "verified", "value": "0x8de247"},
        },
    }
    if adapters is not None:
        build_doc["adapters"] = adapters
    (root / "builds" / "1.0.0.3999.json").write_text(json.dumps(build_doc, indent=2) + "\n", encoding="utf-8")
    return root


def _sample_adapters() -> dict:
    return {
        "39": {
            "target": 6322,
            "kind": "insert_arg",
            "checked": True,
            "params": {
                "pos": 1,
                "source": "out_ptr",
                "out_size": 4,
                "default_out": 0,
                "returns_out_ptr": True,
                "old_arity": 2,
            },
            "reason": "QueueRequest gained u32* result_out",
        },
        "43": {
            "target": 6323,
            "kind": "return_address_map",
            "checked": True,
            "params": {"insn_len": 5},
            "reason": "QueueRequestOut call site shifted by one instruction",
        },
        "5665": {
            "target": 6325,
            "kind": "reg_alias",
            "checked": True,
            "params": {"aliases": [{"old": "rdi", "new": "rbx"}]},
            "reason": "manager register moved from rdi to rbx",
        },
    }


def test_sourcedb_validate_compile_and_catalog_and_mods_and_site(tmp_path: Path):
    root = _make_source_db(tmp_path, _sample_adapters())
    (root / "mods" / "fastload.json").write_text(json.dumps({
        "name": "Crimson FastLoad",
        "author": "Ratty123",
        "features": [
            {"name": "Queue hook", "core": True, "ids": [
                "LoadingManager::QueueRequest",
                "SaveGame::LoadSlot_QueueCall",
                "LoadingManager::Finish_StateWrite_Store",
            ]},
        ],
    }, indent=2) + "\n", encoding="utf-8")

    db = sourcedb.load(root)
    assert sourcedb.validate(db) == []
    b3999 = next(b for b in db.builds if b.build == "1.0.0.3999")
    assert sourcedb.withheld(b3999) == {39, 43, 5665}

    out = tmp_path / "compiled"
    sourcedb.compile_all(db, out)
    build_cdal = binfmt.read((out / "cdal-1.0.0.3999.cdal").read_bytes())
    scan_cdal = binfmt.read((out / "cdal-signatures.cdal").read_bytes())
    assert [a.id for a in build_cdal.adapters] == [39, 43, 5665]
    # Adapted entries have 0 signatures in build db so old cdal.dll fails closed.
    by_id_build = {e.id: e for e in build_cdal.entries}
    assert by_id_build[39].status == "missing" and by_id_build[39].sigs == []
    # Scan DB still carries signatures for unknown builds.
    by_id_scan = {e.id: e for e in scan_cdal.entries}
    assert len(by_id_scan[39].sigs) == 1

    cjson = json.loads(catalog.catalog_json(db))
    by_id_json = {s["id"]: s for s in cjson["ids"]}
    b39 = by_id_json[39]["builds"]["1.0.0.3999"]
    assert b39["status"] == "adapted"
    assert b39["value"] == "0x0"
    assert b39["adapter"]["target_id"] == 6322
    assert b39["adapter"]["target_name"] == "LoadingManager::QueueRequestOut"
    assert b39["adapter"]["kind"] == "insert_arg"
    assert b39["adapter"]["checked"] is True
    assert "**adapted** -> `LoadingManager::QueueRequestOut` (6322)" in catalog.catalog_md(db)

    mod_list = mods.load(db)
    per = mods.build_statuses(db, mod_list)
    st = per["fastload"]["1.0.0.3999"]
    assert st["status"] == "ok"
    assert st["off"] == []
    assert st.get("mod_update", False) is False
    assert [x["id"] for x in st["adapted"]] == [
        "LoadingManager::QueueRequest",
        "SaveGame::LoadSlot_QueueCall",
        "LoadingManager::Finish_StateWrite_Store",
    ]
    counts = dict((b.build, row) for b, row in mods.id_counts(db))["1.0.0.3999"]
    assert counts["found"] == 7  # 4 stored values + 3 adapted IDs
    assert counts["adapted"] == 3

    docs = catalog.docs_dir(db)
    docs.mkdir(parents=True, exist_ok=True)
    for path, content in mods.generated(db, docs).items():
        path.write_text(content, encoding="utf-8")
    site_data = site.build_data(db)
    bstat = site_data["mods"][0]["builds"]["1.0.0.3999"]
    assert bstat["status"] == "ok"
    assert bstat["adapted"] == 3
    assert "mod_update" not in bstat
    tone, label, hover = site_hub._mod_build_label(bstat, "ok")
    assert tone == "ok" and label == "Requirements met" and "3 CDAL IDs" in hover


def test_sourcedb_rejects_invalid_adapters(tmp_path: Path):
    # Checked adapter whose target is not in checked_ids:
    root_bad_chk = _make_source_db(tmp_path / "c1", _sample_adapters(), checked=[6322, 6323])
    errs = sourcedb.validate(sourcedb.load(root_bad_chk))
    assert any("5665" in e and "checked_ids" in e for e in errs)

    # Chained adapter (44 -> 39, while 39 is already adapted):
    bad_chain = _sample_adapters()
    bad_chain["44"] = {
        "target": 39,
        "kind": "insert_arg",
        "params": {"pos": 0, "source": "const", "const_size": 4, "const_value": 1, "old_arity": 1},
    }
    root_chain = _make_source_db(tmp_path / "c2", bad_chain)
    # Remove 44 from values so it only fails on chain/target missing value.
    bpath = root_chain / "builds" / "1.0.0.3999.json"
    bdoc = json.loads(bpath.read_text(encoding="utf-8"))
    bdoc["values"].pop("44", None)
    bpath.write_text(json.dumps(bdoc, indent=2) + "\n", encoding="utf-8")
    errs_chain = sourcedb.validate(sourcedb.load(root_chain))
    assert any("target 39 cannot itself be adapted" in e for e in errs_chain)

    # Cross-class register alias in reg_alias:
    bad_reg = _sample_adapters()
    bad_reg["5665"]["params"]["aliases"] = [{"old": "rdi", "new": "xmm0"}]
    root_reg = _make_source_db(tmp_path / "c3", bad_reg)
    errs_reg = sourcedb.validate(sourcedb.load(root_reg))
    assert any("cannot mix GPR, XMM, and RFLAGS" in e for e in errs_reg)


def test_float_args_on_adapters_that_cross_registers_and_stack():
    insert = {"pos": 2, "source": "const", "const_size": 1, "const_value": 0, "old_arity": 4}
    crossings = sourcedb.adapter_crossings
    assert crossings("insert_arg", insert) == [3]
    assert crossings("insert_arg", {**insert, "old_arity": 3}) == []
    assert crossings("insert_arg", {**insert, "pos": 4, "old_arity": 6}) == []
    assert crossings("move_arg", {"old_arity": 5, "perm": [4, 1, 2, 3, 0]}) == [0, 4]
    assert crossings("drop_arg", {"pos": 0, "old_arity": 6, "default_value": 0}) == [4]
    ret = {"out_pos": 1, "out_size": 4, "old_arity": 5}
    assert crossings("return_ptr_to_value", {**ret, "direction": "out_ptr_to_scalar"}) == [3]
    assert crossings("return_ptr_to_value", {**ret, "direction": "scalar_to_out_ptr"}) == [4]
    assert crossings("reg_alias", {"aliases": []}) == []

    def check(floats=None, **params):
        spec = {"kind": "insert_arg", "params": {**insert, **params}}
        if floats is not None:
            spec["float_args"] = floats
        return sourcedb._validate_float_args(spec)

    assert "add float_args" in check()[0]
    assert check([]) == [] and check([0, 1]) == [] and check(old_arity=3) == []
    assert "can't adapt" in check([3])[0]
    for bad in ([4], [1, 0], [1, 1], ["0"], "xmm3"):
        assert "in order" in check(bad)[0]


def test_repair_wave1_carries_forward_adapters(tmp_path: Path, monkeypatch):
    def run_analyze(subdir: str, resolved_map: dict[int, int], second_findings: dict[int, str],
                    *, write_bsx: bool = False):
        root = _make_source_db(tmp_path / subdir, _sample_adapters())

        def resolve_all(db, img, ids=None, allow_hooked=True, funcs=None, **_):
            miss = {s.id: "no match" for s in db.symbols if s.id not in resolved_map}
            return dict(resolved_map), miss, {"ids": {}}

        def resolve_symbol(sym, img, funcs, allow_hooked=True):
            return None, "", []

        def fake_audit(db, values, img, prev, prev_img, **kw):
            r = audit.AuditResult(prev.build, True)
            if kw.get("second"):
                pass
            r.findings = [audit.Finding(sid, f"Sym::{sid}", "function", 0x1000, values[sid], [why])
                          for sid, why in second_findings.items() if sid in values]
            return r

        monkeypatch.setattr(repair, "resolve_all", resolve_all)
        monkeypatch.setattr(repair, "resolve_symbol", resolve_symbol)
        monkeypatch.setattr(audit, "audit", fake_audit)
        monkeypatch.setattr(suggest, "suggest", lambda *a, **kw: [])
        shared = SimpleNamespace(new_codemap=None, md=None)
        img = SimpleNamespace(timestamp=1776000000, size_of_image=0x10000000)
        old_img = SimpleNamespace(timestamp=1775647855, size_of_image=0x10000000)
        a = repair.analyze(root, img, old_img, "1.0.0.4000", apply_safe=True, quarantine=True,
                           write_bsx_checks=write_bsx, log=lambda s: None, shared=shared)
        written = json.loads((root / "builds" / "1.0.0.4000.json").read_text(encoding="utf-8"))
        return a, written

    # Clean targets: carry all 3 adapters forward with checked reset to False (until explicitly checked).
    a_clean, w_clean = run_analyze("clean", {44: 0x1010, 6322: 0x901000, 6323: 0x902000, 6325: 0x903000}, {})
    assert set(a_clean.adapters) == {39, 43, 5665}
    assert a_clean.dropped_adapters == {}
    assert all(not spec.get("checked") for spec in a_clean.adapters.values())
    assert sorted(w_clean.get("adapters", {})) == ["39", "43", "5665"]
    assert "39" not in w_clean.get("quarantined", {})

    # Flagged target (6322) and missing target (6325): only 43 carries forward; 39 and 5665 drop & quarantine.
    a_bad, w_bad = run_analyze("bad", {44: 0x1010, 6322: 0x901000, 6323: 0x902000}, {6322: "changed body"})
    assert set(a_bad.adapters) == {43}
    assert 39 in a_bad.dropped_adapters and 5665 in a_bad.dropped_adapters
    assert list(w_bad.get("adapters", {})) == ["43"]
    assert "39" in w_bad["quarantined"] and "5665" in w_bad["quarantined"]


def test_replaced_pairs_includes_adapted_targets_for_dual_id_mods(tmp_path: Path):
    root = _make_source_db(tmp_path, _sample_adapters())
    (root / "mods" / "fastload.json").write_text(json.dumps({
        "name": "Crimson FastLoad",
        "author": "Ratty123",
        "features": [
            {"name": "Loading hooks", "core": True, "ids": [
                "LoadingManager::QueueRequest",
                "LoadingManager::QueueRequestOut",
                "SaveGame::LoadSlot_QueueCall",
                "SaveGame::LoadSlot_QueueRequestOutCall",
            ]},
        ],
    }, indent=2) + "\n", encoding="utf-8")

    db = sourcedb.load(root)
    pairs = sourcedb.replaced_pairs(db)
    assert pairs["LoadingManager::QueueRequest"] == ("LoadingManager::QueueRequestOut",)
    assert pairs["SaveGame::LoadSlot_QueueCall"] == ("SaveGame::LoadSlot_QueueRequestOutCall",)

    per = mods.build_statuses(db, mods.load(db))["fastload"]
    assert per["1.0.0.3850"]["status"] == "ok" and per["1.0.0.3850"]["off"] == []
    assert per["1.0.0.3999"]["status"] == "ok" and per["1.0.0.3999"]["off"] == []


def test_write_build_provisionally_quarantines_carried_adapters_before_patch_analyze(tmp_path: Path, monkeypatch):
    """Patch day runs `cdal resolve --build` before `cdal patch-analyze`. A fresh resolve must provisionally
    quarantine adapters from the previous build so `sourcedb.validate()` passes before Wave 1 audits them."""
    root = _make_source_db(tmp_path, _sample_adapters())
    # Step 1: simulate `cdal resolve --build 1.0.0.4014` (target 6323 missing, 6322 and 6325 resolved).
    bf = cli._write_build(
        sourcedb.load(root),
        "1.0.0.4014",
        1776000000,
        0x10000000,
        {44: 0x1010, 6322: 0x901000, 6325: 0x903000},
        {"source": "cdal resolve"},
    )
    after_resolve = json.loads(bf.read_text(encoding="utf-8"))
    assert "adapters" not in after_resolve
    assert sorted(after_resolve.get("quarantined", {})) == ["39", "43", "5665"]
    for sid in ("39", "43", "5665"):
        assert "awaiting audit" in after_resolve["quarantined"][sid]
        assert sourcedb.quarantine_reason(after_resolve["quarantined"][sid]) == "quarantined"
    # Validation must pass immediately so previous-match-meta, patch-analyze, and gen do not abort.
    assert sourcedb.validate(sourcedb.load(root)) == []

    # Step 2: simulate `cdal patch-analyze` reading that already-written build file and match_meta.
    def fake_audit(db, values, img, prev, prev_img, **kw):
        return audit.AuditResult(prev.build, True)

    monkeypatch.setattr(repair, "resolve_symbol", lambda sym, img, funcs, allow_hooked=True: (None, "", []))
    monkeypatch.setattr(audit, "audit", fake_audit)
    monkeypatch.setattr(suggest, "suggest", lambda *a, **kw: [])
    shared = SimpleNamespace(new_codemap=None, md=None)
    img = SimpleNamespace(timestamp=1776000000, size_of_image=0x10000000)
    old_img = SimpleNamespace(timestamp=1775647855, size_of_image=0x10000000)
    a = repair.analyze(
        root, img, old_img, "1.0.0.4014", apply_safe=True, quarantine=True,
        match_meta={"ids": {}}, log=lambda s: None, shared=shared,
    )
    after_analyze = json.loads(bf.read_text(encoding="utf-8"))
    assert set(a.adapters) == {39, 5665}
    assert sorted(after_analyze.get("adapters", {})) == ["39", "5665"]
    assert all(not spec.get("checked") for spec in after_analyze["adapters"].values())
    assert list(after_analyze.get("quarantined", {})) == ["43", "6323"]
    assert "adapter target 6323 needs review" in after_analyze["quarantined"]["43"]
    assert sourcedb.validate(sourcedb.load(root)) == []

    # Step 3: a subsequent re-resolve preserves carried adapters (with checked=False) and existing quarantines.
    cli._write_build(
        sourcedb.load(root),
        "1.0.0.4014",
        1776000000,
        0x10000000,
        {44: 0x1010, 6322: 0x901000, 6325: 0x903000},
        {"source": "cdal resolve"},
    )
    after_reresolve = json.loads(bf.read_text(encoding="utf-8"))
    assert sorted(after_reresolve.get("adapters", {})) == ["39", "5665"]
    assert list(after_reresolve.get("quarantined", {})) == ["43", "6323"]
    assert "adapter target 6323 needs review" in after_reresolve["quarantined"]["43"]
    assert sourcedb.validate(sourcedb.load(root)) == []
