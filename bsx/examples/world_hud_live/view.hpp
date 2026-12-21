// SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0
#pragma once
#include "model.hpp"
#include <algorithm>
#include <cstdio>

inline void header(WorldHud& hud, uint32_t events) {
    auto& ui = hud.live;
    bsx_live_begin(&ui, "Native World HUD", events);
    bsx_live_status(&ui);
    bsx_live_button(&ui, BSX_LIVE_SWAP, "Swap DLL");
    char text[128];
    const auto& w = ui.world;
    if (w.has_hp) {
        std::snprintf(text, sizeof(text), "HP %lld / %lld", static_cast<long long>(w.hp),
                      static_cast<long long>(w.max_hp));
        bsx_live_progress(&ui, std::clamp(float(w.hp) / float(w.max_hp), 0.f, 1.f), text);
    } else bsx_live_text(&ui, "Waiting for live HP from BSX.World/1");
    if (w.has_position) {
        std::snprintf(text, sizeof(text), "Position  %.1f   %.1f   %.1f",
                      w.position[0], w.position[1], w.position[2]);
        bsx_live_text(&ui, text);
    } else bsx_live_text(&ui, "Position unavailable");
    std::snprintf(text, sizeof(text), "Hook sample %lld   |   Live HUD calls %llu   |   Last badge %lld",
                  static_cast<long long>(hud.sample_badge), static_cast<unsigned long long>(hud.battle_calls),
                  static_cast<long long>(hud.last_badge));
    bsx_live_text(&ui, text);
}
