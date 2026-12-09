"""Static regression checks for PF-116: tree-felling lifecycle and gimmick impulse clamping."""
import re
from pathlib import Path

REPO = Path(__file__).resolve().parents[2]
RUNTIME_CPP = REPO / "bsx" / "lua" / "blood_physics_runtime.cpp"


def test_tree_lifecycle_globals_not_mutated_in_destruction_table():
    text = RUNTIME_CPP.read_text(encoding="utf-8")

    enum_match = re.search(
        r"enum class GlobalKind\s*:\s*uint8_t\s*\{(?P<body>.*?)\};",
        text,
        re.DOTALL,
    )
    assert enum_match is not None, "GlobalKind enum not found"
    assert "BoolLifetimeEnabled" not in enum_match.group("body")

    table_match = re.search(
        r"GlobalSlot\s+globals\[\d+\]\s*=\s*\{(?P<body>.*?)\};",
        text,
        re.DOTALL,
    )
    assert table_match is not None, "g_bp.globals table not found"
    body = table_match.group("body")

    for forbidden in (
        "Instance_6765133B",
        "Instance_48F7AFB3",
        "Instance_848DCD01",
        "Instance_1FC59269",
    ):
        assert forbidden not in body, f"{forbidden} must stay at vanilla value for tree felling/settle callbacks"

    first_id_match = re.search(r"cdal::ids::pa::\w+::(\w+)", body)
    assert first_id_match is not None
    assert first_id_match.group(1) == "Instance_AE5BFBA3", "globals[0] must remain Instance_AE5BFBA3"


def test_add_attack_impulse_count_clamps_to_required_gimmick_count():
    text = RUNTIME_CPP.read_text(encoding="utf-8")

    detour_match = re.search(
        r"uint32_t\s+__fastcall\s+detour_add_attack_impulse_count\b(?P<body>.*?)\n\}",
        text,
        re.DOTALL,
    )
    assert detour_match is not None, "detour_add_attack_impulse_count not found"
    detour_body = detour_match.group("body")

    assert "seh_lookup_gimmick_required_impulse_count" in detour_body
    assert "required_count > 0u && count < required_count" in detour_body
    assert "seh_boost_gimmick_impulse_count(obj, tag_hash, bonus, required_count, updated)" in detour_body


def test_progressive_heavy_chip_skips_attack_impulse_complete_gimmicks():
    text = RUNTIME_CPP.read_text(encoding="utf-8")

    assert "seh_gimmick_has_attack_impulse_complete_data" in text

    cand_match = re.search(
        r"bool\s+is_progressive_heavy_chip_candidate\b(?P<body>.*?)\n\}",
        text,
        re.DOTALL,
    )
    assert cand_match is not None, "is_progressive_heavy_chip_candidate not found"
    cand_body = cand_match.group("body")

    assert "gimmick_idx != 0xFFFFu" in cand_body
    assert "seh_gimmick_has_attack_impulse_complete_data" in cand_body
