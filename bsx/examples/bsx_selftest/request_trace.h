/* Opt-in observation of native stat and item requests, included by bsx_selftest.c.
 * SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0 */
#ifndef BSX_SELFTEST_REQUEST_TRACE_H
#define BSX_SELFTEST_REQUEST_TRACE_H
#include <stdarg.h>

enum { RT_BUILD415, RT_SEND335, RT_DISPATCH340, RT_CHEAT347, RT_INPUT348, RT_STAT10, RT_USE126, RT_EVENTS };
enum { RT_THREADS = 32, RT_PER_EVENT_SECOND = 2, RT_SUMMARY_MS = 10000 };
/* Fixed native observation layouts without offset IDs; see REQUEST_PIPELINE.md. */
enum { RT_CONTEXT_BYTES = 0x10, RT_CONTEXT_PACKET = 0x18, RT_DESCRIPTOR_MODE = 0x1C };
static const char* const rt_names[] = {"BUILD415", "SEND335", "DISPATCH340", "CHEAT347", "INPUT348", "STAT10", "USE126"};
static volatile LONG rt_enabled;
static uint16_t rt_kinds[5]; /* input, cheat, use-instance, reserve-slot, by-definition */
static uintptr_t rt_actor_key_offset;
static ULONGLONG rt_sequence, rt_calls, rt_last_summary, rt_second = ~(ULONGLONG)0;
static unsigned rt_lines[RT_EVENTS];
static int rt_frame_reported;
typedef struct rt_count {
    ULONGLONG calls, finished, logged, unreadable, abnormal;
    unsigned kinds;
} rt_count;
typedef struct rt_thread {
    DWORD tid;
    rt_count event[RT_EVENTS];
} rt_thread;
/* Last row aggregates excess thread identities; tid=0 is explicitly unknown. */
static rt_thread rt_threads[RT_THREADS + 1];
#if defined(_MSC_VER)
__declspec(thread) static ULONGLONG rt_parent;
#else
static __thread ULONGLONG rt_parent;
#endif
typedef struct rt_call {
    ULONGLONG call, parent, entry_ms;
    DWORD tid, frame_tid;
    unsigned event, thread, kinds;
    int started, returned, unreadable;
    char fields[1200]; /* Copied values only; no game pointer survives the invocation. */
} rt_call;

static int rt_ini_enabled(const char* plugin_dir) {
    wchar_t path[4096], value[32];
#ifdef BSX_SELFTEST_EARLY
    const wchar_t suffix[] = L"\\bsx_selftest_early.dll.ini";
#else
    const wchar_t suffix[] = L"\\bsx_selftest.dll.ini";
#endif
    int n = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, plugin_dir, -1, path, 4096);
    if (!n || (size_t)n + wcslen(suffix) > 4096) return 0;
    memcpy(path + n - 1, suffix, sizeof suffix);
    GetPrivateProfileStringW(L"Selftest", L"RequestTrace", L"0", value, 32, path);
    return wcscmp(value, L"1") == 0;
}

static int rt_layout(const char* build) {
    const uint32_t ids[] = {CDAL_ID_ClientRequest_StatInputPacketKind, CDAL_ID_TrocTrVaryStatCheatReq_Descriptor,
        CDAL_ID_ClientRequest_UseItemPacketKind, CDAL_ID_TrocTrUseItemReserveSlotReq_Descriptor,
        CDAL_ID_ClientRequest_UseByInfoPacketKind};
    unsigned i;
    (void)build;
    for (i = 0; i < 5; ++i) {
        uint64_t value = 0;
        if (!cdal_build_supports(ids[i], 0)) return 0;
        if (i == 1 || i == 3) {
            uintptr_t descriptor = cdal_address(ids[i]);
            uint16_t kind = 0;
            if (!descriptor || descriptor > UINTPTR_MAX - 12 ||
                !guarded_copy(&kind, (const void*)(descriptor + 12), sizeof kind)) return 0;
            value = kind;
        } else if (cdal_value(ids[i], &value) != CDAL_OK) return 0;
        if (!value || value > UINT16_MAX) return 0;
        rt_kinds[i] = (uint16_t)value;
    }
    return 1;
}

static int rt_read(void* out, uintptr_t base, uintptr_t offset, SIZE_T size) {
    return base && offset <= UINTPTR_MAX - base && guarded_copy(out, (const void*)(base + offset), size);
}
static void rt_add(rt_call* s, const char* format, ...) {
    size_t used = strlen(s->fields);
    va_list args;
    va_start(args, format);
    vsnprintf(s->fields + used, sizeof s->fields - used, format, args);
    va_end(args);
}
static void rt_key(rt_call* s, const char* name, uintptr_t base, uintptr_t offset) {
    uint32_t key;
    if (rt_read(&key, base, offset, sizeof key)) rt_add(s, " %s=%u", name, (unsigned)key);
    else { rt_add(s, " %s=unknown", name); s->unreadable = 1; }
}
static void rt_i64(rt_call* s, const char* name, uintptr_t source) {
    int64_t value;
    if (rt_read(&value, source, 0, sizeof value)) rt_add(s, " %s=%lld", name, (long long)value);
    else { rt_add(s, " %s=unknown", name); s->unreadable = 1; }
}
static unsigned rt_kind_mask(uint16_t kind) {
    unsigned i;
    for (i = 0; i < 5; ++i) if (rt_kinds[i] == kind) return 1u << i;
    return 0;
}

/* At most 43 bytes, copied before forwarding. Only documented fixed payloads are
 * decoded. The other two use-item kinds have header-only observations. */
static int rt_packet(rt_call* s, uintptr_t packet, uint16_t bytes) {
    unsigned char data[43];
    uint16_t kind, payload;
    uint32_t actor, stat;
    int64_t input;
    int32_t amount;
    if (bytes < 5 || !rt_read(data, packet, 0, 5)) {
        rt_add(s, " kind=unknown bytes=%u packet=unreadable", (unsigned)bytes);
        s->unreadable = 1;
        return 1; /* Unknown header might be interesting; never silently infer absence. */
    }
    memcpy(&kind, data, 2); memcpy(&payload, data + 3, 2);
    s->kinds = rt_kind_mask(kind);
    if (!s->kinds) return 0;
    rt_add(s, " kind=0x%X bytes=%u payload_bytes=%u routing=%u", kind, bytes, payload, data[2]);
    if ((unsigned)payload + 5 != bytes || (s->kinds == 1 && payload != 16) ||
        (s->kinds == 2 && payload != 15) || (s->kinds == 4 && payload != 38)) {
        rt_add(s, " packet=length_mismatch"); s->unreadable = 1; return 1;
    }
    if (s->kinds >= 8) { rt_add(s, " packet=header_only"); return 1; }
    if (!rt_read(data + 5, packet, 5, payload)) {
        rt_add(s, " packet=unreadable"); s->unreadable = 1; return 1;
    }
    memcpy(&actor, data + 5, 4);
    rt_add(s, " packet=ok actor_key=%u", (unsigned)actor);
    if (s->kinds <= 2) {
        memcpy(&stat, data + 9, 4);
        rt_add(s, " stat_key=%u", (unsigned)stat);
        if (s->kinds == 1) {
            memcpy(&input, data + 13, 8); rt_add(s, " input=%lld", (long long)input);
        } else {
            memcpy(&amount, data + 14, 4);
            rt_add(s, " operation=%u amount=%d mode_a=%u mode_b=%u", data[13], (int)amount, data[18], data[19]);
        }
    } else {
        uint64_t instance, opaque;
        uint32_t item, parameter, secondary;
        uint16_t index, bucket;
        memcpy(&instance, data + 9, 8); memcpy(&item, data + 17, 4);
        memcpy(&index, data + 21, 2); memcpy(&bucket, data + 23, 2);
        memcpy(&opaque, data + 25, 8); memcpy(&parameter, data + 33, 4);
        memcpy(&secondary, data + 38, 4);
        rt_add(s, " instance=0x%llX item_key=%u index=%u bucket=%u use_opaque=0x%llX"
               " parameter=%u flag_a=%u secondary_key=%u flag_b=%u",
               (unsigned long long)instance, item, index, bucket, (unsigned long long)opaque,
               parameter, data[37], secondary, data[42]);
    }
    return 1;
}

static void rt_begin(rt_call* s, unsigned event) {
    unsigned i;
    AcquireSRWLockExclusive(&log_lock);
    s->tid = GetCurrentThreadId(); s->frame_tid = main_tid;
    s->entry_ms = GetTickCount64() - load_tick;
    for (i = 0; i < RT_THREADS; ++i) {
        if (!rt_threads[i].tid) rt_threads[i].tid = s->tid;
        if (rt_threads[i].tid == s->tid) break;
    }
    s->thread = i; s->event = event; s->started = 1;
    s->call = ++rt_calls; s->parent = rt_parent; rt_parent = s->call;
    ++rt_threads[i].event[event].calls;
    rt_threads[i].event[event].kinds |= s->kinds;
    ReleaseSRWLockExclusive(&log_lock);
}

/* One fixed window per elapsed second, two lines per event globally (14/s).
 * Reserving equal allowances prevents STAT10 from hiding a rare USE126. */
static int rt_allow_locked(unsigned event, ULONGLONG ms) {
    if (ms / 1000 != rt_second) {
        rt_second = ms / 1000; memset(rt_lines, 0, sizeof rt_lines);
    }
    if (rt_lines[event] >= RT_PER_EVENT_SECOND) return 0;
    ++rt_lines[event]; return 1;
}
static void rt_end(rt_call* s, uint64_t result) {
    char line[1792], returned[96];
    ULONGLONG ms, seq;
    rt_count* count;
    if (!s->started) return;
    rt_parent = s->parent;
    if (!s->returned) strcpy_s(returned, sizeof returned, "return=abnormal");
    else if (s->event == RT_BUILD415) strcpy_s(returned, sizeof returned, "return=void");
    else if (s->event == RT_STAT10)
        snprintf(returned, sizeof returned, "return=0x%llX return_al=%u", (unsigned long long)result, (unsigned)(uint8_t)result);
    else {
        int32_t status;
        if (rt_read(&status, (uintptr_t)result, 0, sizeof status))
            snprintf(returned, sizeof returned, "return=0x%llX result=%d", (unsigned long long)result, (int)status);
        else {
            snprintf(returned, sizeof returned, "return=0x%llX result=unknown", (unsigned long long)result);
            s->unreadable = 1;
        }
    }
    AcquireSRWLockExclusive(&log_lock);
    ms = GetTickCount64() - load_tick;
    seq = ++rt_sequence; /* Includes budget-suppressed completions. */
    count = &rt_threads[s->thread].event[s->event];
    ++count->finished; count->unreadable += s->unreadable != 0; count->abnormal += !s->returned;
    if (rt_allow_locked(s->event, ms)) {
        ++count->logged;
        snprintf(line, sizeof line,
            "REQUEST_TRACE event=%s seq=%llu call=%llu parent=%llu ms=%llu entry_ms=%llu"
            " tid=%lu main=%s main_tid=%lu unreadable=%d %s%s\n",
            rt_names[s->event], seq, s->call, s->parent, ms, s->entry_ms, (unsigned long)s->tid,
            s->frame_tid ? (s->tid == s->frame_tid ? "yes" : "no") : "unknown",
            (unsigned long)s->frame_tid, s->unreadable, returned, s->fields);
        write_record(line, (DWORD)strlen(line));
    }
    ReleaseSRWLockExclusive(&log_lock);
}

static void rt_frame_locked(void) {
    char line[192];
    if (!rt_enabled || rt_frame_reported) return;
    rt_frame_reported = 1;
    snprintf(line, sizeof line, "REQUEST_TRACE_FRAME seq=%llu ms=%llu tid=%lu\n",
             ++rt_sequence, GetTickCount64() - load_tick, (unsigned long)main_tid);
    write_record(line, (DWORD)strlen(line));
}
static void rt_summary_locked(ULONGLONG ms) {
    unsigned t, e;
    char line[2304];
    if (!rt_enabled || ms - rt_last_summary < RT_SUMMARY_MS) return;
    rt_last_summary = ms;
    /* An empty trace still has a heartbeat. No borrowed object is read here. */
    snprintf(line, sizeof line, "REQUEST_TRACE_TICK seq=%llu ms=%llu calls=%llu main_tid=%lu write_errors=%llu\n",
             ++rt_sequence, ms, rt_calls, (unsigned long)main_tid,
             (ULONGLONG)InterlockedCompareExchange64(&write_errors, 0, 0));
    write_record(line, (DWORD)strlen(line));
    for (t = 0; t <= RT_THREADS; ++t) {
        size_t used;
        int any = 0;
        for (e = 0; e < RT_EVENTS; ++e) if (rt_threads[t].event[e].calls) any = 1;
        if (!any) continue;
        snprintf(line, sizeof line, "REQUEST_TRACE_SUMMARY seq=%llu ms=%llu tid=%lu overflow=%u",
                 ++rt_sequence, ms, (unsigned long)rt_threads[t].tid, t == RT_THREADS);
        for (e = 0; e < RT_EVENTS; ++e) {
            const rt_count* c = &rt_threads[t].event[e];
            used = strlen(line);
            snprintf(line + used, sizeof line - used, " %s=%llu,%llu,%llu,%llu,%llu,0x%X",
                     rt_names[e], c->calls, c->finished, c->logged, c->unreadable, c->abnormal, c->kinds);
        }
        used = strlen(line); line[used++] = '\n';
        write_record(line, (DWORD)used);
    }
}

#if defined(CDAL_HAS_HOOKS)
/* These seven sites use only integer/pointer slots. Full-width slots preserve the
 * raw argument-register bits (including USE126 R9) and all stack slots. Narrow
 * meanings are applied only to copied log fields. STAT10's defined return is AL;
 * retain the complete RAX as well. BUILD415 has no meaningful return. */
typedef void (*rt_builder_fn)(uint64_t, uint64_t, uint64_t, uint64_t, uint64_t);
/* The eighth slot is storage SendPacket writes to; pass it on so that the call leaves room for it (PF-224). */
typedef uint64_t (*rt_send_fn)(uint64_t, uint64_t, uint64_t, uint64_t, uint64_t, uint64_t, uint64_t, uint64_t);
typedef uint64_t (*rt_dispatch_fn)(uint64_t, uint64_t, uint64_t, uint64_t, uint64_t, uint64_t);
typedef uint64_t (*rt_receive_fn)(uint64_t, uint64_t, uint64_t);
typedef uint64_t (*rt_stat_fn)(uint64_t, uint64_t, uint64_t, uint64_t, uint64_t, uint64_t,
                             uint64_t, uint64_t, uint64_t, uint64_t, uint64_t);
typedef uint64_t (*rt_use_fn)(uint64_t, uint64_t, uint64_t, uint64_t, uint64_t, uint64_t, uint64_t, uint64_t);
static rt_builder_fn rt_builder_original;
static rt_send_fn rt_send_original;
static rt_dispatch_fn rt_dispatch_original;
static rt_receive_fn rt_cheat_original, rt_input_original;
static rt_stat_fn rt_stat_original;
static rt_use_fn rt_use_original;
static cdal_hook_handle rt_handles[RT_EVENTS];

/* Never catch/replace a native fault. Unwind just this diagnostic's TLS token;
 * report the abnormal return and propagate. Preserve the caller's LastError. */
#if defined(_MSC_VER)
#define RT_FORWARD(expression) \
    SetLastError(incoming_error); \
    __try { expression; s.returned = 1; } \
    __finally { DWORD native_error = GetLastError(); rt_end(&s, result); SetLastError(native_error); }
#else
#define RT_FORWARD(expression) \
    SetLastError(incoming_error); expression; s.returned = 1; \
    { DWORD native_error = GetLastError(); rt_end(&s, result); SetLastError(native_error); }
#endif

static void rt_builder(uint64_t a, uint64_t b, uint64_t c, uint64_t d, uint64_t e) {
    DWORD incoming_error = GetLastError();
    uint64_t result = 0;
    rt_call s = {0};
    if (rt_enabled) {
        rt_key(&s, "routing_actor_key", (uintptr_t)a, rt_actor_key_offset);
        rt_key(&s, "actor_key", (uintptr_t)c, 0); rt_key(&s, "stat_key", (uintptr_t)d, 0);
        rt_i64(&s, "input", (uintptr_t)e);
        rt_add(&s, " reserved=%u routing=unknown", (unsigned)(uint32_t)b);
        rt_begin(&s, RT_BUILD415);
    }
    RT_FORWARD(rt_builder_original(a, b, c, d, e));
}
static uint64_t rt_send(uint64_t a, uint64_t b, uint64_t c, uint64_t d, uint64_t e, uint64_t f, uint64_t g, uint64_t h) {
    DWORD incoming_error = GetLastError();
    uint64_t result = 0;
    rt_call s = {0};
    if (rt_enabled && rt_packet(&s, (uintptr_t)d, (uint16_t)e)) {
        rt_add(&s, " session_index=%u outer=%u selector=%u", (unsigned)(uint32_t)c, (unsigned)(uint8_t)f, (unsigned)(uint16_t)g);
        rt_begin(&s, RT_SEND335);
    }
    RT_FORWARD(result = rt_send_original(a, b, c, d, e, f, g, h));
    return result;
}
static uint64_t rt_dispatch(uint64_t a, uint64_t b, uint64_t c, uint64_t d, uint64_t e, uint64_t f) {
    DWORD incoming_error = GetLastError();
    uint64_t result = 0;
    rt_call s = {0};
    if (rt_enabled && rt_packet(&s, (uintptr_t)d, (uint16_t)e)) {
        rt_add(&s, " outer=%u", (unsigned)(uint8_t)f); rt_begin(&s, RT_DISPATCH340);
    }
    RT_FORWARD(result = rt_dispatch_original(a, b, c, d, e, f));
    return result;
}
static void rt_receiver_fields(rt_call* s, uint64_t descriptor, uint64_t context) {
    uintptr_t packet = 0;
    uint16_t bytes = 0;
    uint32_t mode;
    /* Fixed execution-context and descriptor layouts checked on all six builds.
     * Neither context+0 nor the session is followed. */
    if (!rt_read(&bytes, (uintptr_t)context, RT_CONTEXT_BYTES, sizeof bytes) ||
        !rt_read(&packet, (uintptr_t)context, RT_CONTEXT_PACKET, sizeof packet)) {
        rt_add(s, " kind=unknown packet=context_unreadable"); s->unreadable = 1;
    } else if (!rt_packet(s, packet, bytes)) {
        rt_add(s, " kind=unknown packet=unexpected"); s->unreadable = 1;
    }
    if (rt_read(&mode, (uintptr_t)descriptor, RT_DESCRIPTOR_MODE, sizeof mode)) rt_add(s, " route_mode=%u", mode);
    else { rt_add(s, " route_mode=unknown"); s->unreadable = 1; }
}
static uint64_t rt_cheat(uint64_t a, uint64_t b, uint64_t c) {
    DWORD incoming_error = GetLastError();
    uint64_t result = 0;
    rt_call s = {0};
    if (rt_enabled) { rt_receiver_fields(&s, a, c); rt_begin(&s, RT_CHEAT347); }
    RT_FORWARD(result = rt_cheat_original(a, b, c));
    return result;
}
static uint64_t rt_input(uint64_t a, uint64_t b, uint64_t c) {
    DWORD incoming_error = GetLastError();
    uint64_t result = 0;
    rt_call s = {0};
    if (rt_enabled) { rt_receiver_fields(&s, a, c); rt_begin(&s, RT_INPUT348); }
    RT_FORWARD(result = rt_input_original(a, b, c));
    return result;
}
static uint64_t rt_stat(uint64_t a, uint64_t b, uint64_t c, uint64_t d, uint64_t e, uint64_t f,
                        uint64_t g, uint64_t h, uint64_t i, uint64_t j, uint64_t k) {
    DWORD incoming_error = GetLastError();
    uint64_t result = 0;
    rt_call s = {0};
    if (rt_enabled) {
        /* No container-owner walk or guessed source type; selector != external key.
         * The output may be untouched, so do not present its bytes as an applied value. */
        rt_add(&s, " actor_key=unknown stat_selector=%u time_raw=%llu delta=%lld source_raw=0x%llX"
               " flag1=%u flag2=%u flag3=%u flag4=%u flag5=%u",
               (unsigned)(uint16_t)b, (unsigned long long)c, (long long)d, (unsigned long long)e,
               (unsigned)(uint8_t)f, (unsigned)(uint8_t)g, (unsigned)(uint8_t)h, (unsigned)(uint8_t)i, (unsigned)(uint8_t)j);
        rt_begin(&s, RT_STAT10);
    }
    RT_FORWARD(result = rt_stat_original(a, b, c, d, e, f, g, h, i, j, k));
    return result;
}
static uint64_t rt_use(uint64_t a, uint64_t b, uint64_t c, uint64_t d, uint64_t e, uint64_t f, uint64_t g, uint64_t h) {
    DWORD incoming_error = GetLastError();
    uint64_t result = 0;
    rt_call s = {0};
    if (rt_enabled) {
        rt_add(&s, " rcx=0x%llX rdx=0x%llX r8=0x%llX r9=0x%llX stack28=0x%llX"
               " stack30=0x%llX stack38=0x%llX stack40=0x%llX storage=%u index=%u amount=%llu use_parameter=%u",
               (unsigned long long)a, (unsigned long long)b, (unsigned long long)c, (unsigned long long)d,
               (unsigned long long)e, (unsigned long long)f, (unsigned long long)g, (unsigned long long)h,
               (unsigned)(uint16_t)d, (unsigned)(uint16_t)e, (unsigned long long)f, (unsigned)(uint16_t)g);
        rt_key(&s, "actor_key", (uintptr_t)c, rt_actor_key_offset);
        rt_begin(&s, RT_USE126);
    }
    RT_FORWARD(result = rt_use_original(a, b, c, d, e, f, g, h));
    return result;
}
#undef RT_FORWARD

static cdal_result rt_install(void) {
    const cdal_hook_options owner = {sizeof owner, PLUGIN_NAME, 0};
    const uint32_t ids[] = {CDAL_ID_ClientRequest_SendVaryStatByAccInput, CDAL_ID_ClientRequest_SendPacket,
        CDAL_ID_ServerRequest_DispatchPacket, CDAL_ID_TrocTrVaryStatCheatReq_Receive,
        CDAL_ID_TrocTrVaryStatByAccInputReq_Receive, CDAL_ID_StatusComponent_ApplyStatDelta, CDAL_ID_UsableItem_Use};
    void* detours[] = {(void*)rt_builder, (void*)rt_send, (void*)rt_dispatch, (void*)rt_cheat,
                      (void*)rt_input, (void*)rt_stat, (void*)rt_use};
    void** originals[] = {(void**)&rt_builder_original, (void**)&rt_send_original, (void**)&rt_dispatch_original,
        (void**)&rt_cheat_original, (void**)&rt_input_original, (void**)&rt_stat_original, (void**)&rt_use_original};
    unsigned i;
    for (i = 0; i < RT_EVENTS; ++i) {
        cdal_result result = cdal_hook_function_id(ids[i], detours[i], originals[i], &owner, &rt_handles[i]);
        if (result != CDAL_OK) return result;
    }
    return CDAL_OK;
}
#endif

static void rt_start(const char* plugin_dir) {
    char line[1024];
    if (!rt_ini_enabled(plugin_dir)) {
        const char off[] = "REQUEST_TRACE_CONFIG enabled=0\n";
        write_record(off, (DWORD)(sizeof off - 1)); return;
    }
#if defined(CDAL_HAS_HOOKS)
    {
        const uint32_t needed[] = {CDAL_ID_ClientRequest_SendVaryStatByAccInput, CDAL_ID_ClientRequest_SendPacket,
            CDAL_ID_ServerRequest_DispatchPacket, CDAL_ID_TrocTrVaryStatCheatReq_Receive,
            CDAL_ID_TrocTrVaryStatByAccInputReq_Receive, CDAL_ID_StatusComponent_ApplyStatDelta,
            CDAL_ID_UsableItem_Use, CDAL_ID_Actor_Key, CDAL_ID_ClientRequest_StatInputPacketKind,
            CDAL_ID_TrocTrVaryStatCheatReq_Descriptor, CDAL_ID_ClientRequest_UseItemPacketKind,
            CDAL_ID_TrocTrUseItemReserveSlotReq_Descriptor, CDAL_ID_ClientRequest_UseByInfoPacketKind};
        const char* build = cdal_build_name();
        char missing[512] = "";
        uint64_t offset = 0;
        unsigned i;
        cdal_result result;
        if (!cdal_build_matched() || !rt_layout(build)) {
            snprintf(line, sizeof line, "REQUEST_TRACE_CONFIG enabled=0 requested=1 build=%s reason=unchecked_layout\n", build);
            write_record(line, (DWORD)strlen(line)); return;
        }
        result = cdal_require(needed, (uint32_t)(sizeof needed / sizeof *needed), missing, sizeof missing);
        for (i = 0; result == CDAL_OK && i < sizeof needed / sizeof *needed; ++i)
            if (!cdal_build_supports(needed[i], 0)) result = CDAL_E_ARGS;
        if (result == CDAL_OK) result = cdal_value(CDAL_ID_Actor_Key, &offset);
        if (result == CDAL_OK && offset > 0x10000) result = CDAL_E_ARGS;
        if (result == CDAL_OK) { rt_actor_key_offset = (uintptr_t)offset; result = rt_install(); }
        if (result != CDAL_OK) {
            snprintf(line, sizeof line, "REQUEST_TRACE_CONFIG enabled=0 requested=1 build=%s result=%d detail=%s\n",
                     build, (int)result, missing[0] ? missing : cdal_last_error());
            write_record(line, (DWORD)strlen(line));
            for (i = RT_EVENTS; i; --i) if (rt_handles[i - 1]) {
                cdal_result removed = cdal_unhook(rt_handles[i - 1]);
                if (removed == CDAL_OK) rt_handles[i - 1] = 0;
                else {
                    snprintf(line, sizeof line, "REQUEST_TRACE_ERROR reason=unhook_failed result=%d\n", (int)removed);
                    write_record(line, (DWORD)strlen(line));
                }
            }
            return;
        }
        AcquireSRWLockExclusive(&log_lock);
        snprintf(line, sizeof line, "REQUEST_TRACE_CONFIG enabled=1 build=%s hooks=7 ids=415,335,340,347,348,10,126"
                 " lines_per_second=14 per_event_second=2 summary_ms=10000 threads=32"
                 " layout_ids=768,769,767,770,771 kinds=0x%X,0x%X,0x%X,0x%X,0x%X ordinary_mutator=no_id\n",
                 build, rt_kinds[0], rt_kinds[1], rt_kinds[2], rt_kinds[3], rt_kinds[4]);
        write_record(line, (DWORD)strlen(line));
        InterlockedExchange(&rt_enabled, 1);
        ReleaseSRWLockExclusive(&log_lock);
    }
#else
    snprintf(line, sizeof line, "REQUEST_TRACE_CONFIG enabled=0 requested=1 reason=hooks_not_built\n");
    write_record(line, (DWORD)strlen(line));
#endif
}
#endif
