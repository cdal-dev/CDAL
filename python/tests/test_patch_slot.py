"""The watcher, Command Center and its other game jobs must serialize work on bin64."""
import os
import subprocess

import pytest

from cdal_tools import patch_day as pd


@pytest.fixture
def slot(tmp_path, monkeypatch):
    monkeypatch.delenv("CDAL_GAME_SLOT_FILE", raising=False)
    monkeypatch.delenv("CDAL_COMMAND_CENTER_JOB", raising=False)
    monkeypatch.setenv("APPDATA", str(tmp_path))
    return tmp_path / ".work" / "GAME-SLOT.txt"


def test_game_slot_and_recovery(slot, tmp_path):
    with pd.game_slot(tmp_path):
        assert "patch day" in slot.read_text()
        with pytest.raises(pd.Stop) as busy:
            with pd.game_slot(tmp_path):
                pytest.fail("another patch must wait")
        assert busy.value.code == pd.EXIT_BUSY
        slot.write_text("someone else's claim")
    assert slot.read_text() == "someone else's claim"
    with pytest.raises(pd.Stop):
        with pd.game_slot(tmp_path):
            pytest.fail("a manual test occupies this slot")
    slot.write_text("interrupted app update [CDAL lease]")
    with pytest.raises(ValueError):
        with pd.game_slot(tmp_path):
            raise ValueError("failed game check")
    assert not slot.exists()


def test_custom_slot_and_borrowed_command_center_job(tmp_path, slot, monkeypatch):
    custom = tmp_path / "custom slot.txt"
    cfg = tmp_path / "CDAL Command Center" / "agent.toml"
    cfg.parent.mkdir()
    cfg.write_text(f"[game]\nslot_file = '{custom}'\n", encoding="utf-8")
    assert pd.game_slot_file(tmp_path) == custom
    monkeypatch.setenv("CDAL_GAME_SLOT_FILE", str(slot))
    slot.parent.mkdir()
    claim = "CDAL Command Center: Run patch day (job x), since 2026-11-02 01:00 UTC [CDAL lease]"
    slot.write_text(claim)
    lock = pd.Lock(slot.with_name(slot.name + ".lock"))
    assert lock.acquire(claim)
    try:
        monkeypatch.setenv("CDAL_COMMAND_CENTER_JOB", "y")
        with pytest.raises(pd.Stop):
            with pd.game_slot(tmp_path):
                pytest.fail("wrong job")
        monkeypatch.setenv("CDAL_COMMAND_CENTER_JOB", "x")
        with pd.game_slot(tmp_path):
            assert slot.read_text() == claim
        assert slot.read_text() == claim
    finally:
        lock.release()


@pytest.mark.skipif(os.name != "nt", reason="Windows game jobs")
def test_powershell_game_jobs_respect_the_python_lease(slot, tmp_path, monkeypatch):
    monkeypatch.setenv("CDAL_GAME_SLOT_FILE", str(slot))
    script = """
        $ErrorActionPreference = 'Stop'
        . ./tools/game-slot.ps1
        $claim = Enter-CdalGameSlot $env:CDAL_GAME_SLOT_FILE "fixture"
        if (-not $claim) { exit 4 }
        try {
            if (Enter-CdalGameSlot $env:CDAL_GAME_SLOT_FILE "another") { throw "overlap" }
        } finally { Exit-CdalGameSlot $claim }
        exit 0
    """

    def ps():
        return subprocess.run(["powershell.exe", "-NoProfile", "-NonInteractive", "-ExecutionPolicy", "Bypass",
                               "-Command", script], cwd=pd.REPO, timeout=15).returncode

    with pd.game_slot(tmp_path):
        assert ps() == 4
    assert ps() == 0
    assert not slot.exists()
