/* Opt-in, read-only loading-site trace, included by bsx_selftest.c.
 * SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0 */
#ifndef BSX_SELFTEST_WORLD_READY_TRACE_H
#define BSX_SELFTEST_WORLD_READY_TRACE_H

#if defined(CDAL_HAS_HOOKS)
#include <cdal/hooks.h>
#endif

typedef struct wr_snapshot {
    uintptr_t manager;
    unsigned progress, stage, blocks, property, reads;
} wr_snapshot;
typedef struct wr_pending {
    ULONGLONG seq, request;
    const char* kind;
} wr_pending;
static int wr_enabled, wr_legacy;
static uintptr_t wr_progress_offset, wr_blocks_offset, wr_stage_offset, wr_request_offset, wr_property;
static uintptr_t wr_property_value_offset;
/* Progress value Update writes when loading is done: 0x18 up to 3576, 0x19 on 3663 (ID 775). */
static unsigned wr_terminal_state = 0x18;
static ULONGLONG wr_sequence, wr_request, wr_frame;
static wr_snapshot wr_last;
static wr_pending wr_pending_frames[128];
static unsigned wr_pending_count;
static int wr_was_terminal;

/* Paths are absolute, independent of the game's current directory. Only literal
 * 1 enables this invasive diagnostic; missing/malformed values stay off. */
static int wr_ini_enabled(const char* plugin_dir) {
    wchar_t path[4096], value[32];
    const wchar_t suffix[] = L"\\..\\bsx.ini";
    int n = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, plugin_dir, -1, path, 4096);
    if (!n || (size_t)n + wcslen(suffix) > 4096) return 0;
    memcpy(path + n - 1, suffix, sizeof suffix);
    GetPrivateProfileStringW(L"BSXSelftest", L"WorldReadyTrace", L"0", value, 32, path);
    return wcscmp(value, L"1") == 0;
}

static int wr_read(void* out, uintptr_t base, uintptr_t offset, SIZE_T size) {
    return base && offset <= UINTPTR_MAX - base && guarded_copy(out, (const void*)(base + offset), size);
}

/* Never retain a borrowed manager for a later dereference. wr_last holds values
 * only. reads bits: progress=1, selector=2, block count=4, property value=8. */
static wr_snapshot wr_sample(uintptr_t manager) {
    wr_snapshot s = {manager, 255, 255, UINT32_MAX, 255, 0};
    unsigned char byte;
    uint32_t count;
    if (wr_read(&byte, manager, wr_progress_offset, 1)) { s.progress = byte; s.reads |= 1; }
    if (wr_read(&byte, manager, wr_stage_offset, 1)) { s.stage = byte; s.reads |= 2; }
    if (wr_read(&count, manager, wr_blocks_offset, sizeof count)) { s.blocks = count; s.reads |= 4; }
    if (wr_read(&byte, wr_property, wr_property_value_offset, 1)) { s.property = byte; s.reads |= 8; }
    return s;
}

/* All trace metadata and output share log_lock. No native call is made under it. */
static void wr_record_locked(const char* kind, ULONGLONG request, wr_snapshot s,
                             const char* detail, int first_frame) {
    char line[1536];
    ULONGLONG seq = ++wr_sequence;
    DWORD tid = GetCurrentThreadId();
    snprintf(line, sizeof line,
        "WORLD_TRACE kind=%s seq=%llu request=%llu current_request=%llu tick_ms=%llu ms=%llu"
        " tid=%lu main_tid=%lu frame=%llu manager=0x%llX reads=0x%X progress=0x%02X"
        " stage=%u blocks=%u property=%u %s\n",
        kind, seq, request, wr_request, GetTickCount64(), GetTickCount64() - load_tick,
        (unsigned long)tid, (unsigned long)main_tid, wr_frame, (unsigned long long)s.manager,
        s.reads, s.progress, s.stage, s.blocks, s.property, detail);
    write_record(line, (DWORD)strlen(line));
    if (first_frame) {
        if (wr_pending_count < sizeof wr_pending_frames / sizeof *wr_pending_frames) {
            wr_pending_frames[wr_pending_count].seq = seq;
            wr_pending_frames[wr_pending_count].request = request;
            wr_pending_frames[wr_pending_count++].kind = kind;
        } else {
            const char lost[] = "WORLD_TRACE_ERROR reason=first_frame_queue_full trace_valid=0\n";
            write_record(lost, (DWORD)(sizeof lost - 1));
        }
    }
}

static void wr_frame_locked(const void* data) {
    bsx_frame_event frame;
    unsigned i;
    char detail[160];
    if (!wr_enabled) return;
    if (!guarded_copy(&frame, data, sizeof frame) || frame.struct_size < sizeof frame) {
        wr_record_locked("FRAME_INVALID", wr_request, wr_last, "trace_valid=0", 0);
        return;
    }
    wr_frame = frame.frame;
    for (i = 0; i < wr_pending_count; ++i) {
        snprintf(detail, sizeof detail, "after_seq=%llu after_kind=%s snapshot=last_observation",
                 wr_pending_frames[i].seq, wr_pending_frames[i].kind);
        wr_record_locked("FIRST_FRAME", wr_pending_frames[i].request, wr_last, detail, 0);
    }
    wr_pending_count = 0;
}

static void wr_event_locked(uint32_t event, int valid, const bsx_load_request_event* load,
                            const char* fields) {
    wr_snapshot s;
    char detail[1152];
    if (!wr_enabled || (event != BSX_EVENT_LOAD_REQUEST && event != BSX_EVENT_SAVE_LOAD &&
                        event != BSX_EVENT_SAVE_LOADED && event != BSX_EVENT_WORLD_READY)) return;
    s = event == BSX_EVENT_LOAD_REQUEST && valid ? wr_sample((uintptr_t)load->manager) : wr_last;
    snprintf(detail, sizeof detail, "snapshot=%s event_valid=%d %s",
             event == BSX_EVENT_LOAD_REQUEST ? "callback" : "last_observation", valid, fields);
    wr_record_locked(event_names[event], wr_request, s, detail, 1);
}

#if defined(CDAL_HAS_HOOKS)
typedef void (*wr_update_fn)(void*, float);
typedef void (*wr_queue_fn)(void*, const void*);
typedef uint32_t* (*wr_queue_out_fn)(void*, uint32_t*, const void*);
typedef void (*wr_finish_fn)(void*, uint8_t);
static wr_update_fn wr_update_original;
static wr_queue_fn wr_queue_original;
static wr_queue_out_fn wr_queue_out_original;
static wr_finish_fn wr_finish_original;
static cdal_hook_handle wr_handles[4];

static void wr_update(void* manager, float delta) {
    ULONGLONG request;
    AcquireSRWLockExclusive(&log_lock);
    request = wr_request;
    ReleaseSRWLockExclusive(&log_lock);
    wr_update_original(manager, delta);
    AcquireSRWLockExclusive(&log_lock);
    if (wr_enabled) {
        wr_snapshot s = wr_sample((uintptr_t)manager);
        int terminal = (s.reads & 7) == 7 && s.progress == wr_terminal_state && s.blocks == 0;
        int changed = s.manager != wr_last.manager || s.progress != wr_last.progress ||
            s.stage != wr_last.stage || s.blocks != wr_last.blocks || s.reads != wr_last.reads;
        if (s.manager != wr_last.manager) wr_was_terminal = 0;
        if (changed) wr_record_locked("UPDATE_STATE", request, s, "snapshot=return", 0);
        if (terminal && !wr_was_terminal)
            wr_record_locked("CANDIDATE_UPDATE_RETURN", request, s, "snapshot=return", 1);
        wr_was_terminal = terminal;
        wr_last = s;
    }
    ReleaseSRWLockExclusive(&log_lock);
}

static ULONGLONG wr_queue_enter(void* manager, const void* request_ptr) {
    ULONGLONG request;
    AcquireSRWLockExclusive(&log_lock);
    request = wr_request;
    if (wr_enabled) {
        unsigned char stage = 255;
        char detail[128];
        wr_snapshot s = wr_sample((uintptr_t)manager);
        int readable = wr_read(&stage, (uintptr_t)request_ptr, wr_request_offset, 1);
        request = ++wr_request;
        snprintf(detail, sizeof detail, "requested_stage=%u requested_readable=%d previous_stage=%u snapshot=entry",
                 (unsigned)stage, readable, s.stage);
        wr_record_locked("QUEUE_ENTER", request, s, detail, 1);
        wr_was_terminal = 0;
        wr_last = s;
    }
    ReleaseSRWLockExclusive(&log_lock);
    return request;
}

static void wr_queue_leave(void* manager, ULONGLONG request) {
    AcquireSRWLockExclusive(&log_lock);
    if (wr_enabled) {
        wr_last = wr_sample((uintptr_t)manager);
        wr_record_locked("QUEUE_RETURN", request, wr_last, "snapshot=return", 1);
    }
    ReleaseSRWLockExclusive(&log_lock);
}

static void wr_queue(void* manager, const void* request_ptr) {
    ULONGLONG request = wr_queue_enter(manager, request_ptr);
    wr_queue_original(manager, request_ptr);
    wr_queue_leave(manager, request);
}

static uint32_t* wr_queue_out(void* manager, uint32_t* out, const void* request_ptr) {
    ULONGLONG request = wr_queue_enter(manager, request_ptr);
    uint32_t* result = wr_queue_out_original(manager, out, request_ptr);
    wr_queue_leave(manager, request);
    return result;
}

static void wr_finish(void* manager, uint8_t result) {
    ULONGLONG request;
    char detail[96];
    snprintf(detail, sizeof detail, "native_result=%u", (unsigned)result);
    AcquireSRWLockExclusive(&log_lock);
    request = wr_request;
    if (wr_enabled) wr_record_locked("FINISH_ENTER", request, wr_sample((uintptr_t)manager), detail, 1);
    ReleaseSRWLockExclusive(&log_lock);
    wr_finish_original(manager, result);
    AcquireSRWLockExclusive(&log_lock);
    if (wr_enabled) {
        wr_last = wr_sample((uintptr_t)manager);
        wr_record_locked("FINISH_RETURN", request, wr_last, detail, 1);
    }
    ReleaseSRWLockExclusive(&log_lock);
}

static void wr_broadcast(cdal_context* ctx, void* user) {
    (void)user;
    AcquireSRWLockExclusive(&log_lock);
    if (wr_enabled) {
        wr_last = wr_sample(wr_legacy ? ctx->rdi : ctx->r13);
        wr_record_locked("CANDIDATE_BROADCAST", wr_request, wr_last, "snapshot=site", 1);
    }
    ReleaseSRWLockExclusive(&log_lock);
    /* Do not change any context register, including flags, RSP or RIP. */
}
#endif

static void wr_start(const char* plugin_dir) {
    char line[1024];
    if (!wr_ini_enabled(plugin_dir)) {
        const char off[] = "WORLD_TRACE_CONFIG enabled=0\n";
        write_record(off, (DWORD)(sizeof off - 1));
        return;
    }
#if defined(CDAL_HAS_HOOKS)
    {
        const int use_queue_out = cdal_build_supports(CDAL_ID_LoadingManager_QueueRequestOut, 0) &&
            cdal_address(CDAL_ID_LoadingManager_QueueRequestOut) != 0;
        const int has_broadcast = cdal_build_supports(CDAL_ID_LoadingManager_AfterCompletionBroadcast, 0) &&
            cdal_address(CDAL_ID_LoadingManager_AfterCompletionBroadcast) != 0;
        const uint32_t queue_id = use_queue_out ? CDAL_ID_LoadingManager_QueueRequestOut : CDAL_ID_LoadingManager_QueueRequest;
        const uint32_t ids[] = {CDAL_ID_LoadingManager_Update, queue_id,
            CDAL_ID_LoadingManager_Finish, CDAL_ID_LoadingManager_Progress,
            CDAL_ID_LoadingManager_BlockingActorCount, CDAL_ID_LoadingManager_Stage,
            CDAL_ID_LoadingRequest_Stage, CDAL_ID_LoadingManager_CompletionPropertyValue,
            CDAL_ID_LoadingManager_CompletionProperty, CDAL_ID_LoadingManager_TerminalState,
            CDAL_ID_LoadingManager_AfterCompletionBroadcast};
        const unsigned id_count = has_broadcast ? 11u : 10u;
        const cdal_hook_options owner = {sizeof owner, PLUGIN_NAME, 0};
        const char* build = cdal_build_name();
        char missing[512] = "";
        uint64_t offsets[5], terminal_state = 0;
        unsigned i;
        cdal_result result;
        if (!cdal_build_matched()) {
            snprintf(line, sizeof line, "WORLD_TRACE_CONFIG enabled=0 requested=1 build=%s reason=unchecked_layout\n", build);
            write_record(line, (DWORD)strlen(line));
            return;
        }
        result = cdal_require(ids, id_count, missing, sizeof missing);
        for (i = 0; result == CDAL_OK && i < id_count; ++i)
            if (!cdal_build_supports(ids[i], 0)) result = CDAL_E_ARGS;
        for (i = 0; result == CDAL_OK && i < 5; ++i) {
            result = cdal_value(ids[3 + i], &offsets[i]);
            if (result == CDAL_OK && offsets[i] > 0x10000) result = CDAL_E_ARGS;
        }
        if (result == CDAL_OK) {
            result = cdal_value(ids[9], &terminal_state);
            if (result == CDAL_OK && terminal_state > 0xFF) result = CDAL_E_ARGS;
        }
        if (result != CDAL_OK) {
            snprintf(line, sizeof line, "WORLD_TRACE_CONFIG enabled=0 requested=1 build=%s result=%d detail=%s\n",
                     build, (int)result, missing[0] ? missing : cdal_last_error());
            write_record(line, (DWORD)strlen(line));
            return;
        }
        wr_progress_offset = (uintptr_t)offsets[0]; wr_blocks_offset = (uintptr_t)offsets[1];
        wr_stage_offset = (uintptr_t)offsets[2]; wr_request_offset = (uintptr_t)offsets[3];
        wr_property_value_offset = (uintptr_t)offsets[4];
        wr_terminal_state = (unsigned)terminal_state;
        wr_property = cdal_address(ids[8]);
        if (has_broadcast) {
            unsigned char shape[7];
            if (cdal_read_original(cdal_address(CDAL_ID_LoadingManager_AfterCompletionBroadcast),shape,sizeof shape,NULL)!=CDAL_OK) {
                snprintf(line,sizeof line,"WORLD_TRACE_CONFIG enabled=0 requested=1 build=%s reason=unchecked_layout\n",build);
                write_record(line,(DWORD)strlen(line)); return;
            }
            /* The broadcast reads the manager's +0xD0 (+0x1C0 on 3663/3840) through RDI (2976/3840) or R13. */
            wr_legacy = !memcmp(shape,"\x48\x8b\x87\xd0\x00\x00\x00",7) ||
                        !memcmp(shape,"\x48\x8b\x87\xc0\x01\x00\x00",7);
            if (!wr_legacy && memcmp(shape,"\x49\x8b\x85\xd0\x00\x00\x00",7) &&
                memcmp(shape,"\x49\x8b\x85\xc0\x01\x00\x00",7)) {
                snprintf(line,sizeof line,"WORLD_TRACE_CONFIG enabled=0 requested=1 build=%s reason=unchecked_layout\n",build);
                write_record(line,(DWORD)strlen(line)); return;
            }
        }
        result = cdal_hook_function_id(ids[0], (void*)wr_update, (void**)&wr_update_original, &owner, &wr_handles[0]);
        if (result == CDAL_OK)
            result = cdal_hook_function_id(ids[1], use_queue_out ? (void*)wr_queue_out : (void*)wr_queue,
                                           use_queue_out ? (void**)&wr_queue_out_original : (void**)&wr_queue_original,
                                           &owner, &wr_handles[1]);
        if (result == CDAL_OK)
            result = cdal_hook_function_id(ids[2], (void*)wr_finish, (void**)&wr_finish_original, &owner, &wr_handles[2]);
        if (result == CDAL_OK && has_broadcast)
            result = cdal_hook_mid_id(ids[10], wr_broadcast, NULL, &owner, &wr_handles[3]);
        if (result != CDAL_OK) {
            snprintf(line, sizeof line, "WORLD_TRACE_CONFIG enabled=0 requested=1 build=%s result=%d detail=%s\n",
                     build, (int)result, cdal_last_error());
            write_record(line, (DWORD)strlen(line));
            for (i = 4; i; --i) if (wr_handles[i - 1]) {
                cdal_result removed = cdal_unhook(wr_handles[i - 1]);
                if (removed != CDAL_OK) {
                    snprintf(line, sizeof line, "WORLD_TRACE_ERROR reason=unhook_failed result=%d detail=%s\n",
                             (int)removed, cdal_last_error());
                    write_record(line, (DWORD)strlen(line));
                }
            }
            return;
        }
        AcquireSRWLockExclusive(&log_lock);
        wr_enabled = 1;
        snprintf(line, sizeof line,
                 has_broadcast
                     ? "WORLD_TRACE_CONFIG enabled=1 build=%s hooks=4 ids=180,%u,245,247 progress_offset=0x%llX"
                       " blocks_offset=0x%llX terminal_state=0x%X clock=GetTickCount64\n"
                     : "WORLD_TRACE_CONFIG enabled=1 build=%s hooks=3 ids=180,%u,245 progress_offset=0x%llX"
                       " blocks_offset=0x%llX terminal_state=0x%X clock=GetTickCount64\n",
                 build, (unsigned)queue_id, (unsigned long long)wr_progress_offset,
                 (unsigned long long)wr_blocks_offset, wr_terminal_state);
        write_record(line, (DWORD)strlen(line));
        ReleaseSRWLockExclusive(&log_lock);
    }
#else
    snprintf(line, sizeof line, "WORLD_TRACE_CONFIG enabled=0 requested=1 reason=hooks_not_built\n");
    write_record(line, (DWORD)strlen(line));
#endif
}
#endif
