/* SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0 */
#include "model.h"
#include <stdio.h>

static const bsx_plugin_info info = {
    sizeof(bsx_plugin_info), BSX_API_VERSION, "Reload Starter", "1.0.0", "BSX example",
    NULL, 0, NULL, NULL, 0, 3
};
static const bsx_interface* bsx;
static Score score = {2, 0, 0}; /* The resident plugin owns the data. */

static void frame(uint32_t event, const void* data, void* user) {
    (void)event;
    (void)data;
    (void)user;
    if (!bsx_reload_update(&score)) {
        score.points = score.base; /* Fallback while the first DLL loads. */
        return;
    }

    /* Log once per accepted build. No overlay or extra event needed. */
    static uint64_t last = 0;
    const bsx_reload_info state = bsx_reload_status();
    if (last == state.generation) return;
    last = state.generation;
    char line[128];
    snprintf(line, sizeof(line), "points=%u updates=%llu", score.points,
             (unsigned long long)score.updates);
    bsx->log(bsx->self, BSX_LOG_INFO, line);
}

#ifdef __cplusplus
extern "C" {
#endif
BSX_EXPORT const bsx_plugin_info* bsx_plugin_query(void) { return &info; }

BSX_EXPORT int bsx_plugin_load(const bsx_interface* api) {
    bsx = api;
    return bsx_reload_subscribe(api, frame, NULL) == BSX_OK;
}
#ifdef __cplusplus
}
#endif
