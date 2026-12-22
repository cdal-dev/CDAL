"""The guides keep up with the code: `cdal docs-check`'s rules, and the docs naming every command,
tool, workflow and guide there is."""
import re
from pathlib import Path

import pytest

from cdal_tools import docs_check
from cdal_tools.cli import main

REPO = Path(__file__).resolve().parents[2]
README = (REPO / "README.md").read_text(encoding="utf-8")
# Commands only the tests use.
INTERNAL_COMMANDS = {"fixture"}


def test_classify():
    assert docs_check.classify("python/cdal_tools/pack.py") == "code"
    assert docs_check.classify(".github/workflows/ci.yml") == "code"
    assert docs_check.classify("docs/guides/PACKS.md") == "guide"
    # The Command Center's own guide is a guide, so updating it satisfies the command-center/* area
    assert docs_check.classify("command-center/README.md") == "guide"
    assert docs_check.classify("command-center/actions.toml") == "code"
    assert not docs_check.check(["command-center/actions.toml", "command-center/README.md"], True).errors
    assert docs_check.classify("docs/agents/API.md") == "guide"
    assert docs_check.classify("bsx/README.md") == "guide"
    assert docs_check.classify("CHANGELOG.md") == "guide"
    assert docs_check.classify("changes/faster-start.md") == "guide"
    assert docs_check.classify("docs/reference/ids.md") == "generated"
    assert docs_check.classify("include/cdal/ids.hpp") == "generated"
    assert docs_check.classify("studio/app/src/lib/bsx_api_catalog.ts") == "generated"
    assert docs_check.classify("db/builds/1.0.0.2976.json") == "exempt"
    assert docs_check.classify("python/tests/test_tools.py") == "exempt"
    assert docs_check.classify("Cargo.lock") == "exempt"
    assert docs_check.classify("command-center/Cargo.lock") == "exempt"
    assert docs_check.classify("studio/app/package-lock.json") == "exempt"
    assert docs_check.classify("command-center/app/package-lock.json") == "exempt"


def test_data_and_guide_only_changes_pass():
    # A patch-day pull request: a new build and the regenerated catalog.
    assert not docs_check.check(["db/builds/1.0.0.3000.json", "docs/reference/ids.md", "docs/reference/ids.json"], False).errors
    assert not docs_check.check(["docs/guides/PACKS.md"], False).errors


def test_lockfiles_and_dependabot_pass():
    assert not docs_check.check(["Cargo.lock"], False).errors
    assert not docs_check.check(["command-center/Cargo.lock"], False).errors
    assert not docs_check.check(["studio/app/package-lock.json"], False).errors
    r = docs_check.check(["Cargo.toml", "Cargo.lock"], False, author="dependabot[bot]")
    assert not r.errors
    assert any("dependabot[bot]" in n for n in r.notes)
    assert len(docs_check.check(["Cargo.toml", "Cargo.lock"], False, author="someone").errors) == 2


def test_code_needs_changelog_and_its_guide():
    r = docs_check.check(["python/cdal_tools/pack.py"], False)
    assert len(r.errors) == 2
    assert "changes/<topic>.md" in r.errors[0] and "docs/guides/PACKS.md" in r.errors[1]
    assert not docs_check.check(["python/cdal_tools/pack.py", "CHANGELOG.md", "docs/guides/PACKS.md"], True).errors
    # The README covers any area.
    assert not docs_check.check(["tools/patch-day.ps1", "CHANGELOG.md", "README.md"], True).errors
    r = docs_check.check(["command-center/agent/src/jobs.rs"], True)
    assert len(r.errors) == 1 and "command-center/README.md" in r.errors[0]
    # Code outside every area needs only the changelog.
    assert not docs_check.check(["CMakeLists.txt", "CHANGELOG.md"], True).errors


def test_explicit_reasons_in_the_description():
    files = ["tools/cdal-diagnostics.ps1"]
    body = "Fixes a typo in a message.\n\nNo changelog needed: typo only\n- No guide change needed: no visible change\n"
    r = docs_check.check(files, False, body)
    assert not r.errors
    assert any("typo only" in n for n in r.notes)
    # A bare line without a reason doesn't count.
    assert docs_check.check(files, False, "No changelog needed:\nNo guide change needed:").errors
    # Nor does the next line of the description standing in for a missing reason.
    body = "No changelog needed:\n\n## Validation\nNo guide change needed:\n\n## Checks\n"
    assert len(docs_check.check(files, False, body).errors) == 2
    # A short reason is still a reason.
    assert not docs_check.check(files, False, "No changelog needed: typo\nNo guide change needed: typo").errors
    # Nor does the pull request template's placeholder.
    template = (REPO / ".github" / "pull_request_template.md").read_text(encoding="utf-8")
    assert len(docs_check.check(files, False, template).errors) == 2


def test_only_a_new_newest_version_section_counts_as_a_release(monkeypatch):
    text = "# Changelog\n\n## Unreleased\n\n## 0.6.0\n\n- a\n\n## 0.5.0\n\n- b\n"
    def fake_git(diff):
        return lambda *a: text if a[0] == "show" else diff
    monkeypatch.setattr(docs_check, "_git", fake_git("+## 0.6.0\n"))
    assert docs_check.has_changelog_entry("base", "head")
    for diff in ("+## 9\n", "+## 0.5.0\n"):  # not a version, or not the newest section
        monkeypatch.setattr(docs_check, "_git", fake_git(diff))
        assert not docs_check.has_changelog_entry("base", "head")


def test_unreleased_section_and_added_lines():
    text = "# Changelog\n\nIntro\n\n## Unreleased\n\n- a\n- b\n\n## 0.4.0\n\n- c\n"
    section = docs_check.unreleased_lines(text)
    assert 6 in section and 8 in section and 10 not in section and 12 not in section
    diff = "--- a/CHANGELOG.md\n+++ b/CHANGELOG.md\n@@ -6,0 +7,1 @@\n+- a\n@@ -11 +12 @@\n-- old\n+- c\n"
    assert docs_check.added_lines(diff) == [7, 12]


def test_duplicate_database_changelog_entries():
    ok = "# Changelog\n\n## Unreleased\n\n- **Database (`1`-`10`)**:\n  - Group A (`1`-`5`).\n  - Group B (`6`-`10`).\n\n## 0.9.0\n\n- **Database (`0`)**: init.\n"
    assert docs_check.duplicate_database_changelog_entries(ok) == []
    bad = "# Changelog\n\n## Unreleased\n\n- **Database (`6`-`10`)**: second.\n- **Other**: thing.\n- **Database (`1`-`5`)**: first.\n"
    errs = docs_check.duplicate_database_changelog_entries(bad)
    assert len(errs) == 1 and "## Unreleased" in errs[0] and "lines 5, 7" in errs[0]
    unbold = "# Changelog\n\n## Unreleased\n\n- Database (`1`-`5`): first.\n* Database (`6`-`10`): second.\n"
    assert len(docs_check.duplicate_database_changelog_entries(unbold)) == 1


def test_the_command_exists(capsys):
    try:
        main(["docs-check", "--help"])
    except SystemExit as e:
        assert e.code == 0
    assert "--base" in capsys.readouterr().out


def _commands() -> set[str]:
    cli = (REPO / "python" / "cdal_tools" / "cli.py").read_text(encoding="utf-8")
    return set(re.findall(r'sub\.add_parser\(\s*"([a-z0-9-]+)"', cli))


def test_readme_names_every_command():
    text = README + (REPO / "docs" / "maintainers" / "MAINTAINING.md").read_text(encoding="utf-8")
    missing = [c for c in sorted(_commands() - INTERNAL_COMMANDS) if not re.search(rf"`[^`\n]*\b{c}\b", text)]
    assert not missing, "Add these cdal_tools commands to README.md or docs/maintainers/MAINTAINING.md: " + ", ".join(missing)


def test_readme_names_every_script_in_tools():
    from cdal_tools import publish

    # Maintainer-only scripts live in MAINTAINING.md's list; public tools live in README.md or MAINTAINING.md.
    left_out = {p.split("/", 1)[1] for p in publish.EXCLUDE if p.startswith("tools/")}
    maintaining = (REPO / "docs" / "maintainers" / "MAINTAINING.md").read_text(encoding="utf-8")
    missing = [p.name for p in (REPO / "tools").iterdir()
               if p.is_file() and p.name not in (maintaining if p.name in left_out else README + maintaining)]
    assert not missing, "Name these tools in README.md or docs/maintainers/MAINTAINING.md: " + ", ".join(missing)


def test_every_workflow_is_explained():
    text = README + (REPO / "docs" / "maintainers" / "MAINTAINING.md").read_text(encoding="utf-8")
    missing = [p.name for p in (REPO / ".github" / "workflows").glob("*.yml") if p.name not in text]
    assert not missing, "Say what these workflows do in docs/maintainers/MAINTAINING.md: " + ", ".join(missing)


def test_readme_is_an_overview():
    # The README says what each piece is and links its guide. Release notes go in CHANGELOG.md, feature
    # details and limits in the piece's own guide.
    assert not re.search(r"\bunreleased\b", README, re.IGNORECASE), (
        "The README is an overview, not a changelog: put what is not yet released under Unreleased in "
        "CHANGELOG.md, and the details in the guide for that area")
    intro = README[: README.index("\n## ")]
    assert len(intro) <= 2000, "Keep the README's opening short: put new notes in CHANGELOG.md or the area's guide"
    assert len(README) <= 32000, "The README has grown past an overview: move detail into the guide it links"


def test_bsx_guides_open_with_an_overview():
    # Notes about new features go in CHANGELOG.md and the section they belong to, not stacked at the top.
    for path in (REPO / "bsx" / "README.md", REPO / "bsx" / "lua" / "README.md"):
        text = path.read_text(encoding="utf-8")
        intro = text[: text.index("\n## ")]
        assert len(intro) <= 3500, (
            f"{path.relative_to(REPO)}: keep its opening short. Put new notes in CHANGELOG.md and in the section "
            "they belong to")


def _guides() -> list[Path]:
    """Every hand-written guide under docs/: not the generated catalogs or per-mod pages, not brand assets,
    and not internal guides excluded from the clean repository."""
    from cdal_tools import publish

    # A pitfalls entry is a record, found through the register, not a guide to list.
    out = [e.rstrip("/") for e in publish.EXCLUDE] + ["docs/pitfalls/entries"]

    def excluded(p: Path) -> bool:
        rel = p.relative_to(REPO).as_posix()
        return any(rel == e or rel.startswith(e + "/") for e in out)

    return sorted(p for p in (REPO / "docs").rglob("*.md")
                  if not excluded(p)
                  and (p.relative_to(REPO / "docs").parts[0] not in ("reference", "brand")
                       or p.name in ("FORMAT.md", "ENROLLMENT.md")))


def test_docs_folder_has_no_loose_guides():
    # docs/ holds the index and folders by reader; a new guide goes in the folder for its reader.
    loose = [p.name for p in (REPO / "docs").iterdir() if p.is_file() and p.name != "README.md"]
    assert not loose, ("Put these in a docs/ folder (guides, reference, research, maintainers, agents or pitfalls) and link "
                       "them from docs/README.md: " + ", ".join(loose))


def test_docs_index_links_every_guide():
    index_path = REPO / "docs" / "README.md"
    index = index_path.read_text(encoding="utf-8")
    linked = {(index_path.parent / t).resolve() for t in re.findall(r"\]\(([^)\s#]+)", index)}
    missing = [str(p.relative_to(REPO)) for p in _guides() if p != index_path and p.resolve() not in linked]
    assert not missing, "Link these guides from the docs index, docs/README.md: " + ", ".join(missing)


def test_readme_links_the_main_guides():
    # The README is an overview: it links the index and the guides a newcomer needs, not every research map.
    guides = [REPO / "docs" / "README.md", REPO / "CONTRIBUTING.md", REPO / "AGENTS.md", REPO / "CHANGELOG.md",
              REPO / "ROADMAP.md"] + sorted((REPO / "docs" / "guides").glob("*.md"))
    missing = [str(p.relative_to(REPO)) for p in guides if f"({p.relative_to(REPO).as_posix()}" not in README]
    assert not missing, "Link these guides from the README: " + ", ".join(missing)


# Source versions can lead the published downloads while the next release is in development.
def _version_groups() -> dict[str, dict[str, str]]:
    def find(path: str, pattern: str) -> str | None:
        if not (REPO / path).is_file():
            return None   # a work-repository file the clean repository leaves out (cdal_tools.publish.EXCLUDE)
        m = re.search(pattern, (REPO / path).read_text(encoding="utf-8"), re.MULTILINE)
        return m.group(1) if m else "(not found)"

    hpp = (REPO / "include" / "cdal" / "cdal.hpp").read_text(encoding="utf-8")
    parts = [re.search(rf"#define CDAL_VERSION_{p} (\d+)", hpp) for p in ("MAJOR", "MINOR", "PATCH")]
    return {
        "CDAL development": {
            "CMakeLists.txt": find("CMakeLists.txt", r"project\(CDAL VERSION (\d+\.\d+\.\d+)"),
            "python/cdal_tools/__init__.py": find("python/cdal_tools/__init__.py", r'__version__ = "([^"]+)"'),
            "python/pyproject.toml": find("python/pyproject.toml", r'^version = "([^"]+)"'),
            "cdal.hpp CDAL_VERSION_STRING": find("include/cdal/cdal.hpp", r'#define CDAL_VERSION_STRING "([^"]+)"'),
            "cdal.hpp CDAL_VERSION_MAJOR/MINOR/PATCH": ".".join(m.group(1) if m else "?" for m in parts),
            "README.md development": find("README.md", r"Development: CDAL (\d+\.\d+\.\d+)"),
            "llms.txt development": find("llms.txt", r"Development versions: CDAL (\d+\.\d+\.\d+)"),
            "release.yml example": find(".github/workflows/release.yml", r"Version to package, e\.g\. v(\d+\.\d+\.\d+)"),
        },
        "CDAL published": {
            "README.md status": find("README.md", r"\*\*Status: (\d+\.\d+\.\d+) is the current release"),
            "llms.txt": find("llms.txt", r"Current release (\d+\.\d+\.\d+)"),
            "beta-report.yml example": find(".github/ISSUE_TEMPLATE/beta-report.yml", r"e\.g\. CDAL-v(\d+\.\d+\.\d+)\.zip"),
        },
        "BSX development": {
            "loader.hpp": find("bsx/src/loader.hpp", r'#define BSX_VERSION_STRING "([^"]+)"'),
            "bsx/README.md": find("bsx/README.md", r"Development version: (\d+\.\d+\.\d+)"),
            "README.md development": find("README.md", r"Development: CDAL \d+\.\d+\.\d+ and BSX (\d+\.\d+\.\d+)"),
            "llms.txt development": find("llms.txt", r"Development versions: CDAL \d+\.\d+\.\d+ and BSX (\d+\.\d+\.\d+)"),
        },
        "BSX published": {
            "bsx/README.md": find("bsx/README.md", r"Current release: (\d+\.\d+\.\d+)"),
            "llms.txt": find("llms.txt", r"Current BSX release (\d+\.\d+\.\d+)"),
        },
    }


def test_development_and_published_versions_are_consistent():
    groups = {g: {w: v for w, v in found.items() if v is not None} for g, found in _version_groups().items()}
    for group, found in groups.items():
        version = next(iter(found.values()))
        assert version != "(not found)", group
        wrong = [f"{where}: {v}" for where, v in found.items() if v != version]
        assert not wrong, f"{group}: these don't say {version}:\n" + "\n".join(wrong)
    # A prepared next-version section may exist before that release is published.
    published = groups["CDAL published"]["README.md status"]
    changelog = (REPO / "CHANGELOG.md").read_text(encoding="utf-8")
    assert re.search(rf"^## {re.escape(published)}\s*$", changelog, re.MULTILINE)


def test_roadmap_has_every_released_version():
    roadmap = (REPO / "ROADMAP.md").read_text(encoding="utf-8")
    changelog = (REPO / "CHANGELOG.md").read_text(encoding="utf-8")
    minors = sorted({m for m in re.findall(r"^## (\d+\.\d+)\.\d+", changelog, re.MULTILINE)})
    missing = [m for m in minors if f"**{m}**" not in roadmap]
    assert not missing, "Add these releases to ROADMAP.md, as `- **X.Y**: what it brought. *Done.*`: " + ", ".join(missing)


def _markdown_files() -> list[Path]:
    import subprocess

    out = subprocess.run(["git", "ls-files", "*.md"], cwd=REPO, capture_output=True, text=True, check=True).stdout
    return [REPO / f for f in out.splitlines() if (REPO / f).is_file()]


def _without_code_blocks(path: Path) -> str:
    return re.sub(r"```.*?```", "", path.read_text(encoding="utf-8"), flags=re.DOTALL)


def _anchors(path: Path) -> set[str]:
    """The anchors GitHub gives a file's headings: lower case, punctuation dropped, spaces as `-`, repeats numbered."""
    seen: dict[str, int] = {}
    anchors = set()
    for heading in re.findall(r"^#{1,6}\s+(.*?)\s*#*\s*$", _without_code_blocks(path), re.MULTILINE):
        slug = re.sub(r"[^\w\- ]", "", re.sub(r"<[^>]+>", "", heading).strip().lower()).replace(" ", "-")
        n = seen.get(slug, 0)
        seen[slug] = n + 1
        anchors.add(slug if n == 0 else f"{slug}-{n}")
    return anchors


def test_links_to_a_heading_find_it():
    broken, cache = [], {}
    for path in _markdown_files():
        for target in re.findall(r"\]\(([^)\s]+)\)", _without_code_blocks(path)):
            if "#" not in target or re.match(r"^[a-z][a-z0-9+.-]*:", target, re.IGNORECASE):
                continue
            file, anchor = target.split("#", 1)
            linked = (path.parent / file).resolve() if file else path
            if linked.suffix != ".md" or not linked.exists():
                continue  # a link to a missing file is test_repo_hygiene's
            if linked not in cache:
                cache[linked] = _anchors(linked)
            if anchor not in cache[linked]:
                broken.append(f"{path.relative_to(REPO)}: {target}")
    assert not broken, "These links name a heading the file doesn't have (renamed or removed?):\n" + "\n".join(broken)


# Files that are found without a link: the entry points, and files that tools read.
UNLINKED_OK = {"README.md", "CLAUDE.md", ".github/copilot-instructions.md", ".github/pull_request_template.md",
               # The Command Center guide: command-center/ isn't copied to the clean repository, so nothing copied links to it.
               "command-center/README.md",
               # The internal Nexus/exclusion guide: excluded from the clean repository, so nothing copied links to it.
               "docs/maintainers/NEXUS.md",
               # Internal BSX QA/status/coverage/trace/contract docs: excluded from the clean repository.
               "bsx/STATUS.md",
               "bsx/overlay/TRACE.md",
               "bsx/lua/READS_CONTRACT.md",
               "bsx/lua/CHANGES_CONTRACT.md",
               "bsx/STAT_CHANGE.md"}


def test_every_guide_is_linked_from_another():
    targets = set()
    for path in _markdown_files():
        for target in re.findall(r"\]\(([^)\s#]+)", _without_code_blocks(path)):
            if not re.match(r"^[a-z][a-z0-9+.-]*:", target, re.IGNORECASE):
                linked = (path.parent / target).resolve()
                if linked != path.resolve():
                    targets.add(linked)
    orphans = [
        str(p.relative_to(REPO)) for p in _markdown_files()
        if p.relative_to(REPO).as_posix() not in UNLINKED_OK and p.resolve() not in targets
        # A changelog entry lives until the next release, and the pitfalls register links its folder of entries.
        and p.parent not in (REPO / "changes", REPO / "docs" / "pitfalls" / "entries")
    ]
    assert not orphans, "Nothing links to these. Link each from the guide it belongs to, or delete it if it's obsolete:\n" + "\n".join(orphans)


def test_nothing_copied_links_into_a_left_out_path():
    """The clean repository leaves publish.EXCLUDE out: a link into it from a copied file would be dead there."""
    from cdal_tools import publish

    out = [p.rstrip("/") for p in publish.EXCLUDE]

    def left_out(rel: str) -> bool:
        return any(rel == p or rel.startswith(p + "/") for p in out)

    dead = []
    for path in _markdown_files():
        rel = path.relative_to(REPO).as_posix()
        if left_out(rel):
            continue
        for target in re.findall(r"\]\(([^)\s#]+)", _without_code_blocks(path)):
            if re.match(r"^[a-z][a-z0-9+.-]*:", target, re.IGNORECASE):
                continue
            linked = (path.parent / target).resolve()
            try:
                to = linked.relative_to(REPO.resolve()).as_posix()
            except ValueError:
                continue
            if left_out(to):
                dead.append(f"{rel} -> {target}")
    assert not dead, "These links point into a folder the clean repository leaves out:\n" + "\n".join(dead)


def test_llms_txt_links_every_guide():
    llms = (REPO / "llms.txt").read_text(encoding="utf-8")
    # Translated guides (docs/guides/<lang>/) are left out: agents read the English.
    guides = [p for p in _guides() if "calls" not in p.relative_to(REPO / "docs").parts
              and not (p.parent.parent.name == "guides" and p.parent.name != "img")]
    guides += [REPO / "README.md", REPO / "ROADMAP.md", REPO / "AGENTS.md", REPO / "CONTRIBUTING.md", REPO / "CHANGELOG.md", REPO / "bsx" / "README.md"]
    missing = [p.relative_to(REPO).as_posix() for p in guides if f"]({p.relative_to(REPO).as_posix()})" not in llms]
    assert not missing, "Link these guides from llms.txt, which AI agents read first: " + ", ".join(missing)


# What release.yml copies from bsx/ into the SDK zip: (text that must appear in release.yml, paths it covers).
SDK_BSX = [
    ("bsx/include, bsx/examples, bsx/README.md, bsx/COSAVE.md, bsx/FIRST_PLUGIN.md, bsx/PLUGIN_TESTS.md, bsx/EVENTS.md pkg/sdk/bsx/",
     ["bsx/include", "bsx/include/*", "bsx/examples", "bsx/examples/*", "bsx/README.md", "bsx/COSAVE.md",
      "bsx/FIRST_PLUGIN.md", "bsx/PLUGIN_TESTS.md", "bsx/EVENTS.md"]),
    ("bsx/lua/README.md, bsx/lua/FIRST_MOD.md, bsx/lua/EXAMPLES.md, bsx/lua/GAME_READS.md, bsx/lua/HOOK_RULES.md, bsx/lua/POLICIES.md, bsx/lua/service.h, bsx/lua/ids.lua pkg/sdk/bsx/lua/",
     ["bsx/lua/README.md", "bsx/lua/FIRST_MOD.md", "bsx/lua/EXAMPLES.md", "bsx/lua/GAME_READS.md",
      "bsx/lua/HOOK_RULES.md", "bsx/lua/POLICIES.md", "bsx/lua/service.h", "bsx/lua/ids.lua"]),
    ("Copy-Item -Recurse bsx/lua/examples pkg/sdk/bsx/lua/", ["bsx/lua/examples", "bsx/lua/examples/*"]),
    ("Copy-Item -Recurse bsx/lua/cookbook pkg/sdk/bsx/lua/", ["bsx/lua/cookbook", "bsx/lua/cookbook/*"]),
    ("Copy-Item -Recurse bsx/lua/types pkg/sdk/bsx/lua/",
     ["bsx/lua/types", "bsx/lua/types/*"]),
    ("Copy-Item bsx/overlay/README.md pkg/sdk/bsx/overlay/", ["bsx/overlay/README.md"]),
    ("Copy-Item -Recurse bsx/overlay/layouts pkg/sdk/bsx/overlay/", ["bsx/overlay/layouts/*"]),
    ("Copy-Item bsx/bsx.ini pkg/bsx/BSX/", ["bsx/bsx.ini"]),
]


def test_sdk_zip_keeps_the_bsx_files_the_guides_link_to():
    import fnmatch
    import os
    from cdal_tools import publish

    if not (REPO / ".github/workflows/release.yml").is_file():   # left out of the clean repository
        pytest.skip("release.yml is only in the work repository")
    workflow = (REPO / ".github/workflows/release.yml").read_text(encoding="utf-8")
    covered = []
    for text, globs in SDK_BSX:
        assert text in workflow, f"release.yml no longer copies this into the SDK: {text}"
        covered += globs
    excl = [p.rstrip("/") for p in publish.EXCLUDE]
    shipped = [
        p for p in _markdown_files()
        if not p.relative_to(REPO).as_posix().startswith(("bsx/src", "bsx/tests"))
        and not any(p.relative_to(REPO).as_posix() == e or p.relative_to(REPO).as_posix().startswith(e + "/") for e in excl)
    ]
    shipped.append(REPO / "llms.txt")
    missing = set()
    for path in shipped:
        rel = path.relative_to(REPO).as_posix()
        if rel.startswith("bsx/") and not any(fnmatch.fnmatch(rel, g) for g in covered):
            continue  # this guide isn't in the SDK itself, so its links don't matter there
        for target in re.findall(r"\]\(([^)\s#]+)", _without_code_blocks(path)):
            if re.match(r"^[a-z][a-z0-9+.-]*:", target, re.IGNORECASE):
                continue
            linked = os.path.normpath(os.path.join(os.path.dirname(rel), target)).replace(os.sep, "/")
            if linked.startswith("bsx/") and not any(fnmatch.fnmatch(linked, g) for g in covered):
                missing.add(f"{rel} -> {linked}")
    assert not missing, ("These links point into bsx/ at files the SDK zip leaves out. Copy them in release.yml "
                         "(and add them to SDK_BSX here), or link the GitHub copy:\n" + "\n".join(sorted(missing)))
    assert "pkg/sdk/docs/maintainers/NEXUS.md" in workflow
    assert "publish.prune_excluded" in workflow
    assert "publish.public_changelog" in workflow


def test_no_guide_names_a_game_build_as_the_current_one():
    from cdal_tools import docs_check

    found = docs_check.stale_claims()
    assert not found, ("These lines name a game build as the current one, which is wrong after the next game patch. "
                       "Say what it was checked on and when, or link docs/reference/builds.md:\n" + "\n".join(found))
    claims = docs_check.CLAIMS
    for stale in ["The game is on build 1.0.0.3576.", "on the current game, 1.0.0.3576, and",
                  "the current game build is 1.0.0.3576", "up to the current 1.0.0.3663 (list)",
                  "**On the current game:** on 1.0.0.3527 and 1.0.0.3576"]:
        assert any(c.search(stale) for c in claims), stale
    for fine in ["checked on 1.0.0.3576 (2026-11-07)", "the status on the current build", "BSX last ran in game on 1.0.0.3576",
                 "On 2.05 (1.0.0.3663) every one of those IDs has a value"]:
        assert not any(c.search(fine) for c in claims), fine


def test_every_patch_day_file_belongs_to_a_guide():
    # The Docs check passed changes to patch day's code without a guide change, and its texts went out of date.
    for name in ("patch_day", "patch_delivery", "patch_preview", "repair", "delivery", "bsx_events", "layout", "pitfalls",
                 "scan", "ci_scope"):
        path = f"python/cdal_tools/{name}.py"
        assert docs_check.check([path], True).errors, path
        assert not docs_check.check([path, "docs/maintainers/MAINTAINING.md"], True).errors, path
    for path in ("tools/patch-status.ps1", "tools/backup-cdal.ps1", "tools/game-slot.ps1", "tools/patch-progress.pyw"):
        assert docs_check.check([path], True).errors, path
