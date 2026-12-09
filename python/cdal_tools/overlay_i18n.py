"""BSX Overlay localization validator and C++ table generator (`bsx/overlay/locale_tables.inc`).

Validates the 15 canonical Crimson Desert language JSON catalogs under `bsx/overlay/locales/`
against `ENG.json` (key parity, `{placeholder}` parity, `@source` hashes, valid UTF-8,
no U+2014 em-dashes, no ImGui `##` tokens, non-empty strings) and compiles them into
the checked-in C++ header fragment `bsx/overlay/locale_tables.inc`.
"""

from __future__ import annotations

import argparse
import json
import re
import sys
from pathlib import Path

from . import i18n

REPO = Path(__file__).resolve().parents[2]
OVERLAY_DIR = REPO / "bsx" / "overlay"
LOCALES_DIR = OVERLAY_DIR / "locales"
GENERATED_INC = OVERLAY_DIR / "locale_tables.inc"

SOURCE_CODE = "ENG"
META = i18n.META
PLACEHOLDER = i18n.PLACEHOLDER
KEY_RE = re.compile(r"^[a-z][a-z0-9_]*(\.[a-z0-9_]+)*\Z")

# Canonical Crimson Desert text language codes in BSX.Locale/1 order.
LANGUAGES: tuple[tuple[str, str, bool], ...] = (
    ("ENG", "English", False),
    ("GER", "Deutsch", False),
    ("FRE", "Fran\u00e7ais", False),
    ("SPA-ES", "Espa\u00f1ol (Espa\u00f1a)", False),
    ("SPA-MX", "Espa\u00f1ol (M\u00e9xico)", False),
    ("ITA", "Italiano", False),
    ("POL", "Polski", False),
    ("POR-BR", "Portugu\u00eas (Brasil)", False),
    ("RUS", "\u0420\u0443\u0441\u0441\u043a\u0438\u0439", False),
    ("TUR", "T\u00fcrk\u00e7e", False),
    ("JPN", "\u65e5\u672c\u8a9e", False),
    ("KOR", "\ud55c\uad6d\uc5b4", False),
    ("ZHO-CN", "\u7b80\u4f53\u4e2d\u6587", False),
    ("ZHO-TW", "\u7e41\u9ad4\u4e2d\u6587", False),
    ("ARA", "\u0627\u0644\u0639\u0631\u0628\u064a\u0629", True),
)
LANGUAGE_CODES: tuple[str, ...] = tuple(code for code, _, _ in LANGUAGES)
CJK_CODES: tuple[tuple[str, str], ...] = (
    ("JPN", "Jpn"),
    ("KOR", "Kor"),
    ("ZHO-CN", "ZhoCn"),
    ("ZHO-TW", "ZhoTw"),
)


def key_to_enum(key: str) -> str:
    """Convert a dotted/underscored catalog key into a C++ PascalCase StrId enumerator."""
    return "".join(part[:1].upper() + part[1:] for part in re.split(r"[._]+", key) if part)


def _c_utf8_literal(text: str) -> str:
    """Encode UTF-8 text as an ASCII-only C++ string literal safe under any MSVC source codepage."""
    data = text.encode("utf-8")
    out: list[str] = ['"']
    prev_hex = False
    for b in data:
        if b == 0x22:  # '"'
            out.append('\\"')
            prev_hex = False
        elif b == 0x5C:  # '\\'
            out.append("\\\\")
            prev_hex = False
        elif b == 0x0A:
            out.append("\\n")
            prev_hex = False
        elif b == 0x0D:
            out.append("\\r")
            prev_hex = False
        elif b == 0x09:
            out.append("\\t")
            prev_hex = False
        elif 0x20 <= b <= 0x7E:
            ch = chr(b)
            # Break literal if previous byte was a \xNN escape and next char is a hex digit.
            if prev_hex and ch in "0123456789abcdefABCDEF":
                out.append('" "')
            out.append(ch)
            prev_hex = False
        else:
            out.append(f"\\x{b:02X}")
            prev_hex = True
    out.append('"')
    return "".join(out)


def _read_catalog(path: Path) -> tuple[dict | None, str | None]:
    try:
        raw = path.read_text(encoding="utf-8")
    except (OSError, UnicodeDecodeError) as exc:
        return None, f"{path.name}: unreadable UTF-8 ({exc})"
    try:
        doc = json.loads(raw)
    except json.JSONDecodeError as exc:
        return None, f"{path.name}: invalid JSON ({exc})"
    if not isinstance(doc, dict):
        return None, f"{path.name}: catalog must be a JSON object"
    return doc, None


def problems(folder: str | Path = LOCALES_DIR) -> list[str]:
    """Validate all 15 BSX Overlay locale catalogs in `folder`."""
    folder = Path(folder)
    out: list[str] = []
    eng_path = folder / f"{SOURCE_CODE}.json"
    if not eng_path.is_file():
        return [f"{SOURCE_CODE}.json: missing English source catalog"]

    eng_doc, err = _read_catalog(eng_path)
    if err or eng_doc is None:
        return [err or f"{SOURCE_CODE}.json: invalid catalog"]

    en = i18n.texts(eng_doc)
    if not en:
        return [f"{SOURCE_CODE}.json: catalog has no translation keys"]

    seen_enums: dict[str, str] = {}
    for key, text in en.items():
        if not KEY_RE.match(key):
            out.append(f"{SOURCE_CODE}.json: invalid key format {key!r}")
        else:
            ename = key_to_enum(key)
            if ename in seen_enums:
                out.append(f"{SOURCE_CODE}.json: keys {seen_enums[ename]!r} and {key!r} collide on StrId::{ename}")
            seen_enums[ename] = key
        if not isinstance(text, str) or not text:
            out.append(f"{SOURCE_CODE}.json: {key} must be a non-empty string")
            continue
        if "\u2014" in text:
            out.append(f"{SOURCE_CODE}.json: {key} contains forbidden em-dash (U+2014)")
        if "##" in text:
            out.append(f"{SOURCE_CODE}.json: {key} must not contain ImGui '##' ID separator")
        if "\x00" in text:
            out.append(f"{SOURCE_CODE}.json: {key} must not contain NUL bytes")

    existing_stems = {p.stem for p in folder.glob("*.json")}
    expected_stems = set(LANGUAGE_CODES)
    for extra in sorted(existing_stems - expected_stems):
        out.append(f"{extra}.json: unexpected overlay locale file (expected only {', '.join(LANGUAGE_CODES)})")
    for missing in [code for code in LANGUAGE_CODES if code not in existing_stems]:
        out.append(f"{missing}.json: missing overlay locale catalog")

    for code in LANGUAGE_CODES[1:]:
        path = folder / f"{code}.json"
        if not path.is_file():
            continue
        doc, lerr = _read_catalog(path)
        if lerr or doc is None:
            out.append(lerr or f"{code}.json: invalid catalog")
            continue
        tr = i18n.texts(doc)
        meta = doc.get(META)
        if not isinstance(meta, dict):
            out.append(f"{code}.json: missing {META} source hash map")
            meta = {}
        for key in sorted(set(en) - set(tr)):
            out.append(f"{code}.json: {key} is missing; translate it")
        for key in sorted(set(tr) - set(en)):
            out.append(f"{code}.json: {key} is not in {SOURCE_CODE}.json; remove it")
        for key in sorted(set(en) & set(tr)):
            val = tr[key]
            if not isinstance(val, str) or not val:
                out.append(f"{code}.json: {key} must be a non-empty string")
                continue
            if "\u2014" in val:
                out.append(f"{code}.json: {key} contains forbidden em-dash (U+2014)")
            if "##" in val:
                out.append(f"{code}.json: {key} must not contain ImGui '##' ID separator")
            if "\x00" in val:
                out.append(f"{code}.json: {key} must not contain NUL bytes")
            en_val = en[key]
            if isinstance(en_val, str):
                if meta.get(key) != i18n.source_hash(en_val):
                    out.append(f"{code}.json: {key} is stale; update translation and {META} hash")
                if set(PLACEHOLDER.findall(val)) != set(PLACEHOLDER.findall(en_val)):
                    expected_ph = ", ".join("{" + p + "}" for p in sorted(set(PLACEHOLDER.findall(en_val))))
                    out.append(f"{code}.json: {key} must use the same placeholders as English: {expected_ph}")
    return out


def stamp_catalog(eng_path: Path, lang_path: Path) -> None:
    """Rewrite `lang_path` in `ENG.json` key order with fresh `@source` hashes."""
    en = i18n.texts(i18n.read(eng_path))
    tr = i18n.texts(i18n.read(lang_path))
    stamped = i18n.stamp(en, tr)
    lang_path.write_text(json.dumps(stamped, ensure_ascii=False, indent=2) + "\n", encoding="utf-8", newline="\n")


def render_inc(folder: str | Path = LOCALES_DIR) -> str:
    """Render checked-in C++ `bsx/overlay/locale_tables.inc` from validated JSON catalogs."""
    folder = Path(folder)
    en = i18n.texts(i18n.read(folder / f"{SOURCE_CODE}.json"))
    keys = list(en.keys())

    catalogs: dict[str, dict[str, str]] = {SOURCE_CODE: en}
    for code in LANGUAGE_CODES[1:]:
        p = folder / f"{code}.json"
        if p.is_file():
            catalogs[code] = i18n.texts(i18n.read(p))
        else:
            catalogs[code] = en

    lines: list[str] = [
        "// SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0",
        "// Generated from bsx/overlay/locales/*.json by python -m cdal_tools gen. Do not edit by hand.",
        "#pragma once",
        "#include <cstddef>",
        "#include <cstdint>",
        "",
        "namespace bsx::overlay::i18n_data {",
        f"inline constexpr size_t kLocaleCount = {len(LANGUAGES)};",
        "",
        "struct LocaleMeta {",
        "    const char* code;",
        "    const char* native_name;",
        "    bool is_rtl;",
        "};",
        "",
        "inline constexpr LocaleMeta kLocales[kLocaleCount] = {",
    ]
    for code, native_name, is_rtl in LANGUAGES:
        rtl_tok = "true" if is_rtl else "false"
        lines.append(f"    {{{_c_utf8_literal(code)}, {_c_utf8_literal(native_name)}, {rtl_tok}}},")
    lines += [
        "};",
        "",
        "enum class StrId : uint16_t {",
    ]
    for key in keys:
        lines.append(f"    {key_to_enum(key)},")
    lines += [
        "    Count",
        "};",
        "",
        "inline constexpr size_t kStringCount = static_cast<size_t>(StrId::Count);",
        "",
        "inline constexpr const char* kStrings[kLocaleCount][kStringCount] = {",
    ]
    for code, _, _ in LANGUAGES:
        tr = catalogs[code]
        lines.append(f"    // {code}")
        lines.append("    {")
        for key in keys:
            val = tr.get(key, en[key])
            lines.append(f"        {_c_utf8_literal(val)},")
        lines.append("    },")
    lines += [
        "};",
        "",
    ]

    # Emit exact non-ASCII codepoints for each CJK catalog so the DX12 font atlas
    # builder can include every glyph needed by BSX Overlay's own UI strings.
    for code, suffix in CJK_CODES:
        tr = catalogs[code]
        cps = sorted({ord(ch) for val in tr.values() for ch in val if ord(ch) >= 0x80 and ord(ch) <= 0xFFFF})
        # Also include native_name codepoints for this language.
        for lcode, native_name, _ in LANGUAGES:
            if lcode == code:
                cps = sorted(set(cps) | {ord(ch) for ch in native_name if 0x80 <= ord(ch) <= 0xFFFF})
        lines.append(f"inline constexpr uint32_t kCatalogCodepoints{suffix}[] = {{")
        chunk: list[str] = []
        for cp in cps:
            chunk.append(f"0x{cp:04X}u")
            if len(chunk) == 12:
                lines.append("    " + ", ".join(chunk) + ",")
                chunk.clear()
        if chunk:
            lines.append("    " + ", ".join(chunk) + ",")
        lines.append("    0u")
        lines.append("};")
        lines.append("")

    lines += [
        "inline constexpr const char* lookup(size_t lang_idx, StrId id) noexcept {",
        "    const size_t sid = static_cast<size_t>(id);",
        "    if (sid >= kStringCount) return \"\";",
        "    const size_t li = lang_idx < kLocaleCount ? lang_idx : 0u;",
        "    const char* s = kStrings[li][sid];",
        "    return (s && s[0]) ? s : kStrings[0][sid];",
        "}",
        "} // namespace bsx::overlay::i18n_data",
        "",
    ]
    return "\n".join(lines)


def main(argv: list[str] | None = None) -> int:
    ap = argparse.ArgumentParser(description="Validate and compile BSX Overlay locale catalogs.")
    ap.add_argument("--locales", type=Path, default=LOCALES_DIR)
    ap.add_argument("--out", type=Path, default=GENERATED_INC)
    ap.add_argument("--check", action="store_true", help="Validate catalogs and verify generated .inc is up to date.")
    ap.add_argument("--write", action="store_true", help="Write generated locale_tables.inc after validation.")
    ap.add_argument("--stamp", nargs="*", metavar="CODE", help="Stamp @source hashes for listed codes (or all non-ENG).")
    args = ap.parse_args(argv)

    if args.stamp is not None:
        targets = args.stamp if args.stamp else list(LANGUAGE_CODES[1:])
        eng_path = args.locales / f"{SOURCE_CODE}.json"
        for code in targets:
            lp = args.locales / f"{code}.json"
            if not lp.is_file():
                print(f"error: {lp} does not exist", file=sys.stderr)
                return 1
            stamp_catalog(eng_path, lp)
            print(f"stamped {lp}")

    errs = problems(args.locales)
    if errs:
        for e in errs:
            print(f"error: {e}", file=sys.stderr)
        return 1

    rendered = render_inc(args.locales)
    if args.write:
        args.out.write_text(rendered, encoding="utf-8", newline="\n")
        print(f"wrote {args.out}")
        return 0
    if args.check:
        if not args.out.is_file() or args.out.read_text(encoding="utf-8") != rendered:
            print(f"error: {args.out} is out of date; run `python -m cdal_tools gen`", file=sys.stderr)
            return 1
    print(f"ok: {len(LANGUAGE_CODES)} overlay locale catalogs valid")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
