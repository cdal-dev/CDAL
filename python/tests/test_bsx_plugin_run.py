"""bsx-plugin-run sends the events of bsx.h. A new event or field must be added to its table too, or an author
can't test a plugin that uses it (bsx/tools/plugin_run.cpp)."""
import re
from pathlib import Path

REPO = Path(__file__).resolve().parents[2]
HEADER = re.sub(r"/\*.*?\*/|//[^\n]*", "", (REPO / "bsx/include/bsx/bsx.h").read_text(encoding="utf-8"), flags=re.S)
TOOL = (REPO / "bsx/tools/plugin_run.cpp").read_text(encoding="utf-8")
GUIDE = (REPO / "bsx/PLUGIN_TESTS.md").read_text(encoding="utf-8")
# The enum also has the bits of a payload's flags field.
EVENTS = set(re.findall(r"\bBSX_EVENT_(\w+)\s*=\s*\d+(?!\w)", HEADER)) - {"FLAG_REPLAYED"}


def _table() -> dict[str, tuple[str, list[str]]]:
    rows = re.findall(r'\{"(\w+)", BSX_EVENT_(\w+), sizeof\((\w+)\),\s*\{(.*?)\}\}', TOOL, flags=re.S)
    out = {}
    for name, event, struct, fields in rows:
        assert name == event
        pairs = re.findall(r"F\((\w+), (\w+)\)", fields)
        assert {s for s, _ in pairs} == {struct}, name
        out[name] = (struct, [f for _, f in pairs])
    return out


def _struct_fields(struct: str) -> list[str]:
    body = re.search(r"typedef struct (?:\w+ )?\{([^}]*)\} " + struct + ";", HEADER)
    assert body, f"{struct} is not in bsx.h"
    names = [re.sub(r"\[.*", "", n).strip(" *") for line in body[1].split(";") if line.strip()
             for n in re.sub(r"^\s*(?:const\s+)?\w+[\s*]+", "", line.strip()).split(",")]
    return [n for n in names if n != "struct_size"]


def test_the_tool_knows_every_event():
    table = set(_table())
    others = set(re.findall(r'\{"(\w+)", \{BSX_EVENT_\1,', TOOL))
    assert len(EVENTS) >= 28 and not table & others
    assert table | others == EVENTS


def test_the_tool_knows_every_field():
    for event, (struct, fields) in _table().items():
        assert fields == _struct_fields(struct), event


def test_the_guide_names_every_command_and_option():
    commands = set(re.findall(r'\bc == "(\w+)"', TOOL))
    assert len(commands) >= 13
    assert not [c for c in commands if f"`{c}" not in GUIDE]
    usage = TOOL[TOOL.index("kUsage"):TOOL.index("Guide: bsx/PLUGIN_TESTS.md")]
    options = set(re.findall(r'"  (--[\w-]+)', usage))
    assert len(options) >= 8
    assert not [o for o in options if o not in GUIDE]
