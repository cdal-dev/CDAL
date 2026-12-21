/* SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0 */
#ifndef COMBAT_REPORT_MODEL_H
#define COMBAT_REPORT_MODEL_H
#include <bsx/reload_live.h>

enum { report_capacity = 32 };
typedef struct Hit { uint32_t skill, target; } Hit;
typedef struct Report {
    bsx_live live;
    Hit recent[report_capacity]; /* newest first */
    uint64_t epoch, hits, deaths, revives;
    uint32_t count, preview, short_window;
    char title[48], detail[96];
    float fraction;
    /* Persistent local controls. The resident history is independent. */
    uint64_t tracked_hits, tracked_deaths, test_clicks;
    uint32_t count_deaths, last_skill;
    float goal;
} Report;
BSX_RELOAD_LIVE_MODEL(Report, 3, live);
#endif
