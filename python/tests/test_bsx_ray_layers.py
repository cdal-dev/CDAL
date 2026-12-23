"""BSX asks CDAL for the number of a physics query layer. The game numbers its layers in order, so an update moves them,
and an old number hits something else without an error (docs/pitfalls/entries/PF-834-physics-layer-numbers-moved.md).
"""
import re
from pathlib import Path

BSX = Path(__file__).resolve().parents[2] / "bsx"
# Query layers start at 0x3E or 0x3F; `cfi & 0x3F` cuts the layer out of a collision filter.
NUMBER = re.compile(r"(?<!p)(?:layer|filter|raycast)(?!\w*Off\b)\w*[^\n]*?(?<!& )\b0x(?:3[EF]|[4-8][0-9A-F])u?\b", re.IGNORECASE)


def fixed_layers(text: str) -> list[str]:
    return [line.strip() for line in text.splitlines()
            if not line.lstrip().startswith("//") and NUMBER.search(line)]


def test_scanner_finds_the_old_code():
    for line in ("constexpr std::uint32_t kDefaultLayer = 0x56u;", "constexpr uint32_t filters[]{0x55,0x56,0x43};",
                 "if (!raycast_static_surface(x, y, z, x, y - 4.0f, z, hit, 0x56u, 0x43u)) {",
                 "local hit = game.world.raycast_segment(x, y, z, x, y - 2, z, 0x56)"):
        assert fixed_layers(line) == [line]
    assert not fixed_layers("const uint32_t layer = cfi & 0x3Fu;\nuint32_t layer = 0;\nfield(comps, 0x48u, ride)")


def test_bsx_names_no_query_layer_by_number():
    found = []
    for path in sorted(BSX.rglob("*")):
        if path.suffix not in {".cpp", ".hpp", ".h", ".c", ".inc", ".lua"} or {"tests", "tools"} & set(path.parts):
            continue
        found += [f"{path.relative_to(BSX.parent)}: {line}" for line in fixed_layers(path.read_text(encoding="utf-8"))]
    assert not found, "Take the number from its PhysicsLayer ID (physics_ray::layer_number):\n" + "\n".join(found)
