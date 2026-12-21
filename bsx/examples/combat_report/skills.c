/* SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0 */
#include "view.h"
#include <stdio.h>

/* Most frequent known skill. Break ties in favor of the newest hit. */
static int summarize(Report* r) {
    if (r->count > report_capacity) return 0;
    read_controls(r);
    uint32_t leader = 0, best = 0, known = 0;
    for (uint32_t i = 0; i < r->count; ++i) {
        uint32_t key = r->recent[i].skill;
        if (!key) continue;
        ++known;
        uint32_t occurrences = 0;
        for (uint32_t j = i; j < r->count; ++j)
            if (r->recent[j].skill == key) ++occurrences;
        if (occurrences > best) {
            leader = key;
            best = occurrences;
        }
    }
    snprintf(r->title, sizeof(r->title), "Skill mix");
    if (known)
        snprintf(r->detail, sizeof(r->detail), "Skill %u on %u of %u known hits", leader, best, known);
    else
        snprintf(r->detail, sizeof(r->detail), "Waiting for a known skill");
    r->fraction = known ? (float)best / (float)known : 0.f;
    draw_summary(r, 0);
    return 1;
}
BSX_RELOAD_EXPORT(summarize)
