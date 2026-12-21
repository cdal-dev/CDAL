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
uint64_t generation = 0;
char message[160] = "Waiting for DLL A";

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
    image.handle = LoadLibraryExW(file.name, nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
    if (!image.handle) return GetLastError();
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
    switch (phase.load(std::memory_order_acquire)) {
    case Phase::prepared:
        if (job.release_failed) return stop(job.error);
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
        job = {};
        job.image.slot = active.slot == 'A' ? 'B' : 'A';
        std::snprintf(message, sizeof(message), "Loading DLL %c...", job.image.slot);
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

bool invoke(const Image& image, void* data, bsx_reload_detail::Dispatch dispatch, bool trial) {
    if (!image.update) return false;
    try {
        if (dispatch) return dispatch(image.update, data, trial, image.slot, generation + trial) == 1;
        return image.update(data) == 1;
    } catch (...) {
        return false;
    }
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
    if (!active.hook) return 0;
    auto copy = *packet;
    try {
        if (active.hook(&copy) != 1) return 0;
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
    if (phase.load(std::memory_order_acquire) != Phase::trial) return invoke(active, data, dispatch, false);

    // A caller-thread decision may still be executing the old image. Defer
    // the trial by one FRAME instead of blocking either thread. Once the
    // exclusive lock is released, no new reader can enter a retired image.
    if (!TryAcquireSRWLockExclusive(&readers)) return invoke(active, data, dispatch, false);
    const bool accepted = invoke(job.image, data, dispatch, true);
    if (accepted) {
        auto old = active;
        active = job.image;
        job.image = old;
        ++generation;
    }
    ReleaseSRWLockExclusive(&readers);
    if (accepted) {
        report(BSX_LOG_INFO, "DLL %c active.", active.slot);
    } else {
        job.declined = true;
        report(BSX_LOG_WARN, "DLL %c declined update. %s", job.image.slot,
               active.handle ? "Previous DLL kept." : "No active DLL.");
    }
    job.image.update = nullptr;
    job.image.hook = nullptr;
    if (job.image.handle) submit(Phase::retiring);
    else phase.store(Phase::idle, std::memory_order_release);
    return accepted || invoke(active, data, dispatch, false);
}
