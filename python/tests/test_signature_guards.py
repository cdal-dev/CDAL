"""A `read` that walks a byte distance into code must check the instruction it reads (PF-075).

On 1.0.0.3840 two offset signatures read a byte at a fixed distance with no `expect` in between, and the code
there had moved: 3871 CraftToolInfo::CraftToolGroupRow read 0xB0 and 1627 SubLevelDefinition::MaximumLevel read
0x48, both garbage that disagreed with the ID's other signatures. (Two function signatures, 740 and 1046, walked
a fixed distance without a check in the same way; this test covers reads only.) A signature whose last move
before `read` is an `add`, `call` or
`func_start` needs an `expect` or a `find_in_func` after that move. A read after `rip` or `ptr` reads data, which
no `expect` can check, so those are left alone.

The signatures that already did this before 2026-11-27 are listed below and may only leave the list (fix one by
adding an `expect` that holds on every build where it matched, checked against every dump)."""

import json
from pathlib import Path

REPO = Path(__file__).resolve().parents[2]
MOVES = ("add", "ptr", "rip", "call", "func_start")
PINNED_MOVES = (*MOVES, "find_in_func")
CHECKS = ("expect", "find_in_func")
READ_SIZES = {"u8": 1, "i8": 1, "u16": 2, "i16": 2, "u32": 4, "i32": 4}

# (id, signature index) of the unguarded reads written before PF-075; shrink only.
KNOWN = {
    (198, 0), (205, 0), (206, 0), (207, 0), (208, 0), (208, 1), (209, 0), (249, 0), (266, 0), (266, 1), (266, 2),
    (267, 0), (268, 0), (269, 0), (269, 1), (270, 0), (270, 1), (270, 2), (271, 0), (272, 0), (274, 0), (540, 0),
    (627, 1), (760, 1), (1330, 0), (1331, 0), (1544, 2), (1627, 0), (3532, 1), (3533, 1), (3534, 1), (3535, 1),
    (3536, 1), (3537, 1), (3559, 1), (3560, 1), (3561, 1), (3567, 1), (3568, 1), (3719, 1), (3721, 1),
    (3722, 1), (3724, 1), (3725, 1), (3726, 1), (3762, 1), (3764, 1), (3765, 1), (3825, 1), (3826, 1), (3870, 1),
    (3872, 1), (3873, 1), (3874, 1),
}

# (id, signature index) whose `expect` pins every byte extracted by `read` (written before PF-092); shrink only.
# 450: patch day 1.0.0.3999 put a new unpinned signature first, so its two old pinned ones are now 1 and 2.
KNOWN_PINNED = {
    (450, 1), (450, 2), (452, 3), (457, 1), (457, 2), (541, 0), (593, 0), (593, 1),
    (673, 2), (674, 2), (675, 0), (675, 1), (675, 2), (700, 0), (722, 0), (723, 0),
    (1563, 2), (3700, 2), (3701, 2), (3702, 2), (3703, 2), (3704, 1), (3705, 2),
    (3706, 1), (3854, 0), (3967, 0), (3980, 0), (4028, 1), (4029, 1), (4030, 1),
    (4040, 1), (4042, 1),
}


def unguarded_reads() -> set[tuple[int, int]]:
    out = set()
    for f in sorted((REPO / "db" / "symbols").glob("*.json")):
        for s in json.loads(f.read_text(encoding="utf-8"))["symbols"]:
            for n, g in enumerate(s.get("signatures", [])):
                ops = [str(o).strip() for o in g.get("ops", [])]
                reads = [i for i, o in enumerate(ops) if o.startswith("read")]
                if not reads:
                    continue
                before = ops[:reads[0]]
                moves = [i for i, o in enumerate(before) if o.split()[0] in MOVES]
                if not moves or before[moves[-1]].split()[0] in ("rip", "ptr"):
                    continue
                if not any(o.split()[0] in CHECKS for o in before[moves[-1] + 1:]):
                    out.add((s["id"], n))
    return out


def pinned_reads() -> set[tuple[int, int]]:
    """Signatures whose `expect` at the read cursor fixes every byte extracted by `read` (PF-092)."""
    out = set()
    for f in sorted((REPO / "db" / "symbols").glob("*.json")):
        for s in json.loads(f.read_text(encoding="utf-8"))["symbols"]:
            for n, g in enumerate(s.get("signatures", [])):
                ops = [str(o).strip() for o in g.get("ops", [])]
                reads = [i for i, o in enumerate(ops) if o.startswith("read ")]
                if not reads:
                    continue
                rk = reads[0]
                parts = ops[rk].split()
                kind = parts[1]
                if kind not in READ_SIZES:
                    continue
                size = READ_SIZES[kind]
                off = int(parts[2], 0) if len(parts) > 2 else 0
                before = ops[:rk]
                moves = [i for i, o in enumerate(before) if o.split()[0] in PINNED_MOVES]
                start = moves[-1] + 1 if moves else 0
                for op in before[start:]:
                    if op.startswith("expect "):
                        toks = op.split()[1:]
                        if off + size <= len(toks) and all(toks[off + j] != "??" for j in range(size)):
                            out.add((s["id"], n))
                            break
    return out


def test_no_new_unguarded_reads():
    new = sorted(unguarded_reads() - KNOWN)
    assert not new, (f"signatures that read at a byte distance without checking the instruction (PF-075): {new}; "
                     "add an `expect` of the instruction's first bytes before the `read`")


def test_known_list_only_shrinks():
    gone = sorted(KNOWN - unguarded_reads())
    assert not gone, f"these are guarded now or no longer exist; take them off KNOWN: {gone}"


def test_no_new_pinned_reads():
    new = sorted(pinned_reads() - KNOWN_PINNED)
    assert not new, (f"signatures whose `expect` pins every byte extracted by `read` (PF-092): {new}; "
                     "wildcard (`??`) or stop `expect` before the bytes `read` extracts")


def test_known_pinned_only_shrinks():
    gone = sorted(KNOWN_PINNED - pinned_reads())
    assert not gone, f"these no longer pin the read bytes or no longer exist; take them off KNOWN_PINNED: {gone}"


# Intentional mid-instruction code IDs kept for legacy byte patches (PF-040).
KNOWN_MID_INSTRUCTION = {
    2135, 2196, 2259, 2297, 2411, 2412, 2433, 2562, 2563, 2578,
    2720, 2726, 2751, 2759, 2777, 2778, 2782, 5098, 5612,
}


def test_mid_instruction_code_ids_document_purpose():
    by_id = {}
    for path in sorted((REPO / "db" / "symbols").glob("*.json")):
        for sym in json.loads(path.read_text(encoding="utf-8"))["symbols"]:
            by_id[sym["id"]] = sym
    for sid in sorted(KNOWN_MID_INSTRUCTION):
        sym = by_id[sid]
        assert sym["kind"] == "code", f"ID {sid} is not code"
        assert "inside an instruction on purpose" in sym["description"].lower(), (
            f"ID {sid} ({sym['name']}) missing PF-040 'inside an instruction on purpose' notice"
        )


def test_no_unguarded_rtti_slot_signatures():
    """Every active RTTI slot signature (`ptr`) must check bytes with `expect` or `find_in_func` (PF-072)."""
    unguarded = []
    for path in sorted((REPO / "db" / "symbols").glob("*.json")):
        for sym in json.loads(path.read_text(encoding="utf-8"))["symbols"]:
            if sym.get("retired"):
                continue
            for idx, sig in enumerate(sym.get("signatures", [])):
                ops = sig.get("ops", [])
                if sig.get("pattern", "").startswith("rtti ") and len(ops) == 1 and ops[0].startswith("ptr "):
                    unguarded.append((sym["id"], idx, sym["name"]))
    assert not unguarded, (
        f"unguarded RTTI slot signatures without `expect` or `find_in_func` (PF-072): {unguarded}"
    )
