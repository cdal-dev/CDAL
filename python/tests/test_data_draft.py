"""Exercise the data-release retry using a local gh stand-in that leaves a draft."""
import pytest

from test_data_release import _run, _script, bash


@pytest.mark.parametrize("scenario", ["interrupted", "rerun", "foreign", "wrong-tag", "failed-upload"])
def test_draft_recovery(bash, tmp_path, scenario):
    for name in ("LICENSE", "THIRD_PARTY_NOTICES.md"):
        (tmp_path / name).write_text("x")
    (tmp_path / "docs/reference").mkdir(parents=True)
    (tmp_path / "docs/reference/ids.json").write_text("{}")
    (tmp_path / "docs/reference/known-problems.txt").write_text("# CDAL known problems, format 1\n", encoding="utf-8")
    if scenario != "interrupted":
        (tmp_path / "draft").touch()
    mocks = r"""
git() { echo "$CURRENT_SHA"; }
python() { echo "python $*" >> calls; }
zip() { return 0; }
sleep() { return 0; }
gh() {
  echo "gh $*" >> calls
  case "$1 $2" in
    "release view")
      [[ -f draft ]] || return 1
      [[ "$*" == *"select(.isDraft) | .tagName, .body"* ]] || return 0
      if [[ "$SCENARIO" == wrong-tag ]]; then echo data-1.0.0.9999; else echo "$3"; fi
      echo "Release notes"
      if [[ "$SCENARIO" != foreign ]]; then echo '<!-- CDAL:delivery-v1 -->'; fi ;;
    "release create") touch draft; return 1 ;;
    "release upload") [[ "$SCENARIO" != failed-upload ]] ;;
    "release edit") return 0 ;;
    *) return 1 ;;
  esac
}
"""
    sha = "a" * 40
    result = _run(bash, mocks + _script("Compile and publish"), tmp_path, BUILDS="1.0.0.3424",
                  CURRENT_SHA=sha, SCENARIO=scenario, PUBLIC_REPO="")
    calls = (tmp_path / "calls").read_text()
    assert calls.count("gh release create") == int(scenario == "interrupted")
    if scenario in ("foreign", "wrong-tag", "failed-upload"):
        assert result.returncode == 1
        assert "gh release edit" not in calls and "delivery verify" not in calls
        if scenario != "failed-upload":
            assert "gh release upload" not in calls
            assert "left unchanged" in result.stdout
        else:
            assert calls.count("gh release upload") == 2
        return
    assert result.returncode == 0, result.stderr
    upload = "gh release upload data-1.0.0.3424 CDAL-data-1.0.0.3424.zip ids.json.gz --clobber"
    publish = f"gh release edit data-1.0.0.3424 --target {sha} --notes-file notes.md --draft=false --latest=false"
    assert calls.index(upload) < calls.index(publish) < calls.index("delivery verify 1.0.0.3424")
