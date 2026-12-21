// SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0
#include "view.hpp"

enum : uint32_t { Threshold = 1, Preview, Track };

static int alerts(WorldHud* hud) {
    auto& ui = hud->live;
    auto& state = ui.state;
    auto& threshold = state.get("threshold", 35.f);
    auto& preview = state.get("preview", false);
    auto& previews = state.get("previews", 0u);
    auto& was_low = state.get("low", false);
    auto& warnings = state.get("warnings", 0u);
    auto& track = state.get("track", true);
    auto& equipment = state.get("equipment", 0u);
    auto& worlds = state.get("worlds", 0u);
    auto& saves = state.get("saves", 0u);
    auto& feedback = state.get("feedback", 0);
    const auto& w = ui.world;
    if (ui.receipt.button == Heal) feedback = ui.receipt.result == BSX_OK ? 1 : 2;
    for (uint32_t i = 0; i < ui.inbox.count; ++i) {
        const auto& e = ui.inbox.events[i];
        if (e.type == BSX_EVENT_EQUIP_APPLIED || e.type == BSX_EVENT_UNEQUIP_APPLIED) ++equipment;
        if (e.type == BSX_EVENT_SAVE_LOADED) ++saves;
        if (e.type == BSX_EVENT_WORLD_READY) { ++worlds; feedback = 0; was_low = false; }
        if (e.type != BSX_LIVE_ACTION) continue;
        const auto& a = e.data.action;
        switch (a.id) {
        case Threshold: threshold = std::clamp(a.value, 15.f, 90.f); break;
        case Preview:
            if (!preview && a.value) ++previews;
            preview = a.value != 0;
            break;
        case Track: track = a.value != 0; break;
        case Heal:
            if (!preview && w.has_hp && w.hp > 0 && w.hp < w.max_hp)
                bsx_live_request(&ui, Heal, (std::min)(w.max_hp - w.hp, int64_t(1000000)));
            break;
        }
    }

    const bool low = w.has_hp && w.hp > 0 && double(w.hp) * 100.0 < double(w.max_hp) * threshold;
    if (low && !was_low) ++warnings;
    if (w.has_hp) was_low = low;
    header(*hud, BSX_LIVE_WORLD_READY | BSX_LIVE_SAVE_LOADED |
                 (track ? BSX_LIVE_EQUIP | BSX_LIVE_UNEQUIP : 0u));
    bsx_live_slider(&ui, Threshold, "Warn below (%)", 15.f, 90.f, threshold);
    bsx_live_checkbox(&ui, Preview, "Preview 10% HP", preview);
    bsx_live_text(&ui, preview ? "PREVIEW - LOW HP (10%). Live HP unchanged." :
                       low ? "LOW HP - below your threshold" :
                       w.has_hp ? "No active warning" : "Waiting for player");
    char text[128];
    std::snprintf(text, sizeof(text), "Threshold %.0f%%   |   Previews %u   |   Live warnings %u",
                  threshold, previews, warnings);
    bsx_live_text(&ui, text);
    bsx_live_checkbox(&ui, Track, "Track equipment", track);
    std::snprintf(text, sizeof(text), "Equipment changes %u   |   Worlds %u   |   Saves %u",
                  equipment, worlds, saves);
    bsx_live_text(&ui, text);
    if (ui.unavailable) {
        std::snprintf(text, sizeof(text), "Unavailable event mask 0x%X. See bsx.log.", ui.unavailable);
        bsx_live_text(&ui, text);
    }
    if (!preview && w.has_hp && w.hp > 0 && w.hp < w.max_hp)
        bsx_live_button(&ui, Heal, "Heal missing HP");
    else bsx_live_text(&ui, preview ? "Healing disabled during preview" : "Heal available when injured");
    if (feedback) bsx_live_text(&ui, feedback == 1 ? "Heal queued. Check live HP." : "Heal unavailable. See bsx.log.");
    std::snprintf(hud->summary, sizeof(hud->summary),
        "Alerts %.0f%% preview %d tests %u warnings %u tracking %d equipment %u worlds %u saves %u",
        threshold, int(preview), previews, warnings, int(track), equipment, worlds, saves);
    return 1;
}

static int badge(bsx_reload_hook* event) {
    if (event->kind != BattleBadge) return 0;
    event->result = event->input[0] ? 20 : 0;
    return 1;
}
BSX_RELOAD_EXPORT(alerts)
BSX_RELOAD_HOOK(badge)
