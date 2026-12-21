// SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0
#include "model.hpp"
#include <atomic>
#include <cstdio>
#include <cstring>

namespace {
constexpr char name[] = "Native World HUD";
constexpr const char* after[] = {"BSX.Overlay", "BSX.Lua", nullptr};
constexpr bsx_plugin_info info{sizeof(bsx_plugin_info), BSX_API_VERSION, name, "0.3.0",
    "BSX example", nullptr, 0, nullptr, after, 0, 3};
const bsx_interface* bsx = nullptr;
std::atomic<uint64_t> calls{0};
std::atomic<int64_t> badge{0};

int64_t decide(bool in_battle) {
    bsx_reload_hook event{};
    event.kind = BattleBadge;
    event.input[0] = in_battle;
    return bsx_reload_hook_call(&event) ? event.result : 0;
}

// Native caller thread. This is a HUD request, not proof of combat.
// Never access the FRAME model or keep the HUD pointer.
void battle(uint32_t, const void* data, void*) {
    const auto* event = static_cast<const bsx_battle_state_event*>(data);
    if (!event || event->struct_size < sizeof(*event)) return;
    badge.store(decide(event->in_battle != 0));
    ++calls;
}

void frame(uint32_t, const void*, void*) {
    static WorldHud hud{};
    static uint64_t generation = 0;
    static char previous[sizeof(hud.summary)]{};
    static int64_t previous_hp = -1;
    static int64_t previous_badge = -1;
    hud.battle_calls = calls.load();
    hud.last_badge = badge.load();
    hud.sample_badge = decide(true); // deterministic, separate from the live counter
    if (!bsx_reload_live_update(&hud)) return;
    const auto status = bsx_reload_status();
    const auto& w = hud.live.world;
    const auto hp = w.has_hp ? w.hp : -1;
    if (generation == status.generation && previous_hp == hp && previous_badge == hud.last_badge &&
        !hud.live.inbox.count && !hud.live.inbox.dropped &&
        !std::strncmp(hud.summary, previous, sizeof(previous))) return;
    generation = status.generation;
    previous_hp = hp;
    previous_badge = hud.last_badge;
    std::memcpy(previous, hud.summary, sizeof(previous));
    char line[384];
    std::snprintf(line, sizeof(line),
        "DLL %c #%llu | %.127s | HP %lld/%lld position %u | hook sample %lld, live calls %llu badge %lld | dropped %u",
        status.slot, static_cast<unsigned long long>(generation), hud.summary,
        static_cast<long long>(hp), static_cast<long long>(w.max_hp), w.has_position,
        static_cast<long long>(decide(true)), static_cast<unsigned long long>(hud.battle_calls),
        static_cast<long long>(hud.last_badge), hud.live.inbox.dropped);
    bsx->log(bsx->self, BSX_LOG_INFO, line);
}
} // namespace

extern "C" BSX_EXPORT const bsx_plugin_info* bsx_plugin_query() { return &info; }

extern "C" BSX_EXPORT int bsx_plugin_load(const bsx_interface* api) {
    bsx = api;
    constexpr uint32_t allowed = BSX_LIVE_WORLD | BSX_LIVE_WORLD_READY | BSX_LIVE_SAVE_LOADED |
                                 BSX_LIVE_EQUIP | BSX_LIVE_UNEQUIP;
    if (bsx_reload_live_bind_heal(Heal) != BSX_OK ||
        bsx_reload_live_subscribe(api, frame, nullptr, name, allowed) != BSX_OK) return 0;
    if (api->subscribe(api->self, BSX_EVENT_BATTLE_STATE, battle, nullptr) != BSX_OK)
        api->log(api->self, BSX_LOG_WARN, "Battle HUD requests unavailable. The hook sample still works.");
    api->log(api->self, BSX_LOG_INFO, "F10 > Mods > Native World HUD > Swap DLL for alerts");
    return 1;
}
