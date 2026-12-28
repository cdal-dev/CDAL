# SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0
"""Validate BSX Lua mod `locales/*.json` translation catalogs.

Checks all 15 canonical Crimson Desert language codes, UTF-8 validity,
64 KiB locale catalog cap, key parity, `{placeholder}` parity, absence of
U+2014 em-dashes, optional `@source` hashes, and BSX.Lua.UI/5 UTF-8 byte
budgets across every locale.
"""
from __future__ import annotations

import argparse
import hashlib
import json
import re
import sys
from dataclasses import dataclass
from pathlib import Path
from typing import Iterable

CANONICAL_LANGUAGES: tuple[str, ...] = (
    "ENG",
    "GER",
    "FRE",
    "SPA-ES",
    "SPA-MX",
    "ITA",
    "POL",
    "POR-BR",
    "RUS",
    "TUR",
    "JPN",
    "KOR",
    "ZHO-CN",
    "ZHO-TW",
    "ARA",
)
CANONICAL_SET = frozenset(CANONICAL_LANGUAGES)

MAX_FILE_BYTES = 65536
MAX_SINGLE_LINE_BYTES = 127
MAX_TOAST_BYTES = 159
MAX_OVERFLOW_TEXT_BYTES = 512
MAX_COMBO_TOTAL_BYTES = 2048
MAX_CATEGORY_BYTES = 63

_PLACEHOLDER_RE = re.compile(r"\{([A-Za-z0-9_.-]+)\}")


@dataclass(frozen=True)
class LocaleIssue:
    script: str
    file: str
    code: str
    message: str


def source_hash(text: str) -> str:
    return hashlib.sha256(text.encode("utf-8")).hexdigest()[:8]


def extract_placeholders(text: str) -> set[str]:
    return set(_PLACEHOLDER_RE.findall(text))


def _default_byte_limit(key: str, value: str, custom_limits: dict[str, int]) -> tuple[int, bool]:
    """Return (max_utf8_bytes, allow_newlines) for a translation key."""
    if key == "_mod_name":
        return MAX_SINGLE_LINE_BYTES, False
    if key in custom_limits:
        lim = custom_limits[key]
        return lim, lim > MAX_SINGLE_LINE_BYTES
    low = key.lower()
    if low.startswith(("toast.", "toasts.")) or low.endswith(".toast"):
        return MAX_TOAST_BYTES, False
    if low.startswith(("cat.", "category.")) or low.endswith(".category"):
        return MAX_CATEGORY_BYTES, False
    if (
        low.startswith(("tooltip.", "tip.", "text.", "desc.", "body."))
        or low.endswith((".tooltip", ".tip", ".desc", ".description", ".body"))
        or "\n" in value
    ):
        return MAX_OVERFLOW_TEXT_BYTES, True
    return MAX_SINGLE_LINE_BYTES, False


def _load_locale_file(
    path: Path,
    script_label: str,
    issues: list[LocaleIssue],
) -> tuple[dict[str, str], dict[str, object]] | None:
    rel_file = f"locales/{path.name}"
    try:
        raw_bytes = path.read_bytes()
    except OSError as exc:
        issues.append(LocaleIssue(script_label, rel_file, "io", f"cannot read file: {exc}"))
        return None

    if len(raw_bytes) > MAX_FILE_BYTES:
        issues.append(
            LocaleIssue(
                script_label,
                rel_file,
                "size",
                f"file is {len(raw_bytes)} bytes, exceeding BSX Lua's {MAX_FILE_BYTES}-byte cap",
            )
        )

    try:
        text = raw_bytes.decode("utf-8")
    except UnicodeDecodeError as exc:
        issues.append(LocaleIssue(script_label, rel_file, "utf8", f"invalid UTF-8: {exc}"))
        return None

    if text.startswith("\ufeff"):
        text = text[1:]

    try:
        data = json.loads(text)
    except json.JSONDecodeError as exc:
        issues.append(LocaleIssue(script_label, rel_file, "json", f"malformed JSON: {exc}"))
        return None

    if not isinstance(data, dict):
        issues.append(LocaleIssue(script_label, rel_file, "schema", "top-level JSON must be an object"))
        return None

    strings: dict[str, str] = {}
    meta: dict[str, object] = {}
    for k, v in data.items():
        if not isinstance(k, str) or not k:
            issues.append(LocaleIssue(script_label, rel_file, "schema", "keys must be non-empty strings"))
            continue
        if "\u2014" in k:
            issues.append(LocaleIssue(script_label, rel_file, "em_dash", f"key {k!r} contains U+2014 em-dash"))
        if k.startswith("@"):
            meta[k] = v
            continue
        if not isinstance(v, str):
            issues.append(
                LocaleIssue(
                    script_label,
                    rel_file,
                    "schema",
                    f"key {k!r} value must be a string (got {type(v).__name__})",
                )
            )
            continue
        if "\x00" in v:
            issues.append(LocaleIssue(script_label, rel_file, "nul", f"key {k!r} contains NUL byte"))
        if "\u2014" in v:
            issues.append(LocaleIssue(script_label, rel_file, "em_dash", f"key {k!r} contains U+2014 em-dash"))
        if any(ord(ch) < 32 and ch not in ("\n", "\t") for ch in v):
            issues.append(
                LocaleIssue(
                    script_label,
                    rel_file,
                    "control",
                    f"key {k!r} contains disallowed ASCII control character",
                )
            )
        strings[k] = v

    return strings, meta


def validate_script_locales(
    script_dir: Path,
    *,
    require_all: bool = True,
    check_budgets: bool = True,
    locales_subdir: str = "locales",
) -> list[LocaleIssue]:
    """Validate all locale JSON files inside a BSX Lua script folder."""
    issues: list[LocaleIssue] = []
    script_label = script_dir.name
    loc_dir = script_dir / locales_subdir
    if not loc_dir.is_dir():
        issues.append(LocaleIssue(script_label, locales_subdir, "missing_dir", f"missing {locales_subdir}/ directory"))
        return issues

    found_files: dict[str, Path] = {}
    for entry in sorted(loc_dir.iterdir()):
        if not entry.is_file():
            continue
        if entry.suffix.lower() != ".json":
            issues.append(
                LocaleIssue(
                    script_label,
                    f"{locales_subdir}/{entry.name}",
                    "unknown_file",
                    f"unexpected non-JSON file in {locales_subdir}/: {entry.name}",
                )
            )
            continue
        stem = entry.stem
        if stem not in CANONICAL_SET or entry.suffix != ".json":
            issues.append(
                LocaleIssue(
                    script_label,
                    f"{locales_subdir}/{entry.name}",
                    "unknown_locale",
                    f"filename must be exact uppercase <CODE>.json from the 15 game codes (got {entry.name})",
                )
            )
            continue
        found_files[stem] = entry

    if "ENG" not in found_files:
        issues.append(LocaleIssue(script_label, f"{locales_subdir}/ENG.json", "missing_eng", "missing baseline ENG.json"))
        return issues

    if require_all:
        for code in CANONICAL_LANGUAGES:
            if code not in found_files:
                issues.append(
                    LocaleIssue(
                        script_label,
                        f"{locales_subdir}/{code}.json",
                        "missing_locale",
                        f"missing required locale file {code}.json",
                    )
                )

    eng_loaded = _load_locale_file(found_files["ENG"], script_label, issues)
    if eng_loaded is None:
        return issues
    eng_strings, eng_meta = eng_loaded

    custom_limits: dict[str, int] = {}
    raw_limits = eng_meta.get("@limits")
    if isinstance(raw_limits, dict):
        for lk, lv in raw_limits.items():
            if isinstance(lk, str) and isinstance(lv, int) and lv > 0:
                custom_limits[lk] = lv

    combos_meta: dict[str, list[str]] = {}
    raw_combos = eng_meta.get("@combos")
    if isinstance(raw_combos, dict):
        for cname, keys in raw_combos.items():
            if isinstance(cname, str) and isinstance(keys, list) and all(isinstance(x, str) for x in keys):
                combos_meta[cname] = list(keys)

    eng_keys = set(eng_strings.keys())
    eng_placeholders = {k: extract_placeholders(v) for k, v in eng_strings.items()}

    def check_catalog_budgets(code: str, strings: dict[str, str]) -> None:
        if not check_budgets:
            return
        rel_file = f"{locales_subdir}/{code}.json"
        for k, v in strings.items():
            max_b, allow_nl = _default_byte_limit(k, eng_strings.get(k, v), custom_limits)
            if not allow_nl and "\n" in v:
                issues.append(
                    LocaleIssue(
                        script_label,
                        rel_file,
                        "newline",
                        f"key {k!r} must be single-line (newline not allowed)",
                    )
                )
            blen = len(v.encode("utf-8"))
            if blen > max_b:
                issues.append(
                    LocaleIssue(
                        script_label,
                        rel_file,
                        "byte_budget",
                        f"key {k!r} is {blen} UTF-8 bytes, exceeding limit of {max_b} bytes",
                    )
                )
        for cname, keys in combos_meta.items():
            total = 1  # trailing double-NUL byte
            for ck in keys:
                val = strings.get(ck)
                if val is None:
                    continue
                item_b = len(val.encode("utf-8"))
                if item_b == 0 or item_b > MAX_SINGLE_LINE_BYTES:
                    issues.append(
                        LocaleIssue(
                            script_label,
                            rel_file,
                            "combo_item_budget",
                            f"combo {cname!r} item {ck!r} is {item_b} bytes (must be 1..{MAX_SINGLE_LINE_BYTES})",
                        )
                    )
                total += item_b + 1
            if total > MAX_COMBO_TOTAL_BYTES:
                issues.append(
                    LocaleIssue(
                        script_label,
                        rel_file,
                        "combo_budget",
                        f"combo {cname!r} totals {total} NUL-packed UTF-8 bytes, exceeding {MAX_COMBO_TOTAL_BYTES}",
                    )
                )

    check_catalog_budgets("ENG", eng_strings)

    for code in CANONICAL_LANGUAGES:
        if code == "ENG" or code not in found_files:
            continue
        rel_file = f"{locales_subdir}/{code}.json"
        loaded = _load_locale_file(found_files[code], script_label, issues)
        if loaded is None:
            continue
        strings, meta = loaded
        keys = set(strings.keys())
        missing = sorted(eng_keys - keys)
        extra = sorted(keys - eng_keys)
        if missing:
            preview = ", ".join(missing[:5])
            more = f" (+{len(missing) - 5} more)" if len(missing) > 5 else ""
            issues.append(
                LocaleIssue(
                    script_label,
                    rel_file,
                    "missing_keys",
                    f"missing {len(missing)} key(s) from ENG.json: {preview}{more}",
                )
            )
        if extra:
            preview = ", ".join(extra[:5])
            more = f" (+{len(extra) - 5} more)" if len(extra) > 5 else ""
            issues.append(
                LocaleIssue(
                    script_label,
                    rel_file,
                    "extra_keys",
                    f"{len(extra)} extra key(s) not in ENG.json: {preview}{more}",
                )
            )
        for k in sorted(eng_keys & keys):
            val = strings[k]
            if eng_strings[k] and not val:
                issues.append(LocaleIssue(script_label, rel_file, "empty_value", f"key {k!r} is empty"))
            got_ph = extract_placeholders(val)
            want_ph = eng_placeholders[k]
            if got_ph != want_ph:
                issues.append(
                    LocaleIssue(
                        script_label,
                        rel_file,
                        "placeholders",
                        f"key {k!r} placeholder mismatch: expected {sorted(want_ph)}, got {sorted(got_ph)}",
                    )
                )

        src_hashes = meta.get("@source")
        if isinstance(src_hashes, dict):
            for k, expected_h in src_hashes.items():
                if k in eng_strings and isinstance(expected_h, str):
                    actual_h = source_hash(eng_strings[k])
                    if expected_h != actual_h:
                        issues.append(
                            LocaleIssue(
                                script_label,
                                rel_file,
                                "stale_source",
                                f"key {k!r} @source hash {expected_h} != ENG hash {actual_h}",
                            )
                        )

        check_catalog_budgets(code, strings)

    return issues


def discover_localized_scripts(paths: Iterable[Path]) -> list[Path]:
    found: list[Path] = []
    for p in paths:
        if (p / "script.json").is_file():
            found.append(p)
        elif p.is_dir():
            for child in sorted(p.iterdir()):
                if child.is_dir() and (child / "script.json").is_file() and (child / "locales").is_dir():
                    found.append(child)
    return found


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description="Validate BSX Lua mod locales/*.json catalogs.")
    parser.add_argument("paths", nargs="+", type=Path, help="Script folder(s) or parent folder(s).")
    parser.add_argument("--allow-partial", action="store_true", help="Do not require all 15 language files.")
    parser.add_argument("--no-budgets", action="store_true", help="Skip UTF-8 UI byte-budget checks.")
    parser.add_argument("--json", action="store_true", help="Print machine-readable JSON output.")
    args = parser.parse_args(argv)

    scripts = discover_localized_scripts(args.paths)
    all_issues: list[LocaleIssue] = []
    for sdir in scripts:
        all_issues.extend(
            validate_script_locales(
                sdir,
                require_all=not args.allow_partial,
                check_budgets=not args.no_budgets,
            )
        )

    if args.json:
        payload = {
            "ok": len(all_issues) == 0,
            "scripts_checked": [str(s) for s in scripts],
            "issues": [
                {"script": i.script, "file": i.file, "code": i.code, "message": i.message}
                for i in all_issues
            ],
        }
        print(json.dumps(payload, indent=2, ensure_ascii=False))
    else:
        if not all_issues:
            print(f"OK: validated {len(scripts)} script locale folder(s) with 0 issues.")
        else:
            for i in all_issues:
                print(f"[{i.code}] {i.script}/{i.file}: {i.message}", file=sys.stderr)
            print(f"FAILED: {len(all_issues)} issue(s) across {len(scripts)} script(s).", file=sys.stderr)
    return 0 if not all_issues else 1


if __name__ == "__main__":
    raise SystemExit(main())
