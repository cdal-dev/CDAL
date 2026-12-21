// SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0
#include "view.hpp"

static int basic(WorldHud* hud) {
    header(*hud, 0);
    std::snprintf(hud->summary, sizeof(hud->summary), "Basic HUD");
    bsx_live_text(&hud->live, "Basic HUD. Swap to add alerts and equipment tracking.");
    return 1;
}

// Pure decision. The resident callback supplies the observed battle flag.
static int badge(bsx_reload_hook* event) {
    if (event->kind != BattleBadge) return 0;
    event->result = event->input[0] ? 10 : 0;
    return 1;
}
BSX_RELOAD_EXPORT(basic)
BSX_RELOAD_HOOK(badge)
