/* SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0
 * Use this file in place of skills.c to try a live layout and handler change. */
#include "view.h"

static int summarize(Report* r) {
    if (r->count > report_capacity) return 0;
    read_controls(r);
    uint32_t known = 0, distinct = 0;
    for (uint32_t i = 0; i < r->count; ++i) {
        uint32_t key = r->recent[i].skill;
        if (!key) continue;
        ++known;
        uint32_t j = 0;
        while (j < i && r->recent[j].skill != key) ++j;
        if (j == i) ++distinct;
    }
    snprintf(r->title, sizeof(r->title), "Skill variety");
    snprintf(r->detail, sizeof(r->detail), "%u different skills in %u known hits", distinct, known);
    r->fraction = known ? (float)distinct / (float)known : 0.f;

    bsx_live* ui = &r->live;
    for (uint32_t i = 0; i < ui->inbox.count; ++i) {
        const bsx_live_event* e = &ui->inbox.events[i];
        if (e->type == BSX_EVENT_HIT && e->data.hit.generation == r->epoch)
            r->last_skill = e->data.hit.skill_key;
        if (e->type == BSX_LIVE_ACTION && e->data.action.id == test_id) r->test_clicks += 5;
    }
    draw_summary(r, BSX_LIVE_HIT);
    char line[128];
    snprintf(line, sizeof(line), "Last live skill: %u  |  Test clicks: %llu%s", r->last_skill,
             (unsigned long long)r->test_clicks, ui->unavailable ? "  |  Event unavailable" : "");
    bsx_live_text(ui, line);
    bsx_live_button(ui, test_id, "Test +5");
    return 1;
}
BSX_RELOAD_EXPORT(summarize)
