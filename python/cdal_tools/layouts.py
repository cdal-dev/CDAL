"""Class layouts (`db/layouts.json`) and the typed accessors made from them: `include/cdal/game.hpp` for C++ and
`bsx/lua/game_layouts.lua`, the table behind BSX Lua's `game.object`. `docs/reference/game_types.md` lists them.

A layout says which offset IDs belong to one class of the game and what each field holds. It has no numbers of its own:
the offset of a field on a build is the value `db/builds` stores for its ID. So a layout follows a patch, a quarantine
and a repair exactly as its IDs do, and a mod asks for the offset at run time.
"""

from __future__ import annotations

import json
import re
from dataclasses import dataclass, field
from pathlib import Path

from .headergen import CPP_KEYWORDS, cpp_name
from .sourcedb import SourceDB

SCALARS = {"u8": ("std::uint8_t", 1), "i8": ("std::int8_t", 1), "u16": ("std::uint16_t", 2), "i16": ("std::int16_t", 2),
           "u32": ("std::uint32_t", 4), "i32": ("std::int32_t", 4), "u64": ("std::uint64_t", 8), "i64": ("std::int64_t", 8),
           "f32": ("float", 4), "vec3": ("Vec3", 12)}
OBJECT = "Object"  # a class without a layout
CLASS_NAME = re.compile(r"[A-Z][A-Za-z0-9]*\Z")
FIELD_NAME = re.compile(r"[a-z][a-z0-9]*(_[a-z0-9]+)*\Z")
# Names cdal/layout.hpp gives every class, and its own types.
TAKEN_FIELDS = {"ptr", "address", "vtable", "at", "field", "part", "follow", "global", "instance", "stride",
                "min", "max",  # macros in windows.h
                "elseif", "end", "function", "in", "local", "nil", "repeat", "then", "until"}  # Lua's own words
TAKEN_CLASSES = {OBJECT, "Vec3", "Field", "PointerArray"}


@dataclass(frozen=True)
class Field:
    name: str
    id: str
    type: str  # a SCALARS name, "Class*" or "Class" (a part of this object)
    note: str = ""
    vtable: str = ""
    count: str = ""       # array of pointers: the ID of its length
    count_type: str = ""
    stride: str = ""      # array of records without a known length: the ID of a record's size

    @property
    def target(self) -> str:
        """The class the field holds or points to, or "" for a plain value."""
        return "" if self.type in SCALARS else self.type.removesuffix("*")

    @property
    def size(self) -> int:
        """Bytes the field takes in its object; 1 for a part, whose size isn't stored."""
        if self.type in SCALARS and not self.count and not self.stride:
            return SCALARS[self.type][1]
        return 8 if self.type.endswith("*") or self.count or self.stride else 1

    @property
    def ids(self) -> list[str]:
        return [n for n in (self.id, self.count, self.stride) if n]


@dataclass(frozen=True)
class Layout:
    name: str
    about: str
    fields: tuple[Field, ...]
    instance: str = ""
    stride: str = ""
    extends: str = ""

    @property
    def ids(self) -> list[str]:
        """Every offset ID the class needs, in the order of the file, without its base class."""
        names = [n for f in self.fields for n in f.ids] + ([self.stride] if self.stride else [])
        return list(dict.fromkeys(names))


@dataclass
class _Parsed:
    layouts: dict[str, Layout] = field(default_factory=dict)
    errors: list[str] = field(default_factory=list)


def _parse(root: Path) -> _Parsed:
    out = _Parsed()
    path = Path(root) / "layouts.json"
    if not path.is_file():
        return out
    try:
        doc = json.loads(path.read_text(encoding="utf-8"))
    except ValueError as e:
        out.errors.append(f"layouts.json: {e}")
        return out
    text = {"about", "instance", "stride", "extends"}
    for name, c in doc.items():
        where = f"layouts.json: {name}"
        if not isinstance(c, dict) or not {"about", "fields"} <= set(c) <= text | {"fields"}:
            out.errors.append(f"{where}: needs about and fields, and can have instance, stride and extends")
            continue
        if any(not isinstance(c.get(k, ""), str) for k in text) or not c["about"] or not isinstance(c["fields"], list):
            out.errors.append(f"{where}: about, instance, stride and extends are texts, and fields is a list")
            continue
        fields: list[Field] = []
        for f in c["fields"]:
            arr = f.get("array", {}) if isinstance(f, dict) else {}
            ftext = {"name", "id", "type", "note", "vtable"}
            if not isinstance(f, dict) or not {"name", "id", "type"} <= set(f) <= ftext | {"array"} \
                    or any(not isinstance(f.get(k, ""), str) for k in ftext):
                out.errors.append(f"{where}: a field needs name, id and type, and can have note, vtable and array")
                continue
            if arr and (not isinstance(arr, dict) or set(arr) not in ({"count", "count_type"}, {"stride"})
                        or any(not isinstance(v, str) for v in arr.values())):
                out.errors.append(f"{where}.{f['name']}: array has either count and count_type, or stride")
                continue
            fields.append(Field(f["name"], f["id"], f["type"], f.get("note", ""), f.get("vtable", ""),
                                arr.get("count", ""), arr.get("count_type", ""), arr.get("stride", "")))
        out.layouts[name] = Layout(name, c["about"], tuple(fields), c.get("instance", ""), c.get("stride", ""),
                                   c.get("extends", ""))
    return out


def load(root: str | Path) -> dict[str, Layout]:
    """The layouts in `<root>/layouts.json`, in the order of the file. Empty without the file."""
    return _parse(Path(root)).layouts


def offsets(db: SourceDB, layout: Layout, build: str) -> dict[str, int]:
    """Field name -> offset on one build. A field whose ID has no value there is left out."""
    by_name = db.by_name()
    values = next(b.values for b in db.builds if b.build == build)
    return {f.name: values[by_name[f.id].id].value for f in layout.fields if by_name[f.id].id in values}


def errors(db: SourceDB) -> list[str]:
    """Everything wrong with db/layouts.json, on its own and against the stored builds."""
    parsed = _parse(Path(db.root))
    out = list(parsed.errors)
    layouts, by_name = parsed.layouts, db.by_name()
    owner: dict[str, str] = {}

    def check_id(where: str, name: str, kind: str) -> bool:
        s = by_name.get(name)
        if s is None or s.retired or s.kind != kind:
            out.append(f"{where}: {name} is not an active {kind} ID")
            return False
        return True

    for lay in layouts.values():
        where = f"layouts.json: {lay.name}"
        if not CLASS_NAME.match(lay.name) or lay.name in TAKEN_CLASSES | CPP_KEYWORDS:
            out.append(f"{where}: can't be a class name in cdal/game.hpp")
        if lay.extends and lay.extends not in layouts:
            out.append(f"{where}: extends {lay.extends}, which has no layout")
        elif lay.extends and layouts[lay.extends].extends:
            out.append(f"{where}: extends {lay.extends}, which extends another class; use one level")
        if lay.instance:
            check_id(where, lay.instance, "data")
        if lay.stride:
            check_id(where, lay.stride, "offset")
        base = layouts.get(lay.extends)
        names = [f.name for f in (base.fields if base else ())]
        good: list[Field] = list(base.fields) if base else []
        for f in lay.fields:
            fw = f"{where}.{f.name}"
            if not FIELD_NAME.match(f.name) or f.name in TAKEN_FIELDS | CPP_KEYWORDS:
                out.append(f"{fw}: can't be a field name in cdal/game.hpp")
            if f.name in names:
                out.append(f"{fw}: there are two fields with this name")
            names.append(f.name)
            ok = all([check_id(fw, n, "offset") for n in f.ids])
            if f.id in owner:
                out.append(f"{fw}: {f.id} is already the field {owner[f.id]}")
            owner[f.id] = f"{lay.name}.{f.name}"
            if f.vtable:
                check_id(fw, f.vtable, "vtable")
            if f.target and f.target != OBJECT and f.target not in layouts:
                out.append(f"{fw}: {f.type} is neither a plain type, {OBJECT} nor a class with a layout")
            if f.count and (not f.type.endswith("*") or SCALARS.get(f.count_type, ("", 0))[0][:8] != "std::uin"):
                out.append(f"{fw}: an array with a count holds pointers, and count_type is an unsigned type")
            if f.stride and (f.type.endswith("*") or not f.target):
                out.append(f"{fw}: an array with a stride holds records of a class")
            if ok:
                good.append(f)
        out.extend(_overlaps(db, where, good, by_name))
    return out


def _overlaps(db: SourceDB, where: str, fields: list[Field], by_name: dict) -> list[str]:
    """Fields that take the same bytes on a stored build: one of the offsets or types is wrong."""
    out: list[str] = []
    seen: set[tuple[str, str]] = set()
    for b in sorted(db.builds, key=lambda b: [int(p) if p.isdigit() else 0 for p in b.build.split(".")], reverse=True):
        spans = []
        for f in fields:
            parts = [(f.name, f.id, f.size)]
            if f.count:
                parts.append((f"{f.name}'s count", f.count, SCALARS.get(f.count_type, ("", 1))[1]))
            for label, name, size in parts:
                v = b.values.get(by_name[name].id)
                if v is not None:
                    spans.append((v.value, v.value + size, label))
        spans.sort()
        for (s0, e0, n0), (s1, _, n1) in zip(spans, spans[1:]):
            if s1 < e0 and (n0, n1) not in seen:
                seen.add((n0, n1))
                out.append(f"{where}: {n0} (+0x{s0:X}, {e0 - s0} bytes) and {n1} (+0x{s1:X}) overlap on {b.build}")
    return out


def _comment(text: str, pad: str) -> list[str]:
    lines, line = [], ""
    for word in text.split():
        if line and len(pad) + 3 + len(line) + 1 + len(word) > 116:
            lines.append(f"{pad}// {line}")
            line = word
        else:
            line = f"{line} {word}".strip()
    return lines + ([f"{pad}// {line}"] if line else [])


def cpp_header(db: SourceDB) -> str:
    """include/cdal/game.hpp."""
    layouts, by_name = load(db.root), db.by_name()
    cid = lambda name: f"ids::{cpp_name(name)}"  # noqa: E731
    out = ["// Generated by `cdal gen` from db/layouts.json. Do not edit.", "//",
           "// Classes of the game with named, typed fields. Each accessor looks its offset up on the running game build,",
           "// so a mod doesn't have to be built again when a field moves. Guide: docs/guides/GAME_TYPES.md.", "//",
           "//   auto actor = cdal::game::WorldSystem::instance().actor_manager().controlled_actor();",
           "//   if (auto key = actor.key()) log(*key.get());", "//",
           "// An accessor gives an empty field or a null object when a pointer on the way is null or this build has no",
           "// offset. List the IDs you use in your feature's require() as usual: each comment names them.",
           "#pragma once", "", '#include "ids.hpp"', '#include "layout.hpp"', "", "namespace cdal::game {", ""]
    order = sorted(layouts.values(), key=lambda lay: bool(lay.extends))  # a base class comes first; stable otherwise
    out += [f"class {lay.name};" for lay in order] + [""]
    bodies: list[str] = []
    for lay in order:
        base = lay.extends or OBJECT
        out += _comment(lay.about, "") + [f"class {lay.name} : public {base} {{", "public:", f"    using {base}::{base};", ""]
        if lay.instance:
            out += [f"    // {lay.instance} ({by_name[lay.instance].id})", f"    static {lay.name} instance();"]
            bodies.append(f"inline {lay.name} {lay.name}::instance() {{ return global<{lay.name}, {cid(lay.instance)}>(); }}")
        if lay.stride:
            out += [f"    // {lay.stride} ({by_name[lay.stride].id}): bytes from one record to the next in an array, 0 when not known.",
                    "    static std::size_t stride();"]
            bodies.append(f"inline std::size_t {lay.name}::stride() "
                          f"{{ return detail::offset<{cid(lay.stride)}>().value_or(0); }}")
        for f in lay.fields:
            uses = ", ".join(f"{n} ({by_name[n].id})" for n in f.ids)
            text = uses + (f". {f.note}" if f.note else "") + \
                (f"{'' if f.note else '.'} Class check: {f.vtable} ({by_name[f.vtable].id})." if f.vtable else "")
            args, call = "", "()"
            if f.stride:
                ret, args = f.target, "std::size_t index"
                body = (f"{{\n    const auto size = detail::offset<{cid(f.stride)}>();\n"
                        f"    const auto first = follow<Object, {cid(f.id)}>();\n"
                        f"    if (!size || !first) return {ret}();\n"
                        f"    return {ret}(static_cast<void*>(static_cast<std::byte*>(first.ptr()) + index * *size));\n}}")
            elif f.count:
                ret = f"PointerArray<{f.target}>"
                body = (f"{{\n    const auto* data = static_cast<void* const*>(follow<Object, {cid(f.id)}>().ptr());\n"
                        f"    return {{data, field<{SCALARS[f.count_type][0]}, {cid(f.count)}>().value_or(0)}};\n}}")
            elif f.target:
                ret = f.target
                body = f"{{ return {'follow' if f.type.endswith('*') else 'part'}<{ret}, {cid(f.id)}>{call}; }}"
            else:
                t = SCALARS[f.type][0]
                ret = f"Field<{t}>"
                body = f"{{ return field<{t}, {cid(f.id)}>{call}; }}"
            out += _comment(text, "    ") + [f"    {ret} {f.name}({args}) const;"]
            bodies.append(f"inline {ret} {lay.name}::{f.name}({args}) const {body}")
        out += ["};", ""]
    return "\n".join(out + bodies + ["", "}  // namespace cdal::game", ""])


def lua_table(db: SourceDB) -> str:
    """bsx/lua/game_layouts.lua: the classes for BSX Lua's embedded game_objects.lua. Fields of a base class are copied."""
    layouts = load(db.root)
    out = ["-- SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0",
           "-- Generated by `cdal gen` from db/layouts.json. Do not edit. Embedded in the host for game.object.", "local c = {}"]
    for lay in layouts.values():
        out += ["", f"c.{lay.name} = {{" + (f'instance = "{lay.instance}", ' if lay.instance else "") + "fields = {"]
        for f in (*(layouts[lay.extends].fields if lay.extends else ()), *lay.fields):
            pointer = f.type.endswith("*") or f.stride
            kind = f.type if not f.target else "ptr" if pointer else "part"
            parts = {"name": f.name, "id": f.id, "kind": kind, "class": f.target, "vtable": f.vtable, "count": f.count,
                     "count_kind": f.count_type, "stride": f.stride}
            out.append(f"    {f.name} = {{" + ", ".join(f'{k} = "{v}"' for k, v in parts.items() if v) + "},")
        out.append("}}")
    return "\n".join(out + ["", "return c", ""])


def markdown(db: SourceDB) -> str:
    """docs/reference/game_types.md: every class and field, for both languages."""
    layouts, by_name = load(db.root), db.by_name()
    out = ["# Game classes and their fields", "",
           "Generated by `cdal gen` from `db/layouts.json`. Do not edit. How to use them from C++ and BSX Lua: "
           "[Game classes](../guides/GAME_TYPES.md).", "",
           "List every ID in **IDs** that you use: in `require()` in C++, in `needs_ids` in a script. *Check* is the vtable "
           "ID to compare first. BSX Lua compares it for you, so a script lists it too.", ""]
    for lay in layouts.values():
        out += [f"## {lay.name}", "", lay.about, ""]
        if lay.extends:
            out += [f"It also has the fields of [{lay.extends}](#{lay.extends.lower()}).", ""]
        if lay.instance:
            out += [f"The game has one. Its ID is `{lay.instance}` ({by_name[lay.instance].id}).", ""]
        if lay.stride:
            out += [f"The size of one record in a list is `{lay.stride}` ({by_name[lay.stride].id}).", ""]
        out += ["| Field | Holds | IDs | Notes |", "|---|---|---|---|"]
        for f in lay.fields:
            target = f"[{f.target}](#{f.target.lower()})" if f.target in layouts else f.target
            holds = f"list of {target}" if f.count or f.stride else target or f.type
            ids = "<br>".join(f"`{n}` ({by_name[n].id})" for n in f.ids)
            if f.vtable:
                ids += f"<br>*Check* `{f.vtable}` ({by_name[f.vtable].id})"
            out.append(f"| `{f.name}` | {holds} | {ids} | {f.note.replace('|', chr(92) + '|')} |")
        out.append("")
    return "\n".join(out)
