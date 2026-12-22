/* Fight Tally: a sample BSX plugin written the way a mod author outside CDAL would write one.
 *
 * It counts the hits, deaths and revives BSX observes, keeps the counts with each save, and logs
 * them when you press a hotkey (Ctrl+Alt+T by default). It describes its settings once, and BSX
 * shows them on a page in the overlay and in CDAL Companion. It reads the game only through BSX events
 * and never changes the game. Each of its three features switches itself off on its own, with one
 * log line that says why, and the others keep working:
 *
 *   combat tally   needs [BSX] CombatEvents on (the default) and a game build whose database
 *                  has the combat IDs checked;
 *   hotkey report  needs BSX's hotkey service (API 3, [BSX] Keys=1, the default);
 *   per-save data  needs [BSX] CoSave=1 (and WorldReady on, the default); without it the counts start again at
 *                  every save load and live only until the game closes.
 *
 * Every callback below runs on the game's frame thread, one at a time, so the counts need no lock.
 *
 * Build it on its own against the SDK (see CMakeLists.txt and bsx/FIRST_PLUGIN.md), or as
 * part of the CDAL CMake project on Windows (target fight_tally). Install: copy fight_tally.dll
 * to <game>/bin64/BSX/plugins. */
#include <bsx/bsx.h>
#include <bsx/hotkeys.h>
#include <bsx/settings.h>
#include <cdal/cdal.h>

#include <stddef.h>
#include <stdio.h>
#include <string.h>

/* No CDAL IDs: the plugin only uses BSX events. A plugin that reads or hooks the game lists
 * every ID it can't run without here, and BSX then loads it only when they all resolve. */
static const bsx_plugin_info info = {
    sizeof(bsx_plugin_info), BSX_API_VERSION, "Fight Tally", "1.1.0", "Example author",
    NULL, 0,   /* CDAL ids */
    NULL,      /* plugins it requires */
    NULL,      /* plugins to load first if they are installed */
    0,         /* flags: a normal-phase plugin */
    3,         /* min_api_version: hotkeys, combat events and co-save came with API 3 */
    NULL,      /* version_rules: which versions of other plugins it needs or clashes with */
};

/* The settings, described once. BSX checks the player's fight_tally.dll.ini against this, shows the
 * page and saves what the player changes. The values used below are the described defaults too, for
 * a BSX from before BSX.Settings/1. */
BSX_PLUGIN_SETTINGS({
    "title": "Fight Tally",
    "section": "Report",
    "items": [
        {"type": "hotkey", "key": "Hotkey", "label": "Log the tally", "default": "Ctrl+Alt+T"},
        {"type": "checkbox", "key": "OnLoad", "label": "Also log it when a save loads", "default": true}
    ]
});

/* What is kept with each save. version lets a later release read older saves. */
typedef struct tally {
    uint32_t version;
    uint32_t hits, deaths, revives;
} tally;
enum { TALLY_VERSION = 1 };

static const bsx_interface* bsx;
static tally counts;
static int combat_on, report_on, per_save_on;
static bsx_cosave_handle cosave_handle;
static unsigned waiting_frames; /* frames left for co-save data after a SAVE_LOADED */
static uint32_t last_death_key; /* not kept with the save: keys only last for one session */

static void say(bsx_log_level level, const char* text) { bsx->log(bsx->self, level, text); }

static void reset(void) {
    last_death_key = 0;
    memset(&counts, 0, sizeof counts);
    counts.version = TALLY_VERSION;
}

static void report(const char* why) {
    char msg[200];
    snprintf(msg, sizeof msg, "%s: %u hits, %u deaths, %u revives since %s", why, (unsigned)counts.hits,
             (unsigned)counts.deaths, (unsigned)counts.revives,
             per_save_on ? "this save was started (kept with the save)" : "the last save load");
    say(BSX_LOG_INFO, msg);
    if (last_death_key) {
        snprintf(msg, sizeof msg, "last death: actor key %u", (unsigned)last_death_key);
        say(BSX_LOG_INFO, msg);
    }
    snprintf(msg, sizeof msg, "%u hits, %u deaths, %u revives", (unsigned)counts.hits, (unsigned)counts.deaths,
             (unsigned)counts.revives);
    bsx->set_status(bsx->self, msg);
}

/* config_int gives the player's newest choice: no code is needed for a change to take effect. */
static void report_load(const char* why) {
    if (bsx->config_int(bsx->self, "Report", "OnLoad", 1)) report(why);
}

/* --- Feature 1: the combat tally ------------------------------------------------------------- */

/* Copy what you need from an event payload: it is only valid during the callback. Read a field
 * only when struct_size covers it, so a later BSX with a longer payload keeps working. */
static void on_hit(uint32_t event, const void* data, void* user) {
    (void)event, (void)data, (void)user;
    counts.hits++;
}
static void on_death(uint32_t event, const void* data, void* user) {
    const bsx_death_event* e = (const bsx_death_event*)data;
    (void)event, (void)user;
    counts.deaths++;
    if (e->struct_size >= offsetof(bsx_death_event, actor_key) + sizeof e->actor_key) last_death_key = e->actor_key;
}
static void on_revive(uint32_t event, const void* data, void* user) {
    (void)event, (void)data, (void)user;
    counts.revives++;
}

static void start_combat(void) {
    static const struct { uint32_t event; bsx_event_fn fn; } events[] = {
        {BSX_EVENT_HIT, on_hit}, {BSX_EVENT_DEATH, on_death}, {BSX_EVENT_REVIVE, on_revive}};
    char msg[200];
    size_t i;
    for (i = 0; i < sizeof events / sizeof events[0]; i++) {
        bsx_result r = bsx->subscribe(bsx->self, events[i].event, events[i].fn, NULL);
        if (r != BSX_OK) {
            /* All three or none: undo the ones that worked, so the counts never mislead. */
            while (i-- > 0) bsx->unsubscribe(bsx->self, events[i].event, events[i].fn);
            snprintf(msg, sizeof msg,
                     "combat tally off (BSX result %d): bsx.log says "
                     "why if it is already set",
                     (int)r);
            say(BSX_LOG_WARN, msg);
            return;
        }
    }
    combat_on = 1;
}

/* --- Feature 2: the hotkey report ------------------------------------------------------------ */

static void on_report_key(uint32_t event, const void* data, void* user) {
    (void)event, (void)data, (void)user;
    report("tally");
}

/* Takes the key from the settings. Also runs when the player picks another one. */
static void set_report_key(const bsx_settings_service_v1* settings) {
    static uint64_t token;
    const bsx_hotkeys_service_v1* keys = (const bsx_hotkeys_service_v1*)bsx->get_service(BSX_HOTKEYS_SERVICE);
    uint32_t vk = 0x54, mods = 3; /* Ctrl+Alt+T, for a BSX without the settings service */
    bsx_result r;
    char msg[160];
    /* A service is a struct of function pointers: check its size before you use a field. */
    if (!keys || keys->struct_size < sizeof *keys || !keys->register_key) {
        say(BSX_LOG_WARN, "hotkey report off: this BSX has no hotkey service");
        return;
    }
    if (report_on) keys->remove(bsx->self, token);
    report_on = 0;
    if (settings) settings->get_hotkey(bsx->self, "Report", "Hotkey", &vk, &mods);
    if (!vk) {
        say(BSX_LOG_INFO, "hotkey report off: no key chosen");
        return;
    }
    r = keys->register_key(bsx->self, vk, mods, on_report_key, NULL, NULL, &token);
    if (r != BSX_OK) {
        snprintf(msg, sizeof msg, "hotkey report off: key %u with modifiers %u refused (BSX result %d)",
                 (unsigned)vk, (unsigned)mods, (int)r);
        say(BSX_LOG_WARN, msg);
        return;
    }
    report_on = 1;
}

/* The player changed a setting in the overlay. */
static void on_setting(const char* section, const char* key, const char* value, void* user) {
    (void)section, (void)value;
    if (!strcmp(key, "Hotkey")) set_report_key((const bsx_settings_service_v1*)user);
}

static void start_report(void) {
    const bsx_settings_service_v1* settings = (const bsx_settings_service_v1*)bsx->get_service(BSX_SETTINGS_SERVICE);
    if (settings && (settings->struct_size < sizeof *settings || settings->api_version != BSX_SETTINGS_VERSION))
        settings = NULL;
    if (settings) settings->on_change(bsx->self, on_setting, (void*)settings);
    set_report_key(settings);
}

/* --- Feature 3: per-save data ---------------------------------------------------------------- */

static int on_cosave_save(void* user, bsx_cosave_writer* writer) {
    (void)user;
    return writer->write(writer->context, &counts, sizeof counts) == BSX_OK;
}

static void on_cosave_load(void* user, const bsx_cosave_reader* reader) {
    tally loaded;
    (void)user;
    waiting_frames = 0;
    /* Data from disk is not trusted: check status, size and version before you use it. */
    if (reader->status == BSX_COSAVE_PRESENT && reader->size == sizeof loaded) {
        memcpy(&loaded, reader->bytes, sizeof loaded);
        if (loaded.version == TALLY_VERSION) {
            counts = loaded;
            report_load("save loaded");
            return;
        }
    }
    reset(); /* a new save, an older save without our data, or data we can't read */
    if (reader->status != BSX_COSAVE_PENDING) report_load("save loaded");
}

/* With co-save: a load whose save co-save did not see (for example one BSX could not match to a
   slot) gets no load callback. Start again then too, so old counts never carry over silently. */
static void on_save_loaded_cosave(uint32_t event, const void* data, void* user) {
    (void)event, (void)data, (void)user;
    waiting_frames = 600; /* about 10 s at 60 fps; the co-save callback normally comes a few frames later */
}
static void on_frame(uint32_t event, const void* data, void* user) {
    (void)event, (void)data, (void)user;
    if (waiting_frames && !--waiting_frames) {
        reset();
        report_load("save loaded without co-save data");
    }
}

/* Without co-save: start again at every save load. */
static void on_save_loaded(uint32_t event, const void* data, void* user) {
    (void)event, (void)data, (void)user;
    reset();
    report_load("save loaded");
}

static void start_per_save(void) {
    static const bsx_cosave_callbacks callbacks = {sizeof(bsx_cosave_callbacks), on_cosave_save, on_cosave_load, NULL};
    const bsx_cosave_service_v1* service = (const bsx_cosave_service_v1*)bsx->get_service(BSX_COSAVE_SERVICE);
    char msg[160];
    bsx_result r = BSX_E_UNAVAILABLE;
    if (service && service->struct_size >= sizeof *service && service->register_data)
        r = service->register_data(bsx->self, "tally", &callbacks, &cosave_handle);
    if (r == BSX_OK) {
        per_save_on = 1;
        /* Optional: without these two, a load co-save did not see keeps the previous counts. */
        if (bsx->subscribe(bsx->self, BSX_EVENT_FRAME, on_frame, NULL) == BSX_OK &&
            bsx->subscribe(bsx->self, BSX_EVENT_SAVE_LOADED, on_save_loaded_cosave, NULL) != BSX_OK)
            bsx->unsubscribe(bsx->self, BSX_EVENT_FRAME, on_frame);
        return;
    }
    if (service)
        snprintf(msg, sizeof msg, "per-save data off (BSX result %d); counts start again at each save load", (int)r);
    else
        snprintf(msg, sizeof msg, "per-save data off: set [BSX] CoSave=1 in BSX/bsx.ini; counts "
                                  "start again at each save load");
    say(BSX_LOG_WARN, msg);
    if (bsx->subscribe(bsx->self, BSX_EVENT_SAVE_LOADED, on_save_loaded, NULL) != BSX_OK)
        say(BSX_LOG_WARN, "no SAVE_LOADED event either: counts run for the whole session");
}

/* --- Entry points ---------------------------------------------------------------------------- */

BSX_EXPORT const bsx_plugin_info* bsx_plugin_query(void) { return &info; }

BSX_EXPORT int bsx_plugin_load(const bsx_interface* iface) {
    char msg[200];
    bsx = iface;
    reset();
    start_combat();
    start_report();
    start_per_save();
    snprintf(msg, sizeof msg, "Fight Tally 1.1.0 on BSX %s, game build %s: combat tally %s, hotkey report %s, "
             "per-save data %s", iface->bsx_version, cdal_build_name(), combat_on ? "on" : "off",
             report_on ? "on" : "off", per_save_on ? "on" : "off");
    say(BSX_LOG_INFO, msg);
    /* Returning 0 would mark the plugin failed. Keep running with what works: the log says what is off. */
    return 1;
}
