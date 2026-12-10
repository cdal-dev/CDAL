"""`cdal diff-query`: both builds loaded once, JSON lines in and out (the pack fixture's two builds)."""

import io
import json
import socket

import pytest

from cdal_tools import diff_query, fixture, pe

pytest.importorskip("capstone")
pytest.importorskip("numpy")


@pytest.fixture(scope="module")
def session(pack_images):
    return diff_query.Session(pe.load_image(pack_images[0]), pe.load_image(pack_images[1]), "1.0.0.1", "1.0.0.2")


def ask(s, **req):
    resp, more = s.handle_line(json.dumps(req))
    assert more
    return json.loads(resp)


def test_info_lists_every_command(session):
    r = ask(session, cmd="info", id=7)
    assert r["id"] == 7 and r["ok"]
    assert {"disasm-pair", "vtable-diff", "xrefs-both", "strings-both", "test-sig"} <= set(r["result"]["commands"])


def test_disasm_pair_follows_the_function_matching(session):
    old, new = fixture.PACK_FUNCTIONS["Virt1"]  # paired through the class's vtable
    r = ask(session, cmd="disasm-pair", old=f"0x{old:X}", count=3)["result"]
    assert (r["old"]["rva"], r["new"]["rva"]) == (f"0x{old:X}", f"0x{new:X}")
    assert [l["text"] for l in r["old"]["lines"]] == [l["text"] for l in r["new"]["lines"]]
    old, new = fixture.PACK_FUNCTIONS["LoadGlobal"]  # no pair: give both
    r = ask(session, cmd="disasm-pair", old=old, new=new, count=3)["result"]
    assert r["old"]["lines"][0]["text"].startswith("mov rax")
    assert [l["text"].split()[0] for l in r["new"]["lines"]] == ["mov", "mov", "call"]


def test_vtable_diff_aligns_the_slots(session):
    r = ask(session, cmd="vtable-diff", **{"class": "test::Virt"})
    assert r["ok"], r
    vt = r["result"]["vtables"][0]
    assert vt["old"]["slots"] == vt["new"]["slots"]
    a, b = fixture.PACK_FUNCTIONS["Virt1"]
    assert vt["slots"][0] == {**vt["slots"][0], "old": 0, "new": 0, "old_func": f"0x{a:X}", "new_func": f"0x{b:X}"}


def test_test_sig_runs_on_both_builds(session):
    old, new = fixture.PACK_FUNCTIONS["LoadGlobal"]
    r = ask(session, cmd="test-sig", pattern="48 8B 05 ?? ?? ?? ?? 48 8B 48 30 E8")["result"]
    assert r["old"]["ok"] and r["new"]["ok"]
    assert (r["old"]["value"], r["new"]["value"]) == (f"0x{old:X}", f"0x{new:X}")
    assert r["old"]["ms"] >= 0
    miss = ask(session, cmd="test-sig", pattern="CC CC CC CC CC CC CC CC CC CC 90 90")["result"]
    assert not miss["new"]["ok"] and miss["new"]["error"]


def test_xrefs_and_strings_answer_for_both(session):
    old, new = fixture.PACK_FUNCTIONS["Direct"]
    r = ask(session, cmd="xrefs-both", old=old, new=new)["result"]
    assert "3 reference(s)" in r["old"]["text"] and "reference(s)" in r["new"]["text"]
    s = ask(session, cmd="strings-both", text="zzz-not-there")["result"]
    assert s["old"] == [] and s["new_total"] == 0


def test_bad_requests_get_an_error_not_a_crash(session):
    assert not ask(session, cmd="nope")["ok"]
    assert "bad request" in json.loads(session.handle_line("{not json")[0])["error"]
    assert not ask(session, cmd="disasm-pair")["ok"]  # no RVA
    assert session.handle_line("   ") == (None, True)
    out = io.StringIO()
    diff_query.serve_stream(session, io.StringIO('{"cmd": "info"}\n{"cmd": "quit", "id": 2}\n{"cmd": "info"}\n'), out)
    lines = out.getvalue().splitlines()
    assert len(lines) == 2 and json.loads(lines[1]) == {"id": 2, "ok": True, "result": "bye"}


def test_the_tcp_port_speaks_the_same_protocol(session):
    import threading

    srv = diff_query.serve_tcp(session, 0, threading.Lock())
    try:
        with socket.create_connection(srv.server_address, timeout=10) as c:
            c.sendall(b'{"cmd": "info", "id": "t"}\n')
            got = c.makefile("r", encoding="utf-8").readline()
        assert json.loads(got)["id"] == "t"
    finally:
        srv.shutdown()
        srv.server_close()
