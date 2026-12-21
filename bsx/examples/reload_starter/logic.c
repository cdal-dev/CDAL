/* SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0 */
#include "model.h"

static int calculate(Score* score) {
    score->points = score->base * 10u; /* Try 20u and rebuild ReloadStarter_reload. */
    ++score->updates;
    return 1; /* Commit this copy. Return zero to discard it. */
}
BSX_RELOAD_EXPORT(calculate)
