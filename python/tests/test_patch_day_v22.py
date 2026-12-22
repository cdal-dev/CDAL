"""Patch Day v2.2: deterministic recovery of IDs that broke on 1.0.0.3732 -> 1.0.0.3840.

1. A function whose `str` signature's string is gone from the new build, found through another string only it used
   (suggest._by_sibling_strings, repair.safe "sibling string").
2. A code site found once inside its high-confidence function pair with the displacements masked
   (suggest.masked_site, repair.safe "masked site"). Zero or two places fail closed.
3. A layout drift or a dropped signature of a function that is not tier 0, cleared on medium-confidence evidence
   (audit.corroborate, audit.signature_findings). Tier 0 keeps the strict test."""

from types import SimpleNamespace

import pytest

from cdal_tools import audit, match, repair, sourcedb, suggest

from test_audit import _B, _doubt, _drift, _res, _view


# --- 1. sibling strings ------------------------------------------------------------------------------------------

def _sug(sid=1, kind="function", **kw):
    s = suggest.Suggestion(sid, f"T::F{sid}", kind, 0x100, kw.pop("status", "matched"))
    for k, v in {"pattern": "48 8B C4", "value": 0x200, **kw}.items():
        setattr(s, k, v)
    return s


@pytest.mark.parametrize("kw, ok", [
    ({"confidence": "high", "similar": 0.76, "size_ratio": 0.66}, True),
    ({"confidence": "high", "exact_body": True}, True),
    ({"confidence": "high", "protector_same": True}, True),
    ({"confidence": "high", "similar": 0.74, "size_ratio": 0.9}, False),
    ({"confidence": "high", "similar": 0.9, "size_ratio": 0.64}, False),
    ({"confidence": "medium", "exact_body": True}, False),
    ({"confidence": "high", "exact_body": True, "collision": "ID 7 has it"}, False),
])
def test_safe_takes_a_sibling_string_with_a_similar_function(kw, ok):
    assert (repair.safe(_sug(how="str-sibling", **kw)) == "sibling string") is ok


def test_a_sibling_string_code_site_needs_the_same_instruction():
    assert repair.safe(_sug(kind="code", how="str-sibling", confidence="high", exact_body=True)) is None
    assert repair.safe(_sug(kind="code", how="str-sibling", confidence="high", exact_body=True,
                            site_same=True)) == "sibling string"


def _prog(strings, starts):
    users: dict = {}
    for f, ss in strings.items():
        for t in ss:
            users.setdefault(t, set()).add(f)
    return SimpleNamespace(strings=strings, string_users=users, containing=lambda v: starts.get(v, v))


GONE = "str CharacterInfo의 _stringKey"


def _sibling_setup(monkeypatch, old_strings, new_strings, new_uses, gone=True):
    sym = sourcedb.Symbol(1, "T::F1", "function", signatures=[sourcedb.Signature(GONE, [])])
    db = sourcedb.SourceDB(None, [sym], [], {})
    shared = SimpleNamespace(old_prog=_prog(old_strings, {}), new_prog=_prog(new_strings, {}),
                             old_codemap=SimpleNamespace(containing=lambda v: 0x100),
                             new_codemap=SimpleNamespace(containing=lambda v: new_uses.get(v, v)), md=None)
    monkeypatch.setattr(suggest, "_gone", lambda img, text: gone and text == GONE)
    monkeypatch.setattr(suggest, "_str_uses", lambda img, texts: {t: (0x150 if img == "old" else
                                                                      {"str CharacterInfo의 _name": 0x9010,
                                                                       "str Other text": 0x9020,
                                                                       "str Far text": 0x7010}[t])
                                                                  for t in texts})
    seen = []
    monkeypatch.setattr(match, "find", lambda md, m, sym, v, refs=None: seen.append(m.pairs) or
                        match.Found(next(iter(m.pairs.values())).new, "high", "its string's function"))
    return db, shared, seen


def test_a_gone_string_is_replaced_by_another_string_of_its_function(monkeypatch):
    old = {0x100: frozenset({b"CharacterInfo\xec\x9d\x98 _name", b"Other text", b"Shared"}),
           0x400: frozenset({b"Shared"})}  # used by two functions on the old build: says nothing
    new = {0x9000: frozenset({b"CharacterInfo\xec\x9d\x98 _name", b"Other text"}), 0x8000: frozenset({b"Shared"})}
    db, shared, seen = _sibling_setup(monkeypatch, old, new, {0x9010: 0x9000, 0x9020: 0x9000})
    s = suggest.Suggestion(1, "T::F1", "function", 0x100, "not-found")
    out = suggest._by_sibling_strings(db, "old", "new", [s], shared)
    assert len(out) == 1 and s.value == 0x9000 and s.how == "str-sibling" and s.confidence == "high"
    # the string with the gone one's `<Class>의 _` prefix is the anchor
    assert s.anchor == ("str CharacterInfo의 _name", ["func_start"])
    assert "2 such strings agree" in s.note


def test_sibling_strings_that_disagree_place_nothing(monkeypatch):
    old = {0x100: frozenset({b"CharacterInfo\xec\x9d\x98 _name", b"Far text"})}
    new = {0x9000: frozenset({b"CharacterInfo\xec\x9d\x98 _name"}), 0x7000: frozenset({b"Far text"})}
    db, shared, _ = _sibling_setup(monkeypatch, old, new, {0x9010: 0x9000, 0x7010: 0x7000})
    s = suggest.Suggestion(1, "T::F1", "function", 0x100, "not-found")
    assert suggest._by_sibling_strings(db, "old", "new", [s], shared) == [] and s.value is None
    assert "2 different functions" in s.note


def test_a_string_still_there_is_not_a_sibling_case(monkeypatch):
    old = {0x100: frozenset({b"Other text"})}
    new = {0x9000: frozenset({b"Other text"})}
    db, shared, _ = _sibling_setup(monkeypatch, old, new, {0x9020: 0x9000}, gone=False)
    s = suggest.Suggestion(1, "T::F1", "function", 0x100, "not-found")
    assert suggest._by_sibling_strings(db, "old", "new", [s], shared) == []


# --- 2. masked code sites -----------------------------------------------------------------------------------------

def _insns(start, texts):
    out = []
    for i, t in enumerate(texts):
        mn, _, ops = t.partition(" ")
        out.append(SimpleNamespace(address=start + 4 * i, mnemonic=mn, op_str=ops))
    return out


OLD = ["push rbx", "sub rsp, 0x20", "mov rax, qword ptr [rcx + 0x1a8]", "test rax, rax", "je 0x1234",
       "mov ecx, dword ptr [rax + 0x10]", "call 0x5000", "add rsp, 0x20", "pop rbx", "ret"]


def _masked(monkeypatch, new_texts, confidence="high"):
    a, b = _insns(0x1000, OLD), _insns(0x2000, new_texts)
    monkeypatch.setattr(match, "instructions", lambda md, img, funcs, start: a if start == 0x1000 else b)
    monkeypatch.setattr(match, "_pair_confidence", lambda p: confidence)
    old = SimpleNamespace(containing=lambda v: 0x1000, img="old", funcs=None)
    new = SimpleNamespace(containing=lambda v: 0x2000, img="new", funcs=None)
    m = SimpleNamespace(old=old, new=new, pairs={0x1000: match.Pair(0x2000, "rtti")})
    return suggest.masked_site(None, m, 0x1008)  # the `mov rax, [rcx + 0x1a8]`


def test_a_moved_displacement_is_found_once_with_masking(monkeypatch):
    new = list(OLD)
    new[2] = "mov rax, qword ptr [rcx + 0x1b0]"  # the struct grew by 8
    new.insert(0, "nop")
    at, why = _masked(monkeypatch, new)
    assert at == 0x2000 + 4 * 3 and "occur once in both functions" in why


def test_masked_sites_fail_closed_on_two_places_or_none(monkeypatch):
    new = list(OLD[:6]) + list(OLD[:6]) + list(OLD[6:])  # the window twice
    new[2] = new[8] = "mov rax, qword ptr [rcx + 0x1b0]"
    assert _masked(monkeypatch, new)[0] is None
    other = list(OLD)
    other[2] = "mov rdx, qword ptr [rcx + 0x1b0]"  # another register: not the same instruction
    other[3] = "test rdx, rdx"
    assert _masked(monkeypatch, other)[0] is None


def test_masked_sites_need_a_high_confidence_pair(monkeypatch):
    new = list(OLD)
    new[2] = "mov rax, qword ptr [rcx + 0x1b0]"
    assert _masked(monkeypatch, new, "medium")[0] is None


def test_masked_token_keeps_registers_and_immediates():
    t = lambda s: suggest.masked_token(_insns(0, [s])[0])  # noqa: E731
    assert t("mov rax, qword ptr [rcx + 0x1a8]") == t("mov rax, qword ptr [rcx + 0x1b0]")
    assert t("lea rdx, [rsp - 0x20]") == t("lea rdx, [rsp - 0x48]")
    assert t("mov rax, qword ptr [rcx + 0x1a8]") != t("mov rax, qword ptr [rdx + 0x1a8]")
    assert t("cmp eax, 5") != t("cmp eax, 6")


@pytest.mark.parametrize("kw, ok", [
    ({"site_same": True, "similar": 0.86, "size_ratio": 0.81}, True),
    ({"site_same": True, "exact_body": True}, True),
    ({"site_same": True, "similar": 0.84, "size_ratio": 0.9}, False),
    ({"site_same": True, "similar": 0.9, "size_ratio": 0.79}, False),
    ({"site_same": False, "similar": 0.99, "size_ratio": 0.99}, False),
])
def test_safe_takes_a_masked_site_in_a_similar_function(kw, ok):
    assert (repair.safe(_sug(kind="code", how="masked", confidence="high", **kw)) == "masked site") is ok
    assert repair.safe(_sug(kind="code", how="masked", confidence="medium", **kw)) is None
    assert repair.safe(_sug(kind="code", how="masked", confidence="high", collision="ID 3", **kw)) is None


# --- 3. layout drifts and dropped signatures of IDs that are not tier 0 ------------------------------------------

def test_layout_drift_clears_at_medium_confidence_or_with_agreeing_signatures(monkeypatch):
    calls = []

    def placed(shared, o, n, kind, pv, v, refs=None, confidences=("high",), similar=0.9, size_ratio=0.85):
        calls.append((pv, confidences, similar, size_ratio))
        return pv == 10
    monkeypatch.setattr(audit, "placed_by_matcher", placed)
    sig = sourcedb.Signature
    syms = [sourcedb.Symbol(10, "T::Matched", "function"),
            sourcedb.Symbol(11, "T::TwoAgree", "function", signatures=[sig("48 8B C4", []), sig("40 53", [])]),
            sourcedb.Symbol(12, "T::StrChecked", "function",
                            signatures=[sig("str X의 _key", ["func_start", "find_in_func 48 8B"])]),
            sourcedb.Symbol(13, "T::OneUnchecked", "function", signatures=[sig("48 8B C4", []), sig("40 53", [])]),
            sourcedb.Symbol(14, "T::Tier0", "function", signatures=[sig("48 8B C4", []), sig("40 53", [])]),
            sourcedb.Symbol(15, "T::Doubted", "function", signatures=[sig("48 8B C4", []), sig("40 53", [])])]
    db = sourcedb.SourceDB(None, syms, [], {})
    values = {s.id: s.id for s in syms}
    meta = {"ids": {"11": {"values": {"0": "0xB", "1": "0xB"}}, "12": {"values": {"0": "0xC"}},
                    "13": {"values": {"0": "0xD", "1": "0x99"}}, "14": {"values": {"0": "0xE", "1": "0xE"}},
                    "15": {"values": {"0": "0xF", "1": "0xF"}}}}
    res = _res(layout=[_drift(s.id) for s in syms], doubts=[_doubt(15, "low")])
    audit.corroborate(res, db, values, _B(values), _view(), _view(), shared=object(), tier0={"T::Tier0"},
                      log=lambda s: None, match_meta=meta)
    assert [d.id for d in res.layout_warnings] == [10, 11, 12]
    assert [d.id for d in res.layout] == [13, 14, 15]
    assert calls[0] == (10, ("high", "medium"), audit.LAYOUT_SIMILAR, audit.LAYOUT_SIZE_RATIO)
    assert (audit.LAYOUT_SIMILAR, audit.LAYOUT_SIZE_RATIO) == (0.80, 0.75)
    assert {pv for pv, *_ in calls} == {10, 11, 12, 13}  # tier 0 and doubted IDs are never asked about


@pytest.mark.parametrize("tier0, cleared", [(set(), True), ({"T::Slot"}, False)])
def test_a_dropped_signature_clears_at_medium_confidence_only_outside_tier0(monkeypatch, tier0, cleared):
    a, b = sourcedb.Signature("48 89 5C 24 10 57", []), sourcedb.Signature("40 53 48 83 EC 20", [])
    db = sourcedb.SourceDB(None, [sourcedb.Symbol(7, "T::Slot", "function", signatures=[a, b])], [], {})
    monkeypatch.setattr(audit, "_code_changed", lambda *x: True)
    meta = {"ids": {"7": {"values": {"0": "0x200"}}}}
    prev_meta = {"ids": {"7": {"values": {"0": "0x100", "1": "0x100"}}}}
    seen = []

    def placed(shared, o, n, k, pv, v, refs=None, confidences=("high",), similar=0.9, size_ratio=0.85):
        seen.append((confidences, similar, size_ratio))
        return "medium" in confidences  # the matcher is only medium sure
    monkeypatch.setattr(audit, "placed_by_matcher", placed)
    f = audit.signature_findings(db, {7: 0x200}, object(), _B({7: 0x100}), object(), meta, prev_match_meta=prev_meta,
                                 views=(SimpleNamespace(md=None), 2), shared=SimpleNamespace(old_img=None),
                                 tier0=tier0)[0]
    assert bool(f.cleared) is cleared
    assert seen[0] == (("high",), 0.9, 0.85)
    if cleared:
        assert seen[1] == (("high", "medium"), audit.DROPPED_SIMILAR, audit.DROPPED_SIZE_RATIO)
    else:
        assert len(seen) == 1  # tier 0 is never asked at medium confidence


def test_placed_by_matcher_takes_looser_thresholds_only_when_asked(monkeypatch):
    monkeypatch.setattr(match, "find_function", lambda m, v: match.Found(0x200, "medium", ""))
    monkeypatch.setattr(audit, "likeness", lambda *a: audit.Likeness(similar=0.82, size_ratio=0.77))
    shared = SimpleNamespace(matching=None)
    assert not audit.placed_by_matcher(shared, _view(), _view(), "function", 0x100, 0x200)
    assert audit.placed_by_matcher(shared, _view(), _view(), "function", 0x100, 0x200,
                                   confidences=("high", "medium"), similar=0.80, size_ratio=0.75)
    assert not audit.placed_by_matcher(shared, _view(), _view(), "function", 0x100, 0x200,
                                       confidences=("high", "medium"), similar=0.85, size_ratio=0.80)


# --- a label is refused while a signature still resolves ----------------------------------------------------------

def test_changed_meaning_and_removed_labels_are_refused_while_a_signature_resolves(monkeypatch):
    sig = sourcedb.Signature
    syms = [sourcedb.Symbol(74, "Travel::QueueCall6", "code", signatures=[sig("48 8B C4", []), sig("40 53", [])]),
            sourcedb.Symbol(75, "T::Gone", "function", signatures=[sig("40 53", [])]),
            sourcedb.Symbol(76, "T::Held", "function", signatures=[sig("48 8B C4", [])])]
    db = sourcedb.SourceDB(None, syms, [], {})
    b = sourcedb.Build("1.0.0.3840", 1, 1, {}, {"quarantined": {
        "74": "changed meaning on 1.0.0.3840: goes through a tail-calling helper",
        "75": "removed on 1.0.0.3840: inlined", "76": "held until BSX is updated"}})
    hits = {"48 8B C4": 0xC2EC37}
    monkeypatch.setattr(repair, "resolve_signature", lambda img, pat, ops, index=None, allow_hooked=True:
                        SimpleNamespace(ok=pat in hits, value=hits.get(pat)))
    bad = repair.labels_that_resolve(db, b, object())
    assert list(bad) == [74] and "signature 0 still resolves to 0xC2EC37" in bad[74]
    b.meta.update(unavailable={"76": "changed-meaning", "75": "removed"})
    carried = repair.labels_that_resolve(db, b, object(), "unavailable")
    assert list(carried) == [76] and "carried from an earlier build" in carried[76]
