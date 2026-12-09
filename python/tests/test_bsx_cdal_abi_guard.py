"""Static guards against header-only CDAL usage in BSX C ABI targets and swallowed photo errors."""
import re
from pathlib import Path

REPO = Path(__file__).resolve().parents[2]
BSX_DIR = REPO / "bsx"

HEADER_ONLY_INCLUDE_RE = re.compile(r'#\s*include\s*[<"](?:cdal/)?cdal\.hpp[>"]')
HEADER_ONLY_SYMBOL_RE = re.compile(
    r"\bcdal::(?:init|init_ex|reinit|require|lookup|address|value|ptr|Feature|"
    r"build_name|build_matched|build_supports|build_flags|last_error|"
    r"entry_count|entry_at|vtable_by_type|class_name|demangle)\b"
)
BARE_PHOTO_PCALL_RE = re.compile(r"(?m)^[ \t]*pcall\(\s*(?:S\.)?game\.photo\.(?!availability\b|status\b|bones\b|reset\b)")


def test_bsx_c_abi_targets_do_not_include_cdal_hpp():
    checked_dirs = [BSX_DIR / "lua", BSX_DIR / "src"]
    offenders: list[str] = []
    for base in checked_dirs:
        for path in sorted(base.rglob("*")):
            if path.suffix not in {".cpp", ".hpp", ".h", ".c", ".inc"}:
                continue
            text = path.read_text(encoding="utf-8", errors="replace")
            if HEADER_ONLY_INCLUDE_RE.search(text):
                offenders.append(f"{path.relative_to(REPO)}: includes cdal.hpp without CDAL_SHARED")
            for m in HEADER_ONLY_SYMBOL_RE.finditer(text):
                line = text[: m.start()].count("\n") + 1
                offenders.append(f"{path.relative_to(REPO)}:{line}: uses header-only symbol {m.group(0)}")
    assert not offenders, (
        "BSX C ABI targets link cdal.dll without CDAL_SHARED and must use <cdal/cdal.h> C ABI:\n"
        + "\n".join(offenders)
    )


def test_photo_studio_pose_does_not_swallow_mutator_pcalls():
    psp_dir = BSX_DIR / "lua" / "cookbook" / "photo_studio_pose"
    offenders: list[str] = []
    for path in sorted(psp_dir.glob("*.lua")):
        text = path.read_text(encoding="utf-8", errors="replace")
        for m in BARE_PHOTO_PCALL_RE.finditer(text):
            line = text[: m.start()].count("\n") + 1
            offenders.append(f"{path.relative_to(REPO)}:{line}: {m.group(0).strip()}")
    assert not offenders, (
        "photo_studio_pose mutator calls must inspect pcall (ok, res, why) instead of dropping errors:\n"
        + "\n".join(offenders)
    )
