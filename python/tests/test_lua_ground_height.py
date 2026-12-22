# SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0
"""ID 5931: BSX Lua makes the game's own terrain query, so it must know every virtual slot CDAL recorded for it (PF-238)."""
import json
import re
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
SYMBOL = next(s for s in json.loads((ROOT / "db/symbols/mod_gaps.json").read_text(encoding="utf-8"))["symbols"]
              if s["name"] == "pa::ClientProjectile_Shot::Slot2_GroundHeightQuery")


def accepted_slots() -> set[int]:
    source = (ROOT / "bsx/lua/adapter_decode.hpp").read_text(encoding="utf-8")
    body = source[source.index("inline bool decode_ground_height_call("):]
    return {int(s, 16) for s in re.findall(r"slot != (0x[0-9A-Fa-f]+)u", body[:body.index("\n}\n")])}


def test_bsx_lua_knows_every_recorded_ground_height_slot():
    recorded = {int(s, 16) for s in re.findall(r"(?:vfunc|moved to|was) \+(0x[0-9A-Fa-f]+)", SYMBOL["description"])}
    for sig in SYMBOL["signatures"]:
        for low, high in re.findall(r"FF 90 ([0-9A-F]{2}) ([0-9A-F]{2}) 00 00", sig["pattern"]):
            recorded.add(int(high + low, 16))
    assert {0x220, 0x230} <= recorded
    assert recorded == accepted_slots(), (
        "ID 5931 names a virtual slot decode_ground_height_call() in bsx/lua/adapter_decode.hpp doesn't take (or the "
        "other way round). Read the block on the new build, add its slot there and its bytes to adapter_decode_tests().")
