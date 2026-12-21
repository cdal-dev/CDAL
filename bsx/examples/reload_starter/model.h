/* SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0 */
#ifndef RELOAD_STARTER_MODEL_H
#define RELOAD_STARTER_MODEL_H
#include <bsx/reload.h>

/* Shared by the plugin and the calculation. Bump the revision if the
 * fields or their meaning change, then rebuild both with the game closed. */
typedef struct Score {
    uint32_t base, points;
    uint64_t updates;
} Score;
BSX_RELOAD_MODEL(Score, 1);
#endif
