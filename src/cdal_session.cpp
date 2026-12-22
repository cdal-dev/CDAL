// The session record of cdal.dll: hooks.log as one timeline of the game run, and session.json,
// the same run as data for tools. See docs/agents/MAINTAINER_NOTES.md ("Session record").
// SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0
#define CDAL_BUILDING_DLL
#include "cdal/cdal.h"
#ifdef CDAL_HAS_HOOKS
#include "cdal/hooks.h"
#endif
#include "runtime.hpp"

#include <atomic>
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <algorithm>
#include <ctime>
#include <fstream>
#include <iterator>
#include <string>
#include <thread>
#include <vector>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <psapi.h>
#endif

namespace {

// ---------------------------------------------------------------------------
// Timeline: the newest hooks.log lines, readable by the note writers without the
// heap or a lock. Each slot carries the number of the line it holds (0 while it is
// being written), so a reader skips a slot that is being rewritten under it.
// ---------------------------------------------------------------------------
constexpr int kTimelineSlots = 48;
constexpr std::size_t kLineBytes = 256;

struct TimelineSlot {
    std::atomic<std::uint64_t> seq{0};
    char text[kLineBytes];
};
TimelineSlot g_timeline[kTimelineSlots];
std::atomic<std::uint64_t> g_timeline_next{0};

void copy_text(char* out, std::size_t n, const char* in) {
    std::size_t i = 0;
    for (; in && in[i] && i + 1 < n; ++i) out[i] = in[i];
    out[i] = 0;
}

#ifdef _WIN32
char lower_ascii(char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c; }

bool same_name(const char* a, const char* b) {
    for (; *a && *b; ++a, ++b)
        if (lower_ascii(*a) != lower_ascii(*b)) return false;
    return !*a && !*b;
}
#endif

void timeline_add(const char* line) {
    const std::uint64_t n = g_timeline_next.fetch_add(1, std::memory_order_relaxed);
    TimelineSlot& s = g_timeline[n % kTimelineSlots];
    s.seq.store(0, std::memory_order_release);
    copy_text(s.text, sizeof s.text, line);
    std::atomic_thread_fence(std::memory_order_release);
    s.seq.store(n + 1, std::memory_order_release);
}

// "2026-11-17 14:03:09", local time, into a buffer of at least 20 bytes.
void timestamp(char* out, std::size_t n) {
#ifdef _WIN32
    SYSTEMTIME t;
    ::GetLocalTime(&t);
    std::snprintf(out, n, "%04u-%02u-%02u %02u:%02u:%02u", t.wYear, t.wMonth, t.wDay, t.wHour, t.wMinute, t.wSecond);
#else
    const std::time_t now = std::time(nullptr);
    std::tm tm{};
    localtime_r(&now, &tm);
    std::strftime(out, n, "%Y-%m-%d %H:%M:%S", &tm);
#endif
}

// ---------------------------------------------------------------------------
// Files. Everything below avoids the heap, so the crash filter and DLL detach can
// use it. Paths are fixed-size wide strings on Windows.
// ---------------------------------------------------------------------------
#ifdef _WIN32
constexpr std::size_t kPath = MAX_PATH + 32;
using PathChar = wchar_t;
#define PATH_LITERAL(s) L##s
#else
constexpr std::size_t kPath = 4096;
using PathChar = char;
#define PATH_LITERAL(s) s
#endif

// dir + "\" + name into out; false if it doesn't fit.
bool join(PathChar* out, const PathChar* dir, const PathChar* name) {
#ifdef _WIN32
    return _snwprintf_s(out, kPath, _TRUNCATE, L"%ls\\%ls", dir, name) >= 0;
#else
    const int n = std::snprintf(out, kPath, "%s/%s", dir, name);
    return n >= 0 && static_cast<std::size_t>(n) < kPath;
#endif
}

void append_file(const PathChar* path, const char* data, std::size_t n) {
#ifdef _WIN32
    HANDLE h = ::CreateFileW(path, FILE_APPEND_DATA, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr,
                             OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) return;
    DWORD done = 0;
    ::WriteFile(h, data, static_cast<DWORD>(n), &done, nullptr);
    ::CloseHandle(h);
#else
    if (std::FILE* f = std::fopen(path, "ab")) {
        std::fwrite(data, 1, n, f);
        std::fclose(f);
    }
#endif
}

// Writes data to path through path + ".tmp" and a rename, so a reader never sees half a file.
bool replace_file(const PathChar* path, const char* data, std::size_t n) {
    PathChar tmp[kPath + 8];
#ifdef _WIN32
    if (_snwprintf_s(tmp, kPath + 8, _TRUNCATE, L"%ls.tmp", path) < 0) return false;
    HANDLE h = ::CreateFileW(tmp, GENERIC_WRITE, FILE_SHARE_READ, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) return false;
    DWORD done = 0;
    const bool ok = ::WriteFile(h, data, static_cast<DWORD>(n), &done, nullptr) && done == n;
    ::CloseHandle(h);
    return ok && ::MoveFileExW(tmp, path, MOVEFILE_REPLACE_EXISTING);
#else
    const int wn = std::snprintf(tmp, sizeof tmp, "%s.tmp", path);
    if (wn < 0 || static_cast<std::size_t>(wn) >= sizeof tmp) return false;
    std::FILE* f = std::fopen(tmp, "wb");
    if (!f) return false;
    const bool ok = std::fwrite(data, 1, n, f) == n;
    std::fclose(f);
    return ok && std::rename(tmp, path) == 0;
#endif
}

std::atomic<bool> g_log_buf_busy{false};
char g_log_buf[8192];

// One hooks.log line: "<time>  <line>\n" to the file and the timeline.
void write_log_line(const PathChar* dir, const char* line) {
    char fallback[1024];
    const bool use_static = !g_log_buf_busy.exchange(true, std::memory_order_acquire);
    char* buf = use_static ? g_log_buf : fallback;
    const std::size_t cap = use_static ? sizeof g_log_buf : sizeof fallback;
    char ts[32];
    timestamp(ts, sizeof ts);
    int n = std::snprintf(buf, cap - 1, "%s  %s", ts, line);
    if (n >= 0) {
        if (static_cast<std::size_t>(n) > cap - 2) n = static_cast<int>(cap - 2);
        timeline_add(buf);
        buf[n++] = '\n';
        PathChar path[kPath];
        if (dir && *dir && join(path, dir, PATH_LITERAL("hooks.log"))) append_file(path, buf, static_cast<std::size_t>(n));
    }
    if (use_static) g_log_buf_busy.store(false, std::memory_order_release);
}

// ---------------------------------------------------------------------------
// The session: fixed-size, guarded by a spin flag that the crash filter and DLL
// detach only try for a bounded time.
// ---------------------------------------------------------------------------
constexpr int kModules = 64;
constexpr int kOwners = 4;
constexpr int kForeign = 16;
constexpr int kNotes = 16;
constexpr int kDuplicates = 16;
constexpr int kDupLocations = 4;

struct ModuleRow {
    char file[96];
    char owners[kOwners][64];
    int nowners;
    std::uint32_t hooks;
    std::uint32_t refused;
};

struct DuplicateRow {
    char file[96];
    char locations[kDupLocations][128];
    std::uint64_t path_hashes[kDupLocations];
    int nlocations;
};

struct Session {
    PathChar dir[kPath];
    char build[64];
    bool matched;
    unsigned long pid;
    char started[32];
    const char* state;  // "running", "exited", "crashed"
    ModuleRow modules[kModules];
    int nmodules;
    char foreign[kForeign][96];
    int nforeign;
    char notes[kNotes][64];
    int nnotes;
    DuplicateRow duplicates[kDuplicates];
    int nduplicates;
    std::uint32_t hooks;    // placed now
    std::uint32_t refused;  // refused since the game started
    std::uint32_t window_stall;  // longest time the game's window stopped answering, seconds
    std::uint32_t frame_stall;   // longest time Game::Update stopped while the window answered, seconds
    bool dirty;
    bool write_failed_logged;
};
Session g_session;
std::atomic<int> g_started{0};  // 0 not yet, 1 starting, 2 running, 3 not this process
std::atomic_flag g_lock = ATOMIC_FLAG_INIT;
char g_json[192 * 1024];

// The feature table, under the same lock. Never cleared: a feature stays listed after it changes.
constexpr std::uint32_t kFeatures = 256;
CdalFeatureRow g_features[kFeatures];
std::uint32_t g_nfeatures = 0;
std::atomic<std::uint32_t> g_unnamed_off{0};  // unnamed rows that are off

// Caller holds the lock.
void count_unnamed_off() {
    std::uint32_t n = 0;
    for (std::uint32_t i = 0; i < g_nfeatures; ++i)
        if (!*g_features[i].feature && g_features[i].state != CDAL_FEATURE_ON) ++n;
    g_unnamed_off.store(n, std::memory_order_release);
}

// The owner a row shows: its own, or the first owner its module passed when it hooked. Caller holds the lock.
const char* owner_of(const CdalFeatureRow& f) {
    if (*f.owner) return f.owner;
    for (int i = 0; i < g_session.nmodules; ++i)
        if (std::strcmp(g_session.modules[i].file, f.module) == 0 && g_session.modules[i].nowners)
            return g_session.modules[i].owners[0];
    return "";
}

// Never Sleep(): mods hook it through CDAL (Crimson FastLoad does), and the crash filter and DLL
// detach must not run mod code while they wait.
void pause_briefly() {
#ifdef _WIN32
    YieldProcessor();
    ::SwitchToThread();
#else
    std::this_thread::yield();
#endif
}

std::uint64_t now_ms() {
#ifdef _WIN32
    return ::GetTickCount64();
#else
    return static_cast<std::uint64_t>(std::clock()) * 1000 / CLOCKS_PER_SEC;
#endif
}

// max_ms < 0: wait as long as it takes (only where a crash can't be on this thread's stack).
bool lock_session(int max_ms) {
    std::uint64_t deadline = 0;
    while (g_lock.test_and_set(std::memory_order_acquire)) {
        if (max_ms >= 0) {
            const std::uint64_t now = now_ms();
            if (!deadline) deadline = now + static_cast<std::uint64_t>(max_ms);
            if (now >= deadline) return false;
        }
        pause_briefly();
    }
    return true;
}
void unlock_session() { g_lock.clear(std::memory_order_release); }

class Json {
public:
    Json(char* buf, std::size_t size) : buf_(buf), size_(size) {}
    void raw(const char* fmt, ...) {
        if (len_ >= size_) return;
        va_list ap;
        va_start(ap, fmt);
        const int n = std::vsnprintf(buf_ + len_, size_ - len_, fmt, ap);
        va_end(ap);
        if (n > 0) len_ = len_ + static_cast<std::size_t>(n) < size_ ? len_ + static_cast<std::size_t>(n) : size_ - 1;
    }
    void str(const char* s) {
        put('"');
        for (; s && *s; ++s) {
            const auto c = static_cast<unsigned char>(*s);
            if (c == '"' || c == '\\') {
                put('\\');
                put(static_cast<char>(c));
            } else if (c < 0x20) {
                raw("\\u%04x", c);
            } else {
                put(static_cast<char>(c));
            }
        }
        put('"');
    }
    std::size_t size() const { return len_; }

private:
    void put(char c) {
        if (len_ + 1 < size_) buf_[len_++] = c;
    }
    char* buf_;
    std::size_t size_;
    std::size_t len_ = 0;
};

// Caller holds the session lock.
void write_session_json() {
    const Session& s = g_session;
    if (!*s.dir) return;
    char updated[32];
    timestamp(updated, sizeof updated);
    Json j(g_json, sizeof g_json);
    j.raw("{\n  \"cdal_session\": 1,\n  \"cdal\": \"%s\",\n  \"c_api\": %u,\n", CDAL_VERSION_STRING, CDAL_API_VERSION);
#ifdef CDAL_HAS_HOOKS
    j.raw("  \"hooks_api\": %u,\n", CDAL_HOOKS_API_VERSION);
#endif
    j.raw("  \"build\": ");
    j.str(s.build);
    j.raw(",\n  \"build_matched\": %s,\n  \"pid\": %lu,\n  \"started\": \"%s\",\n  \"updated\": \"%s\",\n",
          s.matched ? "true" : "false", s.pid, s.started, updated);
    j.raw("  \"state\": \"%s\",\n  \"hooks\": %u,\n  \"refused\": %u,\n  \"longest_window_stall_s\": %u,\n  \"longest_frame_stall_s\": %u,\n  \"modules\": [",
          s.state, s.hooks, s.refused, s.window_stall, s.frame_stall);
    for (int i = 0; i < s.nmodules; ++i) {
        const ModuleRow& m = s.modules[i];
        j.raw("%s\n    {\"file\": ", i ? "," : "");
        j.str(m.file);
        j.raw(", \"owners\": [");
        for (int o = 0; o < m.nowners; ++o) {
            if (o) j.raw(", ");
            j.str(m.owners[o]);
        }
        j.raw("], \"hooks\": %u, \"refused\": %u}", m.hooks, m.refused);
    }
    j.raw("%s],\n  \"foreign_hooks\": [", s.nmodules ? "\n  " : "");
    for (int i = 0; i < s.nforeign; ++i) {
        if (i) j.raw(", ");
        j.str(s.foreign[i]);
    }
    j.raw("],\n  \"notes\": [");
    for (int i = 0; i < s.nnotes; ++i) {
        if (i) j.raw(", ");
        j.str(s.notes[i]);
    }
    j.raw("],\n  \"features\": [");
    for (std::uint32_t i = 0; i < g_nfeatures; ++i) {
        const CdalFeatureRow& f = g_features[i];
        j.raw("%s\n    {\"module\": ", i ? "," : "");
        j.str(f.module);
        j.raw(", \"owner\": ");
        j.str(owner_of(f));
        j.raw(", \"feature\": ");
        j.str(f.feature);
        j.raw(", \"state\": \"%s\", \"reason\": ", f.state == CDAL_FEATURE_ON ? "on" : "off");
        j.str(f.reason);
        if (f.state != CDAL_FEATURE_ON && f.error_code != CDAL_FEATURE_ERR_NONE) {
            const char* ec = cdal_feature_error_name(f.error_code);
            if (*ec) j.raw(", \"error_code\": \"%s\"", ec);
        }
        j.raw("}");
    }
    j.raw("%s],\n  \"duplicates\": [", g_nfeatures ? "\n  " : "");
    for (int i = 0; i < s.nduplicates; ++i) {
        const DuplicateRow& d = s.duplicates[i];
        j.raw("%s\n    {\"file\": ", i ? "," : "");
        j.str(d.file);
        j.raw(", \"locations\": [");
        for (int k = 0; k < d.nlocations; ++k) {
            if (k) j.raw(", ");
            j.str(d.locations[k]);
        }
        j.raw("]}");
    }
    j.raw("%s]\n}\n", s.nduplicates ? "\n  " : "");
    PathChar path[kPath];
    const bool ok = join(path, s.dir, PATH_LITERAL("session.json")) && replace_file(path, g_json, j.size());
    if (ok) {
        g_session.dirty = false;
        g_session.write_failed_logged = false;
    } else {
        g_session.dirty = true;  // writer_thread retries on the next 1 s tick
        if (!g_session.write_failed_logged) {
            g_session.write_failed_logged = true;
            write_log_line(s.dir, "warning: could not write session.json (will retry)");
        }
    }
}

void join_locations(char* out, std::size_t n, const DuplicateRow& d) {
    out[0] = 0;
    std::size_t pos = 0;
    for (int i = 0; i < d.nlocations && pos + 1 < n; ++i) {
        const char* sep = !i ? "" : (i + 1 == d.nlocations ? " and " : ", ");
        const int w = std::snprintf(out + pos, n - pos, "%s%s", sep, d.locations[i]);
        if (w <= 0) break;
        pos += static_cast<std::size_t>(w) < n - pos ? static_cast<std::size_t>(w) : n - pos - 1;
    }
}

bool running() { return g_started.load(std::memory_order_acquire) == 2; }

// Caller holds the session lock.
ModuleRow* module_row(const char* file) {
    Session& s = g_session;
    if (!file || !*file) file = "(outside any module)";
    for (int i = 0; i < s.nmodules; ++i)
        if (std::strcmp(s.modules[i].file, file) == 0) return &s.modules[i];
    if (s.nmodules == kModules) return nullptr;
    ModuleRow& m = s.modules[s.nmodules++];
    std::memset(&m, 0, sizeof m);
    copy_text(m.file, sizeof m.file, file);
    return &m;
}

void add_owner(ModuleRow& m, const char* owner) {
    if (!owner || !*owner) return;
    for (int i = 0; i < m.nowners; ++i)
        if (std::strcmp(m.owners[i], owner) == 0) return;
    if (m.nowners < kOwners) copy_text(m.owners[m.nowners++], sizeof m.owners[0], owner);
}

#ifdef _WIN32
struct DupScanMod {
    char file[96];
    char loc[128];
    std::uint64_t path_hash;
    bool qualify;  // inside the game folder, or an .asi file
};
constexpr int kDupScanMax = 512;
HMODULE g_dup_handles[kDupScanMax];
DupScanMod g_dup_scan[kDupScanMax];
std::uint64_t g_last_dup_sig = 0;
DWORD g_last_dup_bytes = 0;

std::uint64_t hash_wide_path_ci(const wchar_t* s, std::size_t n) {
    std::uint64_t h = 14695981039346656037ULL;
    for (std::size_t i = 0; i < n; ++i) {
        wchar_t c = s[i];
        if (c == L'/') c = L'\\';
        else if (c >= L'A' && c <= L'Z') c = static_cast<wchar_t>(c - L'A' + L'a');
        h ^= static_cast<std::uint64_t>(c);
        h *= 1099511628211ULL;
    }
    return h;
}

// Scans loaded modules from the PEB (never takes the loader lock, never uses the heap) and records
// any duplicate non-Windows file names where at least one copy lives under the game folder or is an .asi.
// Called sequentially: once in cdal_session_start before writer_thread starts, then only in writer_thread.
void scan_duplicate_modules(bool flush_now) {
    const HANDLE self = ::GetCurrentProcess();
    DWORD bytes = 0;
    if (!::K32EnumProcessModules(self, g_dup_handles, sizeof g_dup_handles, &bytes)) return;
    int nh = static_cast<int>(bytes / sizeof(HMODULE));
    if (nh > kDupScanMax) nh = kDupScanMax;
    std::uint64_t sig = 14695981039346656037ULL;
    for (int i = 0; i < nh; ++i) {
        sig ^= reinterpret_cast<std::uintptr_t>(g_dup_handles[i]);
        sig *= 1099511628211ULL;
    }
    if (!flush_now && bytes == g_last_dup_bytes && sig == g_last_dup_sig) return;
    g_last_dup_bytes = bytes;
    g_last_dup_sig = sig;

    wchar_t windows[MAX_PATH];
    UINT wlen = ::GetWindowsDirectoryW(windows, MAX_PATH);
    while (wlen && (windows[wlen - 1] == L'\\' || windows[wlen - 1] == L'/')) --wlen;

    constexpr DWORD kScanPath = MAX_PATH * 4;
    wchar_t exe_path[kScanPath];
    DWORD exe_len = ::K32GetModuleFileNameExW(self, ::GetModuleHandleW(nullptr), exe_path, kScanPath);
    while (exe_len && exe_path[exe_len - 1] != L'\\' && exe_path[exe_len - 1] != L'/') --exe_len;
    if (exe_len) --exe_len;

    int m = 0;
    wchar_t path[kScanPath];
    for (int i = 0; i < nh && m < kDupScanMax; ++i) {
        const DWORD len = ::K32GetModuleFileNameExW(self, g_dup_handles[i], path, kScanPath);
        if (!len || len >= kScanPath) continue;
        if (wlen && wlen < MAX_PATH && len > wlen && _wcsnicmp(path, windows, wlen) == 0 &&
            (path[wlen] == L'\\' || path[wlen] == L'/'))
            continue;
        DWORD slash = len;
        while (slash && path[slash - 1] != L'\\' && path[slash - 1] != L'/') --slash;
        if (!slash || slash == len) continue;
        const DWORD parent_len = slash - 1;
        const std::uint64_t phash = hash_wide_path_ci(path, len);
        bool seen = false;
        for (int k = 0; k < m; ++k) {
            if (g_dup_scan[k].path_hash == phash) {
                seen = true;
                break;
            }
        }
        if (seen) continue;

        DupScanMod& out = g_dup_scan[m];
        if (!::WideCharToMultiByte(CP_UTF8, 0, path + slash, static_cast<int>(len - slash) + 1, out.file,
                                   sizeof out.file, nullptr, nullptr))
            continue;
        out.path_hash = phash;
        bool in_game = false;
        if (exe_len && parent_len == exe_len && _wcsnicmp(path, exe_path, exe_len) == 0) {
            in_game = true;
            copy_text(out.loc, sizeof out.loc, "(game folder)");
        } else if (exe_len && parent_len > exe_len && _wcsnicmp(path, exe_path, exe_len) == 0 &&
                   (path[exe_len] == L'\\' || path[exe_len] == L'/')) {
            in_game = true;
            const int nutf = ::WideCharToMultiByte(CP_UTF8, 0, path + exe_len + 1,
                                                   static_cast<int>(parent_len - (exe_len + 1)), out.loc,
                                                   sizeof out.loc - 1, nullptr, nullptr);
            if (nutf > 0) {
                out.loc[nutf] = 0;
                for (int c = 0; out.loc[c]; ++c)
                    if (out.loc[c] == '/') out.loc[c] = '\\';
                if (std::strchr(out.loc, ':') != nullptr) copy_text(out.loc, sizeof out.loc, "(outside game folder)");
            } else {
                copy_text(out.loc, sizeof out.loc, "(outside game folder)");
            }
        } else {
            copy_text(out.loc, sizeof out.loc, "(outside game folder)");
        }
        const std::size_t flen = std::strlen(out.file);
        const bool is_asi = flen >= 4 && same_name(out.file + flen - 4, ".asi");
        out.qualify = in_game || is_asi;
        ++m;
    }

    bool any_found = false;
    for (int i = 0; i < m; ++i) {
        bool already = false;
        for (int k = 0; k < i; ++k) {
            if (same_name(g_dup_scan[k].file, g_dup_scan[i].file)) {
                already = true;
                break;
            }
        }
        if (already) continue;

        int matches = 0;
        bool any_qualify = false;
        for (int j = i; j < m; ++j) {
            if (!same_name(g_dup_scan[j].file, g_dup_scan[i].file)) continue;
            ++matches;
            if (g_dup_scan[j].qualify) any_qualify = true;
        }
        if (matches < 2 || !any_qualify) continue;

        if (!lock_session(-1)) continue;
        DuplicateRow* row = nullptr;
        for (int r = 0; r < g_session.nduplicates; ++r) {
            if (same_name(g_session.duplicates[r].file, g_dup_scan[i].file)) {
                row = &g_session.duplicates[r];
                break;
            }
        }
        if (!row && g_session.nduplicates < kDuplicates) {
            row = &g_session.duplicates[g_session.nduplicates++];
            std::memset(row, 0, sizeof *row);
            copy_text(row->file, sizeof row->file, g_dup_scan[i].file);
        }
        bool changed = false;
        if (row) {
            for (int j = i; j < m && row->nlocations < kDupLocations; ++j) {
                if (!same_name(g_dup_scan[j].file, g_dup_scan[i].file)) continue;
                bool have = false;
                for (int k = 0; k < row->nlocations; ++k) {
                    if (row->path_hashes[k] == g_dup_scan[j].path_hash) {
                        have = true;
                        break;
                    }
                }
                if (!have) {
                    row->path_hashes[row->nlocations] = g_dup_scan[j].path_hash;
                    copy_text(row->locations[row->nlocations], sizeof row->locations[0], g_dup_scan[j].loc);
                    ++row->nlocations;
                    changed = true;
                }
            }
        }
        char msg[512] = "";
        if (changed && row && row->nlocations >= 2) {
            char locs[320];
            join_locations(locs, sizeof locs, *row);
            std::snprintf(msg, sizeof msg,
                          "warning: duplicate module %s loaded from %s (remove one copy so its hooks do not run twice)",
                          row->file, locs);
            g_session.dirty = true;
            any_found = true;
        }
        unlock_session();
        if (*msg) write_log_line(g_session.dir, msg);
    }

    if (flush_now && any_found && lock_session(-1)) {
        write_session_json();
        unlock_session();
    }
}

// Every hooks.log line goes into the timeline and the file; the session writes once a second at most.
// Waits on an event that is never set, not Sleep() (see pause_briefly), and checks the clock too,
// so a hooked or shortened wait never writes more than once a second.
DWORD WINAPI writer_thread(void*) {
    HANDLE never = ::CreateEventW(nullptr, TRUE, FALSE, nullptr);
    std::uint64_t last = now_ms();
    for (;;) {
        if (never) ::WaitForSingleObject(never, 1000);
        else ::SwitchToThread();
        if (now_ms() - last < 1000) continue;
        last = now_ms();
        scan_duplicate_modules(false);
        if (!lock_session(-1)) continue;
        if (g_session.dirty) write_session_json();
        unlock_session();
    }
}

bool game_process() {
    wchar_t buf[MAX_PATH];
    if (::GetEnvironmentVariableW(L"CDAL_SESSION_ANY_PROCESS", buf, MAX_PATH) && buf[0] == L'1') return true;
    const DWORD n = ::GetModuleFileNameW(nullptr, buf, MAX_PATH);
    if (!n || n >= MAX_PATH) return false;
    const wchar_t* file = buf;
    for (const wchar_t* p = buf; *p; ++p)
        if (*p == L'\\' || *p == L'/') file = p + 1;
    return _wcsicmp(file, L"CrimsonDesert.exe") == 0;
}

void pin_self() {
    HMODULE self = nullptr;
    ::GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_PIN,
                         reinterpret_cast<LPCWSTR>(&pin_self), &self);
}

// Keeps the newest 4 notes starting with prefix, so the next makes 5. Runs at session start.
void prune_notes(const std::filesystem::path& dir, const wchar_t* prefix) {
    std::error_code ec;
    std::vector<std::filesystem::path> notes;
    // increment(ec), not a range-for: its ++ throws when the folder changes or can't be read on.
    for (auto it = std::filesystem::directory_iterator(dir, ec); !ec && it != std::filesystem::directory_iterator();
         it.increment(ec)) {
        const auto name = it->path().filename().wstring();
        if (name.rfind(prefix, 0) == 0 && it->path().extension() == L".txt") notes.push_back(it->path());
    }
    if (notes.size() < 5) return;
    std::sort(notes.begin(), notes.end());
    for (std::size_t i = 0; i + 4 < notes.size(); ++i) std::filesystem::remove(notes[i], ec);
}

// The run before, from session.json (before it moves aside) and the end of hooks.log.
struct PreviousRun {
    bool unclean = false;
    std::string state, pid, started, last_line;
};

std::string json_field(const std::string& json, const char* key) {
    const std::string k = std::string("\"") + key + "\": ";
    const auto at = json.find(k);
    if (at == std::string::npos) return {};
    auto from = at + k.size();
    if (from < json.size() && json[from] == '"') {
        const auto end = json.find('"', from + 1);
        return end == std::string::npos ? std::string() : json.substr(from + 1, end - from - 1);
    }
    auto end = json.find_first_of(",\n}", from);
    return json.substr(from, end == std::string::npos ? std::string::npos : end - from);
}

PreviousRun read_previous_run(const std::filesystem::path& dir) {
    PreviousRun r;
    std::ifstream f(dir / L"session.json", std::ios::binary);
    if (!f) return r;
    const std::string json((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
    r.state = json_field(json, "state");
    r.pid = json_field(json, "pid");
    r.started = json_field(json, "started");
    // running: no crash note, no normal exit. hung: a hang note, then no normal exit.
    r.unclean = r.state == "running" || r.state == "hung";
    if (!r.unclean) return r;
    std::ifstream log(dir / L"hooks.log", std::ios::binary);
    if (!log) return r;
    log.seekg(0, std::ios::end);
    const std::streamoff size = log.tellg();
    if (size <= 0) return r;
    const std::streamoff take = size < 4096 ? size : 4096;
    std::string tail(static_cast<std::size_t>(take), '\0');
    log.seekg(size - take);
    log.read(tail.data(), take);
    while (!tail.empty() && (tail.back() == '\n' || tail.back() == '\r')) tail.pop_back();
    const auto nl = tail.find_last_of('\n');
    r.last_line = nl == std::string::npos ? tail : tail.substr(nl + 1);
    if (r.last_line.size() > 300) r.last_line.resize(300);
    return r;
}

unsigned long long file_size(const wchar_t* path) {
    WIN32_FILE_ATTRIBUTE_DATA a{};
    if (!::GetFileAttributesExW(path, GetFileExInfoStandard, &a)) return 0;
    return (static_cast<unsigned long long>(a.nFileSizeHigh) << 32) | a.nFileSizeLow;
}

// The session in session.json still runs: a second copy of the game is starting (a launcher, a
// double-click, a Steam relaunch). True when its pid is alive, runs the same exe as this process, and
// was created no later than the session's recorded start (a reused pid belongs to a newer process).
// Only a session that still says running or hung: one that recorded its end (exited, crashed) may
// take a moment to go away, and the next start must not be skipped for it.
bool previous_still_running(const PreviousRun& prev) {
    if (!prev.unclean || prev.pid.empty() || prev.started.size() != 19) return false;
    const DWORD pid = static_cast<DWORD>(std::strtoul(prev.pid.c_str(), nullptr, 10));
    if (!pid || pid == ::GetCurrentProcessId()) return false;
    HANDLE h = ::OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (!h) return false;
    bool alive = false;
    DWORD code = 0;
    wchar_t theirs[MAX_PATH], mine[MAX_PATH];
    DWORD n = MAX_PATH;
    FILETIME created{}, exited{}, kernel{}, user{};
    if (::GetExitCodeProcess(h, &code) && code == STILL_ACTIVE && ::QueryFullProcessImageNameW(h, 0, theirs, &n) &&
        ::GetModuleFileNameW(nullptr, mine, MAX_PATH) && ::GetProcessTimes(h, &created, &exited, &kernel, &user)) {
        auto file = [](const wchar_t* p) {
            const wchar_t* f = p;
            for (; *p; ++p)
                if (*p == L'\\' || *p == L'/') f = p + 1;
            return f;
        };
        FILETIME local{};
        SYSTEMTIME t{};
        char when[32] = "";
        if (::FileTimeToLocalFileTime(&created, &local) && ::FileTimeToSystemTime(&local, &t))
            std::snprintf(when, sizeof when, "%04u-%02u-%02u %02u:%02u:%02u", t.wYear, t.wMonth, t.wDay, t.wHour, t.wMinute,
                          t.wSecond);
        // Same format as "started" (local time, to the second), so the strings compare as times.
        alive = _wcsicmp(file(theirs), file(mine)) == 0 && *when && std::strcmp(when, prev.started.c_str()) <= 0;
    }
    ::CloseHandle(h);
    return alive;
}
#endif

}  // namespace

// ---------------------------------------------------------------------------
// Internal API (runtime.hpp)
// ---------------------------------------------------------------------------
void cdal_session_log(const std::filesystem::path& dir, const std::string& line) {
    if (dir.empty()) {
        char ts[32];
        timestamp(ts, sizeof ts);
        char buf[kLineBytes];
        std::snprintf(buf, sizeof buf, "%s  %s", ts, line.c_str());
        timeline_add(buf);
        return;
    }
#ifdef _WIN32
    write_log_line(dir.c_str(), line.c_str());
#else
    write_log_line(dir.string().c_str(), line.c_str());
#endif
}

void cdal_session_log_heap_free(const char* line) {
    // The session's own folder; before a session (or outside the game) only the timeline.
    write_log_line(running() ? g_session.dir : nullptr, line);
}

int cdal_session_timeline(int max_lines, void (*emit)(void* ctx, const char* line), void* ctx) {
    const std::uint64_t next = g_timeline_next.load(std::memory_order_acquire);
    const std::uint64_t count = next < static_cast<std::uint64_t>(max_lines) ? next : static_cast<std::uint64_t>(max_lines);
    char line[kLineBytes];
    int shown = 0;
    for (std::uint64_t n = next - count; n < next; ++n) {
        const TimelineSlot& s = g_timeline[n % kTimelineSlots];
        if (s.seq.load(std::memory_order_acquire) != n + 1) continue;
        std::memcpy(line, s.text, sizeof line);
        line[sizeof line - 1] = 0;
        std::atomic_thread_fence(std::memory_order_acquire);
        if (s.seq.load(std::memory_order_acquire) != n + 1) continue;  // rewritten while copied
        emit(ctx, line);
        ++shown;
    }
    return shown;
}

void cdal_session_hook_placed(const char* module, const char* owner) {
    if (!running() || !lock_session(-1)) return;
    if (ModuleRow* m = module_row(module)) {
        add_owner(*m, owner);
        ++m->hooks;
    }
    ++g_session.hooks;
    g_session.dirty = true;
    unlock_session();
}

void cdal_session_hook_refused(const char* module, const char* owner) {
    if (!running() || !lock_session(-1)) return;
    if (ModuleRow* m = module_row(module)) {
        add_owner(*m, owner);
        ++m->refused;
    }
    ++g_session.refused;
    g_session.dirty = true;
    unlock_session();
}

void cdal_session_hook_removed(const char* module) {
    if (!running() || !lock_session(-1)) return;
    if (ModuleRow* m = module_row(module))
        if (m->hooks) --m->hooks;
    if (g_session.hooks) --g_session.hooks;
    g_session.dirty = true;
    unlock_session();
}

void cdal_session_foreign_hook(const char* module) {
    if (!running() || !module || !*module || !lock_session(-1)) return;
    Session& s = g_session;
    bool known = false;
    for (int i = 0; i < s.nforeign && !known; ++i) known = std::strcmp(s.foreign[i], module) == 0;
    if (!known && s.nforeign < kForeign) {
        copy_text(s.foreign[s.nforeign++], sizeof s.foreign[0], module);
        s.dirty = true;
    }
    unlock_session();
}

const char* cdal_feature_error_name(std::uint32_t code) {
    switch (code) {
    case CDAL_FEATURE_ERR_MISSING_ID: return "missing_id";
    case CDAL_FEATURE_ERR_HOOK_CONFLICT: return "hook_conflict";
    case CDAL_FEATURE_ERR_HOOK_FAILED: return "hook_failed";
    case CDAL_FEATURE_ERR_UNSUPPORTED: return "unsupported";
    case CDAL_FEATURE_ERR_DISABLED: return "disabled";
    case CDAL_FEATURE_ERR_FAULT: return "fault";
    case CDAL_FEATURE_ERR_DEPENDENCY: return "dependency";
    case CDAL_FEATURE_ERR_OTHER: return "other";
    default: return "";
    }
}

CdalFeatureUpdate cdal_session_feature(const CdalFeatureRow& in) {
    if (!lock_session(-1)) return CdalFeatureUpdate::Unchanged;
    CdalFeatureRow* row = nullptr;
    const bool automatic = !*in.feature;
    for (std::uint32_t i = 0; i < g_nfeatures && !row; ++i) {
        CdalFeatureRow& f = g_features[i];
        if (std::strcmp(f.module, in.module) != 0) continue;
        if (automatic ? f.ids == in.ids
                      : std::strcmp(f.feature, in.feature) == 0 && std::strcmp(f.owner, in.owner) == 0)
            row = &f;
    }
    if (automatic && row && *row->feature) {  // A named report owns its state, even on a later failed require.
        unlock_session();
        return CdalFeatureUpdate::Unchanged;
    }
    if (!row && in.ids)  // a named report for a failed require of the same IDs: name that row
        for (std::uint32_t i = 0; i < g_nfeatures && !row; ++i)
            if (!*g_features[i].feature && g_features[i].ids == in.ids && std::strcmp(g_features[i].module, in.module) == 0)
                row = &g_features[i];
    const std::uint32_t ec = in.state == CDAL_FEATURE_ON ? CDAL_FEATURE_ERR_NONE : in.error_code;
    bool changed = true;
    if (!row) {
        if (g_nfeatures == kFeatures) {
            unlock_session();
            return CdalFeatureUpdate::Full;
        }
        row = &g_features[g_nfeatures++];
        std::memset(row, 0, sizeof *row);
    } else {
        changed = (!automatic && !*row->feature) || row->state != in.state ||
                  std::strcmp(row->reason, in.reason) != 0 || row->error_code != ec;
    }
    copy_text(row->module, sizeof row->module, in.module);
    copy_text(row->owner, sizeof row->owner, in.owner);
    copy_text(row->feature, sizeof row->feature, in.feature);
    copy_text(row->reason, sizeof row->reason, in.reason);
    row->state = in.state;
    row->error_code = ec;
    if (in.ids) row->ids = in.ids;
    if (changed) g_session.dirty = true;
    count_unnamed_off();
    unlock_session();
    return changed ? CdalFeatureUpdate::Updated : CdalFeatureUpdate::Unchanged;
}

bool cdal_session_has_unnamed_off() { return g_unnamed_off.load(std::memory_order_acquire) != 0; }

bool cdal_session_require_ok(const char* module, std::uint64_t ids) {
    if (!ids || !lock_session(-1)) return false;
    bool changed = false;
    for (std::uint32_t i = 0; i < g_nfeatures; ++i) {
        CdalFeatureRow& f = g_features[i];
        if (*f.feature || f.ids != ids || f.state == CDAL_FEATURE_ON || std::strcmp(f.module, module) != 0) continue;
        f.state = CDAL_FEATURE_ON;
        f.reason[0] = 0;
        f.error_code = CDAL_FEATURE_ERR_NONE;
        changed = true;
    }
    if (changed) {
        g_session.dirty = true;
        count_unnamed_off();
    }
    unlock_session();
    return changed;
}

std::uint32_t cdal_session_feature_count() {
    if (!lock_session(-1)) return 0;
    const std::uint32_t n = g_nfeatures;
    unlock_session();
    return n;
}

bool cdal_session_feature_at(std::uint32_t index, CdalFeatureRow& out) {
    if (!lock_session(-1)) return false;
    const bool ok = index < g_nfeatures;
    if (ok) {
        out = g_features[index];
        if (!*out.owner) copy_text(out.owner, sizeof out.owner, owner_of(g_features[index]));
    }
    unlock_session();
    return ok;
}

namespace {
// Caller holds the session lock.
int features_off_locked(void (*emit)(void* ctx, const char* line), void* ctx) {
    int shown = 0;
    char line[512];
    for (std::uint32_t i = 0; i < g_nfeatures; ++i) {
        const CdalFeatureRow& f = g_features[i];
        if (f.state == CDAL_FEATURE_ON) continue;
        const char* owner = owner_of(f);
        const char* ec = cdal_feature_error_name(f.error_code);
        std::snprintf(line, sizeof line, "%s%s%s (%s): %s%s%s%s", *owner ? owner : "", *owner ? " / " : "",
                      *f.feature ? f.feature : "a require() outside a named feature", f.module, f.reason,
                      *ec ? " [" : "", *ec ? ec : "", *ec ? "]" : "");
        emit(ctx, line);
        ++shown;
    }
    return shown;
}
}  // namespace

int cdal_session_features_off(void (*emit)(void* ctx, const char* line), void* ctx) {
    if (!lock_session(250)) {  // a crashed thread may hold it
        emit(ctx, "(the feature table was busy)");
        return 1;
    }
    const int shown = features_off_locked(emit, ctx);
    unlock_session();
    return shown;
}

namespace {
// Caller holds the session lock.
int duplicates_locked(void (*emit)(void* ctx, const char* line), void* ctx) {
    int shown = 0;
    char locs[320];
    char line[512];
    for (int i = 0; i < g_session.nduplicates; ++i) {
        const DuplicateRow& d = g_session.duplicates[i];
        if (d.nlocations < 2) continue;
        join_locations(locs, sizeof locs, d);
        std::snprintf(line, sizeof line, "%s: loaded from %s", d.file, locs);
        emit(ctx, line);
        ++shown;
    }
    return shown;
}
}  // namespace

int cdal_session_duplicates(void (*emit)(void* ctx, const char* line), void* ctx) {
    if (!running() || !lock_session(250)) return 0;
    const int shown = duplicates_locked(emit, ctx);
    unlock_session();
    return shown;
}

std::string cdal_runtime_module_name(std::uintptr_t addr) {
#ifdef _WIN32
    HMODULE mod = nullptr;
    if (!addr || !::GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                                       reinterpret_cast<LPCWSTR>(addr), &mod))
        return {};
    wchar_t buf[MAX_PATH];
    const DWORD n = ::GetModuleFileNameW(mod, buf, MAX_PATH);
    return cdal::detail::path_utf8(std::filesystem::path(std::wstring(buf, n)).filename());
#else
    (void)addr;
    return {};
#endif
}

#ifdef _WIN32
const wchar_t* cdal_session_dir() { return running() ? g_session.dir : L""; }
#endif

const char* cdal_session_build() { return running() ? g_session.build : ""; }

void cdal_session_set_state(const char* state) {
    if (!running() || !state || !lock_session(250)) return;
    if (std::strcmp(g_session.state, "crashed") == 0 && std::strcmp(state, "crashed") != 0) {
        unlock_session();
        return;
    }
    g_session.state = state;
    write_session_json();
    unlock_session();
}

void cdal_session_window_stall(std::uint32_t seconds) {
    if (!running() || !lock_session(250)) return;
    if (seconds > g_session.window_stall) {
        g_session.window_stall = seconds;
        g_session.dirty = true;
    }
    unlock_session();
}

void cdal_session_frame_stall(std::uint32_t seconds) {
    if (!running() || !lock_session(250)) return;
    if (seconds > g_session.frame_stall) {
        g_session.frame_stall = seconds;
        g_session.dirty = true;
    }
    unlock_session();
}

void cdal_session_note_written(const char* file_name, const char* state) {
    char line[160];
    std::snprintf(line, sizeof line, "note written: %s", file_name);
    cdal_session_log_heap_free(line);
    if (!running() || !lock_session(250)) return;  // the writer may have died holding it: give up
    Session& s = g_session;
    if (s.nnotes < kNotes) copy_text(s.notes[s.nnotes++], sizeof s.notes[0], file_name);
    if (state && (std::strcmp(s.state, "crashed") != 0 || std::strcmp(state, "crashed") == 0)) s.state = state;
    write_session_json();
    unlock_session();
}

bool cdal_session_pending() { return g_started.load(std::memory_order_acquire) < 2; }

#ifdef _WIN32
namespace {
void install_exit_capture();  // with the exit notes, below
}
#endif

void cdal_session_init_failed(const std::filesystem::path& explicit_dir, const std::string& error) {
#ifdef _WIN32
    if (!game_process() || error.empty()) return;
    static std::atomic<bool> logged{false};
    if (logged.exchange(true)) return;
    std::error_code ec;
    std::filesystem::path dir = explicit_dir;
    if (!dir.empty()) {
        if (!std::filesystem::is_directory(dir, ec)) return;
    } else {
        wchar_t exe[MAX_PATH];
        const DWORD n = ::GetModuleFileNameW(nullptr, exe, MAX_PATH);
        if (!n || n >= MAX_PATH) return;
        dir = std::filesystem::path(std::wstring(exe, n)).parent_path() / L"CDAL";
        if (!std::filesystem::is_directory(dir, ec)) {
            std::filesystem::create_directories(dir, ec);
            if (!std::filesystem::is_directory(dir, ec)) return;
        }
    }
    char line[512];
    std::snprintf(line, sizeof line, "cdal_init failed (cdal.dll %s, pid %lu): %s", CDAL_VERSION_STRING,
                  static_cast<unsigned long>(::GetCurrentProcessId()), error.c_str());
    write_log_line(dir.c_str(), line);
#else
    (void)explicit_dir;
    (void)error;
#endif
}

static void start_session(const std::filesystem::path& dir, const std::string& build, bool matched);

void cdal_session_start(const std::filesystem::path& dir, const std::string& build, bool matched) {
    int expected = 0;
    if (!g_started.compare_exchange_strong(expected, 1)) {
        while (g_started.load(std::memory_order_acquire) == 1) {
#ifdef _WIN32
            ::SwitchToThread();
#else
            std::this_thread::yield();
#endif
        }
        return;
    }
    try {
        start_session(dir, build, matched);
    } catch (...) {  // out of memory, or a folder that can't be read: the game goes on without what is left
    }
    int stuck = 1;  // it never got as far as running or deciding against it: no session, and nobody waits for one
    g_started.compare_exchange_strong(stuck, 3);
}

static void start_session(const std::filesystem::path& dir, const std::string& build, bool matched) {
#ifdef _WIN32
    std::error_code ec;
    // Not the game (crashpad_handler.exe loads mods too), or no CDAL folder to write in: no session.
    if (!game_process() || dir.empty() || !std::filesystem::is_directory(dir, ec) || dir.native().size() >= kPath - 32) {
        g_started.store(3, std::memory_order_release);
        return;
    }
    lock_session(-1);
    Session& s = g_session;
    std::memset(&s, 0, sizeof s);
    wcscpy_s(s.dir, dir.c_str());
    copy_text(s.build, sizeof s.build, build.c_str());
    s.matched = matched;
    s.pid = ::GetCurrentProcessId();
    timestamp(s.started, sizeof s.started);
    s.state = "running";
    unlock_session();

    // The run before: one that still says running (or hung) never reached a normal exit or a crash note.
    const PreviousRun prev = read_previous_run(dir);
    // Unless it still runs: a second copy of the game is starting next to it. That session's files
    // stay as they are (no rotation, no run history, no session-prev.json), and this copy keeps no
    // session record of its own, only this line.
    if (previous_still_running(prev)) {
        char line[400];
        std::snprintf(line, sizeof line,
                      "session start skipped: the game is already running as pid %s (its session started %s); this "
                      "second copy (pid %lu) keeps no session record, so that session's files stay as they are",
                      prev.pid.c_str(), prev.started.c_str(), s.pid);
        write_log_line(s.dir, line);
        g_started.store(3);
        return;
    }

    // The run before goes into runs\<start>-<pid>\ first, while its session.json and its part of
    // hooks.log are still where it left them (src/cdal_runs.cpp; the only part that uses the heap).
    // Only the copies happen here; hashing waits until the session runs (below).
    const CdalKeptRun kept = cdal_session_keep_previous_run(dir);

    wchar_t a[kPath], b[kPath];
    bool rotated = false;
    if (join(a, s.dir, L"hooks.log") && join(b, s.dir, L"hooks.old.log") && file_size(a) > 1024 * 1024)
        rotated = ::MoveFileExW(a, b, MOVEFILE_REPLACE_EXISTING) != FALSE;
    prune_notes(dir, L"exit-");
    bool had_prev = false;
    if (join(a, s.dir, L"session.json") && join(b, s.dir, L"session-prev.json"))
        had_prev = ::MoveFileExW(a, b, MOVEFILE_REPLACE_EXISTING) != FALSE;

    pin_self();  // the writer thread and the crash filter run code in this module from now on
    lock_session(-1);
    write_session_json();
    unlock_session();
    g_started.store(2, std::memory_order_release);

    char line[512];
    std::snprintf(line, sizeof line,
                  "session start: cdal.dll %s (C API %u), game build %s (%s), pid %lu%s%s", CDAL_VERSION_STRING,
                  CDAL_API_VERSION, s.build, matched ? "database matches exactly" : "no exact database match", s.pid,
                  rotated ? "; the old log is now hooks.old.log" : "",
                  had_prev ? "; the last session is in session-prev.json" : "");
    write_log_line(s.dir, line);
    if (prev.unclean) {
        const std::string why =
            prev.state == "hung"
                ? "was hung (see its hang note) and then closed from outside"
                : "ended without a clean exit and without a note: it was closed from outside (Task Manager, a kill), "
                  "the PC stopped, or it ended in a way CDAL can't see";
        std::string text = "the previous session (pid " + prev.pid + ", started " + prev.started + ") " + why;
        if (!prev.last_line.empty()) text += "; its last line: " + prev.last_line;
        cdal_session_log(dir, text);
    }
    scan_duplicate_modules(true);
    if (HANDLE t = ::CreateThread(nullptr, 0, &writer_thread, nullptr, 0, nullptr)) ::CloseHandle(t);
#ifdef CDAL_HAS_HOOKS
    cdal_runtime_arm_crash_notes();
#endif
    install_exit_capture();
    cdal_watchdog_start(dir);
#ifdef CDAL_HAS_HOOKS
    cdal_hook_times_start(dir);
#endif
    // The kept run's hashes, run.json and pruning, now that other threads' hooks are counted again.
    const std::string kept_line = cdal_session_finish_kept_run(dir, kept);
    if (!kept_line.empty()) write_log_line(s.dir, kept_line.c_str());
#else
    (void)dir;
    (void)build;
    (void)matched;
    g_started.store(3);  // the session record is Windows-only
#endif
}

#ifdef _WIN32
// ---------------------------------------------------------------------------
// Exit notes and the end of the session. Two ways out reach this code:
//  - ExitProcess: DLL_PROCESS_DETACH (DllMain below). Every other thread is gone and may have died
//    holding the heap lock or the session's flag; this thread holds the loader lock.
//  - TerminateProcess or NtTerminateProcess on this process (the game's own Exit does this, and skips
//    DLL shutdown): CDAL's hooks on both (install_exit_capture), before the call. Every other thread
//    still runs, and one may hold the loader lock or the session's flag for a moment.
// Both are heap-free and never take the loader lock: modules come from the PEB (K32EnumProcessModules,
// K32GetModuleFileNameExW), as in the hang watchdog. If a mod (not the game, not Windows, not CDAL) is
// the nearest caller, CDAL/exit-<time>-<pid>.txt names it and the other mods on that thread.
// ---------------------------------------------------------------------------
namespace {

struct ExitModule {
    std::uintptr_t base, end;
    char name[96];
    bool system;  // in the Windows folder
    bool game;    // the main module, or a DLL it imports (steam_api64.dll, sentry.dll): the game's own
    int hits;     // return addresses on this thread's stack
    std::size_t first;  // offset of the nearest one, for "nearest first"
};
constexpr int kExitModules = 512;
ExitModule g_exit_mods[kExitModules];
int g_nexit_mods = 0;
HMODULE g_exit_handles[kExitModules];

// The main module's imports and delay imports, lower-case file names, read at session start.
constexpr int kGameDlls = 96;
char g_game_dlls[kGameDlls][64];
int g_ngame_dlls = 0;

void add_game_dll(const char* name) {
    if (g_ngame_dlls == kGameDlls || !name || !*name) return;
    for (int i = 0; i < g_ngame_dlls; ++i)
        if (same_name(g_game_dlls[i], name)) return;
    copy_text(g_game_dlls[g_ngame_dlls++], sizeof g_game_dlls[0], name);
}

// The DLLs the game loads by itself: a call from one of them is the game's, not a mod's. An ASI
// loader's proxy DLL (winmm.dll, dinput8.dll) is one too: it loads mods, it doesn't close the game.
void read_game_dlls() {
    const HMODULE main = ::GetModuleHandleW(nullptr);
    if (!main) return;
    MODULEINFO mi{};
    if (!::K32GetModuleInformation(::GetCurrentProcess(), main, &mi, sizeof mi) || !mi.SizeOfImage) return;
    const std::size_t img_size = mi.SizeOfImage;
    const auto* base = reinterpret_cast<const std::uint8_t*>(main);
    if (img_size < sizeof(IMAGE_DOS_HEADER)) return;
    const auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(base);
    if (dos->e_magic != IMAGE_DOS_SIGNATURE || dos->e_lfanew < 0) return;
    const auto lfanew = static_cast<std::size_t>(dos->e_lfanew);
    if (lfanew + sizeof(IMAGE_NT_HEADERS64) > img_size) return;
    const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS64*>(base + lfanew);
    if (nt->Signature != IMAGE_NT_SIGNATURE || nt->OptionalHeader.Magic != IMAGE_NT_OPTIONAL_HDR64_MAGIC) return;
    auto in_img = [&](std::uint32_t rva, std::size_t bytes) {
        return rva != 0 && static_cast<std::size_t>(rva) < img_size && bytes <= img_size - static_cast<std::size_t>(rva);
    };
    if (nt->OptionalHeader.NumberOfRvaAndSizes > IMAGE_DIRECTORY_ENTRY_IMPORT) {
        const auto& imp = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT];
        if (imp.VirtualAddress && in_img(imp.VirtualAddress, sizeof(IMAGE_IMPORT_DESCRIPTOR))) {
            const std::size_t max_off = (imp.Size ? (std::min)(static_cast<std::size_t>(imp.Size), img_size - imp.VirtualAddress)
                                                  : img_size - imp.VirtualAddress);
            for (std::size_t off = 0; off + sizeof(IMAGE_IMPORT_DESCRIPTOR) <= max_off; off += sizeof(IMAGE_IMPORT_DESCRIPTOR)) {
                const auto* d = reinterpret_cast<const IMAGE_IMPORT_DESCRIPTOR*>(base + imp.VirtualAddress + off);
                if (!d->Name) break;
                if (in_img(d->Name, 1)) add_game_dll(reinterpret_cast<const char*>(base + d->Name));
            }
        }
    }
    if (nt->OptionalHeader.NumberOfRvaAndSizes > IMAGE_DIRECTORY_ENTRY_DELAY_IMPORT) {
        const auto& delay = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_DELAY_IMPORT];
        if (delay.VirtualAddress && in_img(delay.VirtualAddress, sizeof(IMAGE_DELAYLOAD_DESCRIPTOR))) {
            const std::size_t max_off = (delay.Size ? (std::min)(static_cast<std::size_t>(delay.Size), img_size - delay.VirtualAddress)
                                                    : img_size - delay.VirtualAddress);
            for (std::size_t off = 0; off + sizeof(IMAGE_DELAYLOAD_DESCRIPTOR) <= max_off; off += sizeof(IMAGE_DELAYLOAD_DESCRIPTOR)) {
                const auto* d = reinterpret_cast<const IMAGE_DELAYLOAD_DESCRIPTOR*>(base + delay.VirtualAddress + off);
                if (!d->DllNameRVA) break;
                if (d->Attributes.RvaBased && in_img(d->DllNameRVA, 1))
                    add_game_dll(reinterpret_cast<const char*>(base + d->DllNameRVA));
            }
        }
    }
}

void refresh_exit_modules() {
    g_nexit_mods = 0;
    const HANDLE self = ::GetCurrentProcess();
    DWORD bytes = 0;
    if (!::K32EnumProcessModules(self, g_exit_handles, sizeof g_exit_handles, &bytes)) return;
    const HMODULE main = ::GetModuleHandleW(nullptr);
    wchar_t windows[MAX_PATH];
    const UINT wlen = ::GetWindowsDirectoryW(windows, MAX_PATH);
    int n = static_cast<int>(bytes / sizeof(HMODULE));
    if (n > kExitModules) n = kExitModules;
    for (int i = 0; i < n; ++i) {
        MODULEINFO mi{};
        wchar_t path[MAX_PATH];
        if (!::K32GetModuleInformation(self, g_exit_handles[i], &mi, sizeof mi)) continue;
        const DWORD len = ::K32GetModuleFileNameExW(self, g_exit_handles[i], path, MAX_PATH);  // the PEB: no loader lock
        if (!len || len >= MAX_PATH) continue;
        ExitModule& m = g_exit_mods[g_nexit_mods++];
        m.base = reinterpret_cast<std::uintptr_t>(mi.lpBaseOfDll);
        m.end = m.base + mi.SizeOfImage;
        m.system = wlen && wlen < MAX_PATH && len > wlen &&
                   (path[wlen] == L'\\' || path[wlen] == L'/') &&
                   _wcsnicmp(path, windows, wlen) == 0;
        m.hits = 0;
        m.first = SIZE_MAX;
        const wchar_t* file = path;
        for (const wchar_t* p = path; *p; ++p)
            if (*p == L'\\' || *p == L'/') file = p + 1;
        std::memset(m.name, 0, sizeof m.name);
        if (::WideCharToMultiByte(CP_UTF8, 0, file, -1, m.name, sizeof m.name - 1, nullptr, nullptr) <= 0) {
            std::size_t j = 0;
            for (; file[j] && j + 1 < sizeof m.name; ++j)
                m.name[j] = (file[j] >= 0x20 && file[j] < 0x7F) ? static_cast<char>(file[j]) : '?';
            m.name[j] = '\0';
        }
        m.name[sizeof m.name - 1] = '\0';
        m.game = g_exit_handles[i] == main;
        for (int g = 0; g < g_ngame_dlls && !m.game; ++g) m.game = same_name(m.name, g_game_dlls[g]);
    }
}

bool exit_page_readable(std::uintptr_t addr) {
    MEMORY_BASIC_INFORMATION mbi{};
    if (!::VirtualQuery(reinterpret_cast<LPCVOID>(addr), &mbi, sizeof mbi)) return false;
    if (mbi.State != MEM_COMMIT) return false;
    if (mbi.Protect & (PAGE_NOACCESS | PAGE_GUARD)) return false;
    constexpr DWORD kRead = PAGE_READONLY | PAGE_READWRITE | PAGE_WRITECOPY |
                            PAGE_EXECUTE_READ | PAGE_EXECUTE_READWRITE | PAGE_EXECUTE_WRITECOPY;
    return (mbi.Protect & kRead) != 0;
}

bool exit_code_executable(std::uintptr_t addr) {
    MEMORY_BASIC_INFORMATION mbi{};
    if (!::VirtualQuery(reinterpret_cast<LPCVOID>(addr), &mbi, sizeof mbi)) return false;
    if (mbi.State != MEM_COMMIT) return false;
    if (mbi.Protect & (PAGE_NOACCESS | PAGE_GUARD)) return false;
    constexpr DWORD kExec = PAGE_EXECUTE | PAGE_EXECUTE_READ | PAGE_EXECUTE_READWRITE | PAGE_EXECUTE_WRITECOPY;
    return (mbi.Protect & kExec) != 0;
}

ExitModule* exit_module_at(std::uintptr_t a) {
    for (int i = 0; i < g_nexit_mods; ++i)
        if (a >= g_exit_mods[i].base && a < g_exit_mods[i].end) return &g_exit_mods[i];
    return nullptr;
}

template <class T>
bool read_exit_self(std::uintptr_t addr, T& out) {
    SIZE_T got = 0;
    return ::ReadProcessMemory(::GetCurrentProcess(), reinterpret_cast<const void*>(addr), &out, sizeof(T), &got) &&
           got == sizeof(T);
}

// Lock-free .pdata lookup inside g_exit_mods (no ntdll function-table lock, no loader lock).
bool lookup_exit_pdata(std::uintptr_t pc, std::uintptr_t& out_base, RUNTIME_FUNCTION& out_rf) {
    const ExitModule* m = exit_module_at(pc);
    if (!m || pc < m->base || pc >= m->end) return false;
    const std::uint64_t mod_size = m->end - m->base;
    IMAGE_DOS_HEADER dos{};
    if (!read_exit_self(m->base, dos) || dos.e_magic != IMAGE_DOS_SIGNATURE || dos.e_lfanew < 0) return false;
    const auto lfanew = static_cast<std::uint64_t>(dos.e_lfanew);
    if (lfanew + sizeof(IMAGE_NT_HEADERS64) > mod_size) return false;
    IMAGE_NT_HEADERS64 nt{};
    if (!read_exit_self(m->base + lfanew, nt)) return false;
    if (nt.Signature != IMAGE_NT_SIGNATURE || nt.OptionalHeader.Magic != IMAGE_NT_OPTIONAL_HDR64_MAGIC) return false;
    if (nt.OptionalHeader.NumberOfRvaAndSizes <= IMAGE_DIRECTORY_ENTRY_EXCEPTION) return false;
    const auto& dir = nt.OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_EXCEPTION];
    if (!dir.VirtualAddress || dir.Size < sizeof(RUNTIME_FUNCTION)) return false;
    const std::uint64_t dir_va = dir.VirtualAddress;
    const std::uint64_t dir_sz = dir.Size;
    if (dir_va > mod_size || dir_sz > mod_size - dir_va) return false;
    const std::size_t count = static_cast<std::size_t>(dir_sz / sizeof(RUNTIME_FUNCTION));
    const auto rva = static_cast<DWORD>(pc - m->base);
    std::size_t lo = 0, hi = count;
    while (lo < hi) {
        const std::size_t mid = lo + (hi - lo) / 2;
        RUNTIME_FUNCTION rf{};
        if (!read_exit_self(m->base + dir_va + static_cast<std::uint64_t>(mid) * sizeof(RUNTIME_FUNCTION), rf))
            return false;
        if (rf.EndAddress <= rva) lo = mid + 1;
        else hi = mid;
    }
    if (lo == count) return false;
    RUNTIME_FUNCTION rf{};
    if (!read_exit_self(m->base + dir_va + static_cast<std::uint64_t>(lo) * sizeof(RUNTIME_FUNCTION), rf)) return false;
    if (rf.BeginAddress > rva) return false;
    // If bit 0 is set, resolve indirect RUNTIME_FUNCTION cleanly for RtlVirtualUnwind.
    for (int hop = 0; hop < 8 && (rf.UnwindData & 1u); ++hop) {
        const std::uint64_t rf_at = rf.UnwindData & ~1u;
        if (rf_at > mod_size || sizeof(RUNTIME_FUNCTION) > mod_size - rf_at) return false;
        if (!read_exit_self(m->base + rf_at, rf)) return false;
    }
    if (rf.UnwindData & 1u) return false;
    out_base = m->base;
    out_rf = rf;
    return true;
}

const ExitModule* find_closer_via_unwind(const ExitModule* self) {
    CONTEXT ctx{};
    ::RtlCaptureContext(&ctx);
    void* handler_data = nullptr;
    ULONG64 establisher = 0;
    for (int depth = 0; depth < 64; ++depth) {
        const auto pc = static_cast<std::uintptr_t>(ctx.Rip);
        if (!pc) break;
        const ExitModule* m = exit_module_at(pc);
        if (depth > 0 && m && m != self && !m->system && exit_code_executable(pc)) return m;
        std::uintptr_t base = 0;
        RUNTIME_FUNCTION rf{};
        if (!lookup_exit_pdata(pc, base, rf)) break;
        ::RtlVirtualUnwind(UNW_FLAG_NHANDLER, static_cast<DWORD64>(base), static_cast<DWORD64>(pc), &rf, &ctx,
                           &handler_data, &establisher, nullptr);
        if (!ctx.Rip || !ctx.Rsp) break;
    }
    return nullptr;
}

// Writes the exit note if a mod is the nearest caller of `via`, and returns that mod's file name, or
// null when the game closed itself (no note). Caller holds the session's flag, or every other thread
// is gone. code_known: code is the exit code.
const char* write_exit_note(const char* via, bool code_known, DWORD code, bool* appended_note = nullptr) {
    if (appended_note) *appended_note = false;
    refresh_exit_modules();
    const ExitModule* self = exit_module_at(reinterpret_cast<std::uintptr_t>(&write_exit_note));
    const auto main_base = reinterpret_cast<std::uintptr_t>(::GetModuleHandleW(nullptr));
    const auto* tib = reinterpret_cast<const NT_TIB*>(::NtCurrentTeb());
    volatile std::uintptr_t here = 0;
    std::uintptr_t lo = reinterpret_cast<std::uintptr_t>(&here) & ~std::uintptr_t{7};
    std::uintptr_t hi = reinterpret_cast<std::uintptr_t>(tib->StackBase);
    if (hi <= lo || hi - lo > 512 * 1024) hi = lo + 512 * 1024;
    int nmods = 0;
    for (std::uintptr_t p = lo; p + 8 <= hi; p += 8) {
        if ((p == lo || (p & 0xFFF) == 0) && !exit_page_readable(p)) break;
        const std::uintptr_t v = *reinterpret_cast<const std::uintptr_t*>(p);
        ExitModule* m = exit_module_at(v);
        if (!m || m == self || m->system || m->base == main_base) continue;
        if (!m->hits++) {
            m->first = p - lo;
            ++nmods;
        }
    }
    if (!nmods) return nullptr;  // only the game and Windows: the game closed itself
    const ExitModule* closer = find_closer_via_unwind(self);
    if (!closer || closer->game) return nullptr;

    SYSTEMTIME t;
    ::GetLocalTime(&t);
    char name[64];
    std::snprintf(name, sizeof name, "exit-%04u%02u%02u-%02u%02u%02u-%lu.txt", t.wYear, t.wMonth, t.wDay, t.wHour,
                  t.wMinute, t.wSecond, ::GetCurrentProcessId());
    wchar_t wname[64], path[kPath];
    ::MultiByteToWideChar(CP_UTF8, 0, name, -1, wname, 64);
    if (!join(path, g_session.dir, wname)) return closer->name;
    HANDLE h = ::CreateFileW(path, GENERIC_WRITE, FILE_SHARE_READ, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) return closer->name;
    auto line = [&](const char* text) {
        DWORD done = 0;
        ::WriteFile(h, text, static_cast<DWORD>(std::strlen(text)), &done, nullptr);
        ::WriteFile(h, "\r\n", 2, &done, nullptr);
    };
    char buf[512];
    line("CDAL exit note");
    std::snprintf(buf, sizeof buf, "Written %04u-%02u-%02u %02u:%02u:%02u by cdal.dll %s on game build %s.", t.wYear, t.wMonth,
                  t.wDay, t.wHour, t.wMinute, t.wSecond, CDAL_VERSION_STRING, g_session.build);
    line(buf);
    line("The game closed without a crash, and mods were on the thread that closed it. It can point at suspects,");
    line("not prove who closed the game: a mod may only be on the way. Attach it to bug reports.");
    line("");
    if (code_known)
        std::snprintf(buf, sizeof buf, "Exit: thread %lu, through %s, exit code %lu (0x%08lX)", ::GetCurrentThreadId(), via, code, code);
    else
        std::snprintf(buf, sizeof buf, "Exit: thread %lu, through %s", ::GetCurrentThreadId(), via);
    line(buf);
    std::snprintf(buf, sizeof buf, "Closed by: %s (the nearest caller of %s that isn't Windows or CDAL)", closer->name, via);
    line(buf);
    line("");
    line("Mods and other DLLs on the exiting thread's stack (nearest first, game, Windows and CDAL left out):");
    for (std::size_t after = 0;;) {  // nearest first, by each module's nearest return address
        const ExitModule* next = nullptr;
        for (int i = 0; i < g_nexit_mods; ++i) {
            const ExitModule& m = g_exit_mods[i];
            if (!m.hits || m.first < after) continue;
            if (!next || m.first < next->first) next = &m;
        }
        if (!next) break;
        std::snprintf(buf, sizeof buf, "  %s (%d return address%s)", next->name, next->hits, next->hits == 1 ? "" : "es");
        line(buf);
        after = next->first + 1;
    }
    struct Ctx {
        decltype(line)* out;
    } ctx{&line};
    auto emit = [](void* c, const char* l) {
        char b[600];
        std::snprintf(b, sizeof b, "  %s", l);
        (*static_cast<Ctx*>(c)->out)(b);
    };
    line("");
    line("Features that are off (reported by mods, or a require() that failed):");
    if (!features_off_locked(emit, &ctx)) line("  none");  // the caller holds the lock
    struct DupCtx {
        decltype(line)* out;
        bool header = false;
    } dup_ctx{&line, false};
    duplicates_locked(
        [](void* c, const char* l) {
            auto* dc = static_cast<DupCtx*>(c);
            if (!dc->header) {
                dc->header = true;
                (*dc->out)("");
                (*dc->out)("Duplicate loaded modules (remove one copy so its hooks do not run twice):");
            }
            char b[600];
            std::snprintf(b, sizeof b, "  %s", l);
            (*dc->out)(b);
        },
        &dup_ctx);
    line("");
    line("Last lines of hooks.log, oldest first:");
    if (!cdal_session_timeline(30, emit, &ctx)) line("  none");
    ::FlushFileBuffers(h);
    ::CloseHandle(h);

    std::snprintf(buf, sizeof buf, "note written: %s", name);
    write_log_line(g_session.dir, buf);
    if (g_session.nnotes < kNotes) {
        copy_text(g_session.notes[g_session.nnotes++], sizeof g_session.notes[0], name);
        if (appended_note) *appended_note = true;
    }
    return closer->name;
}

// Set once the end of the session is written (by either way out), so it is written once.
std::atomic<bool> g_end_written{false};
std::atomic<bool> g_error_exit_logged{false};
bool g_last_exit_appended_note = false;

// "session end: ..." in hooks.log. Caller holds the session's flag (or nothing else runs).
void log_session_end(const char* closer, const char* via, bool code_known, DWORD code) {
    char line[256];
    char exit_code[48] = "";
    if (code_known) std::snprintf(exit_code, sizeof exit_code, ", exit code %lu", code);
    if (closer)
        std::snprintf(line, sizeof line, "session end: closed by %s through %s%s (see the exit note)", closer, via, exit_code);
    else
        std::snprintf(line, sizeof line, "session end: the game closed itself through %s%s", via, exit_code);
    write_log_line(g_session.dir, line);
}

bool error_code(DWORD code) { return (code & 0xC0000000u) == 0xC0000000u; }

#ifdef CDAL_HAS_HOOKS
// The game is ending itself through TerminateProcess or NtTerminateProcess. Returns true if this
// call recorded "exited" (so a termination that fails can take it back).
bool record_self_end(const char* via, DWORD code) {
    if (!running()) return false;
    const bool locked = lock_session(500);
    if (!locked) {
        write_log_line(g_session.dir, "session end: session lock busy; skipping session.json update");
        return false;
    }
    if (g_end_written.load(std::memory_order_acquire) || std::strcmp(g_session.state, "running") != 0) {
        unlock_session();
        return false;
    }
    bool recorded = false;
    if (error_code(code)) {
        if (!g_error_exit_logged.exchange(true)) {
            char line[256];
            std::snprintf(line, sizeof line,
                          "session end: the game ends itself through %s with exit code 0x%08lX, an error code (a crash "
                          "handler does that), so it isn't recorded as a clean exit",
                          via, code);
            write_log_line(g_session.dir, line);
        }
        write_session_json();
    } else {
        g_end_written.store(true, std::memory_order_release);
        g_last_exit_appended_note = false;
        const char* closer = write_exit_note(via, true, code, &g_last_exit_appended_note);
        g_session.state = "exited";
        log_session_end(closer, via, true, code);
        write_session_json();
        recorded = true;
    }
    unlock_session();
    return recorded;
}

// The termination returned, so it failed (or a mod's hook later in the chain stopped it): the game runs on.
void undo_self_end(const char* via, unsigned long result) {
    const bool locked = lock_session(500);
    if (!locked) return;
    if (std::strcmp(g_session.state, "exited") == 0) g_session.state = "running";
    if (g_last_exit_appended_note && g_session.nnotes > 0) {
        --g_session.nnotes;
        g_last_exit_appended_note = false;
    }
    char line[200];
    std::snprintf(line, sizeof line, "session end taken back: %s on this process returned (0x%08lX), so the game runs on",
                  via, result);
    write_log_line(g_session.dir, line);
    write_session_json();
    g_end_written.store(false, std::memory_order_release);
    unlock_session();
}

// A handle to this process: the pseudo-handle, or a real one whose process id is ours. Not 0:
// RtlExitUserProcess (ExitProcess) first calls NtTerminateProcess(0, code) to end the other threads,
// and then runs DLL shutdown, where DllMain writes the end.
bool this_process(HANDLE h) {
    if (h == ::GetCurrentProcess()) return true;
    if (!h) return false;
    const DWORD saved = ::GetLastError();
    const bool mine = ::GetProcessId(h) == ::GetCurrentProcessId();
    ::SetLastError(saved);
    return mine;
}

using TerminateProcessFn = BOOL(WINAPI*)(HANDLE, UINT);
using NtTerminateProcessFn = LONG(NTAPI*)(HANDLE, LONG);
void* g_terminate_next = nullptr;
void* g_nt_terminate_next = nullptr;

BOOL WINAPI terminate_detour(HANDLE process, UINT code) {
    const bool mine = this_process(process) && record_self_end("TerminateProcess", code);
    const BOOL ok = reinterpret_cast<TerminateProcessFn>(g_terminate_next)(process, code);
    if (mine) undo_self_end("TerminateProcess", ok ? 0 : ::GetLastError());  // only reached if the game runs on
    return ok;
}

LONG NTAPI nt_terminate_detour(HANDLE process, LONG status) {
    const bool mine = this_process(process) && record_self_end("NtTerminateProcess", static_cast<DWORD>(status));
    const LONG r = reinterpret_cast<NtTerminateProcessFn>(g_nt_terminate_next)(process, status);
    if (mine) undo_self_end("NtTerminateProcess", static_cast<unsigned long>(r));
    return r;
}
#endif

// At session start, with no lock held: hooks on kernelbase!TerminateProcess (kernel32's export jumps
// there) and ntdll!NtTerminateProcess (what every way out ends in; also catches a direct call). Through
// CDAL's own hook manager, first in the chain, so a mod that hooks either through CDAL shares the chain.
void install_exit_capture() {
    read_game_dlls();
#ifdef CDAL_HAS_HOOKS
    const auto at = [](const wchar_t* dll, const char* fn) {
        const HMODULE m = ::GetModuleHandleW(dll);
        return m ? reinterpret_cast<std::uintptr_t>(::GetProcAddress(m, fn)) : std::uintptr_t{0};
    };
    const bool a = cdal_runtime_hook_internal(at(L"kernelbase.dll", "TerminateProcess"), "TerminateProcess",
                                              reinterpret_cast<void*>(&terminate_detour), &g_terminate_next);
    const bool b = cdal_runtime_hook_internal(at(L"ntdll.dll", "NtTerminateProcess"), "NtTerminateProcess",
                                              reinterpret_cast<void*>(&nt_terminate_detour), &g_nt_terminate_next);
    write_log_line(g_session.dir,
                   a && b   ? "exit capture on: the game ending itself (TerminateProcess, NtTerminateProcess) is recorded in session.json"
                   : a || b ? "exit capture: only one of TerminateProcess and NtTerminateProcess could be hooked (see above)"
                            : "exit capture off: TerminateProcess and NtTerminateProcess could not be hooked (see above)");
#endif
}

}  // namespace

// At process exit every other thread is gone (the writer may have died holding the lock), so the
// last state is written without waiting. FreeLibrary never gets here once a session runs: it pins.
extern "C" BOOL WINAPI DllMain(HINSTANCE, DWORD reason, LPVOID reserved) {
    if (reason == DLL_PROCESS_DETACH && reserved && running() && !g_end_written.exchange(true)) {
        const bool locked = lock_session(0);
        if (std::strcmp(g_session.state, "running") == 0) {
            DWORD code = 0;
            const bool known = ::GetExitCodeProcess(::GetCurrentProcess(), &code) && code != STILL_ACTIVE;
            if (known && error_code(code)) {
                if (!g_error_exit_logged.exchange(true)) {
                    char line[256];
                    std::snprintf(line, sizeof line,
                                  "session end: ExitProcess finished with exit code 0x%08lX, an error code, so it isn't recorded as a clean exit",
                                  code);
                    write_log_line(g_session.dir, line);
                }
            } else {
                const char* closer = write_exit_note("ExitProcess", known, code);
                g_session.state = "exited";
                log_session_end(closer, "ExitProcess", known, code);
            }
            write_session_json();
        }
        if (locked) unlock_session();
    }
    return TRUE;
}
#endif
