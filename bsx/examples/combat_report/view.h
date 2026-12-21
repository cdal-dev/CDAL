/* SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0 */
#ifndef COMBAT_REPORT_VIEW_H
#define COMBAT_REPORT_VIEW_H
#include "model.h"
#include <stdio.h>
#include <string.h>

/* Compiled into each replaceable DLL. A control id is local to this layout. */
enum { sample_id = 1, window_id, toggle_id, reset_id, test_id, goal_id };

static void read_controls(Report* r) {
    static const Hit sample[] = {
        {41, 7}, {41, 7}, {23, 7}, {41, 7}, {19, 3}, {41, 8},
        {23, 8}, {41, 3}, {19, 3}, {23, 1}, {41, 1}, {41, 7}
    };
    const bsx_live_inbox* inbox = &r->live.inbox;
    for (uint32_t i = 0; i < inbox->count; ++i) {
        const bsx_live_event* e = &inbox->events[i];
        if (e->type != BSX_LIVE_ACTION) continue;
        if (e->data.action.id == sample_id) r->preview = e->data.action.value != 0;
        if (e->data.action.id == window_id) r->short_window = e->data.action.value != 0;
    }
    if (r->preview) {
        r->count = (uint32_t)(sizeof(sample) / sizeof(Hit));
        memcpy(r->recent, sample, sizeof(sample));
    }
    if (r->short_window && r->count > 8) r->count = 8;
}

static void draw_summary(Report* r, uint32_t events) {
    bsx_live* ui = &r->live;
    char mode[128], totals[128];
    snprintf(mode, sizeof(mode), "DLL %c  #%llu  |  %.47s  |  %s  %u/%u", ui->slot,
             (unsigned long long)ui->generation, r->title, r->preview ? "Sample" : "Live",
             r->count, r->short_window ? 8u : 32u);
    snprintf(totals, sizeof(totals), "Live observations   Hits %llu   Deaths %llu   Revives %llu",
             (unsigned long long)r->hits, (unsigned long long)r->deaths, (unsigned long long)r->revives);
    bsx_live_begin(ui, "Combat Report", events);
    bsx_live_text(ui, mode);
    bsx_live_progress(ui, r->fraction, r->detail);
    bsx_live_text(ui, totals);
    bsx_live_checkbox(ui, sample_id, "Sample data", r->preview);
    bsx_live_checkbox(ui, window_id, "Last 8 only", r->short_window);
    bsx_live_button(ui, BSX_LIVE_SWAP, "Swap DLL");
    bsx_live_status(ui);
}
#endif
