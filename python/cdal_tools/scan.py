"""Runs every signature of a list of symbols against one image: natively with cdal-resolve when it is built
(native.py), else in Python, spread over worker processes or with an index of the code.

The Python path gives exactly what `resolve_signature` gives one signature at a time; only the time changes. On
1.0.0.3840 (2.06.00) a resolve in one process took about 85 minutes, most of it in byte patterns that no longer
match (each scanned all the code) and in str signatures (each scanned all the code for the lea that loads its
string). Each worker loads the image itself and resolves whole symbols; with numpy, one process with the byte
index (byteindex.py) and the RTTI index (pattern.RttiIndex) is faster.
"""

from __future__ import annotations

import json
import os
import sys
import time
from concurrent.futures import ProcessPoolExecutor
from pathlib import Path

from . import byteindex, pe
from .pattern import (Pattern, PatternError, Resolution, is_rtti, is_str, parse_ops, prefetch_strings,
                      resolve_signature, use_rtti_index)

Job = tuple[int, list[tuple[str, list[str] | str, int | None]]]  # (id, [(pattern, ops, index), ...])

_img: pe.Image | None = None
_allow_hooked = True


def default_jobs() -> int:
    return max(1, (os.cpu_count() or 2) - 1)


def plan_workers() -> int:
    """With numpy, one process with the byte index is fastest: the index takes a GB or more, so it isn't built
    in every worker. Without numpy, one worker per core, less one."""
    return 1 if byteindex.np is not None else default_jobs()


def _resolve_job(img: pe.Image, job: Job, allow_hooked: bool = True) -> list[Resolution]:
    return [resolve_signature(img, pattern, parse_ops(ops), index, allow_hooked=allow_hooked)
            for pattern, ops, index in job[1]]


def _init(path: str, texts: list[str], allow_hooked: bool) -> None:
    global _img, _allow_hooked
    _img = pe.load_image(path)
    _allow_hooked = allow_hooked
    prefetch_strings(_img, texts)


def _work(job: Job) -> list[Resolution]:
    assert _img is not None
    return _resolve_job(_img, job, _allow_hooked)


class Progress:
    """One line every few seconds: how many IDs are done, the time so far and an estimate of what's left.

    With `file`, it also keeps a JSON status there, about once a second: the phase, the counts, every failure
    with its reason and the last IDs resolved. The file is replaced whole (written next to it, then renamed), so
    a reader never sees half of it. cdal-resolve writes the same fields while it runs."""

    def __init__(self, total: int, every: float = 5.0, out=None, file: str | Path | None = None,
                 image: str = ""):
        self.total, self.every, self.out = total, every, out or sys.stdout
        self.file, self.image = (Path(file) if file else None), image
        self.start = self.last = self.last_file = time.monotonic()
        self.phase, self.done, self.ok = "starting", 0, 0
        self.resolve_start: float | None = None
        self.failures: list[dict] = []
        self.recent: list[dict] = []

    def set_phase(self, phase: str) -> None:
        self.phase = phase
        print(f"  ...   [{time.monotonic() - self.start:6.1f} s] {phase}", file=self.out, flush=True)
        self._write(force=True)

    def note(self, sid: int, name: str, ok: bool, detail: str) -> None:
        """One ID's result, for the status file."""
        self.ok += ok
        item = {"id": sid, "name": name, "ok": ok, "detail": detail}
        if not ok:
            self.failures.append(item)
        self.recent = (self.recent + [item])[-30:]

    def update(self, done: int) -> None:
        self.done = done
        if self.phase != "resolving":
            self.phase = "resolving"
            self.resolve_start = time.monotonic()  # the estimate leaves out the indexing before it
        now = time.monotonic()
        self._write(force=done >= self.total)
        if done < self.total and now - self.last < self.every:
            return
        self.last = now
        took = now - self.start
        left = self._left(now)
        pct = 100 * done // self.total if self.total else 100
        print(f"  ...   {pct:>3}% ({done}/{self.total} IDs), {_mmss(took)} so far"
              + (f", about {_mmss(left)} left" if done < self.total and left is not None else ""),
              file=self.out, flush=True)

    def _left(self, now: float) -> int | None:
        """Seconds left at the rate since resolving began (the first ID started the clock)."""
        if self.resolve_start is None or self.done < 2:
            return None
        return round((now - self.resolve_start) / (self.done - 1) * (self.total - self.done))

    def finish(self) -> None:
        self.phase = "done"
        self.done = self.total
        self._write(force=True)

    def _write(self, force: bool = False) -> None:
        if not self.file:
            return
        now = time.monotonic()
        if not force and now - self.last_file < 1.0:
            return
        self.last_file = now
        took = now - self.start
        doc = {"image": self.image, "phase": self.phase, "done": self.done, "total": self.total, "ok": self.ok,
               "failed": len(self.failures), "elapsed_s": round(took),
               "left_s": self._left(now),
               "failures": self.failures, "recent": self.recent, "updated": time.time()}
        try:
            self.file.parent.mkdir(parents=True, exist_ok=True)
            tmp = self.file.with_suffix(".tmp")
            tmp.write_text(json.dumps(doc), encoding="utf-8")
            os.replace(tmp, self.file)
        except OSError:
            pass  # a window reading it can hold it open for a moment; the next write catches up


def _mmss(s: float) -> str:
    s = int(s + 0.5)
    return f"{s // 60}:{s % 60:02d}"


def _prefetch_anchors(index: byteindex.ByteIndex, jobs: list[Job]) -> None:
    """Looks up, in one pass over the code the index leaves out, every anchor run the jobs' byte patterns use."""
    if not index.unindexed:
        return
    keys = set()
    for _, sigs in jobs:
        for text, _, _ in sigs:
            if is_rtti(text) or is_str(text):
                continue
            try:
                plan = index.plan(Pattern.parse(text).tokens)
            except PatternError:
                continue
            if plan is not None:
                keys.update(k for _, k in plan[1])
    index.prefetch_keys(keys)


def resolve_symbols(img: pe.Image, path: str | Path | None, jobs: list[Job], workers: int = 0,
                    progress: Progress | None = None, min_parallel: int = 64, allow_hooked: bool = True):
    """Yields (id, results) for each job, in the order given. Fewer than `min_parallel` jobs run in this
    process: starting workers costs more than a small database's scans."""
    texts = [p for _, sigs in jobs for p, _, _ in sigs]
    workers = workers or plan_workers()
    phase = progress.set_phase if progress else (lambda _: None)
    if workers <= 1 or len(jobs) < max(2, min_parallel) or not path:
        index = None
        had_rtti = hasattr(img, "rtti_index")
        try:
            if len(jobs) >= min_parallel and byteindex.np is not None:
                fresh = byteindex.active_for(img.data) is None
                phase("indexing the code")
                index = byteindex.use(img)
                if index is not None:
                    phase(f"indexed {index.indexed_bytes >> 20} MB; looking up the patterns' anchors in the "
                          f"{sum(b - a for a, b in index.unindexed) >> 20} MB left out")
                    _prefetch_anchors(index, jobs)
                if not fresh:
                    index = None  # the caller's index: the caller clears it
                if not had_rtti:
                    phase("indexing RTTI")
                    use_rtti_index(img)
            phase("finding the strings that str signatures name")
            prefetch_strings(img, texts)
            phase("resolving")
            for n, job in enumerate(jobs, 1):
                yield job[0], _resolve_job(img, job, allow_hooked)
                if progress:
                    progress.update(n)
        finally:
            if index is not None:
                byteindex.release(index)  # it holds a GB or more
            if not had_rtti:
                img.__dict__.pop("rtti_index", None)
        return
    phase(f"starting {workers} worker processes")
    with ProcessPoolExecutor(max_workers=workers, initializer=_init,
                             initargs=(str(path), texts, allow_hooked)) as ex:
        for n, (job, results) in enumerate(zip(jobs, ex.map(_work, jobs, chunksize=4)), 1):
            yield job[0], results
            if progress:
                progress.update(n)


def signature_results(db, img: pe.Image, path: str | Path | None, symbols, allow_hooked: bool = True,
                      native=None, workers: int = 0, progress: Progress | None = None,
                      log=print) -> dict[int, list[Resolution]]:
    """Every signature of each of `symbols` (sourcedb.Symbol, with signatures) resolved on its own: ID -> results,
    in the order of its signatures. `native` is cdal-resolve's path, False for Python only, or None to find it
    (native.find_resolver, unless CDAL_PYTHON_ONLY is set)."""
    from . import native as native_mod

    symbols = [s for s in symbols if s.signatures]
    if native is None:
        native = False if native_mod.python_only() else native_mod.find_resolver()
    if native and path:
        try:
            got = native_mod.run(native, path, db, img, allow_hooked=allow_hooked,
                                 progress_file=progress.file if progress else None, log=log)
            out = {s.id: list(got[s.id]) for s in symbols}
            stale_sigs = [(s, i) for s in symbols for i, r in enumerate(out[s.id])
                          if not r.ok and r.error.startswith("bad recipe op")]
            if stale_sigs:
                stale_ids = sorted({s.id for s, _ in stale_sigs})
                log(f"warning: {native} rejected recipe ops in {len(stale_ids)} ID(s) (rebuild cdal-resolve); "
                    f"re-resolving those {len(stale_sigs)} signature(s) in Python")
                prefetch_strings(img, [s.signatures[i].pattern for s, i in stale_sigs])
                for s, i in stale_sigs:
                    g = s.signatures[i]
                    try:
                        ops = parse_ops(g.ops)
                    except PatternError:
                        continue
                    out[s.id][i] = resolve_signature(img, g.pattern, ops, g.index, allow_hooked=allow_hooked)
            return out
        except native_mod.NativeError as e:
            log(f"warning: {e}; using the Python scanner")
    jobs = [(s.id, [(g.pattern, g.ops, g.index) for g in s.signatures]) for s in symbols]
    workers = workers or plan_workers()
    log(f"resolving {len(jobs)} IDs in Python with {workers} worker process{'es' if workers > 1 else ''}")
    return dict(resolve_symbols(img, path, jobs, workers, progress, allow_hooked=allow_hooked))
