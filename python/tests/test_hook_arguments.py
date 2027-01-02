"""Hooks in the BSX Lua adapter must pass on every argument the game's function reads.

A hook that forwards too few leaves the game reading stray stack memory (PF-867). The counts come from the
functions' code: the highest stack slot above the return address that the body reads.
"""
import re
from pathlib import Path

import pytest

ADAPTER = (Path(__file__).resolve().parents[2] / "bsx" / "lua" / "cdal_adapter.cpp").read_text(encoding="utf-8")


def arguments(text):
    return len([a for a in text.split(",") if a.strip()])


@pytest.mark.parametrize("alias, hook, detour, count", [
    ("UpdateTargetKeyHook", "update_target_key_hook", "update_target_key_detour", 7),  # 1044
    ("AutoPickupHandlerHook", "auto_pickup_hook", "auto_pickup_detour", 5),  # 3673
    ("DetectEvalHook", "stealth_hook", "stealth_eval_detour", 8),  # 721
])
def test_hook_forwards_every_argument(alias, hook, detour, count):
    signature = re.search(rf"using {alias} = cdal::hooks::FunctionHook<[^(]*\(\*\)\(([^)]*)\)>;", ADAPTER)
    definition = re.search(rf"\b{detour}\(([^)]*)\)[^;]*?{{", ADAPTER)
    call = re.search(rf"{hook}->original\(\)\(([^()]+)\)", ADAPTER)
    assert signature and definition and call
    assert arguments(signature[1]) >= count
    assert arguments(definition[1]) == arguments(call[1]) == arguments(signature[1])
