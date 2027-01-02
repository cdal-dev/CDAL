# SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0
import hashlib
import json
import os
import re
from pathlib import Path

import pytest

from cdal_tools import bsx_doctor as doctor
from cdal_tools.cli import main

ROOT = Path(__file__).resolve().parents[2]


@pytest.mark.parametrize("source", [b"game.focused_player()", b"game.player_position()",
                                    b'bsx.on("mount_changed", function() end)',
                                    b'bsx.on("grab_changed", function() end)',
                                    b'bsx.on("quest_changed", function() end)',
                                    b'bsx.on("mission_changed", function() end)',
                                    b'bsx.on("wanted_changed", function() end)',
                                    b"game.missions.active()", b"game.wanted.read()",
                                    b'bsx.on("character_changed", function() end)'])
def test_focused_reads_require_snapshots(source):
    assert "Lua.SnapshotProvider" in doctor.detect_script_capabilities({}, {"main.lua": source})


def test_the_tools_know_every_function_the_host_looks_for():
    """BSX Lua, bsx-approve (the tools for players copy its lists) and Companion say which settings a script needs."""
    host = (ROOT / "bsx/lua/host.cpp").read_text(encoding="utf-8")
    names = {check: set(re.findall(check + r'\("([^"]+)"\)', host)) for check in ("has_pat", "has_read")}
    names["has_pat"].discard("game.companions")  # reading the companions changes nothing
    names["has_read"].discard("bsx.save")        # needs CoSave
    assert len(names["has_pat"]) > 70 and len(names["has_read"]) > 35
    for check, capability in (("has_pat", "Lua.ServerCommands"), ("has_read", "Lua.SnapshotProvider")):
        unknown = [n for n in sorted(names[check])
                   if capability not in doctor.detect_script_capabilities({}, {"main.lua": f"{n}.x() {n}()".encode()})]
        assert not unknown, f"{capability}: add {unknown} to bsx_doctor.py and tools/bsx-approve.py and .ps1"

    scripter = (ROOT / "studio/core/src/scripter.rs").read_text(encoding="utf-8")
    block = re.search(r"let need_snap = (.*?);\n", scripter, re.S)[1]
    known = re.findall(r'contains\("([^"]+)"\)', block)
    check_rs = (ROOT / "studio/core/src/check.rs").read_text(encoding="utf-8")
    for constant in re.findall(r"crate::check::([A-Z_]+)", block):
        values = re.search(rf"const {constant}: [^=]+= \[(.*?)\];", check_rs, re.S)
        known += re.findall(r'"([^"]+)"', values[1])
    unknown = [n for n in sorted(names["has_read"]) if not any(k in f"{n}.x() {n}()" for k in known)]
    assert not unknown, f"add {unknown} to need_snap in scripter.rs"


def install(root):
    (root / "BSX/plugins").mkdir(parents=True)
    (root / "BSX/scripts").mkdir()
    for file in ("BSX.asi", "cdal.dll", "BSX/plugins/BSX.Lua.dll"):
        (root / file).write_bytes(b"fake; never executed")
    return root


def script(root, native=False, changes=False):
    folder = root / "BSX/scripts/hello"
    folder.mkdir()
    (folder / "script.json").write_text(json.dumps({"name": "Hello", "version": "1", "lua_api": 3,
                                                  "native": native, "changes": changes}), encoding="utf-8")
    (folder / "main.lua").write_text("bsx.log('hello')", encoding="utf-8")
    return folder


def test_read_only_install_and_cli(tmp_path, capsys):
    root = install(tmp_path)
    script(root)
    before = {p.relative_to(root): p.read_bytes() for p in root.rglob("*") if p.is_file()}
    assert main(["bsx-doctor", str(root)]) == 0
    assert "0 problem(s). No files changed." in capsys.readouterr().out
    assert before == {p.relative_to(root): p.read_bytes() for p in root.rglob("*") if p.is_file()}


@pytest.mark.parametrize("tier", ["safe", "changes", "native"])
def test_source_limits_each_module_and_entry(tmp_path, tier):
    root = install(tmp_path)
    folder = script(root, native=tier == "native", changes=tier == "changes")
    (folder / "lib/ui").mkdir(parents=True)
    module = folder / "lib/ui/Menu.LUA"
    entry = folder / "main.lua"
    (folder / "data").mkdir()
    (folder / "data/test.lua").write_bytes(b"x" * 262145)
    (folder / "bad-name.lua").write_bytes(b"x" * 262145)
    for path in (module, entry):
        path.write_bytes(b"--\xc3\xa9\r\n".ljust(262144, b" "))
    if tier != "safe":
        digest = doctor.fingerprint(doctor.snapshot(folder))
        (root / "BSX/plugins/BSX.Lua.dll.ini").write_text(
            f"[{tier.title()}]\nhello=1\n[{tier.title()}.SHA256]\nhello={digest}\n")
    report = doctor.diagnose(root)
    assert not report.problems, report.lines
    assert len([line for line in report.lines if "close to" in line]) == 2
    for path in (module, entry):
        path.write_bytes(path.read_bytes() + b"x")
    report = doctor.diagnose(root)
    assert report.problems == 2
    for name in ("main.lua", "lib/ui/Menu.LUA"):
        assert any(name in line and "262145" in line and "262144" in line and "require()" in line for line in report.lines)


def test_layout_missing_and_crash_marker(tmp_path):
    report = doctor.diagnose(tmp_path)
    assert report.problems == 4
    root = install(tmp_path)
    (root / "BSX/loading-plugin.txt").write_text("interrupted")
    (root / "BSX/skipped-plugins.txt").write_text("2\t0\t1-2\tbad.dll\n")
    lines = "\n".join(doctor.diagnose(root).lines)
    assert "the next start skips that plugin" in lines
    assert "BSX/skipped-plugins.txt is present" in lines


def test_ini_nearest_keys_ranges_and_defaults(tmp_path):
    root = install(tmp_path)
    (root / "BSX/bsx.ini").write_text("[bsx]\nDelai=2\nDelai=3\nDelay=-1\nCoSave=1junk\nKeys=0\nbroken\n")
    report = doctor.Report()
    values = doctor.ini(root / "BSX/bsx.ini", report, {"BSX": doctor.CORE}, core=True)
    assert values == {("BSX", "Keys"): "0"}
    assert report.problems == 4
    assert "nearest valid key is [BSX] Delay" in report.lines[0]
    assert "expected integer 0..3600" in report.lines[1]
    assert "expected integer 0..1" in report.lines[2]
    (root / "BSX/bsx.ini").write_bytes("[BSX]\nKeys=0\nEarlySaveLoad=0\nSafeMode=1\n".encode("utf-16"))
    legacy = doctor.Report()
    values = doctor.ini(root / "BSX/bsx.ini", legacy, {"BSX": doctor.CORE}, core=True)
    assert legacy.problems == 0 and values[("BSX", "Keys")] == "0" and values[("BSX", "SafeMode")] == "1"


def test_plugin_and_lua_ini(tmp_path):
    root = install(tmp_path)
    script(root)
    (root / "BSX/plugins/BSX.Lua.dll.ini").write_text("[Lua]\nTimeBudgetMS=1\nMaxScriptMemoryMB=65\n[Native]\nhelo=1\n")
    (root / "BSX/plugins/BSX.Overlay.dll.ini").write_text("[Overlay]\nEnabled=1\nEnabled=true\nToggleKey=F13\nDefaultTab=Mods\nHdrPaperWhiteNits=250\nKeepVisible=1\nPinnedAlpha=65\n")
    (root / "BSX/plugins/Custom.dll.ini").write_text("[Custom]\nValidPrivateKey=42\n")
    report = doctor.diagnose(root)
    text = "\n".join(report.lines)
    assert "nearest valid key is [Lua] TimeBudgetMs" in text
    assert "expected integer 1..64" in text
    assert "nearest valid key is [Native] hello" in text
    assert "expected F1..F12 or Insert" in text
    assert "DefaultTab" not in text
    assert "HdrPaperWhiteNits" not in text
    assert "KeepVisible" not in text
    assert "PinnedAlpha" not in text
    (root / "BSX/plugins/BSX.Overlay.dll.ini").write_text("[Overlay]\nDefaultTab=Bogus\nHdrPaperWhiteNits=9999\nKeepVisible=2\nPinnedAlpha=10\n")
    overlay_text = "\n".join(doctor.diagnose(root).lines)
    assert "expected Mods, Hotkeys, Settings, Status, Tools, Console, Log, All, or 0..6" in overlay_text
    assert "expected integer 80..1000" in overlay_text
    assert "expected integer 0..1" in overlay_text
    assert "expected integer 20..100" in overlay_text
    assert "third-party keys/ranges need the plugin's schema" in text
    assert "ValidPrivateKey" not in text


@pytest.mark.parametrize("extra, expected", [
    ('"need_ids":[]', "nearest valid key is 'needs_ids'"),
    ('"lua_api":11', "integer 1..10"), ('"lua_api":true', "integer 1..10"),
    ('"changes":1', "boolean true or false"), ('"needs_ids":"x"', "128 unique"),
    ('"needs_ids":["x","x"]', "128 unique"), ('"packs":["../x.cdal"]', "safe relative"),
    ('"native":true', "requires lua_api 3"), ('"version":"2"', "duplicate manifest key"),
    ('"uses":["player"]', "uses requires lua_api 4"),
    ('"lua_api":4,"uses":["nope"]', "unknown uses capability"),
    ('"lua_api":4,"uses":["server_stats"]', "server_stats"),
    ('"lua_api":4,"uses":["server_commands"]', "server_commands"),
    ('"needs_plugins":["Core >=x"]', "expected Name"), ('"needs_plugins":["Core","Core >=1"]', "listed twice"),
    ('"optional":["Core"]', "optional requires lua_api 4"), ('"conflicts":["Core"]', "conflicts requires lua_api 4"),
    ('"lua_api":4,"requires":["a/b >=1"]', "without slashes"),
])
def test_manifest_errors(extra, expected):
    with pytest.raises(ValueError, match=expected):
        doctor.manifest(('{"name":"x","version":"1",' + extra + '}').encode())


def test_script_problems_name_both_versions():
    def made(**fields):
        return doctor.manifest(json.dumps({"name": "x", "version": "1", "lua_api": 4, **fields}).encode())
    scripts = {"kit": made(version="1.1"), "odd": made(version="soon"), "app": made(
        requires=["kit >=1.2", "gone", "odd >=1"], optional=["kit >=1.1", "Some Plugin >=9"],
        conflicts=["kit <2", "odd >=3", "gone"])}
    assert doctor.script_problems("app", scripts) == [
        "needs script kit 1.2 or newer, but version 1.1 is installed",
        "needs script gone, which is not installed",
        "needs script odd 1 or newer, but version soon is installed",
        "has a known conflict with kit older than 2, and version 1.1 is installed",
        "has a known conflict with odd 3 or newer, and version soon is installed",
    ]
    assert doctor.script_problems("kit", scripts) == []


def test_uses_expands_ids_and_devmode_ini(tmp_path):
    doc = doctor.manifest(
        b'{"name":"x","version":"1","lua_api":4,"changes":true,"uses":["player","snapshots","bus","server_stats","server_commands"]}'
    )
    doc9 = doctor.manifest(
        b'{"name":"x9","version":"1","lua_api":9,"changes":true,"uses":["camera","hud","blood","physics","server_commands"]}'
    )
    assert doc9["lua_api"] == 9
    expanded = doctor.expanded_needs_ids(doc)
    assert "WorldSystem::sInstance" in expanded
    assert "ClientActorManager::FindActorScope" in expanded
    assert len(expanded) == len(set(expanded))
    root = install(tmp_path)
    script(root)
    (root / "BSX/plugins/BSX.Lua.dll.ini").write_text("[Lua]\nDevMode=1\nSnapshotProvider=1\n")
    assert doctor.diagnose(root).problems == 0


def test_hash_approval_and_data_exclusion(tmp_path):
    root = install(tmp_path)
    folder = script(root, native=True, changes=True)
    files = doctor.snapshot(folder)
    digest = doctor.fingerprint(files)
    # Independent framing, shared test vector with the native diagnostics test.
    fixed = {"main.lua": b"return 1\r\n", "script.json": b"{}"}
    expected = hashlib.sha256(b"BSX changes v1\n" + b"\x08" + b"\0" * 7 + b"main.lua"
        + b"\x0a" + b"\0" * 7 + b"return 1\r\n" + b"\x0b" + b"\0" * 7 + b"script.json"
        + b"\x02" + b"\0" * 7 + b"{}").hexdigest()
    assert doctor.fingerprint(fixed) == expected
    assert expected == "a9577186dcf30c26ab82676777e24b512a6c3d6a5a21b014bd8c51ffbd92964b"
    text = "\n".join(doctor.diagnose(root).lines)
    for tier in ("Native", "Changes"):
        assert f"[{tier}]\nhello=1\n[{tier}.SHA256]\nhello={digest}" in text
    (root / "BSX/plugins/BSX.Lua.dll.ini").write_text("\n".join(
        f"[{tier}]\nhello=1\n[{tier}.SHA256]\nhello={digest}" for tier in ("Native", "Changes")))
    assert doctor.diagnose(root).problems == 0
    (folder / "data").mkdir()
    (folder / "data/saved.txt").write_text("mutable")
    assert doctor.fingerprint(doctor.snapshot(folder)) == digest
    # The player's settings are not part of the approval either.
    (folder / "Settings.ini").write_text("[Hello]\nFrameEvery=10\n")
    assert doctor.fingerprint(doctor.snapshot(folder)) == digest
    (folder / "main.lua").write_text("new code")
    assert doctor.diagnose(root).problems == 2


def test_hardlinks_refused(tmp_path):
    root = install(tmp_path)
    folder = script(root, native=True)
    os.link(folder / "main.lua", folder / "linked.lua")
    report = doctor.diagnose(root)
    assert "one hard link" in "\n".join(report.lines)
    assert not any("static SHA-256:" in line for line in report.lines)


def test_snapshot_size_limit(tmp_path):
    folder = script(install(tmp_path), native=True)
    (folder / "big.dat").write_bytes(b"x" * (8 * 1024 * 1024))
    with pytest.raises(ValueError, match="at most"):
        doctor.snapshot(folder)


def test_set_ini_values_keeps_other_lines():
    text = "; mine\n[Lua]\nHotReload=0\n[Native]\nother=1\n"
    out = doctor.set_ini_values(text, {("native", "hello"): "1", ("Native.SHA256", "hello"): "ab", ("lua", "HotReload"): "1"})
    assert out == "; mine\n[Lua]\nHotReload=1\n[Native]\nother=1\nhello=1\n\n[Native.SHA256]\nhello=ab\n"
    assert doctor.set_ini_values(out, {("native.sha256", "hello"): "cd"}).endswith("[Native.SHA256]\nhello=cd\n")
    # Approval keys are folder names and case sensitive: another spelling is a new key.
    assert doctor.set_ini_values(out, {("Native.SHA256", "HELLO"): "cd"}).endswith("hello=ab\nHELLO=cd\n")


def test_approve_writes_lines_the_doctor_accepts(tmp_path, capsys):
    root = install(tmp_path)
    folder = script(root, native=True, changes=True)
    asked = []
    assert doctor.approve(root, ["hello"], ask=lambda q: asked.append(q) or False) == 0
    assert asked and not (root / "BSX/plugins/BSX.Lua.dll.ini").exists()
    assert main(["bsx-approve", str(root), "--all", "--yes"]) == 0
    out = capsys.readouterr().out
    assert "Native tier" in out and "SHA-256" in out
    assert doctor.diagnose(root).problems == 0
    (folder / "settings.ini").write_text("[Hello]\nFrameEvery=5\n")
    assert doctor.diagnose(root).problems == 0
    (folder / "main.lua").write_text("bsx.log('changed')")
    assert doctor.diagnose(root).problems == 2
    assert doctor.approve(root, ["hello"]) == 1 and doctor.diagnose(root).problems == 0
    ini = (root / "BSX/plugins/BSX.Lua.dll.ini").read_text()
    assert ini.count("[Native.SHA256]") == 1 and ini.count("hello=") == 4


def test_utf16_lua_ini_is_flagged_and_approve_saves_it_as_utf8(tmp_path, capsys):
    # BSX reads plugin INIs as UTF-8 only; only bsx.ini may be UTF-16
    root = install(tmp_path)
    script(root, changes=True)
    path = root / "BSX/plugins/BSX.Lua.dll.ini"
    path.write_bytes("; kept\r\n[Lua]\r\nHotReload=1\r\n".encode("utf-16"))
    assert any("UTF-16, but BSX reads plugin INIs as UTF-8 only" in line for line in doctor.diagnose(root).lines)
    assert doctor.approve(root, ["hello"]) == 1
    data = path.read_bytes()
    assert not data.startswith(b"\xff\xfe") and b"; kept" in data and b"HotReload=1" in data
    assert doctor.diagnose(root).problems == 0
    # approved, but in UTF-16: the game can't read that approval, so the script is approved again, in UTF-8
    path.write_bytes(data.decode("utf-8").encode("utf-16"))
    assert doctor.approve(root, ["hello"]) == 1 and not path.read_bytes().startswith(b"\xff\xfe")
    assert doctor.diagnose(root).problems == 0


def test_tweaks_json_integer_gameplay_keys_validated(tmp_path):
    root = install(tmp_path)
    pack = root / "BSX/scripts/pack_test"
    pack.mkdir()
    (pack / "script.json").write_text(json.dumps({
        "name": "PackTest", "version": "1", "lua_api": 8, "changes": True, "data_only": True,
    }), encoding="utf-8")
    (pack / "tweaks.json").write_text(json.dumps({
        "schema_version": 5,
        "gameplay": {"gather_multiplier": 1.25},
    }), encoding="utf-8")
    assert doctor.approve(root, ["pack_test"]) == 1
    rep = doctor.diagnose(root)
    assert any("gameplay 'gather_multiplier' requires an integer" in line for line in rep.lines)
    (pack / "tweaks.json").write_text(json.dumps({
        "schema_version": 5,
        "gameplay": {"gather_multiplier": 2},
    }), encoding="utf-8")
    assert doctor.approve(root, ["pack_test"]) == 1
    assert doctor.diagnose(root).problems == 0


def test_approve_detects_and_enables_capabilities_across_inis(tmp_path):
    root = install(tmp_path)
    (root / "BSX/plugins/BSX.Overlay.dll").write_bytes(b"fake overlay")
    (root / "BSX/bsx.ini").write_text("; keep comment\n[BSX]\nDelay=10\ncosave=0\n", encoding="utf-8")
    (root / "BSX/plugins/BSX.Overlay.dll.ini").write_text("[Overlay]\nEnabled=0\nToggleKey=F10\n", encoding="utf-8")
    (root / "BSX/plugins/BSX.Lua.dll.ini").write_text("[Lua]\nSnapshotProvider=0\n", encoding="utf-8")

    mod = root / "BSX/scripts/full_kit"
    mod.mkdir()
    (mod / "script.json").write_text(json.dumps({
        "name": "FullKit", "version": "1.0", "lua_api": 8, "changes": True,
        "uses": ["ui", "snapshots", "server_commands"],
    }), encoding="utf-8")
    (mod / "main.lua").write_text(
        "local p = bsx.ui.panel('X')\nbsx.save.set('k', 1)\nbsx.on('gamepad', function() end)\ngame.combat.set_attack_speed_scale(1.2)\n",
        encoding="utf-8",
    )

    # Declining script approval does not prompt for or enable capabilities for that script.
    prompts = []
    assert doctor.approve(root, ["*"], ask=lambda q: prompts.append(q) or False) == 0
    assert len(prompts) == 1
    assert "ServerCommands=1" not in (root / "BSX/plugins/BSX.Lua.dll.ini").read_text(encoding="utf-8")

    # Accepting approves the script AND enables all 5 required INI flags across all 3 INI files.
    assert doctor.approve(root, ["*"]) == 1
    lua_ini = (root / "BSX/plugins/BSX.Lua.dll.ini").read_text(encoding="utf-8")
    ov_ini = (root / "BSX/plugins/BSX.Overlay.dll.ini").read_text(encoding="utf-8")
    core_ini = (root / "BSX/bsx.ini").read_text(encoding="utf-8")
    assert "ServerCommands=1" in lua_ini and "SnapshotProvider=1" in lua_ini
    assert "Enabled=1" in ov_ini and "ToggleKey=F10" in ov_ini
    assert "; keep comment" in core_ini and "Delay=10" in core_ini
    assert "cosave=1" in core_ini and "Gamepad=1" in core_ini
    assert doctor.diagnose(root).problems == 0


def test_language_setting_in_core_and_overlay_inis(tmp_path):
    root = install(tmp_path)
    (root / "BSX/bsx.ini").write_text("[BSX]\nLanguage=auto\n", encoding="utf-8")
    (root / "BSX/plugins/BSX.Overlay.dll.ini").write_text("[Overlay]\nEnabled=0\nLanguage=spa-es\n", encoding="utf-8")
    assert doctor.diagnose(root).problems == 0

    (root / "BSX/bsx.ini").write_text("[BSX]\nLanguage=JPN ; Japanese\n", encoding="utf-8")
    assert doctor.diagnose(root).problems == 0

    (root / "BSX/bsx.ini").write_bytes("[BSX]\nLanguage=ARA\n".encode("utf-16"))
    assert doctor.diagnose(root).problems == 0

    (root / "BSX/bsx.ini").write_text("[BSX]\nLanguage=NotALang\n", encoding="utf-8")
    (root / "BSX/plugins/BSX.Overlay.dll.ini").write_text("[Overlay]\nLanguage=BadLang\n", encoding="utf-8")
    report = doctor.diagnose(root)
    text = "\n".join(report.lines)
    assert report.problems == 2
    assert "[BSX] Language: expected auto or a game language code" in text
    assert "[Overlay] Language: expected auto or a game language code" in text


def test_large_strings_only_tweaks_pack_does_not_require_server_commands(tmp_path):
    root = install(tmp_path)
    (root / "BSX/plugins/BSX.Lua.dll.ini").write_text("[Lua]\nServerCommands=0\n", encoding="utf-8")
    pack = root / "BSX/scripts/text_pack"
    pack.mkdir()
    (pack / "script.json").write_text(json.dumps({
        "name": "TextPack", "version": "1.0", "lua_api": 9, "changes": True, "data_only": True,
    }), encoding="utf-8")
    entries = {str(100000 + i): ("Localized item override text payload " * 3) + str(i) for i in range(700)}
    raw = json.dumps({"schema_version": 7, "strings": {"ENG": {"7": entries}}})
    assert len(raw.encode("utf-8")) > 65536
    (pack / "tweaks.json").write_text(raw, encoding="utf-8")

    assert doctor.approve(root, ["text_pack"]) == 1
    lua_ini = (root / "BSX/plugins/BSX.Lua.dll.ini").read_text(encoding="utf-8")
    assert "ServerCommands=0" in lua_ini
    assert "ServerCommands=1" not in lua_ini
    assert doctor.diagnose(root).problems == 0


@pytest.mark.parametrize("ini_line", [
    "Backend=auto", "Backend=Detached", "Backend=DX12", "Backend=ReShade",
    "Theme=crimson", "Theme=Slate", "Theme=HIGH_CONTRAST", "Theme=obsidian_gold", "Theme=OBSIDIAN_GOLD",
    "DefaultTab=Hotkeys", "DefaultTab=Settings", "DefaultTab=6",
    "UiScale=auto", "UiScale=AUTO", "UiScale=85", "UiScale=125", "UiScale=175",
    "OverlayAlpha=50", "OverlayAlpha=96", "OverlayAlpha=100",
    "ShowDevTabs=0", "ShowDevTabs=1",
])
def test_overlay_new_keys_valid(tmp_path, ini_line):
    root = install(tmp_path)
    (root / "BSX/plugins/BSX.Overlay.dll.ini").write_text(f"[Overlay]\nEnabled=0\n{ini_line}\n", encoding="utf-8")
    assert doctor.diagnose(root).problems == 0


def test_overlay_new_keys_invalid(tmp_path):
    root = install(tmp_path)
    (root / "BSX/plugins/BSX.Overlay.dll.ini").write_text(
        "[Overlay]\nBackend=vulkan\nTheme=neon\nUiScale=70\nOverlayAlpha=40\nShowDevTabs=2\n",
        encoding="utf-8",
    )
    report = doctor.diagnose(root)
    text = "\n".join(report.lines)
    assert report.problems == 5
    assert "[Overlay] Backend: expected auto, detached, dx12, or reshade" in text
    assert "[Overlay] Theme: expected crimson, slate, high_contrast, or obsidian_gold" in text
    assert "[Overlay] UiScale: expected auto or integer 85..175" in text
    assert "[Overlay] OverlayAlpha: expected integer 50..100" in text
    assert "[Overlay] ShowDevTabs: expected integer 0..1" in text

    (root / "BSX/plugins/BSX.Overlay.dll.ini").write_text(
        "[Overlay]\nUiScale=200\nOverlayAlpha=101\nShowDevTabs=-1\n",
        encoding="utf-8",
    )
    report2 = doctor.diagnose(root)
    text2 = "\n".join(report2.lines)
    assert report2.problems == 3
    assert "[Overlay] UiScale: expected auto or integer 85..175" in text2
    assert "[Overlay] OverlayAlpha: expected integer 50..100" in text2
    assert "[Overlay] ShowDevTabs: expected integer 0..1" in text2
