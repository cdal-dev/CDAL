/* Opt-in observation of actor list reads, actor scopes, locks, stats and cutscene handles.
 * Included by bsx_selftest.c; disabled unless [Selftest] SnapshotTrace=1 in bsx_selftest.dll.ini.
 * SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0 */
#ifndef BSX_SELFTEST_SNAPSHOT_TRACE_H
#define BSX_SELFTEST_SNAPSHOT_TRACE_H

enum { SN_MAX_SAMPLES = 5, SN_SAMPLE_INTERVAL_MS = 1000, SN_MAX_KEYS = 32 };

static volatile LONG sn_enabled;
/* The event thread arms one capture at a time under log_lock. An old hook
 * can finish after a transition, so only accept its matching ticket. */
static int sn_world_ready;
static volatile LONG64 sn_armed;
static LONG64 sn_next_ticket;
static LONG64 sn_pending;
static volatile LONG sn_list_busy;
static volatile LONG64 sn_list_hits;
static volatile LONG64 sn_list_dropped;
static unsigned sn_samples_taken;
static ULONGLONG sn_last_sample_ms;
static LARGE_INTEGER sn_qpc_freq;

typedef struct sn_list_snapshot {
    LONG64 ticket;
    ULONGLONG hit;
    ULONGLONG tick_ms;
    DWORD tid;
    uintptr_t manager;
    uintptr_t controlled;
    uint32_t controlled_key;
    uint32_t mgr_lock_flags;
    uint32_t total_count;
    uint32_t copied_count;
    uint32_t keys[SN_MAX_KEYS];
    uint16_t flags_5e[SN_MAX_KEYS];
    uint64_t vtables[SN_MAX_KEYS];
    uint8_t dead[SN_MAX_KEYS];
    uint8_t has_pos[SN_MAX_KEYS];
    float pos[SN_MAX_KEYS][3];
} sn_list_snapshot;

static sn_list_snapshot sn_latest;

static uintptr_t sn_addr[9];
static uintptr_t sn_off[12];
#if defined(CDAL_HAS_HOOKS)
static cdal_hook_handle sn_list_hook;
#endif

static int sn_ini_enabled(const char* plugin_dir) {
    wchar_t path[4096], value[32];
#ifdef BSX_SELFTEST_EARLY
    const wchar_t suffix[] = L"\\bsx_selftest_early.dll.ini";
#else
    const wchar_t suffix[] = L"\\bsx_selftest.dll.ini";
#endif
    int n = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, plugin_dir, -1, path, 4096);
    if (!n || (size_t)n + wcslen(suffix) > 4096) return 0;
    memcpy(path + n - 1, suffix, sizeof suffix);
    GetPrivateProfileStringW(L"Selftest", L"SnapshotTrace", L"0", value, 32, path);
    return wcscmp(value, L"1") == 0;
}

static ULONGLONG sn_qpc_us(LARGE_INTEGER a, LARGE_INTEGER b) {
    if (sn_qpc_freq.QuadPart <= 0 || b.QuadPart <= a.QuadPart) return 0;
    return (ULONGLONG)((b.QuadPart - a.QuadPart) * 1000000LL / sn_qpc_freq.QuadPart);
}

#if defined(CDAL_HAS_HOOKS)
static void sn_actor_list_mid(cdal_context* ctx, void* user) {
    uintptr_t mgr, reg = 0, arr = 0, controlled = 0;
    uint32_t count = 0, lock_flags = 0, ctrl_key = 0, copied = 0, i;
    LONG64 ticket = InterlockedCompareExchange64(&sn_armed, 0, 0);
    (void)user;
    if (!ctx || !ticket) return;
    InterlockedIncrement64(&sn_list_hits);
    if (InterlockedCompareExchange(&sn_list_busy, 1, 0) != 0) {
        InterlockedIncrement64(&sn_list_dropped);
        return;
    }
    if (InterlockedCompareExchange64(&sn_armed, 0, ticket) != ticket) {
        InterlockedExchange(&sn_list_busy, 0);
        return;
    }
    sn_latest.ticket = ticket;
    mgr = (uintptr_t)ctx->rdi;
    if (mgr && guarded_copy(&reg, (const void*)(mgr + sn_off[0]), sizeof reg) && reg) {
        (void)guarded_copy(&lock_flags, (const void*)(mgr + 0x1C), sizeof lock_flags);
        (void)guarded_copy(&arr, (const void*)(reg + sn_off[1]), sizeof arr);
        (void)guarded_copy(&count, (const void*)(reg + sn_off[2]), sizeof count);
        (void)guarded_copy(&controlled, (const void*)(mgr + sn_off[9]), sizeof controlled);
        if (controlled) (void)guarded_copy(&ctrl_key, (const void*)(controlled + sn_off[3]), sizeof ctrl_key);
        if (arr && count) {
            uint32_t cap = count < SN_MAX_KEYS ? count : SN_MAX_KEYS;
            uintptr_t exe_base = (uintptr_t)GetModuleHandleW(NULL);
            for (i = 0; i < cap; ++i) {
                uintptr_t a = 0, vt = 0, comp = 0, status = 0, tsync = 0;
                uint32_t k = 0;
                uint16_t f5e = 0;
                uint8_t d = 255;
                if (!guarded_copy(&a, (const void*)(arr + (uintptr_t)i * sizeof(uintptr_t)), sizeof a) || !a) continue;
                (void)guarded_copy(&vt, (const void*)a, sizeof vt);
                (void)guarded_copy(&f5e, (const void*)(a + 0x5E), sizeof f5e);
                (void)guarded_copy(&k, (const void*)(a + sn_off[3]), sizeof k);
                sn_latest.has_pos[copied] = 0;
                if (guarded_copy(&comp, (const void*)(a + sn_off[5]), sizeof comp) && comp) {
                    if (guarded_copy(&status, (const void*)(comp + sn_off[6]), sizeof status) && status)
                        (void)guarded_copy(&d, (const void*)(status + sn_off[4]), sizeof d);
                    if (guarded_copy(&tsync, (const void*)(comp + sn_off[8]), sizeof tsync) && tsync) {
                        unsigned char xf[0x78], out_xf[0x28];
                        if (guarded_copy(xf, (const void*)(tsync + sn_off[10]), sizeof xf)) {
                            ((void* (*)(const void*, void*))sn_addr[8])(xf, out_xf);
                            memcpy(&sn_latest.pos[copied][0], out_xf + 0x1C, 4);
                            memcpy(&sn_latest.pos[copied][1], out_xf + 0x20, 4);
                            memcpy(&sn_latest.pos[copied][2], out_xf + 0x24, 4);
                            sn_latest.has_pos[copied] = 1;
                        }
                    }
                }
                sn_latest.keys[copied] = k;
                sn_latest.flags_5e[copied] = f5e;
                sn_latest.vtables[copied] = vt >= exe_base ? (uint64_t)(vt - exe_base) : (uint64_t)vt;
                sn_latest.dead[copied] = d;
                ++copied;
            }
        }
    }
    sn_latest.hit = (ULONGLONG)InterlockedCompareExchange64(&sn_list_hits, 0, 0);
    sn_latest.tick_ms = GetTickCount64() - load_tick;
    sn_latest.tid = GetCurrentThreadId();
    sn_latest.manager = mgr;
    sn_latest.controlled = controlled;
    sn_latest.controlled_key = ctrl_key;
    sn_latest.mgr_lock_flags = lock_flags;
    sn_latest.total_count = count;
    sn_latest.copied_count = copied;
    InterlockedExchange(&sn_list_busy, 0);
}
#endif

typedef void* (*sn_find_scope_fn)(void* mgr, uint64_t* scope, uint32_t key);
typedef void (*sn_release_scope_fn)(uint64_t* scope);
typedef void (*sn_read_lock_fn)(void** lock_slot, void* lock);
typedef void* (*sn_get_stat_entry_fn)(void* container, uint16_t stat_id);
typedef int64_t* (*sn_get_value_at_fn)(void* entry, int64_t* out_val, uint64_t now_ms, uint16_t* out_rem);
typedef uint64_t (*sn_get_clock_ms_fn)(void);
typedef uint64_t* (*sn_get_cutscene_fn)(void* actor, uint64_t* out_handle);
/* From 1.0.0.3999 the cutscene getter is ID 6324 on the owner object (u64* fn(owner, out)), with no lock of
   its own; sn_cut_owner is then 1 and the trace takes the owner's read scope around it, as the game does. */
static int sn_cut_owner;
static uintptr_t sn_cut_ref[2]; /* Actor::CallTransformSyncSlot40 (5714), ClientTransformSyncActorComponent::StageRef_Release (6326) */
typedef void* (*sn_stage_ref_fn)(void* actor, uintptr_t* ref);
typedef void (*sn_stage_ref_release_fn)(uintptr_t* ref);
typedef uintptr_t (*sn_virtual0_fn)(void* self);
typedef uint8_t (*sn_try_lock_fn)(void* lock, uint8_t shared);
typedef void (*sn_unlock_fn)(void* lock, uint8_t shared);
typedef void* (*sn_transform_get_fn)(const void* snapshot_0x78, void* out_0x28);

static void sn_probe_actor(const char* tag, uintptr_t mgr, uint32_t key, unsigned sample_idx) {
    uint64_t scope[4] = {0, 0, 0, 0};
    void* lock_scope = NULL;
    void* actor = NULL;
    void* lock = NULL;
    uintptr_t lock_vtable = 0, comp = 0, status = 0, container = 0, tsync = 0, dep_slot = 0, dep = 0, dep_lock = 0;
    uint32_t lock_flags = 0, dep_lock_flags = 0;
    uint8_t valid = 0, dead = 255, try_ok = 255;
    LARGE_INTEGER t0, t1, t2, t3, t4, t5;
    DWORD fault = 0;
    uint64_t cs_handle = 0;
    int cs_called = 0;
    float px = 0.0f, py = 0.0f, pz = 0.0f;
    int has_pos = 0;
    char stat_buf[320] = "none";

    QueryPerformanceCounter(&t0);
#if defined(_MSC_VER)
    __try {
#endif
        ((sn_find_scope_fn)sn_addr[1])((void*)mgr, scope, key);
        QueryPerformanceCounter(&t1);
        valid = *(const uint8_t*)((const unsigned char*)scope + 0x10);
        actor = (void*)(uintptr_t)scope[1];
        if (valid && actor) {
            if (guarded_copy(&lock, (const unsigned char*)actor + 8, sizeof lock) && lock) {
                (void)guarded_copy(&lock_vtable, lock, sizeof lock_vtable);
                (void)guarded_copy(&lock_flags, (const unsigned char*)lock + 0x0C, sizeof lock_flags);
                if (lock_vtable && !(lock_flags & 0x40000000u)) {
                    uintptr_t try_addr = 0, rel_addr = 0;
                    if (guarded_copy(&try_addr, (const unsigned char*)lock_vtable + 0x28, sizeof try_addr) &&
                        guarded_copy(&rel_addr, (const unsigned char*)lock_vtable + 0x20, sizeof rel_addr) &&
                        try_addr && rel_addr) {
                        try_ok = ((sn_try_lock_fn)try_addr)(lock, 1);
                        if (try_ok) ((sn_unlock_fn)rel_addr)(lock, 1);
                    }
                }
                QueryPerformanceCounter(&t2);
                ((sn_read_lock_fn)sn_addr[3])(&lock_scope, lock);
                QueryPerformanceCounter(&t3);
                if (guarded_copy(&comp, (const unsigned char*)actor + sn_off[5], sizeof comp) && comp) {
                    if (guarded_copy(&tsync, (const unsigned char*)comp + sn_off[8], sizeof tsync) && tsync) {
                        unsigned char xf[0x78];
                        unsigned char out_xf[0x28];
                        if (guarded_copy(xf, (const unsigned char*)tsync + sn_off[10], sizeof xf)) {
                            ((sn_transform_get_fn)sn_addr[8])(xf, out_xf);
                            memcpy(&px, out_xf + 0x1C, 4);
                            memcpy(&py, out_xf + 0x20, 4);
                            memcpy(&pz, out_xf + 0x24, 4);
                            has_pos = 1;
                        }
                    }
                    if (guarded_copy(&status, (const unsigned char*)comp + sn_off[6], sizeof status) && status) {
                        (void)guarded_copy(&dead, (const unsigned char*)status + sn_off[4], sizeof dead);
                        if (guarded_copy(&container, (const unsigned char*)status + sn_off[7], sizeof container) && container) {
                            uint64_t now_ms = ((sn_get_clock_ms_fn)sn_addr[6])();
                            uintptr_t entries = 0;
                            uint32_t entry_count = 0, eidx;
                            size_t used = 0;
                            stat_buf[0] = 0;
                            if (guarded_copy(&entries, (const unsigned char*)container + 0x58, sizeof entries) && entries &&
                                guarded_copy(&entry_count, (const unsigned char*)container + 0x60, sizeof entry_count)) {
                                if (entry_count > 64) entry_count = 64;
                                for (eidx = 0; eidx < entry_count; ++eidx) {
                                    const unsigned char* ep = (const unsigned char*)entries + (uintptr_t)eidx * 0x90;
                                    uint16_t sid = 0, rem = 0;
                                    int64_t live = 0, stored = 0, bmax = 0, over = 0;
                                    int n;
                                    if (!guarded_copy(&sid, ep, sizeof sid)) break;
                                    (void)guarded_copy(&stored, ep + 0x08, sizeof stored);
                                    (void)guarded_copy(&bmax, ep + 0x18, sizeof bmax);
                                    (void)guarded_copy(&over, ep + 0x20, sizeof over);
                                    if (stored == 0 && bmax == 0 && over == 0) continue;
                                    ((sn_get_value_at_fn)sn_addr[5])((void*)ep, &live, now_ms, &rem);
                                    n = snprintf(stat_buf + used, sizeof stat_buf - used, "%s%u:%lld/%lld/%lld",
                                                 used ? "," : "", (unsigned)sid, (long long)live,
                                                 (long long)stored, (long long)(bmax + over));
                                    if (n > 0 && (size_t)n < sizeof stat_buf - used) used += (size_t)n;
                                }
                            }
                            if (!used) snprintf(stat_buf, sizeof stat_buf, "empty(n=%u)", entry_count);
                        }
                    }
                    if (!sn_cut_owner &&
                        guarded_copy(&dep_slot, (const unsigned char*)comp + 0xA8, sizeof dep_slot) && dep_slot &&
                        guarded_copy(&dep, (const unsigned char*)dep_slot + 0x18, sizeof dep) && dep &&
                        guarded_copy(&dep_lock, (const unsigned char*)dep + 8, sizeof dep_lock) && dep_lock) {
                        (void)guarded_copy(&dep_lock_flags, (const unsigned char*)dep_lock + 0x0C, sizeof dep_lock_flags);
                        ((sn_get_cutscene_fn)sn_addr[7])(actor, &cs_handle);
                        cs_called = 1;
                    } else if (sn_cut_owner && tsync) {
                        /* 1.0.0.3999 on: the game's stage-reference sequence (bsx/lua/cutscene_handle.hpp). */
                        uintptr_t ref[6] = {0, 0, 0, 0, 0, 0};
                        uintptr_t stage = 0, stage_vt = 0, slot9 = 0, mgr_vt = 0, slot11 = 0, scope_vt = 0, scope_rel = 0;
                        void* dep_scope = NULL;
                        ((sn_stage_ref_fn)sn_cut_ref[0])((void*)actor, ref);
                        stage = ref[1];
                        if (stage && ((const unsigned char*)ref)[0x10] &&
                            guarded_copy(&stage_vt, (const void*)stage, sizeof stage_vt) && stage_vt &&
                            guarded_copy(&slot9, (const unsigned char*)stage_vt + 9 * sizeof(void*), sizeof slot9) && slot9) {
                            dep = ((sn_virtual0_fn)slot9)((void*)stage);
                            if (dep && guarded_copy(&mgr_vt, (const void*)dep, sizeof mgr_vt) && mgr_vt &&
                                guarded_copy(&slot11, (const unsigned char*)mgr_vt + 11 * sizeof(void*), sizeof slot11) &&
                                slot11 == sn_addr[7] &&
                                guarded_copy(&dep_lock, (const unsigned char*)dep + 8, sizeof dep_lock) && dep_lock) {
                                (void)guarded_copy(&dep_lock_flags, (const unsigned char*)dep_lock + 0x0C, sizeof dep_lock_flags);
                                ((sn_read_lock_fn)sn_addr[3])(&dep_scope, (void*)dep_lock);
                                ((sn_get_cutscene_fn)sn_addr[7])((void*)dep, &cs_handle);
                                cs_called = 1;
                                if (dep_scope && guarded_copy(&scope_vt, dep_scope, sizeof scope_vt) && scope_vt &&
                                    guarded_copy(&scope_rel, (const unsigned char*)scope_vt + 0x20, sizeof scope_rel) && scope_rel)
                                    ((sn_unlock_fn)scope_rel)(dep_scope, 1);
                            }
                        }
                        ((sn_stage_ref_release_fn)sn_cut_ref[1])(ref);
                    }
                }
                if (lock_vtable) {
                    uintptr_t rel_addr = 0;
                    if (guarded_copy(&rel_addr, (const unsigned char*)lock_vtable + 0x20, sizeof rel_addr) && rel_addr)
                        ((sn_unlock_fn)rel_addr)(lock, 1);
                }
                QueryPerformanceCounter(&t4);
            } else {
                t2 = t1; t3 = t1; t4 = t1;
            }
        } else {
            t1 = t0; t2 = t0; t3 = t0; t4 = t0;
        }
        ((sn_release_scope_fn)sn_addr[2])(scope);
        QueryPerformanceCounter(&t5);
#if defined(_MSC_VER)
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        fault = GetExceptionCode();
        t1 = t0; t2 = t1; t3 = t1; t4 = t1; t5 = t1;
    }
#endif
    (void)has_pos; (void)px; (void)py; (void)pz;
    {
        char line[1024];
        snprintf(line, sizeof line,
            "SNAPSHOT_PROBE sample=%u tag=%s key=0x%X valid=%u actor=0x%llX lock_flags=0x%X"
            " try=%u dead=%u has_pos=%d pos=(%.2f,%.2f,%.2f) dep_lock_flags=0x%X cs_called=%d cs_handle=0x%llX"
            " us_scope=%llu us_try=%llu us_lock=%llu us_work=%llu us_rel=%llu fault=0x%lX stats=[%s]\n",
            sample_idx, tag, key, valid, (unsigned long long)(uintptr_t)actor, lock_flags,
            try_ok, dead, has_pos, px, py, pz, dep_lock_flags, cs_called, (unsigned long long)cs_handle,
            sn_qpc_us(t0, t1), sn_qpc_us(t1, t2), sn_qpc_us(t2, t3), sn_qpc_us(t3, t4), sn_qpc_us(t4, t5),
            (unsigned long)fault, stat_buf);
        write_record(line, (DWORD)strlen(line));
    }
}

static void sn_world_locked(int ready) {
    InterlockedExchange64(&sn_armed, 0);
    sn_pending = 0;
    sn_world_ready = ready;
}

static void sn_frame_locked(void) {
    sn_list_snapshot snap;
    ULONGLONG now;
    uint32_t other_key = 0, i;
    char line[1024];
    if (!InterlockedCompareExchange(&sn_enabled, 0, 0) || !sn_world_ready) return;
    if (sn_samples_taken >= SN_MAX_SAMPLES) return;
    now = GetTickCount64() - load_tick;
    if (sn_samples_taken > 0 && now - sn_last_sample_ms < SN_SAMPLE_INTERVAL_MS) return;
    if (InterlockedCompareExchange(&sn_list_busy, 1, 0) != 0) return;
    if (!sn_pending) {
        sn_pending = ++sn_next_ticket;
        InterlockedExchange64(&sn_armed, sn_pending);
    }
    if (sn_latest.ticket != sn_pending) {
        InterlockedExchange(&sn_list_busy, 0);
        return;
    }
    snap = sn_latest;
    sn_pending = 0;
    InterlockedExchange(&sn_list_busy, 0);
    if (!snap.manager || !snap.controlled_key) return;
    sn_last_sample_ms = now;
    ++sn_samples_taken;
    snprintf(line, sizeof line,
        "SNAPSHOT_LIST sample=%u frame_tid=%lu list_tid=%lu same_tid=%d hits=%llu dropped=%llu"
        " mgr=0x%llX mgr_lock_flags=0x%X count=%u copied=%u ctrl_key=0x%X\n",
        sn_samples_taken, (unsigned long)GetCurrentThreadId(), (unsigned long)snap.tid,
        GetCurrentThreadId() == snap.tid ? 1 : 0, (unsigned long long)snap.hit,
        (unsigned long long)InterlockedCompareExchange64(&sn_list_dropped, 0, 0),
        (unsigned long long)snap.manager, snap.mgr_lock_flags, snap.total_count,
        snap.copied_count, snap.controlled_key);
    write_record(line, (DWORD)strlen(line));
    sn_probe_actor("player", snap.manager, snap.controlled_key, sn_samples_taken);
    if (sn_samples_taken == 1) {
        for (i = 0; i < snap.copied_count && i < 20; ++i) {
            uint64_t sc[4] = {0, 0, 0, 0};
            uint8_t sv = 0;
            void* sa = NULL;
            ((sn_find_scope_fn)sn_addr[1])((void*)snap.manager, sc, snap.keys[i]);
            sv = *(const uint8_t*)((const unsigned char*)sc + 0x10);
            sa = (void*)(uintptr_t)sc[1];
            ((sn_release_scope_fn)sn_addr[2])(sc);
            snprintf(line, sizeof line,
                "SNAPSHOT_ACTOR idx=%u key=0x%X scope_valid=%u scope_actor=0x%llX vtable=0x%llX"
                " flags_5e=0x%X dead=%u has_pos=%u pos=(%.2f,%.2f,%.2f)\n",
                i, snap.keys[i], sv, (unsigned long long)(uintptr_t)sa,
                (unsigned long long)snap.vtables[i], snap.flags_5e[i], snap.dead[i],
                snap.has_pos[i], snap.pos[i][0], snap.pos[i][1], snap.pos[i][2]);
            write_record(line, (DWORD)strlen(line));
        }
    }
    for (i = 0; i < snap.copied_count; ++i) {
        if (snap.keys[i] && snap.keys[i] != snap.controlled_key) { other_key = snap.keys[i]; break; }
    }
    if (other_key) sn_probe_actor("other", snap.manager, other_key, sn_samples_taken);
}

static void sn_start(const char* plugin_dir) {
    char line[1024];
    if (!sn_ini_enabled(plugin_dir)) {
        const char off[] = "SNAPSHOT_TRACE_CONFIG enabled=0\n";
        write_record(off, (DWORD)(sizeof off - 1));
        return;
    }
    QueryPerformanceFrequency(&sn_qpc_freq);
#if defined(CDAL_HAS_HOOKS)
    {
        uint32_t addr_ids[] = {
            CDAL_ID_ClientActorManager_ActorListRead,
            CDAL_ID_ClientActorManager_FindActorScope,
            CDAL_ID_ClientActorScope_Release,
            CDAL_ID_ReadLockScope_Acquire,
            CDAL_ID_StatusComponent_GetStatEntry,
            CDAL_ID_StatEntry_GetValueAt,
            CDAL_ID_GameClock_GetMilliseconds,
            CDAL_ID_ClientActor_GetCutsceneHandle,
            CDAL_ID_Transform_Get
        };
        const uint32_t off_ids[] = {
            CDAL_ID_ClientActorManager_ActorRegistry,
            CDAL_ID_ClientActorRegistry_Actors,
            CDAL_ID_ClientActorRegistry_ActorCount,
            CDAL_ID_Actor_Key,
            CDAL_ID_CommonStatusActorComponent_DeadFlag,
            CDAL_ID_Actor_Components,
            CDAL_ID_ActorComponents_Status,
            CDAL_ID_CommonStatusActorComponent_StatContainer,
            CDAL_ID_ActorComponents_TransformSync,
            CDAL_ID_ClientActorManager_ControlledActor,
            CDAL_ID_CommonTransformSyncActorComponent_TransformSnapshot,
            CDAL_ID_TransformSnapshot_RelativeFrame
        };
        uint32_t req[] = {
            CDAL_ID_ClientActorManager_ActorListRead, CDAL_ID_ClientActorManager_FindActorScope,
            CDAL_ID_ClientActorScope_Release, CDAL_ID_ReadLockScope_Acquire,
            CDAL_ID_StatusComponent_GetStatEntry, CDAL_ID_StatEntry_GetValueAt,
            CDAL_ID_GameClock_GetMilliseconds, CDAL_ID_ClientActor_GetCutsceneHandle,
            CDAL_ID_Transform_Get,
            CDAL_ID_ClientActorManager_ActorRegistry, CDAL_ID_ClientActorRegistry_Actors,
            CDAL_ID_ClientActorRegistry_ActorCount, CDAL_ID_Actor_Key,
            CDAL_ID_CommonStatusActorComponent_DeadFlag, CDAL_ID_Actor_Components,
            CDAL_ID_ActorComponents_Status, CDAL_ID_CommonStatusActorComponent_StatContainer,
            CDAL_ID_ActorComponents_TransformSync, CDAL_ID_ClientActorManager_ControlledActor,
            CDAL_ID_CommonTransformSyncActorComponent_TransformSnapshot,
            CDAL_ID_TransformSnapshot_RelativeFrame
        };
        char missing[512] = "";
        cdal_hook_options owner = {sizeof owner, PLUGIN_NAME " SnapshotTrace", 0};
        cdal_result res;
        unsigned i;
        sn_cut_owner = !cdal_build_supports(CDAL_ID_ClientActor_GetCutsceneHandle, 0) &&
                       cdal_build_supports(CDAL_ID_ClientSequencerStageManager_GetCutsceneHandle, 0) &&
                       cdal_build_supports(CDAL_ID_Actor_CallTransformSyncSlot40, 0) &&
                       cdal_build_supports(CDAL_ID_ClientTransformSyncActorComponent_StageRef_Release, 0);
        if (sn_cut_owner) {
            addr_ids[7] = CDAL_ID_ClientSequencerStageManager_GetCutsceneHandle;
            for (i = 0; i < sizeof req / sizeof *req; ++i)
                if (req[i] == CDAL_ID_ClientActor_GetCutsceneHandle) req[i] = CDAL_ID_ClientSequencerStageManager_GetCutsceneHandle;
        }
        if (!cdal_build_matched()) {
            snprintf(line, sizeof line, "SNAPSHOT_TRACE_CONFIG enabled=0 requested=1 reason=build_mismatch\n");
            write_record(line, (DWORD)strlen(line));
            return;
        }
        res = cdal_require(req, (uint32_t)(sizeof req / sizeof *req), missing, sizeof missing);
        for (i = 0; res == CDAL_OK && i < sizeof req / sizeof *req; ++i)
            if (!cdal_build_supports(req[i], 0)) res = CDAL_E_ARGS;
        for (i = 0; res == CDAL_OK && i < sizeof addr_ids / sizeof *addr_ids; ++i) {
            sn_addr[i] = cdal_address(addr_ids[i]);
            if (!sn_addr[i]) res = CDAL_E_ARGS;
        }
        for (i = 0; res == CDAL_OK && i < sizeof off_ids / sizeof *off_ids; ++i) {
            uint64_t val = 0;
            res = cdal_value(off_ids[i], &val);
            if (res == CDAL_OK && val > 0x10000) res = CDAL_E_ARGS;
            sn_off[i] = (uintptr_t)val;
        }
        if (res == CDAL_OK && sn_cut_owner) {
            sn_cut_ref[0] = cdal_address(CDAL_ID_Actor_CallTransformSyncSlot40);
            sn_cut_ref[1] = cdal_address(CDAL_ID_ClientTransformSyncActorComponent_StageRef_Release);
            if (!sn_cut_ref[0] || !sn_cut_ref[1]) res = CDAL_E_ARGS;
        }
        if (res == CDAL_OK)
            res = cdal_hook_mid_id(CDAL_ID_ClientActorManager_ActorListRead, sn_actor_list_mid, NULL, &owner, &sn_list_hook);
        if (res != CDAL_OK) {
            snprintf(line, sizeof line, "SNAPSHOT_TRACE_CONFIG enabled=0 requested=1 build=%s result=%d detail=%s\n",
                     cdal_build_name(), (int)res, missing[0] ? missing : cdal_last_error());
            write_record(line, (DWORD)strlen(line));
            return;
        }
        InterlockedExchange(&sn_enabled, 1);
        snprintf(line, sizeof line, "SNAPSHOT_TRACE_CONFIG enabled=1 build=%s list_rva=0x%llX\n",
                 cdal_build_name(), (unsigned long long)sn_addr[0]);
        write_record(line, (DWORD)strlen(line));
    }
#else
    snprintf(line, sizeof line, "SNAPSHOT_TRACE_CONFIG enabled=0 requested=1 reason=hooks_not_built\n");
    write_record(line, (DWORD)strlen(line));
#endif
}
#endif
