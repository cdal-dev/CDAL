"""Rules every GitHub workflow keeps (docs/maintainers/MAINTAINING.md, "CI on your own PC")."""
from __future__ import annotations

import fnmatch
import re
import subprocess
from pathlib import Path

import pytest

ROOT = Path(__file__).resolve().parents[2]
FOLDER = ROOT / ".github" / "workflows"
WORKFLOWS = {p.name: p.read_text(encoding="utf-8") for p in sorted(FOLDER.glob("*.yml"))}   # the clean copy has fewer


def jobs(text: str) -> dict[str, str]:
    body = text.split("\njobs:\n", 1)[1]
    parts = re.split(r"(?m)^  ([\w-]+):\n", body)
    return dict(zip(parts[1::2], parts[2::2]))


@pytest.mark.parametrize("name", WORKFLOWS)
def test_every_job_has_a_time_limit(name):
    # PF-202: Publish searched for up to 54 minutes, and GitHub's own limit is 6 hours, on the only runners there are
    for job, text in jobs(WORKFLOWS[name]).items():
        assert re.search(r"(?m)^    timeout-minutes: \d+$", text), f"{name}: {job} has no timeout-minutes"


@pytest.mark.parametrize("name", [n for n, t in WORKFLOWS.items() if re.search(r"(?m)^  pull_request:", t)])
def test_pull_request_code_gets_no_secret_and_no_kept_sign_in(name):
    text = WORKFLOWS[name]
    assert "secrets." not in text, f"{name} runs pull request code: give it no secret"
    for step in text.split("uses: actions/checkout@v4\n")[1:]:
        options = re.match(r"        with:\n((?: {10}.*\n)+)", step)
        assert options and "persist-credentials: false" in options[1], f"{name}: a checkout keeps the token in .git/config"
    for job, body in jobs(text).items():
        if "cdal_tools.ci_scope" in body or "docs-check" in body:   # they read the base commit
            assert "fetch-depth: 0" in body, f"{name}: {job} would have to fetch the base commit without a sign-in"


@pytest.mark.parametrize("name", ["publish.yml", "data-release.yml"])
def test_a_failed_publication_opens_one_issue_and_a_good_run_closes_it(name):
    # PF-202: the only sign was a red cross in the Actions tab
    if name not in WORKFLOWS:
        pytest.skip("left out of the clean repository")
    text = WORKFLOWS[name]
    assert "issues: write" in text
    alert = text.split("- name: Open or close the alert issue\n", 1)[1]
    assert "if: success() || failure()" in alert and "issues.create({" in alert and "state: 'closed'" in alert
    assert "secrets." not in alert   # the issue is in this repository, never in the public one


def test_publish_fills_the_changelog_before_it_copies():
    if "publish.yml" not in WORKFLOWS:
        pytest.skip("left out of the clean repository")
    text = WORKFLOWS["publish.yml"]
    collect, copy = text.index("changelog --push-main"), text.index("cdal_tools publish --to")
    assert collect < copy and "contents: write" in text
    # The copy runs even when the collection failed, and takes only what is really on main.
    assert "if: ${{ !cancelled() }}" in text[collect:copy] and "--source origin/main" in text[copy:]


def test_a_release_takes_every_built_file_from_its_own_two_builds():
    # The C++ and the Rust build run side by side, so build.rs can't check for the helpers in the installer itself.
    if "release.yml" not in WORKFLOWS:
        pytest.skip("left out of the clean repository")
    text = WORKFLOWS["release.yml"]
    made = jobs(text)
    package = made["package"]
    assert "needs: [cpp, studio]" in package
    assert "contents: write" in package and text.count("contents: write") == 1 and text.count("secrets.") == package.count("secrets.")
    # what the two builds hand over, and every file of theirs that "package" names
    uploads = "".join(made[job].split("name: release-" + job, 1)[1] for job in ("cpp", "studio"))
    kept = re.findall(r"(?m)^ {12}((?:build|target|studio)/\S+)$", uploads)
    script = package[package.index("- name: Make the CDAL Companion installer"):]
    used = set(re.findall(r"(?:build|target/release)/[\w./-]+\.\w+", script))
    assert len(used) > 15
    missing = sorted(f for f in used if not any(fnmatch.fnmatchcase(f, k) for k in kept))
    assert not missing, f"release.yml: package reads files that no build uploads: {missing}"
    helpers = script.index('"build/bsx/lua/Release/bsx-lua-run.exe", "build/bsx/overlay/Release/bsx-overlay-snap.exe"')
    assert helpers < script.index("npm run tauri bundle") < script.index("tools/package-designer.py")


def test_the_same_data_makes_the_same_zip(tmp_path):
    if "data-release.yml" not in WORKFLOWS:
        pytest.skip("left out of the clean repository")
    command = re.search(r"\(cd pkg && find CDAL .*?files\.txt\)", WORKFLOWS["data-release.yml"], re.S)[0]
    try:
        subprocess.run(["zip", "-v"], check=True, capture_output=True)
        subprocess.run(["bash", "-c", "true"], check=True, capture_output=True)
    except (OSError, subprocess.CalledProcessError):
        pytest.skip("needs bash and zip")
    made = []
    for i, names in enumerate((["b.cdal", "a.cdal"], ["a.cdal", "b.cdal"])):
        folder = tmp_path / str(i)
        (folder / "pkg" / "CDAL").mkdir(parents=True)
        for n in names:
            (folder / "pkg" / "CDAL" / n).write_bytes(n.encode() * 50)
            (folder / "pkg" / "CDAL" / n).touch()
        subprocess.run(["bash", "-c", "set -euo pipefail\nzip=out.zip\n" + command], cwd=folder, check=True)
        made.append((folder / "out.zip").read_bytes())
    assert made[0] == made[1]


def test_one_enroll_issue_that_fails_does_not_stop_the_others():
    # PF-204: an exception for one issue ended the run, and every older issue waited behind it
    if "enroll-intake.yml" not in WORKFLOWS:
        pytest.skip("left out of the clean repository")
    script = WORKFLOWS["enroll-intake.yml"].split("script: |\n", 1)[1]
    loop = script[script.rindex("for (const issue of issues) {"):]
    assert re.search(r"try \{\s+await take\(issue\);\s+\} catch", loop) and "core.setFailed(" in loop
    assert "for (const issue of issues)" not in script[:script.index(loop)]


def test_a_skipped_pull_request_never_cancels_the_waiting_site_run():
    # GitHub cancels the run that waits in a concurrency group as soon as another enters it, even one whose job is
    # then skipped. The run that waits can be the one after a data release.
    text = WORKFLOWS.get("site.yml")
    if text is None:
        pytest.skip("site.yml is only in the work repository")
    group = re.search(r"^  group: \$\{\{ \((.+)\) && 'status-site' \|\| format\('status-site-skipped-\{0\}', "
                      r"github\.run_id\) \}\}$", text, re.M)
    job = re.search(r"^    if: vars\.STATUS_REPO != '' && \((.+)\)$", text, re.M)
    assert group and job and group.group(1) == job.group(1)


def test_a_data_release_updates_the_public_delivery_file_itself():
    # Waiting for the site run left the updater with the old hashes for as long as the runner on the PC was busy.
    text = WORKFLOWS.get("data-release.yml")
    if text is None:
        pytest.skip("data-release.yml is only in the work repository")
    assert "runs-on: ubuntu-latest" in text
    loop = text.index('delivery publish "$build"')
    assert text.index('delivery record "$build"') < loop < text.index("delivery publish $BUILDS")
    assert "if: always() && steps.pending.outcome == 'success'" in text[text.index("Update the public delivery file"):]
