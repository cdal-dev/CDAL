"""Minimal PE32+ reader that maps an exe (or a cdal-dump image) into loaded layout."""

from __future__ import annotations

import struct
from dataclasses import dataclass, field
from pathlib import Path

IMAGE_SCN_CNT_CODE = 0x20
IMAGE_SCN_MEM_EXECUTE = 0x20000000
IMAGE_SCN_MEM_WRITE = 0x80000000


class PEError(ValueError):
    pass


@dataclass
class Section:
    name: str
    rva: int
    size: int
    characteristics: int

    @property
    def executable(self) -> bool:
        return bool(self.characteristics & (IMAGE_SCN_MEM_EXECUTE | IMAGE_SCN_CNT_CODE))

    @property
    def writable(self) -> bool:
        return bool(self.characteristics & IMAGE_SCN_MEM_WRITE)


@dataclass
class Image:
    """A module in loaded layout: offset in `data` == RVA."""

    data: bytes
    timestamp: int
    size_of_image: int
    sections: list[Section] = field(default_factory=list)
    path: str = ""  # the file it was loaded from, when it was (load_image); the native resolver reads that

    def contains(self, rva: int, n: int) -> bool:
        return 0 <= rva and rva + n <= len(self.data)

    def scan_mask(self) -> int:
        """The characteristic a section needs to be scanned for code signatures: IMAGE_SCN_MEM_EXECUTE when any
        section has it, else IMAGE_SCN_CNT_CODE when any has that, else 0 (all are). Only MEM_EXECUTE marks code
        the CPU runs; a section that only says it holds code (.rsrc or .reloc in some protected builds) is not
        scanned when an executable one exists. Same rule as scan_mask in cdal.hpp."""
        if any(s.characteristics & IMAGE_SCN_MEM_EXECUTE for s in self.sections):
            return IMAGE_SCN_MEM_EXECUTE
        if any(s.characteristics & IMAGE_SCN_CNT_CODE for s in self.sections):
            return IMAGE_SCN_CNT_CODE
        return 0

    def scan_sections(self) -> list[Section]:
        mask = self.scan_mask()
        return [s for s in self.sections if not mask or s.characteristics & mask]

    def scan_ranges(self) -> list[tuple[int, int]]:
        """Where code signatures are scanned (scan_mask), in section order; the whole image without sections."""
        if not self.sections:
            return [(0, len(self.data))]
        return [(s.rva, s.rva + s.size) for s in self.scan_sections()]

    def data_ranges(self) -> list[tuple[int, int]]:
        """Where RTTI is looked for: the sections that are not scanned for code, or all of them when every one
        is; the whole image without sections. Same rule as for_each_data_section in cdal.hpp."""
        if not self.sections:
            return [(0, len(self.data))]
        mask = self.scan_mask()
        rest = [s for s in self.sections if mask and not s.characteristics & mask]
        return [(s.rva, min(s.rva + s.size, len(self.data))) for s in (rest or self.sections)]

    def function_ranges(self) -> list[tuple[int, int]]:
        """(begin, end) of every entry of the exception directory (.pdata) that lies in the image, unsorted."""
        d = self.data
        if len(d) < 0x40:
            return []
        lfanew = _u32(d, 0x3C)
        opt = lfanew + 24
        if opt + 112 + 4 * 8 > len(d) or _u32(d, opt + 108) <= 3:
            return []
        rva, size = struct.unpack_from("<II", d, opt + 112 + 3 * 8)
        if not rva or rva + size > len(d):
            return []
        out = []
        for o in range(rva, rva + size - 11, 12):
            b, e = struct.unpack_from("<II", d, o)
            if b and b < e <= len(d):
                out.append((b, e))
        return out


def _u16(b: bytes, o: int) -> int:
    return struct.unpack_from("<H", b, o)[0]


def _u32(b: bytes, o: int) -> int:
    return struct.unpack_from("<I", b, o)[0]


def parse_headers(raw: bytes) -> tuple[int, int, int, int, int, list[tuple[str, int, int, int, int, int]]]:
    """Returns (timestamp, size_of_image, size_of_headers, file_alignment, section_alignment, sections)."""
    if len(raw) < 0x40 or raw[:2] != b"MZ":
        raise PEError("missing MZ header")
    lfanew = _u32(raw, 0x3C)
    if raw[lfanew : lfanew + 4] != b"PE\0\0":
        raise PEError("missing PE signature")
    nsec = _u16(raw, lfanew + 6)
    timestamp = _u32(raw, lfanew + 8)
    opt_size = _u16(raw, lfanew + 20)
    opt = lfanew + 24
    if _u16(raw, opt) != 0x20B:
        raise PEError("not a PE32+ (x64) image")
    section_alignment = _u32(raw, opt + 32)
    file_alignment = _u32(raw, opt + 36)
    size_of_image = _u32(raw, opt + 56)
    size_of_headers = _u32(raw, opt + 60)
    sh = opt + opt_size
    secs = []
    for i in range(nsec):
        o = sh + i * 40
        name = raw[o : o + 8].rstrip(b"\0").decode("latin-1")
        vsize, rva, rawsize, rawptr = struct.unpack_from("<IIII", raw, o + 8)
        ch = _u32(raw, o + 36)
        secs.append((name, rva, vsize, rawsize, rawptr, ch))
    return timestamp, size_of_image, size_of_headers, file_alignment, section_alignment, secs


def map_image(raw: bytes) -> Image:
    """Lay out file sections at their RVAs, like the Windows loader does."""
    timestamp, size_of_image, size_of_headers, _, _, secs = parse_headers(raw)
    if size_of_image > 1 << 31:
        raise PEError("SizeOfImage is implausibly large")
    for name, _, _, rawsize, rawptr, _ in secs:
        if rawsize and rawptr + rawsize > len(raw):
            raise PEError(f"section {name!r}: truncated raw data (needs bytes "
                          f"0x{rawptr:X}..0x{rawptr + rawsize:X}, file has 0x{len(raw):X})")
    mem = bytearray(size_of_image)
    hdr = min(size_of_headers or 0x1000, len(raw), size_of_image)
    mem[:hdr] = raw[:hdr]
    sections = []
    for name, rva, vsize, rawsize, rawptr, ch in secs:
        size = vsize or rawsize
        if rva >= size_of_image:
            continue
        size = min(size, size_of_image - rva)
        n = min(rawsize, size)
        if n > 0:
            mem[rva : rva + n] = raw[rawptr : rawptr + n]
        sections.append(Section(name, rva, size, ch))
    return Image(bytes(mem), timestamp, size_of_image, sections)


def load_image(path: str | Path) -> Image:
    img = map_image(Path(path).read_bytes())
    img.path = str(path)
    return img


def fingerprint(path: str | Path) -> dict:
    with Path(path).open("rb") as stream:
        raw = stream.read(1 << 16)
    timestamp, size_of_image, *_ = parse_headers(raw)
    return {"pe_timestamp": f"0x{timestamp:08X}", "size_of_image": f"0x{size_of_image:X}"}
