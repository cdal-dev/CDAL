// SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0
#include "model.h"
#include <algorithm>
#include <atomic>
#include <cstdio>
#include <cstring>

namespace {
constexpr char name[] = "Combat Report";
constexpr const char* after[] = {"BSX.Overlay", nullptr};
constexpr bsx_plugin_info info{sizeof(bsx_plugin_info), BSX_API_VERSION, name, "0.2.0",
    "BSX example", nullptr, 0, nullptr, after, 0, 3};
const bsx_interface* bsx = nullptr;

// Combat observations and deferred UI actions arrive on FRAME. The permanent
// plugin keeps the history. No game pointer, UI handle or callback crosses over.
struct History {
    uint64_t epoch, hits, deaths, revives;
    Hit recent[report_capacity];
} live{};
std::atomic<bool> clear_pending{false};

void clear(uint32_t, const void*, void*) { clear_pending.store(true); }

void begin_epoch(uint64_t epoch) {
    if (clear_pending.exchange(false) || live.epoch != epoch) {
        live = {};
        live.epoch = epoch;
    }
}

void observe(uint32_t event, const void* data, void*) {
    if (!data) return;
    if (event == BSX_EVENT_HIT) {
        const auto& hit = *static_cast<const bsx_hit_event*>(data);
        if (hit.struct_size < sizeof(hit)) return;
        begin_epoch(hit.generation);
        std::memmove(live.recent + 1, live.recent, (report_capacity - 1) * sizeof(Hit));
        live.recent[0] = {hit.skill_key, hit.target_key};
        ++live.hits;
    } else if (event == BSX_EVENT_DEATH) {
        const auto& death = *static_cast<const bsx_death_event*>(data);
        if (death.struct_size < sizeof(death)) return;
        begin_epoch(death.generation);
        ++live.deaths;
    } else if (event == BSX_EVENT_REVIVE) {
        const auto& revive = *static_cast<const bsx_revive_event*>(data);
        if (revive.struct_size < sizeof(revive)) return;
        begin_epoch(revive.generation);
        ++live.revives;
    }
}

void frame(uint32_t, const void*, void*) {
    static Report report{};
    static uint64_t last_generation = 0;
    static uint64_t previous_clicks = 0;
    if (clear_pending.exchange(false)) live = {};
    if (report.epoch != live.epoch) {
        report.tracked_hits = report.tracked_deaths = 0;
        report.last_skill = 0;
    }
    report.epoch = live.epoch;
    report.hits = live.hits;
    report.deaths = live.deaths;
    report.revives = live.revives;
    report.count = static_cast<uint32_t>(std::min<uint64_t>(live.hits, report_capacity));
    std::copy_n(live.recent, report.count, report.recent);
    if (!report.goal) report.goal = 10.f;
    if (!bsx_reload_live_update(&report)) return;

    const auto state = bsx_reload_status();
    if (state.generation != last_generation || report.test_clicks != previous_clicks ||
        report.live.inbox.count || report.live.inbox.dropped) {
        last_generation = state.generation;
        previous_clicks = report.test_clicks;
        char line[256];
        std::snprintf(line, sizeof(line),
            "DLL %c %.47s | %s %u | live hits %llu, deaths %llu, revives %llu | "
            "tracker %llu/%llu, tests %llu, goal %.0f, last skill %u, dropped %u",
            state.slot, report.title, report.preview ? "sample" : "live", report.count,
            static_cast<unsigned long long>(live.hits), static_cast<unsigned long long>(live.deaths),
            static_cast<unsigned long long>(live.revives), static_cast<unsigned long long>(report.tracked_hits),
            static_cast<unsigned long long>(report.tracked_deaths), static_cast<unsigned long long>(report.test_clicks),
            report.goal, report.last_skill, report.live.inbox.dropped);
        bsx->log(bsx->self, BSX_LOG_INFO, line);
    }
}
} // namespace

extern "C" BSX_EXPORT const bsx_plugin_info* bsx_plugin_query() { return &info; }

extern "C" BSX_EXPORT int bsx_plugin_load(const bsx_interface* api) {
    if (!api || api->struct_size < sizeof(*api) || !api->get_service || !api->log) return 0;
    bsx = api;
    if (bsx_reload_live_subscribe(api, frame, nullptr, name, BSX_LIVE_HIT | BSX_LIVE_DEATH) != BSX_OK) {
        api->log(api->self, BSX_LOG_ERROR, "Cannot subscribe to FRAME for reload");
        return 0;
    }
    struct Watch { uint32_t event; bsx_event_fn fn; const char* failure; };
    const Watch events[] = {
        {BSX_EVENT_HIT, observe, "HIT unavailable. Try Sample data."},
        {BSX_EVENT_DEATH, observe, "DEATH unavailable."},
        {BSX_EVENT_REVIVE, observe, "REVIVE unavailable."},
        {BSX_EVENT_TITLE_SCREEN, clear, "TITLE_SCREEN reset unavailable."},
        {BSX_EVENT_LOAD_REQUEST, clear, "LOAD_REQUEST reset unavailable."},
        {BSX_EVENT_SAVE_LOAD, clear, "SAVE_LOAD reset unavailable."}
    };
    for (const auto& event : events)
        if (api->subscribe(api->self, event.event, event.fn, nullptr) != BSX_OK)
            api->log(api->self, BSX_LOG_WARN, event.failure);
    api->log(api->self, BSX_LOG_INFO, "F10 > Mods > Combat Report > Swap DLL for the live event tracker");
    return 1;
}
