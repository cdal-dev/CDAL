"""Patch Day v2.1: what the second opinion backs up is listed, not quarantined (audit.corroborate()).

On 1.0.0.3732 -> 1.0.0.3840 three checks quarantined 556 IDs that had the right address: a vtable that changed size,
a slot signature in a resized vtable, and an ID left with one unguarded signature; a layout drift inside a function
nobody's contract names did the same. Each is relaxed only with strong evidence from the function matcher, and every
case that can be a wrong place keeps blocking."""

from types import SimpleNamespace

import pytest

from cdal_tools import audit, bsx_events, match, pack, repair, sourcedb
from cdal_tools.layout import Drift


class _B:
    def __init__(self, values):
        self.values = {k: SimpleNamespace(value=v) for k, v in values.items()}
        self.build = "old"
        self.meta = {}


def _view(md=None):
    return SimpleNamespace(entry=lambda v: v, md=md)


def _res(findings=(), layout=(), doubts=(), matched=True):
    return audit.AuditResult("old", True, findings=list(findings), layout=list(layout), doubts=list(doubts),
                             matched=matched)


def _finding(sid, why, cleared=(), kind="function"):
    return audit.Finding(sid, f"T::F{sid}", kind, 0x100, 0x200, list(why), cleared=list(cleared))


def _doubt(sid, confidence):
    return match.Doubt(sid, f"T::F{sid}", "function", 0x200, 0x300, confidence, "elsewhere")


# --- 1. a vtable that only changed size ------------------------------------------------------------------------

VT = {"executable": False, "in a function": False, "slots": 13, "class": ".?AVItemInfoManager@pa@@"}


@pytest.mark.parametrize("new, why, ok", [
    (VT, ["slots: 0xE -> 0xD"], True),
    ({**VT, "class": ".?AVOther@pa@@"}, ["slots: 0xE -> 0xD", "class: a -> b"], False),  # another class
    ({**VT, "class": None}, ["slots: 0xE -> 0xD"], False),                                # no RTTI on the new build
    ({**VT, "executable": True}, ["slots: 0xE -> 0xD"], False),                           # lands in code
    ({**VT, "in a function": True}, ["slots: 0xE -> 0xD"], False),
    ({**VT, "slots": 0}, ["slots: 0xE -> 0x0"], False),
    (VT, ["slots: 0xE -> 0xD", "now in an executable section"], False),                   # more than the size
])
def test_a_resized_vtable_with_its_class_and_place_is_only_listed(new, why, ok):
    old = {**VT, "slots": 14}
    assert audit._vtable_only_resized(old, new, why) is ok
    # no RTTI on the old build: blocks
    assert not audit._vtable_only_resized({**old, "class": None}, {**new, "class": None}, why)


# --- corroborate(): findings -----------------------------------------------------------------------------------

def test_a_finding_is_listed_only_when_every_reason_is_backed_up_and_nothing_is_doubted():
    db = sourcedb.SourceDB(None, [], [], {})
    full = _finding(1, ["slots: 0xE -> 0xD"], ["slots: 0xE -> 0xD"], kind="vtable")
    part = _finding(2, ["signature count dropped from 2 to 1 unguarded signature", "the instruction here changed"],
                    ["signature count dropped from 2 to 1 unguarded signature"])
    none = _finding(3, ["no longer the start of a function"])
    low = _finding(4, ["signature count dropped from 3 to 1 unguarded signature"],
                   ["signature count dropped from 3 to 1 unguarded signature"])
    res = _res([full, part, none, low], doubts=[_doubt(4, "low")])
    audit.corroborate(res, db, {}, _B({}), _view(), _view(), log=lambda s: None)
    assert [f.id for f in res.relaxed] == [1]
    # a reason nothing backs up, or a doubt of any confidence, keeps it blocking
    assert [f.id for f in res.findings] == [2, 3, 4]
    assert res.blockers == 3


def test_nothing_is_relaxed_without_the_second_opinion():
    db = sourcedb.SourceDB(None, [], [], {})
    res = _res([_finding(1, ["slots: 0xE -> 0xD"], ["slots: 0xE -> 0xD"], kind="vtable")], matched=False)
    audit.corroborate(res, db, {}, _B({}), _view(), _view(), log=lambda s: None)
    assert res.relaxed == [] and len(res.findings) == 1


# --- 2. layout drift --------------------------------------------------------------------------------------------

def _layout_db(*syms):
    return sourcedb.SourceDB(None, list(syms), [], {})


def _drift(sid, kind="function"):
    return Drift(sid, f"T::F{sid}", kind, [0x40], (1, 1), "+0x40 read 1 times by the old function, not by the new one")


def test_layout_drift_inside_a_matched_function_without_a_contract_is_a_warning(monkeypatch):
    placed = {10, 11, 12, 13, 15}
    monkeypatch.setattr(audit, "placed_by_matcher", lambda shared, o, n, kind, pv, v, **kw: kind == "function" and pv in placed)
    syms = [sourcedb.Symbol(10, "T::Plain", "function"),
            sourcedb.Symbol(11, "T::Tier0", "function"),                                          # BSX or a mod uses it
            sourcedb.Symbol(12, "T::Contract", "function", contract={"offsets": ["0x40"]}),
            sourcedb.Symbol(13, "T::Doubted", "function"),
            sourcedb.Symbol(14, "T::Unplaced", "function"),                                       # matcher can't back it
            sourcedb.Symbol(15, "T::Data", "data"),
            sourcedb.Symbol(16, "T::Code", "code"),
            sourcedb.Symbol(17, "T::Offset", "offset")]
    db = _layout_db(*syms)
    values = {s.id: s.id for s in syms}
    res = _res(layout=[_drift(s.id, s.kind) for s in syms], doubts=[_doubt(13, "medium")])
    audit.corroborate(res, db, values, _B(values), _view(), _view(), shared=object(), tier0={"T::Tier0"},
                      log=lambda s: None)
    assert [d.id for d in res.layout_warnings] == [10]
    assert [d.id for d in res.layout] == [11, 12, 13, 14, 15, 16, 17]
    assert res.blockers == 7
    j = res.to_json()
    assert [w["id"] for w in j["layout_warnings"]] == [10] and j["layout_warnings"][0]["blocking"] is False
    # without the shared matching nothing is placed, so every drift blocks
    res = _res(layout=[_drift(10)])
    audit.corroborate(res, db, values, _B(values), _view(), _view(), shared=None, tier0=set(), log=lambda s: None)
    assert [d.id for d in res.layout] == [10] and res.layout_warnings == []


def test_tier0_without_a_database_folder_is_what_bsx_requires():
    names = audit.tier0_names(sourcedb.SourceDB(None, [], [], {}))
    assert set(bsx_events.PROTOTYPE_IDS) <= names


def test_tier0_names_has_bsx_and_enrolled_mods(tmp_path, monkeypatch):
    monkeypatch.setattr(repair, "bsx_names", lambda db: {"Bsx::Uses"})
    monkeypatch.setattr(repair, "enrolled_names", lambda db: {"Mod::Uses": ["A mod"]})
    assert repair.tier0_names(object()) == {"Bsx::Uses", "Mod::Uses"}


# --- 1b and 3: what signature_findings clears ----------------------------------------------------------------

def _sig_db(signatures, kind="function"):
    return sourcedb.SourceDB(None, [sourcedb.Symbol(7, "T::Slot", kind, signatures=signatures)], [], {})


def test_a_slot_signature_in_a_resized_vtable_is_cleared_only_when_its_slot_stayed(monkeypatch):
    rtti = sourcedb.Signature("rtti .?AVInfoManager@pa@@", ["ptr 0x10"])
    byte = sourcedb.Signature("48 89 5C 24 10 57", [])
    db = _sig_db([byte, rtti])
    monkeypatch.setattr(audit, "_vtable_sizes", lambda img: {".?AVInfoManager@pa@@": img.n})
    monkeypatch.setattr(audit, "_code_changed", lambda *a: False)
    old, new = type("I", (), {"n": 14})(), type("I", (), {"n": 13})()
    meta = {"ids": {"7": {"signatures": 2, "matched": [1], "values": {"1": "0x73F21F8"}}}}
    kept = [True]
    monkeypatch.setattr(audit, "_slots_kept", lambda shared, sym, agree, cls, views: kept[0])
    found = audit.signature_findings(db, {7: 0x73F21F8}, new, _B({7: 0x73F21F0}), old, meta, views=(1, 2),
                                     shared=object())
    assert found[0].why == found[0].cleared and "shrank (14 -> 13 slots)" in found[0].why[0]
    kept[0] = False  # the slot moved (5168: 245 -> 249), or its code is less than 90 % alike
    found = audit.signature_findings(db, {7: 0x73F21F8}, new, _B({7: 0x73F21F0}), old, meta, views=(1, 2),
                                     shared=object())
    assert found[0].why and found[0].cleared == []
    # without the shared matching nothing is cleared
    found = audit.signature_findings(db, {7: 0x73F21F8}, new, _B({7: 0x73F21F0}), old, meta, views=(1, 2))
    assert found[0].cleared == []


@pytest.mark.parametrize("kind", ["function", "code", "data"])
def test_a_lone_signature_is_cleared_only_when_the_matcher_places_it(monkeypatch, kind):
    a, b = sourcedb.Signature("48 89 5C 24 10 57", []), sourcedb.Signature("40 53 48 83 EC 20", [])
    db = _sig_db([a, b], kind)
    monkeypatch.setattr(audit, "_code_changed", lambda *x: True)
    meta = {"ids": {"7": {"signatures": 2, "matched": [0], "values": {"0": "0x200"}}}}
    prev_meta = {"ids": {"7": {"signatures": 2, "matched": [0, 1], "values": {"0": "0x100", "1": "0x100"}}}}
    placed = [True]
    seen = []
    monkeypatch.setattr(audit, "placed_by_matcher",
                        lambda shared, o, n, k, pv, v, refs=None, **kw: seen.append((k, pv, v)) or placed[0])
    scans = []
    monkeypatch.setattr(pack, "find_references", lambda md, img, targets: scans.append(set(targets)) or {})
    views = (SimpleNamespace(md=None), 2)
    run = lambda: audit.signature_findings(db, {7: 0x200}, object(), _B({7: 0x100}), object(), meta,  # noqa: E731
                                           prev_match_meta=prev_meta, views=views,
                                           shared=SimpleNamespace(old_img=None))
    f = run()[0]
    assert f.why == f.cleared == ["signature count dropped from 2 to 1 unguarded signature"]
    assert seen == [(kind, 0x100, 0x200)]
    assert scans == ([{0x100}] if kind == "data" else [])  # data IDs share one reference scan
    placed[0] = False
    f = run()[0]
    assert f.why and f.cleared == []


def test_a_vtable_id_left_with_one_signature_is_never_cleared(monkeypatch):
    a, b = sourcedb.Signature("rtti .?AVC@pa@@", []), sourcedb.Signature("40 53 48 83 EC 20", [])
    db = _sig_db([a, b], "vtable")
    monkeypatch.setattr(audit, "placed_by_matcher", lambda *x: True)
    meta = {"ids": {"7": {"signatures": 2, "matched": [0], "values": {"0": "0x200"}}}}
    prev_meta = {"ids": {"7": {"signatures": 2, "matched": [0, 1], "values": {"0": "0x100", "1": "0x100"}}}}
    f = audit.signature_findings(db, {7: 0x200}, object(), _B({7: 0x100}), object(), meta,
                                 prev_match_meta=prev_meta, views=(1, 2), shared=object())[0]
    assert f.why and f.cleared == []


# --- slot_kept and placed_by_matcher --------------------------------------------------------------------------

def _shared(**kw):
    return SimpleNamespace(old_prog="old", new_prog="new", md=None, matching=SimpleNamespace(pairs={}), **kw)


@pytest.mark.parametrize("slot, how, alike, kept", [
    (match.SlotMatch(2, 2, 0xA, 0xB, "same code", 1.0, 1.0), None, None, True),     # InfoManager slot 2
    (match.SlotMatch(2, 2, 0xA, 0xB, "aligned", 0.95, 0.4), None, 0.95, True),
    (match.SlotMatch(2, 2, 0xA, 0xB, "aligned", 0.95, 0.4), None, 0.89, False),     # under 90 % alike
    (match.SlotMatch(2, 3, 0xA, 0xB, "same code", 1.0, 1.0), None, None, False),    # shifted (1015: 14 -> 15)
    (None, None, None, False),                                                       # gone
])
def test_slot_kept(monkeypatch, slot, how, alike, kept):
    used = []
    monkeypatch.setattr(match, "primary_slot_map",
                        lambda o, n, cls, md: used.append(md) or ({2: slot} if slot else {}))
    monkeypatch.setattr(audit, "likeness", lambda *a: audit.Likeness(similar=alike or 0.0, size_ratio=0.5))
    assert audit.slot_kept(_shared(), _view("audit md"), _view(), ".?AVC@pa@@", 2) is kept
    assert used == ["audit md"]  # the audit's own Capstone handle, not the shared one


@pytest.mark.parametrize("found, alike, placed", [
    (match.Found(0x200, "high", ""), audit.Likeness(exact=True), True),
    (match.Found(0x200, "high", ""), audit.Likeness(protector=True), True),
    (match.Found(0x200, "high", ""), audit.Likeness(similar=0.93, size_ratio=0.9), True),
    (match.Found(0x200, "high", ""), audit.Likeness(similar=0.89, size_ratio=0.9), False),
    (match.Found(0x200, "high", ""), audit.Likeness(similar=0.95, size_ratio=0.8), False),
    (match.Found(0x200, "medium", ""), audit.Likeness(exact=True), False),
    (match.Found(0x300, "high", ""), audit.Likeness(exact=True), False),          # the matcher puts it elsewhere
    (match.Found(None, "none", ""), audit.Likeness(exact=True), False),
])
def test_placed_by_matcher_for_a_function(monkeypatch, found, alike, placed):
    monkeypatch.setattr(match, "find_function", lambda m, v: found)
    monkeypatch.setattr(audit, "likeness", lambda *a: alike)
    assert audit.placed_by_matcher(_shared(), _view(), _view(), "function", 0x100, 0x200) is placed


@pytest.mark.parametrize("found, placed", [
    (match.Found(0x7000, "high", "3 of 3 matched functions that use it agree"), True),
    (match.Found(0x7000, "medium", "1 of 1 matched functions that use it agree"), False),
    (match.Found(0x7008, "high", ""), False),
])
def test_placed_by_matcher_for_a_global(monkeypatch, found, placed):
    used = []
    monkeypatch.setattr(match, "find_data", lambda md, m, v, refs=None: used.append((md, refs)) or found)
    assert audit.placed_by_matcher(_shared(), _view("audit md"), _view(), "data", 0x6000, 0x7000, {1: []}) is placed
    assert used == [("audit md", {1: []})]  # one shared reference scan, the audit's own Capstone handle


def _code_view(start, insn):
    return SimpleNamespace(funcs=SimpleNamespace(containing=lambda v: start), img=SimpleNamespace(data=b"\x90" * 64),
                           md=SimpleNamespace(disasm=lambda data, at: iter([insn])), entry=lambda v: v)


@pytest.mark.parametrize("confidence, same_insn, similar, placed", [
    ("high", True, 0.86, True),
    ("high", True, 0.84, False),     # function under 85 % alike
    ("high", False, 1.0, False),     # another instruction at the site
    ("medium", True, 1.0, False),
])
def test_placed_by_matcher_for_a_code_site(monkeypatch, confidence, same_insn, similar, placed):
    monkeypatch.setattr(match, "_token", lambda insn: insn)
    monkeypatch.setattr(match, "_pair_confidence", lambda p: confidence)
    monkeypatch.setattr(audit, "likeness", lambda *a: audit.Likeness(similar=similar, size_ratio=0.5))
    shared = _shared()
    shared.matching.pairs = {0x1000: match.Pair(0x2000, "rtti")}
    old, new = _code_view(0x1000, "mov eax, 1"), _code_view(0x2000, "mov eax, 1" if same_insn else "mov eax, 2")
    assert audit.placed_by_matcher(shared, old, new, "code", 0x1010, 0x2010) is placed
    # the new site is in another function than the matched one
    assert not audit.placed_by_matcher(shared, old, _code_view(0x3000, "mov eax, 1"), "code", 0x1010, 0x3010)


def test_likeness_thresholds():
    assert audit.Likeness(similar=0.90, size_ratio=0.85).strong()
    assert not audit.Likeness(similar=0.90, size_ratio=0.84).strong()
    assert audit.Likeness(similar=0.85, size_ratio=0.1).strong(audit.SIMILAR_CODE, 0.0)
    assert (audit.SIMILAR, audit.SIZE_RATIO, audit.SIMILAR_CODE) == (repair.SIMILAR, repair.SIZE_RATIO,
                                                                     repair.SIMILAR_CODE)


# --- what reads the result ----------------------------------------------------------------------------------

def test_relaxed_ids_are_neither_reverted_nor_quarantined_and_are_reported():
    res = _res()
    res.relaxed = [_finding(1, ["slots: 0xE -> 0xD"], kind="vtable")]
    res.layout_warnings = [_drift(2)]
    assert repair._flags(res, {}) == {} and repair._blocking(res, {}) == set()
    assert res.blockers == 0
    md = audit.markdown("new", res)
    assert "Backed up by the second opinion (listed only)" in md and "| 1 |" in md and "| 2 |" in md
    a = repair.Analysis("new", "old", first_audit=res)
    assert "2 kept because the second opinion backs them up" in repair.markdown(a)
    assert "### Kept, backed up by the second opinion" in repair.markdown(a)


def test_a_relaxed_finding_still_holds_a_bsx_checked_contract():
    names = list(bsx_events.PROTOTYPE_IDS)[:1]
    db = sourcedb.SourceDB(None, [sourcedb.Symbol(5, names[0], "function")], [], {})
    prev = sourcedb.Build("old", 1, 1, {5: sourcedb.BuildValue(0x100)}, {"checked_ids": [5]})
    res = _res()
    assert bsx_events.checked_after_audit(db, {5: 0x200}, prev, res) == [5]
    res.relaxed = [_finding(5, ["signature count dropped from 2 to 1 unguarded signature"])]
    assert bsx_events.checked_after_audit(db, {5: 0x200}, prev, res) == []


def test_likeness_of_a_function_with_itself(fixture_exe):
    pytest.importorskip("capstone")
    from cdal_tools import pe
    from cdal_tools.request import _disassembler

    view = audit._View(pe.load_image(fixture_exe), _disassembler())
    start = view.funcs.begins[0]
    same = audit.likeness(view, start, view, start)
    assert same.exact and same.similar == 1.0 and same.size_ratio == 1.0 and same.strong()
    assert audit.likeness(view, None, view, start) == audit.Likeness()


# --- quarantined IDs a maintainer already decided ---------------------------------------------------------------

@pytest.mark.parametrize("reason, word", [
    ("no signature matches on this build", "quarantined"),
    ("flagged by the audit: changed meaning", "quarantined"),        # patch-analyze's words stay under review
    ("auto-repair reverted: held for BSX", "quarantined"),
    ("changed meaning on 1.0.0.3840: the u16* adapter is gone", "changed-meaning"),
    ("Changed meaning on 1.0.0.3840", "changed-meaning"),
    ("changed on 1.0.0.3840: inlined into its callers", "quarantined"),  # only "changed meaning" is decided
    ("removed by the game on 1.0.0.3840", "removed"),
    ("held until BSX reads the entry size", "held"),
    ("1.0.0.3840 value is 0x18, but entries grew: BSX hardcodes 0x18-byte entries", "held"),
    ("1.0.0.3840 value is 0x0 (the key moved); held with DefinitionTable::RowEntries", "held"),
    ("1.0.0.3840 value is 0x18 and stays withheld for now", "quarantined"),
    ("", "quarantined"),
])
def test_a_quarantine_reason_says_whether_the_id_is_still_under_review(reason, word):
    assert sourcedb.quarantine_reason(reason) == word
    b = sourcedb.Build("b", 1, 1, {}, {"quarantined": {"9": reason}})
    assert sourcedb.missing_reason(b, 9) == word
