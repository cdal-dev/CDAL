"""CDAL Companion's uninstaller asks about the automatic update's Windows task (studio/app/src-tauri/windows/hooks.nsh)."""
import json
import re
from pathlib import Path

REPO = Path(__file__).resolve().parents[2]
TAURI = REPO / "studio" / "app" / "src-tauri"
# The Windows language number of each installer language; English is the default case.
LANGUAGES = {"French": 1036, "German": 1031, "Spanish": 1034, "SimpChinese": 2052, "Japanese": 1041, "Korean": 1042}


def _nsis():
    return json.loads((TAURI / "tauri.conf.json").read_text("utf-8"))["bundle"]["windows"]["nsis"]


def _hooks():
    return TAURI / _nsis()["installerHooks"]


def test_it_deletes_the_task_the_updater_makes():
    script = (REPO / "tools" / "update-data.ps1").read_text("utf-8")
    name = re.search(r'^\$taskName = "([^"]+)"', script, re.M).group(1)
    assert f'!define CDAL_TASK "{name}"' in _hooks().read_text("utf-8-sig")


def test_it_asks_in_every_language_of_the_installer():
    text = _hooks().read_text("utf-8-sig")
    assert set(_nsis()["languages"]) == {"English", *LANGUAGES}
    assert [int(n) for n in re.findall(r"\$\{Case\} (\d+)", text)] == list(LANGUAGES.values())
    assert text.count("StrCpy $R8") == text.count("StrCpy $R9") == len(LANGUAGES) + 1


def test_makensis_reads_its_letters():
    assert _hooks().read_bytes().startswith(b"\xef\xbb\xbf"), "without a byte order mark the texts are garbled"


def test_the_player_zip_has_every_file_players_double_click():
    release = (REPO / ".github" / "workflows" / "release.yml").read_text("utf-8")
    script = (REPO / "tools" / "update-data.ps1").read_text("utf-8")
    for name in ("Update CDAL.cmd", "Keep CDAL updated.cmd", "Uninstall CDAL.cmd"):
        assert (REPO / "tools" / name).is_file()
        assert f'"tools/{name}"' in release, f"release.yml doesn't ship {name}"
        assert f"'{name}'" in script, f"an uninstall leaves {name} behind"
