"""Check one complete bsx_selftest[ _early].log; no game files or dependencies.

PASS means the trace contains a successful subscription and valid observations,
not that the inferred gameplay meaning of those events has been proved.
"""
from __future__ import annotations

import argparse
import re
from collections import Counter
from pathlib import Path
import sys

EVENTS = (
    "PLUGINS_LOADED", "FRAME", "SAVE_LOAD", "EQUIP", "UNEQUIP",
    "SAVE_LOADED", "EQUIP_APPLIED", "UNEQUIP_APPLIED", "WORLD_READY", "TITLE_SCREEN",
    "LOAD_REQUEST", "WEAPON_SWAP", "QUICK_SLOT_USE", "MOVIE", "BATTLE_STATE", "STAT_CHANGE",
    "SAVE_LOAD_AFTER", "EQUIP_AFTER", "UNEQUIP_AFTER", "LOAD_REQUEST_AFTER",
    "WEAPON_SWAP_AFTER", "QUICK_SLOT_USE_AFTER", "MOVIE_AFTER", "BATTLE_STATE_AFTER",
)
COMBAT_EVENTS = ("HIT", "DEATH", "REVIVE")
EVENTS += ("KEY",) + COMBAT_EVENTS
EVENT_IDS = dict(zip(EVENTS, range(1, len(EVENTS) + 1)))
# Hot observations log the first three calls, then every 600th.
SAMPLED = {"FRAME", "TITLE_SCREEN", "STAT_CHANGE", "KEY", "HIT"} | {name for name in EVENTS if name.endswith("_AFTER")}
# Reserved in archived API-2 logs; API 3 supports event 9 behind WorldReady=1.
RESERVED = {"WORLD_READY"}
BSX_E_UNAVAILABLE = 4
FIELDS = {
    "PLUGINS_LOADED": {"payload"},
    "FRAME": {"struct_size", "frame"},
    "SAVE_LOAD": {"struct_size", "key", "argument"},
    "EQUIP": {"struct_size", "equipment", "bucket", "index", "tag", "vtable", "expected_vtable", "vtable_check"},
    "UNEQUIP": {"struct_size", "equipment", "bucket", "index", "tag"},
    "SAVE_LOADED": {"struct_size", "argument", "generation", "key", "actor"},
    "EQUIP_APPLIED": {"struct_size", "cause", "generation", "actor", "equipment", "tag", "row", "reserved",
                      "item_word0", "count", "vtable", "expected_vtable", "vtable_check"},
    "UNEQUIP_APPLIED": {"struct_size", "cause", "generation", "actor", "equipment", "tag", "row", "reserved",
                        "item_word0", "count"},
    "WORLD_READY": {"struct_size", "generation", "actor", "requested_stage", "follows_save", "dispatch_frame"},
    "TITLE_SCREEN": {"struct_size", "root"},
    "LOAD_REQUEST": {"struct_size", "manager", "requested_stage", "previous_stage"},
    "WEAPON_SWAP": {"struct_size", "equipment", "slot", "slot2", "vtable", "expected_vtable", "vtable_check"},
    "QUICK_SLOT_USE": {"struct_size", "holder", "actor", "storage", "index", "use_parameter", "amount",
                       "controlled", "controlled_check"},
    "MOVIE": {"struct_size", "movie", "path_truncated", "path"},
    "BATTLE_STATE": {"struct_size", "hud", "in_battle"},
    "STAT_CHANGE": {"struct_size", "stat_container", "stat_id", "delta", "source_raw", "source_actor",
                    "source_kind", "source_vtable", "source_readable", "timing"},
}
for _name in EVENTS[16:24]:
    FIELDS[_name] = set(FIELDS[_name.removesuffix("_AFTER")])
    if _name == "LOAD_REQUEST_AFTER":
        FIELDS[_name].add("current_stage")
    elif _name == "MOVIE_AFTER":
        FIELDS[_name].add("result")
    elif _name != "BATTLE_STATE_AFTER":
        FIELDS[_name].update(("native_result", "result"))
COMMON = {"seq", "tid", "main", "main_tid", "ms", "event_count", "data"}
for _name in COMBAT_EVENTS:
    FIELDS[_name] = {"struct_size", "combat_sequence", "generation", "producer_tid", "dispatch_frame", "actor_key"}
FIELDS["HIT"] = (FIELDS["HIT"] - {"actor_key"}) | {"target_key", "attacker_key", "skill_key"}
FIELDS["DEATH"].add("source_key")
FIELDS["KEY"] = {"struct_size", "virtual_key", "scan_code", "down", "repeat", "modifiers", "repeat_count", "flags"}
MIN_SIZE = {"FRAME": 16, "SAVE_LOAD": 24, "EQUIP": 24, "UNEQUIP": 24,
            "SAVE_LOADED": 32, "EQUIP_APPLIED": 56, "UNEQUIP_APPLIED": 56, "WORLD_READY": 32,
            "TITLE_SCREEN": 16, "LOAD_REQUEST": 24, "WEAPON_SWAP": 24, "QUICK_SLOT_USE": 40,
            "MOVIE": 528, "BATTLE_STATE": 24, "STAT_CHANGE": 48}
MIN_SIZE.update(SAVE_LOAD_AFTER=40, EQUIP_AFTER=40, UNEQUIP_AFTER=40, LOAD_REQUEST_AFTER=24,
                WEAPON_SWAP_AFTER=40, QUICK_SLOT_USE_AFTER=56, MOVIE_AFTER=536, BATTLE_STATE_AFTER=24)
MIN_SIZE.update(KEY=32, HIT=40, DEATH=40, REVIVE=32)
POINTERS = {"data", "equipment", "actor", "vtable", "expected_vtable", "key", "item_word0", "root", "manager",
            "holder", "amount", "movie", "hud", "controlled", "stat_container", "source_raw", "source_actor", "source_vtable"}
POINTERS.add("native_result")
TEXT = {"main", "payload", "vtable_check", "controlled_check", "path", "timing"}


def check(text: str) -> tuple[list[tuple[str, str, int, str]], list[str]]:
    """Return (event, PASS/FAIL, observed count, reason) rows and run errors."""
    rows, errors, _ = analyse(text)
    return rows, errors


def analyse(text: str) -> tuple[list[tuple[str, str, int, str]], list[str], list[str]]:
    """Like check(), plus notes that don't fail the run."""
    issues: dict[str, list[str]] = {name: [] for name in EVENTS}
    seen = dict.fromkeys(EVENTS, 0)
    subscriptions: dict[str, int] = {}
    errors: list[str] = []
    loads = 0
    summaries = 0
    shutdown = False
    last_seq = 0
    last_ms = 0
    last_frame = 0
    main_tid = 0
    api_version = 0
    combat_sequence = 0
    combat_frame = 0
    pending_combat_frames: dict[str, int] = {}
    saved = {}
    worlds = set()
    trace_enabled = False
    # Progress value of a finished load: logged since ID 775 (0x19 on 1.0.0.3663); older logs mean 0x18.
    trace_terminal = 0x18
    trace_seq = 0
    trace_request = 0
    trace_stage = 255
    terminal_edges = {}
    world_requests = set()
    final_counts = dict.fromkeys(EVENTS, 0)
    events = EVENTS
    for lineno, line in enumerate(text.splitlines(), 1):
        words = line.split()
        if not words:
            continue
        kind = words[0]
        fields = dict(word.split("=", 1) for word in words[1:] if "=" in word)
        name = fields.get("name", "")
        try:
            if shutdown:
                raise ValueError("records after shutdown (concatenated runs?)")
            if kind == "LOAD":
                loads += 1
                if loads != 1 or lineno != 1 or fields.get("format") != "1":
                    raise ValueError("expected one format=1 LOAD at the beginning")
                if fields.get("phase") not in {"early", "normal"}:
                    raise ValueError("missing/invalid phase")
                api_version = int(fields["api"])
                events = EVENTS[:24] if api_version >= 3 else EVENTS[:15]
                if api_version >= 3:
                    if fields.get("key_events") == "1":
                        events += ("KEY",)
                    if fields.get("combat_events") == "1":
                        events += COMBAT_EVENTS
            elif kind == "SUBSCRIBE":
                if name not in events or name in subscriptions or int(fields["id"]) != EVENT_IDS[name]:
                    raise ValueError("unknown/duplicate subscription or wrong event id")
                # The early build skips TITLE_SCREEN, whose hook would disturb FastLoad.
                subscriptions[name] = None if fields["result"] == "skipped" else int(fields["result"])
            elif kind == "PLAYER":
                if "result" not in fields:
                    raise ValueError("PLAYER record without a result")
            elif kind == "EVENT":
                if name not in events:
                    raise ValueError("unknown event")
                missing = (COMMON | FIELDS[name]) - fields.keys()
                if missing:
                    raise ValueError("missing " + ",".join(sorted(missing)))
                numeric = {key: int(value, 0) for key, value in fields.items()
                           if key in COMMON | FIELDS[name] and key not in TEXT}
                signed_result = name in {"EQUIP_AFTER", "UNEQUIP_AFTER", "WEAPON_SWAP_AFTER", "QUICK_SLOT_USE_AFTER"}
                if any(value < 0 for key, value in numeric.items()
                       if key not in {"count", "delta"} and not (key == "result" and signed_result)):
                    raise ValueError("negative unsigned field")
                if any(not fields[key].startswith("0x") for key in POINTERS & fields.keys()):
                    raise ValueError("pointer/opaque hex field is not hexadecimal")
                seq, ms, count = numeric["seq"], numeric["ms"], numeric["event_count"]
                if seq <= last_seq or ms < last_ms:
                    raise ValueError("sequence/time moved backwards")
                if name in SAMPLED:
                    # Unlogged FRAME and TITLE_SCREEN calls leave gaps in seq; only the
                    # per-event count is checked against the sampling rule.
                    next_sample = seen[name] + 1 if seen[name] < 3 else (seen[name] // 600 + 1) * 600
                    if count != next_sample:
                        raise ValueError(f"incorrect {name} sampling/order")
                    if name == "FRAME":
                        if numeric["frame"] <= last_frame:
                            raise ValueError("FRAME number did not increase")
                        for combat, dispatch in pending_combat_frames.items():
                            if dispatch > numeric["frame"]:
                                issues[combat].append("combat dispatch_frame exceeds following FRAME")
                        pending_combat_frames.clear()
                        last_frame = numeric["frame"]
                        if not main_tid:
                            main_tid = numeric["tid"]
                elif count != seen[name] + 1:
                    raise ValueError("event count skipped/repeated")
                if name in RESERVED and api_version < 3:
                    raise ValueError("a reserved event arrived")
                last_seq, last_ms, seen[name] = seq, ms, count
                if name != "PLUGINS_LOADED" and numeric["struct_size"] < MIN_SIZE[name]:
                    raise ValueError("short event struct")
                if fields.get("payload") == "invalid" or (name == "PLUGINS_LOADED" and fields["payload"] != "none"):
                    raise ValueError("invalid event payload")
                tid, recorded_main = numeric["tid"], numeric["main_tid"]
                expected_main = "unknown" if not main_tid else ("yes" if tid == main_tid else "no")
                if not tid or recorded_main != main_tid or fields["main"] != expected_main:
                    raise ValueError("inconsistent first-FRAME thread classification")
                if name in {"FRAME", "SAVE_LOADED", "EQUIP_APPLIED", "UNEQUIP_APPLIED", "WORLD_READY", "KEY", *COMBAT_EVENTS} and main_tid and tid != main_tid:
                    raise ValueError("callback outside first FRAME thread")
                if name == "KEY":
                    if subscriptions.get(name) != 0:
                        raise ValueError("key observation without enabled subscription")
                    if numeric["virtual_key"] > 255 or numeric["scan_code"] > 255 or numeric["down"] > 1 or numeric["repeat"] > 1:
                        raise ValueError("invalid key fields")
                    if numeric["modifiers"] > 15 or numeric["flags"] > 3 or numeric["repeat_count"] > 65535:
                        raise ValueError("invalid key flags/count")
                    if not numeric["virtual_key"] and (not numeric["flags"] & 2 or numeric["down"]):
                        raise ValueError("invalid key reset marker")
                if name in COMBAT_EVENTS:
                    if not main_tid or subscriptions.get(name) != 0:
                        raise ValueError("combat observation has no FRAME/enabled-subscription witness")
                    if numeric["combat_sequence"] <= combat_sequence or not numeric["generation"] or not numeric["producer_tid"]:
                        raise ValueError("invalid combat order/generation/producer")
                    combat_sequence = numeric["combat_sequence"]
                    key = "target_key" if name == "HIT" else "actor_key"
                    if not 0 < numeric[key] <= 0xFFFFFFFF:
                        raise ValueError("invalid combat actor key")
                    # FRAME lines are sampled after the first three callbacks.
                    # The event records last_frame_seen + 1 from *all* callbacks;
                    # last_frame here is only the most recent printed FRAME.
                    dispatch = numeric["dispatch_frame"]
                    if dispatch <= last_frame or dispatch < combat_frame:
                        raise ValueError("combat dispatch_frame moved backwards or precedes the last FRAME")
                    combat_frame = dispatch
                    pending_combat_frames[name] = dispatch
                if name in {"EQUIP", "EQUIP_APPLIED", "WEAPON_SWAP", "EQUIP_AFTER", "WEAPON_SWAP_AFTER"}:
                    if fields["vtable_check"] != "match":
                        raise ValueError("vtable " + fields["vtable_check"])
                    if not numeric["expected_vtable"] or numeric["vtable"] != numeric["expected_vtable"]:
                        raise ValueError("vtable match contradicts addresses")
                if name in {"UNEQUIP", "UNEQUIP_AFTER"} and (numeric["bucket"], numeric["index"]) != (65535, 65535):
                    raise ValueError("UNEQUIP sentinels differ")
                if name.endswith("_APPLIED") and (numeric["reserved"] != 0 or numeric["cause"] != 0):
                    raise ValueError("reserved/cause differs from API 2")
                if name.endswith("_APPLIED") and "player_flags" in fields:
                    # The completion events only report the controlled character, and
                    # player_flags must agree with the 193/194 read logged beside it.
                    flags = int(fields["player_flags"], 0)
                    if fields.get("controlled_check") == "same" and flags != 3:
                        raise ValueError(f"player_flags={flags} but the actor is the controlled one")
                    if fields.get("controlled_check") == "different":
                        raise ValueError("completion actor is not the controlled actor read through IDs 193/194")
                if name in {"BATTLE_STATE", "BATTLE_STATE_AFTER"} and numeric["in_battle"] not in (0, 1):
                    raise ValueError("in_battle is not a bool")
                if name == "MOVIE_AFTER" and numeric["result"] not in (0, 1):
                    raise ValueError("movie result is not a bool")
                if name == "SAVE_LOADED":
                    saved[numeric["generation"]] = (int(fields.get("dispatch_frame", "0")), numeric["actor"])
                if name == "WORLD_READY":
                    gen = numeric["generation"]
                    if not main_tid:
                        raise ValueError("WORLD_READY has no FRAME thread witness")
                    if subscriptions.get(name) != 0:
                        raise ValueError("WORLD_READY arrived without an enabled subscription")
                    if not gen or gen in worlds:
                        raise ValueError("WORLD_READY generation missing/repeated")
                    worlds.add(gen)
                    if not numeric["actor"] or numeric["requested_stage"] in (2, 255) or numeric["requested_stage"] > 255:
                        raise ValueError("WORLD_READY has no controlled actor or is a title/unknown request")
                    if numeric["follows_save"] not in (0, 1):
                        raise ValueError("follows_save is not a bool")
                    if numeric["follows_save"]:
                        previous = saved.get(gen)
                        if subscriptions.get("SAVE_LOADED") != 0 or not previous or not previous[0] or previous[1] != numeric["actor"]:
                            raise ValueError("WORLD_READY lacks matching SAVE_LOADED frame/actor")
                        if not 1 <= numeric["dispatch_frame"] - previous[0] <= 120:
                            raise ValueError("WORLD_READY outside the 1-120 FRAME window after SAVE_LOADED")
                    elif gen in saved:
                        raise ValueError("WORLD_READY incorrectly labels a save as non-save")
                    if trace_enabled:
                        edge = terminal_edges.get(trace_request)
                        if edge is None or edge >= numeric["dispatch_frame"] or trace_stage != numeric["requested_stage"]:
                            raise ValueError("WORLD_READY lacks a prior terminal edge for the current request/stage")
                        if trace_request in world_requests:
                            raise ValueError("WORLD_READY request repeated")
                        world_requests.add(trace_request)
                if name == "STAT_CHANGE":
                    source_kind, raw, actor = numeric["source_kind"], numeric["source_raw"], numeric["source_actor"]
                    if fields["timing"] != "before" or not 0 <= numeric["stat_id"] <= 65535:
                        raise ValueError("invalid stat timing/id")
                    if not -(1 << 63) <= numeric["delta"] < (1 << 63):
                        raise ValueError("delta is not signed 64-bit")
                    if source_kind not in (0, 1, 2) or numeric["source_readable"] not in (0, 1):
                        raise ValueError("invalid source kind/readability")
                    if (source_kind == 0 and (raw or actor)) or (source_kind == 1 and (not raw or actor != raw)) or \
                       (source_kind == 2 and (not raw or actor)):
                        raise ValueError("source kind contradicts raw/decoded pointers")
                    if subscriptions.get(name) != 0:
                        raise ValueError("STAT_CHANGE arrived without an enabled subscription")
            elif kind == "WORLD_TRACE_CONFIG":
                trace_enabled = int(fields["enabled"]) == 1
                trace_terminal = int(fields.get("terminal_state", "0x18"), 0)
            elif kind == "WORLD_TRACE":
                trace = {key: int(fields[key], 0) for key in
                         ("seq", "request", "current_request", "frame", "reads", "progress", "blocks", "property")}
                if trace["seq"] <= trace_seq or fields.get("trace_valid") == "0":
                    raise ValueError("invalid world trace sequence/record")
                trace_seq = trace["seq"]
                if fields["kind"] == "QUEUE_ENTER":
                    trace_request = trace["request"]
                    trace_stage = int(fields["requested_stage"])
                    if fields.get("requested_readable") != "1":
                        raise ValueError("unreadable world request stage")
                if fields["kind"] == "CANDIDATE_UPDATE_RETURN":
                    if trace["reads"] != 15 or trace["progress"] != trace_terminal or trace["blocks"] or trace["property"] != 1:
                        raise ValueError("incomplete terminal edge witness")
                    if trace["request"] != trace["current_request"]:
                        raise ValueError("overlapping world trace requests")
                    terminal_edges[trace["request"]] = trace["frame"]
            elif kind == "WORLD_TRACE_ERROR":
                raise ValueError("world trace: " + fields.get("reason", "unknown error"))
            elif kind == "SUMMARY":
                summaries += 1
                counts = {event: int(fields[event]) for event in events}
                if any(counts[event] < max(seen[event], final_counts[event]) for event in events):
                    raise ValueError("summary count moved backwards")
                if any(counts[event] != seen[event] for event in events if event not in SAMPLED):
                    raise ValueError("summary counts an unlogged event")
                if int(fields["seq"]) != sum(counts.values()) or int(fields["seq"]) < last_seq:
                    raise ValueError("summary sequence/count mismatch")
                for event in SAMPLED.intersection(events):
                    next_sample = seen[event] + 1 if seen[event] < 3 else (seen[event] // 600 + 1) * 600
                    if counts[event] >= next_sample:
                        raise ValueError(f"summary contradicts {event} sampling")
                if int(fields["ms"]) < last_ms:
                    raise ValueError("summary time moved backwards")
                if int(fields["write_errors"]):
                    raise ValueError("trace writes failed")
                if fields["reason"] not in {"periodic", "shutdown"}:
                    raise ValueError("unknown summary reason")
                final_counts = counts
                last_seq, last_ms = int(fields["seq"]), int(fields["ms"])
                shutdown = fields["reason"] == "shutdown"
            elif kind == "ERROR":
                raise ValueError(fields.get("reason", "plugin error"))
            elif kind not in {"VTABLE", "PLAYER", "REQUEST_TRACE_CONFIG", "REQUEST_TRACE", "REQUEST_TRACE_FRAME",
                              "REQUEST_TRACE_TICK", "REQUEST_TRACE_SUMMARY", "REQUEST_TRACE_ERROR",
                              "SLEEP_TRACE_CONFIG", "SLEEP_TRACE", "SLEEP_TRACE_FRAME", "SLEEP_TRACE_TICK",
                              "SLEEP_TRACE_SUMMARY", "SLEEP_TRACE_ERROR", "SNAPSHOT_TRACE_CONFIG",
                              "SNAPSHOT_LIST", "SNAPSHOT_PROBE", "SNAPSHOT_ACTOR"}:
                raise ValueError("unknown record type")
        except (KeyError, ValueError) as exc:
            message = f"line {lineno}: {exc}"
            if kind == "EVENT" and name in issues:
                issues[name].append(message)
            else:
                errors.append(message)
    if loads != 1:
        errors.append("missing/duplicate LOAD")
    notes = []
    if not summaries:
        errors.append("no SUMMARY at all (the run ended before the first 60-second summary, or logging failed)")
    elif not shutdown:
        # The game ends with TerminateProcess, which skips DLL detach, so a normal quit can
        # leave only periodic summaries. The EVENT records after the last one still count.
        notes.append("no shutdown summary: the game skipped DLL detach (TerminateProcess); "
                     "counts after the last periodic summary come from the EVENT lines only")
    rows = []
    for name in events:
        if (name in COMBAT_EVENTS or name in {"STAT_CHANGE", "KEY"} or (name == "WORLD_READY" and api_version >= 3)) and not seen[name] and not final_counts[name]:
            if subscriptions.get(name) == BSX_E_UNAVAILABLE:
                gate = "CombatEvents" if name in COMBAT_EVENTS else "StatChange" if name == "STAT_CHANGE" else "Keys" if name == "KEY" else "WorldReady"
                reason = "; ".join(dict.fromkeys(issues[name])) or f"unavailable: check {gate} gate/IDs in bsx.log; no live validation"
                rows.append((name, "FAIL" if issues[name] else "PASS", 0, reason))
                continue
        if name in RESERVED and api_version < 3:
            if subscriptions.get(name) != BSX_E_UNAVAILABLE:
                issues[name].append(f"subscribe result={subscriptions.get(name)}, expected unavailable")
            reason = "; ".join(dict.fromkeys(issues[name])) or "reserved: unavailable, never sent"
            rows.append((name, "FAIL" if issues[name] else "PASS", max(seen[name], final_counts[name]), reason))
            continue
        if subscriptions.get(name, 0) is None and not seen[name]:
            rows.append((name, "PASS", 0, "skipped by this build"))
            continue
        if name not in subscriptions:
            issues[name].append("no subscription result")
        elif subscriptions[name] != 0:
            issues[name].append(f"subscribe result={subscriptions[name]}")
        if not seen[name]:
            issues[name].append("never observed")
        reason = "; ".join(dict.fromkeys(issues[name])) or "observed; fields checked"
        rows.append((name, "FAIL" if issues[name] else "PASS", max(seen[name], final_counts[name]), reason))
    return rows, errors, notes


REQUEST_EVENTS = ("BUILD415", "SEND335", "DISPATCH340", "CHEAT347", "INPUT348", "STAT10", "USE126")
REQUEST_KINDS = {
    "1.0.0.2976": (0x885, 0xA8F, 0xB27, 0xAD8, 0x8DD),
    **{f"1.0.0.{build}": (0xA05, 0x916, 0xBF4, 0x847, 0x9FF) for build in (3392, 3424, 3446, 3460, 3462, 3479)},
}


def request_interval(value: str) -> tuple[str, int, int]:
    """Player-labelled intervals use plugin-relative milliseconds, not wall time."""
    try:
        label, start, end = value.split(":")
        first, last = int(start), int(end)
        if not label or not 0 <= first < last:
            raise ValueError()
        return label, first, last
    except ValueError:
        raise argparse.ArgumentTypeError("expected LABEL:START_MS:END_MS with 0 <= START < END") from None


def request_summary(text: str, intervals: list[tuple[str, int, int]] = ()) -> tuple[list[str], list[str]]:
    """Summarise observations, retaining dropped/detail/semantic evidence boundaries.

    Counts are lower bounds after the last periodic snapshot. A call in flight at
    that snapshot may finish afterwards, so never add tail lines to started counts.
    """
    from collections import Counter, defaultdict

    errors, output, records = [], [], []
    configs = loads = ticks = 0
    enabled = False
    frame_tid = last_seq = last_ms = last_tick = 0
    kinds = ()
    summaries = {}
    budgets = Counter()
    detail_counts = Counter()
    tick_counts = {}
    snapshot_totals = Counter()
    snapshot_threads = set()
    calls = set()
    overflow = False
    for lineno, line in enumerate(text.splitlines(), 1):
        words = line.split()
        if not words:
            continue
        tag = words[0]
        f = dict(word.split("=", 1) for word in words[1:] if "=" in word)
        try:
            if tag == "LOAD":
                loads += 1
                if loads != 1 or lineno != 1 or f.get("format") != "1":
                    raise ValueError("expected one format=1 LOAD at the beginning")
            if tag == "SUMMARY" and int(f.get("write_errors", "0")):
                raise ValueError("trace writes failed")
            if tag == "ERROR" or tag == "REQUEST_TRACE_ERROR":
                raise ValueError(f.get("reason", "plugin error"))
            if not tag.startswith("REQUEST_TRACE"):
                continue
            if tag == "REQUEST_TRACE_CONFIG":
                configs += 1
                if configs != 1:
                    raise ValueError("duplicate request config (concatenated runs?)")
                enabled = f.get("enabled") == "1"
                if not enabled:
                    raise ValueError("RequestTrace is off or failed to enable: " + line)
                if "layout_ids" in f:
                    if f["layout_ids"] != "768,769,767,770,771" or not f.get("build"):
                        raise ValueError("unexpected request layout IDs")
                    kinds = tuple(int(x, 0) for x in f["kinds"].split(","))
                    if len(kinds) != 5 or len(set(kinds)) != 5 or any(not 0 < k <= 65535 for k in kinds):
                        raise ValueError("invalid stored request kinds")
                else:
                    kinds = REQUEST_KINDS[f["build"]]  # historical logs predate stored layout IDs
                if (int(f["hooks"]) != 7 or f["ids"] != "415,335,340,347,348,10,126" or
                    tuple(int(x, 0) for x in f["kinds"].split(",")) != kinds or
                    int(f["lines_per_second"]) != 14 or int(f["per_event_second"]) != 2 or
                    int(f["summary_ms"]) != 10000 or int(f["threads"]) != 32):
                    raise ValueError("unexpected request trace configuration")
                continue
            if not enabled:
                raise ValueError("request observation without enabled config")
            seq, ms = int(f["seq"]), int(f["ms"])
            if seq <= last_seq or ms < last_ms:
                raise ValueError("request sequence/time moved backwards")
            last_seq, last_ms = seq, ms
            if tag == "REQUEST_TRACE_FRAME":
                if frame_tid or int(f["tid"]) <= 0:
                    raise ValueError("invalid/duplicate first FRAME thread")
                frame_tid = int(f["tid"])
            elif tag == "REQUEST_TRACE_TICK":
                if ms - last_tick < 10000 or int(f["main_tid"]) != frame_tid:
                    raise ValueError("invalid 10-second heartbeat or FRAME identity")
                if int(f["write_errors"]):
                    raise ValueError("request trace writes failed")
                if int(f["calls"]) < 0:
                    raise ValueError("negative call count")
                ticks += 1
                last_tick = ms
                tick_counts[ms] = int(f["calls"])
            elif tag == "REQUEST_TRACE_SUMMARY":
                tid = int(f["tid"])
                over = int(f["overflow"])
                if ms != last_tick or over not in (0, 1) or (tid == 0) != bool(over) or tid < 0:
                    raise ValueError("invalid summary thread/overflow/heartbeat")
                overflow |= bool(over)
                if (ms, tid) in snapshot_threads:
                    raise ValueError("duplicate summary thread")
                snapshot_threads.add((ms, tid))
                for event in REQUEST_EVENTS:
                    values = tuple(int(x, 0) for x in f[event].split(","))
                    if len(values) != 6:
                        raise ValueError("expected calls,finished,logged,unreadable,abnormal,kinds")
                    count, finished, logged, unreadable, abnormal, mask = values
                    if (min(values) < 0 or not logged <= finished <= count or
                        unreadable > finished or abnormal > finished or mask > 31):
                        raise ValueError("inconsistent request counters")
                    snapshot_totals[ms] += count
                    if not over and logged != detail_counts[event, tid]:
                        raise ValueError(f"missing/extra logged details for {event} thread {tid}")
                    key = event, tid
                    prior = summaries.get(key)
                    if prior and (any(a < b for a, b in zip(values[:5], prior[1][:5])) or
                                  (mask | prior[1][5]) != mask):
                        raise ValueError("request counters went backwards")
                    summaries[key] = seq, values
            elif tag == "REQUEST_TRACE":
                event, tid = f["event"], int(f["tid"])
                call, parent, entry = int(f["call"]), int(f["parent"]), int(f["entry_ms"])
                recorded_main = int(f["main_tid"])
                expected = "unknown" if not recorded_main else "yes" if tid == recorded_main else "no"
                if event not in REQUEST_EVENTS or tid <= 0 or not 0 <= parent < call or call in calls:
                    raise ValueError("unknown event, invalid thread or duplicate/invalid call")
                if (not 0 <= entry <= ms or recorded_main not in (0, frame_tid) or f["main"] != expected or
                    int(f["unreadable"]) not in (0, 1)):
                    raise ValueError("invalid entry time/readability/FRAME classification")
                calls.add(call)
                budgets[ms // 1000, event] += 1
                if budgets[ms // 1000, event] > 2:
                    raise ValueError("request per-second line budget exceeded")
                returned = f["return"]
                if returned == "void":
                    if event != "BUILD415":
                        raise ValueError("unexpected void return")
                elif returned != "abnormal":
                    if not returned.startswith("0x") or not 0 <= int(returned, 16) < 2**64:
                        raise ValueError("invalid raw return")
                    if event == "STAT10":
                        if int(f["return_al"]) != int(returned, 16) & 255:
                            raise ValueError("STAT10 AL differs from raw return")
                    elif event == "BUILD415":
                        raise ValueError("builder has no meaningful return")
                    elif f["result"] != "unknown" and not -(2**31) <= int(f["result"]) < 2**31:
                        raise ValueError("invalid result status")
                if event in ("BUILD415", "USE126") and "actor_key" not in f:
                    raise ValueError("missing copied actor key")
                if event == "BUILD415":
                    for field in ("actor_key", "routing_actor_key", "stat_key", "input", "reserved"):
                        if f[field] != "unknown":
                            int(f[field])
                if event == "USE126":
                    for field in ("rcx", "rdx", "r8", "r9", "stack28", "stack30", "stack38", "stack40"):
                        if not f[field].startswith("0x") or not 0 <= int(f[field], 16) < 2**64:
                            raise ValueError("invalid raw use argument")
                    for field, raw, bits in (("storage", "r9", 16), ("index", "stack28", 16),
                                             ("amount", "stack30", 64), ("use_parameter", "stack38", 16)):
                        if int(f[field]) != int(f[raw], 16) & ((1 << bits) - 1):
                            raise ValueError("use argument differs from raw slot")
                if event == "STAT10":
                    for field in ("stat_selector", "time_raw", "delta", "source_raw", "flag1", "flag2", "flag3", "flag4", "flag5"):
                        int(f[field], 0)
                if event in ("SEND335", "DISPATCH340", "CHEAT347", "INPUT348"):
                    if f["kind"] != "unknown":
                        packet_kind = int(f["kind"], 0)
                        if packet_kind not in kinds:
                            raise ValueError("unselected packet kind")
                        if f["packet"] == "ok":
                            if int(f["bytes"]) != int(f["payload_bytes"]) + 5:
                                raise ValueError("packet length mismatch")
                            required = ("actor_key", "stat_key", "input") if packet_kind == kinds[0] else (
                                "actor_key", "stat_key", "operation", "amount", "mode_a", "mode_b") if packet_kind == kinds[1] else (
                                "actor_key", "instance", "item_key", "index", "bucket", "use_opaque", "parameter", "flag_a", "secondary_key", "flag_b")
                            for field in required:
                                int(f[field], 0)
                    if event in ("CHEAT347", "INPUT348") and f["route_mode"] != "unknown":
                        int(f["route_mode"])
                records.append({**f, "seq": seq, "ms": ms, "entry_ms": entry, "tid": tid, "call": call})
                detail_counts[event, tid] += 1
            else:
                raise ValueError("unknown request record")
        except (KeyError, ValueError) as exc:
            errors.append(f"line {lineno}: {exc}")
    if loads != 1 or configs != 1 or not enabled:
        errors.append("missing enabled RequestTrace run")
    if not ticks:
        errors.append("no 10-second request summary")
    if not frame_tid:
        errors.append("first FRAME thread not observed")
    for ms, count in tick_counts.items():
        if snapshot_totals[ms] != count:
            errors.append(f"ms={ms}: incomplete or inconsistent per-thread counter snapshot")

    by_event = defaultdict(list)
    for record in records:
        by_event[record["event"]].append(record)
    tracked_threads = {tid for _, tid in summaries if tid}

    def counter_thread(record):
        # Once the bounded tracker overflows, its established identities remain
        # fixed. Details from additional TIDs belong to the aggregate counter,
        # not an extra per-TID count that would double-count those calls.
        return 0 if overflow and record["tid"] not in tracked_threads else record["tid"]

    output.append(f"RequestTrace FRAME thread={frame_tid or 'unknown'}; counters through ms={last_tick}; sampled tail through ms={last_ms}")
    output.append("Event         Calls>=  Details  Suppressed>=  Threads (calls>=) / packet kinds")
    for event in REQUEST_EVENTS:
        threads = {tid for name, tid in summaries if name == event and summaries[name, tid][1][0]}
        threads.update(counter_thread(r) for r in by_event[event])
        total = dropped = mask = 0
        parts = []
        for tid in sorted(threads):
            snap_seq, (count, finished, logged, unreadable, abnormal, seen_mask) = summaries.get((event, tid), (0, (0,) * 6))
            tail = [r for r in by_event[event] if counter_thread(r) == tid and r["seq"] > snap_seq]
            lower = max(count, finished + len(tail))
            total += lower
            dropped += finished - logged
            mask |= seen_mask
            parts.append(f"{tid or 'overflow'}:{lower}")
            if unreadable or abnormal:
                output.append(f"  {event} tid={tid}: unreadable={unreadable}, abnormal={abnormal} through snapshot")
        seen_kinds = {int(r["kind"], 0) for r in by_event[event] if r.get("kind", "unknown") != "unknown"}
        seen_kinds.update(kind for bit, kind in enumerate(kinds) if mask & (1 << bit))
        output.append(f"{event:<13} {total:>7} {len(by_event[event]):>8} {dropped:>12}  "
                      f"{','.join(parts) or 'none'} / {','.join(hex(k) for k in sorted(seen_kinds)) or 'none'}")

    def thread_answer(event):
        observed = {r["tid"] for r in by_event[event]}
        observed.update(tid for (name, tid), (_, values) in summaries.items() if name == event and tid and values[0])
        if not observed or not frame_tid:
            return "UNANSWERED: no usable observation"
        return f"FRAME={frame_tid in observed}; other threads={sorted(observed - {frame_tid})}; observed OS identity only"

    def keys_for(rows):
        keys = sorted({int(r["stat_key"]) for r in rows if r.get("stat_key", "unknown") != "unknown"})
        return str(keys[:32]) + (f" (+{len(keys)-32} more)" if len(keys) > 32 else "")

    output.append("415 runs on FRAME's thread? " + thread_answer("BUILD415"))
    output.append("348 runs on another thread? " + thread_answer("INPUT348"))
    output.append("Movement stat keys: 415 sampled external keys=" + keys_for(by_event["BUILD415"]) +
                  "; movement association is inferred until matched to a labelled interval; selector != external key.")
    uses = by_event["USE126"]
    output.append(f"Potion / 126 arguments: {len(uses)} sampled uses; potion/food/buff identity needs the player's interval notes.")
    for r in uses[:12]:
        output.append("  USE126 " + " ".join(f"{key}={r[key]}" for key in
                      ("call", "entry_ms", "tid", "actor_key", "rcx", "rdx", "r8", "r9", "stack28", "stack30", "stack38", "stack40", "return")) +
                      f" result={r.get('result', 'abnormal')}")
    if len(uses) > 12:
        output.append(f"  {len(uses)-12} further USE126 details remain in the log.")
    by_call = {r["call"]: r for r in records}
    nested = Counter()
    for r in by_event["SEND335"]:
        parent = by_call.get(int(r["parent"]))
        if parent and parent["tid"] == r["tid"]:
            nested[parent["event"], r.get("kind", "unknown")] += 1
    output.append("Sampled same-thread parent -> send: " + (", ".join(f"{a}->{k}:{v}" for (a, k), v in sorted(nested.items())) or "none"))
    for label, start, end in intervals:
        selected = [r for r in records if start <= r["entry_ms"] < end]
        movement = [r for r in selected if r["event"] == "BUILD415"]
        selected_uses = [r for r in selected if r["event"] == "USE126"]
        output.append(f"Interval {label} [{start},{end}) ms: 415 keys={keys_for(movement)}; "
                      f"126 calls={[r['call'] for r in selected_uses]}; player-labelled association, not effect confirmation.")
    if overflow:
        output.append("INCOMPLETE: more than 32 thread identities; overflow counters cannot answer thread equality.")
    output.append("Limits: sampled absence is inconclusive; suppressed fields and the tail after the last summary are unknown (normally up to 10 seconds).")
    output.append("Still open: ordinary mutator has no ID; TLS/scopes, external-key names/units, target ownership and applied effects are unproven. Keep Lua stat/use refusals.")
    return output, errors


SLEEP_CALLERS = ("condition", "requester", "receiver", "unknown")
SLEEP_COUNTERS = ("calls", "finished", "sampled", "cooldown", "field_inferred", "allowed", "unknown", "abnormal", "unreadable")


def sleep_summary(text: str, intervals: list[tuple[str, int, int]] = ()) -> tuple[list[str], list[str]]:
    """Validate observations, keeping sampled provenance separate from native ownership."""
    output, errors, details = [], [], []
    config = None
    latest = {}
    budget = Counter()
    call_ids = set()
    seq, frame_tid, ticks, last_tick, last_calls = 0, 0, 0, -1, 0
    for number, line in enumerate(text.splitlines(), 1):
        if not line.startswith("SLEEP_TRACE"):
            continue
        kind, _, rest = line.partition(" ")
        fields = dict(re.findall(r"(\w+)=([^\s]+)", rest))
        try:
            if kind == "SLEEP_TRACE_CONFIG":
                if config is not None:
                    raise ValueError("duplicate sleep config (concatenated runs?)")
                config = fields
                if fields.get("enabled") != "1":
                    raise ValueError("sleep trace not enabled: " + rest)
                expected = {"hooks": "2", "lines_per_second": "14",
                            "per_caller_second": "2", "summary_ms": "10000", "threads": "32", "queue": "64", "stack": "8"}
                stored = fields.get("ids") == "580,581,582,772,773,774" and bool(fields.get("build"))
                historical = fields.get("ids") == "580,581,582" and fields.get("build") in REQUEST_KINDS
                if not (stored or historical) or any(fields.get(k) != v for k, v in expected.items()):
                    raise ValueError("unexpected sleep trace configuration")
                continue
            if not config or config.get("enabled") != "1":
                raise ValueError("sleep observation without enabled config")
            if kind == "SLEEP_TRACE_ERROR":
                raise ValueError(rest)
            current = int(fields["seq"])
            if current <= seq:
                raise ValueError("sleep sequence moved backwards")
            seq = current
            ms = int(fields["ms"])
            if ms < 0:
                raise ValueError("negative sleep timestamp")
            if kind == "SLEEP_TRACE_FRAME":
                if frame_tid or int(fields["tid"]) <= 0:
                    raise ValueError("invalid/repeated first FRAME")
                frame_tid = int(fields["tid"])
            elif kind == "SLEEP_TRACE_TICK":
                if last_tick >= 0 and ms - last_tick < 10000:
                    raise ValueError("sleep summary interval below ten seconds")
                calls = int(fields["calls"])
                if calls < last_calls or int(fields["main_tid"]) != frame_tid:
                    raise ValueError("inconsistent sleep heartbeat")
                last_tick, last_calls = ms, calls
                ticks += 1
                if int(fields["write_errors"]) or int(fields["dropped"]):
                    raise ValueError("sleep records lost (queue or file writes)")
            elif kind == "SLEEP_TRACE_SUMMARY":
                caller, tid = fields["caller"], int(fields["tid"])
                if caller not in SLEEP_CALLERS or tid < 0 or (fields["overflow"] == "1") != (tid == 0):
                    raise ValueError("invalid sleep summary identity")
                values = tuple(int(fields[k]) for k in SLEEP_COUNTERS)
                calls, finished, sampled, cooldown, field, allowed, unknown, abnormal, unreadable = values
                if min(values) < 0 or not sampled <= finished <= calls or unreadable > finished or \
                        cooldown + field + allowed + unknown + abnormal != finished:
                    raise ValueError("inconsistent sleep counters")
                old = latest.get((caller, tid))
                if old and any(a < b for a, b in zip(values, old[1])):
                    raise ValueError("sleep counters went backwards")
                if ms != last_tick:
                    raise ValueError("sleep summary without matching heartbeat")
                latest[caller, tid] = (ms, values)
            elif kind == "SLEEP_TRACE":
                caller, tid = fields["caller"], int(fields["tid"])
                entry, mids, cf, mismatch = (int(fields[k]) for k in ("entry_ms", "mids", "cf", "mismatch"))
                returned, al = int(fields["returned"]), int(fields["result_al"])
                if caller not in SLEEP_CALLERS or tid <= 0 or not 0 <= entry <= ms or mids < 0 or \
                        cf not in (0, 1) or mismatch not in (0, 1) or returned not in (0, 1):
                    raise ValueError("invalid sleep detail")
                if int(fields["result"], 0) & 255 != al:
                    raise ValueError("sleep AL differs from result")
                call, parent = int(fields["call"]), int(fields["parent"])
                if not 0 <= parent < call or call in call_ids:
                    raise ValueError("invalid/duplicate sleep call")
                observed_frame = int(fields["main_tid"])
                expected_main = "unknown" if not observed_frame else "yes" if tid == observed_frame else "no"
                if fields["main"] != expected_main or observed_frame not in (0, frame_tid):
                    raise ValueError("sleep FRAME relationship mismatch")
                if int(fields["epoch"]) > int(fields["end_epoch"]):
                    raise ValueError("sleep lifecycle counter moved backwards")
                if int(fields["unreadable"]) not in (0, 1):
                    raise ValueError("invalid sleep read status")
                for key in ("component", "owner", "seconds"):
                    if int(fields[key], 0) < 0:
                        raise ValueError("negative sleep scalar")
                expected_field = "pass" if mids == 1 and not mismatch else "not_observed"
                cause = ("abnormal" if not returned else "unknown" if mismatch or mids > 1 or al > 1 else
                         "cooldown" if mids == 1 and cf and not al else
                         "allowed" if mids == 1 and not cf and al else
                         "field_time_inferred" if not mids and not al else "unknown")
                if fields["cause"] != cause or fields["field_time"] != expected_field:
                    raise ValueError("sleep cause contradicts comparison/result")
                if not re.fullmatch(r"[^,\s]+\+0x[0-9A-Fa-f]+", fields["pc"]):
                    raise ValueError("sleep caller lacks module+RVA")
                if fields.get("stack_truncated", "0") not in ("0", "1") or not fields["stack"]:
                    raise ValueError("invalid sleep stack metadata")
                call_ids.add(call)
                budget[caller, entry // 1000] += 1
                if budget[caller, entry // 1000] > 2:
                    raise ValueError("sleep per-caller line budget exceeded")
                details.append(fields)
            else:
                raise ValueError("unknown sleep record")
        except (ValueError, KeyError) as exc:
            errors.append(f"line {number}: {exc}")
    if config is None:
        errors.append("no sleep configuration")
    if not ticks:
        errors.append("no 10-second sleep summary")
    if not frame_tid:
        errors.append("no sleep FRAME observation")
    # At the last heartbeat, every started call belongs to one cumulative row.
    if ticks and sum(v[1][0] for v in latest.values()) != last_calls:
        errors.append("sleep summary rows missing or totals differ from heartbeat")
    for caller in SLEEP_CALLERS:
        rows = [(tid, values) for (name, tid), (_, values) in latest.items() if name == caller]
        sums = [sum(v[i] for _, v in rows) for i in range(len(SLEEP_COUNTERS))]
        tids = sorted({tid for tid, _ in rows} | {int(d["tid"]) for d in details if d["caller"] == caller})
        frames = [f"{tid}:{'unknown' if not tid or not frame_tid else 'FRAME' if tid == frame_tid else 'other'}" for tid in tids]
        output.append(f"{caller}: threads={','.join(frames) or 'none'} calls={sums[0]} finished={sums[1]} "
                      f"cooldown_only={sums[3]} field_time_inferred={sums[4]} allowed={sums[5]} "
                      f"unknown={sums[6]} abnormal={sums[7]} unreadable={sums[8]} sampled={sums[2]} "
                      f"suppressed_or_pending={sums[0]-sums[2]}")
    signatures = {}
    for label, start, end in intervals:
        selected = [d for d in details if start <= int(d["entry_ms"]) < end]
        signature = {(d["caller"], d["pc"], d["stack"]) for d in selected
                     if d.get("stack_truncated", "0") == "0" and "unknown" not in d["stack"]
                     and not d["pc"].startswith("unknown")}
        signatures.setdefault(label.lower(), set()).update(signature)
        output.append(f"interval {label} [{start},{end}): sampled={len(selected)} "
                      f"callers={','.join(sorted({d['caller'] for d in selected})) or 'none'} "
                      f"cooldown_only_sampled={sum(d['cause']=='cooldown' for d in selected)} "
                      f"nested_sampled={sum(int(d['parent'])!=0 for d in selected)} "
                      f"signatures={len(signature)}")
    ordinary = set().union(*(v for k, v in signatures.items() if k.lower() in ("bed", "camp")))
    controls = set().union(*(v for k, v in signatures.items() if k.lower() not in ("bed", "camp", "repeat")))
    if ordinary and controls:
        output.append(f"Ordinary bed/camp distinguishability: {len(ordinary-controls)} sampled provenance signatures "
                      f"absent from control intervals; {len(ordinary & controls)} shared. Candidate evidence only; "
                      "a shared condition caller is not an ordinary-sleep token.")
    else:
        output.append("Ordinary bed/camp distinguishability: not established; need labelled bed/camp and control intervals with observations.")
    output.append("Counts are cumulative lower bounds at the last heartbeat; details are sampled (two per caller/entry-second). "
                  "Cooldown-only means this core, not all combat/quest/location conditions. Missing mid + false is inferred field-time refusal; "
                  "another detour can short-circuit. Copied owner/component/epoch and stack PCs do not prove local-player identity, "
                  "native action ownership or actor generation. Sleep policy remains unavailable.")
    return output, errors

def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("log", type=Path)
    focus = parser.add_mutually_exclusive_group()
    focus.add_argument("--world-ready", action="store_true", help="require enabled, observed WORLD_READY; focus the verdict on that event")
    focus.add_argument("--combat-events", action="store_true", help="require enabled HIT/DEATH/REVIVE observations; focus the verdict on those events")
    focus.add_argument("--request-trace", action="store_true", help="summarise the opt-in native request trace independently of other BSX event coverage")
    focus.add_argument("--sleep-trace", action="store_true", help="summarise the opt-in native sleep trace")
    parser.add_argument("--interval", type=request_interval, action="append", default=[],
                        help="player-labelled LABEL:START_MS:END_MS interval for --request-trace or --sleep-trace (repeatable)")
    args = parser.parse_args(argv)
    if args.interval and not (args.request_trace or args.sleep_trace):
        parser.error("--interval requires --request-trace or --sleep-trace")
    try:
        text = args.log.read_text(encoding="utf-8")
    except (OSError, UnicodeError) as exc:
        print(f"FAIL: {exc}", file=sys.stderr)
        return 1
    if args.sleep_trace:
        output, errors = sleep_summary(text, args.interval)
        print("\n".join(output))
        for error in errors:
            print(f"RUN FAIL: {error}")
        print("FAIL: sleep trace needs review" if errors else "PASS: sleep log structure checked; ordinary-sleep ownership remains a live research question.")
        return int(bool(errors))
    if args.request_trace:
        output, errors = request_summary(text, args.interval)
        print("\n".join(output))
        for error in errors:
            print(f"RUN FAIL: {error}")
        print("FAIL: request trace needs review" if errors else "PASS: request log structure checked; live decisions require the stated evidence.")
        return int(bool(errors))
    rows, errors, notes = analyse(text)
    if "REQUEST_TRACE_CONFIG enabled=1" in text:
        request_output, request_errors = request_summary(text)
        notes.extend(request_output)
        errors.extend(request_errors)
    if "SLEEP_TRACE_CONFIG enabled=1" in text:
        sleep_output, sleep_errors = sleep_summary(text)
        notes.extend(sleep_output)
        errors.extend(sleep_errors)
    print(f"{'Event':<18} {'Result':<6} {'Count':>8}  Evidence")
    for name, status, count, reason in rows:
        print(f"{name:<18} {status:<6} {count:>8}  {reason}")
    for error in errors:
        print(f"RUN FAIL: {error}")
    for note in notes:
        print(f"NOTE: {note}")
    if args.world_ready:
        rows = [row for row in rows if row[0] == "WORLD_READY"]
        if not rows or not rows[0][2]:
            errors.append("WORLD_READY was not observed with WorldReady=1")
            print("RUN FAIL: WORLD_READY was not observed with WorldReady=1")
    if args.combat_events:
        rows = [row for row in rows if row[0] in COMBAT_EVENTS]
        if len(rows) != len(COMBAT_EVENTS) or any(not row[2] for row in rows):
            errors.append("HIT/DEATH/REVIVE were not all observed with CombatEvents=1")
            print("RUN FAIL: HIT/DEATH/REVIVE were not all observed with CombatEvents=1")
    ok = not errors and all(row[1] == "PASS" for row in rows)
    passed = ("PASS: combat observations checked; gameplay interpretation still needs review" if args.combat_events else
              "PASS: WORLD_READY observations checked; gameplay interpretation still needs review" if args.world_ready else
              "PASS: complete observation trace; gameplay interpretation still needs review")
    print(passed if ok else "FAIL: trace needs review")
    return 0 if ok else 1


if __name__ == "__main__":
    raise SystemExit(main())
