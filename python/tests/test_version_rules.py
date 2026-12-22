# SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0
"""The version rules in manifests, against the cases C++ and Rust also run."""
import importlib.util
from pathlib import Path

import pytest

from cdal_tools import mods, version_rules

ROOT = Path(__file__).resolve().parents[2]
CASES = [line.split("\t") for line in (ROOT / "bsx/tests/version_rules.tsv").read_text(encoding="utf-8").splitlines()
         if line and not line.startswith("#")]


def approve_tool():
    spec = importlib.util.spec_from_file_location("bsx_approve", ROOT / "tools/bsx-approve.py")
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


@pytest.mark.parametrize("case", CASES, ids=lambda c: "|".join(c))
def test_shared_cases(case):
    text, installed, want = case
    rule = version_rules.parse(text)
    assert (rule is None) == (want == "bad")
    if rule:
        assert version_rules.match(rule, installed) is {"yes": True, "no": False, "unknown": None}[want]


def test_enrollment_records_names_only(tmp_path):
    path = tmp_path / "script.json"
    path.write_text('{"name":"x","version":"1","needs_ids":["Player::FrameUpdate"],"needs_plugins":["Core >=1.2","Old"]}',
                    encoding="utf-8")
    assert mods.read_script(path)["needs_plugins"] == ["Core", "Old"]


def test_approve_tool_reads_the_same_manifests():
    tool = approve_tool()

    def read(entry):
        text = '{"name":"x","version":"1","lua_api":4,"optional":' + entry + "}"
        return tool.manifest(text.encode())

    assert read('["Core >=1.2 <2","Other"]')
    for bad in ('["Core >1"]', '["Core >=x"]', '[">=1"]', '["Core","Core >=1"]'):
        with pytest.raises(ValueError):
            read(bad)
