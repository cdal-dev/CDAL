/* SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0 */
#pragma once
#include <bsx/reload_live.h>

typedef struct Probe {
    bsx_live live;
    uint32_t events, invalid, calls, delivered, dropped, last, unavailable;
} Probe;
BSX_RELOAD_LIVE_MODEL(Probe, 2, live);
