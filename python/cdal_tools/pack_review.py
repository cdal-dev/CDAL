"""Reviews of a site pack: what the mod's author checked by hand on one game build, kept for the next ones.

`"verify": "body"` turns a site off when its function's code changed since the reference build. Often the change
doesn't matter to the mod. The author compares the two versions (`cdal pack diff`) and records that the site is
fine (`cdal pack review`). That review is stored in `<pack>/reviews/<build>.json` with a fingerprint of the code
that was looked at, and it counts in two ways:

- on that build, for that address;
- on every other build where the site's signature leads to the same code (`pack.resolve` reads the reviews): the
  code the author approved is as good as the reference build's.

What a signature no longer finds is carried by comparing the two builds (`cdal pack update --from-image`): the
function matcher (match.py) says where each function went, and `Compare` checks that it is the same code, that
its calls go to the matching functions, and that the constants it reads hold the same values. Everything else
goes on a worklist with the two versions side by side. `docs/guides/PACK_REVIEWS.md` explains it to authors.
"""

from __future__ import annotations

import bisect
import difflib
import json
import re
import struct
from collections import Counter, defaultdict
from dataclasses import dataclass, field
from pathlib import Path

from . import match, pe, sourcedb
from .pack import (PackError, PackSpec, ResolveResult, _disassembler, _int, _parts, _some, _write_json,
                   body_entry, find_references, load_spec)
from .request import Functions, _insn_tokens
from .rtti import header_base

REVIEWS = "reviews"
CODE_IS_ENOUGH = 96  # bytes: a function this long with the only copy of its code is found by it alone


# --- The files ----------------------------------------------------------------------------------------

@dataclass
class Review:
    """One site the author checked on one build (or a carried copy of such a check)."""

    site: str
    rva: int
    note: str
    reviewed_on: str             # the build the author looked at
    code: dict | None = None     # pack.body_entry of its function there; None for a global or a vtable
    carried_from: str = ""       # "<build> 0x<rva>" when a comparison of two builds carried it here
    status: str = "verified"     # "resolved": carried from a value nothing had checked the code of


@dataclass
class ReviewFile:
    build: str
    pe_timestamp: int
    size_of_image: int
    reviews: dict[str, Review] = field(default_factory=dict)
    path: Path | None = None

    def is_for(self, img: pe.Image) -> bool:
        return (self.pe_timestamp, self.size_of_image) == (img.timestamp, img.size_of_image)


def load(root: Path) -> list[ReviewFile]:
    """Every review file of the pack, checked: a file that can't be read right is an error, not a skipped review."""
    out = []
    folder = Path(root) / REVIEWS
    for p in sorted(folder.glob("*.json")) if folder.is_dir() else []:
        try:
            doc = json.loads(p.read_text(encoding="utf-8-sig"))
            f = ReviewFile(str(doc["build"]), _int(doc["pe_timestamp"]), _int(doc["size_of_image"]), path=p)
            for r in doc["reviews"]:
                rev = Review(str(r["site"]), _int(r["rva"]), str(r.get("note", "")), str(r.get("reviewed_on", f.build)),
                             r.get("code"), str(r.get("carried_from", "")), str(r.get("status", "verified")))
                if rev.site in f.reviews:
                    raise ValueError(f"{rev.site} is listed twice")
                if rev.status not in ("verified", "resolved"):
                    raise ValueError(f"{rev.site}: status {rev.status!r}: use verified or resolved")
                if rev.code is not None and not (isinstance(rev.code, dict) and
                                                 {"function_offset", "size", "masked_sha256", "parts"} <= set(rev.code)):
                    raise ValueError(f"{rev.site}: its \"code\" is incomplete; record the review again")
                f.reviews[rev.site] = rev
        except (KeyError, TypeError, ValueError) as e:
            raise PackError(f"{p}: {'missing ' + str(e) if isinstance(e, KeyError) else e}") from None
        out.append(f)
    return out


def save(root: Path, f: ReviewFile) -> Path:
    folder = Path(root) / REVIEWS
    folder.mkdir(parents=True, exist_ok=True)
    rows = []
    for r in sorted(f.reviews.values(), key=lambda r: r.site):
        row = {"site": r.site, "rva": f"0x{r.rva:X}", "reviewed_on": r.reviewed_on, "note": r.note}
        if r.carried_from:
            row["carried_from"] = r.carried_from
        if r.status != "verified":
            row["status"] = r.status
        if r.code is not None:
            row["code"] = r.code
        rows.append(row)
    path = f.path or folder / f"{f.build}.json"
    _write_json(path, {"build": f.build, "pe_timestamp": f"0x{f.pe_timestamp:08X}",
                       "size_of_image": f"0x{f.size_of_image:X}", "reviews": rows})
    return path


def file_for(root: Path, img: pe.Image, build: str) -> ReviewFile:
    for f in load(root):
        if f.is_for(img):
            return f
        if f.build == build:
            raise PackError(f"{f.path} is for another exe named {build}")
    return ReviewFile(build, img.timestamp, img.size_of_image)


# --- Using them ---------------------------------------------------------------------------------------

def place(code: dict, parts: list[tuple[int, int]]) -> int | None:
    """Where the site a body entry describes is, in a function with these ranges."""
    if "part" in code:
        return parts[code["part"]][0] + code["part_offset"] if code["part"] < len(parts) else None
    return parts[0][0] + code["function_offset"]


def accepted(files: list[ReviewFile]) -> dict[str, list[Review]]:
    """Site name -> the reviews whose code counts as checked on any build, the author's own first."""
    out: dict[str, list[Review]] = defaultdict(list)
    for f in files:
        for r in f.reviews.values():
            if r.code is not None and r.status == "verified":
                out[r.site].append(r)
    for rs in out.values():
        rs.sort(key=lambda r: bool(r.carried_from))
    return dict(out)


def apply(root: Path, img: pe.Image, res: ResolveResult) -> None:
    """Puts the reviews recorded for exactly this build into `res`. A site whose code is the reference build's keeps
    what the signature found. The author's own review wins over any other result; a carried one only fills in a site
    the signatures left without a checked value. A review that doesn't fit the exe is reported and not used."""
    f = next((f for f in load(root) if f.is_for(img)), None)
    if f is None:
        return
    ids = {s.name: s for s in sourcedb.load(Path(root) / "db").symbols}
    md = funcs = None
    for r in f.reviews.values():
        s = ids.get(r.site)
        if s is None or s.retired:
            _say(res, f"`{r.site}`: reviewed, but the pack has no such site")
            continue
        if r.code is None and s.kind in ("function", "code"):
            _say(res, f"`{r.site}`: its review has no code fingerprint, so it isn't used; record it again")
            continue
        if r.code is not None:
            if md is None:
                md, funcs = _disassembler(), Functions(img)
                if md is None:
                    raise PackError("this pack has reviews: run `pip install capstone`")
            start = r.rva - r.code["function_offset"]
            here = body_entry(md, img, funcs, start, r.rva)
            if here is None or not same_code(here, r.code) or place(r.code, _parts(funcs, img, start)) != r.rva:
                _say(res, f"`{r.site}`: the code at 0x{r.rva:X} isn't the code its review was recorded for, so the "
                          "review isn't used")
                continue
        elif not img.contains(r.rva, 1):
            _say(res, f"`{r.site}`: its review's address 0x{r.rva:X} is outside the exe")
            continue
        if s.id in res.verified:
            if res.verified[s.id] != r.rva:
                _say(res, f"`{r.site}`: reviewed at 0x{r.rva:X}, but the code of the reference build is at "
                          f"0x{res.verified[s.id]:X}; that one is used")
            continue
        if r.carried_from and (s.id in res.found or s.id in res.reviewed):
            other = res.found.get(s.id, res.reviewed.get(s.id))
            if other != r.rva:
                _say(res, f"`{r.site}`: carried to 0x{r.rva:X}, but its signature finds 0x{other:X}; the signature's "
                          "is used. Check which one is right")
            continue
        found = res.found.get(s.id, res.reviewed.get(s.id, res.changed.get(s.id, res.unverified.get(s.id))))
        if found is not None and found != r.rva and not r.carried_from:
            _say(res, f"`{r.site}`: its signature finds 0x{found:X}; your review's 0x{r.rva:X} is used")
        for d in (res.found, res.changed, res.failed, res.unverified):
            d.pop(s.id, None)
        res.reviewed[s.id] = r.rva
        res.reviews[s.id] = r


def _say(res: ResolveResult, line: str) -> None:
    if line not in res.notes:
        res.notes.append(line)


def same_code(a: dict, b: dict) -> bool:
    return (a["size"], a["parts"], a["masked_sha256"]) == (b["size"], b["parts"], b["masked_sha256"])


def record(root: Path, img: pe.Image, build: str, sites: dict[str, int | None], note: str,
           res: ResolveResult) -> tuple[ReviewFile, list[Review]]:
    """The author's review of `sites` (name -> address, or None for where the signature finds it) on this build."""
    from .pack import CodeMap

    ids = {s.name: s for s in sourcedb.load(Path(root) / "db").symbols if not s.retired}
    f = file_for(root, img, build)
    md, funcs = _disassembler(), CodeMap(img)
    if md is None:
        raise PackError("reviews need the disassembler: run `pip install capstone`")
    out = []
    for name, rva in sites.items():
        s = ids.get(name)
        if s is None:
            raise PackError(f"the pack has no site {name}")
        if rva is None:
            for d in (res.changed, res.unverified, res.found, res.reviewed, res.verified):
                rva = d.get(s.id, rva) if rva is None else rva
            if rva is None:
                raise PackError(f"{name} isn't found on {build} ({res.failed.get(s.id, 'it has no signature')}): "
                                f"give its address, --site {name}=0x...")
        if not img.contains(rva, 1):
            raise PackError(f"{name}: 0x{rva:X} is outside the exe")
        code = None
        if s.kind in ("function", "code"):
            start = rva if s.kind == "function" else funcs.containing(rva)
            if s.kind == "function" and funcs.containing(rva) not in (None, rva):
                raise PackError(f"{name}: 0x{rva:X} isn't the start of a function (the one it is in starts at "
                                f"0x{funcs.containing(rva):X})")
            code = body_entry(md, img, funcs, start, rva) if start is not None else None
            if code is None:
                raise PackError(f"{name}: 0x{rva:X} is in no function the tool can read")
            if s.kind == "code" and rva not in {i.address for lo, hi in _parts(funcs, img, start)
                                                for i in _decode(md, img, lo, hi)}:
                raise PackError(f"{name}: 0x{rva:X} is not the start of an instruction")
        out.append(Review(name, rva, note, build, code))
        f.reviews[name] = out[-1]
    f.path = save(root, f)
    return f, out


# --- Comparing one function on two builds --------------------------------------------------------------

@dataclass
class Row:
    """One line of a side by side view: "=" the same, "~" changed, "-" only in the old build, "+" only in the new one."""

    tag: str
    old: object | None = None
    new: object | None = None
    why: str = ""


class Compare:
    """Two builds with their functions matched, and what is known to correspond between them."""

    def __init__(self, shared: match.Shared, known: dict[int, int] | None = None, names: tuple[dict, dict] = ({}, {})):
        self.sh = shared
        self.md = shared.md
        self.old, self.new = shared.old_img, shared.new_img
        self.of, self.nf = shared.old_codemap, shared.new_codemap
        self.known = known or {}          # old address -> new address, functions and globals
        self.names = names                # address -> name, per build
        self.globals: dict[int, Counter] = defaultdict(Counter)
        self._rows: dict[tuple[int, int], list[Row]] = {}
        self._entries: dict[tuple[int, int], dict | None] = {}
        self._sizes: dict[int, dict[int, list[int]]] = {}

    def entry(self, img: pe.Image, start: int) -> dict | None:
        key = (id(img), start)
        if key not in self._entries:
            self._entries[key] = body_entry(self.md, img, self.of if img is self.old else self.nf, start, start)
        return self._entries[key]

    def insns(self, img: pe.Image, start: int) -> list:
        funcs = self.of if img is self.old else self.nf
        return [i for lo, hi in _parts(funcs, img, start) for i in _decode(self.md, img, lo, hi)]

    def same(self, f: int, g: int) -> bool:
        a, b = self.entry(self.old, f), self.entry(self.new, g)
        return a is not None and b is not None and same_code(a, b)

    # What a function's relative operands lead to

    def target(self, img: pe.Image, insn) -> tuple[int, bool] | None:
        """(address, whether the instruction jumps or calls there) of a relative operand."""
        from capstone import x86
        t = match.rip_target(insn)
        if t is not None:
            return t, False
        if insn.mnemonic.startswith(("call", "j")) and insn.operands and insn.operands[0].type == x86.X86_OP_IMM:
            return insn.operands[0].imm, True
        return None

    def _inside(self, img: pe.Image, start: int, t: int) -> tuple[int, int] | None:
        for k, (lo, hi) in enumerate(_parts(self.of if img is self.old else self.nf, img, start)):
            if lo <= t < hi:
                return k, t - lo
        return None

    def _section(self, img: pe.Image, t: int):
        return next((s for s in img.sections if s.rva <= t < s.rva + s.size), None)

    def difference(self, f: int, g: int, x, y) -> str:
        """Why two instructions with the same masked bytes don't do the same, or "". A target nothing is known
        about is no difference: the bytes decide."""
        a, b = _imm64(x), _imm64(y)
        if a != b and not (_in_image(self.old, a) and _in_image(self.new, b)):
            return f"the constant {a:#x} is now {b:#x}"
        ta, tb = self.target(self.old, x), self.target(self.new, y)
        if ta is None or tb is None:
            return "" if ta is tb else "one of them has a relative operand"
        a, b = ta[0], tb[0]
        ia, ib = self._inside(self.old, f, a), self._inside(self.new, g, b)
        if ia is not None or ib is not None:
            return "" if ia == ib else "it leads to another place in the function"
        want = self.known.get(a)
        if want is not None:
            return "" if want == b else f"it used {self.name(0, a)}, which is 0x{want:X} now"
        sa, sb = self._section(self.old, a), self._section(self.new, b)
        if (sa is None) != (sb is None) or (sa is not None and sa.executable != sb.executable):
            return "it leads to another section"
        if sa is None:
            return ""
        if sa.executable:
            if self.of.containing(a) != a:
                return ""
            p = self.sh.matching.pairs.get(a)
            if p is None or p.new == b or match._rank(match._pair_confidence(p)) < 3:
                return ""
            return "" if self.same(a, b) else f"it used {self.name(0, a)}, which is 0x{p.new:X} now"
        if sa.writable or sb.writable:
            if a != b or sa.writable != sb.writable:
                self.globals[a][b] += 1
            return "" if sa.writable == sb.writable else "it leads to another section"
        return "" if self._same_constant(a, b, x) else f"the constant it reads at 0x{a:X} is different at 0x{b:X}"

    def _same_constant(self, a: int, b: int, insn) -> bool:
        """Whether read-only data an instruction uses is the same: a number it reads, or a string whose address it
        takes. Pointers and tables are not compared; they hold addresses, which differ in any case."""
        from capstone import x86
        da, db = self.old.data, self.new.data
        if insn.mnemonic == "lea":
            m, n = match._STRING.match(da, a, a + 513), match._STRING.match(db, b, b + 513)
            return (m is None) == (n is None) and (m is None or m.group() == n.group())
        size = next((o.size for o in insn.operands if o.type == x86.X86_OP_MEM and o.mem.base == x86.X86_REG_RIP), 0)
        if insn.mnemonic.startswith(("call", "jmp")) or size not in (1, 2, 4, 8, 16, 32):
            return True
        va, vb = da[a:a + size], db[b:b + size]
        if va == vb or size != 8:
            return va == vb
        return all(_pointer(img, struct.unpack("<Q", v)[0]) for img, v in ((self.old, va), (self.new, vb)))

    def name(self, side: int, rva: int) -> str:
        n = self.names[side].get(rva)
        return f"{n} (0x{rva:X})" if n else f"0x{rva:X}"

    # Side by side

    def rows(self, f: int, g: int) -> list[Row]:
        """The two versions' instructions, aligned. Every range of both functions, in order."""
        hit = self._rows.get((f, g))
        if hit is not None:
            return hit
        a, b = self.insns(self.old, f), self.insns(self.new, g)
        ka, kb = [tuple(_insn_tokens(i)) for i in a], [tuple(_insn_tokens(i)) for i in b]
        lead = 0
        while lead < min(len(ka), len(kb)) and ka[lead] == kb[lead]:
            lead += 1
        tail = 0
        while tail < min(len(ka), len(kb)) - lead and ka[-1 - tail] == kb[-1 - tail]:
            tail += 1
        ma, mb = ka[lead:len(ka) - tail], kb[lead:len(kb) - tail]
        # difflib is quadratic: for a very big function, let it leave common instructions out of its index
        ops = difflib.SequenceMatcher(None, ma, mb, autojunk=len(ma) * len(mb) > 25_000_000).get_opcodes()
        spans = [("equal", 0, lead, 0, lead)]
        spans += [(t, i1 + lead, i2 + lead, j1 + lead, j2 + lead) for t, i1, i2, j1, j2 in ops]
        spans += [("equal", len(a) - tail, len(a), len(b) - tail, len(b))]
        out: list[Row] = []
        for tag, i1, i2, j1, j2 in spans:
            if tag == "equal":
                for x, y in zip(a[i1:i2], b[j1:j2]):
                    why = self._difference_in_changed(f, g, x, y)
                    out.append(Row("~" if why else "=", x, y, why))
                continue
            n = min(i2 - i1, j2 - j1)
            out += [Row("~", x, y) for x, y in zip(a[i1:i1 + n], b[j1:j1 + n])]
            out += [Row("-", x) for x in a[i1 + n:i2]] + [Row("+", None, y) for y in b[j1 + n:j2]]
        self._rows[f, g] = out
        return out

    def _difference_in_changed(self, f: int, g: int, x, y) -> str:
        """`difference`, except that a jump inside the function may cover another distance: other code moved."""
        why = self.difference(f, g, x, y)
        if why == "it leads to another place in the function" and not self.same(f, g):
            ta, tb = self.target(self.old, x), self.target(self.new, y)
            if self._inside(self.old, f, ta[0]) is not None and self._inside(self.new, g, tb[0]) is not None:
                return ""
        return why

    def side_by_side(self, f: int, g: int, changes: bool = True, around: int | None = None, context: int = 2,
                     limit: int | None = None) -> list[str]:
        rows = self.rows(f, g)
        keep = range(len(rows))
        if around is not None:
            at = next((n for n, r in enumerate(rows) if r.old is not None
                       and r.old.address <= around < r.old.address + r.old.size), 0)
            keep = range(max(0, at - 20), min(len(rows), at + 21))
        elif changes:
            near = {k for n, r in enumerate(rows) if r.tag != "=" for k in range(n - context, n + context + 1)}
            keep = sorted(k for k in near if 0 <= k < len(rows))
        out, last = [], None
        for n in keep:
            if limit is not None and len(out) >= limit:
                left = sum(1 for k in keep if k >= n and rows[k].tag != "=")
                out.append(f"... ({left} more lines that differ; `cdal pack diff` shows them all)")
                break
            if last is not None and n != last + 1:
                out.append("  ...")
            last = n
            r = rows[n]
            out.append((f"{r.tag} {self._text(0, r.old):<64} | {self._text(1, r.new)}"
                        + (f"   ; {r.why}" if r.why else "")).rstrip())
        return out

    def _text(self, side: int, insn) -> str:
        if insn is None:
            return ""
        t = self.target(self.old if side == 0 else self.new, insn)
        name = self.names[side].get(t[0]) if t else None
        return f"{insn.address:08X} {insn.mnemonic} {insn.op_str}" + (f" <{name}>" if name else "")

    # Where a function went

    def twins(self, img: pe.Image, start: int) -> list[int]:
        """The functions of the new build (`img` the new one) or the old one with the same masked code as the old
        build's function at `start`: the code itself says where it is, when there is one."""
        pattern = self._pattern(start)
        if pattern is None:
            return []
        rx, size, count = pattern
        funcs = self.of if img is self.old else self.nf
        prog = self.sh.old_prog if img is self.old else self.sh.new_prog
        if self.of.bounds(start) is None:
            return [x for x in funcs.leaves if rx.match(img.data, x, x + size)
                    and img.data[x + size:x + size + 2] == b"\xCC\xCC"]
        by = self._sizes.get(id(img))
        if by is None:
            by = self._sizes[id(img)] = defaultdict(list)
            for s, n in prog.size.items():
                by[n].append(s)
        first = self.of.parts(start)[0]
        n = first[1] - first[0]
        hits = []
        for s in by.get(size, ()):
            b = funcs.bounds(s)
            if b is not None and b[1] - b[0] == n and rx.match(img.data, s, s + n) and len(funcs.parts(s)) == count:
                a = self.entry(self.old, start)
                e = self.entry(img, s)
                if a is not None and e is not None and same_code(a, e):
                    hits.append(s)
        return hits

    def _pattern(self, start: int):
        """(regular expression for the first range's masked bytes, size of the whole function, number of ranges)."""
        parts = _parts(self.of, self.old, start)
        if not parts:
            return None
        lo, hi = parts[0]
        out, pos = [], lo
        for i in self.md.disasm(self.old.data[lo:hi], lo):
            out += [b"." if t is None else re.escape(bytes([t])) for t in _insn_tokens(i)]
            pos = i.address + i.size
        out += [re.escape(bytes([c])) for c in self.old.data[pos:hi]]
        return re.compile(b"".join(out), re.S), sum(b - a for a, b in parts), len(parts)

    def leads_to(self, f: int, refs: list) -> int | None:
        """Where a function went, by the vtable slots that hold it and the calls in `refs` (for a function outside the
        exception table, which the matcher doesn't cover). None when nothing says, or when they disagree."""
        votes: set[int] = set()
        for at, _off, _len, branch in refs[:64]:
            user = self.sh.old_prog.containing(at)
            if not branch or user is None or user not in self.sh.matching.pairs:
                continue
            s = match.map_site(self.md, self.sh.matching, user, at)
            if s.new is None or s.how == "repeated instruction":
                continue
            insn = next(self.md.disasm(self.new.data[s.new:s.new + 15], s.new, 1), None)
            t = self.target(self.new, insn) if insn is not None else None
            if t is not None and t[1]:
                votes.add(t[0])
        for at in self.of.holders(f)[:16]:
            n = self.slot(at)
            if n is not None:
                votes.add(struct.unpack_from("<Q", self.new.data, n)[0] - header_base(self.new))
        return votes.pop() if len(votes) == 1 else None

    def confirmed(self, f: int, g: int) -> bool:
        """Whether a function with the same code calls at least one function known to be the matching one."""
        for x, y in zip(self.insns(self.old, f), self.insns(self.new, g)):
            a, b = self.target(self.old, x), self.target(self.new, y)
            if a and b and a[0] != f:
                p = self.sh.matching.pairs.get(a[0])
                if self.known.get(a[0]) == b[0] or (p is not None and p.new == b[0] and match._pair_confidence(p) == "high"):
                    return True
        return False

    def slot(self, at: int) -> int | None:
        """The address of the vtable slot that corresponds to the one at `at`, for a class with RTTI."""
        table = self._table(at)
        if table is None:
            return None
        c, k, slot = table
        maps = match.vtable_slot_map(self.sh.old_prog, self.sh.new_prog, c.type, self.md)
        s = maps[k].get(slot) if k < len(maps) else None
        if s is None or not s.confident:
            return None
        return match._class(self.sh.new_prog, c.type).vtables[k].rva + 8 * s.new

    def _table(self, at: int):
        if not hasattr(self, "_tables"):
            self._tables = sorted(((v.rva, v.rva + 8 * v.slots, n, c) for c in match._classes(self.sh.old_prog)
                                   for n, v in enumerate(c.vtables)), key=lambda t: t[0])
            self._table_starts = [t[0] for t in self._tables]
        i = bisect.bisect_right(self._table_starts, at) - 1
        if i < 0 or not at < self._tables[i][1] or (at - self._tables[i][0]) % 8:
            return None
        lo, _, k, c = self._tables[i]
        return c, k, (at - lo) // 8


def _decode(md, img: pe.Image, lo: int, hi: int) -> list:
    """The instructions in a range, going on after a byte that isn't one (data between code)."""
    out = []
    while lo < hi:
        got = list(md.disasm(img.data[lo:hi], lo))
        out += got
        lo = got[-1].address + got[-1].size + 1 if got else lo + 1  # past the end when all of it decoded
    return out


def _imm64(insn) -> int | None:
    return struct.unpack_from("<Q", insn.bytes, insn.imm_offset)[0] if insn.imm_size == 8 else None


def _in_image(img: pe.Image, v: int | None) -> bool:
    return v is not None and 0 <= v - header_base(img) < img.size_of_image


def _pointer(img: pe.Image, v: int) -> bool:
    """An address in this exe or a Windows DLL (a dump's import table), or an import's file offset (an exe's)."""
    return _in_image(img, v) or v < img.size_of_image or 0x7FF000000000 <= v < 0x800000000000


# --- Carrying -----------------------------------------------------------------------------------------

@dataclass
class Carried:
    """What comparing two builds said about one site the signatures left open."""

    site: str
    kind: str
    status: str                  # carried | changed | unsure | lost
    old: int
    new: int | None = None
    why: str = ""
    func: tuple[int, int] | None = None    # the two function starts, for a side by side view


@dataclass
class CarryResult:
    old_build: str
    new_build: str
    sites: list[Carried] = field(default_factory=list)
    skipped: list[str] = field(default_factory=list)      # had no usable value on the old build either

    def of(self, status: str) -> list[Carried]:
        return [c for c in self.sites if c.status == status]


def old_values(root: Path, spec: PackSpec, img: pe.Image) -> tuple[str, dict[int, tuple[int, str]], dict[str, Review]]:
    """(name, values, reviews) of the build `img` is, as the pack knows it."""
    db = sourcedb.load(Path(root) / "db")
    b = next((b for b in db.builds if (b.pe_timestamp, b.size_of_image) == (img.timestamp, img.size_of_image)), None)
    if b is None:
        raise PackError("the pack has no addresses for the game version of --from-image yet: run `pack update` with "
                        "that exe first, or use the exe of its reference build " + spec.build)
    values = {sid: (v.value, v.status) for sid, v in b.values.items()}
    reviews: dict[str, Review] = {}
    ids = {s.name: s.id for s in db.symbols}
    for f in load(root):
        if f.is_for(img):
            reviews = f.reviews
            for r in reviews.values():
                if r.site in ids and values.get(ids[r.site], (0, ""))[1] != "verified":
                    values[ids[r.site]] = (r.rva, r.status)
    return b.build, values, reviews


def known_pairs(db, old_img: pe.Image, new_img: pe.Image) -> tuple[dict[int, int], dict[int, str], dict[int, str]]:
    """CDAL's own IDs with a value on both builds: old address -> new address, and each build's names."""
    sides = []
    for img in (old_img, new_img):
        b = next((b for b in db.builds if (b.pe_timestamp, b.size_of_image) == (img.timestamp, img.size_of_image)), None)
        sides.append({} if b is None else b.values)
    ids = db.by_id()
    kinds = ("function", "code", "data", "vtable")
    names = [{v.value: ids[i].name for i, v in vals.items() if i in ids and ids[i].kind in kinds} for vals in sides]
    pairs = {sides[0][i].value: sides[1][i].value for i in sides[0].keys() & sides[1].keys()
             if i in ids and ids[i].kind in kinds}
    return pairs, names[0], names[1]


def compare_builds(root: Path, old_img: pe.Image, new_img: pe.Image, res: ResolveResult | None = None, cdal_db=None,
                   log=None, shared: match.Shared | None = None,
                   ) -> tuple[Compare, str, dict[int, tuple[int, str]], dict[str, Review]]:
    """Both builds matched, with the pack's and CDAL's own addresses as extra evidence."""
    if _disassembler() is None:
        raise PackError("comparing two builds needs the disassembler: run `pip install capstone numpy`")
    spec = load_spec(Path(root) / "pack.json")
    if (old_img.timestamp, old_img.size_of_image) == (new_img.timestamp, new_img.size_of_image):
        raise PackError("--from-image and --image are the same game version")
    old_name, values, reviews = old_values(root, spec, old_img)
    known, on, nn = known_pairs(cdal_db, old_img, new_img) if cdal_db is not None else ({}, {}, {})
    names = {s.id: s.name for s in sourcedb.load(Path(root) / "db").symbols}
    on.update({v: names[i] for i, (v, _) in values.items() if i in names})
    if res is not None:
        sure = {**res.verified, **res.reviewed}
        known.update({values[i][0]: v for i, v in sure.items() if i in values})
        nn.update({v: names[i] for d in (res.found, res.unverified, res.changed, sure) for i, v in d.items()})
    if shared is None:
        shared = match.Shared.build(old_img, new_img, log=log)
        shared.matching = match.extend(shared.matching, sorted(known.items()), log=None)
    return Compare(shared, known, (on, nn)), old_name, values, reviews


def carry(root: Path, old_img: pe.Image, new_img: pe.Image, new_build: str, res: ResolveResult, cdal_db=None,
          log=None, shared: match.Shared | None = None) -> tuple[CarryResult, Compare | None]:
    """Looks for every site `res` left without a checked value, by comparing this build with one the pack has values
    for, and records what carried in `reviews/<new build>.json`. The author's own reviews there are never touched."""
    db = sourcedb.load(Path(root) / "db")
    open_ = {**res.changed, **res.unverified, **{i: None for i in res.failed}}
    ids = db.by_id()
    old_name, values, reviews = old_values(root, load_spec(Path(root) / "pack.json"), old_img)
    # A site no signature could be written for has a value only where the author reviewed it.
    open_.update({s.id: None for s in db.symbols
                  if not s.signatures and not s.retired and s.id in values and s.id not in res.reviewed})
    if not open_:
        return CarryResult(old_name, new_build), None
    cmp = compare_builds(root, old_img, new_img, res, cdal_db, log, shared)[0]
    out = CarryResult(old_name, new_build)
    todo = {}
    for i in sorted(open_):
        if i in values:
            todo[i] = values[i]
        else:
            out.skipped.append(ids[i].name)
    want = {v for i, (v, _) in todo.items() if ids[i].kind == "data"}
    want |= {f for i, (v, _) in todo.items() if ids[i].kind in ("function", "code")
             and (f := cmp.of.containing(v)) is not None and cmp.of.bounds(f) is None}
    refs = find_references(cmp.md, old_img, want) if want else {}
    for i, (v, _) in todo.items():
        s = ids[i]
        c = (_carry_code if s.kind in ("function", "code") else _carry_data)(cmp, s, v, open_[i], refs)
        out.sites.append(c)
    _check_globals(cmp, out)

    spec = load_spec(Path(root) / "pack.json")
    f = file_for(root, new_img, new_build)
    by_name = {s.name: s.id for s in db.symbols}
    wrote = False
    for c in out.of("carried"):
        if c.site in f.reviews and not f.reviews[c.site].carried_from:
            continue
        r = reviews.get(c.site)
        code = None
        if c.func is not None:
            code = body_entry(cmp.md, new_img, cmp.nf, c.func[1], c.new)
        f.reviews[c.site] = Review(
            c.site, c.new, r.note if r else f"The same code as on {old_name}.", r.reviewed_on if r else spec.build, code,
            f"{old_name} 0x{c.old:X}", values[by_name[c.site]][1])
        wrote = True
    if wrote:
        save(root, f)
    return out, cmp


def _carry_code(cmp: Compare, s, v: int, signature: int | None, refs: dict) -> Carried:
    f = v if s.kind == "function" else cmp.of.containing(v)
    here = body_entry(cmp.md, cmp.old, cmp.of, f, v) if f is not None else None
    if here is None:
        return Carried(s.name, s.kind, "lost", v, why="its function on the old build can't be read")
    leaf = cmp.of.bounds(f) is None
    # What says where it is now: the function matcher, what leads to it, its own code, the site's signature.
    says: dict[str, int] = {}
    pair = cmp.sh.matching.pairs.get(f)
    sure = False
    if pair is not None:
        conf = match._pair_confidence(pair)
        sure = conf == "high"
        if match._rank(conf) >= 2:
            says["its callers and callees"] = pair.new
    held = cmp.leads_to(f, refs.get(f, []) if leaf else [])
    if held is not None:
        says["what points to it" if not leaf else "what leads to it"] = held
        sure = True
    same_old, same_new = cmp.twins(cmp.old, f), cmp.twins(cmp.new, f)
    if len(same_old) == len(same_new) == 1:
        says["its code"] = same_new[0]
        # A short function's code is no name: a handler that calls slot 87 becomes the only copy of the one that
        # used to call slot 87. It needs a call to a function known to be the same, or something else that agrees.
        sure = sure or here["size"] >= CODE_IS_ENOUGH or cmp.confirmed(f, same_new[0])
    if signature is not None:
        at = cmp.nf.containing(signature) if s.kind == "code" else signature
        if at is not None:
            says["its signature"] = at
    if not says:
        why = ("no function on the new build has the same code or the same callers" if not same_new else
               "other functions have the same code, and nothing tells them apart")
        if pair is not None:
            return Carried(s.name, s.kind, "unsure", v, None, "only a weak match: " + match._describe(pair), (f, pair.new))
        return Carried(s.name, s.kind, "lost", v, why=why)
    if len(set(says.values())) > 1:
        return Carried(s.name, s.kind, "unsure", v, None, "; ".join(f"{k} says 0x{a:X}" for k, a in says.items()),
                       (f, next(iter(says.values()))))
    g = next(iter(says.values()))
    parts = _parts(cmp.nf, cmp.new, g)
    if not cmp.same(f, g):
        at = g if s.kind == "function" else match.map_site(cmp.md, cmp.sh.matching, f, v).new if pair is not None \
            and pair.new == g else signature
        return Carried(s.name, s.kind, "changed", v, at, "", (f, g))
    new = place(here, parts)
    bad = [r for r in cmp.rows(f, g) if r.tag != "="]
    if bad:
        return Carried(s.name, s.kind, "changed", v, new, "the same instructions, but " + bad[0].why, (f, g))
    if not sure and len(says) < 2:
        n = len(same_new)
        return Carried(s.name, s.kind, "unsure", v, new, f"the same code, but only {next(iter(says))} says so, and "
                       + ("the function is too short to tell by that" if n == 1 else f"{n} functions have that code"),
                       (f, g))
    return Carried(s.name, s.kind, "carried", v, new, "found by " + " and ".join(says), (f, g))


def _carry_data(cmp: Compare, s, v: int, signature: int | None, refs: dict) -> Carried:
    at = cmp.slot(v) if s.kind == "data" else None
    if at is not None:
        why = "the same slot of its class's vtable"
    else:
        r = match.find_vtable(cmp.sh.matching, v)
        if r.value is None and s.kind == "data":
            r = match.find_data(cmp.md, cmp.sh.matching, v, refs)
        if r.value is None:
            return Carried(s.name, s.kind, "lost", v, why=r.evidence)
        at, why = r.value, r.evidence
        if r.confidence != "high":
            return Carried(s.name, s.kind, "unsure", v, at, why)
    if signature is not None and signature != at:
        return Carried(s.name, s.kind, "unsure", v, None, f"{why} says 0x{at:X}; its signature says 0x{signature:X}")
    sec = cmp._section(cmp.old, v)
    if s.kind == "data" and sec is not None and not sec.writable and cmp.of.is_code_pointer(v):
        a = struct.unpack_from("<Q", cmp.old.data, v)[0] - header_base(cmp.old)
        b = struct.unpack_from("<Q", cmp.new.data, at)[0] - header_base(cmp.new)
        p = cmp.sh.matching.pairs.get(a)
        if not cmp.nf.is_code_pointer(at) or not (cmp.known.get(a) == b or (p is not None and p.new == b)
                                                  or cmp.same(a, b)):
            return Carried(s.name, s.kind, "changed", v, at, f"it held a pointer to {cmp.name(0, a)} and now holds one "
                           f"to 0x{b:X}, which isn't known to be the same function")
    return Carried(s.name, s.kind, "carried", v, at, why)


def _check_globals(cmp: Compare, out: CarryResult) -> None:
    """A global the compared functions don't agree on: a function that says otherwise than the others is not carried."""
    wrong = {(a, b) for a, c in cmp.globals.items() if len(c) > 1 for b, n in c.items() if n < max(c.values())}
    tied = {a for a, c in cmp.globals.items() if len(c) > 1 and list(c.values()).count(max(c.values())) > 1}
    if not wrong and not tied:
        return
    for c in out.of("carried"):
        if c.func is None:
            continue
        for r in cmp.rows(*c.func):
            ta, tb = cmp.target(cmp.old, r.old), cmp.target(cmp.new, r.new)
            if ta and tb and ((ta[0], tb[0]) in wrong or ta[0] in tied):
                c.status, c.why = "unsure", (f"the same code, but it uses 0x{tb[0]:X} where other functions say "
                                             f"0x{ta[0]:X} went elsewhere")
                break


def carry_report(pack: str, out: CarryResult, cmp: Compare | None) -> str:
    """Markdown: what carried, and each site that needs a look with its two versions side by side."""
    done, look = out.of("carried"), [c for c in out.sites if c.status != "carried"]
    text = [f"## Compared with game build {out.old_build}", "",
            f"- {len(done)} of the {len(out.sites) + len(out.skipped)} sites without a checked value carried over: "
            f"unchanged since {out.old_build}",
            f"- {len(look)} need a look"]
    if out.skipped:
        text.append(f"- {len(out.skipped)} had no value on {out.old_build} either: " + _some(out.skipped))
    text.append("")
    if done:
        text += ["### Carried", ""] + [f"- `{c.site}` at `0x{c.new:X}` (was `0x{c.old:X}`): {c.why}" for c in done] + [""]
    if not look:
        return "\n".join(text)
    text += ["### Needs a look", "", "On the left the old build, on the right the new one: `~` changed, `-` only in the "
             "old one, `+` only in the new one. When your mod is fine with the difference, record it:", "",
             "```", f"python -m cdal_tools pack review {pack} --image <new exe> --site <name>=<address> --note \"why\"",
             "```", ""]
    groups: dict[object, list[Carried]] = {}
    for c in look:
        groups.setdefault(c.func if c.status == "changed" and c.func else c.site, []).append(c)
    for key, cs in groups.items():
        heads = {"changed": "code changed", "unsure": "found, but not for certain", "lost": "not found"}
        for c in cs:
            text.append(f"- `{c.site}` (was `0x{c.old:X}`" + (f", now probably `0x{c.new:X}`" if c.new is not None else "")
                        + f"): {heads[c.status]}" + (f": {c.why}" if c.why else ""))
        text.append("")
        if isinstance(key, tuple) and cmp is not None:
            rows = cmp.rows(*key)
            same = sum(r.tag == "=" for r in rows)
            text += [f"  Function `0x{key[0]:X}`, now `0x{key[1]:X}`: {same} of {len(rows)} lines are the same.", "", "  ```"]
            text += ["  " + line for line in cmp.side_by_side(*key, limit=60)] + ["  ```", ""]
    return "\n".join(text)


def diff(root: Path, old_img: pe.Image, new_img: pe.Image, sites: dict[str, int | None], cdal_db=None,
         all_lines: bool = False, log=None, shared: match.Shared | None = None) -> str:
    """The functions of `sites` (name -> address on the new build, or None to look for it) on both builds, side by side."""
    from .pack import resolve

    root = Path(root)
    ids = {s.name: s for s in sourcedb.load(root / "db").symbols if not s.retired}
    for name in sites:
        if name not in ids:
            raise PackError(f"the pack has no site {name}")
        if ids[name].kind not in ("function", "code"):
            raise PackError(f"{name} is a {ids[name].kind} site: only code can be shown side by side")
    res = resolve(root / "db", new_img)
    cmp, old_name, values, _ = compare_builds(root, old_img, new_img, res, cdal_db, log, shared)
    out = []
    for name, at in sites.items():
        s = ids[name]
        if s.id not in values:
            raise PackError(f"{name} has no address on {old_name}")
        v = values[s.id][0]
        f = v if s.kind == "function" else cmp.of.containing(v)
        if f is None:
            raise PackError(f"{name}: 0x{v:X} is in no function the tool can read on {old_name}")
        signature = next((d[s.id] for d in (res.verified, res.reviewed, res.changed, res.unverified, res.found)
                          if s.id in d), None)
        if at is not None:
            g, how = cmp.nf.containing(at), "the address you gave"
        else:
            c = _carry_code(cmp, s, v, signature, {f: find_references(cmp.md, old_img, {f})[f]}
                            if cmp.of.bounds(f) is None else {})
            g, how = (c.func[1], c.why or "matched") if c.func else (None, c.why)
        if g is None:
            raise PackError(f"{name} isn't found on the new build ({how}): give its address, --site {name}=0x...")
        rows = cmp.rows(f, g)
        same = sum(r.tag == "=" for r in rows)
        verdict = "the same code" if cmp.same(f, g) and same == len(rows) else f"{same} of {len(rows)} lines are the same"
        out += [f"{name}: 0x{f:X} on {old_name}, 0x{g:X} on the new build ({how}): {verdict}", ""]
        if all_lines or same < len(rows):
            out += cmp.side_by_side(f, g, changes=not all_lines) + [""]
    return "\n".join(out).rstrip()
