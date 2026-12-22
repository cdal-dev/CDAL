"""Patch Day v2, PR 1: quarantined IDs, fail-closed .cdal files, --no-hooked, match metadata, the structured
rechecked_builds/contract fields and the audit's new blockers."""

import json
from types import SimpleNamespace
import sys

import pytest

from cdal_tools import audit, binfmt, cli, fixture, layout, pe, sourcedb
from cdal_tools.pattern import Pattern, parse_ops, resolve, resolve_signature


def _db(tmp_path, symbols, builds):
    root = tmp_path / "db"
    (root / "symbols").mkdir(parents=True)
    (root / "builds").mkdir()
    (root / "symbols" / "t.json").write_text(json.dumps({"symbols": symbols}), encoding="utf-8")
    for b in builds:
        (root / "builds" / f"{b['build']}.json").write_text(json.dumps(b), encoding="utf-8")
    lock = {"ids": {str(s["id"]): {"name": s["name"], "kind": s["kind"]} for s in symbols}}
    (root / "ids.lock.json").write_text(json.dumps(lock), encoding="utf-8")
    return root


SYMS = [{"id": i, "name": f"T::F{i}", "kind": "function",
         "signatures": [{"pattern": "40 53 48 83 EC 20 8B D9", "ops": []}]} for i in (1, 2, 3, 4)]


def _build(**meta):
    return {"build": "b1", "pe_timestamp": "0x1", "size_of_image": "0x10000",
            "values": {"1": {"value": "0x1300", "status": "resolved"}}, **meta}


def _errors(tmp_path, **meta):
    return sourcedb.validate(sourcedb.load(_db(tmp_path, SYMS, [_build(**meta)])))


# --- quarantined -------------------------------------------------------------------------------------------

def test_a_valid_quarantine_passes(tmp_path):
    assert _errors(tmp_path, quarantined={"2": "suggestion not checked yet", "3": "vtable grew"}) == []


@pytest.mark.parametrize("q, words", [
    ({"3": "x", "2": "y"}, "numeric order"),
    ({"two": "x"}, "numeric"),
    ({"1": "has a value"}, "without a stored value"),
    ({"99": "unknown"}, "active ID"),
    ({"2": ""}, "non-empty string"),
    ({"2": 5}, "non-empty string"),
    ([2], "object of ID number"),
])
def test_a_bad_quarantine_is_refused(tmp_path, q, words):
    errs = _errors(tmp_path, quarantined=q)
    assert any(words in e for e in errs), errs


def test_quarantine_is_distinct_from_held_and_unavailable(tmp_path):
    assert any("bsx_held or unavailable" in e for e in _errors(tmp_path, bsx_held=[2], quarantined={"2": "x"}))
    (tmp_path / "x").mkdir()
    assert any("bsx_held or unavailable" in e
               for e in _errors(tmp_path / "x", unavailable={"2": "removed"}, quarantined={"2": "x"}))


def test_missing_reason_and_words(tmp_path):
    db = sourcedb.load(_db(tmp_path, SYMS, [_build(quarantined={"2": "x"}, bsx_held=[3])]))
    b = db.builds[0]
    assert [sourcedb.missing_reason(b, i) for i in (1, 2, 3, 4)] == [None, "quarantined", "held", "not-found"]
    assert sourcedb.MISSING_WORDS["quarantined"] == "quarantined (under review)"
    assert "quarantined" in sourcedb.MISSING_REASONS


def test_only_a_named_release_takes_an_id_out_of_quarantine(tmp_path, capsys):
    # PF-200: resolving a build again used to publish every quarantined ID whose signature matched
    db = sourcedb.load(_db(tmp_path, SYMS, [_build(quarantined={"2": "x", "3": "y"})]))
    path = cli._write_build(db, "b1", 1, 0x10000, {1: 0x1300, 2: 0x1300}, {})
    doc = json.loads(path.read_text(encoding="utf-8"))
    assert doc["quarantined"] == {"2": "x", "3": "y"} and set(doc["values"]) == {"1"}
    assert "kept  1 IDs" in capsys.readouterr().out
    path = cli._write_build(sourcedb.load(db.root), "b1", 1, 0x10000, {1: 0x1300, 2: 0x1300}, {}, release={2})
    doc = json.loads(path.read_text(encoding="utf-8"))
    assert doc["quarantined"] == {"3": "y"} and set(doc["values"]) == {"1", "2"}
    path = cli._write_build(sourcedb.load(db.root), "b1", 1, 0x10000, {1: 0x1300, 2: 0x1300, 3: 0x1300}, {},
                            release=cli._released(SimpleNamespace(release_quarantined="all"), {1: 1, 2: 2, 3: 3}))
    assert "quarantined" not in json.loads(path.read_text(encoding="utf-8"))


# --- fail-closed .cdal files ------------------------------------------------------------------------------

def test_a_builds_file_withholds_signatures_and_the_signatures_file_keeps_them(tmp_path):
    db = sourcedb.load(_db(tmp_path, SYMS, [_build(quarantined={"2": "x"}, bsx_held=[3],
                                                    unavailable={"4": "changed-meaning"})]))
    out = tmp_path / "out"
    sourcedb.compile_all(db, out)
    exact = {e.id: e for e in binfmt.read((out / "cdal-b1.cdal").read_bytes()).entries}
    scan = {e.id: e for e in binfmt.read((out / "cdal-signatures.cdal").read_bytes()).entries}
    assert [len(exact[i].sigs) for i in (1, 2, 3, 4)] == [1, 0, 0, 0]
    assert [len(scan[i].sigs) for i in (1, 2, 3, 4)] == [1, 1, 1, 1]
    assert exact[1].status == "resolved" and exact[2].status == "missing"


# --- --no-hooked and match metadata -----------------------------------------------------------------------

def test_no_hooked_skips_matches_behind_a_hook_jump():
    body = bytes(range(0x10, 0x40))  # 48 distinct bytes
    tokens = " ".join(f"{b:02X}" for b in body)
    pat = Pattern.parse(tokens)
    hooked = bytes([0xE9, 0, 0, 0, 0]) + body[5:]  # another mod's jmp over the first five bytes
    img = pe.Image(b"\xCC" * 64 + hooked + b"\xCC" * 64, 0, 0x200)
    assert resolve(img, pat, []).hooked
    r = resolve(img, pat, [], allow_hooked=False)
    assert not r.ok and r.error == "pattern not found"
    assert resolve_signature(img, tokens, [], allow_hooked=False).error == "pattern not found"


def test_resolve_writes_match_metadata(tmp_path, fixture_exe):
    root = tmp_path / "db"
    (root / "symbols").mkdir(parents=True)
    (root / "builds").mkdir()
    syms = [{"id": eid, "name": name, "kind": kind,
             "signatures": [{"pattern": pat, "ops": ops, **({"index": idx} if idx is not None else {})}]}
            for eid, name, kind, pat, ops, idx, _ in fixture.SYMBOLS]
    (root / "symbols" / "test.json").write_text(json.dumps({"symbols": syms}))
    assert cli.main(["--db", str(root), "lock"]) == 0
    meta = tmp_path / "meta.json"
    cli.main(["--db", str(root), "resolve", str(fixture_exe), "--no-hooked", "--match-meta", str(meta)])
    doc = json.loads(meta.read_text(encoding="utf-8"))
    assert doc["hooked_search"] is False
    good = {s[0]: s[6] for s in fixture.SYMBOLS if s[6] is not None}
    for sid, v in good.items():
        m = doc["ids"][str(sid)]
        assert m["signatures"] == 1 and m["matched"] == [0] and int(m["values"]["0"], 0) == v
        assert m["recipes"] == audit.signature_digest(sourcedb.load(root).by_id()[sid])


# --- rechecked_builds and contract ------------------------------------------------------------------------

def _sym(**extra):
    return [{"id": 1, "name": "T::F1", "kind": "function", "signatures": [], **extra}]


@pytest.mark.parametrize("extra, words", [
    ({"rechecked_builds": ["1.0.0.3840", "1.0.0.3732"]}, "sorted by build number"),
    ({"rechecked_builds": ["1.0.0.3732", "1.0.0.3732"]}, "unique"),
    ({"rechecked_builds": "1.0.0.3840"}, "list of build names"),
    ({"contract": {"offsets": ["0x30", "0x28"]}}, "numeric order"),
    ({"contract": {"offsets": ["48"]}}, "hex strings"),
    ({"contract": {"arg_regs": ["rbx"]}}, "registers from"),
    ({"contract": {"ret_reg": "rbx"}}, "ret_reg must be"),
    ({"contract": {"size": 4}}, "some of"),
])
def test_bad_structured_fields_are_refused(tmp_path, extra, words):
    errs = sourcedb.validate(sourcedb.load(_db(tmp_path, _sym(**extra), [])))
    assert any(words in e for e in errs), errs


def test_good_structured_fields_pass_and_are_used(tmp_path):
    extra = {"rechecked_builds": ["1.0.0.3732", "1.0.0.3840"],
             "contract": {"offsets": ["0x28", "0x30"], "arg_regs": ["rcx", "rdx"], "ret_reg": "al"}}
    db = sourcedb.load(_db(tmp_path, _sym(**extra), []))
    assert sourcedb.validate(db) == []
    s = db.symbols[0]
    assert audit.rechecked(s, "1.0.0.3840") and not audit.rechecked(s, "1.0.0.3900")
    assert layout.contract_offsets(s) == [0x28, 0x30]


def test_an_argument_register_written_before_it_is_read_is_found():
    md = pytest.importorskip("capstone") and __import__("cdal_tools.request", fromlist=["_disassembler"])._disassembler()
    # mov edx, 1; mov rax, rcx; ret   (RDX overwritten: not an argument any more; RCX read first)
    img = pe.Image(bytes.fromhex("BA01000000488BC1C3"), 0, 0x100)
    assert audit.clobbered_arguments(md, img, 0, ["rcx", "rdx"]) == ["rdx"]
    # xor edx, edx is a write, not a read of EDX
    img = pe.Image(bytes.fromhex("33D2488BC1C3"), 0, 0x100)
    assert audit.clobbered_arguments(md, img, 0, ["rdx"]) == ["rdx"]
    # mov [rsp+10h], rdx; mov edx, 1: read first, so it is an argument
    img = pe.Image(bytes.fromhex("4889542410BA01000000C3"), 0, 0x100)
    assert audit.clobbered_arguments(md, img, 0, ["rdx"]) == []


# --- the audit's signature checks -------------------------------------------------------------------------

class _B:
    def __init__(self, values):
        self.values = {k: sourcedb.BuildValue(v) for k, v in values.items()}
        self.build = "old"


def _sig_db(signatures):
    return sourcedb.SourceDB(None, [sourcedb.Symbol(7, "T::Slot", "function", signatures=signatures)], [], {})


def test_only_new_same_owner_offset_collisions_need_a_review():
    ids = {i: sourcedb.Symbol(i, name, "offset") for i, name in
           enumerate(("A::X", "A::Y", "B::X", "A::Inner::X", "A::Alias", "A::New"), 1)}
    before = _B({1: 12, 2: 14, 3: 16, 4: 18, 5: 12})
    assert not audit.offset_collisions(ids, {1: 10, 2: 12, 3: 10, 4: 10, 5: 10, 6: 10}, before)
    findings = audit.offset_collisions(ids, {1: 12, 2: 12, 3: 12, 4: 12, 6: 12}, before)
    assert set(findings) == {1, 2}


def test_coverage_separates_historical_misses_from_new_losses_including_offsets():
    sigs = [sourcedb.Signature("48 89 01"), sourcedb.Signature("40 57")]
    syms = {i: sourcedb.Symbol(i, f"T::F{i}", "offset" if i == 7 else "data", signatures=sigs,
                              game_code={"signature": 0}) for i in range(5, 10)}
    before = {"values": {"0": "0x100", "1": "0x100"}}
    old_miss = {"values": {"1": "0x100"}}
    old = {"ids": {"5": old_miss, "6": before, "7": before}}
    curr = {str(i): {"values": {"1": "0x200"}} for i in syms}
    curr["6"] = {"values": {"0": "0x200"}}
    curr["8"] = {"values": {"0": "0xDEAD", "1": "0x200"}}
    prev = _B({i: 0x100 for i in syms})
    values = {i: 0x200 for i in (5, 6, 7, 8)}  # no stored 9, even though its pattern matched
    c = audit.signature_coverage(syms, values, curr, prev, old)
    assert c["lost_backup"] == [6, 7] and c["lost_proof"] == [7]
    assert c["fallback"] == c["single_fallback"] == c["unguarded_single_fallback"] == [5, 7]
    assert c["single"] == [5, 6, 7] and c["conflicts"] == [8]
    assert audit.signature_coverage(syms, values, curr, prev, None)["lost_backup"] is None


def test_stale_metadata_and_conflicting_results_cannot_clear_a_layout_check():
    db = _sig_db([sourcedb.Signature("40 57"), sourcedb.Signature("48 89 01")])
    sym = db.by_id()[7]
    data = {"7": {"recipes": audit.signature_digest(sym), "values": {"0": "0x200", "1": "0x200"}}}
    assert audit.resolved_firmly(sym, 0x200, data)
    sym.signatures.reverse()
    assert not audit.resolved_firmly(sym, 0x200, data)
    assert audit.signature_coverage({7: sym}, {7: 0x200}, data, _B({}), None)["missing_metadata"] == [7]
    sym.signatures.reverse()
    data["7"]["values"]["1"] = "0x201"
    assert not audit.resolved_firmly(sym, 0x200, data)
    sym.signatures[1] = sym.signatures[0]
    assert not audit.resolved_firmly(sym, 0x200, {"7": {"values": {"0": "0x200", "1": "0x200"}}})


@pytest.mark.parametrize("kind,backup", [
    ("function", sourcedb.Signature("E8 ?? ?? ?? ??", ["call", "expect 55"],
                                   source="CDAL secondary signature from a separate call site.")),
    ("function", sourcedb.Signature("wstr [field]", ["find_ptr", "ptr 8", "expect 55"])),
    ("offset", sourcedb.Signature("80 79 ?? 00", ["read u8 2"], source="CDAL secondary signature.")),
])
def test_supplemental_route_alone_cannot_clear_review(kind, backup):
    db = _sig_db([sourcedb.Signature("48 89 01"), backup])
    db.symbols[0].kind = kind
    before = {"7": {"values": {"0": "0x100", "1": "0x100"}}}
    meta = {"7": {"values": {"1": "0x200"}}}
    assert not audit.resolved_firmly(db.by_id()[7], 0x100, before)
    assert not audit.resolved_firmly(db.by_id()[7], 0x200, meta)
    found = audit.signature_findings(db, {7: 0x200}, object(), _B({7: 0x100}), object(), meta,
                                     "future", before, shared=object())
    assert found[0].why == ["signature count dropped from 2 to 1 supplemental signature"]
    assert not found[0].cleared


def test_two_byte_patterns_can_shift_to_the_same_wrong_registration():
    db = _sig_db([sourcedb.Signature("str HideDialog"), sourcedb.Signature("48 89 01"),
                  sourcedb.Signature("48 8D 05"), sourcedb.Signature("rtti .?AVDialog@@")])
    db.symbols[0].game_code = {"signature": 0, "checked_builds": ["old"]}
    old = {"7": {"values": {"0": "0x100", "1": "0x100"}}}
    new = {"7": {"values": {"1": "0x200", "2": "0x200"}}}

    def run():
        return audit.signature_findings(db, {7: 0x200}, object(), _B({7: 0x100}), object(), new,
                                        "future", old, shared=object())

    finding, = run()
    assert "lost the named game-code proof" in finding.why[0] and not finding.cleared
    new["7"]["values"]["3"] = "0x200"
    assert run() == []
    del new["7"]["values"]["3"]
    old["7"]["recipes"] = "stale"
    assert run() == []


def test_a_missed_proof_blocks_on_its_declared_build_even_when_a_guarded_backup_matches():
    db = _sig_db([sourcedb.Signature("40 57"), sourcedb.Signature("str Field", ["func_start"])])
    db.symbols[0].game_code = {"signature": 0, "checked_builds": ["checked"]}
    meta = {"7": {"values": {"1": "0x200"}}}
    def run(build):
        return audit.signature_findings(db, {7: 0x200}, object(), _B({7: 0x100}), object(), meta, build)
    assert "checked build" in run("checked")[0].why[0]
    assert run("later") == []
    db.symbols[0].kind = "offset"
    assert "checked build" in run("checked")[0].why[0]


def test_an_offset_read_back_from_its_own_bytes_blocks():
    """PF-220: the open signature stopped matching, and the one that contains 0x328 found another field."""
    db = _sig_db([sourcedb.Signature("48 8B 83 ?? ?? 00 00 48 85 C0 74 10 C3 90", ["read u32 3"]),
                  sourcedb.Signature("48 8B 83 28 03 00 00 48 8D 0D ?? ?? ?? ?? 48 85 C0", ["read u32 3"])])
    db.symbols[0].kind = "offset"
    old = {"7": {"values": {"0": "0x328", "1": "0x328"}}}
    new = {"7": {"values": {"1": "0x328"}}}

    def run(old, new):
        return audit.signature_findings(db, {7: 0x328}, object(), _B({7: 0x328}), object(), new, "future", old)

    finding, = run(old, new)
    assert finding.why == ["only signatures with this offset fixed in their own bytes still match"]
    assert run(old, old) == []  # the open signature still agrees
    assert run(new, new) == []  # it was gone on the previous build already


def test_a_slot_signature_alone_in_a_grown_vtable_blocks(monkeypatch):
    rtti = sourcedb.Signature("rtti .?AVC@pa@@", ["ptr 0x7a8"])
    byte = sourcedb.Signature("48 89 5C 24 10 57", [])
    db = _sig_db([byte, rtti])
    monkeypatch.setattr(audit, "_vtable_sizes", lambda img: {".?AVC@pa@@": img.n})
    # unchanged code: the dropped-signature check stays quiet, the vtable check runs anyway (near copies)
    monkeypatch.setattr(audit, "_code_changed", lambda *a: False)
    monkeypatch.setattr(audit, "_View", lambda img, md: None)
    old, new = type("I", (), {"n": 282})(), type("I", (), {"n": 330})()
    meta = {"ids": {"7": {"signatures": 2, "matched": [1], "values": {"1": "0x3B8F80"}}}}
    found = audit.signature_findings(db, {7: 0x3B8F80}, new, _B({7: 0x232FD70}), old, meta)
    assert len(found) == 1 and "grew (282 -> 330 slots) and no non-RTTI signature corroborated" in found[0].why[0]
    # a byte signature that agrees corroborates the slot
    meta["ids"]["7"] = {"signatures": 2, "matched": [0, 1], "values": {"0": "0x23FFE40", "1": "0x23FFE40"}}
    assert audit.signature_findings(db, {7: 0x23FFE40}, new, _B({7: 0x232FD70}), old, meta) == []
    # the same vtable size: nothing to say
    same = type("I", (), {"n": 282})()
    meta["ids"]["7"] = {"signatures": 2, "matched": [1], "values": {"1": "0x3B8F80"}}
    assert audit.signature_findings(db, {7: 0x3B8F80}, same, _B({7: 0x232FD70}), old, meta) == []


def test_an_id_left_with_one_unguarded_signature_blocks(monkeypatch):
    a, b = sourcedb.Signature("48 89 5C 24 10 57", []), sourcedb.Signature("40 53 48 83 EC 20", [])
    db = _sig_db([a, b])
    monkeypatch.setattr(audit, "_View", lambda img, md: None)
    changed = [True]
    monkeypatch.setattr(audit, "_code_changed", lambda *a: changed[0])
    calls = []

    def fake(img, pattern, ops, index=None, allow_hooked=True):
        calls.append(allow_hooked)
        return type("R", (), {"ok": True, "value": 0x100})()

    monkeypatch.setattr("cdal_tools.pattern.resolve_signature", fake)
    meta = {"ids": {"7": {"signatures": 2, "matched": [0], "values": {"0": "0x200"}}}}
    found = audit.signature_findings(db, {7: 0x200}, object(), _B({7: 0x100}), object(), meta)
    assert found[0].why == ["signature count dropped from 2 to 1 unguarded signature"]
    assert calls and not any(calls)  # the previous build is clean: no hooked search
    # the previous build's match data saves resolving there
    calls.clear()
    prev_meta = {"ids": {"7": {"signatures": 2, "matched": [0, 1], "values": {"0": "0x100", "1": "0x100"}}}}
    found = audit.signature_findings(db, {7: 0x200}, object(), _B({7: 0x100}), object(), meta,
                                     prev_match_meta=prev_meta)
    assert found[0].why == ["signature count dropped from 2 to 1 unguarded signature"] and not calls
    # unchanged code (or code the protector only rewrote): no finding for a function ID
    changed[0] = False
    assert audit.signature_findings(db, {7: 0x200}, object(), _B({7: 0x100}), object(), meta) == []
    # a data ID has no code to compare: the count alone decides
    data = sourcedb.SourceDB(None, [sourcedb.Symbol(7, "T::Global", "data", signatures=[a, b])], [], {})
    assert audit.signature_findings(data, {7: 0x200}, object(), _B({7: 0x100}), object(), meta)
    changed[0] = True
    # an `expect` guards the one left
    db = _sig_db([sourcedb.Signature("48 89 5C 24 10 57", ["expect 48 89"]), b])
    assert audit.signature_findings(db, {7: 0x200}, object(), _B({7: 0x100}), object(), meta) == []


@pytest.mark.parametrize("pattern, ops, guarded", [
    ("48 89 5C 24 08 57 48 83 EC 20 8B FA 48 8B D9", [], True),            # 15 fixed bytes, lands on them
    ("48 89 5C 24 08 57 48 83 EC 20 8B FA 48 8B D9", ["add 7"], True),     # inside the pattern
    ("48 89 5C 24 08 57 48 83 EC 20 8B FA 48 8B D9", ["add 0x40"], False),  # past it
    ("48 89 5C 24 08 57 48 83 EC 20 8B ??", [], False),                    # 11 fixed bytes
    ("48 89 5C 24 08 57", ["expect 48 89"], True),                         # short, but checked
    ("E8 ?? ?? ?? ?? 48 8B 0D ?? ?? ?? ?? 48 85 C0 48 0F 45 C8 38 59 53", ["rip 1 5"], False),  # call target unchecked
    ("E8 ?? ?? ?? ?? 48 8B 0D ?? ?? ?? ?? 48 85 C0", ["call", "expect 48 89 5C 24"], True),
    ("rtti .?AVC@pa@@", ["ptr 0x78"], False),
    ("rtti .?AVC@pa@@", ["ptr 0x78", "expect 48 89 5C 24 ?? 57"], True),
    ("rtti .?AVC@pa@@", ["ptr 0x78", "expect 48 89", "add 3", "call"], False),  # expect before the last jump
    ("str some text", ["add 7"], True),
])
def test_what_counts_as_a_guarded_signature(pattern, ops, guarded):
    assert audit._guarded(sourcedb.Signature(pattern, ops)) is guarded


def test_signature_checks_without_match_metadata_and_a_missing_numpy_block(fixture_exe, monkeypatch):
    pytest.importorskip("capstone")
    ref = new = fixture_exe
    img = pe.load_image(new)
    db = sourcedb.SourceDB(None, [], [], {})
    prev = _B({})
    res = audit.audit(db, {}, img, prev, pe.load_image(ref), log=lambda s: None, signature_checks=True)
    assert res.incomplete == ["no signature match data: run `cdal resolve --match-meta` and pass it to the audit"]
    assert res.blockers == 1 and "**The audit is incomplete**" in audit.markdown("new", res)
    monkeypatch.setitem(sys.modules, "numpy", None)
    res = audit.audit(db, {}, img, prev, pe.load_image(ref), log=lambda s: None, second_opinion=True)
    assert res.incomplete and "numpy" in res.incomplete[0] and res.blockers == 1
