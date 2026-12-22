"""Checks for the WSL Ghidra import/query scripts in tools/ghidra/."""

from pathlib import Path

import pytest

REPO = Path(__file__).resolve().parents[2]
GHIDRA_DIR = REPO / "tools" / "ghidra"

pytestmark = pytest.mark.skipif(not GHIDRA_DIR.is_dir(), reason="tools/ghidra is only in the work repository")


def test_fast_analysis_prescript_is_safe_and_complete():
    gitattributes = (REPO / ".gitattributes").read_text(encoding="utf-8")
    assert "tools/ghidra/*.java text eol=lf" in gitattributes
    text = (GHIDRA_DIR / "CdalFastAnalysis.java").read_text(encoding="utf-8")
    assert "\u2014" not in text
    assert "getCurrentAnalysisOptionsAndValues" in text
    assert "setAnalysisOption(currentProgram, name, \"false\")" in text
    for expected in (
        "Scalar Operand References",
        "Decompiler Parameter ID",
        "Decompiler Switch Analysis",
        "Stack",
        "Call Convention ID",
        "Function ID",
        "Embedded Media",
        "Aggressive Instruction Finder",
    ):
        assert f'"{expected}"' in text
    for essential in (
        "Windows x86 PE RTTI Analyzer",
        "Windows x86 PE Exception Handling",
        "ASCII Strings",
    ):
        assert essential not in text


def test_cdal_ghidra_sh_supports_fast_default_and_safe_full_upgrade():
    raw = (GHIDRA_DIR / "cdal-ghidra.sh").read_bytes()
    assert b"\r\n" not in raw, "cdal-ghidra.sh must use LF endings"
    text = raw.decode("utf-8")
    assert "\u2014" not in text
    assert "GHIDRA_HEADLESS_MAXMEM=" in text
    assert "IMPORT_MODE=${CDAL_GHIDRA_MODE:-fast}" in text
    assert "-preScript CdalFastAnalysis.java" in text
    assert "--fast)" in text and "--full)" in text and "--force)" in text
    assert 'work_dir="${dir}.tmp"' in text
    assert 'how="analysed ($mode)"' in text


def test_powershell_ghidra_wrappers_forward_full_force_and_mode():
    common = (GHIDRA_DIR / "ghidra-common.ps1").read_text(encoding="utf-8")
    imp = (GHIDRA_DIR / "import-build.ps1").read_text(encoding="utf-8")
    assert "\u2014" not in common and "\u2014" not in imp
    assert "'CDAL_GHIDRA_MODE'" in common
    for token in ("[switch]$Full", "[switch]$Force", "'-Full'", "'-Force'", "'--full'", "'--force'"):
        assert token in imp
