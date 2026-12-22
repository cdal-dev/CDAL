/* Exact tracer source with fake IDs and real CDAL hooks on synthetic functions.
 * SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0 */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <cdal/hooks.h>
#include <cdal/ids.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static ULONGLONG WINAPI fixture_clock(void);
static const char* fixture_build(void);
static int fixture_matched(void);
static int fixture_supports(uint32_t, int);
static uintptr_t fixture_address(uint32_t);
static cdal_result fixture_require(const uint32_t*, uint32_t, char*, size_t);
static cdal_result fixture_value(uint32_t, uint64_t*);
static cdal_result fixture_install(uint32_t, void*, void**, const cdal_hook_options*, cdal_hook_handle*);
#define GetTickCount64 fixture_clock
#define cdal_build_name fixture_build
#define cdal_build_matched fixture_matched
#define cdal_build_supports fixture_supports
#define cdal_address fixture_address
#define cdal_require fixture_require
#define cdal_value fixture_value
#define cdal_hook_function_id fixture_install
#include "bsx_selftest.c"
#undef GetTickCount64
#undef cdal_build_name
#undef cdal_build_matched
#undef cdal_build_supports
#undef cdal_address
#undef cdal_require
#undef cdal_value
#undef cdal_hook_function_id

#define CHECK(expr) do { if (!(expr)) { fprintf(stderr, "line %d: %s\n", __LINE__, #expr); return 1; } } while (0)
static volatile LONG64 now_ms;
static const char* build_name = "1.0.0.3460";
static int stored = 1;
static int matched = 1, require_fail, install_fail = -1, required_calls, install_calls;
static volatile LONG native_calls[RT_EVENTS];
__declspec(thread) static uint64_t native_args[RT_EVENTS][11];
static int nested, mutate_packet, native_fault;
static unsigned char packet[43], actor[0x80], context[0x40], descriptor[0x40];
static int32_t native_status;
static uint64_t result_word;
static DWORD observed_error;

static ULONGLONG WINAPI fixture_clock(void) { return (ULONGLONG)InterlockedCompareExchange64(&now_ms, 0, 0); }
static const char* fixture_build(void) { return build_name; }
static int fixture_matched(void) { return matched; }
static int fixture_supports(uint32_t id, int checked) { (void)id; (void)checked; return matched && stored; }
static uintptr_t fixture_address(uint32_t id) {
    static unsigned char descriptors[2][16];
    int old = !strcmp(build_name,"1.0.0.2976");
    uint16_t a = old ? 0xA8F : 0x916, b = old ? 0xAD8 : 0x847;
    memcpy(descriptors[0]+12,&a,2); memcpy(descriptors[1]+12,&b,2);
    if (id == CDAL_ID_TrocTrVaryStatCheatReq_Descriptor) return (uintptr_t)descriptors[0];
    if (id == CDAL_ID_TrocTrUseItemReserveSlotReq_Descriptor) return (uintptr_t)descriptors[1];
    return 0;
}
static cdal_result fixture_require(const uint32_t* ids, uint32_t count, char* missing, size_t size) {
    ++required_calls;
    if (count != 13 || ids[0] != CDAL_ID_ClientRequest_SendVaryStatByAccInput || ids[7] != CDAL_ID_Actor_Key || require_fail) {
        snprintf(missing, size, "fixture missing ID"); return CDAL_E_UNRESOLVED;
    }
    return CDAL_OK;
}
static cdal_result fixture_value(uint32_t id, uint64_t* out) {
    int old = !strcmp(build_name,"1.0.0.2976");
    if (id == CDAL_ID_Actor_Key) *out = 0x60;
    else if (id == CDAL_ID_ClientRequest_StatInputPacketKind) *out = old ? 0x885 : 0xA05;
    else if (id == CDAL_ID_ClientRequest_UseItemPacketKind) *out = old ? 0xB27 : 0xBF4;
    else if (id == CDAL_ID_ClientRequest_UseByInfoPacketKind) *out = old ? 0x8DD : 0x9FF;
    else return CDAL_E_UNKNOWN_ID;
    return CDAL_OK;
}
static void note(unsigned event, const uint64_t* args, size_t count) {
    memcpy(native_args[event], args, count * sizeof *args);
    InterlockedIncrement(&native_calls[event]);
    observed_error = GetLastError();
    SetLastError(4321);
}
__declspec(noinline) static uint64_t fake_send(uint64_t a, uint64_t b, uint64_t c, uint64_t d, uint64_t e, uint64_t f, uint64_t g, uint64_t h) {
    const uint64_t args[] = {a,b,c,d,e,f,g,h};
    note(RT_SEND335, args, 8);
    if (mutate_packet) ((unsigned char*)(uintptr_t)d)[9] = 0xEE;
    if (b) *(int32_t*)(uintptr_t)b = -71;
    return b;
}
__declspec(noinline) static void fake_builder(uint64_t a, uint64_t b, uint64_t c, uint64_t d, uint64_t e) {
    const uint64_t args[] = {a,b,c,d,e};
    note(RT_BUILD415, args, 5);
    if (nested) {
        rt_send_fn volatile call = fake_send;
        call(a, (uintptr_t)&native_status, 4, (uintptr_t)packet, 21, 0, 0x10, 0);
    }
}
__declspec(noinline) static uint64_t fake_dispatch(uint64_t a, uint64_t b, uint64_t c, uint64_t d, uint64_t e, uint64_t f) {
    const uint64_t args[] = {a,b,c,d,e,f};
    note(RT_DISPATCH340, args, 6);
    if (b) *(int32_t*)(uintptr_t)b = -72;
    return b;
}
__declspec(noinline) static uint64_t fake_cheat(uint64_t a, uint64_t b, uint64_t c) {
    const uint64_t args[] = {a,b,c};
    note(RT_CHEAT347, args, 3);
    if (b) *(int32_t*)(uintptr_t)b = -73;
    return b;
}
__declspec(noinline) static uint64_t fake_input(uint64_t a, uint64_t b, uint64_t c) {
    const uint64_t args[] = {a,b,c};
    note(RT_INPUT348, args, 3);
    if (b) *(int32_t*)(uintptr_t)b = -74;
    return b;
}
__declspec(noinline) static uint64_t fake_stat(uint64_t a, uint64_t b, uint64_t c, uint64_t d, uint64_t e, uint64_t f,
                                            uint64_t g, uint64_t h, uint64_t i, uint64_t j, uint64_t k) {
    const uint64_t args[] = {a,b,c,d,e,f,g,h,i,j,k};
    note(RT_STAT10, args, 11);
    if (native_fault) RaiseException(0xE0424242, 0, 0, NULL);
    if (k) *(uint64_t*)(uintptr_t)k = 0x123456789ABCDEF0;
    return 0xFEDCBA9876543211;
}
__declspec(noinline) static uint64_t fake_use(uint64_t a, uint64_t b, uint64_t c, uint64_t d, uint64_t e, uint64_t f, uint64_t g, uint64_t h) {
    const uint64_t args[] = {a,b,c,d,e,f,g,h};
    note(RT_USE126, args, 8);
    if (b) *(int32_t*)(uintptr_t)b = -75;
    return b;
}
static cdal_result fixture_install(uint32_t id, void* detour, void** original, const cdal_hook_options* owner, cdal_hook_handle* out) {
    uintptr_t target = 0;
    int index = install_calls++;
    if (owner->priority || strcmp(owner->owner, PLUGIN_NAME)) return CDAL_E_ARGS;
    if (index == install_fail) return CDAL_E_ARGS;
    switch (id) {
    case CDAL_ID_ClientRequest_SendVaryStatByAccInput: target = (uintptr_t)fake_builder; break;
    case CDAL_ID_ClientRequest_SendPacket: target = (uintptr_t)fake_send; break;
    case CDAL_ID_ServerRequest_DispatchPacket: target = (uintptr_t)fake_dispatch; break;
    case CDAL_ID_TrocTrVaryStatCheatReq_Receive: target = (uintptr_t)fake_cheat; break;
    case CDAL_ID_TrocTrVaryStatByAccInputReq_Receive: target = (uintptr_t)fake_input; break;
    case CDAL_ID_StatusComponent_ApplyStatDelta: target = (uintptr_t)fake_stat; break;
    case CDAL_ID_UsableItem_Use: target = (uintptr_t)fake_use; break;
    }
    return cdal_hook_function(target, detour, original, owner, out);
}
static void make_packet(uint16_t kind, uint16_t payload) {
    uint32_t key = 0xF1234567, stat = 90001;
    int64_t input = -1234567890123;
    uint16_t bytes = payload + 5;
    uintptr_t ptr = (uintptr_t)packet;
    memset(packet, 0, sizeof packet);
    memcpy(packet, &kind, 2); packet[2] = 37; memcpy(packet + 3, &payload, 2);
    memcpy(packet + 5, &key, 4); memcpy(packet + 9, &stat, 4); memcpy(packet + 13, &input, 8);
    memcpy(actor + 0x60, &key, 4);
    memcpy(context + 0x10, &bytes, 2); memcpy(context + 0x18, &ptr, sizeof ptr);
}
static int test_off_and_failures(const char* plugins, const char* ini) {
    const char* values[] = {NULL, "0", "yes", "2", "-1", "1junk"};
    unsigned i;
    uint32_t before = cdal_hook_count();
    for (i = 0; i < sizeof values / sizeof *values; ++i) {
        CHECK(WritePrivateProfileStringA("Selftest", "RequestTrace", values[i], ini));
        rt_start(plugins);
        CHECK(!rt_enabled && !install_calls && !required_calls && cdal_hook_count() == before);
    }
    CHECK(WritePrivateProfileStringA("Selftest", "RequestTrace", "1", ini));
    matched = 0; rt_start(plugins); CHECK(!install_calls && !required_calls);
    matched = 1; stored = 0; build_name = "future-data"; rt_start(plugins); CHECK(!install_calls && !required_calls); stored = 1;
    build_name = "future-data"; require_fail = 1; rt_start(plugins); CHECK(!rt_enabled && !install_calls);
    require_fail = 0;
    for (i = 0; i < RT_EVENTS; ++i) {
        unsigned j;
        install_calls = 0; install_fail = (int)i; rt_start(plugins);
        CHECK(!rt_enabled && install_calls == (int)i + 1 && cdal_hook_count() == before);
        for (j = 0; j < RT_EVENTS; ++j) CHECK(!rt_handles[j]);
    }
    install_calls = 0; install_fail = -1; rt_start(plugins);
    CHECK(rt_enabled && install_calls == RT_EVENTS && cdal_hook_count() == before + RT_EVENTS);
    return 0;
}
static int test_packets(void) {
    const char* builds[] = {"1.0.0.2976", "1.0.0.3392", "1.0.0.3424", "1.0.0.3446", "1.0.0.3460", "1.0.0.3462", "future-data"};
    unsigned b;
    for (b = 0; b < sizeof builds / sizeof builds[0]; ++b) {
        rt_call s = {0};
        int32_t amount = -1234;
        build_name = builds[b];
        CHECK(rt_layout(builds[b]));
        make_packet(rt_kinds[0], 16);
        CHECK(rt_packet(&s, (uintptr_t)packet, 21));
        CHECK(s.kinds == 1 && !s.unreadable && strstr(s.fields, "stat_key=90001 input=-1234567890123"));
        memset(&s, 0, sizeof s); make_packet(rt_kinds[1], 15);
        packet[13] = 14; memcpy(packet + 14, &amount, 4); packet[18] = 19; packet[19] = 10;
        CHECK(rt_packet(&s, (uintptr_t)packet, 20) && s.kinds == 2 && !s.unreadable);
        CHECK(strstr(s.fields, "operation=14 amount=-1234 mode_a=19 mode_b=10"));
        memset(&s, 0, sizeof s); make_packet(rt_kinds[2], 38);
        CHECK(rt_packet(&s, (uintptr_t)packet, 43) && s.kinds == 4 && !s.unreadable);
        CHECK(strstr(s.fields, "instance=0x") && strstr(s.fields, "flag_b=0"));
        memset(&s, 0, sizeof s); make_packet(rt_kinds[3], 0);
        CHECK(rt_packet(&s, (uintptr_t)packet, 5) && s.kinds == 8 && strstr(s.fields, "header_only"));
        memset(&s, 0, sizeof s); make_packet(rt_kinds[4], 0);
        CHECK(rt_packet(&s, (uintptr_t)packet, 5) && s.kinds == 16);
        memset(&s, 0, sizeof s); make_packet(0x1234, 0);
        CHECK(!rt_packet(&s, (uintptr_t)packet, 5));
        memset(&s, 0, sizeof s); make_packet(rt_kinds[0], 16);
        CHECK(rt_packet(&s, (uintptr_t)packet, 20) && s.unreadable && strstr(s.fields, "length_mismatch"));
    }
    {
        SYSTEM_INFO system;
        unsigned char* pages;
        DWORD old;
        rt_call s = {0};
        GetSystemInfo(&system);
        pages = VirtualAlloc(NULL, 2 * system.dwPageSize, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
        CHECK(pages && VirtualProtect(pages + system.dwPageSize, system.dwPageSize, PAGE_NOACCESS, &old));
        make_packet(rt_kinds[0], 16);
        memcpy(pages + system.dwPageSize - 5, packet, 5);
        CHECK(rt_packet(&s, (uintptr_t)(pages + system.dwPageSize - 5), 21) && s.unreadable);
        memset(&s, 0, sizeof s);
        CHECK(rt_packet(&s, 1, 21) && s.unreadable);
        CHECK(!rt_read(&old, UINTPTR_MAX - 1, 4, sizeof old));
        CHECK(VirtualFree(pages, 0, MEM_RELEASE));
    }
    return 0;
}
static int test_budget(void) {
    unsigned event, attempt, allowed = 0;
    for (event = 0; event < RT_EVENTS; ++event)
        for (attempt = 0; attempt < 50; ++attempt) allowed += rt_allow_locked(event, 1000);
    CHECK(allowed == RT_EVENTS * RT_PER_EVENT_SECOND);
    CHECK(!rt_allow_locked(RT_USE126, 1999));
    CHECK(rt_allow_locked(RT_USE126, 2000));
    CHECK(rt_lines[RT_USE126] == 1 && rt_lines[RT_STAT10] == 0);
    return 0;
}
static int test_forwarding(void) {
    uint64_t a[11] = {0x1111222233334444, (uintptr_t)&native_status, (uintptr_t)actor,
        0xAAAABBBBCCCC0003, 0xDDDDEEEEFFFF0004, 0xFEDCBA9876543210, 0xAABBCCDD0000FFFF,
        0x777788889999AAAA, 0x8899AABBCCDDEEFF, 0x99AABBCCDDEEFF00, (uintptr_t)&result_word};
    rt_builder_fn volatile builder = fake_builder;
    rt_send_fn volatile sender = fake_send;
    rt_dispatch_fn volatile dispatch = fake_dispatch;
    rt_receive_fn volatile cheat = fake_cheat, input = fake_input;
    rt_stat_fn volatile stat = fake_stat;
    rt_use_fn volatile use = fake_use;
    uint32_t key = 123, external = 90001;
    int64_t value = -9223372036854775807LL;
    ULONGLONG calls_before;
    unsigned i;
    main_tid = GetCurrentThreadId(); rt_frame_locked();
    SetLastError(1234);
    CHECK(use(a[0],a[1],a[2],a[3],a[4],a[5],a[6],a[7]) == a[1]);
    CHECK(!memcmp(native_args[RT_USE126], a, 8 * sizeof *a) && native_status == -75);
    CHECK(GetLastError() == 4321 && observed_error == 1234);
    CHECK(stat(a[0],a[1],a[2],a[3],a[4],a[5],a[6],a[7],a[8],a[9],a[10]) == 0xFEDCBA9876543211);
    CHECK(!memcmp(native_args[RT_STAT10], a, sizeof a) && result_word == 0x123456789ABCDEF0);
    make_packet(rt_kinds[0], 16);
    a[3] = (uintptr_t)packet; a[4] = 0x1234000000000015;
    mutate_packet = 1;
    CHECK(sender(a[0],a[1],a[2],a[3],a[4],a[5],a[6],a[7]) == a[1]);
    CHECK(!memcmp(native_args[RT_SEND335], a, 8 * sizeof *a) && native_status == -71);
    CHECK(packet[9] == 0xEE); /* Native changes forwarded; captured field must still be 90001. */
    mutate_packet = 0; make_packet(rt_kinds[0], 16);
    CHECK(dispatch(a[0],a[1],a[2],a[3],a[4],a[5]) == a[1]);
    CHECK(!memcmp(native_args[RT_DISPATCH340], a, 6 * sizeof *a) && native_status == -72);
    a[0] = (uintptr_t)descriptor; a[2] = (uintptr_t)context;
    CHECK(input(a[0],a[1],a[2]) == a[1] && native_status == -74);
    CHECK(!memcmp(native_args[RT_INPUT348], a, 3 * sizeof *a));
    make_packet(rt_kinds[1], 15); descriptor[0x1C] = 1;
    CHECK(cheat(a[0],a[1],a[2]) == a[1] && native_status == -73);
    CHECK(!memcmp(native_args[RT_CHEAT347], a, 3 * sizeof *a));
    make_packet(rt_kinds[0], 16);
    nested = 1;
    builder((uintptr_t)actor, a[5], (uintptr_t)&key, (uintptr_t)&external, (uintptr_t)&value);
    CHECK(native_args[RT_BUILD415][1] == a[5] && native_args[RT_BUILD415][4] == (uintptr_t)&value);
    CHECK(rt_parent == 0);
    nested = 0;
    calls_before = rt_calls;
    make_packet(0x1234, 0);
    sender(a[0],a[1],a[2],(uintptr_t)packet,5,a[5],a[6],0);
    CHECK(rt_calls == calls_before); /* Unrelated sender kind is forwarded but not counted/logged. */
    sender(a[0],0,a[2],1,5,a[5],a[6],0); /* Bad packet and result are guarded, native result unchanged. */
    CHECK(rt_calls == calls_before + 1);
    for (i = 0; i < 20; ++i) stat(1,2,3,4,5,6,7,8,9,10,0);
    CHECK(rt_lines[RT_STAT10] == RT_PER_EVENT_SECOND);
    CHECK(rt_threads[0].event[RT_STAT10].calls == 21 && rt_threads[0].event[RT_STAT10].logged == 2);
    now_ms = 1000;
    stat(1,2,3,4,5,6,7,8,9,10,0);
    CHECK(rt_lines[RT_STAT10] == 1);
    native_fault = 1;
    __try { stat(1,2,3,4,5,6,7,8,9,10,0); CHECK(0); }
    __except (GetExceptionCode() == 0xE0424242 ? EXCEPTION_EXECUTE_HANDLER : EXCEPTION_CONTINUE_SEARCH) { }
    native_fault = 0;
    CHECK(rt_parent == 0 && rt_threads[0].event[RT_STAT10].abnormal == 1);
    return 0;
}
static DWORD WINAPI worker(LPVOID unused) {
    int32_t status;
    rt_receive_fn volatile input = fake_input;
    (void)unused;
    input((uintptr_t)descriptor, (uintptr_t)&status, (uintptr_t)context);
    return rt_parent == 0 && status == -74 ? 0 : 1;
}
int main(int argc, char** argv) {
    char plugins[2048], ini[2048], log[2048], text[65536];
    FILE* file;
    HANDLE thread;
    DWORD exit_code;
    unsigned i;
    size_t size;
    CHECK(argc == 2);
    CreateDirectoryA(argv[1], NULL);
    snprintf(plugins, sizeof plugins, "%s/plugins", argv[1]); CreateDirectoryA(plugins, NULL);
    snprintf(ini, sizeof ini, "%s/bsx_selftest.dll.ini", plugins);
    snprintf(log, sizeof log, "%s/request-trace.log", argv[1]);
    logfile = CreateFileA(log, FILE_APPEND_DATA, FILE_SHARE_READ, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    CHECK(logfile != INVALID_HANDLE_VALUE);
    CHECK(test_off_and_failures(plugins, ini) == 0);
    CHECK(test_packets() == 0);
    CHECK(test_budget() == 0);
    CHECK(test_forwarding() == 0);
    make_packet(rt_kinds[0], 16);
    now_ms = 2000;
    thread = CreateThread(NULL, 0, worker, NULL, 0, NULL);
    CHECK(thread && WaitForSingleObject(thread, 10000) == WAIT_OBJECT_0);
    CHECK(GetExitCodeThread(thread, &exit_code) && exit_code == 0); CloseHandle(thread);
    CHECK(rt_threads[1].tid && rt_threads[1].tid != main_tid && rt_threads[1].event[RT_INPUT348].calls == 1);
    rt_summary_locked(9999); CHECK(!rt_last_summary);
    now_ms = 10000; rt_summary_locked(now_ms); CHECK(rt_last_summary == 10000);
    rt_summary_locked(19999); CHECK(rt_last_summary == 10000);
    now_ms = 20000; rt_summary_locked(now_ms); CHECK(rt_last_summary == 20000);
    /* Deterministic tracker overflow. */
    for (i = 0; i < RT_THREADS; ++i) rt_threads[i].tid = main_tid + i + 1;
    {
        rt_call s = {0};
        rt_begin(&s, RT_BUILD415); CHECK(s.thread == RT_THREADS);
        s.returned = 1; rt_end(&s, 0);
    }
    now_ms = 30000; rt_summary_locked(now_ms);
    InterlockedExchange(&rt_enabled, 0);
    for (i = 0; i < RT_EVENTS; ++i) CHECK(cdal_unhook(rt_handles[i]) == CDAL_OK);
    CHECK(cdal_hook_count() == 0);
    CloseHandle(logfile); logfile = INVALID_HANDLE_VALUE;
    CHECK(fopen_s(&file, log, "rb") == 0);
    size = fread(text, 1, sizeof text - 1, file); fclose(file); text[size] = 0;
    CHECK(size < sizeof text - 1);
    CHECK(strstr(text, "REQUEST_TRACE_CONFIG enabled=0") && strstr(text, "reason=unchecked_layout"));
    CHECK(strstr(text, "hooks=7 ids=415,335,340,347,348,10,126"));
    CHECK(strstr(text, "stat_key=90001 input=-1234567890123"));
    CHECK(strstr(text, "stack30=0xFEDCBA9876543210") && strstr(text, "return=0xFEDCBA9876543211 return_al=17"));
    CHECK(strstr(text, "return=abnormal") && strstr(text, " main=no "));
    CHECK(strstr(text, "REQUEST_TRACE_SUMMARY") && strstr(text, "tid=0 overflow=1"));
    CHECK(!write_errors);
    puts("request trace: opt-in/default-off, five layouts, seven real hooks, full argument/return preservation, nested calls and SEH propagation passed");
    puts("request trace: guarded copies, packet filter, per-event/global budget, ten-second per-thread counters and overflow passed");
    return 0;
}
