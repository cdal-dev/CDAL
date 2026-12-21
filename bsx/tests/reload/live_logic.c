/* SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0 */
#include "live_model.h"

static int run(Probe* p) {
    bsx_live* ui = &p->live;
    ++p->calls;
    ++*bsx_state_uint(&ui->state, "updates", 0);
    p->delivered += ui->inbox.count;
    p->dropped += ui->inbox.dropped;
    p->unavailable = ui->unavailable;
    for (uint32_t i = 0; i < ui->inbox.count; ++i) {
        const bsx_live_event* e = &ui->inbox.events[i];
        if (e->type == BSX_EVENT_KEY) p->last = e->data.key.virtual_key;
        if (e->type == BSX_EVENT_REVIVE) p->last = e->data.revive.actor_key;
    }
    bsx_live_begin(ui, "", p->events);
#ifdef BAD_TRIAL
    p->calls = 99999;
    *bsx_state_uint(&ui->state, "updates", 0) = 99999;
    bsx_live_begin(ui, "Bad trial", BSX_LIVE_KEY);
    bsx_live_button(ui, 1, "First");
    bsx_live_checkbox(ui, 1, "Duplicate", 0);
#else
    if (p->invalid) {
        bsx_live_begin(ui, "Probe", p->events);
        if (p->invalid == 1) bsx_live_slider(ui, 1, "Range", 2, 1, 1);
        if (p->invalid == 2) {
            for (unsigned i = 0; i <= BSX_OVERLAY_UI_MAX_WIDGETS; ++i) bsx_live_text(ui, "Overflow");
        }
        if (p->invalid == 3) memset(ui->panel.title, 'x', sizeof(ui->panel.title));
        if (p->invalid == 4) *bsx_state_float(&ui->state, "updates", 0) = 3.f;
        if (p->invalid == 5) *bsx_state_int(&ui->state, "", 0) = 2;
        if (p->invalid == 6) {
            ui->inbox.count = 1; /* A click in the companion copy is never sufficient. */
            ui->inbox.events[0].type = BSX_LIVE_ACTION;
            ui->inbox.events[0].data.action.id = 42;
            ui->inbox.events[0].data.action.kind = BSX_OVERLAY_UI_BUTTON;
            bsx_live_request(ui, 42, 3);
        }
        if (p->invalid == 7) ui->state.entries[1] = ui->state.entries[0];
        if (p->invalid == 8) bsx_live_request(ui, 19, 3);
        if (p->invalid == 9) {
            bsx_live_request(ui, 42, 3);
            bsx_live_request(ui, 42, 3);
        }
    }
#endif
    return 1;
}
BSX_RELOAD_EXPORT(run)
