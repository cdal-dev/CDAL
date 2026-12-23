"""The zips of a new release must pass the updaters that players already have (PF-198)."""
import re
import zipfile
from pathlib import Path

import pytest

from cdal_tools import cli, release_check

ROOT = Path(__file__).resolve().parents[2]
RELEASE = ROOT / ".github" / "workflows" / "release.yml"

BSX_ZIP = ["BSX.asi", "BSX/bsx.ini", "BSX/LICENSE", "BSX/THIRD_PARTY_NOTICES.md", "BSX/Approve BSX scripts.cmd",
           "BSX/bsx-approve.ps1", "BSX/approve-bsx-scripts-linux", "BSX/plugins/BSX.Lua.dll",
           "BSX/plugins/BSX.Overlay.dll", "BSX/plugins/BSX.Overlay.dll.ini", "BSX/licenses/imgui-LICENSE.txt",
           "BSX/scripts/README.txt"]


def test_the_linux_helpers_of_0_10_0_are_refused_by_older_updaters():
    assert release_check.refused(BSX_ZIP, bsx=True) == []
    bad = release_check.refused(["BSX/Approve_BSX_scripts.sh", "BSX\\bsx-approve.py"], bsx=True)
    assert len(bad) == 2 and all("0.8.0 to 0.9.2" in b and "0.10.0" not in b for b in bad)
    assert release_check.refused(["BSX/plugins/New.dll"], bsx=True)
    assert release_check.refused(["cdal.dll", "CDAL/ids.lua", "CDAL/"], bsx=False) == []
    assert release_check.refused(["CDAL/helper.exe", "CDAL/sub/a.txt"], bsx=False)


def test_the_updater_in_the_repository_accepts_what_the_table_accepts():
    """Install-Release's lists changed? Then add them to release_check.UPDATERS when that release ships."""
    ps = (ROOT / "tools" / "update-data.ps1").read_text(encoding="utf-8-sig")
    body = ps[ps.index("function Install-Release"):]
    lists = re.findall(r"-in @\(((?:\"[^\"]*\"(?:, )?)+)\)", body)[:2]
    found = [set(re.findall(r'"([^"]*)"', x)) for x in lists]
    assert found == [release_check._CORE_EXT, release_check._BSX_EXT]
    assert set(re.findall(r'\$n -eq "(BSX[^"]*)"', body[:body.index("$backup = ")])) == release_check._BSX_FILES


def test_command_and_sdk_links(tmp_path, capsys):
    bsx = tmp_path / "CDAL-BSX-v1.zip"
    with zipfile.ZipFile(bsx, "w") as z:
        for n in BSX_ZIP + ["BSX/new.py"]:
            z.writestr(n, "x")
    sdk = tmp_path / "sdk"
    (sdk / "docs").mkdir(parents=True)
    (sdk / "README.md").write_text("[a](docs/a.md#x) [b](missing.md) [c](https://x.y) `[d](nope.md)`\n", encoding="utf-8")
    (sdk / "docs" / "a.md").write_text("[up](../README.md)\n", encoding="utf-8")
    assert cli.main(["release-check", "--bsx", str(bsx), "--sdk", str(sdk)]) == 1
    err = capsys.readouterr().err
    assert "BSX/new.py" in err and "README.md -> missing.md" in err and "nope" not in err and "a.md" not in err
    assert cli.main(["release-check"]) == 2


@pytest.mark.skipif(not RELEASE.is_file(), reason="the clean repository leaves release.yml out")
def test_the_release_workflow_runs_it():
    text = RELEASE.read_text(encoding="utf-8")
    assert "cdal_tools release-check --game" in text
    assert "Copy-Item tools/bsx-approve.py pkg/bsx/BSX/approve-bsx-scripts-linux" in text


def test_a_built_file_with_a_user_folder_is_named_without_the_person(tmp_path, capsys):
    path = "C:\\Users\\" + "Real Person" + "\\src\\cdal.pdb"  # in parts: the SDK holds this test too
    (tmp_path / "a.dll").write_bytes(b"MZ\0" + path.encode() + b"\0")
    (tmp_path / "sub").mkdir()
    (tmp_path / "sub" / "wide.exe").write_bytes(b"MZ\0" + path.encode("utf-16-le"))  # starts at an odd place
    (tmp_path / "ci.dll").write_bytes(rb"C:\Users\runneradmin\.cargo\registry\x.rs")
    (tmp_path / "guide.md").write_text(r"C:\Users\<you>\x and C:\Users\you\x and C:/Users/%USERNAME%/x")
    assert release_check.user_folders(tmp_path) == ["a.dll", "sub/wide.exe"]
    assert release_check.user_folders(tmp_path / "a.dll") == ["a.dll"]
    assert cli.main(["release-check", "--built", str(tmp_path / "ci.dll"), str(tmp_path)]) == 1
    err = capsys.readouterr().err
    assert "a.dll" in err and "Person" not in err


def test_the_release_checks_every_package_folder_and_the_companion():
    text = RELEASE.read_text(encoding="utf-8")
    assert "--built pkg target/release/cdal-companion.exe" in text
