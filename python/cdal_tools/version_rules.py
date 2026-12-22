# SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0
"""Version rules in script.json and bsx_plugin_info: "Name", "Name >=1.2", "Name <2", "Name >=1.2 <2".

The same syntax as bsx/src/version_rule.hpp and studio/core/src/version_rules.rs; all three run the
cases in bsx/tests/version_rules.tsv.
"""
from __future__ import annotations

import re
from typing import NamedTuple

SYNTAX = "expected Name, Name >=1.2, Name <2 or Name >=1.2 <2"
_NUMBERS = re.compile(r"[vV]?([0-9]+(?:\.[0-9]+){0,3})")


class Rule(NamedTuple):
    name: str
    min: str = ""
    below: str = ""

    def __str__(self) -> str:
        text = self.name + (f" {self.min} or newer" if self.min else "")
        return text + (f"{', but' if self.min else ''} older than {self.below}" if self.below else "")


def numbers(version: str, *, whole: bool = False) -> tuple[int, ...] | None:
    """The leading numbers of a version, always four; None when it doesn't start with one."""
    text = version.strip(" \t")
    m = _NUMBERS.fullmatch(text) if whole else _NUMBERS.match(text)
    if not m:
        return None
    parts = [int(p) for p in m[1].split(".")]
    if max(parts) > 0xFFFFFFFF:
        return None
    return tuple(parts + [0] * (4 - len(parts)))


def parse(text: str) -> Rule | None:
    """None when the rule can't be read."""
    name, *rest = re.split(r"(>=|[<>])", text)
    name = name.strip(" \t")
    found: dict[str, str] = {}
    for op, version in zip(rest[::2], rest[1::2]):
        version = version.strip(" \t")
        if op == ">" or op in found or numbers(version, whole=True) is None:
            return None
        found[op] = version
    if not name or (len(found) == 2 and numbers(found[">="]) >= numbers(found["<"])):
        return None
    return Rule(name, found.get(">=", ""), found.get("<", ""))


def match(rule: Rule, installed: str) -> bool | None:
    """Whether the installed version is in the range; None when it isn't a number."""
    if not rule.min and not rule.below:
        return True
    have = numbers(installed)
    if have is None:
        return None
    return not (rule.min and have < numbers(rule.min) or rule.below and have >= numbers(rule.below))
