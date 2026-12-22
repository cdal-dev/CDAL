/* Smallest BSX plugin, in plain C: it says it needs the WorldSystem, so BSX only loads it when
 * CDAL has that address for this game build, and logs what it found to BSX/bsx.log. It also logs
 * the game events, so a first run shows how often FRAME fires and what the equip fields hold.
 * Build: part of the CDAL CMake project on Windows (target hello_bsx). Install: copy
 * hello_bsx.dll to <game>/bin64/BSX/plugins. */
#include <bsx/bsx.h>
#include <cdal/cdal.h>
#include <cdal/ids.h>

#include <stdio.h>

static const uint32_t needs[] = {CDAL_ID_WorldSystem_sInstance};

static const bsx_plugin_info info = {
    sizeof(bsx_plugin_info), BSX_API_VERSION, "Hello BSX", "0.1.0", "CDAL", needs, 1, NULL, NULL, 0,
    2, /* min_api_version: the oldest plugin API it runs on */
};

static const bsx_interface* bsx;

static void on_plugins_loaded(uint32_t event, const void* data, void* user) {
    char msg[128];
    (void)event, (void)data, (void)user;
    snprintf(msg, sizeof msg, "%u plugin(s) found; game build %s", (unsigned)bsx->plugin_count(), cdal_build_name());
    bsx->log(bsx->self, BSX_LOG_INFO, msg);
}

/* Every 600th frame, so the log's timestamps give the rate without flooding it. */
static void on_frame(uint32_t event, const void* data, void* user) {
    const bsx_frame_event* e = (const bsx_frame_event*)data;
    char msg[64];
    (void)event, (void)user;
    if (e->frame != 1 && e->frame % 600 != 0) return;
    snprintf(msg, sizeof msg, "frame %llu", (unsigned long long)e->frame);
    bsx->log(bsx->self, BSX_LOG_INFO, msg);
}

static void on_save_load(uint32_t event, const void* data, void* user) {
    const bsx_save_load_event* e = (const bsx_save_load_event*)data;
    /* flags exists from BSX API 2: a replay is a load that happened before this plugin subscribed. */
    const int replayed = bsx->api_version >= 2 && (e->flags & BSX_EVENT_FLAG_REPLAYED);
    char msg[112];
    (void)event, (void)user;
    snprintf(msg, sizeof msg, "save load: key 0x%llX, argument %u%s", (unsigned long long)e->key,
             (unsigned)e->argument, replayed ? " (replayed)" : "");
    bsx->log(bsx->self, BSX_LOG_INFO, msg);
}

static void on_equip(uint32_t event, const void* data, void* user) {
    const bsx_equip_event* e = (const bsx_equip_event*)data;
    char msg[128];
    (void)user;
    snprintf(msg, sizeof msg, "%s: equipment %p, bucket %u, index %u, tag %u",
             event == BSX_EVENT_EQUIP ? "equip" : "unequip", e->equipment, (unsigned)e->bucket, (unsigned)e->index,
             (unsigned)e->tag);
    bsx->log(bsx->self, BSX_LOG_INFO, msg);
}

static void on_save_loaded(uint32_t event, const void* data, void* user) {
    const bsx_save_loaded_event* e = (const bsx_save_loaded_event*)data;
    char msg[160];
    (void)event, (void)user;
    snprintf(msg, sizeof msg, "save loaded: generation %llu, key 0x%llX, argument %u, actor %p",
             (unsigned long long)e->generation, (unsigned long long)e->key, (unsigned)e->argument, e->actor);
    bsx->log(bsx->self, BSX_LOG_INFO, msg);
}

static void on_equipment_applied(uint32_t event, const void* data, void* user) {
    const bsx_equipment_applied_event* e = (const bsx_equipment_applied_event*)data;
    char msg[240];
    (void)user;
    snprintf(msg, sizeof msg,
             "%s applied: generation %llu, actor %p, equipment %p, tag %u, row %u, word0 0x%llX, count %lld, cause %u",
             event == BSX_EVENT_EQUIP_APPLIED ? "equip" : "unequip", (unsigned long long)e->generation,
             e->actor, e->equipment, (unsigned)e->tag, (unsigned)e->row,
             (unsigned long long)e->item_word0, (long long)e->count, (unsigned)e->cause);
    bsx->log(bsx->self, BSX_LOG_INFO, msg);
}

static void subscribe(uint32_t event, bsx_event_fn fn, const char* name) {
    char msg[96];
    int r = bsx->subscribe(bsx->self, event, fn, NULL);
    if (r == BSX_OK) return;
    /* bsx.log already has the reason; the plugin carries on without this event. */
    snprintf(msg, sizeof msg, "no %s event (%d)", name, r);
    bsx->log(bsx->self, BSX_LOG_WARN, msg);
}

BSX_EXPORT const bsx_plugin_info* bsx_plugin_query(void) { return &info; }

BSX_EXPORT int bsx_plugin_load(const bsx_interface* iface) {
    char msg[128];
    void* const* world = (void* const*)cdal_address(CDAL_ID_WorldSystem_sInstance);
    bsx = iface;
    /* BSX checked the id before loading this plugin, so the address is there. */
    snprintf(msg, sizeof msg, "WorldSystem::sInstance at %p, WorldSystem at %p", (const void*)world, *world);
    iface->log(iface->self, BSX_LOG_INFO, msg);
    iface->subscribe(iface->self, BSX_EVENT_PLUGINS_LOADED, on_plugins_loaded, NULL);
    subscribe(BSX_EVENT_FRAME, on_frame, "frame");
    subscribe(BSX_EVENT_SAVE_LOAD, on_save_load, "save load");
    subscribe(BSX_EVENT_EQUIP, on_equip, "equip");
    subscribe(BSX_EVENT_UNEQUIP, on_equip, "unequip");
    subscribe(BSX_EVENT_SAVE_LOADED, on_save_loaded, "save loaded");
    subscribe(BSX_EVENT_EQUIP_APPLIED, on_equipment_applied, "equip applied");
    subscribe(BSX_EVENT_UNEQUIP_APPLIED, on_equipment_applied, "unequip applied");
    return 1;
}
