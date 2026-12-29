"""The changelog entries of merged pull requests that aren't in CHANGELOG.md yet.

Every pull request adds its own file `changes/<topic>.md`, so two of them never edit the same lines. `fold` puts the
files into CHANGELOG.md's Unreleased section. The Publish workflow does that on `main` after every merge
(`collect_on_main`), and `cdal changelog --collect` does it in a checkout. A copy of a commit that still has the files
leaves their maintainer notes out. CONTRIBUTING.md ("The changelog entry") has the steps for authors.
"""

from __future__ import annotations

import re
import tempfile
import time
from pathlib import Path

FOLDER = "changes"
MAINTAINERS = "### For maintainers"
UNRELEASED = "## Unreleased"
PUSH_TRIES = 5
NAME = re.compile(r"[a-z0-9][a-z0-9._-]*\.md")
_BULLET = re.compile(r"^[-*] ")
# The one Database bullet of a release section, with its colon inside or outside the bold.
_DATABASE = re.compile(r"^[-*] (?:\*\*Database\b\s*(?P<ids>.*?):?\*\*|Database\b):?\s*(?P<rest>.*)$", re.IGNORECASE)
_UP = re.compile(r"\]\(\.\./")


class ChangesError(ValueError):
    """An entry file, or CHANGELOG.md, can't be read; the message says what to do."""


def is_entry(path: str) -> bool:
    """Whether a repository path is a changelog entry (`changes/README.md` is the folder's guide)."""
    folder, _, name = path.partition("/")
    return folder == FOLDER and "/" not in name and name.endswith(".md") and name != "README.md"


def load(root: Path) -> dict[str, str]:
    """The entry files under `root`: {repository path: text}, by name."""
    return {f"{FOLDER}/{p.name}": p.read_text(encoding="utf-8")
            for p in sorted((root / FOLDER).glob("*.md")) if is_entry(f"{FOLDER}/{p.name}")}


def _bullets(lines: list[str]) -> list[list[str]]:
    """The top-level bullets, each with the lines under it, without blank lines at the end of one."""
    out: list[list[str]] = []
    for line in lines:
        if _BULLET.match(line):
            out.append([line])
        elif out:
            out[-1].append(line)
    for b in out:
        while not b[-1].strip():
            b.pop()
    return out


def parse(path: str, text: str) -> tuple[list[list[str]], list[list[str]]]:
    """(bullets for everyone, bullets for maintainers) of one entry file; ChangesError when its shape is wrong."""
    name = path.rpartition("/")[2]
    if not NAME.fullmatch(name):
        raise ChangesError(f"{path}: name the file in small letters, digits and dashes, such as changes/faster-start.md")
    parts: tuple[list[str], list[str]] = ([], [])
    part, started, fenced = 0, False, False
    for n, line in enumerate(text.replace("\r\n", "\n").split("\n"), 1):
        if line.lstrip().startswith("```"):
            fenced = not fenced
        elif line.startswith("#") and not fenced:
            if line.rstrip() != MAINTAINERS or part:
                raise ChangesError(f"{path}:{n}: the only heading an entry can have is one `{MAINTAINERS}`")
            part, started = 1, False
            continue
        if line.strip() and not _BULLET.match(line) and not (started and line[0] in " \t"):
            raise ChangesError(f"{path}:{n}: write bullets that start with `- `, and indent the lines under one")
        started = started or bool(_BULLET.match(line))
        parts[part].append(_UP.sub("](", line).rstrip())
    everyone, maintainers = (_bullets(p) for p in parts)
    if not everyone and not maintainers:
        raise ChangesError(f"{path}: the file has no entry; write at least one bullet that says what changed")
    if sum(bool(_DATABASE.match(b[0])) for b in everyone) > 1:
        raise ChangesError(f"{path}: put the database changes into one `- **Database (...)**:` bullet with sub-bullets")
    return everyone, maintainers


def _under_database(bullet: list[str]) -> list[str]:
    """A Database bullet as lines to go under the section's own Database bullet."""
    m = _DATABASE.match(bullet[0])
    ids = (m["ids"] or "").strip()
    if ids.startswith("(") and ids.endswith(")"):
        ids = ids[1:-1].strip()
    if ids:
        return [f"  - **{ids}**:" + (f" {m['rest']}" if m["rest"] else "")] + [f"  {x}" if x else x for x in bullet[1:]]
    return ([f"  - {m['rest']}"] + [f"  {x}" if x else x for x in bullet[1:]]) if m["rest"] else bullet[1:]


def _add(lines: list[str], bullets: list[list[str]]) -> list[str]:
    """`lines` (a section's body, without blank lines at its end) with the bullets at the end of it."""
    lines = list(lines)
    for b in bullets:
        if _DATABASE.match(b[0]):
            at = next((i for i, x in enumerate(lines) if _DATABASE.match(x)), None)
            if at is not None:
                end = next((i for i in range(at + 1, len(lines)) if lines[i].strip() and lines[i][0] not in " \t"),
                           len(lines))
                while not lines[end - 1].strip():
                    end -= 1
                lines[end:end] = _under_database(b)
                continue
        lines += b
    return lines


def _trim(lines: list[str]) -> list[str]:
    while lines and not lines[-1].strip():
        lines = lines[:-1]
    while lines and not lines[0].strip():
        lines = lines[1:]
    return lines


def fold(changelog: str, entries: dict[str, str]) -> str:
    """CHANGELOG.md with the entries at the end of its Unreleased section, in the order of their file names."""
    if not entries:
        return changelog
    everyone: list[list[str]] = []
    maintainers: list[list[str]] = []
    for path in sorted(entries):
        a, b = parse(path, entries[path])
        everyone += a
        maintainers += b
    lines = changelog.split("\n")
    start = next((i for i, x in enumerate(lines) if x.strip().lower() == UNRELEASED.lower()), None)
    if start is None:
        # Between releases the section can be missing: it goes above the newest version.
        start = next((i for i, x in enumerate(lines) if x.startswith("## ")), len(lines))
        lines[start:start] = [UNRELEASED, ""]
    end = next((i for i in range(start + 1, len(lines)) if lines[i].startswith("## ")), len(lines))
    body = lines[start + 1:end]
    # The section's parts: what comes before the first heading, then one part per ### heading.
    heads = [i for i, x in enumerate(body) if x.startswith("### ")]
    first = heads[0] if heads else len(body)
    intro = _add(_trim(body[:first]), everyone)
    parts = [(body[h].rstrip(), _trim(body[h + 1:n])) for h, n in zip(heads, heads[1:] + [len(body)])]
    if maintainers:
        if not any(h == MAINTAINERS for h, _ in parts):
            parts.append((MAINTAINERS, []))
        parts = [(h, _add(x, maintainers) if h == MAINTAINERS else x) for h, x in parts]
    out = [""] + (intro + [""] if intro else [])
    for head, content in parts:
        out += [head, ""] + (content + [""] if content else [])
    return "\n".join(lines[:start + 1] + out + lines[end:])


def unreleased(changelog: str) -> list[str]:
    """The top-level bullets under Unreleased."""
    _, _, section = f"\n{changelog}".partition(f"\n{UNRELEASED}\n")
    return [line for line in section.split("\n## ", 1)[0].split("\n") if _BULLET.match(line)]


def problems(root: Path) -> list[str]:
    """What is wrong with the entry files under `root`."""
    out = []
    for path, text in load(root).items():
        try:
            parse(path, text)
        except ChangesError as e:
            out.append(str(e))
    folder = root / FOLDER
    if folder.is_dir():
        out += [f"{FOLDER}/{p.name}: only .md files belong here" for p in sorted(folder.iterdir()) if p.suffix != ".md"]
    return out


def collect(root: Path) -> list[str]:
    """Moves every entry file into CHANGELOG.md; returns the files it removed."""
    entries = load(root)
    if entries:
        p = root / "CHANGELOG.md"
        p.write_text(fold(p.read_text(encoding="utf-8"), entries), encoding="utf-8", newline="\n")
        for path in entries:
            (root / path).unlink()
    return list(entries)


def collect_on_main(repo: Path, token: str | None = None) -> list[str]:
    """Collects the entries of origin/main in a commit of its own and pushes that to `main`; returns the entry files.
    The checkout's files stay as they are. origin/main moves only with a push that worked, so a copy made from it
    afterwards never holds a commit that `main` doesn't have."""
    from .publish import PublishError, _Git

    git = _Git(repo, token)
    main = "refs/remotes/origin/main"
    for attempt in range(1, PUSH_TRIES + 1):
        # The full name: with fetch.prune on, Git 2.55 deletes origin/main when the source is only `main`.
        git.run("fetch", "--quiet", "origin", f"+refs/heads/main:{main}", net=True)
        head = git.run("rev-parse", main).strip()
        listed = git.run("ls-tree", "-r", "-z", "--name-only", head, "--", FOLDER).split("\0")
        entries = {p: git.run("cat-file", "blob", f"{head}:{p}") for p in listed if is_entry(p)}
        if not entries:
            return []
        text = fold(git.run("cat-file", "blob", f"{head}:CHANGELOG.md"), entries)
        with tempfile.TemporaryDirectory() as tmp:
            file = Path(tmp) / "changelog"
            file.write_bytes(text.encode("utf-8"))
            blob = git.run("hash-object", "-w", "--no-filters", "--", str(file)).strip()
            index = {"GIT_INDEX_FILE": str(Path(tmp) / "index")}
            git.run("read-tree", head, env=index)
            git.run("update-index", "--cacheinfo", f"100644,{blob},CHANGELOG.md", env=index)
            git.run("update-index", "--force-remove", "--", *entries, env=index)
            tree = git.run("write-tree", env=index).strip()
        identity = {f"GIT_{who}_{what}": value for who in ("AUTHOR", "COMMITTER") for what, value in
                    (("NAME", "Ratty123"), ("EMAIL", "11791151+Ratty123@users.noreply.github.com"))}
        commit = git.run("commit-tree", tree, "-p", head, "-m", "Collect the new changelog entries",
                         env=identity).strip()
        try:
            git.run("push", "--quiet", "origin", f"{commit}:refs/heads/main", net=True)
        except PublishError:
            # Something was merged in between: start again from the new main.
            if attempt == PUSH_TRIES:
                raise
            time.sleep(2 * attempt)
            continue
        git.run("update-ref", main, commit)
        return list(entries)
    raise AssertionError("unreachable")
