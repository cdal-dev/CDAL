"""Verify downloaded data releases and project only public receipts into the Hub.

The work repository's data-delivery branch contains one JSON file. Its generation is the
last commit changing release inputs, so unrelated pushes leave receipts valid. The private
commit, logs, branch names and unmatched records must never be copied into Pages.
"""
from __future__ import annotations

from datetime import datetime, timezone
import hashlib
import json
import os
from pathlib import Path
import re
import subprocess
import sys
import tempfile
import time
from urllib.error import HTTPError
from urllib.request import Request, urlopen

BRANCH = "data-delivery"
BUILD = re.compile(r"[0-9]{1,5}(?:\.[0-9]{1,5}){3}")
SHA = re.compile(r"[0-9a-f]{40}")
DIGEST = re.compile(r"[0-9a-f]{64}")


def generation(root: Path) -> str:
    value = subprocess.check_output(
        ["git", "-C", str(root), "log", "-1", "--format=%H", "--", "db/builds/*.json", "db/symbols/*.json"],
        text=True).strip()
    if not SHA.fullmatch(value):
        raise ValueError("No data revision")
    return value


def receipt(build: str, record: dict | None) -> dict:
    """Strict field projection. Never serialize the raw ledger or unchecked GitHub data."""
    if not BUILD.fullmatch(build):
        raise ValueError("Invalid game build")
    result = {"build": build, "state": "unknown"}
    if not isinstance(record, dict) or record.get("build") != build:
        return result
    state = record.get("state")
    if state in ("checking", "publishing", "failed"):
        return {**result, "state": state}
    if state != "available" or not all(isinstance(record.get(k), str) and pattern.fullmatch(record[k])
                                       for k, pattern in (("revision", SHA), ("zip_sha256", DIGEST),
                                                          ("catalog_sha256", DIGEST))):
        return result
    return {**result, "state": "available", **{k: record[k] for k in ("revision", "zip_sha256", "catalog_sha256")}}


def last_verified(build: str, record: dict | None) -> dict | None:
    """The newest receipt with both hashes that a record holds: its own, or the one it kept while a refresh runs or
    after one failed."""
    if not isinstance(record, dict):
        return None
    for candidate in (record, record.get("last")):
        row = receipt(build, candidate)
        if row["state"] == "available":
            return row
    return None


def _waiting(build: str, state: str, record: dict | None) -> dict:
    """A record in `state` that keeps the last verified receipt of `record`: until the release is replaced, players
    can still download what that receipt describes."""
    last = last_verified(build, record)
    return {"build": build, "state": state, **({"last": last} if last else {})}


def read_ledger(root: Path, repository: str, token: str, *, allow_stale_publishing: bool = False) -> dict:
    request = Request(f"https://api.github.com/repos/{repository}/contents/delivery.json?ref={BRANCH}",
                      headers={"Authorization": "Bearer " + token, "Accept": "application/vnd.github.raw+json"})
    with urlopen(request, timeout=30) as response:
        doc = json.loads(response.read(16384))
    if isinstance(doc, dict) and doc.get("repository") == os.environ.get("PUBLIC_REPO", "") and isinstance(doc.get("records"), dict):
        if doc.get("generation") == generation(root):
            return doc["records"]
        if allow_stale_publishing:
            # A newer db/ commit just landed on main and Data release hasn't finished refreshing the new
            # generation yet: the old hashes say nothing about the new data, only what was there before it.
            return {b: _waiting(b, "publishing", r) for b, r in doc["records"].items() if BUILD.fullmatch(b)}
    return {}


def project(data: dict, builds: list[str], records: dict) -> None:
    """Overlay delivery on the compatibility snapshot without changing the catalog or BSX gates."""
    game = data["latest_game"]
    latest = game["version"]
    visible = [receipt(b, records.get(b)) for b in builds if BUILD.fullmatch(b)]
    for row in visible:
        refresh = (records.get(row["build"]) or {}).get("refresh")
        if row["state"] == "available" and refresh in ("publishing", "failed", "unknown"):
            row["refresh"] = refresh  # the files are out and checked, but newer data for this build isn't yet
    if not BUILD.fullmatch(latest):
        return
    if latest not in builds:
        state = "checking" if game.get("patch_day") in ("running", "failed", "finished") else "unknown"
        visible.insert(0, {"build": latest, "state": state})
    state = next(r["state"] for r in visible if r["build"] == latest)
    data["delivery"] = visible
    game["delivery"] = state
    if state != "available":
        game.update(cdal_update_pending=True, repairs_in_progress=False)


ASSET_TRIES = 3      # GitHub answers a request without a sign-in with an error now and then
RECHECK_AFTER = (10, 30, 60)  # seconds; right after an upload GitHub can still describe the files it replaced


def still_published(record: dict) -> bool:
    """Check that the previously downloaded assets still exist on the public release. A release that is gone is an
    answer; any other failure is tried again before it counts."""
    for attempt in range(1, ASSET_TRIES + 1):
        try:
            return _assets_match(record)
        except (OSError, ValueError) as exc:
            if attempt == ASSET_TRIES or (isinstance(exc, HTTPError) and exc.code == 404):
                raise
            time.sleep(5 * attempt)
    raise AssertionError("unreachable")


def _assets_match(record: dict) -> bool:
    build = record["build"]
    tag = f"data-{build}"
    request = Request(f"https://api.github.com/repos/cdal-dev/CDAL/releases/tags/{tag}",
                      headers={"Accept": "application/vnd.github+json"})
    with urlopen(request, timeout=15) as response:
        release = json.loads(response.read(1024 * 1024))
    if (not isinstance(release, dict) or release.get("tag_name") != tag or release.get("draft") is not False
            or not isinstance(release.get("assets"), list)):
        return False
    for name, key in ((f"CDAL-data-{build}.zip", "zip_sha256"), ("ids.json.gz", "catalog_sha256")):
        assets = [a for a in release["assets"] if isinstance(a, dict) and a.get("name") == name]
        if (len(assets) != 1 or assets[0].get("state") != "uploaded"
                or assets[0].get("digest") != "sha256:" + record[key]):
            return False
    return True


def apply_to_site(data: dict, builds: list[str], root: Path) -> None:
    try:
        # Never project a work-repository SHA, even if a private installation lacks a public mirror.
        records = (read_ledger(root, os.environ["GITHUB_REPOSITORY"], os.environ["GH_TOKEN"],
                               allow_stale_publishing=True)
                   if os.environ.get("PUBLIC_REPO") == "cdal-dev/CDAL" else {})
    except (OSError, ValueError, subprocess.SubprocessError):
        print("::warning::Delivery state unreadable. Showing unknown until the next refresh.")
        records = {}
    unconfirmed = {}
    for build in builds:
        if not BUILD.fullmatch(build):
            continue
        state = receipt(build, records.get(build))["state"]
        row = last_verified(build, records.get(build))
        if row is None:
            continue
        try:
            if still_published(row):
                # A refresh that runs or failed leaves the files it hasn't replaced: say those are available.
                records[build] = row if state == "available" else {**row, "refresh": state}
                continue
        except (OSError, ValueError):
            pass
        if state == "available":
            unconfirmed[build] = row
    # Data release downloaded these files and checked them, and this build often starts seconds later. One answer that
    # doesn't match is no proof that they are gone, so ask again before the Hub says anything about them.
    for seconds in RECHECK_AFTER:
        if not unconfirmed:
            break
        print("Asking GitHub again about the files for " + ", ".join(unconfirmed))
        time.sleep(seconds)
        for build, row in list(unconfirmed.items()):
            try:
                if _assets_match(row):
                    records[build] = unconfirmed.pop(build)
            except (OSError, ValueError):
                pass
    for build in unconfirmed:
        print(f"::warning::Could not confirm public assets for {build}. Showing unknown.")
        records.pop(build, None)
    project(data, builds, records)


def public_rows(text: str) -> list[dict]:
    """The rows of a published delivery.json, field by field like `receipt`."""
    try:
        doc = json.loads(text)
    except ValueError:
        return []
    rows = []
    for raw in doc if isinstance(doc, list) else []:
        if not isinstance(raw, dict) or not isinstance(raw.get("build"), str) or not BUILD.fullmatch(raw["build"]):
            continue
        row = receipt(raw["build"], raw)
        if row["state"] == "available" and raw.get("refresh") in ("publishing", "failed", "unknown"):
            row["refresh"] = raw["refresh"]
        rows.append(row)
    return rows


def _downloadable(row: dict | None) -> bool:
    try:
        return bool(row) and row["state"] == "available" and still_published(row)
    except (OSError, ValueError):
        return False


def newest_rows(ours: list[dict], live: list[dict]) -> list[dict]:
    """`ours`, the rows a site build made, with the ones `live` (the published file) knows better. Data release writes
    the live file itself, right after an upload, so it can be ahead of a site build that began before: the files that
    are out now decide."""
    there = {r["build"]: r for r in live}
    out = []
    for row in ours:
        other = there.get(row["build"])
        same = other and all(other.get(k) == row.get(k) for k in ("state", "zip_sha256", "catalog_sha256"))
        out.append(other if other and not same and not _downloadable(row) and _downloadable(other) else row)
    return out


STATUS_REPO = "cdal-dev/status"
PUSH_TRIES = 5


def publish(builds: list[str], verified: dict[str, dict], repository: str, token: str) -> bool:
    """Write the receipts of a data release into delivery.json of the public status repository, and nothing else there.
    The player updater and CDAL Studio compare a download with that file, so it has to change together with the
    release: the full site is built on the automation PC, where it can wait behind other jobs. A build of `builds`
    without a receipt becomes `failed` when the files its row describes are gone. True when something was pushed."""
    from .publish import PublishError, _Git, remote_url

    with tempfile.TemporaryDirectory() as tmp:
        repo = Path(tmp) / "status"
        _Git(Path(tmp), token).run("clone", "--quiet", "--depth", "1", "--no-checkout", "--branch", "main",
                                   remote_url(repository), str(repo), net=True)
        git = _Git(repo, token)
        for attempt in range(1, PUSH_TRIES + 1):
            head = git.run("rev-parse", "refs/remotes/origin/main").strip()
            before = public_rows(git.run("show", f"{head}:delivery.json", check=False))
            rows = {r["build"]: r for r in before}
            for b in builds:
                if b in verified:
                    rows[b] = verified[b]
                elif b in rows and rows[b]["state"] == "available" and not _downloadable(rows[b]):
                    rows[b] = {"build": b, "state": "failed"}
            after = sorted(rows.values(), key=lambda r: tuple(map(int, r["build"].split("."))), reverse=True)
            if after == before:
                print("The public delivery.json already says so.")
                return False
            file = Path(tmp) / "delivery.json"
            file.write_text(json.dumps(after, sort_keys=True) + "\n", encoding="utf-8", newline="\n")
            blob = git.run("hash-object", "-w", "--", str(file)).strip()
            git.run("read-tree", head)
            git.run("update-index", "--add", "--cacheinfo", f"100644,{blob},delivery.json")
            identity = {f"GIT_{who}_{what}": value for who in ("AUTHOR", "COMMITTER") for what, value in
                        (("NAME", "Ratty123"), ("EMAIL", "11791151+Ratty123@users.noreply.github.com"))}
            commit = git.run("commit-tree", git.run("write-tree").strip(), "-p", head, "-m",
                             "Data for " + ", ".join(builds), env=identity).strip()
            try:
                git.run("push", "--quiet", "origin", f"{commit}:refs/heads/main", net=True)
                print("Published delivery.json for " + ", ".join(builds))
                return True
            except PublishError:
                # The site was published in between: start again from its commit.
                if attempt == PUSH_TRIES:
                    raise
                time.sleep(2 * attempt)
                # The full name: with fetch.prune on, Git 2.55 deletes origin/main when the source is only `main`.
                git.run("fetch", "--quiet", "--depth", "1", "origin", "+refs/heads/main:refs/remotes/origin/main",
                        net=True)
    raise AssertionError("unreachable")


def _sha(path: Path) -> str:
    return hashlib.sha256(path.read_bytes()).hexdigest()


def verify(build: str, revision: str) -> dict:
    """Download both public assets afresh. A tag or a successful upload alone is insufficient."""
    if not BUILD.fullmatch(build) or not SHA.fullmatch(revision):
        raise ValueError("Invalid release identity")
    tag = f"data-{build}"
    archive = f"CDAL-data-{build}.zip"
    names = (archive, "ids.json.gz")
    with tempfile.TemporaryDirectory() as tmp:
        subprocess.run(["gh", "release", "download", tag, "--dir", tmp, "--pattern", archive, "--pattern",
                        names[1]], check=True, timeout=180)
        release = json.loads(subprocess.check_output(
            ["gh", "api", f"repos/{os.environ.get('GH_REPO') or os.environ['GITHUB_REPOSITORY']}/releases/tags/{tag}"],
            timeout=30))
        if release.get("tag_name") != tag or release.get("draft") is not False:
            raise ValueError(f"{tag} is not published")
        hashes = []
        for name in names:
            expected = _sha(Path(name))
            assets = [a for a in release["assets"] if a["name"] == name]
            if (len(assets) != 1 or assets[0].get("state") != "uploaded"
                    or assets[0].get("digest") != "sha256:" + expected or _sha(Path(tmp) / name) != expected):
                raise ValueError(f"{tag}: {name} has not been verified")
            hashes.append(expected)
    return receipt(build, {"build": build, "state": "available", "revision": revision,
                           "zip_sha256": hashes[0], "catalog_sha256": hashes[1]})


def _api(method: str, path: str, body: dict) -> dict:
    url = f"repos/{os.environ['GITHUB_REPOSITORY']}/git/{path}"
    return json.loads(subprocess.check_output(["gh", "api", "--method", method, url, "--input", "-"],
                                              input=json.dumps(body).encode(), timeout=45))


def save_ledger(doc: dict) -> None:
    """Publish a single-file, parentless tree. The data-release workflow serializes writers."""
    tree = _api("POST", "trees", {"tree": [{"path": "delivery.json", "mode": "100644", "type": "blob",
                                            "content": json.dumps(doc, sort_keys=True)}]})
    commit = _api("POST", "commits", {"message": "Data delivery status", "tree": tree["sha"], "parents": []})
    ref = f"heads/{BRANCH}"
    try:
        _api("PATCH", f"refs/{ref}", {"sha": commit["sha"], "force": True})
    except subprocess.CalledProcessError:
        # The first publication creates this branch. Failure on an existing branch must stop the job.
        _api("POST", "refs", {"ref": f"refs/{ref}", "sha": commit["sha"]})


def main(args: list[str]) -> None:
    step, *builds = args
    folder = Path(os.environ["RUNNER_TEMP"]) / "cdal-delivery"
    if step == "verify":
        build, revision = builds
        result = verify(build, revision)
        print(f"{datetime.now(timezone.utc).isoformat()} Verified both downloads for {build}.")
        (folder / f"{build}.json").write_text(json.dumps(result), encoding="utf-8")
        return
    if not builds or any(not BUILD.fullmatch(b) for b in builds):
        raise ValueError("Invalid data release selection")
    path = folder / "pending.json"
    if step == "publish":
        repository, token = os.environ.get("STATUS_REPO", ""), os.environ.get("STATUS_REPO_TOKEN", "")
        if not repository:
            print("No STATUS_REPO: there is no public status to update.")
            return
        if repository != STATUS_REPO or os.environ.get("PUBLIC_REPO") != "cdal-dev/CDAL":
            raise SystemExit(f"STATUS_REPO must be {STATUS_REPO} and PUBLIC_REPO cdal-dev/CDAL; nothing published")
        if not token:
            raise SystemExit("STATUS_REPO_TOKEN is missing; the public delivery.json still describes the old files")
        verified = {}
        for b in builds:
            file = folder / f"{b}.json"
            row = receipt(b, json.loads(file.read_text(encoding="utf-8")) if file.is_file() else None)
            if row["state"] == "available":
                verified[b] = row
        publish(builds, verified, repository, token)
    elif step == "begin":
        folder.mkdir()
        root = Path.cwd()
        try:
            records = read_ledger(root, os.environ["GITHUB_REPOSITORY"], os.environ["GH_TOKEN"])
            if not records:
                # The data changed since the last run. The builds this run doesn't publish keep their last receipt.
                before = read_ledger(root, os.environ["GITHUB_REPOSITORY"], os.environ["GH_TOKEN"],
                                     allow_stale_publishing=True)
                records = {b: _waiting(b, "unknown", r) for b, r in before.items()}
        except OSError as exc:
            if getattr(exc, "code", None) != 404:
                raise
            records = {}
        for b in builds:
            records[b] = _waiting(b, "publishing", records.get(b))
        doc = {"repository": os.environ.get("PUBLIC_REPO", ""), "generation": generation(root), "records": records}
        save_ledger(doc)
        path.write_text(json.dumps(doc), encoding="utf-8")
    elif step == "record":
        # Immediately publish a single verified build's receipt (newest build first) before older builds finish.
        if not path.is_file():
            return
        doc = json.loads(path.read_text(encoding="utf-8"))
        changed = False
        for b in builds:
            file = folder / f"{b}.json"
            if not file.is_file():
                continue
            result = receipt(b, json.loads(file.read_text(encoding="utf-8")))
            if result["state"] == "available":
                doc["records"][b] = result
                changed = True
        if changed:
            save_ledger(doc)
            path.write_text(json.dumps(doc), encoding="utf-8")
    elif step == "finish":
        doc = json.loads(path.read_text(encoding="utf-8"))
        failed = []
        for b in builds:
            file = folder / f"{b}.json"
            result = receipt(b, json.loads(file.read_text(encoding="utf-8")) if file.exists() else None)
            if result["state"] != "available":
                failed.append(b)
                result = _waiting(b, "failed", doc["records"].get(b))
            doc["records"][b] = result
        save_ledger(doc)
        if failed:
            raise SystemExit("Delivery unverified for " + ", ".join(failed))
    else:
        raise ValueError("Unknown delivery step")


if __name__ == "__main__":
    main(sys.argv[1:])
