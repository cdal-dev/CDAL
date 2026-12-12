"""Two synthetic builds exercise the real patch CLI, without Steam, GitHub or external writes."""
import json
import subprocess
from unittest.mock import Mock

import pytest

from cdal_tools import cli, fixture, patch_day as pd, pe

OLD = "1.0.0.1"
NEW = "1.0.0.2"


def replay(tmp_path, monkeypatch, *, known=False, lose=False):
    monkeypatch.setenv("CDAL_PYTHON_ONLY", "1")
    wt = tmp_path / "candidate"
    state = tmp_path / "state"
    db = wt / "db"
    fixture.write_source_db(db)
    # Keep one unique function. The rest of the resolver fixture tests collisions deliberately.
    symbols = db / "symbols/test.json"
    doc = json.loads(symbols.read_text())
    doc["symbols"] = [s for s in doc["symbols"] if s["id"] == 4]
    symbols.write_text(json.dumps(doc))
    lock = db / "ids.lock.json"
    lock.write_text(json.dumps({"ids": {"4": json.loads(lock.read_text())["ids"]["4"]}}))
    examples = wt / "bsx/lua/examples/test"
    examples.mkdir(parents=True)
    (examples / "script.json").write_text('{"name":"fixture"}')
    (wt / "logs").mkdir()
    game = tmp_path / "game"
    (game / "bin64").mkdir(parents=True)
    exe = game / "bin64" / pd.EXE_NAME
    exe.write_bytes(fixture.build_image())
    original = bytearray(exe.read_bytes())
    original[0x88] ^= 1  # change only the timestamp
    dumps = tmp_path / "dumps"
    dumps.mkdir()
    previous = dumps / f"{OLD}.exe"
    previous.write_bytes(original)
    assert cli.main(["--db", str(db), "resolve", str(previous), "--build", OLD, "--no-hooked"]) == 0
    dump = tmp_path / "diff.cddump"
    changed = bytearray(exe.read_bytes())
    if lose:
        changed[fixture.TEXT_RVA:fixture.TEXT_RVA + 4096] = bytes(4096)
    else:
        changed[fixture.TEXT_RVA + 8] ^= 1
    dump.write_bytes(original if known else changed)
    assert (pe.fingerprint(exe) == pe.fingerprint(dump)) is not known
    monkeypatch.setattr(pd, "exe_version", lambda _: NEW)
    monkeypatch.setattr(pd, "steam_build_id", lambda _: "1")
    monkeypatch.setattr(pd.Game, "find", staticmethod(lambda: None))
    run = pd.Run(pd.Options(repo=tmp_path, game_dir=str(game), state_dir=state, temp=tmp_path,
                            no_progress_window=True, no_pull_request=True))
    run.wt, run.logs = wt, wt / "logs"
    run.git = Mock(side_effect=lambda *a, **k: subprocess.CompletedProcess(a, 2 if a[0] == "ls-remote"
                                   or "--verify" in a else 0, stdout="a" * 40, stderr=""))
    for name in ("make_worktree", "remove_worktree", "archive_worktree", "close_issue", "update_packs",
                 "publish_status", "dumper"):
        setattr(run, name, Mock())
    run.gh = Mock(side_effect=AssertionError("unexpected network call"))
    run.check_game = Mock(return_value=dict(verified=True, failed=None, dump=dump, header_match=not known,
                                            line="The values come from a dump of the running game."))
    calls = []

    def offline(*args, **kw):
        calls.append(args)
        if args[0] == "lua-bytes":
            assert examples in args
            (run.logs / "lua-bytes.log").touch()
            return 0
        if args[0] in ("gen", "validate"):
            assert args[args.index("--include")+1] == wt / "include/cdal"
        return cli.main(["--db", str(db), *map(str, args)])

    run.cdal = offline
    return run, calls


@pytest.mark.parametrize("lose", [False, True])
def test_new_header_match_resolves_dump_and_audits_both_images(tmp_path, monkeypatch, lose):
    run, calls = replay(tmp_path, monkeypatch, lose=lose)
    assert run.main() == 0
    assert run.result["state"] == "committed"
    assert run.result["verification_seconds"] >= 0
    assert {"first_audit", "suggestions", "second_audit"} <= {row["phase"] for row in run.result["timings"]}
    assert len([a for a in calls if a[0] == "resolve"]) == 3
    assert (run.wt / "patch-analysis.json").is_file()
    assert not run.close_issue.called
    report = (run.dumps / f"report-{NEW}.md").read_text(encoding="utf-8")
    assert ("disk result was kept" in report) is lose
    assert (run.wt / "include/cdal/ids.hpp").exists()
    assert not (tmp_path / "include").exists()


def test_known_dump_stops_before_second_resolve(tmp_path, monkeypatch):
    run, calls = replay(tmp_path, monkeypatch, known=True)
    assert run.main() == 0
    assert not run.close_issue.called
    assert "in-memory fingerprint" in (run.state / "patch-day-result.json").read_text()
    assert not any(a[0] == "patch-analyze" for a in calls)


@pytest.mark.parametrize("failure", ["previous", "patch-analyze"])
def test_failed_analysis_does_not_commit_or_update_packs(tmp_path, monkeypatch, failure):
    run, calls = replay(tmp_path, monkeypatch)
    execute = run.cdal
    fails = []

    def fail(*args, **kw):
        if kw.get("log") == failure or args[0] == failure:
            fails.append(args)
            return 1
        return execute(*args, **kw)

    run.cdal = fail
    assert run.main() == 1
    assert len(fails) == (2 if failure == "previous" else 1)
    assert not run.update_packs.called and run.archive_worktree.called
    assert not any(a[0] == "gen" for a in calls)
    result = json.loads((run.state / "patch-day-result.json").read_text())
    assert result["quarantined"] is None and result["repaired"] is None


def test_rehearsal_does_not_update_registered_packs(tmp_path, monkeypatch):
    run, calls = replay(tmp_path, monkeypatch)
    run.o.rehearse = True
    assert run.main() == 0 and run.result["state"] == "rehearsed"
    assert not run.update_packs.called and not run.check_game.called
    assert any(a[0] == "patch-analyze" for a in calls)


def test_missing_previous_coverage_is_not_complete():
    report = {"compared": True, "second_opinion": True, "signature_coverage": {"lost_backup": None, "lost_proof": None}}
    analysis = {"first_audit": report, "build": NEW, "previous_build": OLD, "wrote_build": True}
    assert pd.wave1_blockers(analysis, 100, 100, True, None, True)
    with pytest.raises(pd.Failure, match="Incomplete patch analysis"):
        pd.require_complete_analysis(analysis, NEW, OLD)
