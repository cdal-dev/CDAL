/* Read-only BSX API-3 trace plugin. See TRACE.md for the log contract and limits.
 * No game access in DllMain; process detach only writes a final counter snapshot.
 * SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0 */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <bsx/bsx.h>
#include <cdal/cdal.h>
#include <cdal/ids.h>
#include <stddef.h>
#include <stdio.h>
#include <string.h>
#include <wchar.h>

#ifdef BSX_SELFTEST_EARLY
#define PLUGIN_NAME "BSX Selftest Early"
#define PHASE "early"
#define LOG_NAME L"\\..\\bsx_selftest_early.log"
#define PLUGIN_FLAGS BSX_PLUGIN_EARLY
#else
#define PLUGIN_NAME "BSX Selftest"
#define PHASE "normal"
#define LOG_NAME L"\\..\\bsx_selftest.log"
#define PLUGIN_FLAGS 0
#endif

static const bsx_plugin_info info = {
    sizeof(bsx_plugin_info), BSX_API_VERSION, PLUGIN_NAME, "0.1.0", "CDAL",
    NULL, 0, NULL, NULL, PLUGIN_FLAGS, 3
};
#define LAST_EVENT BSX_EVENT_REVIVE
static const char* const event_names[] = {
    "NONE", "PLUGINS_LOADED", "FRAME", "SAVE_LOAD", "EQUIP", "UNEQUIP",
    "SAVE_LOADED", "EQUIP_APPLIED", "UNEQUIP_APPLIED", "WORLD_READY", "TITLE_SCREEN",
    "LOAD_REQUEST", "WEAPON_SWAP", "QUICK_SLOT_USE", "MOVIE", "BATTLE_STATE",
    "STAT_CHANGE",
    "SAVE_LOAD_AFTER", "EQUIP_AFTER", "UNEQUIP_AFTER", "LOAD_REQUEST_AFTER",
    "WEAPON_SWAP_AFTER", "QUICK_SLOT_USE_AFTER", "MOVIE_AFTER", "BATTLE_STATE_AFTER",
    "KEY", "HIT", "DEATH", "REVIVE"
};
static HANDLE logfile = INVALID_HANDLE_VALUE;
static SRWLOCK log_lock = SRWLOCK_INIT;
static volatile LONG64 counts[LAST_EVENT + 1];
static volatile LONG64 sequence;
static volatile LONG64 write_errors;
static ULONGLONG load_tick;
static DWORD main_tid; /* First FRAME callback, never the plugin-loading thread. */
static uintptr_t expected_vtable;
/* WorldSystem::sInstance and the offsets of IDs 193 and 194: the controlled actor as
 * BSX's player_flags read it, logged beside the actor a payload carries. */
static uintptr_t world_global, manager_offset, actor_offset;
static volatile LONG loaded;

/* One append per record. No CRT, loader/BSX calls, allocation or locks here: also
 * used during process detach, when a terminated thread could own those locks. */
static void write_record(const char* line, DWORD length) {
    DWORD written = 0;
    if (!WriteFile(logfile, line, length, &written, NULL) || written != length)
        InterlockedIncrement64(&write_errors);
}

/* Bounded by the fixed names and at most 20 digits per counter (< 1280 bytes).
 * These tiny formatters keep the detach summary independent of the CRT. */
static char* append_text(char* out, const char* text) {
    while (*text) *out++ = *text++;
    return out;
}
static char* append_number(char* out, ULONGLONG value) {
    char digits[20];
    unsigned n = 0;
    do { digits[n++] = (char)('0' + value % 10); value /= 10; } while (value);
    while (n) *out++ = digits[--n];
    return out;
}
static void summary(const char* reason) {
    char line[1280];
    char* p = append_text(line, "SUMMARY reason=");
    unsigned i;
    p = append_text(p, reason);
    p = append_text(p, " ms=");
    p = append_number(p, GetTickCount64() - load_tick);
    p = append_text(p, " seq=");
    p = append_number(p, (ULONGLONG)InterlockedCompareExchange64(&sequence, 0, 0));
    p = append_text(p, " write_errors=");
    p = append_number(p, (ULONGLONG)InterlockedCompareExchange64(&write_errors, 0, 0));
    for (i = BSX_EVENT_PLUGINS_LOADED; i <= LAST_EVENT; ++i) {
        if (!event_names[i]) continue;
        *p++ = ' ';
        p = append_text(p, event_names[i]);
        *p++ = '=';
        p = append_number(p, (ULONGLONG)InterlockedCompareExchange64(&counts[i], 0, 0));
    }
    *p++ = '\n';
    write_record(line, (DWORD)(p - line));
}

/* Check the complete range and read via the kernel, so a concurrent unmap after
 * VirtualQuery fails the copy instead of faulting in this plugin. Only one word
 * of equipment is read; neither that vtable nor any actor/item is followed. */
static int guarded_copy(void* to, const void* from, SIZE_T size) {
    MEMORY_BASIC_INFORMATION mbi;
    SIZE_T copied = 0;
    uintptr_t offset;
    DWORD protection;
    if (!from || !VirtualQuery(from, &mbi, sizeof mbi) || mbi.State != MEM_COMMIT)
        return 0;
    protection = mbi.Protect & 0xff;
    if ((mbi.Protect & PAGE_GUARD) ||
        (protection != PAGE_READONLY && protection != PAGE_READWRITE &&
         protection != PAGE_WRITECOPY && protection != PAGE_EXECUTE_READ &&
         protection != PAGE_EXECUTE_READWRITE && protection != PAGE_EXECUTE_WRITECOPY))
        return 0;
    offset = (uintptr_t)from - (uintptr_t)mbi.BaseAddress;
    if (offset > mbi.RegionSize || size > mbi.RegionSize - offset) return 0;
    return ReadProcessMemory(GetCurrentProcess(), from, to, size, &copied) && copied == size;
}

static void vtable_fields(char* out, size_t size, const void* equipment) {
    uintptr_t actual = 0;
    const char* result;
    if (!expected_vtable) result = "unavailable";
    else if (!guarded_copy(&actual, equipment, sizeof actual)) result = "unreadable";
    else result = actual == expected_vtable ? "match" : "mismatch";
    snprintf(out, size, " vtable=0x%llX expected_vtable=0x%llX vtable_check=%s",
             (unsigned long long)actual, (unsigned long long)expected_vtable, result);
}

/* Follows only the documented member chain, each word through guarded_copy. */
static void controlled_fields(char* out, size_t size, const void* payload_actor) {
    uintptr_t world = 0, manager = 0, actor = 0;
    const char* result = "unavailable";
    if (world_global) {
        if (guarded_copy(&world, (const void*)world_global, sizeof world) && world &&
            guarded_copy(&manager, (const void*)(world + manager_offset), sizeof manager) && manager &&
            guarded_copy(&actor, (const void*)(manager + actor_offset), sizeof actor) && actor)
            result = actor == (uintptr_t)payload_actor ? "same" : "different";
        else
            result = "unreadable";
    }
    snprintf(out, size, " controlled=0x%llX controlled_check=%s", (unsigned long long)actor, result);
}

#include "world_ready_trace.h"
#include "request_trace.h"
#include "sleep_trace.h"
#include "snapshot_trace.h"
static ULONGLONG last_frame_seen; /* completion callbacks precede the next FRAME callback */

static DWORD WINAPI report_periodically(LPVOID unused) {
    ULONGLONG last_summary = 0;
    (void)unused;
    for (;;) {
        ULONGLONG ms;
        Sleep(rt_enabled || st_enabled ? 1000 : 60000);
        AcquireSRWLockExclusive(&log_lock);
        ms = GetTickCount64() - load_tick;
        rt_summary_locked(ms);
        st_flush_locked();
        st_summary_locked(ms);
        if (ms - last_summary >= 60000) { summary("periodic"); last_summary = ms; }
        ReleaseSRWLockExclusive(&log_lock);
    }
}

static void on_event(uint32_t event, const void* data, void* user) {
    union {
        bsx_frame_event frame;
        bsx_save_load_event save;
        bsx_equip_event equip;
        bsx_save_loaded_event saved;
        bsx_world_ready_event world;
        bsx_equipment_applied_event applied;
        bsx_title_screen_event title;
        bsx_load_request_event load;
        bsx_weapon_swap_event swap;
        bsx_quick_slot_use_event use;
        bsx_movie_event movie;
        bsx_battle_state_event battle;
        bsx_stat_change_event stat;
        bsx_save_load_after_event save_after;
        bsx_equip_after_event equip_after;
        bsx_unequip_after_event unequip_after;
        bsx_load_request_after_event load_after;
        bsx_weapon_swap_after_event swap_after;
        bsx_quick_slot_use_after_event use_after;
        bsx_movie_after_event movie_after;
        bsx_battle_state_after_event battle_after;
        bsx_key_event keyboard;
        bsx_hit_event hit;
        bsx_death_event death;
        bsx_revive_event revive;
    } payload = {0};
    static const size_t sizes[] = {
        0, 0, sizeof(bsx_frame_event), sizeof(bsx_save_load_event), sizeof(bsx_equip_event),
        sizeof(bsx_equip_event), sizeof(bsx_save_loaded_event),
        offsetof(bsx_equipment_applied_event, player_flags), offsetof(bsx_equipment_applied_event, player_flags),
        sizeof(bsx_world_ready_event), sizeof(bsx_title_screen_event), sizeof(bsx_load_request_event),
        sizeof(bsx_weapon_swap_event), sizeof(bsx_quick_slot_use_event), sizeof(bsx_movie_event),
        sizeof(bsx_battle_state_event), sizeof(bsx_stat_change_event),
        sizeof(bsx_save_load_after_event), sizeof(bsx_equip_after_event), sizeof(bsx_unequip_after_event),
        sizeof(bsx_load_request_after_event), sizeof(bsx_weapon_swap_after_event), sizeof(bsx_quick_slot_use_after_event),
        sizeof(bsx_movie_after_event), sizeof(bsx_battle_state_after_event),
        sizeof(bsx_key_event), sizeof(bsx_hit_event), sizeof(bsx_death_event), sizeof(bsx_revive_event)
    };
    char fields[1024] = "", vtable[160] = "", controlled[96] = "", line[1536];
    uint32_t struct_size = 0;
    uint32_t format_event = event;
    DWORD tid = GetCurrentThreadId();
    ULONGLONG ordinal, seq, elapsed;
    int valid = 1;
    (void)user;
    if (event < BSX_EVENT_PLUGINS_LOADED || event > LAST_EVENT || !event_names[event]) return;
    AcquireSRWLockExclusive(&log_lock);
    ordinal = (ULONGLONG)InterlockedIncrement64(&counts[event]);
    seq = (ULONGLONG)InterlockedIncrement64(&sequence);
    elapsed = GetTickCount64() - load_tick;
    if (event == BSX_EVENT_FRAME && !main_tid) main_tid = tid;
    if (event == BSX_EVENT_FRAME) wr_frame_locked(data);
    if (event == BSX_EVENT_FRAME) rt_frame_locked();
    if (event == BSX_EVENT_FRAME) st_frame_locked();
    if (event == BSX_EVENT_SAVE_LOAD || event == BSX_EVENT_TITLE_SCREEN ||
        event == BSX_EVENT_LOAD_REQUEST) sn_world_locked(0);
    if (event == BSX_EVENT_WORLD_READY) sn_world_locked(1);
    if (event == BSX_EVENT_FRAME) sn_frame_locked();
    if (st_enabled && (event == BSX_EVENT_SAVE_LOAD || event == BSX_EVENT_TITLE_SCREEN ||
                       event == BSX_EVENT_LOAD_REQUEST)) InterlockedIncrement64(&st_epoch);
    if (event == BSX_EVENT_FRAME) {
        bsx_frame_event frame;
        if (guarded_copy(&frame, data, sizeof frame) && frame.struct_size >= sizeof frame)
            last_frame_seen = frame.frame;
    }
    if (event == BSX_EVENT_FRAME || event == BSX_EVENT_TITLE_SCREEN ||
        (event >= BSX_EVENT_STAT_CHANGE && event <= BSX_EVENT_HIT)) {
        /* Hot observations: log only the first three, then every 600th call. */
        if (ordinal > 3 && ordinal % 600 != 0) {
            ReleaseSRWLockExclusive(&log_lock);
            return;
        }
    }
    if (sizes[event]) {
        size_t copy = sizes[event];
        valid = guarded_copy(&struct_size, data, sizeof struct_size) && struct_size >= sizes[event];
        if (valid && (event == BSX_EVENT_EQUIP_APPLIED || event == BSX_EVENT_UNEQUIP_APPLIED) &&
            struct_size >= sizeof(bsx_equipment_applied_event))
            copy = sizeof(bsx_equipment_applied_event); /* includes player_flags */
        valid = valid && guarded_copy(&payload, data, copy);
    }
    if (!valid) {
        snprintf(fields, sizeof fields, "struct_size=%u payload=invalid", (unsigned)struct_size);
    } else {
    /* After payloads have the same named prefix fields. Format those with the existing
     * formatter, then append the copied result/state; no native pointer is dereferenced. */
    if (event >= BSX_EVENT_SAVE_LOAD_AFTER && event <= BSX_EVENT_BATTLE_STATE_AFTER) {
        static const uint32_t bases[] = {BSX_EVENT_SAVE_LOAD, BSX_EVENT_EQUIP, BSX_EVENT_UNEQUIP,
            BSX_EVENT_LOAD_REQUEST, BSX_EVENT_WEAPON_SWAP, BSX_EVENT_QUICK_SLOT_USE, BSX_EVENT_MOVIE, BSX_EVENT_BATTLE_STATE};
        format_event = bases[event - BSX_EVENT_SAVE_LOAD_AFTER];
    }
    switch (format_event) {
    case BSX_EVENT_PLUGINS_LOADED:
        snprintf(fields, sizeof fields, "payload=%s", data ? "invalid" : "none");
        break;
    case BSX_EVENT_FRAME:
        snprintf(fields, sizeof fields, "struct_size=%u frame=%llu", (unsigned)payload.frame.struct_size,
                 (unsigned long long)payload.frame.frame);
        break;
    case BSX_EVENT_SAVE_LOAD:
        snprintf(fields, sizeof fields, "struct_size=%u key=0x%llX argument=%u replayed=%u",
                 (unsigned)payload.save.struct_size, (unsigned long long)payload.save.key,
                 (unsigned)payload.save.argument, (payload.save.flags & BSX_EVENT_FLAG_REPLAYED) ? 1u : 0u);
        break;
    case BSX_EVENT_EQUIP:
    case BSX_EVENT_UNEQUIP:
        if (format_event == BSX_EVENT_EQUIP) vtable_fields(vtable, sizeof vtable, payload.equip.equipment);
        snprintf(fields, sizeof fields, "struct_size=%u equipment=0x%llX bucket=%u index=%u tag=%u%s",
                 (unsigned)payload.equip.struct_size, (unsigned long long)(uintptr_t)payload.equip.equipment,
                 (unsigned)payload.equip.bucket, (unsigned)payload.equip.index, (unsigned)payload.equip.tag, vtable);
        break;
    case BSX_EVENT_SAVE_LOADED:
        snprintf(fields, sizeof fields, "struct_size=%u argument=%u generation=%llu key=0x%llX actor=0x%llX dispatch_frame=%llu",
                 (unsigned)payload.saved.struct_size, (unsigned)payload.saved.argument,
                 (unsigned long long)payload.saved.generation, (unsigned long long)payload.saved.key,
                 (unsigned long long)(uintptr_t)payload.saved.actor, last_frame_seen + 1);
        break;
    case BSX_EVENT_EQUIP_APPLIED:
    case BSX_EVENT_UNEQUIP_APPLIED:
        if (event == BSX_EVENT_EQUIP_APPLIED) vtable_fields(vtable, sizeof vtable, payload.applied.equipment);
        controlled_fields(controlled, sizeof controlled, payload.applied.actor);
        snprintf(fields, sizeof fields,
                 "struct_size=%u cause=%u generation=%llu actor=0x%llX equipment=0x%llX tag=%u row=%u"
                 " reserved=%u item_word0=0x%llX count=%lld player_flags=%u%s%s",
                 (unsigned)payload.applied.struct_size, (unsigned)payload.applied.cause,
                 (unsigned long long)payload.applied.generation, (unsigned long long)(uintptr_t)payload.applied.actor,
                 (unsigned long long)(uintptr_t)payload.applied.equipment, (unsigned)payload.applied.tag,
                 (unsigned)payload.applied.row, (unsigned)payload.applied.reserved,
                 (unsigned long long)payload.applied.item_word0, (long long)payload.applied.count,
                 (unsigned)payload.applied.player_flags, vtable, controlled);
        break;
    case BSX_EVENT_WORLD_READY:
        snprintf(fields, sizeof fields, "struct_size=%u generation=%llu actor=0x%llX requested_stage=%u follows_save=%u dispatch_frame=%llu",
                 (unsigned)payload.world.struct_size, (unsigned long long)payload.world.generation,
                 (unsigned long long)(uintptr_t)payload.world.actor, (unsigned)payload.world.requested_stage,
                 (unsigned)payload.world.follows_save, last_frame_seen + 1);
        break;
    case BSX_EVENT_TITLE_SCREEN:
        snprintf(fields, sizeof fields, "struct_size=%u root=0x%llX", (unsigned)payload.title.struct_size,
                 (unsigned long long)(uintptr_t)payload.title.root);
        break;
    case BSX_EVENT_LOAD_REQUEST:
        snprintf(fields, sizeof fields, "struct_size=%u manager=0x%llX requested_stage=%u previous_stage=%u",
                 (unsigned)payload.load.struct_size, (unsigned long long)(uintptr_t)payload.load.manager,
                 (unsigned)payload.load.requested_stage, (unsigned)payload.load.previous_stage);
        break;
    case BSX_EVENT_WEAPON_SWAP:
        vtable_fields(vtable, sizeof vtable, payload.swap.equipment);
        snprintf(fields, sizeof fields, "struct_size=%u equipment=0x%llX slot=%u slot2=%u%s",
                 (unsigned)payload.swap.struct_size, (unsigned long long)(uintptr_t)payload.swap.equipment,
                 (unsigned)payload.swap.slot, (unsigned)payload.swap.slot2, vtable);
        break;
    case BSX_EVENT_QUICK_SLOT_USE:
        controlled_fields(controlled, sizeof controlled, payload.use.actor);
        snprintf(fields, sizeof fields,
                 "struct_size=%u holder=0x%llX actor=0x%llX storage=%u index=%u use_parameter=%u amount=0x%llX%s",
                 (unsigned)payload.use.struct_size, (unsigned long long)(uintptr_t)payload.use.holder,
                 (unsigned long long)(uintptr_t)payload.use.actor, (unsigned)payload.use.storage,
                 (unsigned)payload.use.index, (unsigned)payload.use.use_parameter,
                 (unsigned long long)payload.use.amount, controlled);
        break;
    case BSX_EVENT_MOVIE: {
        /* The path's encoding is unproven: printable ASCII is kept, other bytes become ?. */
        char path[96];
        size_t at;
        for (at = 0; at + 1 < sizeof path && payload.movie.path[at]; ++at) {
            const unsigned char c = (unsigned char)payload.movie.path[at];
            path[at] = (c > 32 && c < 127) ? (char)c : '?';
        }
        path[at] = 0;
        snprintf(fields, sizeof fields, "struct_size=%u movie=0x%llX path_truncated=%u path=%s",
                 (unsigned)payload.movie.struct_size, (unsigned long long)(uintptr_t)payload.movie.movie,
                 (unsigned)payload.movie.path_truncated, at ? path : "-");
        break;
    }
    case BSX_EVENT_BATTLE_STATE:
        snprintf(fields, sizeof fields, "struct_size=%u hud=0x%llX in_battle=%u",
                 (unsigned)payload.battle.struct_size, (unsigned long long)(uintptr_t)payload.battle.hud,
                 (unsigned)payload.battle.in_battle);
        break;
    case BSX_EVENT_STAT_CHANGE: {
        uintptr_t source_vtable = 0;
        const int readable = guarded_copy(&source_vtable, payload.stat.source_raw, sizeof source_vtable);
        snprintf(fields, sizeof fields,
                 "struct_size=%u stat_container=0x%llX stat_id=%u delta=%lld source_raw=0x%llX"
                 " source_actor=0x%llX source_kind=%u source_vtable=0x%llX source_readable=%u timing=before",
                 (unsigned)payload.stat.struct_size, (unsigned long long)(uintptr_t)payload.stat.stat_container,
                 (unsigned)payload.stat.stat_id, (long long)payload.stat.delta,
                 (unsigned long long)(uintptr_t)payload.stat.source_raw,
                 (unsigned long long)(uintptr_t)payload.stat.source_actor, (unsigned)payload.stat.source_kind,
                 (unsigned long long)source_vtable, (unsigned)readable);
        break;
    }
    case BSX_EVENT_KEY:
        snprintf(fields, sizeof fields,
            "struct_size=%u virtual_key=%u scan_code=%u down=%u repeat=%u modifiers=%u repeat_count=%u flags=%u",
            (unsigned)payload.keyboard.struct_size, (unsigned)payload.keyboard.virtual_key,
            (unsigned)payload.keyboard.scan_code, (unsigned)payload.keyboard.down,
            (unsigned)payload.keyboard.repeat, (unsigned)payload.keyboard.modifiers,
            (unsigned)payload.keyboard.repeat_count, (unsigned)payload.keyboard.flags);
        break;
    case BSX_EVENT_HIT:
        snprintf(fields, sizeof fields,
            "struct_size=%u attacker_key=%u target_key=%u skill_key=%u combat_sequence=%llu generation=%llu producer_tid=%u dispatch_frame=%llu",
            (unsigned)payload.hit.struct_size, (unsigned)payload.hit.attacker_key, (unsigned)payload.hit.target_key,
            (unsigned)payload.hit.skill_key, (unsigned long long)payload.hit.sequence,
            (unsigned long long)payload.hit.generation, (unsigned)payload.hit.producer_thread, last_frame_seen + 1);
        break;
    case BSX_EVENT_DEATH:
        snprintf(fields, sizeof fields,
            "struct_size=%u actor_key=%u source_key=%u combat_sequence=%llu generation=%llu producer_tid=%u dispatch_frame=%llu",
            (unsigned)payload.death.struct_size, (unsigned)payload.death.actor_key, (unsigned)payload.death.source_key,
            (unsigned long long)payload.death.sequence, (unsigned long long)payload.death.generation,
            (unsigned)payload.death.producer_thread, last_frame_seen + 1);
        break;
    case BSX_EVENT_REVIVE:
        snprintf(fields, sizeof fields,
            "struct_size=%u actor_key=%u combat_sequence=%llu generation=%llu producer_tid=%u dispatch_frame=%llu",
            (unsigned)payload.revive.struct_size, (unsigned)payload.revive.actor_key,
            (unsigned long long)payload.revive.sequence, (unsigned long long)payload.revive.generation,
            (unsigned)payload.revive.producer_thread, last_frame_seen + 1);
        break;
    }
    if (event >= BSX_EVENT_SAVE_LOAD_AFTER && event <= BSX_EVENT_BATTLE_STATE_AFTER) {
        char* tail = fields + strlen(fields);
        size_t left = sizeof fields - strlen(fields);
        void* native = NULL;
        int32_t result = 0;
        switch (event) {
        case BSX_EVENT_SAVE_LOAD_AFTER:
            snprintf(tail, left, " native_result=0x%llX result=%u",
                (unsigned long long)(uintptr_t)payload.save_after.native_result, (unsigned)payload.save_after.result);
            break;
        case BSX_EVENT_EQUIP_AFTER: native = payload.equip_after.native_result; result = payload.equip_after.result; break;
        case BSX_EVENT_UNEQUIP_AFTER: native = payload.unequip_after.native_result; result = payload.unequip_after.result; break;
        case BSX_EVENT_WEAPON_SWAP_AFTER: native = payload.swap_after.native_result; result = payload.swap_after.result; break;
        case BSX_EVENT_QUICK_SLOT_USE_AFTER: native = payload.use_after.native_result; result = payload.use_after.result; break;
        case BSX_EVENT_LOAD_REQUEST_AFTER:
            snprintf(tail, left, " current_stage=%u", (unsigned)payload.load_after.current_stage); break;
        case BSX_EVENT_MOVIE_AFTER:
            snprintf(tail, left, " result=%u", (unsigned)payload.movie_after.result); break;
        }
        if (event == BSX_EVENT_EQUIP_AFTER || event == BSX_EVENT_UNEQUIP_AFTER ||
            event == BSX_EVENT_WEAPON_SWAP_AFTER || event == BSX_EVENT_QUICK_SLOT_USE_AFTER)
            snprintf(tail, left, " native_result=0x%llX result=%d", (unsigned long long)(uintptr_t)native, (int)result);
    }
    }
    wr_event_locked(event, valid, &payload.load, fields);
    snprintf(line, sizeof line,
             "EVENT name=%s seq=%llu tid=%lu main=%s main_tid=%lu ms=%llu event_count=%llu data=0x%llX %s\n",
             event_names[event], seq, (unsigned long)tid, main_tid ? (tid == main_tid ? "yes" : "no") : "unknown",
             (unsigned long)main_tid, elapsed, ordinal, (unsigned long long)(uintptr_t)data, fields);
    write_record(line, (DWORD)strlen(line));
    ReleaseSRWLockExclusive(&log_lock);
}

BSX_EXPORT const bsx_plugin_info* bsx_plugin_query(void) { return &info; }

BSX_EXPORT int bsx_plugin_load(const bsx_interface* iface) {
    wchar_t path[4096];
    char line[1024], missing[512] = "";
    const uint32_t needed[] = {CDAL_ID_pa_ClientEquipSlotActorComponent_vftable};
    const uint32_t player[] = {CDAL_ID_WorldSystem_sInstance, CDAL_ID_WorldSystem_ActorManager,
                               CDAL_ID_ClientActorManager_ControlledActor};
    uint64_t manager_value = 0, actor_value = 0;
    SYSTEMTIME utc;
    FILETIME created, exited, kernel, user;
    ULARGE_INTEGER start, now;
    ULONGLONG process_ms = 0;
    HANDLE thread;
    HMODULE pinned;
    unsigned event;
    int n;
    cdal_result required;
    load_tick = GetTickCount64();
    if (!iface || iface->struct_size < sizeof *iface || iface->api_version < info.min_api_version ||
        !iface->plugin_dir_utf8 || !iface->log || !iface->subscribe) return 0;
    n = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, iface->plugin_dir_utf8, -1,
                          path, (int)(sizeof path / sizeof *path));
    if (!n || (size_t)n + wcslen(LOG_NAME) > sizeof path / sizeof *path) return 0;
    memcpy(path + n - 1, LOG_NAME, sizeof LOG_NAME);
    logfile = CreateFileW(path, FILE_APPEND_DATA, FILE_SHARE_READ, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (logfile == INVALID_HANDLE_VALUE) {
        iface->log(iface->self, BSX_LOG_ERROR, "selftest: cannot create trace log");
        return 0;
    }
    /* BSX has no unsubscribe/unload callback. Keep code valid for its callbacks
     * and our summary thread until process exit, even after an accidental FreeLibrary. */
    if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_PIN,
                           (LPCWSTR)&info, &pinned)) {
        CloseHandle(logfile);
        logfile = INVALID_HANDLE_VALUE;
        return 0;
    }
    GetSystemTime(&utc);
    if (GetProcessTimes(GetCurrentProcess(), &created, &exited, &kernel, &user)) {
        start.LowPart = created.dwLowDateTime; start.HighPart = created.dwHighDateTime;
        GetSystemTimeAsFileTime(&created);
        now.LowPart = created.dwLowDateTime; now.HighPart = created.dwHighDateTime;
        if (now.QuadPart >= start.QuadPart) process_ms = (now.QuadPart - start.QuadPart) / 10000;
    }
    snprintf(line, sizeof line,
             "LOAD format=1 phase=%s pid=%lu tid=%lu ms=0 process_ms=%llu tick_ms=%llu"
             " utc=%04u-%02u-%02uT%02u:%02u:%02u.%03uZ api=%u bsx=%s build=%s build_matched=%d"
             " main_basis=first_FRAME loader_entry=not_exposed shutdown=process_detach key_events=1 combat_events=1\n",
             PHASE, (unsigned long)GetCurrentProcessId(), (unsigned long)GetCurrentThreadId(), process_ms, load_tick,
             utc.wYear, utc.wMonth, utc.wDay, utc.wHour, utc.wMinute, utc.wSecond, utc.wMilliseconds,
             (unsigned)iface->api_version, iface->bsx_version, cdal_build_name(), cdal_build_matched());
    write_record(line, (DWORD)strlen(line));
    required = cdal_require(needed, 1, missing, sizeof missing);
    if (required == CDAL_OK) expected_vtable = cdal_address(needed[0]);
    snprintf(line, sizeof line, "VTABLE id=%u result=%d address=0x%llX detail=%s\n",
             (unsigned)needed[0], (int)required, (unsigned long long)expected_vtable,
             expected_vtable ? "ready" : missing);
    write_record(line, (DWORD)strlen(line));
    missing[0] = 0;
    required = cdal_require(player, 3, missing, sizeof missing);
    if (required == CDAL_OK && cdal_value(player[1], &manager_value) == CDAL_OK &&
        cdal_value(player[2], &actor_value) == CDAL_OK) {
        manager_offset = (uintptr_t)manager_value;
        actor_offset = (uintptr_t)actor_value;
        world_global = cdal_address(player[0]);
    }
    snprintf(line, sizeof line,
             "PLAYER ids=%u,%u,%u result=%d global=0x%llX manager_offset=0x%llX actor_offset=0x%llX detail=%s\n",
             (unsigned)player[0], (unsigned)player[1], (unsigned)player[2], (int)required,
             (unsigned long long)world_global, (unsigned long long)manager_offset, (unsigned long long)actor_offset,
             world_global ? "ready" : (missing[0] ? missing : "lookup failed"));
    write_record(line, (DWORD)strlen(line));
    wr_start(iface->plugin_dir_utf8);
    rt_start(iface->plugin_dir_utf8);
    st_start(iface->plugin_dir_utf8);
    sn_start(iface->plugin_dir_utf8);
    for (event = BSX_EVENT_PLUGINS_LOADED; event <= LAST_EVENT; ++event) {
        bsx_result result;
        if (!event_names[event]) continue;
#ifdef BSX_SELFTEST_EARLY
        /* An early subscription hooks RootTitle::Tick before Crimson FastLoad loads, and
         * FastLoad then finds unexpected bytes at its title witness and switches its
         * automatic save load off. The normal build still traces the title. */
        if (event == BSX_EVENT_TITLE_SCREEN) {
            snprintf(line, sizeof line, "SUBSCRIBE name=%s id=%u result=skipped\n", event_names[event], event);
            write_record(line, (DWORD)strlen(line));
            continue;
        }
#endif
        result = iface->subscribe(iface->self, event, on_event, NULL);
        snprintf(line, sizeof line, "SUBSCRIBE name=%s id=%u result=%d\n", event_names[event], event, (int)result);
        write_record(line, (DWORD)strlen(line));
    }
    InterlockedExchange(&loaded, 1);
    thread = CreateThread(NULL, 0, report_periodically, NULL, 0, NULL);
    if (thread) CloseHandle(thread);
    else {
        const char failure[] = "ERROR reason=summary_thread_failed\n";
        write_record(failure, (DWORD)(sizeof failure - 1));
        iface->log(iface->self, BSX_LOG_ERROR, "selftest: periodic summary thread failed");
    }
    iface->log(iface->self, BSX_LOG_INFO, "selftest: tracing to BSX/bsx_selftest"
#ifdef BSX_SELFTEST_EARLY
               "_early"
#endif
               ".log; main=first FRAME thread; ASI entry is not exposed");
    return 1;
}

BOOL WINAPI DllMain(HINSTANCE module, DWORD reason, LPVOID reserved) {
    (void)module;
    if (reason == DLL_PROCESS_DETACH && reserved && InterlockedCompareExchange(&loaded, 0, 0)) {
        /* ExitProcess has stopped the other threads. No waits, locks, CRT or BSX.
         * TerminateProcess/crashes need not call this: periodic summaries survive. */
        summary("shutdown");
        CloseHandle(logfile);
    }
    return TRUE;
}
