// SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0
#pragma once
#include <algorithm>
#include <map>
#include <set>
#include <string>
#include <string_view>

namespace bsx::lua {

// The name scripts use for the whole HUD: these views, and never the game's own HudView. That one draws nothing
// itself, and on 1.0.0.4090 no menu opens while it is hidden (PF-821c). The map, clock and quest text are in
// MinimapView, the health bar and buffs in StatusGaugeView.
inline constexpr std::string_view kWholeHud = "HudView";
inline constexpr std::string_view kWholeHudViews[] = {
    "MinimapView", "StatusGaugeView", "ItemQuickSlotView2", "CrossHairAutoTargetingView", "HudOverPanel",
    "GaugePanel", "BossNameTagView2", "ItemLogView", "MoneyLogView", "ComboCountView", "TimerHud",
};

inline bool in_whole_hud(std::string_view name) {
    return std::find(std::begin(kWholeHudViews), std::end(kWholeHudViews), name) != std::end(kWholeHudViews);
}

// `overrides` is what scripts asked for: a view's name and whether it is visible. HudView counts as hidden here
// while the whole HUD is.
inline bool hud_view_hidden(const std::map<std::string, bool>& overrides, const std::string& name) {
    if (const auto own = overrides.find(name); own != overrides.end() && !own->second) return true;
    if (!in_whole_hud(name)) return false;
    const auto whole = overrides.find(std::string(kWholeHud));
    return whole != overrides.end() && !whole->second;
}

// The game's views to hide, so never HudView.
inline std::set<std::string> hidden_hud_views(const std::map<std::string, bool>& overrides) {
    std::set<std::string> out;
    for (const auto& [name, visible] : overrides)
        if (!visible) out.insert(name);
    if (out.erase(std::string(kWholeHud))) out.insert(std::begin(kWholeHudViews), std::end(kWholeHudViews));
    return out;
}

}  // namespace bsx::lua
