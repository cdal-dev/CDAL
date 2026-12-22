import re
import subprocess
from pathlib import Path

import pytest

from cdal_tools import ci_scope

ROOT = Path(__file__).resolve().parents[2]
PACKAGE = ROOT / "python" / "cdal_tools"


def test_every_module_the_native_tests_run_is_native():
    """CMake's DEPENDS list and the Python scripts ctest runs must stay covered, or a change to them skips the build."""
    used = set(re.findall(r"python/cdal_tools/(\w+)\.py", (ROOT / "CMakeLists.txt").read_text(encoding="utf-8")))
    used.add("fixture")  # python -m cdal_tools fixture
    for script in (ROOT / "tests" / "check_dump.py", ROOT / "bsx" / "lua" / "tests" / "run_integration.py"):
        used |= ci_scope._imports(script)
    assert used and used <= ci_scope.native_modules(PACKAGE)


@pytest.mark.parametrize("paths", [
    ["python/cdal_tools/site.py", "python/tests/test_site.py", "CHANGELOG.md", "docs/maintainers/STATUS_SITE.md"],
    ["python/cdal_tools/site_locales/de.json", "python/cdal_tools/site_locales/zh-CN.json", "python/cdal_tools/site.py"],
    ["db/status-exclusions.json", "db/compat/3209-mod.json", "docs/reference/compat/3209.md"],
    ["bsx/README.md", ".github/workflows/site.yml", "tools/mod-watch.ps1", "tests/powershell/patchday.Tests.ps1"],
    ["studio/cli/src/main.rs", "command-center/update.ps1", "Cargo.lock", "llms.txt"],
])
def test_changes_the_native_build_never_reads_skip_it(paths):
    assert ci_scope.needs_native(paths, PACKAGE) == (False, [])


@pytest.mark.parametrize("path", [
    "src/hooks.cpp", "include/cdal/ids.hpp", "bsx/lua/ids.lua", "CMakeLists.txt", "tests/check_dump.py",
    "tests/cpp/test_core.cpp", ".github/workflows/ci.yml", "python/cdal_tools/fixture.py",
    "python/cdal_tools/binfmt.py", "python/cdal_tools/pattern.py", "tools/dumper/main.cpp", "examples/x/y.cpp",
    "python/cdal_tools/sub/new.py", "something-new.txt",
])
def test_native_inputs_and_unknown_paths_build(path):
    assert ci_scope.needs_native(["docs/README.md", path], PACKAGE) == (True, [path])


def test_no_base_or_an_unknown_base_builds(tmp_path, monkeypatch, capsys):
    out = tmp_path / "out"
    monkeypatch.setenv("GITHUB_OUTPUT", str(out))
    for base in ("", "0" * 40):
        ci_scope.main(["--base", base])
    assert out.read_text() == "native=true\nnative=true\n"
    assert "can't tell what changed" in capsys.readouterr().out


def test_diff_against_base(tmp_path, monkeypatch):
    def git(*a):
        subprocess.run(["git", "-c", "user.name=t", "-c", "user.email=t@t", *a], cwd=tmp_path, check=True,
                       capture_output=True)
    git("init", "-q")
    (tmp_path / "docs").mkdir()
    (tmp_path / "docs" / "a.md").write_text("a")
    git("add", ".")
    git("commit", "-qm", "one")
    base = subprocess.run(["git", "rev-parse", "HEAD"], cwd=tmp_path, capture_output=True, text=True).stdout.strip()
    (tmp_path / "docs" / "a.md").write_text("b")
    (tmp_path / "src").mkdir()
    (tmp_path / "src" / "x.cpp").write_text("x")
    git("add", ".")
    git("commit", "-qm", "two")
    monkeypatch.chdir(tmp_path)
    assert sorted(ci_scope.changed_files(base)) == ["docs/a.md", "src/x.cpp"]


def test_ci_yml_guards_every_native_step():
    text = (ROOT / ".github" / "workflows" / "ci.yml").read_text(encoding="utf-8")
    home = text.split("  home:", 1)[1].split("\n  database:", 1)[0]
    steps = home.split("\n      - ")[1:]
    assert any("python -m cdal_tools.ci_scope" in s and "id: scope" in s for s in steps)
    for s in steps:
        native = any(c in s for c in ("cmake -S", "cmake --build", "ctest --test-dir", "CMake from Visual Studio"))
        assert native == ("steps.scope.outputs.native == 'true'" in s), s.split("\n", 1)[0]


def test_match_runs_a_job_only_for_its_own_files(tmp_path, monkeypatch, capsys):
    """scripts.yml's report-tool and update-tool jobs: run=true only when a changed file matches one of the globs."""
    def git(*a):
        subprocess.run(["git", "-c", "user.name=t", "-c", "user.email=t@t", *a], cwd=tmp_path, check=True,
                       capture_output=True)
    git("init", "-q")
    (tmp_path / "tools").mkdir()
    (tmp_path / "tools" / "mod-lab.ps1").write_text("a")
    (tmp_path / "tools" / "update-data.ps1").write_text("a")
    git("add", ".")
    git("commit", "-qm", "one")
    base = subprocess.run(["git", "rev-parse", "HEAD"], cwd=tmp_path, capture_output=True, text=True).stdout.strip()
    (tmp_path / "tools" / "mod-lab.ps1").write_text("b")
    git("commit", "-qam", "two")
    monkeypatch.chdir(tmp_path)
    out = tmp_path / "out"
    monkeypatch.setenv("GITHUB_OUTPUT", str(out))
    ci_scope.main(["--base", base, "--match", "tools/update-data.ps1;tools/Update CDAL.cmd"])
    ci_scope.main(["--base", base, "--match", "tools/mod-lab.ps1"])
    ci_scope.main(["--base", "", "--match", "tools/update-data.ps1"])  # unknown base: run
    ci_scope.main(["--base", "--match", "tools/update-data.ps1"])  # the same from PowerShell, which drops the ""
    assert out.read_text() == "run=false\nrun=true\nrun=true\nrun=true\n"
    assert "none of tools/update-data.ps1" in capsys.readouterr().out


def test_scripts_yml_guards_the_slow_jobs():
    text = (ROOT / ".github" / "workflows" / "scripts.yml").read_text(encoding="utf-8")
    for job, file in (("report-tool", "tools/cdal-diagnostics.ps1"), ("update-tool", "tools/update-data.ps1")):
        body = text.split(f"  {job}:", 1)[1].split("\n  ", 1)[0] if False else text.split(f"\n  {job}:", 1)[1]
        body = re.split(r"\n  [a-z-]+:\n", body, maxsplit=1)[0]
        steps = body.split("\n      - ")[1:]
        assert any("ci_scope" in s and "--match" in s and file in s and "id: scope" in s for s in steps), job
        for s in steps:
            if s.startswith("uses: actions/checkout") or "id: scope" in s:
                continue
            assert "if: steps.scope.outputs.run == 'true'" in s, (job, s.splitlines()[0])
