/* Offline test of the exact Fight Tally source with a fake BSX, never the game. It checks that each
 * feature switches off on its own and that the counts survive a co-save round trip. */
/* cdal.h first, so its declaration of cdal_build_name keeps its own name and linkage; the
 * plugin's calls then go to the fake below. */
#include <cdal/cdal.h>
static const char* fake_build_name(void) { return "1.0.0.3576"; }
#define cdal_build_name fake_build_name
#include "fight_tally.c"
#undef cdal_build_name

#include <stdlib.h>

#define CHECK(expr) do { if (!(expr)) { fprintf(stderr, "line %d: %s\n", __LINE__, #expr); return 1; } } while (0)

/* What the fake BSX offers in one run. */
static int have_combat, have_keys, have_cosave, have_save_loaded, have_settings;
static bsx_event_fn subscribed[32];
static char last_log[512], last_status[256];
static unsigned warnings;
static bsx_event_fn key_fn;
static uint32_t key_vk, key_mods;
static int keys_taken, on_load = 1;
static bsx_setting_changed_fn changed_fn;
static void* changed_user;
static uint32_t chosen_vk, chosen_mods;
static bsx_cosave_callbacks saved_callbacks;
static int cosave_registered;

static void fake_log(bsx_plugin* self, bsx_log_level level, const char* message) {
    (void)self;
    if (level == BSX_LOG_WARN) warnings++;
    snprintf(last_log, sizeof last_log, "%s", message);
    puts(message);
}
static bsx_result fake_subscribe(bsx_plugin* self, uint32_t event, bsx_event_fn fn, void* user) {
    (void)self, (void)user;
    if (event >= BSX_EVENT_HIT && event <= BSX_EVENT_REVIVE && !have_combat) return BSX_E_UNAVAILABLE;
    /* Refuse REVIVE alone once, so the test sees the all-or-none undo. */
    if (event == BSX_EVENT_REVIVE && have_combat == 2) return BSX_E_UNAVAILABLE;
    if (event == BSX_EVENT_SAVE_LOADED && !have_save_loaded) return BSX_E_UNAVAILABLE;
    subscribed[event] = fn;
    return BSX_OK;
}
static bsx_result fake_unsubscribe(bsx_plugin* self, uint32_t event, bsx_event_fn fn) {
    (void)self;
    if (subscribed[event] != fn) return BSX_E_NOT_FOUND;
    subscribed[event] = NULL;
    return BSX_OK;
}
static int32_t fake_config_int(bsx_plugin* self, const char* section, const char* key, int32_t fallback) {
    (void)self, (void)section;
    return strcmp(key, "OnLoad") ? fallback : on_load;
}
static void fake_status(bsx_plugin* self, const char* text) {
    (void)self;
    snprintf(last_status, sizeof last_status, "%s", text ? text : "");
}
static bsx_result fake_register_key(bsx_plugin* self, uint32_t vk, uint32_t mods, bsx_event_fn fn, void* user,
                                    const char* label, uint64_t* token) {
    (void)self, (void)user, (void)label;
    key_fn = fn, key_vk = vk, key_mods = mods, *token = 7, keys_taken++;
    return BSX_OK;
}
static bsx_result fake_remove_key(bsx_plugin* self, uint64_t token) {
    (void)self;
    if (token != 7) return BSX_E_NOT_FOUND;
    key_fn = NULL, keys_taken--;
    return BSX_OK;
}
static const bsx_hotkeys_service_v1 fake_keys = {sizeof(bsx_hotkeys_service_v1), 1, fake_register_key, fake_remove_key};

static bsx_result fake_on_change(bsx_plugin* self, bsx_setting_changed_fn fn, void* user) {
    (void)self;
    changed_fn = fn, changed_user = user;
    return BSX_OK;
}
static bsx_result fake_get_hotkey(bsx_plugin* self, const char* section, const char* key, uint32_t* vk, uint32_t* mods) {
    (void)self;
    if (strcmp(section, "Report") || strcmp(key, "Hotkey")) return BSX_E_NOT_FOUND;
    *vk = chosen_vk, *mods = chosen_mods;
    return BSX_OK;
}
static bsx_settings_service_v1 fake_settings = {0};

static bsx_result fake_register_data(bsx_plugin* owner, const char* name, const bsx_cosave_callbacks* cb,
                                     bsx_cosave_handle* out) {
    (void)owner;
    if (strcmp(name, "tally") != 0) return BSX_E_ARGS;
    saved_callbacks = *cb, cosave_registered = 1, *out = 1;
    return BSX_OK;
}
static bsx_result fake_unregister_data(bsx_plugin* owner, bsx_cosave_handle h) { (void)owner, (void)h; return BSX_OK; }
static int fake_ready(bsx_plugin* owner, bsx_cosave_handle h) { (void)owner, (void)h; return 1; }
static const bsx_cosave_service_v1 fake_cosave = {sizeof(bsx_cosave_service_v1), 1, fake_register_data,
                                                  fake_unregister_data, fake_ready};

static void* fake_get_service(const char* name) {
    if (!strcmp(name, BSX_HOTKEYS_SERVICE)) return have_keys ? (void*)&fake_keys : NULL;
    if (!strcmp(name, BSX_COSAVE_SERVICE)) return have_cosave ? (void*)&fake_cosave : NULL;
    if (!strcmp(name, BSX_SETTINGS_SERVICE)) return have_settings ? (void*)&fake_settings : NULL;
    return NULL;
}

static bsx_interface fake = {0};

/* The co-save writer keeps the one blob a save callback writes. */
static unsigned char blob[64];
static uint32_t blob_size;
static bsx_result fake_write(void* context, const void* bytes, uint32_t size) {
    (void)context;
    if (size > sizeof blob) return BSX_E_ARGS;
    memcpy(blob, bytes, size), blob_size = size;
    return BSX_OK;
}

static void start(int combat, int keys, int cosave_on, int save_loaded) {
    memset(subscribed, 0, sizeof subscribed);
    have_combat = combat, have_keys = keys, have_cosave = cosave_on, have_save_loaded = save_loaded;
    warnings = 0, key_fn = NULL, keys_taken = 0, cosave_registered = 0;
    have_settings = 0, changed_fn = NULL, on_load = 1;
    combat_on = report_on = per_save_on = 0;
    fake.struct_size = sizeof fake;
    fake.api_version = BSX_API_VERSION;
    fake.bsx_version = "0.3.0";
    fake.log = fake_log;
    fake.subscribe = fake_subscribe;
    fake.unsubscribe = fake_unsubscribe;
    fake.config_int = fake_config_int;
    fake.set_status = fake_status;
    fake.get_service = fake_get_service;
}

static void fire(uint32_t event, const void* payload) { subscribed[event](event, payload, NULL); }

int main(void) {
    const bsx_plugin_info* i = bsx_plugin_query();
    bsx_hit_event hit = {sizeof hit, 1, 2, 3, 1, 1, 1};
    bsx_death_event death = {sizeof death, 42, 1, 2, 1, 1};
    bsx_revive_event revive = {sizeof revive, 42, 3, 1, 1};
    bsx_key_event key = {sizeof key, 0x54, 0, 1, 0, 3, 1, 0};
    bsx_cosave_writer writer = {sizeof writer, sizeof blob, NULL, fake_write};
    bsx_cosave_reader reader = {sizeof reader, BSX_COSAVE_PRESENT, NULL, 0};

    CHECK(i->struct_size == sizeof *i && i->min_api_version == 3 && !strcmp(i->name, "Fight Tally"));
    CHECK(i->cdal_ids == NULL && i->cdal_id_count == 0 && i->flags == 0);

    /* Everything on. */
    start(1, 1, 1, 1);
    CHECK(bsx_plugin_load(&fake) == 1 && warnings == 0);
    CHECK(combat_on && report_on && per_save_on && cosave_registered);
    CHECK(strstr(last_log, "game build 1.0.0.3576") && strstr(last_log, "per-save data on"));
    CHECK(key_vk == 0x54 && key_mods == 3 && subscribed[BSX_EVENT_SAVE_LOADED] && subscribed[BSX_EVENT_FRAME]);
    fire(BSX_EVENT_HIT, &hit), fire(BSX_EVENT_HIT, &hit), fire(BSX_EVENT_DEATH, &death), fire(BSX_EVENT_REVIVE, &revive);
    key_fn(BSX_EVENT_KEY, &key, NULL);
    CHECK(!strcmp(last_status, "2 hits, 1 deaths, 1 revives"));
    CHECK(strstr(last_log, "last death: actor key 42") != NULL);

    /* Save, then load a save without our data: counts reset. */
    CHECK(saved_callbacks.save(saved_callbacks.user, &writer) == 1 && blob_size == sizeof(tally));
    reader.status = BSX_COSAVE_MISSING;
    saved_callbacks.load(saved_callbacks.user, &reader);
    CHECK(counts.hits == 0 && counts.deaths == 0 && last_death_key == 0);
    /* Load the saved blob back: the counts return. */
    reader.status = BSX_COSAVE_PRESENT, reader.bytes = blob, reader.size = blob_size;
    saved_callbacks.load(saved_callbacks.user, &reader);
    CHECK(counts.hits == 2 && counts.deaths == 1 && counts.revives == 1);
    /* A wrong size or version is not trusted. */
    reader.size = blob_size - 1;
    saved_callbacks.load(saved_callbacks.user, &reader);
    CHECK(counts.hits == 0);
    ((tally*)blob)->version = 99, reader.size = blob_size;
    saved_callbacks.load(saved_callbacks.user, &reader);
    CHECK(counts.hits == 0 && counts.version == TALLY_VERSION);
    /* A load co-save did not see gives no load callback: the counts start again after 600 frames. */
    fire(BSX_EVENT_HIT, &hit), fire(BSX_EVENT_SAVE_LOADED, NULL);
    for (int f = 0; f < 599; ++f) fire(BSX_EVENT_FRAME, NULL);
    CHECK(counts.hits == 1);
    fire(BSX_EVENT_FRAME, NULL);
    CHECK(counts.hits == 0 && strstr(last_log, "save loaded without co-save data"));
    /* A load co-save did see keeps its data, however many frames follow. */
    ((tally*)blob)->version = TALLY_VERSION;
    fire(BSX_EVENT_SAVE_LOADED, NULL), saved_callbacks.load(saved_callbacks.user, &reader);
    for (int f = 0; f < 700; ++f) fire(BSX_EVENT_FRAME, NULL);
    CHECK(counts.hits == 2 && counts.deaths == 1);

    /* No combat events: the other two features stay on. */
    start(0, 1, 1, 1);
    CHECK(bsx_plugin_load(&fake) == 1 && warnings == 1);
    CHECK(!combat_on && report_on && per_save_on && subscribed[BSX_EVENT_HIT] == NULL);

    /* Revive refused: hit and death are undone too, so the counts never mislead. */
    start(2, 1, 1, 1);
    CHECK(bsx_plugin_load(&fake) == 1 && !combat_on);
    CHECK(subscribed[BSX_EVENT_HIT] == NULL && subscribed[BSX_EVENT_DEATH] == NULL);

    /* No hotkey service and no co-save: combat stays on and counts reset at each save load. */
    start(1, 0, 0, 1);
    CHECK(bsx_plugin_load(&fake) == 1 && warnings == 2);
    CHECK(combat_on && !report_on && !per_save_on && subscribed[BSX_EVENT_SAVE_LOADED] != NULL);
    fire(BSX_EVENT_HIT, &hit);
    fire(BSX_EVENT_SAVE_LOADED, NULL);
    CHECK(counts.hits == 0 && strstr(last_log, "since the last save load") && !strcmp(last_status, "0 hits, 0 deaths, 0 revives"));

    /* The settings page: the player's key is used, another choice replaces it, none removes it. */
    fake_settings.struct_size = sizeof fake_settings, fake_settings.api_version = BSX_SETTINGS_VERSION;
    fake_settings.on_change = fake_on_change, fake_settings.get_hotkey = fake_get_hotkey;
    start(1, 1, 0, 1);
    have_settings = 1, chosen_vk = 0x77, chosen_mods = 0;
    CHECK(bsx_plugin_load(&fake) == 1 && report_on && key_vk == 0x77 && key_mods == 0 && changed_fn);
    chosen_vk = 0x54, chosen_mods = 5;
    changed_fn("Report", "Hotkey", "Ctrl+Shift+T", changed_user);
    CHECK(report_on && key_vk == 0x54 && key_mods == 5 && keys_taken == 1);
    chosen_vk = 0;
    changed_fn("Report", "Hotkey", "", changed_user);
    CHECK(!report_on && keys_taken == 0 && strstr(last_log, "no key chosen"));
    /* OnLoad off: a save load starts the counts again without a line in the log. */
    on_load = 0, last_log[0] = 0;
    fire(BSX_EVENT_HIT, &hit), fire(BSX_EVENT_SAVE_LOADED, NULL);
    CHECK(counts.hits == 0 && !last_log[0]);

    /* Nothing at all: the plugin still loads and says so. */
    start(0, 0, 0, 0);
    CHECK(bsx_plugin_load(&fake) == 1 && warnings == 4);
    CHECK(strstr(last_log, "combat tally off, hotkey report off, per-save data off"));

    puts("fight_tally: all checks passed");
    return 0;
}
