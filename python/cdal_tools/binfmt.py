"""Reader and writer for the compiled .cdal runtime format (docs/reference/FORMAT.md)."""

from __future__ import annotations

import struct
from dataclasses import dataclass, field

MAGIC = b"CDAL"
FORMAT = 1
HEADER = struct.Struct("<4sHHIIIIIIII24s")  # 64 bytes
ENTRY = struct.Struct("<IBBHIIQ")  # 24 bytes
SIG = struct.Struct("<IIiI")  # 16 bytes
ADAPTER_HEADER = struct.Struct("<4sIII")  # 16 bytes
ADAPTER_REC = struct.Struct("<IIBBBBBBBB16s")  # 32 bytes
assert HEADER.size == 64 and ENTRY.size == 24 and SIG.size == 16
assert ADAPTER_HEADER.size == 16 and ADAPTER_REC.size == 32

FLAG_HAS_VALUES = 1 << 0
FLAG_RUNTIME = 1 << 1
FLAG_CHECKED_IDS = 1 << 2
FLAG_BSX_CHECKED = 1 << 3  # BSX was checked in game on this build (build file `bsx_checked`)
FLAG_HAS_ADAPTERS = 1 << 4  # ADPT chunk present between Signatures and Strings
FLAG_HAS_CONTRACTS = 1 << 5  # CTRT chunk present at the end of Strings

KINDS = {"unknown": 0, "function": 1, "data": 2, "vtable": 3, "offset": 4, "code": 5}
STATUSES = {"missing": 0, "resolved": 1, "verified": 2, "scanned": 3, "adapted": 4}
ADAPTER_KINDS = {
    "insert_arg": 1,
    "move_arg": 2,
    "drop_arg": 3,
    "return_ptr_to_value": 4,
    "reg_alias": 5,
    "return_address_map": 6,
}
ADAPTER_KIND_NAMES = {v: k for k, v in ADAPTER_KINDS.items()}
ADAPTER_FLAG_CHECKED = 1 << 0
ADAPTER_FLAG_RETURNS_OUT_PTR = 1 << 1
ADAPTER_FLAG_SOURCE_CONST = 1 << 2
ADAPTER_FLAG_SCALAR_TO_OUT_PTR = 1 << 3

ADAPTER_REGS = {
    "rax": 0, "rcx": 1, "rdx": 2, "rbx": 3, "rsp": 4, "rbp": 5, "rsi": 6, "rdi": 7,
    "r8": 8, "r9": 9, "r10": 10, "r11": 11, "r12": 12, "r13": 13, "r14": 14, "r15": 15,
    **{f"xmm{i}": 16 + i for i in range(16)},
    "rflags": 32,
}
ADAPTER_REG_NAMES = {v: k for k, v in ADAPTER_REGS.items()}
KIND_NAMES = {v: k for k, v in KINDS.items()}
STATUS_NAMES = {v: k for k, v in STATUSES.items()}


@dataclass
class Sig:
    pattern: str
    recipe: str
    index: int = -1


@dataclass
class Entry:
    id: int
    name: str
    kind: str
    status: str = "missing"
    value: int = 0
    sigs: list[Sig] = field(default_factory=list)


@dataclass
class Adapter:
    id: int
    target_id: int
    kind: str
    flags: int = 0
    old_arity: int = 0
    param_a: int = 0
    param_b: int = 0
    payload: bytes = b"\x00" * 16


def _validate_adapter(ad: Adapter, entry_map: dict[int, Entry], checked_set: set[int] | None = None) -> None:
    if ad.kind not in ADAPTER_KINDS:
        raise ValueError(f"adapter {ad.id}: unknown kind {ad.kind!r}")
    if ad.id <= 0 or ad.id > 0xFFFFFFFF or ad.target_id <= 0 or ad.target_id > 0xFFFFFFFF or ad.id == ad.target_id:
        raise ValueError(f"adapter {ad.id}: invalid id or target_id")
    if len(ad.payload) != 16:
        raise ValueError(f"adapter {ad.id}: payload must be 16 bytes")
    old_e = entry_map.get(ad.id)
    tgt_e = entry_map.get(ad.target_id)
    if old_e is None or tgt_e is None:
        raise ValueError(f"adapter {ad.id}: missing old or target entry")
    if old_e.status != "missing" or old_e.sigs:
        raise ValueError(f"adapter {ad.id}: old entry must be missing with no signatures")
    if tgt_e.status not in ("resolved", "verified"):
        raise ValueError(f"adapter {ad.id}: target {ad.target_id} must be resolved or verified")
    want_kind = "function" if ADAPTER_KINDS[ad.kind] <= 4 else "code"
    if old_e.kind != want_kind or tgt_e.kind != want_kind:
        raise ValueError(f"adapter {ad.id}: kind mismatch for {ad.kind}")
    if ad.kind == "insert_arg":
        if ad.flags & ~(ADAPTER_FLAG_CHECKED | ADAPTER_FLAG_RETURNS_OUT_PTR | ADAPTER_FLAG_SOURCE_CONST):
            raise ValueError(f"adapter {ad.id}: invalid flags")
        if ad.old_arity > 8 or ad.param_a > ad.old_arity or ad.param_a >= 8 or ad.param_b not in (1, 2, 4, 8):
            raise ValueError(f"adapter {ad.id}: invalid insert_arg parameters")
        if (ad.flags & ADAPTER_FLAG_SOURCE_CONST) and (ad.flags & ADAPTER_FLAG_RETURNS_OUT_PTR):
            raise ValueError(f"adapter {ad.id}: const insert_arg cannot set returns_out_ptr")
        if ad.payload[8:] != b"\x00" * 8:
            raise ValueError(f"adapter {ad.id}: non-zero trailing payload")
    elif ad.kind == "move_arg":
        if ad.flags & ~ADAPTER_FLAG_CHECKED or not 1 <= ad.old_arity <= 8 or ad.param_a != 0 or ad.param_b != 0:
            raise ValueError(f"adapter {ad.id}: invalid move_arg parameters")
        perm = list(ad.payload[:ad.old_arity])
        if sorted(perm) != list(range(ad.old_arity)) or ad.payload[ad.old_arity:] != b"\x00" * (16 - ad.old_arity):
            raise ValueError(f"adapter {ad.id}: move_arg payload must be a bijection")
    elif ad.kind == "drop_arg":
        if ad.flags & ~ADAPTER_FLAG_CHECKED or not 1 <= ad.old_arity <= 8 or ad.param_a >= ad.old_arity or ad.param_b != 0:
            raise ValueError(f"adapter {ad.id}: invalid drop_arg parameters")
        if ad.payload[8:] != b"\x00" * 8:
            raise ValueError(f"adapter {ad.id}: non-zero trailing payload")
    elif ad.kind == "return_ptr_to_value":
        if ad.flags & ~(ADAPTER_FLAG_CHECKED | ADAPTER_FLAG_SCALAR_TO_OUT_PTR) or ad.old_arity > 8:
            raise ValueError(f"adapter {ad.id}: invalid return_ptr_to_value flags or arity")
        if ad.param_a >= 4 or ad.param_b not in (1, 2, 4, 8):
            raise ValueError(f"adapter {ad.id}: invalid return_ptr_to_value parameters")
        if ad.flags & ADAPTER_FLAG_SCALAR_TO_OUT_PTR:
            if ad.old_arity < 1 or ad.param_a >= ad.old_arity:
                raise ValueError(f"adapter {ad.id}: scalar_to_out_ptr out_pos out of range")
        elif ad.param_a > ad.old_arity:
            raise ValueError(f"adapter {ad.id}: out_ptr_to_scalar out_pos out of range")
        if ad.payload != b"\x00" * 16:
            raise ValueError(f"adapter {ad.id}: non-zero payload")
    elif ad.kind == "reg_alias":
        if ad.flags & ~ADAPTER_FLAG_CHECKED or ad.old_arity != 0 or not 1 <= ad.param_a <= 8 or ad.param_b != 0:
            raise ValueError(f"adapter {ad.id}: invalid reg_alias parameters")
        _validate_reg_pairs(ad.id, ad.param_a, ad.payload)
    elif ad.kind == "return_address_map":
        if ad.flags & ~ADAPTER_FLAG_CHECKED or ad.old_arity != 0 or not 1 <= ad.param_a <= 15 or ad.param_b > 8:
            raise ValueError(f"adapter {ad.id}: invalid return_address_map parameters")
        _validate_reg_pairs(ad.id, ad.param_b, ad.payload)
    if checked_set is not None and (ad.flags & ADAPTER_FLAG_CHECKED) and ad.target_id not in checked_set:
        raise ValueError(f"adapter {ad.id}: checked adapter target {ad.target_id} is not in checked_ids")


def _validate_reg_pairs(aid: int, count: int, payload: bytes) -> None:
    olds: set[int] = set()
    news: set[int] = set()
    for i in range(count):
        o, n = payload[2 * i], payload[2 * i + 1]
        if o > 32 or n > 32 or (o < 16) != (n < 16) or (o == 32) != (n == 32) or o in olds or n in news:
            raise ValueError(f"adapter {aid}: invalid or duplicate register alias")
        olds.add(o)
        news.add(n)
    if payload[2 * count:] != b"\x00" * (16 - 2 * count):
        raise ValueError(f"adapter {aid}: non-zero trailing alias payload")


@dataclass
class CdalFile:
    build: str
    pe_timestamp: int
    size_of_image: int
    flags: int
    entries: list[Entry]
    checked_ids: list[int] = field(default_factory=list)
    adapters: list[Adapter] = field(default_factory=list)
    contracts: dict[str, int] = field(default_factory=dict)  # subject -> contract number


def write(f: CdalFile) -> bytes:
    if len(f.build.encode()) > 23:
        raise ValueError("build name longer than 23 bytes")
    strings = bytearray()
    offsets: dict[str, int] = {}

    def intern(s: str) -> int:
        if s not in offsets:
            offsets[s] = len(strings)
            strings.extend(s.encode() + b"\0")
        return offsets[s]

    entries = sorted(f.entries, key=lambda e: e.id)
    entry_map = {e.id: e for e in entries}
    ebytes = bytearray()
    sbytes = bytearray()
    nsig = 0
    for e in entries:
        if not 0 < e.id <= 0xFFFFFFFF:
            raise ValueError(f"bad id {e.id}")
        ebytes += ENTRY.pack(e.id, KINDS[e.kind], STATUSES[e.status], len(e.sigs), intern(e.name), nsig,
                             e.value & 0xFFFFFFFFFFFFFFFF)
        for s in e.sigs:
            sbytes += SIG.pack(intern(s.pattern), intern(s.recipe), s.index, 0)
            nsig += 1
    checked = sorted(f.checked_ids)
    available = {e.id for e in entries if e.status in ("resolved", "verified")}
    if len(set(checked)) != len(checked) or any(i not in available for i in checked):
        raise ValueError("checked IDs must be unique stored values")
    if checked and not f.flags & FLAG_HAS_VALUES:
        raise ValueError("checked IDs require a build database")
    adapters = sorted(f.adapters, key=lambda a: a.id)
    if adapters and not f.flags & FLAG_HAS_VALUES:
        raise ValueError("adapters require a build database")
    seen_adpt: set[int] = set()
    checked_set = set(checked)
    abytes = bytearray()
    if adapters:
        abytes += ADAPTER_HEADER.pack(b"ADPT", 1, len(adapters), 0)
        for a in adapters:
            if a.id in seen_adpt:
                raise ValueError(f"duplicate adapter {a.id}")
            seen_adpt.add(a.id)
            _validate_adapter(a, entry_map, checked_set)
            abytes += ADAPTER_REC.pack(a.id, a.target_id, ADAPTER_KINDS[a.kind], a.flags, a.old_arity,
                                       a.param_a, a.param_b, 0, 0, 0, a.payload)
    for a in adapters:
        if a.target_id in seen_adpt:
            raise ValueError(f"adapter {a.id}: target {a.target_id} cannot also be adapted")
    entries_off = HEADER.size
    sigs_off = entries_off + len(ebytes)
    strings_off = sigs_off + len(sbytes) + len(abytes)
    if f.contracts:
        # Inside the string table, at its end: a cdal.dll from before contract numbers reads strings only by offset and
        # refuses any other new place in the file.
        if not f.flags & FLAG_HAS_VALUES or any(not 0 < n <= 0xFFFFFFFF for n in f.contracts.values()):
            raise ValueError("contract numbers require a build database and count from 1")
        rows = b"".join(struct.pack("<II", intern(k), f.contracts[k]) for k in sorted(f.contracts, key=str.encode))
        strings += struct.pack("<4sII", b"CTRT", 1, len(f.contracts)) + rows + struct.pack("<I", len(rows) + 16)
    trailer = struct.pack("<4sII", b"CHKD", 1, len(checked)) + b"".join(struct.pack("<I", i) for i in checked) if checked else b""
    flags = (f.flags & ~(FLAG_CHECKED_IDS | FLAG_HAS_ADAPTERS | FLAG_HAS_CONTRACTS)) | (FLAG_CHECKED_IDS if checked else 0) | (FLAG_HAS_ADAPTERS if adapters else 0) \
        | (FLAG_HAS_CONTRACTS if f.contracts else 0)
    header = HEADER.pack(MAGIC, FORMAT, flags, f.pe_timestamp, f.size_of_image, len(entries), entries_off,
                         nsig, sigs_off, strings_off, len(strings), f.build.encode().ljust(24, b"\0"))
    return bytes(header + ebytes + sbytes + abytes + strings + trailer)


def read(data: bytes) -> CdalFile:
    if len(data) < HEADER.size:
        raise ValueError("not a CDAL database")
    (magic, fmt, flags, ts, soi, n, eoff, nsig, soff, stoff, stsize, build) = HEADER.unpack_from(data)
    if magic != MAGIC:
        raise ValueError("not a CDAL database")
    if fmt != FORMAT:
        raise ValueError(f"unsupported CDAL format {fmt}")
    strings = data[stoff : stoff + stsize]

    def s(off: int) -> str:
        end = strings.index(b"\0", off)
        return strings[off:end].decode()

    sigs = []
    for i in range(nsig):
        p, r, idx, _ = SIG.unpack_from(data, soff + i * SIG.size)
        sigs.append(Sig(s(p), s(r), idx))
    entries = []
    for i in range(n):
        eid, kind, status, count, name, first, value = ENTRY.unpack_from(data, eoff + i * ENTRY.size)
        if first > nsig or count > nsig - first:
            raise ValueError(f"entry {eid}: signatures {first}..{first + count} are outside the table of {nsig}")
        entries.append(Entry(eid, s(name), KIND_NAMES.get(kind, "unknown"), STATUS_NAMES.get(status, "missing"),
                             value, sigs[first : first + count]))
    entry_map = {e.id: e for e in entries}
    checked = []
    if flags & FLAG_CHECKED_IDS:
        at = stoff + stsize
        if at + 12 > len(data):
            raise ValueError("truncated checked-ID trailer")
        magic, version, count = struct.unpack_from("<4sII", data, at)
        if magic != b"CHKD" or version != 1 or count > n or at + 12 + count * 4 != len(data):
            raise ValueError("invalid checked-ID trailer")
        checked = list(struct.unpack_from(f"<{count}I", data, at + 12))
        available = {e.id for e in entries if e.status in ("resolved", "verified")}
        if not flags & FLAG_HAS_VALUES or checked != sorted(set(checked)) or any(i not in available for i in checked):
            raise ValueError("checked IDs must be sorted unique stored values")
    adapters: list[Adapter] = []
    if flags & FLAG_HAS_ADAPTERS:
        if not flags & FLAG_HAS_VALUES:
            raise ValueError("adapters require a build database")
        at = soff + nsig * SIG.size
        if at + ADAPTER_HEADER.size > stoff:
            raise ValueError("truncated adapter chunk")
        amagic, aversion, acount, ares = ADAPTER_HEADER.unpack_from(data, at)
        if amagic != b"ADPT" or aversion != 1 or ares != 0 or acount > n or at + ADAPTER_HEADER.size + acount * ADAPTER_REC.size != stoff:
            raise ValueError("invalid adapter chunk")
        checked_set = set(checked)
        seen_ids: set[int] = set()
        prev_id = 0
        for i in range(acount):
            aid, tid, akind, aflags, oarity, pa, pb, r0, r1, r2, payload = ADAPTER_REC.unpack_from(
                data, at + ADAPTER_HEADER.size + i * ADAPTER_REC.size)
            if (r0 | r1 | r2) != 0 or aid <= prev_id:
                raise ValueError("adapters must be sorted with strictly increasing IDs")
            if akind not in ADAPTER_KIND_NAMES:
                raise ValueError(f"unknown adapter kind {akind}")
            ad = Adapter(aid, tid, ADAPTER_KIND_NAMES[akind], aflags, oarity, pa, pb, payload)
            _validate_adapter(ad, entry_map, checked_set)
            adapters.append(ad)
            seen_ids.add(aid)
            prev_id = aid
        for ad in adapters:
            if ad.target_id in seen_ids:
                raise ValueError(f"adapter {ad.id}: target {ad.target_id} cannot also be adapted")
    contracts: dict[str, int] = {}
    if flags & FLAG_HAS_CONTRACTS:
        size = struct.unpack_from("<I", strings, stsize - 4)[0] if stsize >= 16 else 0
        if not 16 <= size <= stsize or (size - 16) % 8 or not flags & FLAG_HAS_VALUES:
            raise ValueError("invalid contract chunk")
        cmagic, version, count = struct.unpack_from("<4sII", strings, stsize - size)
        if cmagic != b"CTRT" or version != 1 or count != (size - 16) // 8:
            raise ValueError("invalid contract chunk")
        for i in range(count):
            name, number = struct.unpack_from("<II", strings, stsize - size + 12 + i * 8)
            contracts[s(name)] = number
        if list(contracts) != sorted(contracts, key=str.encode) or len(contracts) != count or 0 in contracts.values():
            raise ValueError("contract numbers must be sorted, unique and count from 1")
    return CdalFile(build.rstrip(b"\0").decode(), ts, soi, flags, entries, checked, adapters, contracts)
