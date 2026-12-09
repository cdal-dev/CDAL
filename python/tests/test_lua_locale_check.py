# SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0
from __future__ import annotations

import json
from pathlib import Path

from cdal_tools import bsx_api_export, bsx_lua_tools, lua_locale_check

ROOT = Path(__file__).resolve().parents[2]


def _write_full_locales(script_dir: Path, eng_data: dict, overrides: dict[str, dict] | None = None) -> None:
    loc = script_dir / "locales"
    loc.mkdir(parents=True, exist_ok=True)
    (script_dir / "script.json").write_text(
        json.dumps({"name": "Demo", "version": "1.0", "lua_api": 4}),
        encoding="utf-8",
    )
    (loc / "ENG.json").write_text(json.dumps(eng_data, ensure_ascii=False, indent=2), encoding="utf-8")
    eng_strings = {k: v for k, v in eng_data.items() if not k.startswith("@") and isinstance(v, str)}
    hashes = {k: lua_locale_check.source_hash(v) for k, v in eng_strings.items()}
    for code in lua_locale_check.CANONICAL_LANGUAGES:
        if code == "ENG":
            continue
        row = dict(eng_strings)
        row["@source"] = dict(hashes)
        if overrides and code in overrides:
            row.update(overrides[code])
        (loc / f"{code}.json").write_text(json.dumps(row, ensure_ascii=False, indent=2), encoding="utf-8")


def test_valid_all_15_languages_with_unicode_and_metadata(tmp_path: Path) -> None:
    mod = tmp_path / "good_mod"
    _write_full_locales(
        mod,
        {
            "_mod_name": "Demo Mod",
            "title": "Demo Panel",
            "hud.hp": "HP: {cur}/{max}",
            "tooltip.help": "Line 1\nLine 2 " + ("A" * 180),
            "toast.saved": "Saved settings for {name}",
            "combo.opt1": "Low",
            "combo.opt2": "High",
            "@combos": {"quality": ["combo.opt1", "combo.opt2"]},
        },
        overrides={
            "JPN": {
                "_mod_name": "\u30c7\u30e2 Mod",
                "title": "\u30c7\u30e2\u30d1\u30cd\u30eb",
                "hud.hp": "HP: {cur}/{max}",
                "tooltip.help": "1\u884c\u76ee\n2\u884c\u76ee",
                "toast.saved": "{name} \u8a2d\u5b9a\u4fdd\u5b58\u5b8c\u4e86",
                "combo.opt1": "\u4f4e",
                "combo.opt2": "\u9ad8",
            },
            "ARA": {
                "_mod_name": "\u0645\u0648\u062f \u062a\u062c\u0631\u064a\u0628\u064a",
                "title": "\u0644\u0648\u062d\u0629 \u0627\u0644\u062a\u062d\u0643\u0645",
                "hud.hp": "HP: {cur}/{max}",
                "tooltip.help": "\u0627\u0644\u0633\u0637\u0631 1\n\u0627\u0644\u0633\u0637\u0631 2",
                "toast.saved": "\u062a\u0645 \u062d\u0641\u0638 \u0625\u0639\u062f\u0627\u062f\u0627\u062a {name}",
                "combo.opt1": "\u0645\u0646\u062e\u0641\u0636",
                "combo.opt2": "\u0645\u0631\u062a\u0641\u0639",
            },
        },
    )
    eng_path = mod / "locales" / "ENG.json"
    eng_path.write_bytes(b"\xef\xbb\xbf" + eng_path.read_bytes())

    issues = lua_locale_check.validate_script_locales(mod, require_all=True, check_budgets=True)
    assert issues == []
    assert lua_locale_check.main([str(mod)]) == 0


def test_missing_locale_and_unknown_filename(tmp_path: Path) -> None:
    mod = tmp_path / "partial_mod"
    _write_full_locales(mod, {"title": "Hi"})
    (mod / "locales" / "ARA.json").unlink()
    (mod / "locales" / "de.json").write_text('{"title": "Hallo"}', encoding="utf-8")

    issues = lua_locale_check.validate_script_locales(mod, require_all=True)
    codes = {i.code for i in issues}
    assert "missing_locale" in codes
    assert "unknown_locale" in codes

    partial = lua_locale_check.validate_script_locales(mod, require_all=False)
    assert {i.code for i in partial} == {"unknown_locale"}


def test_key_parity_placeholders_em_dash_and_stale_source(tmp_path: Path) -> None:
    mod = tmp_path / "bad_mod"
    bad_dash = chr(8212)
    _write_full_locales(
        mod,
        {"title": "Title", "greet": "Hello {user}"},
        overrides={
            "GER": {"title": f"Titel {bad_dash} falsch", "greet": "Hallo {wrong}", "extra_key": "X"},
            "FRE": {"title": "Titre", "@source": {"title": "00000000"}},
        },
    )
    ita_path = mod / "locales" / "ITA.json"
    ita_path.write_text(json.dumps({"title": "Titolo"}), encoding="utf-8")

    issues = lua_locale_check.validate_script_locales(mod)
    codes = {i.code for i in issues}
    assert "em_dash" in codes
    assert "placeholders" in codes
    assert "extra_keys" in codes
    assert "missing_keys" in codes
    assert "stale_source" in codes


def test_utf8_size_and_ui_byte_budgets(tmp_path: Path) -> None:
    mod = tmp_path / "budget_mod"
    combo_keys = [f"c{i}" for i in range(25)]
    eng = {
        "_mod_name": "Ok Name",
        "btn.short": "Click",
        "toast.msg": "Saved",
        "tooltip.long": "Tip",
        "@combos": {"big": combo_keys},
    }
    for ck in combo_keys:
        eng[ck] = "Option"

    cyr_a = "\u0416"
    cyr_b = "\u042f"
    rus_override = {
        "_mod_name": "A\nB",
        "btn.short": cyr_a * 70,
        "toast.msg": cyr_a * 90,
        "tooltip.long": cyr_a * 260,
    }
    for ck in combo_keys:
        rus_override[ck] = cyr_b * 50

    _write_full_locales(mod, eng, overrides={"RUS": rus_override})
    (mod / "locales" / "POL.json").write_bytes(b"\xff\xfe{}")
    (mod / "locales" / "TUR.json").write_text(
        json.dumps({"pad": "X" * 70000}),
        encoding="utf-8",
    )

    issues = lua_locale_check.validate_script_locales(mod)
    codes = {i.code for i in issues}
    assert "newline" in codes
    assert "byte_budget" in codes
    assert "combo_budget" in codes
    assert "utf8" in codes
    assert "size" in codes


def test_bsx_lua_tools_and_api_export_recognize_i18n(tmp_path: Path) -> None:
    assert bsx_api_export.main(["--check"]) == 0
    catalog = bsx_api_export.parse_bsx_lua(bsx_api_export.DEFAULT_TYPES)
    fn_names = {f["name"] for f in catalog["functions"]}
    ev_names = {e["name"] for e in catalog["events"]}
    assert "bsx.i18n.language" in fn_names
    assert "bsx.i18n.load" in fn_names
    assert "bsx.i18n.t" in fn_names
    assert "bsx.i18n.on_change" in fn_names
    assert ":set_title" in fn_names
    assert "language_changed" in ev_names

    ok_mod = tmp_path / "i18n_api4"
    ok_mod.mkdir()
    (ok_mod / "script.json").write_text(
        json.dumps({"name": "I18nOk", "version": "1.0", "lua_api": 4}),
        encoding="utf-8",
    )
    (ok_mod / "main.lua").write_text(
        'local T = bsx.i18n.load()\n'
        'bsx.on("language_changed", function(ev) bsx.log(ev.language .. ":" .. T("k")) end)\n',
        encoding="utf-8",
    )
    res_ok = bsx_lua_tools.check(ok_mod, ROOT / "db")
    assert res_ok["ok"], res_ok["issues"]

    old_mod = tmp_path / "i18n_api3"
    old_mod.mkdir()
    (old_mod / "script.json").write_text(
        json.dumps({"name": "I18nOld", "version": "1.0", "lua_api": 3}),
        encoding="utf-8",
    )
    (old_mod / "main.lua").write_text(
        'local lang = bsx.i18n.language()\n'
        'bsx.on("language_changed", function() bsx.log(lang) end)\n',
        encoding="utf-8",
    )
    res_old = bsx_lua_tools.check(old_mod, ROOT / "db")
    assert not res_old["ok"]
    assert any("Lua API 4" in i["message"] for i in res_old["issues"])
