"""Tests for BSX Overlay 15-language locale catalogs and C++ table generation."""

from __future__ import annotations

import json
import shutil
from pathlib import Path

from cdal_tools import i18n, overlay_i18n

REPO = Path(__file__).resolve().parents[2]
LOCALES = REPO / "bsx" / "overlay" / "locales"
GENERATED = REPO / "bsx" / "overlay" / "locale_tables.inc"


def test_overlay_catalogs_are_valid_and_complete():
    errs = overlay_i18n.problems(LOCALES)
    assert not errs, "BSX Overlay locale catalog problems:\n" + "\n".join(errs)


def test_overlay_locale_tables_inc_is_up_to_date():
    expected = overlay_i18n.render_inc(LOCALES)
    assert GENERATED.is_file(), f"missing {GENERATED}; run `python -m cdal_tools gen`"
    assert GENERATED.read_text(encoding="utf-8") == expected, (
        f"{GENERATED} is out of date; run `python -m cdal_tools gen`"
    )
    # Generated header must be pure ASCII (escaped UTF-8 bytes) and contain no em-dashes.
    assert expected.isascii()
    assert "\u2014" not in expected


def test_overlay_i18n_catches_stale_missing_placeholder_emdash_and_imgui_id(tmp_path):
    folder = tmp_path / "locales"
    shutil.copytree(LOCALES, folder)

    eng = json.loads((folder / "ENG.json").read_text(encoding="utf-8"))
    eng["nav.mods"] = "Mods Renamed"
    eng["extra.new_key"] = "New {item}"
    (folder / "ENG.json").write_text(json.dumps(eng, indent=2), encoding="utf-8")

    ger = json.loads((folder / "GER.json").read_text(encoding="utf-8"))
    ger["top.play_btn"] = "Spielen ({wrong})"
    ger["nav.status"] = "Status \u2014 Live"
    ger["nav.log"] = "Protokoll##bad"
    ger["orphan.key"] = "Orphan"
    (folder / "GER.json").write_text(json.dumps(ger, ensure_ascii=False, indent=2), encoding="utf-8")

    errs = "\n".join(overlay_i18n.problems(folder))
    assert "GER.json: nav.mods is stale" in errs
    assert "GER.json: extra.new_key is missing" in errs
    assert "GER.json: orphan.key is not in ENG.json" in errs
    assert "GER.json: top.play_btn must use the same placeholders as English: {key}" in errs
    assert "GER.json: nav.status contains forbidden em-dash (U+2014)" in errs
    assert "GER.json: nav.log must not contain ImGui '##' ID separator" in errs


def test_c_utf8_literal_splits_hex_escape_before_hex_digit():
    # "\xC3\xA4" followed by 'a' must split the literal so C++ does not parse \xA4a.
    lit = overlay_i18n._c_utf8_literal("\u00e4a")
    assert lit == '"\\xC3\\xA4" "a"'


def test_stamp_catalog_updates_source_hashes(tmp_path):
    folder = tmp_path / "locales"
    shutil.copytree(LOCALES, folder)
    ger_path = folder / "GER.json"
    ger = json.loads(ger_path.read_text(encoding="utf-8"))
    ger[i18n.META]["nav.mods"] = "00000000"
    ger_path.write_text(json.dumps(ger, ensure_ascii=False, indent=2), encoding="utf-8")
    assert any("GER.json: nav.mods is stale" in e for e in overlay_i18n.problems(folder))

    overlay_i18n.stamp_catalog(folder / "ENG.json", ger_path)
    assert not overlay_i18n.problems(folder)
