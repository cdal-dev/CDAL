"""Word limits for the guides on a mod author's path, so the text can't grow back unnoticed.

Each topic has one home; other pages link to it in one sentence (AGENTS.md, "One home per topic"). A limit is a
ceiling, not a target. A pull request that really needs more words raises the limit here, on purpose, and says why.
Words are counted as `wc -w` counts them: everything between spaces, code and image text included, except the
numbers that point at a marked screenshot (①, ②, ...).
"""
import re
from pathlib import Path

import pytest

REPO = Path(__file__).resolve().parents[2]
GUIDES = REPO / "docs" / "guides"

LIMITS = {
    "ENROLL.md": 400,
    "MOD_CHECK.md": 760,
    "PORTING_GUIDE.md": 2040,
    "GAME_UPDATES.md": 900,
    "REQUEST_IDS.md": 1750,
    "QUICKSTART.md": 3010,  # raised from 2960 (+50) for Uninstall CDAL.cmd and the question before automatic updates; from 2900 (+60) for the updaters that can't install a newer release, and Linux
    "PACKS.md": 4000,
    "PACK_REVIEWS.md": 950,
    "STUDIO.md": 6440,  # raised from 6420 (+20) for uninstalling Companion itself; from 6380 (+40) for data for another game version; from 6080 (+300) for the player view, uninstall --bsx-only, script version notes and Mod settings
    "MOD_AUTHORS.md": 5525,  # raised from 5500 (+25) to replace build checks with contract numbers
}


# The numbers that point at a marked screenshot (①, ②, ...) aren't words to read.
MARKER = re.compile(r"[\u2460-\u2473]+[.,:;)]*")


def words(path: Path) -> int:
    return len([w for w in path.read_text(encoding="utf-8").split() if not MARKER.fullmatch(w)])


@pytest.mark.parametrize("name", sorted(LIMITS))
def test_author_guide_stays_within_its_word_limit(name):
    n = words(GUIDES / name)
    assert n <= LIMITS[name], (
        f"docs/guides/{name} has {n} words, over its limit of {LIMITS[name]}. Shorten it, or move the detail to "
        "the page that is its home and link there in one sentence. If it really needs more, raise the limit in "
        "python/tests/test_text_budgets.py in this pull request and say why.")


def test_every_author_guide_has_a_limit():
    # A new guide on the author path gets a limit when it is added.
    author_path = {"ENROLL.md", "MOD_CHECK.md", "PORTING_GUIDE.md", "GAME_UPDATES.md", "REQUEST_IDS.md", "QUICKSTART.md",
                   "PACKS.md", "PACK_REVIEWS.md", "STUDIO.md", "MOD_AUTHORS.md"}
    assert author_path <= set(LIMITS)
    assert all((GUIDES / name).exists() for name in LIMITS)


# CDAL Studio's pages: the words of English text each page can show (every t() and tn() text in
# studio/app/src/pages/<Page>.svelte, counted once). Basic mode is meant to say little; a new sentence on a page
# either replaces one or raises the page's limit here on purpose.
STUDIO_PAGES = {
    "Home": 270,
    "Start": 430,
    "Map": 960,
    "Check": 370,
    "Ship": 680,
    "Setup": 275,       # Raised from 200 for BSX settings tooltips, Gamepad/Delay options, and plugin/build hints.
    "Settings": 665,    # Raised from 605 (+60) for how automatic updates run: how often, and hiding their window. From 560 (+45) for the choice of game version to download data for.
    "Ids": 125,
    "LastRun": 435,     # Raised from 330 for Companion Help quick fixes (Repair CDAL clarification, Report a bug) and Diagnostics.
    "Player": 460,      # Companion hero Home: states, progress bar, opt-in install toggles, and 4 component tiles.
    "PlayerStatus": 350, # Companion Status tab: live IDs progress bar, versions, your mods, and enrolled mods list.
    "PlayerFiles": 355, # Raised from 300 for BSX Lua script install button, drag-and-drop hint, and Remove script confirmation.
    "LiveLog": 160,
    "Inspector": 400,   # Raised from 370 for UI State panel, Wwise/Observed Audio tables, and 1-click INI enables.
    "Scripter": 555,    # Raised from 545 (+10) for the Open in UI Designer button after moving UI Builder out of Scripter.
    "UiDesigner": 40,   # Standalone Mod Menu and Custom UI Designer page.
}


def test_every_studio_page_stays_within_its_word_limit():
    from cdal_tools import i18n
    counts = i18n.studio_page_words(REPO / "studio")
    assert set(counts) == set(STUDIO_PAGES), "give every page in studio/app/src/pages a limit here"
    over = {p: n for p, n in counts.items() if n > STUDIO_PAGES[p]}
    assert over == {}, f"over their word limits (page: words): {over}. Shorten the page or raise its limit on purpose."
