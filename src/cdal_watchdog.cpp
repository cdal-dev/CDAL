// Hang notes: a watchdog thread in cdal.dll notices when the game's window stops answering
// Windows and writes CDAL/hang-<time>-<pid>.txt: where the stuck thread is, whether it waits or
// spins, the mods on its stack, the threads inside a mod's mid hook callback, every hook, the
// features that are off and the last lines of hooks.log. If the game answers again, the note says
// "recovered after N s". A file CDAL/hang-notes.off switches it off. Contracts:
// docs/agents/MAINTAINER_NOTES.md ("Hang watchdog").
// SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0
#define CDAL_BUILDING_DLL
#include "cdal/cdal.h"
#include "cdal/ids.hpp"
#ifdef CDAL_HAS_HOOKS
#include "cdal/hooks.h"
#endif
#include "runtime.hpp"

#if defined(_WIN32) && defined(_MSC_VER)
#include <psapi.h>

#include <algorithm>
#include <atomic>
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <vector>

namespace {

// Windows marks a window "not responding" after 5 s without taking messages (IsHungAppWindow).
// The note is written kTripMs after that, so 60 s after the window stopped answering. Measured on
// 1.0.0.3663 (PF-026 in docs/pitfalls/README.md): a normal start on a slow PC (the lab laptop) stalls
// the window about 30 s in, on every start, with the game's own thread busy and no mod on it; at 25 s
// that wrote a false note each time. Of 41 such stalls in the lab's runs, 38 lasted 26 to 39 s, two
// 44 and 46 s (30 mods at once), one 82 s (a set that never reached the world); the real hangs lasted
// minutes. 60 s is almost twice the usual stall, for PCs slower than the laptop: a note that comes
// late is better than one on every start. hang-notes.off still switches the notes off.
constexpr std::uint64_t kWindowsHungMs = 5000;
constexpr std::uint64_t kTripMsDefault = 55000;
constexpr std::uint64_t kFrameTripMsDefault = 60000;
constexpr std::uint64_t kTickMs = 1000;
constexpr std::uint64_t kSecondSampleMs = 250;
constexpr std::uint64_t kModuleRefreshMs = 10000;
constexpr int kMaxNotes = 3;  // per session
constexpr std::size_t kKeepNotes = 5;
constexpr int kTimelineInNote = 30;

std::uint64_t g_trip_ms = kTripMsDefault;
std::uint64_t g_frame_trip_ms = kFrameTripMsDefault;
std::atomic<std::uint64_t> g_frame_count{0};
std::atomic<DWORD> g_frame_tid{0};
bool g_frame_signal_on = false;
HANDLE g_tick = nullptr;  // never set: the watchdog waits on it instead of Sleep(), which mods hook

// ---------------------------------------------------------------------------
// Module table, refreshed only while the game answers. Once a hang is seen, names come from here
// only: GetModuleFileNameW takes the loader lock, which a deadlocked thread often holds.
// ---------------------------------------------------------------------------
struct ModRow {
    std::uintptr_t base, end;
    char name[64];
    bool system;  // in the Windows folder
    int hits;     // return addresses on the stuck thread's stack, this sample
    std::size_t first;  // offset of the nearest one, for "nearest first"
};
constexpr int kMods = 512;
ModRow g_mods[kMods];
int g_nmods = 0;
std::uintptr_t g_game_lo = 0, g_game_hi = 0;  // the process's main module: the game, or a test exe
wchar_t g_windows_dir[MAX_PATH];
std::size_t g_windows_dir_len = 0;

void refresh_modules() {
    static HMODULE mods[kMods];
    DWORD bytes = 0;
    const HANDLE self = ::GetCurrentProcess();
    if (!::K32EnumProcessModules(self, mods, sizeof mods, &bytes)) return;
    const int n = static_cast<int>((std::min)(static_cast<std::size_t>(bytes / sizeof(HMODULE)), static_cast<std::size_t>(kMods)));
    int out = 0;
    for (int i = 0; i < n; ++i) {
        MODULEINFO mi{};
        wchar_t path[MAX_PATH];
        if (!::K32GetModuleInformation(self, mods[i], &mi, sizeof mi)) continue;
        const DWORD len = ::K32GetModuleFileNameExW(self, mods[i], path, MAX_PATH);  // reads the PEB, no loader lock
        if (!len || len >= MAX_PATH) continue;
        ModRow& m = g_mods[out++];
        m.base = reinterpret_cast<std::uintptr_t>(mi.lpBaseOfDll);
        m.end = m.base + mi.SizeOfImage;
        m.system = g_windows_dir_len && len > g_windows_dir_len &&
                   (path[g_windows_dir_len] == L'\\' || path[g_windows_dir_len] == L'/') &&
                   _wcsnicmp(path, g_windows_dir, g_windows_dir_len) == 0;
        m.hits = 0;
        const wchar_t* file = path;
        for (const wchar_t* p = path; *p; ++p)
            if (*p == L'\\' || *p == L'/') file = p + 1;
        std::memset(m.name, 0, sizeof m.name);
        if (::WideCharToMultiByte(CP_UTF8, 0, file, -1, m.name, sizeof m.name - 1, nullptr, nullptr) <= 0) {
            std::size_t j = 0;
            for (; file[j] && j + 1 < sizeof m.name; ++j)
                m.name[j] = (file[j] >= 0x20 && file[j] < 0x7F) ? static_cast<char>(file[j]) : '?';
            m.name[j] = 0;
        }
        m.name[sizeof m.name - 1] = 0;
    }
    g_nmods = out;
}

ModRow* mod_at(std::uintptr_t a) {
    for (int i = 0; i < g_nmods; ++i)
        if (a >= g_mods[i].base && a < g_mods[i].end) return &g_mods[i];
    return nullptr;
}

bool is_game(const ModRow* m) { return m && m->base == g_game_lo; }

const char* name_of(void*, std::uintptr_t a, std::uintptr_t* base, bool* on_stack) {
    const ModRow* m = mod_at(a);
    if (!m) return nullptr;
    *base = m->base;
    *on_stack = m->hits > 0 && !m->system && !is_game(m);
    return is_game(m) ? "exe" : m->name;
}

template <class T>
bool read_self(std::uintptr_t addr, T& out) {
    SIZE_T got = 0;
    return ::ReadProcessMemory(::GetCurrentProcess(), reinterpret_cast<const void*>(addr), &out, sizeof(T), &got) &&
           got == sizeof(T);
}

// The start of the function that holds a, from its module's exception directory (.pdata), following
// indirect (bit-0) and chained unwind info to the primary function; 0 if there is none (code outside
// a module, unloaded module, or no entry). Uses ReadProcessMemory only: no loader lock, no heap.
std::uintptr_t function_start(std::uintptr_t a) {
    const ModRow* m = mod_at(a);
    if (!m || a < m->base || a >= m->end) return 0;
    const std::uint64_t mod_size = m->end - m->base;
    IMAGE_DOS_HEADER dos{};
    if (!read_self(m->base, dos) || dos.e_magic != IMAGE_DOS_SIGNATURE) return 0;
    if (dos.e_lfanew < 0) return 0;
    const auto lfanew = static_cast<std::uint64_t>(dos.e_lfanew);
    if (lfanew + sizeof(IMAGE_NT_HEADERS64) > mod_size) return 0;
    IMAGE_NT_HEADERS64 nt{};
    if (!read_self(m->base + lfanew, nt)) return 0;
    if (nt.Signature != IMAGE_NT_SIGNATURE || nt.OptionalHeader.Magic != IMAGE_NT_OPTIONAL_HDR64_MAGIC) return 0;
    if (nt.OptionalHeader.NumberOfRvaAndSizes <= IMAGE_DIRECTORY_ENTRY_EXCEPTION) return 0;
    const auto& dir = nt.OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_EXCEPTION];
    if (!dir.VirtualAddress || dir.Size < sizeof(RUNTIME_FUNCTION)) return 0;
    const std::uint64_t dir_va = dir.VirtualAddress;
    const std::uint64_t dir_size = dir.Size;
    if (dir_va > mod_size || dir_size > mod_size - dir_va) return 0;
    const std::size_t n = static_cast<std::size_t>(dir_size / sizeof(RUNTIME_FUNCTION));
    const auto rva = static_cast<DWORD>(a - m->base);
    std::size_t lo = 0, hi = n;
    while (lo < hi) {  // sorted by BeginAddress
        const std::size_t mid = lo + (hi - lo) / 2;
        RUNTIME_FUNCTION rf{};
        if (!read_self(m->base + dir_va + static_cast<std::uint64_t>(mid) * sizeof(RUNTIME_FUNCTION), rf)) return 0;
        if (rf.EndAddress <= rva) lo = mid + 1;
        else hi = mid;
    }
    if (lo == n) return 0;
    RUNTIME_FUNCTION f{};
    if (!read_self(m->base + dir_va + static_cast<std::uint64_t>(lo) * sizeof(RUNTIME_FUNCTION), f)) return 0;
    if (f.BeginAddress > rva) return 0;
    for (int hop = 0; hop < 8; ++hop) {  // indirect bit-0 entry or chained unwind info points to primary function
        if (f.UnwindData & 1u) {
            const std::uint64_t rf_at = f.UnwindData & ~1u;
            if (rf_at > mod_size || sizeof(RUNTIME_FUNCTION) > mod_size - rf_at) break;
            if (!read_self(m->base + rf_at, f)) break;
            continue;
        }
        const std::uint64_t uw = f.UnwindData;
        if (uw > mod_size || 4 > mod_size - uw) break;
        std::uint8_t info[4]{};
        if (!read_self(m->base + uw, info)) break;
        if (!((info[0] >> 3) & UNW_FLAG_CHAININFO)) break;
        const std::uint64_t codes = (static_cast<std::uint64_t>(info[2]) + 1u) & ~1u;
        const std::uint64_t at = uw + 4 + codes * 2;
        if (at > mod_size || sizeof(RUNTIME_FUNCTION) > mod_size - at) break;
        if (!read_self(m->base + at, f)) break;
    }
    if (f.BeginAddress >= mod_size) return 0;
    return m->base + f.BeginAddress;
}

// The functions with a return address on the stuck thread's stack (and the one it is in), by start.
constexpr int kStackFunctions = 1024;
std::uintptr_t g_stack_functions[kStackFunctions];
int g_nstack_functions = 0;

void add_stack_function(std::uintptr_t a) {
    const ModRow* m = mod_at(a);
    if (!m || m->system) return;
    const std::uintptr_t f = function_start(a);
    if (!f) return;
    for (int i = 0; i < g_nstack_functions; ++i)
        if (g_stack_functions[i] == f) return;
    if (g_nstack_functions < kStackFunctions) g_stack_functions[g_nstack_functions++] = f;
}

bool code_on_stack(void*, std::uintptr_t code) {
    const std::uintptr_t f = function_start(code);
    if (!f) return false;
    for (int i = 0; i < g_nstack_functions; ++i)
        if (g_stack_functions[i] == f) return true;
    return false;
}

void place(std::uintptr_t a, char* out, std::size_t n) {
    std::uintptr_t base = 0;
    bool on_stack = false;
    if (const char* m = name_of(nullptr, a, &base, &on_stack))
        _snprintf_s(out, n, _TRUNCATE, "%s+0x%llX", m, static_cast<unsigned long long>(a - base));
    else
        _snprintf_s(out, n, _TRUNCATE, "0x%llX (not in any module)", static_cast<unsigned long long>(a));
}

// ---------------------------------------------------------------------------
// The game's window: a visible top-level window of this process whose window procedure, or its
// class's, is in the main module. The class's counts because a mod that subclasses the game's
// window (an ImGui menu taking input) moves the window's own procedure into the mod. Another mod's
// window (Crimson FastLoad's cover) has neither in the game, so it is never picked.
// ---------------------------------------------------------------------------
struct FindWindow {
    DWORD pid;
    HWND hwnd;
};

BOOL CALLBACK find_window(HWND h, LPARAM p) {
    auto& f = *reinterpret_cast<FindWindow*>(p);
    DWORD pid = 0;
    ::GetWindowThreadProcessId(h, &pid);
    if (pid != f.pid || !::IsWindowVisible(h) || ::GetWindow(h, GW_OWNER)) return TRUE;
    const bool wide = ::IsWindowUnicode(h) != FALSE;
    const auto proc = static_cast<std::uintptr_t>(wide ? ::GetWindowLongPtrW(h, GWLP_WNDPROC) : ::GetWindowLongPtrA(h, GWLP_WNDPROC));
    const auto cls = static_cast<std::uintptr_t>(wide ? ::GetClassLongPtrW(h, GCLP_WNDPROC) : ::GetClassLongPtrA(h, GCLP_WNDPROC));
    auto in_game = [](std::uintptr_t a) { return a >= g_game_lo && a < g_game_hi; };
    if (!in_game(proc) && !in_game(cls)) return TRUE;
    f.hwnd = h;
    return FALSE;
}

HWND game_window() {
    FindWindow f{::GetCurrentProcessId(), nullptr};
    ::EnumWindows(&find_window, reinterpret_cast<LPARAM>(&f));
    return f.hwnd;
}

// ---------------------------------------------------------------------------
// Sampling. Between SuspendThread and ResumeThread: GetThreadContext and a copy of the stack into a
// static buffer, nothing else. The stuck thread may hold the heap, the loader lock, the hook mutex
// or the session's flag, so none of them is touched while it is paused.
// ---------------------------------------------------------------------------
struct ThreadBasicInfo {
    LONG exit_status;
    PVOID teb;
    struct {
        HANDLE process, thread;
    } client_id;
    ULONG_PTR affinity;
    LONG priority, base_priority;
};
using NtQueryInformationThreadFn = LONG(NTAPI*)(HANDLE, ULONG, PVOID, ULONG, PULONG);

constexpr std::size_t kStackCopy = 64 * 1024;
alignas(16) std::uint8_t g_stack[kStackCopy];
std::size_t g_stack_len = 0;
alignas(16) CONTEXT g_ctx_a;
alignas(16) CONTEXT g_ctx_b;

// The thread's stack range, read from its TEB (before it is paused).
bool stack_range(HANDLE h, std::uintptr_t& lo, std::uintptr_t& hi) {
    static const auto query = reinterpret_cast<NtQueryInformationThreadFn>(reinterpret_cast<void (*)()>(
        ::GetProcAddress(::GetModuleHandleW(L"ntdll.dll"), "NtQueryInformationThread")));
    ThreadBasicInfo tbi{};
    if (!query || query(h, 0 /* ThreadBasicInformation */, &tbi, sizeof tbi, nullptr) < 0 || !tbi.teb) return false;
    NT_TIB tib{};
    SIZE_T got = 0;
    if (!::ReadProcessMemory(::GetCurrentProcess(), tbi.teb, &tib, sizeof tib, &got) || got != sizeof tib) return false;
    lo = reinterpret_cast<std::uintptr_t>(tib.StackLimit);
    hi = reinterpret_cast<std::uintptr_t>(tib.StackBase);
    return hi > lo;
}

// Pauses the thread, reads its registers (and its stack if copy), resumes it. Holds the hook mutex
// meanwhile, taken without waiting, so CDAL never pauses a thread during a hook change: busy means
// try again on the next tick.
bool sample(DWORD tid, CONTEXT& ctx, bool copy) {
    HANDLE h = ::OpenThread(THREAD_SUSPEND_RESUME | THREAD_GET_CONTEXT | THREAD_QUERY_INFORMATION, FALSE, tid);
    if (!h) return false;
    std::uintptr_t lo = 0, hi = 0;
    const bool have_range = !copy || stack_range(h, lo, hi);
#ifdef CDAL_HAS_HOOKS
    if (!cdal_runtime_hooks_try_lock()) {
        ::CloseHandle(h);
        return false;
    }
#endif
    bool ok = false;
    if (have_range && ::SuspendThread(h) != static_cast<DWORD>(-1)) {
        ctx.ContextFlags = CONTEXT_CONTROL | CONTEXT_INTEGER;
        ok = ::GetThreadContext(h, &ctx) != FALSE;
        if (ok && copy) {
            g_stack_len = 0;
            std::uintptr_t from = static_cast<std::uintptr_t>(ctx.Rsp) & ~std::uintptr_t{7};
            if (from < lo || from >= hi) from = lo;
            const std::uintptr_t to = (std::min)(hi, from + kStackCopy);
            while (from < to) {  // page by page: stop at the first page that can't be read
                const std::uintptr_t page_end = (std::min)(to, (from | 0xFFF) + 1);
                SIZE_T got = 0;
                if (!::ReadProcessMemory(::GetCurrentProcess(), reinterpret_cast<const void*>(from), g_stack + g_stack_len,
                                         page_end - from, &got) || !got)
                    break;
                g_stack_len += got;
                from += got;
            }
        }
        ::ResumeThread(h);
    }
#ifdef CDAL_HAS_HOOKS
    cdal_runtime_hooks_unlock();
#endif
    ::CloseHandle(h);
    return ok;
}

// ---------------------------------------------------------------------------
// The note: heap-free, written after the thread runs again.
// ---------------------------------------------------------------------------
class Note {
public:
    explicit Note(HANDLE h) : h_(h) {}
    void line(const char* fmt, ...) {
        char buf[1024];
        va_list ap;
        va_start(ap, fmt);
        int n = _vsnprintf_s(buf, sizeof buf - 2, _TRUNCATE, fmt, ap);
        va_end(ap);
        if (n < 0) n = static_cast<int>(std::strlen(buf));
        buf[n++] = '\r';
        buf[n++] = '\n';
        DWORD done = 0;
        ::WriteFile(h_, buf, static_cast<DWORD>(n), &done, nullptr);
    }

private:
    HANDLE h_;
};

void emit_indented(void* ctx, const char* l) { static_cast<Note*>(ctx)->line("  %s", l); }

struct CallbackCtx {
    Note* note;
    DWORD stuck;
};

void emit_callback(void* ctx, unsigned long tid, const char* owner, std::uintptr_t site) {
    auto& c = *static_cast<CallbackCtx*>(ctx);
    char at[160];
    place(site, at, sizeof at);
    c.note->line("  thread %lu: inside %s's mid hook callback at %s%s", tid, owner, at,
                 tid == c.stuck ? "  << the stuck thread" : "");
}

wchar_t g_note_path[MAX_PATH + 64];
char g_note_name[64];
int g_notes = 0;

bool write_note(std::uint64_t stuck_ms, DWORD tid, bool waiting, bool second_sample, bool frame_hang,
                std::uint64_t frame_num, bool same_as_window_tid) {
    const wchar_t* dir = cdal_session_dir();
    if (!*dir) return false;
    SYSTEMTIME t;
    ::GetLocalTime(&t);
    _snprintf_s(g_note_name, _countof(g_note_name), _TRUNCATE, "hang-%04u%02u%02u-%02u%02u%02u-%lu.txt", t.wYear,
                t.wMonth, t.wDay, t.wHour, t.wMinute, t.wSecond, ::GetCurrentProcessId());
    _snwprintf_s(g_note_path, _countof(g_note_path), _TRUNCATE, L"%ls\\hang-%04u%02u%02u-%02u%02u%02u-%lu.txt", dir,
                 t.wYear, t.wMonth, t.wDay, t.wHour, t.wMinute, t.wSecond, ::GetCurrentProcessId());
    HANDLE h = ::CreateFileW(g_note_path, GENERIC_WRITE, FILE_SHARE_READ, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) return false;
    Note f(h);
    const auto rip = static_cast<std::uintptr_t>(g_ctx_a.Rip);
    char at[160];
    place(rip, at, sizeof at);
    const ModRow* rip_mod = mod_at(rip);

    f.line("CDAL hang note");
    f.line("Written %04u-%02u-%02u %02u:%02u:%02u by cdal.dll %s on game build %s.", t.wYear, t.wMonth, t.wDay, t.wHour,
           t.wMinute, t.wSecond, CDAL_VERSION_STRING, cdal_session_build());
    f.line("It lists what CDAL knows: it can point at suspects, not prove who caused the hang. Attach it to bug reports.");
    f.line("");
    if (frame_hang) {
        f.line("Hang: Game::Update has not run for about %llu s while the game's window still answered Windows (frame %llu).",
               static_cast<unsigned long long>(stuck_ms / 1000), static_cast<unsigned long long>(frame_num));
        f.line("  stuck thread %lu (%s), %s", tid,
               same_as_window_tid ? "the window and Game::Update thread" : "the Game::Update thread",
               !second_sample ? "sampled once"
               : waiting      ? "waiting: at the same place 250 ms later (a deadlock or a call that never returns)"
                              : "spinning: somewhere else 250 ms later (an endless loop)");
    } else {
        f.line("Hang: the game's window has not answered Windows for about %llu s.",
               static_cast<unsigned long long>((stuck_ms + kWindowsHungMs) / 1000));
        f.line("  stuck thread %lu (the window's thread), %s", tid,
               !second_sample ? "sampled once"
               : waiting      ? "waiting: at the same place 250 ms later (a deadlock or a call that never returns)"
                              : "spinning: somewhere else 250 ms later (an endless loop)");
    }
    f.line("  at %s", at);
    f.line("  in: %s", !rip_mod             ? "memory outside every module (often a hook trampoline or JIT code)"
                       : is_game(rip_mod)   ? "the game"
                       : rip_mod->system    ? "Windows (usually a wait: look at the mods below)"
                                            : rip_mod->name);
    if (second_sample && !waiting) {
        char at2[160];
        place(static_cast<std::uintptr_t>(g_ctx_b.Rip), at2, sizeof at2);
        f.line("  and 250 ms later at %s", at2);
    }

    f.line("");
    f.line("Mods and other DLLs on the stuck thread's stack (nearest first, game and Windows left out):");
    int shown = 0;
    if (rip_mod && !rip_mod->system && !is_game(rip_mod)) {
        f.line("  %s (stuck here, %d return address%s)", rip_mod->name, rip_mod->hits, rip_mod->hits == 1 ? "" : "es");
        ++shown;
    }
    // Nearest first, by each module's nearest return address; no sorting buffer, so no heap.
    for (std::size_t after = 0;;) {
        const ModRow* next = nullptr;
        for (int i = 0; i < g_nmods; ++i) {
            const ModRow& m = g_mods[i];
            if (!m.hits || m.system || is_game(&m) || &m == rip_mod || m.first < after) continue;
            if (!next || m.first < next->first) next = &m;
        }
        if (!next) break;
        f.line("  %s (%d return address%s)", next->name, next->hits, next->hits == 1 ? "" : "es");
        ++shown;
        after = next->first + 1;
    }
    if (!shown) f.line("  none");

    f.line("");
    f.line("Threads inside a mod's mid hook callback now (a deadlock usually involves a second thread):");
#ifdef CDAL_HAS_HOOKS
    CallbackCtx cc{&f, tid};
    if (!cdal_runtime_callbacks_running(&emit_callback, &cc)) f.line("  none");
#else
    f.line("  none");
#endif

    f.line("");
    f.line("Hooks and patches placed through CDAL ('<<' marks a hook whose own function is on the stuck thread's stack):");
#ifdef CDAL_HAS_HOOKS
    if (cdal_runtime_hooks_try_lock()) {
        if (!cdal_runtime_hooks_describe(&name_of, &code_on_stack, nullptr, &emit_indented, &f)) f.line("  none");
        cdal_runtime_hooks_unlock();
    } else {
        f.line("  (the hook list was busy: the stuck thread may hold it; see hooks.log)");
    }
#endif

    f.line("");
    f.line("Features that are off (reported by mods, or a require() that failed):");
    if (!cdal_session_features_off(&emit_indented, &f)) f.line("  none");

    struct DupCtx {
        Note* f;
        bool header = false;
    } dup_ctx{&f, false};
    cdal_session_duplicates(
        [](void* ctx, const char* l) {
            auto* c = static_cast<DupCtx*>(ctx);
            if (!c->header) {
                c->header = true;
                c->f->line("");
                c->f->line("Duplicate loaded modules (remove one copy so its hooks do not run twice):");
            }
            c->f->line("  %s", l);
        },
        &dup_ctx);

    f.line("");
    f.line("Last lines of hooks.log, oldest first:");
    if (!cdal_session_timeline(kTimelineInNote, &emit_indented, &f)) f.line("  none");
    ::FlushFileBuffers(h);
    ::CloseHandle(h);
    cdal_session_note_written(g_note_name, "hung");
    return true;
}

void note_recovered(std::uint64_t seconds, bool frame_hang) {
    HANDLE h = ::CreateFileW(g_note_path, FILE_APPEND_DATA, FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL,
                             nullptr);
    if (h != INVALID_HANDLE_VALUE) {
        Note f(h);
        f.line("");
        if (frame_hang) {
            f.line("recovered after %llu s: Game::Update is running again, so this was a long stall, not a freeze.",
                   static_cast<unsigned long long>(seconds));
        } else {
            f.line("recovered after %llu s: the window answers again, so this was a long stall, not a freeze.",
                   static_cast<unsigned long long>(seconds));
        }
        ::CloseHandle(h);
    }
    char line[160];
    if (frame_hang) {
        _snprintf_s(line, _countof(line), _TRUNCATE, "hang: Game::Update runs again after %llu s (%s)",
                    static_cast<unsigned long long>(seconds), g_note_name);
    } else {
        _snprintf_s(line, _countof(line), _TRUNCATE, "hang: the game answers again after %llu s (%s)",
                    static_cast<unsigned long long>(seconds), g_note_name);
    }
    cdal_session_log_heap_free(line);
    cdal_session_set_state("running");
}

// Stack scan: return addresses into modules, counted per module (the crash note's scanner).
void count_stack_hits() {
    for (int i = 0; i < g_nmods; ++i) {
        g_mods[i].hits = 0;
        g_mods[i].first = SIZE_MAX;
    }
    g_nstack_functions = 0;
    if (ModRow* m = mod_at(static_cast<std::uintptr_t>(g_ctx_a.Rip))) {
        ++m->hits;
        m->first = 0;
        add_stack_function(static_cast<std::uintptr_t>(g_ctx_a.Rip));
    }
    for (std::size_t off = 0; off + 8 <= g_stack_len; off += 8) {
        std::uintptr_t v;
        std::memcpy(&v, g_stack + off, 8);
        if (ModRow* m = mod_at(v)) {
            ++m->hits;
            if (m->first == SIZE_MAX) m->first = off + 8;
            add_stack_function(v);
        }
    }
}

#ifdef CDAL_HAS_HOOKS
// Lock-free, heap-free frame counter updated by CDAL's internal Game::Update mid hook.
void frame_update_cb(cdal_context*, void*) {
    g_frame_count.fetch_add(1, std::memory_order_relaxed);
    const DWORD tid = ::GetCurrentThreadId();
    if (g_frame_tid.load(std::memory_order_relaxed) != tid) g_frame_tid.store(tid, std::memory_order_relaxed);
}

void install_frame_signal(const std::filesystem::path& dir) {
    std::error_code ec;
    if (std::filesystem::exists(dir / L"frame-signal.off", ec)) {
        cdal_session_log(dir, "hang notes: frame signal off (frame-signal.off)");
        return;
    }
    wchar_t buf[64];
    const bool any_process =
        ::GetEnvironmentVariableW(L"CDAL_SESSION_ANY_PROCESS", buf, _countof(buf)) && buf[0] == L'1';
    if (any_process && ::GetEnvironmentVariableW(L"CDAL_FRAME_TRIP_MS", buf, _countof(buf)))
        g_frame_trip_ms = _wcstoui64(buf, nullptr, 10);  // tests only
    std::uintptr_t target = 0;
    std::uint32_t id = 0;
    if (any_process && ::GetEnvironmentVariableW(L"CDAL_FRAME_TARGET_ADDR", buf, _countof(buf))) {
        const auto addr = static_cast<std::uintptr_t>(_wcstoui64(buf, nullptr, 0));
        if (addr >= g_game_lo && addr < g_game_hi) target = addr;
    } else {
        // Release RuntimeLibrary before calling cdal_runtime_hook_mid_internal (lock order rule).
        if (const auto lib = cdal_runtime_library()) {
            if (lib->build_supports(cdal::ids::Game::Update, false)) {
                const auto rec = lib->lookup(cdal::ids::Game::Update);
                if (rec.ok && rec.kind == cdal::Kind::Function && rec.name == "Game::Update") {
                    const auto cand = reinterpret_cast<std::uintptr_t>(lib->image().base()) +
                                      static_cast<std::uintptr_t>(rec.value);
                    if (cand >= g_game_lo && cand < g_game_hi) {
                        target = cand;
                        id = cdal::ids::Game::Update;
                    }
                }
            }
        }
    }
    if (!target) {
        cdal_session_log(dir, "hang notes: frame signal off (Game::Update has no stored address for this build)");
        return;
    }
    if (!cdal_runtime_hook_mid_internal(target, id, "Game::Update", &frame_update_cb, nullptr)) {
        cdal_session_log(dir, "hang notes: frame signal off (could not hook Game::Update)");
        return;
    }
    g_frame_signal_on = true;
    cdal_session_log(dir, "hang notes: frame signal on (Game::Update, " +
                              std::to_string(g_frame_trip_ms / 1000) +
                              " s; create frame-signal.off here to switch off)");
}
#endif

DWORD WINAPI watchdog(void*) {
    HWND window = nullptr;
    DWORD window_tid = 0;
    std::uint64_t last_tick = ::GetTickCount64();
    std::uint64_t modules_at = 0;
    std::uint64_t hung_since = 0;  // 0: the window answers
    bool noted = false;
    bool said_no_window = false;
    int window_tries = 0;
    std::uint64_t last_frames = 0;
    std::uint64_t frame_stalled_since = 0;
    bool frame_noted = false;
    for (;;) {
        ::WaitForSingleObject(g_tick, static_cast<DWORD>(kTickMs));
        const std::uint64_t now = ::GetTickCount64();
        const bool gap = now - last_tick > 5 * kTickMs;  // the PC slept, or this thread was starved: start over
        last_tick = now;
        if (!window || !::IsWindow(window)) {
            window = game_window();
            window_tid = window ? ::GetWindowThreadProcessId(window, nullptr) : 0;
            hung_since = 0;
            if (window) {  // which one, so a run on a new game build shows the right window was picked
                char cls[64] = "", line[200];
                ::GetClassNameA(window, cls, sizeof cls);
                const auto proc = static_cast<std::uintptr_t>(::GetWindowLongPtrW(window, GWLP_WNDPROC));
                _snprintf_s(line, _countof(line), _TRUNCATE, "hang notes: watching the game's window (class %s, thread %lu%s)",
                            cls, window_tid, proc >= g_game_lo && proc < g_game_hi ? "" : ", subclassed by a mod");
                cdal_session_log_heap_free(line);
            }
            if (!window && ++window_tries == 120 && !said_no_window) {
                said_no_window = true;
                cdal_session_log_heap_free("hang notes: no window of the game's own after 2 minutes; still looking");
            }
            if (!window && !g_frame_signal_on) continue;
        }
        const bool hung = window && ::IsHungAppWindow(window) != FALSE && !::IsDebuggerPresent();
        if (!hung || gap) {
            if (hung_since && !hung) {
                const std::uint64_t seconds = (now - hung_since + kWindowsHungMs) / 1000;
                cdal_session_window_stall(static_cast<std::uint32_t>(seconds));
                if (noted) {
                    note_recovered(seconds, false);
                } else if (!gap) {
                    char line[160];
                    _snprintf_s(line, _countof(line), _TRUNCATE,
                                "hang: the game's window did not answer for about %llu s, then did (no note under %llu s)",
                                static_cast<unsigned long long>(seconds),
                                static_cast<unsigned long long>((g_trip_ms + kWindowsHungMs) / 1000));
                    cdal_session_log_heap_free(line);
                }
            }
            hung_since = 0;
            noted = false;

            if (g_frame_signal_on && !::IsDebuggerPresent()) {
                const std::uint64_t frames = g_frame_count.load(std::memory_order_acquire);
                if (frames > 0) {
                    if (last_frames == 0) {
                        last_frames = frames;
                        frame_stalled_since = 0;
                        frame_noted = false;
                    } else if (frames != last_frames) {
                        if (frame_stalled_since) {
                            const std::uint64_t seconds = (now - frame_stalled_since) / 1000;
                            cdal_session_frame_stall(static_cast<std::uint32_t>(seconds));
                            if (frame_noted) {
                                note_recovered(seconds, true);
                            } else if (!gap && seconds >= 5) {
                                char line[200];
                                _snprintf_s(line, _countof(line), _TRUNCATE,
                                            "hang: Game::Update stopped for about %llu s while the window still answered, then resumed (no note under %llu s)",
                                            static_cast<unsigned long long>(seconds),
                                            static_cast<unsigned long long>(g_frame_trip_ms / 1000));
                                cdal_session_log_heap_free(line);
                            }
                        }
                        last_frames = frames;
                        frame_stalled_since = 0;
                        frame_noted = false;
                    } else if (gap) {
                        frame_stalled_since = 0;
                        frame_noted = false;
                    } else {
                        if (!frame_stalled_since) frame_stalled_since = now;
                        if (!frame_noted && g_notes < kMaxNotes && now - frame_stalled_since >= g_frame_trip_ms) {
                            DWORD target_tid = g_frame_tid.load(std::memory_order_acquire);
                            if (!target_tid) target_tid = window_tid;
                            if (target_tid && sample(target_tid, g_ctx_a, true)) {
                                count_stack_hits();
                                ::WaitForSingleObject(g_tick, static_cast<DWORD>(kSecondSampleMs));
                                const bool second = sample(target_tid, g_ctx_b, false);
                                const bool waiting = second && g_ctx_b.Rip == g_ctx_a.Rip && g_ctx_b.Rsp == g_ctx_a.Rsp &&
                                                     g_ctx_b.Rax == g_ctx_a.Rax && g_ctx_b.Rcx == g_ctx_a.Rcx &&
                                                     g_ctx_b.Rdx == g_ctx_a.Rdx && g_ctx_b.Rbx == g_ctx_a.Rbx &&
                                                     g_ctx_b.Rsi == g_ctx_a.Rsi && g_ctx_b.Rdi == g_ctx_a.Rdi &&
                                                     g_ctx_b.R8 == g_ctx_a.R8 && g_ctx_b.R9 == g_ctx_a.R9 &&
                                                     g_ctx_b.R10 == g_ctx_a.R10 && g_ctx_b.R11 == g_ctx_a.R11 &&
                                                     g_ctx_b.R12 == g_ctx_a.R12 && g_ctx_b.R13 == g_ctx_a.R13 &&
                                                     g_ctx_b.R14 == g_ctx_a.R14 && g_ctx_b.R15 == g_ctx_a.R15;
                                if (write_note(now - frame_stalled_since, target_tid, waiting, second, true, frames,
                                               target_tid == window_tid)) {
                                    frame_noted = true;
                                    ++g_notes;
                                }
                            }
                        }
                    }
                }
            }

            if (!frame_stalled_since && now - modules_at >= kModuleRefreshMs) {
                refresh_modules();
                modules_at = now;
            }
            continue;
        }
        frame_stalled_since = 0;
        if (!hung_since) hung_since = now;
        if (noted || frame_noted || g_notes >= kMaxNotes || now - hung_since < g_trip_ms) continue;
        if (!sample(window_tid, g_ctx_a, true)) continue;  // busy: the next tick tries again
        count_stack_hits();
        ::WaitForSingleObject(g_tick, static_cast<DWORD>(kSecondSampleMs));
        const bool second = sample(window_tid, g_ctx_b, false);
        // Waiting: every register the same (a thread blocked in the kernel doesn't move); spinning changes some.
        const bool waiting = second && g_ctx_b.Rip == g_ctx_a.Rip && g_ctx_b.Rsp == g_ctx_a.Rsp &&
                             g_ctx_b.Rax == g_ctx_a.Rax && g_ctx_b.Rcx == g_ctx_a.Rcx && g_ctx_b.Rdx == g_ctx_a.Rdx &&
                             g_ctx_b.Rbx == g_ctx_a.Rbx && g_ctx_b.Rsi == g_ctx_a.Rsi && g_ctx_b.Rdi == g_ctx_a.Rdi &&
                             g_ctx_b.R8 == g_ctx_a.R8 && g_ctx_b.R9 == g_ctx_a.R9 && g_ctx_b.R10 == g_ctx_a.R10 &&
                             g_ctx_b.R11 == g_ctx_a.R11 && g_ctx_b.R12 == g_ctx_a.R12 && g_ctx_b.R13 == g_ctx_a.R13 &&
                             g_ctx_b.R14 == g_ctx_a.R14 && g_ctx_b.R15 == g_ctx_a.R15;
        if (write_note(now - hung_since, window_tid, waiting, second, false, 0, true)) {
            noted = true;
            ++g_notes;
        }
    }
}

// Keeps the newest kKeepNotes hang notes. Runs at start, never in the watchdog loop.
void prune_notes(const std::filesystem::path& dir) {
    std::error_code ec;
    std::vector<std::filesystem::path> notes;
    // increment(ec), not a range-for: its ++ throws when the folder changes or can't be read on.
    for (auto it = std::filesystem::directory_iterator(dir, ec); !ec && it != std::filesystem::directory_iterator();
         it.increment(ec)) {
        const auto name = it->path().filename().wstring();
        if (name.rfind(L"hang-", 0) == 0 && it->path().extension() == L".txt") notes.push_back(it->path());
    }
    if (notes.size() < kKeepNotes) return;
    std::sort(notes.begin(), notes.end());
    for (std::size_t i = 0; i + kKeepNotes - 1 < notes.size(); ++i) std::filesystem::remove(notes[i], ec);
}

}  // namespace

void cdal_watchdog_start(const std::filesystem::path& dir) {
    static std::atomic<bool> started{false};
    if (started.exchange(true)) return;
    std::error_code ec;
    if (std::filesystem::exists(dir / L"hang-notes.off", ec)) {
        cdal_session_log(dir, "hang notes off (hang-notes.off)");
        return;
    }
    wchar_t buf[32];
    if (::GetEnvironmentVariableW(L"CDAL_SESSION_ANY_PROCESS", buf, 32) && buf[0] == L'1' &&
        ::GetEnvironmentVariableW(L"CDAL_HANG_TRIP_MS", buf, 32))
        g_trip_ms = _wcstoui64(buf, nullptr, 10);  // tests only
    const UINT n = ::GetWindowsDirectoryW(g_windows_dir, MAX_PATH);
    g_windows_dir_len = n && n < MAX_PATH ? n : 0;
    MODULEINFO mi{};
    if (::K32GetModuleInformation(::GetCurrentProcess(), ::GetModuleHandleW(nullptr), &mi, sizeof mi)) {
        g_game_lo = reinterpret_cast<std::uintptr_t>(mi.lpBaseOfDll);
        g_game_hi = g_game_lo + mi.SizeOfImage;
    }
    refresh_modules();
    prune_notes(dir);
#ifdef CDAL_HAS_HOOKS
    install_frame_signal(dir);
#endif
    g_tick = ::CreateEventW(nullptr, TRUE, FALSE, nullptr);
    if (!g_tick) return;
    if (HANDLE t = ::CreateThread(nullptr, 0, &watchdog, nullptr, 0, nullptr)) ::CloseHandle(t);
    cdal_session_log(dir, "hang notes on: a game window that doesn't answer for " +
                              std::to_string((g_trip_ms + kWindowsHungMs) / 1000) +
                              " s writes CDAL\\hang-<time>-<pid>.txt (create hang-notes.off here to switch off)");
}

std::uint64_t cdal_watchdog_frames() { return g_frame_count.load(std::memory_order_acquire); }

#else
void cdal_watchdog_start(const std::filesystem::path&) {}
std::uint64_t cdal_watchdog_frames() { return 0; }
#endif
