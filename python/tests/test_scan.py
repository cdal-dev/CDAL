"""The resolver's worker processes, indexes and string prefetch give exactly what one plain scan gives, and
cdal-resolve's results read back as the same Resolutions."""

import dataclasses
import json
import random
import struct

import pytest

from cdal_tools import byteindex, cli, fixture, native, pe, scan
from cdal_tools.pattern import Pattern, RttiIndex, prefetch_strings, resolve_signature

ROOT_STRING = "str match: root " + fixture.MATCH_KOREAN


def _jobs():
    return [(eid, [(pat, ops, idx)]) for eid, _, _, pat, ops, idx, _ in fixture.SYMBOLS]


def _rwx_fixture(tmp_path):
    """The fixture with its .text writable too (RWX, like the protector's section on the game)."""
    raw = bytearray(fixture.build_image())
    lfanew = struct.unpack_from("<I", raw, 0x3C)[0]
    sh = lfanew + 24 + struct.unpack_from("<H", raw, lfanew + 20)[0]
    assert raw[sh:sh + 5] == b".text"
    struct.pack_into("<I", raw, sh + 36, 0xE0000020)
    path = tmp_path / "rwx.exe"
    path.write_bytes(bytes(raw))
    return path


def test_workers_give_the_same_results_in_the_same_order(fixture_exe):
    path = fixture_exe
    img = pe.load_image(path)
    one = list(scan.resolve_symbols(img, path, _jobs(), workers=1))
    many = list(scan.resolve_symbols(img, path, _jobs(), workers=2, min_parallel=0))
    assert [sid for sid, _ in many] == [s[0] for s in fixture.SYMBOLS]
    assert many == one
    assert {sid: rs[0].value for sid, rs in one if rs[0].ok} == \
        {s[0]: s[6] for s in fixture.SYMBOLS if s[6] is not None}
    clean = dict(scan.resolve_symbols(img, path, _jobs(), workers=1, allow_hooked=False))
    assert clean == dict(one)  # nothing in the fixture is behind a hook


@pytest.mark.parametrize("rwx", [False, True])
def test_the_byte_and_rtti_indexes_give_the_scans_results(tmp_path, fixture_exe, rwx):
    pytest.importorskip("numpy")
    path = _rwx_fixture(tmp_path) if rwx else fixture_exe
    img = pe.load_image(path)
    jobs = _jobs() + [(9001, [("rtti .?AVFixture@test@@", [], None)]), (9002, [("rtti .?AVNoClass@test@@", [], None)])]
    plain = list(scan.resolve_symbols(img, path, jobs, workers=1))  # fewer than 64 jobs: no index
    indexed = list(scan.resolve_symbols(img, path, jobs, workers=1, min_parallel=0))
    assert indexed == plain
    assert plain[-2][1][0].ok and not plain[-1][1][0].ok
    assert byteindex.active_for(img.data) is None and not hasattr(img, "rtti_index")  # dropped afterwards
    idx = byteindex.use(img)
    try:
        if rwx:
            # Only .pdata's functions are indexed in the writable section; the rest is looked up per key.
            assert idx.unindexed and idx.indexed_bytes < sum(e - s for s, e in img.scan_ranges())
        else:
            assert not idx.unindexed
        # Every run of 4 to 12 bytes of the code, with some bytes left open: the index finds what the scan finds.
        rng = random.Random(7)
        code = [(s, e) for s, e in img.scan_ranges()]
        pats = [Pattern.parse(sigs[0][0]) for _, sigs in _jobs() if not sigs[0][0].startswith(("rtti ", "str ", "wstr "))]
        for _ in range(400):
            s, e = code[rng.randrange(len(code))]
            at = rng.randrange(s, e - 12)
            n = rng.randrange(4, 13)
            toks = [img.data[at + i] for i in range(n)]
            for i in rng.sample(range(n), rng.randrange(0, n // 3 + 1)):
                toks[i] = None
            if all(t is None for t in toks):
                continue
            pats.append(Pattern(tuple(toks)))
        for p in pats:
            for start, end in img.scan_ranges():
                byteindex.clear()
                want = list(p.iter_matches(img.data, start, end))
                byteindex.use(img)
                assert list(p.iter_matches(img.data, start, end)) == want, str(p)
        assert byteindex.use(img).iter_matches((None,) * 8, None, 0, 8) is None  # no 4 fixed bytes: the scan answers
    finally:
        byteindex.clear()


def test_prefetched_gap_keys_are_the_lazy_ones(tmp_path):
    pytest.importorskip("numpy")
    img = pe.load_image(_rwx_fixture(tmp_path))
    ranges, gaps = byteindex.plan_ranges(img)
    assert gaps
    lazy = byteindex.ByteIndex(img.data, ranges, gaps)
    batch = byteindex.ByteIndex(img.data, ranges, gaps)
    keys = {int.from_bytes(img.data[a:a + 4], "little") for a, b in lazy.unindexed for a in range(a, min(b, a + 64))}
    keys |= {0x12345678, 0}
    batch.prefetch_keys(keys)
    for k in keys:
        assert batch.gap_positions(k).tolist() == lazy.gap_positions(k).tolist()


def test_indexed_gaps_give_the_scanned_positions(tmp_path):
    """index_gaps (patch-analyze) gives every key's gap positions as the plain pass does, in address order."""
    pytest.importorskip("numpy")
    import random

    img = pe.load_image(_rwx_fixture(tmp_path))
    ranges, gaps = byteindex.plan_ranges(img)
    plain = byteindex.ByteIndex(img.data, ranges, gaps)
    fast = byteindex.ByteIndex(img.data, ranges, gaps)
    fast.index_gaps(chunk=97)  # small chunks: the counting sort must keep address order across them
    keys = {int.from_bytes(img.data[a:a + 4], "little") for a, b in plain.unindexed for a in range(a, b, 7)}
    rnd = random.Random(5)
    keys |= {0, 0x12345678, 0xCCCCCCCC} | {rnd.getrandbits(32) for _ in range(50)}
    for k in keys:
        assert fast.gap_positions(k).tolist() == plain.gap_positions(k).tolist()
    # and whole patterns find the same candidates
    for a, b in plain.unindexed[:20]:
        tokens = tuple(img.data[a:a + 6])
        assert fast.candidates(tokens) == plain.candidates(tokens)


def test_the_pattern_cache_is_capped(tmp_path):
    pytest.importorskip("numpy")
    img = pe.load_image(_rwx_fixture(tmp_path))
    idx = byteindex.ByteIndex(img.data, *byteindex.plan_ranges(img))
    for k in range(byteindex.CACHE_MAX + 50):
        idx.candidates(tuple(k.to_bytes(4, "little")) + (None, 0x90))
    assert len(idx._cache) == byteindex.CACHE_MAX


def test_rtti_index_on_a_tiny_image():
    pytest.importorskip("numpy")
    for n in (0, 8, 19, 23):
        idx = RttiIndex(pe.Image(b"\0" * n, 0, n))
        assert idx.names == {} and idx.cols == {} and idx.refs == {}


def test_which_sections_are_scanned():
    sec = lambda name, ch: pe.Section(name, 0x1000 * (len(name)), 0x100, ch)
    img = pe.Image(bytes(0x10000), 0, 0x10000, [sec(".text", 0x60000020), sec(".rsrc", 0x40000020),
                                                  sec(".reloc", 0x42000040), sec(".data", 0xC0000040)])
    assert [s.name for s in img.scan_sections()] == [".text"]  # .rsrc says code, but isn't executable
    assert [r for r in img.data_ranges()] == [(s.rva, s.rva + s.size) for s in img.sections[1:]]
    img.sections[0].characteristics = 0x40000020
    assert [s.name for s in img.scan_sections()] == [".text", ".rsrc"]  # nothing executable: code sections
    for s in img.sections:
        s.characteristics = 0x40000040
    assert len(img.scan_sections()) == 4 and len(img.data_ranges()) == 4  # neither: all of them
    assert pe.Image(bytes(16), 0, 16).scan_ranges() == [(0, 16)]


def test_prefetched_strings_resolve_as_before(tmp_path):
    path = tmp_path / "match.exe"
    path.write_bytes(fixture.build_match_image(False))
    plain = pe.load_image(path)
    before = resolve_signature(plain, ROOT_STRING, [])
    assert before.ok
    cached = dataclasses.replace(plain)
    prefetch_strings(cached, [ROOT_STRING, "str no such string", "48 8B 05 ?? ?? ?? ??"])
    assert cached.lea_cache
    assert resolve_signature(cached, ROOT_STRING, []) == before
    assert resolve_signature(cached, "str no such string", []) == resolve_signature(plain, "str no such string", [])


def test_progress_lines_and_file(capsys, tmp_path):
    p = scan.Progress(4, every=0, file=tmp_path / "p.json")
    for n in range(1, 5):
        p.update(n)
    lines = capsys.readouterr().out.splitlines()
    assert lines[0].strip().startswith("...") and "25% (1/4 IDs)" in lines[0] and "left" not in lines[0]
    assert "50% (2/4 IDs)" in lines[1] and "left" in lines[1]  # the rate is known from the second ID on
    assert "100% (4/4 IDs)" in lines[-1] and "left" not in lines[-1]
    p.note(1, "A::B", False, "pattern not found")
    p.finish()
    doc = json.loads((tmp_path / "p.json").read_text())
    assert doc["phase"] == "done" and doc["failed"] == 1 and doc["failures"][0]["name"] == "A::B"


def test_native_results_read_back(tmp_path):
    doc = {"pe_timestamp": "0x1", "size_of_image": "0x2", "allow_hooked": False, "resolved": 1, "failed": 1,
           "ids": [{"id": 4, "signatures": [{"ok": True, "value": "0x1300", "is_value": False, "matches": 1,
                                              "hooked": False}]},
                   {"id": 8, "signatures": [{"ok": False, "error": "pattern is not unique", "matches": 2,
                                              "hooked": False}]}]}
    got = native.parse(doc)
    assert got[4][0].ok and got[4][0].value == 0x1300 and got[4][0].matches == 1
    assert not got[8][0].ok and got[8][0].error == "pattern is not unique" and got[8][0].matches == 2


def test_finding_the_native_resolver(tmp_path, monkeypatch):
    monkeypatch.delenv("CDAL_NATIVE_RESOLVER", raising=False)
    assert native.find_resolver(root=tmp_path) is None
    exe = tmp_path / "build" / "Release" / "cdal-resolve.exe"
    exe.parent.mkdir(parents=True)
    exe.write_bytes(b"")
    assert native.find_resolver(root=tmp_path) == exe
    with pytest.raises(SystemExit):
        native.find_resolver(tmp_path / "missing.exe")
    monkeypatch.setenv("CDAL_PYTHON_ONLY", "1")
    assert native.python_only()


def test_a_failing_native_resolver_falls_back_to_python(tmp_path, fixture_exe, monkeypatch):
    root = tmp_path / "db"
    fixture.write_source_db(root)
    img_path = fixture_exe
    bad = tmp_path / "cdal-resolve.exe"
    bad.write_bytes(b"not a program")
    out = tmp_path / "meta.json"
    assert cli.main(["--db", str(root), "resolve", str(img_path), "--native-resolver", str(bad),
                     "--match-meta", str(out)]) == 0
    meta = json.loads(out.read_text())["ids"]
    assert meta["4"]["values"] == {"0": "0x1300"} and meta["101"]["matched"] == [0, 1]


def test_suggest_frees_its_indexes_when_it_fails(tmp_path, fixture_exe, monkeypatch):
    pytest.importorskip("numpy")
    from cdal_tools import suggest

    root = tmp_path / "db"
    fixture.write_source_db(root)
    ref = fixture_exe
    img = pe.load_image(ref)
    (root / "builds" / "fixture-1.0.json").write_text(json.dumps(
        {"build": "fixture-1.0", "pe_timestamp": f"0x{img.timestamp:X}", "size_of_image": f"0x{img.size_of_image:X}",
         "values": {str(s[0]): {"value": hex(s[6])} for s in fixture.SYMBOLS if s[6] is not None}}))
    new = tmp_path / "new.exe"
    new.write_bytes(fixture.build_match_image(True))

    def boom(*a, **kw):
        raise RuntimeError("stop")

    monkeypatch.setattr(suggest, "suggest", boom)
    byteindex.use(img)  # an index left from before: suggest frees every index when it ends
    with pytest.raises(RuntimeError):
        cli.main(["--db", str(root), "suggest", str(new), "--previous-image", str(ref), "--build", "fixture-2.0"])
    assert byteindex._active == []


def test_stale_native_resolver_re_resolves_unknown_recipe_ops_in_python(tmp_path, fixture_exe, monkeypatch):
    from cdal_tools import sourcedb
    from cdal_tools.pattern import Resolution

    root = tmp_path / "db"
    fixture.write_source_db(root)
    db = sourcedb.load(root)
    img = pe.load_image(fixture_exe)
    syms = [s for s in sorted(db.symbols, key=lambda s: s.id) if not s.retired and s.signatures]

    def fake_native_run(resolver, image, db_arg, img_arg=None, **kw):
        res = {}
        for s in syms:
            if s.id == 4:
                res[s.id] = [Resolution(False, error="bad recipe op ' find_ptr'")]
            else:
                res[s.id] = [Resolution(True, value=0x1111, matches=1) for _ in s.signatures]
        return res

    monkeypatch.setattr(native, "run", fake_native_run)
    logs: list[str] = []
    got = scan.signature_results(db, img, fixture_exe, syms, native=tmp_path / "stale-cdal-resolve.exe", log=logs.append)
    assert got[4][0].ok and got[4][0].value == 0x1300
    assert got[101][0].ok and got[101][0].value == 0x1111  # untouched native result
    assert any("rebuild cdal-resolve" in line for line in logs)
