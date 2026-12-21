// SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0
#include "view.h"
#include <cstdio>

// Longest consecutive run on one target. Unknown keys break a run.
static int summarize(Report* r) {
    if (r->count > report_capacity) return 0;
    read_controls(r);
    uint32_t previous = 0, leader = 0, best = 0, run = 0;
    for (uint32_t i = 0; i < r->count; ++i) {
        const auto key = r->recent[i].target;
        run = !key ? 0 : key == previous ? run + 1 : 1;
        previous = key;
        if (run > best) {
            best = run;
            leader = key;
        }
    }
    std::snprintf(r->title, sizeof(r->title), "Target focus");
    if (best)
        std::snprintf(r->detail, sizeof(r->detail), "Target %u reached %u in a row out of %u hits",
                      leader, best, r->count);
    else
        std::snprintf(r->detail, sizeof(r->detail), "Waiting for a known target");
    r->fraction = r->count ? static_cast<float>(best) / static_cast<float>(r->count) : 0.f;
    // The global totals keep running in the resident plugin. Only this
    // implementation requests a separate subscription for its local tally.
    const auto& inbox = r->live.inbox;
    for (uint32_t i = 0; i < inbox.count; ++i) {
        const auto& e = inbox.events[i];
        if (e.type == BSX_EVENT_HIT && e.data.hit.generation == r->epoch) ++r->tracked_hits;
        if (e.type == BSX_EVENT_DEATH && e.data.death.generation == r->epoch) ++r->tracked_deaths;
        if (e.type != BSX_LIVE_ACTION) continue;
        switch (e.data.action.id) {
        case toggle_id: r->count_deaths = e.data.action.value != 0; break;
        case goal_id: r->goal = e.data.action.value; break;
        case test_id: ++r->test_clicks; break;
        case reset_id:
            r->tracked_hits = r->tracked_deaths = r->test_clicks = 0;
            break;
        }
    }

    auto* ui = &r->live;
    const auto mask = r->count_deaths ? BSX_LIVE_DEATH : BSX_LIVE_HIT;
    const auto total = r->count_deaths ? r->tracked_deaths : r->tracked_hits;
    draw_summary(r, mask);
    char line[128];
    std::snprintf(line, sizeof(line), "Tracker: %llu live %s  |  Test clicks: %llu%s",
                  static_cast<unsigned long long>(total), r->count_deaths ? "deaths" : "hits",
                  static_cast<unsigned long long>(r->test_clicks),
                  (ui->unavailable & mask) ? "  |  Event unavailable" : "");
    bsx_live_text(ui, line);
    bsx_live_checkbox(ui, toggle_id, "Count deaths instead", r->count_deaths);
    bsx_live_slider(ui, goal_id, "Goal", 1.f, 50.f, r->goal);
    bsx_live_progress(ui, static_cast<float>(total) / r->goal,
                      total >= r->goal ? "Goal reached" : "Live progress");
    bsx_live_button(ui, test_id, "Test +1");
    bsx_live_button(ui, reset_id, "Reset tracker");
    return 1;
}
BSX_RELOAD_EXPORT(summarize)
