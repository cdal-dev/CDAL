/* Synthetic in-process test of the exact C plugin source, never game memory.
 * Including it also lets us exercise inaccessible ranges and the detach writer. */
#include <cdal/hooks.h>
#include <cdal/ids.h>
static const char* gate_build(void);
static int gate_matched(void);
static int gate_supports(uint32_t, int);
static cdal_result gate_require(const uint32_t*, uint32_t, char*, size_t);
static cdal_result gate_value(uint32_t, uint64_t*);
static uintptr_t gate_address(uint32_t);
static cdal_result gate_original(uintptr_t, void*, size_t, uint32_t*);
static cdal_result gate_function(uint32_t, void*, void**, const cdal_hook_options*, cdal_hook_handle*);
static cdal_result gate_mid(uint32_t, cdal_mid_fn, void*, const cdal_hook_options*, cdal_hook_handle*);
#define cdal_build_name gate_build
#define cdal_build_matched gate_matched
#define cdal_build_supports gate_supports
#define cdal_require gate_require
#define cdal_value gate_value
#define cdal_address gate_address
#define cdal_read_original gate_original
#define cdal_hook_function_id gate_function
#define cdal_hook_mid_id gate_mid
#include "bsx_selftest.c"
#undef cdal_build_name
#undef cdal_build_matched
#undef cdal_build_supports
#undef cdal_require
#undef cdal_value
#undef cdal_address
#undef cdal_read_original
#undef cdal_hook_function_id
#undef cdal_hook_mid_id
#include <stdlib.h>

#define CHECK(expr) do { if (!(expr)) { fprintf(stderr, "line %d: %s\n", __LINE__, #expr); return 1; } } while (0)
static bsx_event_fn callbacks[LAST_EVENT + 1];
static unsigned subscriptions;
static int gate_exact = 1, gate_stored = 1, gate_shape = 1, gate_hooks;
static uint32_t gate_missing;
static const char* gate_build(void) { return "future-data"; }
static int gate_matched(void) { return gate_exact; }
static int gate_supports(uint32_t id, int checked) { (void)checked; return gate_stored && id != gate_missing; }
static cdal_result gate_require(const uint32_t* ids, uint32_t count, char* missing, size_t size) {
    (void)ids; (void)count; (void)missing; (void)size; return CDAL_OK;
}
static cdal_result gate_value(uint32_t id, uint64_t* out) { (void)id; *out=8; return CDAL_OK; }
static uintptr_t gate_address(uint32_t id) { return 0x1000 + id; }
static cdal_result gate_original(uintptr_t at, void* to, size_t size, uint32_t* flags) {
    const unsigned char shape[]={0x49,0x8b,0x85,0xd0,0,0,0}; (void)at; (void)flags;
    const unsigned char shape3663[]={0x49,0x8b,0x85,0xc0,0x01,0,0}; /* the field moved +0xD0 -> +0x1C0 */
    if(size!=sizeof shape) return CDAL_E_ARGS;
    memcpy(to,gate_shape==2?shape3663:shape,size); if(!gate_shape) ((unsigned char*)to)[0]=0; return CDAL_OK;
}
static cdal_result gate_function(uint32_t id, void* fn, void** original, const cdal_hook_options* owner, cdal_hook_handle* handle) {
    (void)id; (void)fn; (void)original; (void)owner; *handle=(cdal_hook_handle)++gate_hooks; return CDAL_OK;
}
static cdal_result gate_mid(uint32_t id, cdal_mid_fn fn, void* user, const cdal_hook_options* owner, cdal_hook_handle* handle) {
    (void)id; (void)fn; (void)user; (void)owner; *handle=(cdal_hook_handle)++gate_hooks; return CDAL_OK;
}
static void mock_log(bsx_plugin* self, bsx_log_level level, const char* message) {
    (void)self; (void)level; puts(message);
}
static bsx_result mock_subscribe(bsx_plugin* self, uint32_t event, bsx_event_fn fn, void* user) {
    (void)self; (void)user;
    callbacks[event] = fn;
    ++subscriptions;
    return BSX_OK;
}

static int test_trace_ini(const char* plugins, const char* directory) {
    char ini[2048];
    snprintf(ini, sizeof ini, "%s/bsx.ini", directory);
    CHECK(WritePrivateProfileStringA("BSXSelftest", "WorldReadyTrace", NULL, ini));
    CHECK(!wr_ini_enabled(plugins));
    CHECK(WritePrivateProfileStringA("BSXSelftest", "WorldReadyTrace", "1", ini));
    CHECK(wr_ini_enabled(plugins));
#if defined(CDAL_HAS_HOOKS)
    wr_start(plugins); CHECK(wr_enabled && gate_hooks==4 && wr_terminal_state==8 && !wr_legacy);
    wr_enabled=0; memset(wr_handles,0,sizeof wr_handles); gate_hooks=0;
    gate_shape=2; wr_start(plugins); CHECK(wr_enabled && gate_hooks==4 && !wr_legacy); gate_shape=1;
    wr_enabled=0; memset(wr_handles,0,sizeof wr_handles); gate_hooks=0;
    gate_exact=0; wr_start(plugins); CHECK(!wr_enabled && !gate_hooks); gate_exact=1;
    gate_stored=0; wr_start(plugins); CHECK(!wr_enabled && !gate_hooks); gate_stored=1;
    gate_missing=CDAL_ID_LoadingManager_CompletionPropertyValue;
    wr_start(plugins); CHECK(!wr_enabled && !gate_hooks); gate_missing=0;
    gate_missing=CDAL_ID_LoadingManager_TerminalState;
    wr_start(plugins); CHECK(!wr_enabled && !gate_hooks); gate_missing=0;
    gate_shape=0; wr_start(plugins); CHECK(!wr_enabled && !gate_hooks); gate_shape=1;
#endif
    CHECK(WritePrivateProfileStringA("BSXSelftest", "WorldReadyTrace", "yes", ini));
    CHECK(!wr_ini_enabled(plugins));
    CHECK(WritePrivateProfileStringA("BSXSelftest", "WorldReadyTrace", "2", ini));
    CHECK(!wr_ini_enabled(plugins));
    CHECK(WritePrivateProfileStringA("BSXSelftest", "WorldReadyTrace", "-1", ini));
    CHECK(!wr_ini_enabled(plugins));
    CHECK(WritePrivateProfileStringA("BSXSelftest", "WorldReadyTrace", "0", ini));
    CHECK(!wr_ini_enabled(plugins));
    snprintf(ini, sizeof ini, "%s/bsx_selftest%s.dll.ini", plugins,
#ifdef BSX_SELFTEST_EARLY
             "_early"
#else
             ""
#endif
    );
    CHECK(WritePrivateProfileStringA("Selftest", "RequestTrace", NULL, ini));
    CHECK(!rt_ini_enabled(plugins));
    CHECK(WritePrivateProfileStringA("Selftest", "RequestTrace", "1", ini));
    CHECK(rt_ini_enabled(plugins));
    CHECK(WritePrivateProfileStringA("Selftest", "RequestTrace", "yes", ini));
    CHECK(!rt_ini_enabled(plugins));
    CHECK(WritePrivateProfileStringA("Selftest", "RequestTrace", "0", ini));
    CHECK(!rt_ini_enabled(plugins));
    return 0;
}

#if defined(CDAL_HAS_HOOKS)
static unsigned char fake_manager[0x300], fake_property[0x40], fake_request[0x20];
static void* forwarded_manager;
static const void* forwarded_request;
static float forwarded_delta;
static unsigned forwarded_result, update_calls;
static void fake_update(void* manager, float delta) {
    forwarded_manager = manager; forwarded_delta = delta; ++update_calls;
}
static void fake_queue(void* manager, const void* request) {
    forwarded_manager = manager; forwarded_request = request;
    ((unsigned char*)manager)[0x15C] = 1;
    ((unsigned char*)manager)[0x1DD] = 4; /* Deliberate native rewrite. */
}
static void fake_finish(void* manager, uint8_t result) {
    forwarded_manager = manager; forwarded_result = result;
    ((unsigned char*)manager)[0x15C] = 0x18;
}
static int test_world_trace(void) {
    bsx_frame_event frame = {sizeof frame, 1000};
    bsx_load_request_event load = {sizeof load, fake_manager, 3, 6};
    cdal_context ctx = {0}, before;
    wr_snapshot s;
    ULONGLONG seq;
    unsigned i, pending;
    CHECK(!wr_enabled);
    for (i = 0; i < 4; ++i) CHECK(!wr_handles[i]); /* Default installs no trace hooks. */
    wr_update_original = fake_update; wr_queue_original = fake_queue; wr_finish_original = fake_finish;
    wr_update(fake_manager, 0.125f);
    CHECK(update_calls == 1 && forwarded_manager == fake_manager && forwarded_delta == 0.125f);
    CHECK(wr_sequence == 0);
    wr_progress_offset = 0x15C; wr_stage_offset = 0x1DD; wr_blocks_offset = 0x230; wr_request_offset = 0x18;
    wr_terminal_state = 0x18;
    wr_property = (uintptr_t)fake_property;
    wr_property_value_offset = 0x31; /* Deliberately differs from the checked game value. */
    fake_manager[0x1DD] = 6; fake_manager[0x15C] = 2; fake_request[0x18] = 3;
    s = wr_sample((uintptr_t)fake_manager);
    CHECK(s.reads == 15 && s.progress == 2 && s.stage == 6 && s.blocks == 0 && s.property == 0);
    fake_property[wr_property_value_offset] = 1;
    s = wr_sample((uintptr_t)fake_manager);
    CHECK(s.reads == 15 && s.property == 1);
    fake_property[wr_property_value_offset] = 0;
    s = wr_sample(1);
    CHECK(s.reads == 8 && s.progress == 255 && s.blocks == UINT32_MAX);
    CHECK(!wr_read(&i, UINTPTR_MAX - 1, 4, sizeof i));
    wr_enabled = 1;
    wr_event_locked(BSX_EVENT_LOAD_REQUEST, 1, &load, "requested_stage=3 previous_stage=6");
    wr_event_locked(BSX_EVENT_SAVE_LOAD, 1, NULL, "replayed=0 key=0xA argument=1");
    wr_queue(fake_manager, fake_request);
    CHECK(forwarded_manager == fake_manager && forwarded_request == fake_request && fake_request[0x18] == 3);
    CHECK(wr_request == 1 && wr_last.progress == 1 && wr_last.stage == 4);
    memset(&ctx, 0xA5, sizeof ctx); ctx.rdi = ctx.r13 = (uintptr_t)fake_manager;
    before = ctx;
    wr_legacy = 1; wr_broadcast(&ctx, NULL);
    wr_legacy = 0; wr_broadcast(&ctx, NULL);
    CHECK(!memcmp(&ctx, &before, sizeof ctx)); /* Includes every flag and SIMD register. */
    fake_manager[0x15C] = 0x18;
    wr_update(fake_manager, 0.25f);
    seq = wr_sequence;
    wr_update(fake_manager, 0.5f);
    CHECK(wr_sequence == seq); /* Continuous terminal updates are not new edges. */
    CHECK(update_calls == 3 && forwarded_delta == 0.5f);
    fake_manager[0x15C] = 0x17; wr_update(fake_manager, 0.75f);
    fake_manager[0x15C] = 0x18; wr_update(fake_manager, 1.0f);
    CHECK(wr_sequence > seq + 1); /* A second terminal edge is kept. */
    /* 1.0.0.3663: Update writes 0x18 on the way and 0x19 when done (ID 775 holds 0x19). */
    wr_terminal_state = 0x19;
    fake_manager[0x15C] = 0x18; wr_update(fake_manager, 1.0f); CHECK(!wr_was_terminal);
    fake_manager[0x15C] = 0x19; wr_update(fake_manager, 1.0f); CHECK(wr_was_terminal);
    wr_terminal_state = 0x18;
    fake_manager[0x15C] = 0x18; wr_update(fake_manager, 1.0f); CHECK(wr_was_terminal);
    wr_finish(fake_manager, 0); CHECK(forwarded_result == 0 && forwarded_manager == fake_manager);
    wr_finish(fake_manager, 1); CHECK(forwarded_result == 1);
    wr_event_locked(BSX_EVENT_SAVE_LOADED, 1, NULL, "generation=1 key=0xA argument=1");
    pending = wr_pending_count; seq = wr_sequence;
    wr_frame_locked(&frame);
    CHECK(pending >= 10 && wr_pending_count == 0 && wr_sequence == seq + pending && wr_frame == 1000);
    wr_frame_locked(&frame); CHECK(wr_sequence == seq + pending);
    for (i = 0; i < 129; ++i) wr_record_locked("OVERFLOW_FIXTURE", 1, s, "synthetic=1", 1);
    CHECK(wr_pending_count == 128);
    wr_pending_count = 0;
    wr_enabled = 0;
    return 0;
}
static int test_snapshot_window(void) {
    cdal_context ctx = {0};
    LONG64 prior;
    sn_enabled = 1;
    sn_world_locked(0);
    sn_frame_locked();
    sn_actor_list_mid(&ctx, NULL);
    CHECK(!sn_armed && !sn_list_hits);
    sn_world_locked(1);
    sn_frame_locked();
    prior = sn_pending;
    CHECK(prior && sn_armed == prior);
    sn_actor_list_mid(&ctx, NULL);
    sn_actor_list_mid(&ctx, NULL);
    CHECK(!sn_armed && sn_latest.ticket == prior && sn_list_hits == 1);
    sn_world_locked(0);
    CHECK(!sn_pending && !sn_armed);
    sn_world_locked(1);
    sn_frame_locked();
    CHECK(sn_armed && sn_pending != prior && !sn_samples_taken);
    sn_world_locked(0);
    sn_samples_taken = SN_MAX_SAMPLES;
    sn_world_locked(1);
    sn_frame_locked();
    sn_actor_list_mid(&ctx, NULL);
    CHECK(!sn_armed && sn_list_hits == 1);
    sn_enabled = 0;
    sn_world_locked(0);
    return 0;
}
#endif

int main(int argc, char** argv) {
    char plugins[2048], path[2048], text[131072];
    unsigned char* pages;
    SYSTEM_INFO system;
    DWORD old;
    uintptr_t actual = 0, object = 0x12340000; /* Deliberately synthetic vtable. */
    bsx_interface iface = {0};
    bsx_frame_event frame = {sizeof frame, 100};
    bsx_save_load_event save = {sizeof save, 0xA, 1, 0};
    bsx_equip_event equip = {sizeof equip, &object, 2, 3, 4};
    bsx_save_loaded_event saved = {sizeof saved, 1, 1, 0xA, (void*)0x2000};
    bsx_world_ready_event world = {sizeof world, 1, (void*)0x2000, 3, 1};
    bsx_equipment_applied_event applied = {sizeof applied, 0, 1, (void*)0x2000, &object, 4, 5, 0, 0x6000, -1};
    uintptr_t actor_object[16] = {0}, manager_object[16] = {0}, world_object[16] = {0}, world_slot;
    bsx_title_screen_event title = {sizeof title, (void*)0x3000};
    bsx_load_request_event load = {sizeof load, (void*)0x4000, 8, 6};
    bsx_weapon_swap_event swap = {sizeof swap, &object, 1, 2};
    bsx_quick_slot_use_event use = {sizeof use, (void*)0x5000, actor_object, 3, 4, 0xFFFF, 1};
    bsx_movie_event movie = {sizeof movie, (void*)0x6000, 0, "movie/logo 1.mp4"};
    bsx_battle_state_event battle = {sizeof battle, (void*)0x7000, 1};
    FILE* file;
    size_t length;
    unsigned i;
    CHECK(argc == 2);
    GetSystemInfo(&system);
    pages = VirtualAlloc(NULL, system.dwPageSize * 2, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
    CHECK(pages);
    CHECK(guarded_copy(&actual, &object, sizeof actual) && actual == object);
    CHECK(!guarded_copy(&actual, NULL, sizeof actual));
    CHECK(VirtualProtect(pages + system.dwPageSize, system.dwPageSize, PAGE_NOACCESS, &old));
    CHECK(!guarded_copy(&actual, pages + system.dwPageSize, sizeof actual));
    CHECK(!guarded_copy(&actual, pages + system.dwPageSize - 1, sizeof actual));
    CHECK(VirtualProtect(pages, system.dwPageSize, PAGE_READWRITE | PAGE_GUARD, &old));
    CHECK(!guarded_copy(&actual, pages, sizeof actual));
    CHECK(VirtualFree(pages, 0, MEM_RELEASE));
    CHECK(!guarded_copy(&actual, pages, sizeof actual));

    CreateDirectoryA(argv[1], NULL);
    snprintf(plugins, sizeof plugins, "%s/plugins", argv[1]);
    CreateDirectoryA(plugins, NULL);
    CHECK(test_trace_ini(plugins, argv[1]) == 0);
    iface.struct_size = sizeof iface;
    iface.api_version = BSX_API_VERSION;
    iface.bsx_version = "synthetic";
    iface.plugin_dir_utf8 = plugins;
    iface.log = mock_log;
    iface.subscribe = mock_subscribe;
    CHECK(bsx_plugin_query()->flags == PLUGIN_FLAGS);
    CHECK(bsx_plugin_load(&iface));
    CHECK(!rt_enabled);
#if defined(CDAL_HAS_HOOKS)
    for (i = 0; i < RT_EVENTS; ++i) CHECK(!rt_handles[i]);
#endif
    {
        unsigned expected = 0;
        for (i = BSX_EVENT_PLUGINS_LOADED; i <= LAST_EVENT; ++i) if (event_names[i]) ++expected;
#ifdef BSX_SELFTEST_EARLY
    CHECK(subscriptions == expected - 1); /* TITLE_SCREEN skipped */
    callbacks[BSX_EVENT_TITLE_SCREEN] = callbacks[BSX_EVENT_FRAME]; /* still exercise its formatter */
#else
    CHECK(subscriptions == expected);
#endif
    }
    expected_vtable = object; /* No database/game needed; production still uses cdal_require/address. */
    /* Synthetic WorldSystem -> +0x30 manager -> +0x50 controlled actor chain. */
    manager_offset = 0x30;
    actor_offset = 0x50;
    world_object[0x30 / sizeof(uintptr_t)] = (uintptr_t)manager_object;
    manager_object[0x50 / sizeof(uintptr_t)] = (uintptr_t)actor_object;
    world_slot = (uintptr_t)world_object;
    world_global = (uintptr_t)&world_slot;
    applied.actor = actor_object;
    applied.player_flags = BSX_PLAYER_KNOWN | BSX_PLAYER_CONTROLLED;
    callbacks[BSX_EVENT_PLUGINS_LOADED](BSX_EVENT_PLUGINS_LOADED, NULL, NULL);
    for (i = 0; i < 605; ++i, ++frame.frame) callbacks[BSX_EVENT_FRAME](BSX_EVENT_FRAME, &frame, NULL);
    callbacks[BSX_EVENT_SAVE_LOAD](BSX_EVENT_SAVE_LOAD, &save, NULL);
    callbacks[BSX_EVENT_SAVE_LOADED](BSX_EVENT_SAVE_LOADED, &saved, NULL);
    callbacks[BSX_EVENT_WORLD_READY](BSX_EVENT_WORLD_READY, &world, NULL);
    callbacks[BSX_EVENT_EQUIP](BSX_EVENT_EQUIP, &equip, NULL);
    callbacks[BSX_EVENT_EQUIP_APPLIED](BSX_EVENT_EQUIP_APPLIED, &applied, NULL);
    ++object;
    callbacks[BSX_EVENT_EQUIP](BSX_EVENT_EQUIP, &equip, NULL);
    equip.equipment = NULL;
    callbacks[BSX_EVENT_EQUIP](BSX_EVENT_EQUIP, &equip, NULL);
    equip.bucket = equip.index = 65535;
    callbacks[BSX_EVENT_UNEQUIP](BSX_EVENT_UNEQUIP, &equip, NULL);
    callbacks[BSX_EVENT_UNEQUIP_APPLIED](BSX_EVENT_UNEQUIP_APPLIED, &applied, NULL);
    for (i = 0; i < 5; ++i) callbacks[BSX_EVENT_TITLE_SCREEN](BSX_EVENT_TITLE_SCREEN, &title, NULL);
    callbacks[BSX_EVENT_LOAD_REQUEST](BSX_EVENT_LOAD_REQUEST, &load, NULL);
    callbacks[BSX_EVENT_WEAPON_SWAP](BSX_EVENT_WEAPON_SWAP, &swap, NULL);
    callbacks[BSX_EVENT_QUICK_SLOT_USE](BSX_EVENT_QUICK_SLOT_USE, &use, NULL);
    callbacks[BSX_EVENT_MOVIE](BSX_EVENT_MOVIE, &movie, NULL);
    callbacks[BSX_EVENT_BATTLE_STATE](BSX_EVENT_BATTLE_STATE, &battle, NULL);
    {
        bsx_save_load_after_event a = {sizeof a, 0xA, 1, 0, (void*)0x8000, 0xFEDCBA98};
        bsx_equip_after_event b = {sizeof b, &object, 2, 3, 4, (void*)0x8000, -123};
        bsx_unequip_after_event c = {sizeof c, &object, 65535, 65535, 4, (void*)0x8000, 0};
        bsx_load_request_after_event d = {sizeof d, (void*)0x4000, 3, 6, 4};
        bsx_weapon_swap_after_event e = {sizeof e, &object, 1, 2, (void*)0x8000, -1};
        bsx_quick_slot_use_after_event f = {sizeof f, (void*)0x5000, actor_object, 3, 4, 0xFFFF, 1, (void*)0x8000, 0};
        bsx_movie_after_event g = {sizeof g, (void*)0x6000, 0, "movie/logo 1.mp4", 1};
        bsx_battle_state_after_event h = {sizeof h, (void*)0x7000, 1};
        callbacks[BSX_EVENT_SAVE_LOAD_AFTER](BSX_EVENT_SAVE_LOAD_AFTER, &a, NULL);
        callbacks[BSX_EVENT_EQUIP_AFTER](BSX_EVENT_EQUIP_AFTER, &b, NULL);
        callbacks[BSX_EVENT_UNEQUIP_AFTER](BSX_EVENT_UNEQUIP_AFTER, &c, NULL);
        callbacks[BSX_EVENT_LOAD_REQUEST_AFTER](BSX_EVENT_LOAD_REQUEST_AFTER, &d, NULL);
        callbacks[BSX_EVENT_WEAPON_SWAP_AFTER](BSX_EVENT_WEAPON_SWAP_AFTER, &e, NULL);
        callbacks[BSX_EVENT_QUICK_SLOT_USE_AFTER](BSX_EVENT_QUICK_SLOT_USE_AFTER, &f, NULL);
        callbacks[BSX_EVENT_MOVIE_AFTER](BSX_EVENT_MOVIE_AFTER, &g, NULL);
        for (i = 0; i < 605; ++i) callbacks[BSX_EVENT_BATTLE_STATE_AFTER](BSX_EVENT_BATTLE_STATE_AFTER, &h, NULL);
        bsx_hit_event hit = {sizeof hit, 123, 456, 789, 1, 8, 999};
        bsx_key_event key = {sizeof key, 116, 63, 1, 0, BSX_KEY_MOD_CTRL, 1, 0};
        for (i = 0; i < 605; ++i) callbacks[BSX_EVENT_KEY](BSX_EVENT_KEY, &key, NULL);
        bsx_death_event death = {sizeof death, 456, 123, 2, 8, 999};
        bsx_revive_event revive = {sizeof revive, 456, 3, 8, 999};
        callbacks[BSX_EVENT_HIT](BSX_EVENT_HIT, &hit, NULL);
        callbacks[BSX_EVENT_DEATH](BSX_EVENT_DEATH, &death, NULL);
        callbacks[BSX_EVENT_REVIVE](BSX_EVENT_REVIVE, &revive, NULL);
        bsx_stat_change_event stat = {sizeof stat, BSX_STAT_SOURCE_ACTOR, &object, 123, -1000, &object, &object};
        for (i = 0; i < 605; ++i) callbacks[BSX_EVENT_STAT_CHANGE](BSX_EVENT_STAT_CHANGE, &stat, NULL);
    }
    use.actor = (void*)0x5001;
    callbacks[BSX_EVENT_QUICK_SLOT_USE](BSX_EVENT_QUICK_SLOT_USE, &use, NULL);
    saved.struct_size = 4;
    callbacks[BSX_EVENT_SAVE_LOADED](BSX_EVENT_SAVE_LOADED, &saved, NULL);
#if defined(CDAL_HAS_HOOKS)
    CHECK(test_world_trace() == 0);
    CHECK(test_snapshot_window() == 0);
#endif
    summary("periodic"); /* Exercise formatting without a 60-second test delay. */
    DllMain(NULL, DLL_PROCESS_DETACH, (void*)1);
#ifdef BSX_SELFTEST_EARLY
    snprintf(path, sizeof path, "%s/bsx_selftest_early.log", argv[1]);
#else
    snprintf(path, sizeof path, "%s/bsx_selftest.log", argv[1]);
#endif
    CHECK(fopen_s(&file, path, "rb") == 0);
    CHECK(file);
    length = fread(text, 1, sizeof text - 1, file);
    fclose(file);
    text[length] = 0;
    CHECK(strstr(text, "phase=" PHASE));
    CHECK(strstr(text, "main=unknown main_tid=0"));
    CHECK(strstr(text, "vtable_check=match"));
    CHECK(strstr(text, "vtable_check=mismatch"));
    CHECK(strstr(text, "vtable_check=unreadable"));
    CHECK(strstr(text, "payload=invalid"));
    CHECK(strstr(text, "count=-1"));
    CHECK(strstr(text, "SUMMARY reason=periodic"));
    CHECK(strstr(text, "SUMMARY reason=shutdown"));
    CHECK(strstr(text, "FRAME=605 SAVE_LOAD=1 EQUIP=3 UNEQUIP=1 SAVE_LOADED=2 EQUIP_APPLIED=1 UNEQUIP_APPLIED=1"
                       " WORLD_READY=1 TITLE_SCREEN=5 LOAD_REQUEST=1 WEAPON_SWAP=1 QUICK_SLOT_USE=2 MOVIE=1"
                       " BATTLE_STATE=1 STAT_CHANGE=605"));
    CHECK(strstr(text, "player_flags=3 vtable="));
    CHECK(strstr(text, "controlled_check=same"));
    CHECK(strstr(text, "controlled_check=different"));
    CHECK(strstr(text, "requested_stage=8 previous_stage=6"));
    CHECK(strstr(text, "generation=1 actor=0x2000 requested_stage=3 follows_save=1 dispatch_frame=705"));
    CHECK(strstr(text, "slot=1 slot2=2 vtable="));
    CHECK(strstr(text, "path=movie/logo?1.mp4"));
    CHECK(strstr(text, "in_battle=1"));
    CHECK(strstr(text, "native_result=0x8000 result=4275878552"));
    CHECK(strstr(text, "native_result=0x8000 result=-123"));
    CHECK(strstr(text, "current_stage=4"));
    CHECK(strstr(text, "path=movie/logo?1.mp4 result=1"));
    CHECK(strstr(text, "SAVE_LOAD_AFTER=1 EQUIP_AFTER=1 UNEQUIP_AFTER=1 LOAD_REQUEST_AFTER=1"
                       " WEAPON_SWAP_AFTER=1 QUICK_SLOT_USE_AFTER=1 MOVIE_AFTER=1 BATTLE_STATE_AFTER=605"));
    CHECK(strstr(text, "stat_id=123 delta=-1000 source_raw=0x"));
    CHECK(strstr(text, "source_kind=1 source_vtable=0x"));
    CHECK(strstr(text, "timing=before"));
    CHECK(strstr(text, "event_count=600 "));
    CHECK(!strstr(text, "event_count=4 "));
    CHECK(strstr(text, "WORLD_TRACE_CONFIG enabled=0"));
    CHECK(strstr(text, "REQUEST_TRACE_CONFIG enabled=0"));
#if defined(CDAL_HAS_HOOKS)
    CHECK(strstr(text, "kind=CANDIDATE_BROADCAST"));
    CHECK(strstr(text, "kind=CANDIDATE_UPDATE_RETURN"));
    CHECK(strstr(text, "after_kind=SAVE_LOAD"));
    CHECK(strstr(text, "attacker_key=123 target_key=456 skill_key=789 combat_sequence=1 generation=8 producer_tid=999"));
    CHECK(strstr(text, "actor_key=456 source_key=123 combat_sequence=2"));
    CHECK(strstr(text, "actor_key=456 combat_sequence=3"));
    CHECK(strstr(text, "virtual_key=116 scan_code=63 down=1 repeat=0 modifiers=1 repeat_count=1 flags=0"));
    CHECK(strstr(text, "KEY=605 HIT=1 DEATH=1 REVIVE=1"));
    CHECK(strstr(text, "after_kind=SAVE_LOADED"));
    CHECK(strstr(text, "after_kind=LOAD_REQUEST"));
    CHECK(strstr(text, "after_kind=CANDIDATE_BROADCAST"));
    CHECK(strstr(text, "native_result=0"));
    CHECK(strstr(text, "reason=first_frame_queue_full trace_valid=0"));
#endif
    puts("selftest: guards, all payloads, player check, frame and title sampling and summaries passed");
    puts("world trace: opt-in ini, default off, guarded snapshots, native forwarding, unchanged context, edges and first frames passed");
    return 0;
}
