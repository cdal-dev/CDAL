"""`cdal mod-check` and the GitHub action around it (.github/actions/mod-check, docs/guides/MOD_CHECK.md)."""
from __future__ import annotations

import json
import os
import re
import shutil
import subprocess
import sys
from pathlib import Path

import pytest

from cdal_tools import cli, mod_check, mods, sourcedb

REPO = Path(__file__).resolve().parents[2]
ACTION = REPO / ".github" / "actions" / "mod-check" / "action.yml"
GUIDE = REPO / "docs" / "guides" / "MOD_CHECK.md"


@pytest.fixture(scope="module")
def db():
    return sourcedb.load(REPO / "db")


@pytest.fixture(scope="module")
def newest(db):
    return mod_check.newest_build(db)


@pytest.fixture(scope="module")
def good_ids(db, newest):
    """Two function IDs with a value on the newest build, as (name, C++ constant)."""
    found = [s for s in db.symbols if not s.retired and s.kind == "function" and s.id in newest.values
             and re.fullmatch(r"[A-Z]\w+::[A-Z]\w+", s.name)]
    return [(s.name, f"cdal::ids::{s.name}") for s in found[:2]]


def write_mod(folder: Path, *constants: str, extra: str = "") -> Path:
    folder.mkdir(parents=True, exist_ok=True)
    (folder / "mod.cpp").write_text("// Half damage\nbool a() { return cdal::require({" + ", ".join(constants)
                                    + "}); }\n" + extra, encoding="utf-8")
    return folder


def write_pack(folder: Path, found: dict[str, list[int]], *, signed=(1, 2), build_numbers=None) -> Path:
    """A site pack with two sites. `found`: the sites (by id) with an address, per build name."""
    (folder / "db" / "symbols").mkdir(parents=True)
    (folder / "db" / "builds").mkdir()
    sites = {1: "Player::Heal", 2: "Player::Hurt"}
    ref = {"build": "1.0.0.100", "pe_timestamp": "0x1", "size_of_image": "0x9000"}
    (folder / "pack.json").write_text(json.dumps({
        "pack": 1, "name": "my-mod", "reference": ref,
        "sites": [{"name": n, "rva": hex(0x1000 * i), "kind": "function"} for i, n in sites.items()]}), encoding="utf-8")
    (folder / "db" / "ids.lock.json").write_text(json.dumps(
        {"ids": {str(i): {"name": n, "kind": "function"} for i, n in sites.items()}}), encoding="utf-8")
    (folder / "db" / "symbols" / "pack.json").write_text(json.dumps({"pack": "my-mod", "symbols": [
        {"id": i, "name": n, "kind": "function", "signatures": [
            {"pattern": f"48 8B C4 48 89 58 08 48 89 70 {i:02X} 57 48 83 EC 20", "resolve": []}] if i in signed else []}
        for i, n in sites.items()]}), encoding="utf-8")
    for name, ids in found.items():
        ts, size = (build_numbers or {}).get(name, (1, 0x9000))
        (folder / "db" / "builds" / f"{name}.json").write_text(json.dumps(
            {"build": name, "pe_timestamp": hex(ts), "size_of_image": hex(size),
             "values": {str(i): {"value": hex(0x1000 * i), "status": "verified"} for i in ids}}), encoding="utf-8")
    return folder


def by_check(res, check):
    return [(f.level, f.title) for f in res.findings if f.check == check]


# ---------------------------------------------------------------- one exact game build (PF-172)

@pytest.mark.parametrize("line", [
    'if (std::string(cdal_build_name()) == "1.0.0.3850") f();',
    'if (cdal::build() != "1.0.0.4014") return;',
    'const bool newer = "1.0.0.4014" == cdal::build();',
    'if (cdal::build() == std::string_view{"1.0.0.3850"}) f();',
    'if (!strcmp(cdal_build_name(), "1.0.0.3850")) f();',
    'if (std::strcmp("1.0.0.3850", cdal_build_name()) == 0) f();',
    'if (cdal::build().compare("1.0.0.3850") == 0) f();',
])
def test_a_comparison_with_one_build_is_found(tmp_path, line):
    write_mod(tmp_path, extra=f"void g() {{\n  {line}\n}}\n")
    assert mod_check.build_compares(tmp_path) == ["mod.cpp:4"]


@pytest.mark.parametrize("line", [
    'log("CDAL %s", cdal::build().c_str());',
    '// if (cdal::build() == "1.0.0.3850") f();',
    '/* cdal::build()\n == "1.0.0.3850" */',
    'const char* tested = "1.0.0.3850";',
    'if (version == "1.0.0.3") f();',
    'log("see https://example.com // == 1.0.0.3850");',
    '#if 0\nif (cdal::build() == "1.0.0.3850") f();\n#endif',
])
def test_other_mentions_of_a_build_are_fine(tmp_path, line):
    write_mod(tmp_path, extra=f"{line}\n")
    assert mod_check.build_compares(tmp_path) == []


def test_tests_and_bundled_code_may_name_a_build(tmp_path):
    for d in ("tests", "external"):
        write_mod(tmp_path / d, extra='bool b = cdal::build() == "1.0.0.3850";\n')
    assert mod_check.build_compares(tmp_path) == []


def test_a_lua_script_is_read_too(tmp_path):
    (tmp_path / "script.json").write_text("{}", encoding="utf-8")
    (tmp_path / "main.lua").write_text('-- if b == "1.0.0.3850" then\n--[[ b ~= "1.0.0.3850"\n]]\n'
                                       'if cdal.build() ~= "1.0.0.4014" then return end\n', encoding="utf-8")
    assert mod_check.build_compares(tmp_path) == ["main.lua:4"]


# ---------------------------------------------------------------- site packs (PF-173)

def pack_findings(tmp_path, newest, **kw):
    res = mod_check.Result()
    write_pack(tmp_path / "pack", **kw)
    assert mod_check.find_packs(tmp_path) == [tmp_path / "pack"]  # not the tool's own db/symbols/pack.json
    return res, mod_check.check_packs(res, tmp_path, mod_check.find_packs(tmp_path), newest)


def test_a_pack_found_on_the_newest_build_is_clean_whatever_it_calls_that_build(tmp_path, newest):
    res, numbers = pack_findings(tmp_path, newest, found={"exe-new": [1, 2]},
                                 build_numbers={"exe-new": (newest.pe_timestamp, newest.size_of_image)})
    assert not res.findings and numbers == {"sites": 2, "signed": 2}


@pytest.mark.parametrize("found,title", [([], "fails completely"), ([1], "1 of 2 addresses not found")])
def test_a_pack_that_failed_on_the_newest_build_is_named(tmp_path, newest, found, title):
    res, _ = pack_findings(tmp_path, newest, found={newest.build: found},
                           build_numbers={newest.build: (newest.pe_timestamp, newest.size_of_image)})
    (level, text), = by_check(res, "pack")
    assert level == "warning" and title in text and newest.build in text
    assert res.findings[0].at == ["pack/pack.json"]


def test_a_pack_nobody_ran_on_the_newest_build_is_named(tmp_path, newest):
    res, _ = pack_findings(tmp_path, newest, found={"1.0.0.100": [1, 2]})
    assert by_check(res, "pack") == [("warning", f"Site pack my-mod has not been checked on {newest.build}")]


def test_a_pack_with_a_site_without_a_pattern(tmp_path, newest):
    res, numbers = pack_findings(tmp_path, newest, found={}, signed=(1,))
    assert ("warning", "Site pack my-mod: 1 address without a pattern") in by_check(res, "pack")
    assert numbers == {"sites": 2, "signed": 1}


def test_an_unsigned_and_a_broken_pack_are_errors(tmp_path, newest):
    write_pack(tmp_path / "a", {})
    shutil.rmtree(tmp_path / "a" / "db")
    write_pack(tmp_path / "b", {})
    text = (tmp_path / "b" / "pack.json").read_text(encoding="utf-8")
    (tmp_path / "b" / "pack.json").write_text(text[:-1], encoding="utf-8")
    write_pack(tmp_path / "c", {})
    (tmp_path / "c" / "pack.json").write_text(text.replace('"function"', '"thing"', 1), encoding="utf-8")
    (tmp_path / "d").mkdir()
    (tmp_path / "d" / "pack.json").write_text('{"pack_format": 34}', encoding="utf-8")  # another program's
    res = mod_check.Result()
    assert mod_check.check_packs(res, tmp_path, mod_check.find_packs(tmp_path), newest) is None
    assert by_check(res, "pack") == [("error", "Site pack my-mod is not signed"),
                                     ("error", "pack.json is not a valid site pack"),
                                     ("error", "pack.json is not a valid site pack")]
    assert "kind must be one of" in res.findings[2].text


# ---------------------------------------------------------------- the enrollment

@pytest.fixture
def enrolled(monkeypatch, tmp_path):
    folder = tmp_path / "db-mods"
    folder.mkdir()
    monkeypatch.setattr(mods, "mods_dir", lambda db: folder)

    def write(*ids, **extra):
        (folder / "my-mod.json").write_text(json.dumps(
            {"name": "My Mod", "author": "me", **extra, "features": [{"name": "Half damage", "ids": list(ids)}]}),
            encoding="utf-8")
    return write


def test_an_enrollment_that_matches_is_quiet(tmp_path, db, good_ids, enrolled):
    enrolled(good_ids[0][0])
    res = mod_check.check(db, write_mod(tmp_path / "src", good_ids[0][1]), enrolled="my-mod")
    assert by_check(res, "enrollment") == [] and not res.failed("warning")


def test_an_enrollment_that_fell_behind_the_source(tmp_path, db, good_ids, enrolled):
    enrolled(good_ids[0][0])
    res = mod_check.check(db, write_mod(tmp_path / "src", good_ids[1][1]), enrolled="my-mod")
    texts = [f.text for f in res.findings if f.check == "enrollment"]
    assert [t for t in texts if good_ids[1][0] in t] and [t for t in texts if good_ids[0][0] in t]
    assert not res.failed() and res.failed("warning") and not res.failed("never")


def test_an_enrollment_with_old_pack_numbers(tmp_path, db, good_ids, enrolled):
    source = write_mod(tmp_path / "src", good_ids[0][1])
    write_pack(source / "pack", {})
    enrolled(good_ids[0][0], pack={"sites": 5, "signed": 5})
    res = mod_check.check(db, source, enrolled="my-mod")
    assert by_check(res, "enrollment") == [("warning", "The enrollment has other numbers for the site pack")]


@pytest.mark.parametrize("key", ["nobody", "../mods/my-mod", "My Mod"])
def test_a_wrong_key_fails(tmp_path, db, good_ids, enrolled, key):
    enrolled(good_ids[0][0])
    res = mod_check.check(db, write_mod(tmp_path / "src", good_ids[0][1]), enrolled=key)
    assert ("error", "No enrolled mod has this key") in by_check(res, "enrollment") and res.failed()


def test_a_feature_that_is_off_shows_without_an_enrollment(tmp_path, db, newest):
    from cdal_tools.sourcedb import adapters_of
    gone = next(s for s in db.symbols if not s.retired and s.kind == "function" and s.id not in newest.values
                and s.id not in adapters_of(newest) and re.fullmatch(r"[A-Z]\w+::[A-Z]\w+", s.name))
    res = mod_check.check(db, write_mod(tmp_path / "src", f"cdal::ids::{gone.name}"))
    assert ("warning", f"1 of 1 feature off on {newest.build}") in by_check(res, "enrollment")


# ---------------------------------------------------------------- the command and what GitHub gets

def fake_studio(tmp_path: Path, body: str) -> str:
    script = tmp_path / "studio.py"
    script.write_text(body, encoding="utf-8")
    exe = tmp_path / ("studio.cmd" if os.name == "nt" else "studio")
    exe.write_text(f'@"{sys.executable}" "{script}" %*\n' if os.name == "nt"
                   else f'#!/bin/sh\nexec "{sys.executable}" "{script}" "$@"\n', encoding="utf-8")
    exe.chmod(0o755)
    return str(exe)


STUDIO = """import json, sys
if sys.argv[1] == "scan":
    print("# CDAL port scan")
else:
    print(json.dumps({"verdict": "partly", "items": [
        {"id": "a", "state": "ok", "title": "Fine", "detail": "x", "at": []},
        {"id": "b", "state": "fail", "title": "Hooks, all: of them", "detail": "100% wrong", "at": ["src/a b.cpp:12", "c.cpp:3"]},
        {"id": "c", "state": "warn", "title": "Look", "detail": "here", "at": ["CMakeLists.txt"]}]}))
"""


def test_studio_results_become_annotations_and_a_summary(tmp_path, good_ids, monkeypatch, capsys):
    source = write_mod(tmp_path / "repo" / "mod", good_ids[0][1])
    summary = tmp_path / "summary.md"
    monkeypatch.setenv("GITHUB_WORKSPACE", str(tmp_path / "repo"))
    monkeypatch.setenv("GITHUB_STEP_SUMMARY", str(summary))
    rc = cli.main(["mod-check", str(source), "--studio", fake_studio(tmp_path, STUDIO), "--github"])
    out = capsys.readouterr().out.splitlines()
    assert rc == 1
    assert ("::error file=mod/src/a b.cpp,line=12,title=CDAL%3A Hooks%2C all%3A of them::100%25 wrong "
            "(1 more place in the run's summary.)") in out
    assert "::warning file=mod/CMakeLists.txt,title=CDAL%3A Look::here" in out
    text = summary.read_text(encoding="utf-8")
    assert "1 error and 1 warning" in text and "`src/a b.cpp:12`" in text and "# CDAL port scan" in text


def test_text_from_the_mod_cannot_give_github_commands(tmp_path, good_ids, monkeypatch, capsys):
    monkeypatch.setenv("GITHUB_WORKSPACE", str(tmp_path))
    monkeypatch.delenv("GITHUB_STEP_SUMMARY", raising=False)
    res = mod_check.Result()
    res.add("error", "port", "t", "a\n::add-mask::x", ["x\n::error::y:1"])
    mod_check.write_github(res, write_mod(tmp_path / "src"))
    out = capsys.readouterr().out
    token = re.match(r"::stop-commands::([0-9a-f]{32})\n", out)[1]
    after = out.split(f"\n::{token}::\n", 1)[1]
    assert [line[:9] for line in after.splitlines() if line] == ["::error f"]


@pytest.mark.parametrize("body", ["import sys; sys.exit(3)", "print('not json')", "print('[]')"])
def test_a_studio_that_fails_is_an_error_not_a_pass(tmp_path, db, good_ids, body):
    res = mod_check.check(db, write_mod(tmp_path / "src", good_ids[0][1]), studio=fake_studio(tmp_path, body))
    assert ("error", "cdal-studio check could not run") in by_check(res, "port")


def test_a_folder_without_source_is_an_error(tmp_path, capsys):
    assert cli.main(["mod-check", str(tmp_path)]) == 1
    assert "No source to check" in capsys.readouterr().out
    assert cli.main(["mod-check", str(tmp_path / "missing")]) == 2


def test_a_signed_pack_in_the_repository_is_not_a_leftover_address(tmp_path, db):
    from cdal_tools import port_scan
    write_mod(tmp_path)
    write_pack(tmp_path / "pack", {"1.0.0.100": [1, 2]})
    assert not port_scan.scan(db, tmp_path).patterns
    assert port_scan.scan(db, tmp_path / "pack" / "db" / "symbols" / "pack.json").patterns  # named on purpose


def test_json_and_the_example_mod(capsys):
    assert cli.main(["mod-check", str(REPO / "examples" / "hello_cdal"), "--json"]) == 0
    doc = json.loads(capsys.readouterr().out)
    assert doc["errors"] == 0 and doc["build"] and {f["level"] for f in doc["findings"]} <= {"notice"}


# ---------------------------------------------------------------- the action: other repositories depend on it

def scripts() -> dict[str, str]:
    """{step name: its script}, from the action's own text (the tests need no YAML package)."""
    out = {}
    for step in re.split(r"(?m)^    - name: ", ACTION.read_text(encoding="utf-8"))[1:]:
        name, body = step.split("\n", 1)
        if m := re.search(r"(?m)^      run: \|\n((?:        .*\n|\n)+)", body):
            out[name] = re.sub(r"(?m)^        ", "", m[1])
    return out


def test_the_actions_inputs_and_defaults_stay():
    # A public interface: add an input at the end, never remove or rename one or change its default.
    text = ACTION.read_text(encoding="utf-8")
    inputs = text.split("\ninputs:\n", 1)[1].split("\nruns:\n", 1)[0]
    got = re.findall(r"(?m)^  ([\w-]+):\n    description: .+\n    default: (.*)$", inputs)
    assert got[:4] == [("source", '"."'), ("pack", '""'), ("enrolled", '""'), ("fail-on", "error")]


def test_the_action_never_puts_a_value_into_script_text():
    for name, script in scripts().items():
        assert "${{" not in script, f"{name}: pass the value through env, so it can't become a command"


def test_the_guide_shows_every_input_and_asks_for_read_access_only():
    guide = GUIDE.read_text(encoding="utf-8")
    assert "uses: cdal-dev/CDAL/.github/actions/mod-check@main" in guide
    for name in ("source", "pack", "enrolled", "fail-on"):
        assert f"`{name}`" in guide
    assert "contents: read" in guide and "secrets." not in guide


@pytest.mark.skipif(os.name == "nt" or not shutil.which("bash"), reason="runs the action's scripts as on a Linux runner")
def test_the_actions_scripts_run(tmp_path, good_ids):
    repo, temp = tmp_path / "their repo", tmp_path / "temp"
    write_mod(repo / "my mod", good_ids[0][1], extra='bool b = cdal::build() == "1.0.0.3850";\n')
    (repo / "json.py").write_text("raise SystemExit('ran code from the mod')\n", encoding="utf-8")
    (temp / "cdal-mod-check" / "bin").mkdir(parents=True)
    shutil.copy(fake_studio(tmp_path, STUDIO), temp / "cdal-mod-check" / "bin" / "cdal-studio")
    output, summary = tmp_path / "output", tmp_path / "summary"
    env = {**os.environ, "GITHUB_ACTION_PATH": str(ACTION.parent), "GITHUB_OUTPUT": str(output), "RUNNER_OS": "Linux",
           "GITHUB_WORKSPACE": str(repo), "GITHUB_STEP_SUMMARY": str(summary), "RUNNER_TEMP": str(temp)}
    env.pop("PYTHONPATH", None)

    def run(name, **more):
        return subprocess.run(["bash", "-e", "-c", scripts()[name]], cwd=repo, env={**env, **more},
                              capture_output=True, text=True)

    r = run("Find the CDAL tools")
    assert r.returncode == 0, r.stderr
    values = dict(line.split("=", 1) for line in output.read_text().splitlines())
    assert Path(values["root"]) == REPO and re.fullmatch(r"[0-9a-f]{32}", values["key"])

    base = {"CDAL_ROOT": values["root"], "MOD_SOURCE": "my mod", "MOD_PACK": "", "MOD_ENROLLED": ""}
    r = run("Check the mod", **base, MOD_FAIL_ON="error")
    assert r.returncode == 1 and "::error file=my mod/mod.cpp,line=3," in r.stdout, r.stdout + r.stderr
    assert "CDAL mod check" in summary.read_text(encoding="utf-8")
    assert run("Check the mod", **base, MOD_FAIL_ON="never").returncode == 0
    r = run("Check the mod", **{**base, "MOD_ENROLLED": "$(touch pwned)", "MOD_PACK": "no pack"}, MOD_FAIL_ON="error")
    assert r.returncode == 1 and "No enrolled mod has this key" in r.stdout and not (repo / "pwned").exists()
