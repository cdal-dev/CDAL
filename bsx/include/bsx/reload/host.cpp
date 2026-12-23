// SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0
// Compiled into the resident plugin. Only a wrapped FRAME can borrow an
// update pointer. The worker never calls BSX or sees an author's model.
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <bsx/reload_hook.h>
#include "dispatch.hpp"
#include <algorithm>
#include <atomic>
#include <cstdio>
#include <cstring>
#include <cwchar>

namespace {
constexpr char owner[] = BSX_RELOAD_OWNER;
struct Schema {
    uint32_t revision, bytes, alignment;
    bool matches(uint32_t r, uint32_t n, uint32_t a) const {
        return revision == r && bytes == n && alignment == a;
    }
};
struct Image {
    HMODULE handle = nullptr;
    char slot = '-';
    int (*update)(void*) = nullptr;
    int (*hook)(bsx_reload_hook*) = nullptr;
};

const bsx_interface* bsx = nullptr;
Schema schema{};
bsx_event_fn callback = nullptr;
void* context = nullptr;
wchar_t folder[1024]{};

// One job at a time. Only the worker accesses job during loading/retiring.
// Release/acquire publishes its fields in both directions. No waiting on FRAME.
enum class Phase { idle, loading, prepared, trial, retiring, retired, stopped };
std::atomic<Phase> phase{Phase::idle};
struct Work {
    Image image{};
    DWORD error = ERROR_SUCCESS;
    bool release_failed = false;
    bool watch = false;
    bool absent = false;
    bool declined = false;
} job;
std::atomic<bool> requested{true};
std::atomic_flag frame_busy = ATOMIC_FLAG_INIT;
std::atomic<DWORD> caller{0};
bool updating = false;
Image active;
SRWLOCK readers = SRWLOCK_INIT;
thread_local bool in_hook = false;
// Recorded on whatever thread the hook decision ran, reported on FRAME.
std::atomic<DWORD> hook_fault{0};
std::atomic<void*> hook_fault_at{nullptr};
std::atomic<bool> hook_off{false};
// FRAME only: a first DLL that declines, perhaps because the world isn't ready, gets more chances.
struct {
    char slot = '-';
    DWORD delay = 0;
    ULONGLONG at = 0;
} retry;
uint64_t generation = 0;
char message[160] = "Waiting for DLL A";

struct Fault {
    DWORD code = 0;
    void* at = nullptr;
};
// The logic DLL is code that was just edited. A crash in it is caught here, before it can leave
// this helper's locks taken; what it already changed outside its own copy stays changed.
#if defined(_MSC_VER) || defined(__clang__)
int caught(EXCEPTION_POINTERS* info, Fault* fault) {
    switch (info->ExceptionRecord->ExceptionCode) {
    case EXCEPTION_ACCESS_VIOLATION:
    case EXCEPTION_IN_PAGE_ERROR:
    case EXCEPTION_ILLEGAL_INSTRUCTION:
    case EXCEPTION_PRIV_INSTRUCTION:
    case EXCEPTION_INT_DIVIDE_BY_ZERO:
    case EXCEPTION_INT_OVERFLOW:
    case EXCEPTION_FLT_DIVIDE_BY_ZERO:
    case EXCEPTION_FLT_INVALID_OPERATION:
    case EXCEPTION_FLT_OVERFLOW:
        fault->code = info->ExceptionRecord->ExceptionCode;
        fault->at = info->ExceptionRecord->ExceptionAddress;
        return EXCEPTION_EXECUTE_HANDLER;
    default: // C++ exceptions reach catch; a debugger's or a fatal one reaches Windows
        return EXCEPTION_CONTINUE_SEARCH;
    }
}
int call_update(int (*update)(void*), void* data, bsx_reload_detail::Dispatch dispatch, bool trial,
                char slot, uint64_t next, Fault* fault) {
    __try {
        return dispatch ? dispatch(update, data, trial, slot, next) : update(data);
    } __except (caught(GetExceptionInformation(), fault)) {
        return 0;
    }
}
int call_hook(int (*hook)(bsx_reload_hook*), bsx_reload_hook* packet, Fault* fault) {
    __try {
        return hook(packet);
    } __except (caught(GetExceptionInformation(), fault)) {
        return 0;
    }
}
#else // GCC has no __try: C++ exceptions only
int call_update(int (*update)(void*), void* data, bsx_reload_detail::Dispatch dispatch, bool trial,
                char slot, uint64_t next, Fault*) {
    return dispatch ? dispatch(update, data, trial, slot, next) : update(data);
}
int call_hook(int (*hook)(bsx_reload_hook*), bsx_reload_hook* packet, Fault*) { return hook(packet); }
#endif

bool configure(const char* root) {
    wchar_t input[1024]{}, full[1024]{};
    if (!root || !*root || !MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, root, -1, input, 1024))
        return false;
    DWORD length = GetFullPathNameW(input, 1024, full, nullptr);
    if (!length || length >= 1024 - sizeof(owner)) return false;
    return std::swprintf(folder, 1024, L"%ls\\%hs", full, owner) > 0;
}

struct Path {
    wchar_t name[1152]{};
    explicit Path(char slot) {
        std::swprintf(name, 1152, L"%ls\\%hs.%lc.dll", folder, owner, static_cast<wint_t>(slot));
    }
};

DWORD check_path(const wchar_t* name, bool directory) {
    auto flags = GetFileAttributesW(name);
    if (flags == INVALID_FILE_ATTRIBUTES) return GetLastError();
    if (flags & FILE_ATTRIBUTE_REPARSE_POINT) return ERROR_ACCESS_DENIED;
    if (((flags & FILE_ATTRIBUTE_DIRECTORY) != 0) != directory) return ERROR_INVALID_NAME;
    return ERROR_SUCCESS;
}

DWORD release(Image image) {
    if (!FreeLibrary(image.handle)) return GetLastError();
    // Never decrement an external reference. An ambiguous release disables swaps.
    return GetModuleHandleW(Path(image.slot).name) ? ERROR_BUSY : ERROR_SUCCESS;
}

DWORD inspect(Image& image) {
    using Query = const bsx_reload_api_v1* (*)();
    auto query = reinterpret_cast<Query>(
        reinterpret_cast<void (*)()>(GetProcAddress(image.handle, "bsx_reload_query_v1")));
    if (!query) return ERROR_PROC_NOT_FOUND;
    const auto* api = query();
    if (!api || api->size < sizeof(*api) || api->version != 1 || !api->update ||
        std::strncmp(api->owner, owner, sizeof(api->owner)) != 0 ||
        !schema.matches(api->revision, api->bytes, api->alignment)) return ERROR_REVISION_MISMATCH;
    image.update = api->update;
    image.hook = reinterpret_cast<decltype(image.hook)>(
        reinterpret_cast<void (*)()>(GetProcAddress(image.handle, "bsx_reload_hook_v1")));
    return ERROR_SUCCESS;
}

DWORD prepare() {
    auto& image = job.image;
    Path file(image.slot);
    if (auto err = check_path(folder, true)) return err;
#ifdef BSX_RELOAD_WATCH
    if (job.watch) {
        wchar_t next[1152]{};
        std::swprintf(next, 1152, L"%ls\\%hs.next.dll", folder, owner);
        auto err = check_path(next, false);
        if (err == ERROR_FILE_NOT_FOUND) {
            job.absent = true;
            return ERROR_SUCCESS;
        }
        if (err) return err;
        // Only the two private development slots are replaceable. The
        // installed A/B pair stays intact for recovery and the next launch.
        err = check_path(file.name, false);
        if (err && err != ERROR_FILE_NOT_FOUND) return err;
        if (GetModuleHandleW(file.name)) return ERROR_BUSY;
        if (!MoveFileExW(next, file.name, MOVEFILE_REPLACE_EXISTING)) return GetLastError();
    }
#endif
    if (auto err = check_path(file.name, false)) return err;
    if (GetModuleHandleW(file.name)) return ERROR_BUSY;
    // For a half-written DLL, Windows would show its own error box and hold this worker until someone clicks it.
    DWORD mode = 0;
    const BOOL quiet = SetThreadErrorMode(GetThreadErrorMode() | SEM_FAILCRITICALERRORS, &mode);
    image.handle = LoadLibraryExW(file.name, nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
    const DWORD load_error = GetLastError();
    if (quiet) SetThreadErrorMode(mode, nullptr);
    if (!image.handle) return load_error;
    DWORD error;
    try {
        error = inspect(image);
    } catch (...) {
        error = ERROR_INVALID_DATA;
    }
    // Leave the exception handler before unloading any exception machinery.
    if (error) {
        if (auto failure = release(image)) {
            job.release_failed = true;
            return failure;
        }
        image.handle = nullptr;
    }
    return error;
}

void CALLBACK worker(PTP_CALLBACK_INSTANCE, void*) noexcept {
    if (phase.load(std::memory_order_acquire) == Phase::loading) {
        job.error = prepare();
        phase.store(Phase::prepared, std::memory_order_release);
    } else {
        job.error = release(job.image);
        phase.store(Phase::retired, std::memory_order_release);
    }
}

template<class... Args>
void report(bsx_log_level level, const char* fmt, Args... args) {
    std::snprintf(message, sizeof(message), fmt, args...);
    char line[256];
    std::snprintf(line, sizeof(line), "reload %s #%llu [%c] %s", owner,
                  static_cast<unsigned long long>(generation), active.slot, message);
    bsx->log(bsx->self, level, line);
}

void report_crash(const char* what, char slot, HMODULE dll, const Fault& fault, const char* now) {
    HMODULE at = nullptr;
    GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                       static_cast<LPCWSTR>(fault.at), &at);
    const bool inside = at && at == dll;
    const auto address = reinterpret_cast<uintptr_t>(fault.at) - (inside ? reinterpret_cast<uintptr_t>(dll) : 0);
    report(BSX_LOG_ERROR, "%s in DLL %c crashed (0x%08lX at %s0x%llx). %s", what, slot, fault.code,
           inside ? "DLL+" : "", static_cast<unsigned long long>(address), now);
}

void stop(DWORD error) {
    phase.store(Phase::stopped, std::memory_order_release);
    report(BSX_LOG_ERROR, "DLL release uncertain (%lu). Restart to reload.", error);
}

void submit(Phase action) {
    phase.store(action, std::memory_order_release);
    if (TrySubmitThreadpoolCallback(worker, nullptr, nullptr)) return;
    auto error = GetLastError();
    if (action == Phase::retiring) {
        stop(error); // Keep the reference. Never run FreeLibrary on FRAME.
    } else {
        phase.store(Phase::idle, std::memory_order_release);
        report(BSX_LOG_WARN, "Cannot start loader (%lu).", error);
    }
}

const char* reason(DWORD error) {
    switch (error) {
    case ERROR_FILE_NOT_FOUND: case ERROR_PATH_NOT_FOUND: return "Missing file.";
    case ERROR_MOD_NOT_FOUND: return "Missing dependency.";
    case ERROR_PROC_NOT_FOUND: return "Missing reload export.";
    case ERROR_REVISION_MISMATCH: return "Check model, version and owner.";
    case ERROR_BAD_EXE_FORMAT: return "Invalid DLL.";
    case ERROR_BUSY: return "DLL already loaded.";
    default: return "Check files and access.";
    }
}

void pump() {
    if (const auto code = hook_fault.exchange(0))
        report_crash("The hook decision", active.slot, active.handle, {code, hook_fault_at.load()},
                     "It stays off until the next reload.");
    switch (phase.load(std::memory_order_acquire)) {
    case Phase::prepared:
        if (job.release_failed) return stop(job.error);
        if (!job.absent) {
            if (job.watch || job.error) retry = {}; // a new build, or nothing left to retry
        }
        if (job.error) {
            report(BSX_LOG_WARN, "DLL %c rejected (%lu). %s %s", job.image.slot, job.error,
                   reason(job.error), active.handle ? "Previous DLL kept." : "No active DLL.");
        } else if (!job.absent) {
            phase.store(Phase::trial, std::memory_order_release);
            return;
        }
        break;
    case Phase::retired:
        if (job.error) return stop(job.error);
        // Keep the rejection reason visible after retiring a failed trial.
        if (!job.declined)
            report(BSX_LOG_INFO, "DLL %c unloaded. Ready.", job.image.slot);
        break;
    case Phase::idle:
        break;
    default:
        return;
    }
    phase.store(Phase::idle, std::memory_order_release);
    if (requested.exchange(false)) {
        retry = {};
        job = {};
        job.image.slot = active.slot == 'A' ? 'B' : 'A';
        std::snprintf(message, sizeof(message), "Loading DLL %c...", job.image.slot);
        submit(Phase::loading);
    } else if (retry.at && GetTickCount64() >= retry.at) {
        retry.at = 0;
        job = {};
        job.image.slot = retry.slot;
        submit(Phase::loading);
    }
#ifdef BSX_RELOAD_WATCH
    else {
        static ULONGLONG next_check = 0;
        auto now = GetTickCount64();
        if (now < next_check) return;
        next_check = now + 500;
        job = {};
        job.watch = true;
        job.image.slot = active.slot == '1' ? '2' : '1';
        submit(Phase::loading);
    }
#endif
}

void frame(uint32_t event, const void* data, void*) {
    if (frame_busy.test_and_set(std::memory_order_acquire)) return;
    struct Exit {
        ~Exit() {
            caller.store(0);
            frame_busy.clear(std::memory_order_release);
        }
    } guard;
    pump();
    caller.store(GetCurrentThreadId());
    callback(event, data, context);
}

bool invoke(const Image& image, void* data, bsx_reload_detail::Dispatch dispatch, bool trial, Fault& fault) {
    if (!image.update) return false;
    try {
        return call_update(image.update, data, dispatch, trial, image.slot, generation + trial, &fault) == 1;
    } catch (...) {
        return false;
    }
}

// The accepted DLL. One that crashes isn't called again until a reload replaces it.
bool run_active(void* data, bsx_reload_detail::Dispatch dispatch) {
    Fault fault;
    const bool ok = invoke(active, data, dispatch, false, fault);
    if (fault.code) {
        active.update = nullptr;
        report_crash("The update", active.slot, active.handle, fault, "It stays off until the next reload.");
    }
    return ok;
}

// While no DLL is active, a declined one is loaded again after 0.5 s, 1 s, 2 s, up to every 30 s.
bool try_again_later(char slot) {
    if (active.handle) return false;
    if (retry.slot != slot) retry = {};
    const bool first = !retry.delay;
    retry.slot = slot;
    retry.delay = first ? 500 : (std::min)(retry.delay * 2, DWORD{30000});
    retry.at = GetTickCount64() + retry.delay;
    return !first;
}
} // namespace

bsx_result bsx_reload_subscribe_v1(const bsx_interface* api, bsx_event_fn fn, void* user,
                                   uint32_t revision, uint32_t bytes, uint32_t alignment) {
    if (bsx) return BSX_E_BUSY;
    if (!api || api->struct_size < sizeof(*api) || api->api_version < 3 || !api->subscribe ||
        !api->log || !fn || !revision || !bytes || bytes > 65536 || !alignment ||
        !configure(api->plugin_dir_utf8)) return BSX_E_ARGS;
    bsx = api;
    schema = {revision, bytes, alignment};
    callback = fn;
    context = user;
    const auto result = api->subscribe(api->self, BSX_EVENT_FRAME, frame, nullptr);
    if (result != BSX_OK) bsx = nullptr;
    return result;
}

void bsx_reload_request() { requested.store(true); }

int bsx_reload_hook_call(bsx_reload_hook* packet) {
    if (!packet || !packet->kind || in_hook || !TryAcquireSRWLockShared(&readers)) return 0;
    in_hook = true;
    struct Exit {
        ~Exit() { in_hook = false; ReleaseSRWLockShared(&readers); }
    } guard;
    if (!active.hook || hook_off.load()) return 0;
    auto copy = *packet;
    Fault fault;
    try {
        if (call_hook(active.hook, &copy, &fault) != 1) {
            if (fault.code && !hook_off.exchange(true)) {
                hook_fault_at.store(fault.at);
                hook_fault.store(fault.code); // the next FRAME reports it
            }
            return 0;
        }
    } catch (...) {
        return 0;
    }
    packet->result = copy.result;
    return 1;
}

bsx_reload_info bsx_reload_status() {
    if (caller.load() != GetCurrentThreadId()) return {0, '-', 0, 0, "Outside FRAME"};
    auto p = phase.load(std::memory_order_acquire);
    return {generation, active.slot, p != Phase::idle && p != Phase::stopped,
            p == Phase::stopped, message};
}

int bsx_reload_update_v1(void* data, uint32_t revision, uint32_t bytes, uint32_t alignment) {
    return bsx_reload_detail::run(data, revision, bytes, alignment, nullptr);
}

bool bsx_reload_detail::ready(uint32_t revision, uint32_t bytes, uint32_t alignment) {
    return caller.load() == GetCurrentThreadId() && !updating && schema.matches(revision, bytes, alignment);
}

int bsx_reload_detail::run(void* data, uint32_t revision, uint32_t bytes, uint32_t alignment,
                           Dispatch dispatch) {
    if (!data || !ready(revision, bytes, alignment)) return 0;
    updating = true;
    struct Exit { ~Exit() { updating = false; } } guard;
    if (phase.load(std::memory_order_acquire) != Phase::trial) return run_active(data, dispatch);

    // A caller-thread decision may still be executing the old image. Defer
    // the trial by one FRAME instead of blocking either thread. Once the
    // exclusive lock is released, no new reader can enter a retired image.
    if (!TryAcquireSRWLockExclusive(&readers)) return run_active(data, dispatch);
    Fault fault;
    const bool accepted = invoke(job.image, data, dispatch, true, fault);
    if (accepted) {
        auto old = active;
        active = job.image;
        job.image = old;
        ++generation;
        retry = {};
        hook_fault.store(0);
        hook_off.store(false);
    }
    ReleaseSRWLockExclusive(&readers);
    if (accepted) {
        report(BSX_LOG_INFO, "DLL %c active.", active.slot);
    } else {
        job.declined = true;
        const char* now = active.handle ? "Previous DLL kept." : "No active DLL.";
        if (fault.code) {
            report_crash("The first update", job.image.slot, job.image.handle, fault, now);
        } else if (!try_again_later(job.image.slot)) { // later tries that decline too stay quiet
            report(BSX_LOG_WARN, "DLL %c declined update. %s", job.image.slot,
                   active.handle ? now : "No active DLL. Trying again.");
        }
    }
    job.image.update = nullptr;
    job.image.hook = nullptr;
    if (job.image.handle) submit(Phase::retiring);
    else phase.store(Phase::idle, std::memory_order_release);
    return accepted || run_active(data, dispatch);
}
