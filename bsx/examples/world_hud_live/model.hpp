// SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0
#pragma once
#include <bsx/reload_live.h>
#include <bsx/reload_hook.h>

enum : uint32_t { BattleBadge = 1, Heal = 10 };
struct WorldHud {
    bsx_live live;
    uint64_t battle_calls;
    int64_t last_badge, sample_badge;
    char summary[128];
};
BSX_RELOAD_LIVE_MODEL(WorldHud, 1, live);
