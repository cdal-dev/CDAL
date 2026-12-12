"""The bundled trace is synthetic: these checks do not run the game."""
import importlib.util
import re
from pathlib import Path

import pytest

KIT = Path(__file__).resolve().parents[2] / "bsx" / "examples" / "bsx_selftest"
spec = importlib.util.spec_from_file_location("bsx_selftest_check", KIT / "check_log.py")
checker = importlib.util.module_from_spec(spec)
spec.loader.exec_module(checker)
SAMPLE = (KIT / "sample.log").read_text(encoding="utf-8")


def request_sample(build="1.0.0.3460"):
    kinds = checker.REQUEST_KINDS[build]
    rows = [f"LOAD format=1 phase=normal api=3 build={build}",
            f"REQUEST_TRACE_CONFIG enabled=1 build={build} hooks=7 ids=415,335,340,347,348,10,126 "
            "lines_per_second=14 per_event_second=2 summary_ms=10000 threads=32 kinds=" +
            ",".join(hex(k) for k in kinds) + " ordinary_mutator=no_id",
            "REQUEST_TRACE_FRAME seq=1 ms=0 tid=100",
            f"REQUEST_TRACE event=SEND335 seq=2 call=2 parent=1 ms=100 entry_ms=99 tid=100 main=yes main_tid=100 "
            f"unreadable=0 return=0x1234 result=0 kind={hex(kinds[0])} bytes=21 payload_bytes=16 routing=37 "
            "packet=ok actor_key=123 stat_key=90001 input=-4500 session_index=4 outer=0 selector=16",
            "REQUEST_TRACE event=BUILD415 seq=3 call=1 parent=0 ms=101 entry_ms=98 tid=100 main=yes main_tid=100 "
            "unreadable=0 return=void routing_actor_key=123 actor_key=123 stat_key=90001 input=-4500 reserved=0 routing=unknown",
            f"REQUEST_TRACE event=INPUT348 seq=4 call=3 parent=0 ms=102 entry_ms=100 tid=200 main=no main_tid=100 "
            f"unreadable=0 return=0x5678 result=0 kind={hex(kinds[0])} bytes=21 payload_bytes=16 routing=37 "
            "packet=ok actor_key=123 stat_key=90001 input=-4500 route_mode=0",
            "REQUEST_TRACE event=USE126 seq=5 call=4 parent=0 ms=200 entry_ms=150 tid=100 main=yes main_tid=100 "
            "unreadable=0 return=0x1234 result=-1 actor_key=123 rcx=0x1111 rdx=0x1234 r8=0x2222 "
            "r9=0xAAAABBBBCCCC0003 stack28=0xABCD0004 stack30=0xFEDCBA9876543210 stack38=0xFFFF stack40=0x3333 "
            "storage=3 index=4 amount=18364758544493064720 use_parameter=65535",
            "REQUEST_TRACE_TICK seq=6 ms=10000 calls=203 main_tid=100 write_errors=0"]
    for seq, tid in ((7, 100), (8, 200)):
        counters = dict.fromkeys(checker.REQUEST_EVENTS, "0,0,0,0,0,0x0")
        if tid == 100:
            counters.update(BUILD415="100,100,1,0,0,0x0", SEND335="100,100,1,0,0,0x1", USE126="1,1,1,0,0,0x0")
        else:
            counters.update(INPUT348="1,1,1,0,0,0x1", CHEAT347="1,1,0,0,0,0x2")
        rows.append(f"REQUEST_TRACE_SUMMARY seq={seq} ms=10000 tid={tid} overflow=0 " +
                    " ".join(f"{event}={value}" for event, value in counters.items()))
    return "\n".join(rows) + "\n"


@pytest.mark.parametrize("build", checker.REQUEST_KINDS)
def test_request_trace_summary_all_checked_layouts(build):
    output, errors = checker.request_summary(request_sample(build), [("sprint", 50, 120), ("healing", 120, 250)])
    assert not errors
    text = "\n".join(output)
    assert "415 runs on FRAME's thread? FRAME=True; other threads=[]" in text
    assert "348 runs on another thread? FRAME=False; other threads=[200]" in text
    assert "external keys=[90001]" in text and "sprint [50,120) ms: 415 keys=[90001]" in text
    assert "healing [120,250) ms: 415 keys=[]; 126 calls=[4]" in text
    assert "stack30=0xFEDCBA9876543210" in text
    assert f"BUILD415->{hex(checker.REQUEST_KINDS[build][0])}:1" in text
    assert "sampled absence is inconclusive" in text
    assert "ordinary mutator has no ID" in text
    assert re.search(r"BUILD415\s+100\s+1\s+99", text)
    # Packet mask from a dropped detail still answers whether the kind occurred.
    assert re.search(r"CHEAT347\s+1\s+0\s+1.*" + hex(checker.REQUEST_KINDS[build][1]), text)


@pytest.mark.parametrize(("old", "new", "error"), [
    ("hooks=7", "hooks=6", "configuration"),
    ("seq=4", "seq=2", "sequence/time"),
    ("main=no main_tid=100", "main=yes main_tid=100", "classification"),
    ("stack28=0xABCD0004", "stack28=0xABCD0005", "differs from raw"),
    ("return=0x1234 result=-1", "return=void", "void return"),
    ("payload_bytes=16", "payload_bytes=15", "length mismatch"),
    ("BUILD415=100,100,1", "BUILD415=100,101,1", "counters"),
    ("write_errors=0", "write_errors=1", "writes failed"),
    ("enabled=1", "enabled=0", "off or failed"),
    ("kind=0xa05", "kind=0x1234", "unselected"),
])
def test_request_trace_rejects_broken_evidence(old, new, error):
    _, errors = checker.request_summary(request_sample().replace(old, new))
    assert any(error in message for message in errors)


def test_request_trace_budget_tail_and_unknowns():
    text = request_sample()
    extra = next(line for line in text.splitlines() if line.startswith("REQUEST_TRACE event=BUILD415"))
    # After the snapshot, entry and return can straddle it: lower bound, not calls+tail.
    text += extra.replace("seq=3 call=1", "seq=9 call=201").replace("ms=101", "ms=11000").replace("entry_ms=98", "entry_ms=9999") + "\n"
    output, errors = checker.request_summary(text)
    assert not errors
    assert re.search(r"BUILD415\s+101\s+2\s+99", "\n".join(output))
    for seq, call in ((10, 202), (11, 203)):
        text += extra.replace("seq=3 call=1", f"seq={seq} call={call}").replace("ms=101", "ms=11000") + "\n"
    _, errors = checker.request_summary(text)
    assert any("budget exceeded" in error for error in errors)
    text = request_sample().replace("routing_actor_key=123", "routing_actor_key=unknown")
    _, errors = checker.request_summary(text)
    assert not errors


def test_request_trace_counts_inflight_tail_once():
    text = request_sample().replace("BUILD415=100,100,1", "BUILD415=101,100,1").replace("calls=203", "calls=204")
    extra = next(line for line in text.splitlines() if line.startswith("REQUEST_TRACE event=BUILD415"))
    text += extra.replace("seq=3 call=1", "seq=9 call=201").replace("ms=101", "ms=11000") + "\n"
    output, errors = checker.request_summary(text)
    assert not errors
    assert re.search(r"BUILD415\s+101\s+2\s+99", "\n".join(output))


def test_request_trace_missing_coverage_is_not_invented():
    text = "\n".join(line for line in request_sample().splitlines()
                     if not line.startswith("REQUEST_TRACE event="))
    # Missing logged details are corruption, distinct from counted suppression.
    output, errors = checker.request_summary(text)
    assert any("missing/extra logged details" in error for error in errors)
    assert "415 sampled external keys=[]" in "\n".join(output)
    assert "0 sampled uses" in "\n".join(output)
    _, errors = checker.request_summary(text.split("REQUEST_TRACE_TICK")[0])
    assert "no 10-second request summary" in errors


def test_request_trace_lost_thread_summary_and_overflow():
    lines = request_sample().splitlines()
    _, errors = checker.request_summary("\n".join(lines[:-1]))
    assert any("counter snapshot" in error for error in errors)
    # Overflow identities remain unknown; they cannot be reclassified as FRAME.
    text = request_sample().replace("tid=200 overflow=0", "tid=0 overflow=1")
    output, errors = checker.request_summary(text)
    assert not errors
    assert "overflow counters cannot answer thread equality" in "\n".join(output)
    assert re.search(r"INPUT348\s+1\s+1\s+0\s+overflow:1", "\n".join(output))


def test_request_trace_valid_empty_interval():
    text = request_sample()
    lines = [line for line in text.splitlines() if not line.startswith(("REQUEST_TRACE event=", "REQUEST_TRACE_SUMMARY"))]
    lines[-1] = lines[-1].replace("calls=203", "calls=0")
    output, errors = checker.request_summary("\n".join(lines))
    assert not errors
    assert "UNANSWERED: no usable observation" in "\n".join(output)


def test_request_trace_cli_and_old_checker_compatibility(tmp_path, capsys):
    log = tmp_path / "request.log"
    log.write_text(request_sample(), encoding="utf8")
    assert checker.main([str(log), "--request-trace", "--interval", "healing:120:250"]) == 0
    assert "126 calls=[4]" in capsys.readouterr().out
    log.write_text("REQUEST_TRACE_CONFIG enabled=0\n", encoding="utf8")
    assert checker.main([str(log), "--request-trace"]) == 1
    lines = SAMPLE.splitlines()
    lines.insert(1, "REQUEST_TRACE_CONFIG enabled=0")
    rows, errors = checker.check("\n".join(lines))
    assert not errors and all(row[1] == "PASS" for row in rows)
    with pytest.raises(SystemExit):
        checker.main([str(log), "--request-trace", "--interval", "healing:200:100"])


def after_sample():
    """Extend the archived API-2 fixture with all API-3 subscriptions and after results."""
    after = checker.EVENTS[16:24]
    lines = SAMPLE.replace("api=2", "api=3").splitlines()
    out = []
    subscribed = inserted = False
    for line in lines:
        if line.startswith("EVENT ") and not subscribed:
            out.append("SUBSCRIBE name=STAT_CHANGE id=16 result=4")
            out.extend(f"SUBSCRIBE name={name} id={checker.EVENT_IDS[name]} result=0" for name in after)
            subscribed = True
        if line.startswith("SUMMARY ") and not inserted:
            for index, name in enumerate(after, 1):
                base = name.removesuffix("_AFTER")
                source = next(row for row in lines if row.startswith(f"EVENT name={base} "))
                fields = source.split(" struct_size=", 1)[1].split(" ", 1)[1]
                suffix = (" current_stage=4" if name == "LOAD_REQUEST_AFTER" else
                          " result=1" if name == "MOVIE_AFTER" else
                          "" if name == "BATTLE_STATE_AFTER" else " native_result=0x8000 result=0")
                out.append(f"EVENT name={name} seq={615+index} tid=100 main=yes main_tid=100 ms=9850 "
                           f"event_count=1 data=0x1000 struct_size={checker.MIN_SIZE[name]} {fields}{suffix}")
            inserted = True
        if inserted:
            line = re.sub(r"\bseq=(\d+)", lambda m: f"seq={int(m[1])+8}", line)
        if line.startswith("SUMMARY "):
            line += " STAT_CHANGE=0" + "".join(f" {name}=1" for name in after)
        out.append(line)
    return "\n".join(out)


def test_after_trace_numbers_results_and_fields():
    text = after_sample().replace("native_result=0x8000 result=0", "native_result=0x8000 result=-17")
    # Save results are unsigned; the other copied result codes are signed i32.
    text = re.sub(r"(name=SAVE_LOAD_AFTER .*?)result=-17", r"\1result=4294967295", text)
    rows, errors = checker.check(text)
    assert not errors
    assert all(row[1] == "PASS" for row in rows)
    assert len(rows) == 24 and checker.EVENT_IDS["SAVE_LOAD_AFTER"] == 17
    for bad, replacement, event in [
        ("current_stage=4", "", "LOAD_REQUEST_AFTER"),
        ("native_result=0x8000", "native_result=8000", "EQUIP_AFTER"),
        ("path=movie/logo.mp4 result=1", "path=movie/logo.mp4 result=2", "MOVIE_AFTER"),
    ]:
        changed, _ = checker.check(text.replace(bad, replacement))
        assert next(row for row in changed if row[0] == event)[1] == "FAIL"


def combat_sample(enabled, *, dispatch_offset=1, at_shutdown=False):
    out, subscribed, inserted = [], False, False
    for line in after_sample().replace("api=3", "api=3 combat_events=1").splitlines():
        if line.startswith("EVENT ") and not subscribed:
            out.extend(f"SUBSCRIBE name={name} id={checker.EVENT_IDS[name]} result={0 if enabled else 4}"
                       for name in checker.COMBAT_EVENTS)
            subscribed = True
        if line.startswith("SUMMARY ") and not inserted and enabled and (not at_shutdown or "reason=shutdown" in line):
            seq = int(re.search(r"\bseq=(\d+)", line)[1])
            ms = int(re.search(r"\bms=(\d+)", line)[1])
            last_frame = int(re.findall(r"\bframe=(\d+)", "\n".join(out))[-1])
            for index, name in enumerate(checker.COMBAT_EVENTS, 1):
                fields = "attacker_key=1 target_key=2 skill_key=3" if name == "HIT" else "actor_key=2 source_key=1" if name == "DEATH" else "actor_key=2"
                out.append(f"EVENT name={name} seq={seq+index} tid=100 main=yes main_tid=100 ms={ms} "
                           f"event_count=1 data=0x1000 struct_size={checker.MIN_SIZE[name]} {fields} "
                           f"combat_sequence={index} generation=1 producer_tid=321 dispatch_frame={last_frame+dispatch_offset}")
            inserted = True
        if inserted:
            line = re.sub(r"\bseq=(\d+)", lambda m: f"seq={int(m[1])+3}", line)
        if line.startswith("SUMMARY "):
            line += "".join(f" {name}={int(inserted)}" for name in checker.COMBAT_EVENTS)
        out.append(line)
    return "\n".join(out)


@pytest.mark.parametrize("enabled", [False, True])
def test_combat_trace_gate_and_frame(enabled):
    rows, errors = checker.check(combat_sample(enabled))
    assert not errors
    assert len(rows) == 27 and all(row[1] == "PASS" for row in rows)
    assert checker.EVENT_IDS["HIT"] == 26 and checker.EVENT_IDS["REVIVE"] == 28
    if enabled:
        text = combat_sample(True).replace("combat_sequence=2", "combat_sequence=1")
        changed, _ = checker.check(text)
        assert next(row for row in changed if row[0] == "DEATH")[1] == "FAIL"
        text = re.sub(r"(EVENT name=DEATH .*?)tid=100 main=yes", r"\1tid=321 main=no", combat_sample(True))
        changed, _ = checker.check(text)
        assert next(row for row in changed if row[0] == "DEATH")[1] == "FAIL"


def test_combat_required_cli(tmp_path, capsys):
    log = tmp_path / "combat.log"
    log.write_text(combat_sample(False), encoding="utf-8")
    assert checker.main([str(log), "--combat-events"]) == 1
    assert "not all observed" in capsys.readouterr().out
    log.write_text(combat_sample(True), encoding="utf-8")
    assert checker.main([str(log), "--combat-events"]) == 0


def test_combat_dispatch_between_sampled_frames():
    # Last printed callback is #600/frame 749; #601..605 are omitted. The next
    # dispatch is frame 755, not 750. The plugin's frame ID starts above zero.
    text = combat_sample(True, dispatch_offset=6, at_shutdown=True)
    rows, errors = checker.check(text)
    assert not errors and all(row[1] == "PASS" for row in rows)
    for bad in (0, 749):
        changed, _ = checker.check(text.replace("dispatch_frame=755", f"dispatch_frame={bad}"))
        assert all(row[1] == "FAIL" for row in changed if row[0] in checker.COMBAT_EVENTS)
    changed, _ = checker.check(re.sub(r"(name=DEATH .*?)dispatch_frame=755", r"\1dispatch_frame=754", text))
    assert next(row for row in changed if row[0] == "DEATH")[1] == "FAIL"


@pytest.mark.parametrize("dispatch,valid", [(1348, True), (1349, True), (1350, False)])
def test_combat_dispatch_bounded_by_next_printed_frame(dispatch, valid):
    text = combat_sample(True, dispatch_offset=dispatch - 749, at_shutdown=True)
    # Insert the next sampled FRAME after combat, retaining consistent sequence
    # and summary counts. It supplies an upper bound that a missing line cannot.
    lines, inserted = [], False
    for line in text.splitlines():
        if line.startswith("SUMMARY reason=shutdown "):
            seq = int(re.search(r"\bseq=(\d+)", line)[1]) + 595
            if not inserted:
                ms = re.search(r"\bms=(\d+)", line)[1]
                lines.append(f"EVENT name=FRAME seq={seq} tid=100 main=yes main_tid=100 ms={ms} "
                             "event_count=1200 data=0x1000 struct_size=16 frame=1349")
                inserted = True
            line = re.sub(r"\bseq=\d+", f"seq={seq}", line).replace("FRAME=605", "FRAME=1200")
        lines.append(line)
    rows, errors = checker.check("\n".join(lines))
    assert not errors
    assert all((row[1] == "PASS") == valid for row in rows if row[0] in checker.COMBAT_EVENTS)


def key_sample(text, enabled):
    """Add KEY to either an archived API-3 trace or a combat-capable trace."""
    out, subscribed, inserted = [], False, False
    for line in text.replace("api=3", "api=3 key_events=1").splitlines():
        if line.startswith("EVENT ") and not subscribed:
            out.append(f"SUBSCRIBE name=KEY id=25 result={0 if enabled else 4}")
            subscribed = True
        if line.startswith("SUMMARY ") and not inserted and enabled:
            seq = int(re.search(r"\bseq=(\d+)", line)[1])
            ms = int(re.search(r"\bms=(\d+)", line)[1])
            out.append(f"EVENT name=KEY seq={seq+1} tid=100 main=yes main_tid=100 ms={ms} "
                       "event_count=1 data=0x1000 struct_size=32 virtual_key=116 scan_code=63 "
                       "down=1 repeat=0 modifiers=1 repeat_count=1 flags=0")
            inserted = True
        if inserted:
            line = re.sub(r"\bseq=(\d+)", lambda m: f"seq={int(m[1])+1}", line)
        if line.startswith("SUMMARY "):
            line += f" KEY={int(enabled)}"
        out.append(line)
    return "\n".join(out)


@pytest.mark.parametrize("keys", [False, True])
@pytest.mark.parametrize("combat", [False, True])
def test_combined_key_combat_trace_gates(keys, combat):
    rows, errors = checker.check(key_sample(combat_sample(combat), keys))
    assert not errors
    assert len(rows) == 28 and all(row[1] == "PASS" for row in rows)
    assert checker.EVENT_IDS["KEY"] == 25 and checker.EVENT_IDS["REVIVE"] == 28


def test_key_trace_fields_and_legacy_api3():
    text = key_sample(after_sample(), True)
    rows, errors = checker.check(text)
    assert not errors and len(rows) == 25 and all(row[1] == "PASS" for row in rows)
    for old, new in [("virtual_key=116", "virtual_key=256"), ("repeat=0", "repeat=2"),
                     ("modifiers=1", "modifiers=16"), ("flags=0", "flags=4"),
                     ("scan_code=63", ""), ("struct_size=32 virtual_key", "struct_size=4 virtual_key")]:
        changed, _ = checker.check(text.replace(old, new))
        assert next(row for row in changed if row[0] == "KEY")[1] == "FAIL"
    changed, _ = checker.check(re.sub(r"(EVENT name=KEY .*?)tid=100 main=yes", r"\1tid=321 main=no", text))
    assert next(row for row in changed if row[0] == "KEY")[1] == "FAIL"


def test_after_trace_sampling_and_api_gate():
    text = after_sample()
    assert checker.check(text.replace("name=EQUIP_AFTER id=18", "name=EQUIP_AFTER id=16"))[1]
    assert checker.check(text.replace("api=3", "api=2"))[1]
    changed, _ = checker.check(text.replace("struct_size=40 equipment=0x3000", "struct_size=4 equipment=0x3000"))
    assert next(row for row in changed if row[0] == "EQUIP_AFTER")[1] == "FAIL"
    # A repeated after count must still obey first-three/every-600 sampling.
    changed, _ = checker.check(text.replace("event_count=1 data=0x1000 struct_size=40 equipment=0x3000",
                                           "event_count=4 data=0x1000 struct_size=40 equipment=0x3000"))
    assert next(row for row in changed if row[0] == "EQUIP_AFTER")[1] == "FAIL"


def test_complete_trace_with_suppressed_frames_and_two_slots():
    rows, errors = checker.check(SAMPLE)
    assert not errors
    assert all(row[1] == "PASS" for row in rows)
    assert {row[0]: row[2] for row in rows} == {
        "PLUGINS_LOADED": 1, "FRAME": 605, "SAVE_LOAD": 2, "EQUIP": 1, "UNEQUIP": 1,
        "SAVE_LOADED": 2, "EQUIP_APPLIED": 1, "UNEQUIP_APPLIED": 1, "WORLD_READY": 0, "TITLE_SCREEN": 3,
        "LOAD_REQUEST": 2, "WEAPON_SWAP": 1, "QUICK_SLOT_USE": 1, "MOVIE": 1, "BATTLE_STATE": 2,
    }


@pytest.mark.parametrize(("old", "new", "event", "reason"), [
    ("name=SAVE_LOADED id=6 result=0", "name=SAVE_LOADED id=6 result=4", "SAVE_LOADED", "subscribe result=4"),
    ("vtable_check=match", "vtable_check=mismatch", "EQUIP", "vtable mismatch"),
    ("vtable_check=match", "vtable_check=unreadable", "EQUIP_APPLIED", "vtable unreadable"),
    ("vtable_check=match", "vtable_check=unavailable", "EQUIP", "vtable unavailable"),
    ("expected_vtable=0x12340000", "expected_vtable=0x22220000", "EQUIP", "contradicts addresses"),
    ("reserved=0", "", "EQUIP_APPLIED", "missing reserved"),
    ("struct_size=32", "struct_size=8", "SAVE_LOADED", "short event struct"),
    ("name=WORLD_READY id=9 result=4", "name=WORLD_READY id=9 result=0", "WORLD_READY", "expected unavailable"),
    ("player_flags=3", "player_flags=1", "EQUIP_APPLIED", "player_flags=1"),
    ("in_battle=1", "in_battle=2", "BATTLE_STATE", "not a bool"),
    ("slot2=2 vtable=0x12340000 expected_vtable=0x12340000 vtable_check=match", "slot2=2 vtable=0x1 expected_vtable=0x12340000 vtable_check=mismatch", "WEAPON_SWAP", "vtable mismatch"),
    ("equipment=0x3000", "equipment=3000", "EQUIP", "not hexadecimal"),
    ("bucket=65535", "bucket=0", "UNEQUIP", "sentinels differ"),
    ("event_count=600", "event_count=601", "FRAME", "incorrect FRAME sampling"),
    ("seq=13 tid=100 main=yes", "seq=13 tid=999 main=no", "EQUIP_APPLIED", "outside first FRAME thread"),
    ("main=unknown main_tid=0", "main=yes main_tid=101", "PLUGINS_LOADED", "thread classification"),
    ("reserved=0", "reserved=1", "UNEQUIP_APPLIED", "reserved/cause differs"),
])
def test_event_failures(old, new, event, reason):
    rows, _ = checker.check(SAMPLE.replace(old, new))
    row = next(row for row in rows if row[0] == event)
    assert row[1] == "FAIL"
    assert reason in row[3]


def test_subscribed_does_not_mean_observed():
    text = "\n".join(line for line in SAMPLE.splitlines() if not line.startswith("EVENT name=SAVE_LOAD "))
    rows, errors = checker.check(text)
    assert any(row[0] == "SAVE_LOAD" and row[1] == "FAIL" and "never observed" in row[3] for row in rows)
    assert errors  # A summary cannot replace the missing event records.


@pytest.mark.parametrize("text", [
    "", SAMPLE + SAMPLE, SAMPLE.split("SUMMARY reason=periodic", 1)[0],
    SAMPLE.replace("write_errors=0", "write_errors=1"),
    SAMPLE.replace("seq=624", "seq=623"),
    SAMPLE.replace("FRAME=605", "FRAME=1200"),
    SAMPLE.replace("reason=periodic", "reason=unknown"),
    SAMPLE.replace("SUBSCRIBE name=FRAME id=2", "SUBSCRIBE name=FRAME id=3"),
    SAMPLE.replace("SUMMARY reason=shutdown", "ERROR reason=summary_thread_failed\nSUMMARY reason=shutdown"),
])
def test_incomplete_or_corrupt_runs_fail(text):
    rows, errors = checker.check(text)
    assert errors or any(row[1] == "FAIL" for row in rows)


def test_missing_frame_sample_is_not_hidden_by_summary():
    text = "\n".join(line for line in SAMPLE.splitlines() if "event_count=600 " not in line)
    rows, errors = checker.check(text)
    assert errors or any(row[1] == "FAIL" for row in rows)


def test_completion_actor_must_be_the_controlled_one():
    text = SAMPLE.replace("controlled_check=same", "controlled_check=different", 1)
    rows, _ = checker.check(text)
    row = next(row for row in rows if row[0] == "EQUIP_APPLIED")
    assert row[1] == "FAIL" and "IDs 193/194" in row[3]


def test_reserved_event_must_not_arrive():
    line = "EVENT name=WORLD_READY seq=625 tid=100 main=yes main_tid=100 ms=99999 event_count=1 data=0x1 struct_size=24"
    text = SAMPLE.replace("SUMMARY reason=shutdown", line + "\nSUMMARY reason=shutdown")
    rows, errors = checker.check(text)
    assert errors or next(row for row in rows if row[0] == "WORLD_READY")[1] == "FAIL"


def world_sample():
    """API-3 save followed on the next boundary, then a separate travel request."""
    lines = after_sample().replace("name=WORLD_READY id=9 result=4", "name=WORLD_READY id=9 result=0").splitlines()
    out = []
    for line in lines:
        if line.startswith("EVENT name=SAVE_LOADED "):
            line += " dispatch_frame=" + ("160" if "generation=1 " in line else "750")
        if line.startswith("SUMMARY reason=shutdown"):
            counts = dict(word.split("=", 1) for word in line.split()[1:] if "=" in word)
            seq = int(counts["seq"])
            for number, gen, stage, follows, actor, frame in ((1, 2, 3, 1, "0x2100", 751), (2, 3, 4, 0, "0x2200", 754)):
                out.append(f"EVENT name=WORLD_READY seq={seq+number} tid=100 main=yes main_tid=100 ms=9994 "
                           f"event_count={number} data=0x1000 struct_size=32 generation={gen} actor={actor} "
                           f"requested_stage={stage} follows_save={follows} dispatch_frame={frame}")
            line = line.replace(f"seq={seq}", f"seq={seq+2}").replace("WORLD_READY=0", "WORLD_READY=2")
        out.append(line)
    return "\n".join(out)


@pytest.mark.parametrize("records", [
    "SNAPSHOT_TRACE_CONFIG enabled=0",
    "SNAPSHOT_TRACE_CONFIG enabled=1 build=1.0.0.3732 list_rva=0x1000\n"
    "SNAPSHOT_LIST sample=1 copied=1\nSNAPSHOT_ACTOR idx=0 key=0x10\n"
    "SNAPSHOT_PROBE sample=1 tag=player key=0x10",
])
def test_snapshot_trace_records_are_allowed(records):
    rows, errors = checker.check(world_sample().replace("\nSUBSCRIBE", f"\n{records}\nSUBSCRIBE", 1))
    assert not errors
    assert all(row[1] == "PASS" for row in rows)


@pytest.mark.parametrize("delay", [1, 2, 120])
def test_world_ready_save_order_and_travel(delay):
    rows, errors = checker.check(world_sample().replace("dispatch_frame=751", f"dispatch_frame={750 + delay}")
                                 .replace("dispatch_frame=754", f"dispatch_frame={753 + delay}"))
    assert not errors
    assert all(row[1] == "PASS" for row in rows)
    assert next(row for row in rows if row[0] == "WORLD_READY")[2] == 2


@pytest.mark.parametrize(("old", "new", "reason"), [
    ("follows_save=1 dispatch_frame=751", "follows_save=1 dispatch_frame=750", "FRAME window"),
    ("follows_save=1 dispatch_frame=751", "follows_save=1 dispatch_frame=871", "FRAME window"),
    ("requested_stage=3 follows_save=1", "requested_stage=2 follows_save=1", "title/unknown"),
    ("requested_stage=3 follows_save=1", "requested_stage=3 follows_save=2", "not a bool"),
    ("generation=3 actor=0x2200", "generation=2 actor=0x2200", "generation missing/repeated"),
    ("generation=2 actor=0x2100 requested_stage", "generation=2 actor=0x2200 requested_stage", "matching SAVE_LOADED"),
    ("requested_stage=3 follows_save=1", "requested_stage=3 follows_save=0", "labels a save"),
    ("data=0x1000 struct_size=32 generation", "data=0x1000 struct_size=24 generation", "short event struct"),
    ("name=WORLD_READY id=9 result=0", "name=WORLD_READY id=9 result=4", "enabled subscription"),
])
def test_world_ready_rejects_invalid_records(old, new, reason):
    rows, _ = checker.check(world_sample().replace(old, new))
    row = next(row for row in rows if row[0] == "WORLD_READY")
    assert row[1] == "FAIL" and reason in row[3]


def test_world_ready_required_cli_rejects_default_off(tmp_path, capsys):
    path = tmp_path / "world.log"
    path.write_text(after_sample(), encoding="utf-8")
    assert checker.main([str(path), "--world-ready"]) == 1
    assert "WORLD_READY was not observed" in capsys.readouterr().out
    path.write_text(world_sample(), encoding="utf-8")
    assert checker.main([str(path), "--world-ready"]) == 0


def test_world_ready_terminal_trace_required_when_enabled():
    text = world_sample().replace("\nSUBSCRIBE", "\nWORLD_TRACE_CONFIG enabled=1\nSUBSCRIBE", 1)
    rows, _ = checker.check(text)
    assert "prior terminal edge" in next(row for row in rows if row[0] == "WORLD_READY")[3]
    _, errors = checker.check(world_sample() + "\nWORLD_TRACE_ERROR reason=first_frame_queue_full trace_valid=0")
    assert errors


def test_world_ready_terminal_trace_correlation():
    text = world_sample().replace("\nSUBSCRIBE", "\nWORLD_TRACE_CONFIG enabled=1\nSUBSCRIBE", 1)
    out = []
    trace_seq = 0
    for line in text.splitlines():
        if line.startswith("EVENT name=WORLD_READY "):
            fields = dict(word.split("=", 1) for word in line.split()[1:] if "=" in word)
            req = fields['generation']
            common = f"request={req} current_request={req} frame={int(fields['dispatch_frame'])-1} reads=0xF progress=0x18 blocks=0 property=1"
            trace_seq += 1
            out.append(f"WORLD_TRACE kind=QUEUE_ENTER seq={trace_seq} {common} requested_stage={fields['requested_stage']} requested_readable=1")
            trace_seq += 1
            out.append(f"WORLD_TRACE kind=CANDIDATE_UPDATE_RETURN seq={trace_seq} {common}")
        out.append(line)
    text = '\n'.join(out)
    rows, errors = checker.check(text)
    assert not errors and all(row[1] == "PASS" for row in rows)
    _, errors = checker.check(text.replace("blocks=0 property=1", "blocks=0 property=0"))
    assert any("incomplete terminal edge" in err for err in errors)
    rows, _ = checker.check(text.replace("requested_stage=4 requested_readable=1", "requested_stage=3 requested_readable=1"))
    assert "current request/stage" in next(row for row in rows if row[0] == "WORLD_READY")[3]
    # 1.0.0.3663 logs its terminal value (ID 775); 0x18 is then an intermediate state.
    new = text.replace("WORLD_TRACE_CONFIG enabled=1", "WORLD_TRACE_CONFIG enabled=1 terminal_state=0x19")
    _, errors = checker.check(new)
    assert any("incomplete terminal edge" in err for err in errors)
    rows, errors = checker.check(new.replace("progress=0x18", "progress=0x19"))
    assert not errors and all(row[1] == "PASS" for row in rows)


def test_early_build_skips_title_screen():
    text = SAMPLE.replace("SUBSCRIBE name=TITLE_SCREEN id=10 result=0", "SUBSCRIBE name=TITLE_SCREEN id=10 result=skipped")
    text = "\n".join(line for line in text.splitlines() if "name=TITLE_SCREEN seq=" not in line)
    text = text.replace(" TITLE_SCREEN=3 ", " TITLE_SCREEN=0 ")
    rows, _ = checker.check(text)
    row = next(row for row in rows if row[0] == "TITLE_SCREEN")
    assert row[1] == "PASS" and "skipped" in row[3]


def test_terminated_game_without_shutdown_summary_still_passes():
    # The game quits through TerminateProcess, so DLL detach and its summary never run.
    rows, errors, notes = checker.analyse(SAMPLE.rsplit("SUMMARY reason=shutdown", 1)[0])
    assert not errors and all(row[1] == "PASS" for row in rows)
    assert notes and "TerminateProcess" in notes[0]


def test_cli_exit_status_and_table(tmp_path, capsys):
    path = tmp_path / "trace.log"
    path.write_text(SAMPLE, encoding="utf-8")
    assert checker.main([str(path)]) == 0
    assert "UNEQUIP_APPLIED    PASS" in capsys.readouterr().out
    path.write_text(SAMPLE.replace("vtable_check=match", "vtable_check=mismatch"), encoding="utf-8")
    assert checker.main([str(path)]) == 1
    assert checker.main([str(tmp_path / "absent.log")]) == 1


def stat_trace(enabled=True, count=1):
    text = after_sample().replace("SUBSCRIBE name=STAT_CHANGE id=16 result=4",
                                 f"SUBSCRIBE name=STAT_CHANGE id=16 result={0 if enabled else 4}")
    lines = []
    for line in text.splitlines():
        if line.startswith("SUMMARY"):
            if "reason=shutdown" in line and count:
                seq = int(re.search(r"\bseq=(\d+)", line)[1])
                lines.append(f"EVENT name=STAT_CHANGE seq={seq+1} tid=100 main=yes main_tid=100 ms=9993 "
                             "event_count=1 data=0x1 struct_size=48 stat_container=0x8000 stat_id=0 delta=-1000 "
                             "source_raw=0x9000 source_actor=0x9000 source_kind=1 source_vtable=0xA000 "
                             "source_readable=1 timing=before")
                line = line.replace(f"seq={seq}", f"seq={seq + count}").replace("STAT_CHANGE=0", f"STAT_CHANGE={count}")
        lines.append(line)
    return "\n".join(lines)


def test_stat_trace_gate_and_legacy_api():
    for text in (SAMPLE, stat_trace(False, 0), stat_trace()):
        rows, errors = checker.check(text)
        assert not errors
        assert all(row[1] == "PASS" for row in rows)
    rows, errors = checker.check(stat_trace(False, 1))
    assert errors or next(r for r in rows if r[0] == "STAT_CHANGE")[1] == "FAIL"


@pytest.mark.parametrize(("old", "new"), [
    ("source_actor=0x9000", "source_actor=0x9068"),
    ("source_kind=1", "source_kind=2"),
    ("timing=before", "timing=after"),
    ("delta=-1000", "delta=-9223372036854775809"),
    ("stat_id=0", "stat_id=65536"),
    ("struct_size=48", "struct_size=40"),
])
def test_stat_trace_bad_contract(old, new):
    rows, _ = checker.check(stat_trace().replace(old, new))
    assert next(r for r in rows if r[0] == "STAT_CHANGE")[1] == "FAIL"


def test_stat_trace_null_unknown_and_sampling():
    for replacement in ("source_raw=0x0 source_actor=0x0 source_kind=0",
                        "source_raw=0x9000 source_actor=0x0 source_kind=2"):
        rows, errors = checker.check(stat_trace().replace(
            "source_raw=0x9000 source_actor=0x9000 source_kind=1", replacement))
        assert not errors and next(r for r in rows if r[0] == "STAT_CHANGE")[1] == "PASS"
    _, errors = checker.check(stat_trace(count=600))
    assert any("sampling" in error for error in errors)


def test_stored_layout_traces_accept_future_names():
    request = request_sample().replace("build=1.0.0.3460", "build=future-data layout_ids=768,769,767,770,771")
    _, errors = checker.request_summary(request)
    assert not errors
    sleep = sleep_sample().replace("build=1.0.0.3460", "build=future-data").replace(
        "ids=580,581,582 ", "ids=580,581,582,772,773,774 ")
    _, errors = checker.sleep_summary(sleep)
    assert not errors
    _, errors = checker.request_summary(request.replace("layout_ids=768,769,767,770,771", "layout_ids=768"))
    assert errors

def sleep_sample():
    return "\n".join([
        "SLEEP_TRACE_CONFIG enabled=1 build=1.0.0.3460 hooks=2 ids=580,581,582 lines_per_second=14 per_caller_second=2 summary_ms=10000 threads=32 queue=64 stack=8",
        "SLEEP_TRACE_FRAME seq=1 ms=0 tid=100",
        "SLEEP_TRACE seq=2 call=1 parent=0 ms=100 entry_ms=99 tid=100 main=yes main_tid=100 caller=condition pc=CrimsonDesert.exe+0x2474FC8 component=0x123 owner=0x456 unreadable=0 epoch=1 end_epoch=1 returned=1 result=0xAA00 result_al=0 mids=1 mismatch=0 cf=1 seconds=99 field_time=pass cause=cooldown stack=CrimsonDesert.exe+0x1234",
        "SLEEP_TRACE seq=3 call=2 parent=0 ms=2000 entry_ms=1999 tid=200 main=no main_tid=100 caller=receiver pc=CrimsonDesert.exe+0x2C4DD53 component=0x789 owner=0xABC unreadable=0 epoch=1 end_epoch=1 returned=1 result=0x0 result_al=0 mids=0 mismatch=0 cf=0 seconds=0 field_time=not_observed cause=field_time_inferred stack=CrimsonDesert.exe+0x5678",
        "SLEEP_TRACE_TICK seq=4 ms=10000 calls=22 main_tid=100 dropped=0 write_errors=0",
        "SLEEP_TRACE_SUMMARY seq=5 ms=10000 tid=100 overflow=0 caller=condition calls=20 finished=20 sampled=1 cooldown=10 field_inferred=2 allowed=8 unknown=0 abnormal=0 unreadable=0",
        "SLEEP_TRACE_SUMMARY seq=6 ms=10000 tid=200 overflow=0 caller=receiver calls=2 finished=2 sampled=1 cooldown=0 field_inferred=2 allowed=0 unknown=0 abnormal=0 unreadable=0",
    ]) + "\n"


def test_sleep_summary_and_labelled_provenance():
    output, errors = checker.sleep_summary(sleep_sample(), [("bed", 0, 1000), ("combat", 1000, 3000)])
    assert not errors
    text = "\n".join(output)
    assert "condition: threads=100:FRAME calls=20" in text
    assert "cooldown_only=10" in text
    assert "receiver: threads=200:other" in text
    assert "1 sampled provenance signatures absent from control" in text
    assert "Candidate evidence only" in text and "policy remains unavailable" in text


@pytest.mark.parametrize("old,new,message", [
    ("cf=1", "cf=0", "cause contradicts"),
    ("field_time=pass", "field_time=not_observed", "cause contradicts"),
    ("result_al=0 mids=1", "result_al=1 mids=1", "AL differs"),
    ("main=yes", "main=no", "FRAME relationship"),
    ("dropped=0", "dropped=1", "records lost"),
    ("write_errors=0", "write_errors=1", "records lost"),
    ("cooldown=10", "cooldown=11", "inconsistent sleep counters"),
    ("calls=22", "calls=23", "totals differ"),
    ("seq=6", "seq=5", "sequence moved backwards"),
    ("ids=580,581,582", "ids=580", "configuration"),
    ("pc=CrimsonDesert.exe+0x2474FC8", "pc=123", "module+RVA"),
])
def test_sleep_rejects_corrupt_records(old, new, message):
    _, errors = checker.sleep_summary(sleep_sample().replace(old, new, 1))
    assert any(message in error for error in errors)


def test_sleep_budget_and_missing_summary():
    lines = sleep_sample().splitlines()
    extra = lines[2].replace("call=1", "call=3").replace("seq=2", "seq=3")
    extra2 = lines[2].replace("call=1", "call=4").replace("seq=2", "seq=4")
    # Resequence subsequent records after inserting same-second samples.
    tail = [re.sub(r"seq=(\d+)", lambda m: f"seq={int(m[1])+2}", row) for row in lines[3:]]
    _, errors = checker.sleep_summary("\n".join(lines[:3] + [extra, extra2] + tail))
    assert any("line budget" in e for e in errors)
    _, errors = checker.sleep_summary("\n".join(lines[:4]))
    assert "no 10-second sleep summary" in errors


def test_sleep_shared_caller_is_not_action_ownership():
    text = sleep_sample().replace("CrimsonDesert.exe+0x5678", "CrimsonDesert.exe+0x1234")
    text = text.replace("caller=receiver pc=CrimsonDesert.exe+0x2C4DD53", "caller=condition pc=CrimsonDesert.exe+0x2474FC8")
    output, errors = checker.sleep_summary(text, [("bed", 0, 1000), ("combat", 1000, 3000)])
    assert not errors
    assert any("0 sampled provenance signatures absent" in x and "1 shared" in x for x in output)


def test_sleep_unknown_abnormal_and_no_observations():
    lines = sleep_sample().splitlines()
    text = "\n".join(lines[:2] + [lines[4].replace("seq=4", "seq=2").replace("calls=22", "calls=0")])
    output, errors = checker.sleep_summary(text)
    assert not errors
    assert any("not established" in x for x in output)
    # A replaced result never becomes a cooldown refusal or successful field prerequisite.
    text = sleep_sample().replace("mids=1 mismatch=0", "mids=1 mismatch=1").replace("field_time=pass cause=cooldown", "field_time=not_observed cause=unknown")
    assert not checker.sleep_summary(text)[1]
    text = sleep_sample().replace("returned=1 result=0xAA00", "returned=0 result=0xAA00").replace("cause=cooldown", "cause=abnormal")
    assert not checker.sleep_summary(text)[1]


def test_sleep_cli_and_disabled(tmp_path, capsys):
    log = tmp_path / "sleep.log"
    log.write_text(sleep_sample())
    assert checker.main([str(log), "--sleep-trace", "--interval", "bed:0:1000"]) == 0
    assert "PASS: sleep log structure checked" in capsys.readouterr().out
    log.write_text("SLEEP_TRACE_CONFIG enabled=0\n")
    assert checker.main([str(log), "--sleep-trace"]) == 1
    assert "not enabled" in capsys.readouterr().out
    _, errors = checker.sleep_summary(sleep_sample() + sleep_sample())
    assert any("duplicate sleep config" in e for e in errors)


def test_sleep_incomplete_stack_and_repeated_labels():
    text = sleep_sample().replace("stack=CrimsonDesert.exe+0x1234", "stack_truncated=1 stack=CrimsonDesert.exe+0x1234")
    output, errors = checker.sleep_summary(text, [("bed", 0, 1000), ("combat", 1000, 3000)])
    assert not errors and any("not established" in row for row in output)
    output, errors = checker.sleep_summary(sleep_sample(), [("bed", 0, 1000), ("bed", 5000, 6000), ("combat", 1000, 3000)])
    assert not errors and any("1 sampled provenance signatures absent" in row for row in output)
    _, errors = checker.sleep_summary(sleep_sample().replace("stack=CrimsonDesert.exe+0x1234", ""))
    assert errors  # Malformed detail is a review failure, not a checker exception.


def test_sleep_records_preserve_general_checker(tmp_path, capsys):
    log = tmp_path / "combined.log"
    for suffix in ("SLEEP_TRACE_CONFIG enabled=0\n", sleep_sample()):
        lines = SAMPLE.splitlines()
        lines[1:1] = suffix.splitlines()
        log.write_text("\n".join(lines), encoding="utf8")
        assert checker.main([str(log)]) == 0
        assert "unknown record type" not in capsys.readouterr().out
