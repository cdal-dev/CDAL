// Internal to cdal.dll: shared between the C ABI translation units.
// SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0
#pragma once
#include "cdal/cdal.h"
#include "cdal/cdal.hpp"
#ifdef CDAL_HAS_HOOKS
#include "cdal/hooks.h"
#endif

#include <shared_mutex>

// The process-wide database, held for reading: cdal_reinit waits until this is gone. Keep it no
// longer than needed, and never take a second one (or the hook mutex) while holding it.
struct RuntimeLibrary {
    std::shared_lock<std::shared_mutex> lock;
    cdal::Library* lib = nullptr;
    cdal::Library* operator->() const { return lib; }
    explicit operator bool() const { return lib != nullptr; }
};

// Initialised on first use; empty if no database could be loaded.
// Never changes the calling thread's last error.
RuntimeLibrary cdal_runtime_library();

// Sets the calling thread's cdal_last_error() text.
void cdal_runtime_set_error(std::string msg);

// For the catch (...) of an export: turns the exception in flight into the thread's last error.
cdal_result cdal_runtime_caught() noexcept;

// Zero-heap thread-local crash context breadcrumb recorded on cdal_set_crash_context().
void cdal_runtime_set_crash_context(const char* context) noexcept;
const char* cdal_runtime_crash_context() noexcept;

#ifdef CDAL_HAS_HOOKS
// The bytes CDAL's hooks and patches replaced, each with the game's own bytes (null if none yet).
// Takes only its own lock, so the scanner may call it while it holds the database.
std::shared_ptr<const std::vector<cdal::HookedBytes>> cdal_runtime_hooked_bytes();

// Arms crash notes now, without waiting for the first hook. Takes the hook mutex, then the
// database: call it with neither held.
void cdal_runtime_arm_crash_notes();

// A function hook cdal.dll places for itself on a Windows function (the session's exit capture):
// owner "CDAL", first in the chain, in hooks.log like any hook but not counted in session.json.
// Takes the hook mutex: call it with no lock held. name must outlive the process (a literal).
bool cdal_runtime_hook_internal(std::uintptr_t target, const char* name, void* detour, void** original);
// A mid hook cdal.dll places for itself (the watchdog's Game::Update frame signal): owner "CDAL",
// first in the chain, in hooks.log like any hook but not counted in session.json.
bool cdal_runtime_hook_mid_internal(std::uintptr_t target, std::uint32_t id, const char* name, cdal_mid_fn fn,
                                    void* user);

// Every hook that is or was measured, with its numbers, for CDAL/hook-times.txt. Takes the hook mutex.
struct CdalHookTimes {
    cdal_hook_handle handle;
    const char* owner;  // stays valid
    std::string place;  // the ID's name, or the address
    const char* kind;
    cdal_hook_stats stats;
};
std::vector<CdalHookTimes> cdal_runtime_hook_times();
// Reads the switch file CDAL/hook-timing.on and, if it is there, starts measuring and a thread that writes
// CDAL/hook-times.txt every 10 seconds. Once, by the session, in the game. Call with no lock held.
void cdal_hook_times_start(const std::filesystem::path& dir);

// For hang notes (src/cdal_watchdog.cpp). Never waits: the stuck thread may hold the hook mutex.
bool cdal_runtime_hooks_try_lock();
void cdal_runtime_hooks_unlock();
// Module name and base for an address, from the watchdog's own table, and whether that module is on
// the stuck thread's stack; null when no module holds it. Never takes the loader lock.
using CdalNameOf = const char* (*)(void* names, std::uintptr_t addr, std::uintptr_t* base, bool* on_stack);
// Whether a hook's detour or callback (its first byte) is the function a return address on the stuck
// thread's stack (or its instruction pointer) is in. Never takes the loader lock.
using CdalCodeOnStack = bool (*)(void* names, std::uintptr_t code);
// Heap-free: every site, its chain and every patch, one line each; '<<' on a hook whose code is on the
// stuck stack (code_on_stack). Caller holds the hook mutex.
int cdal_runtime_hooks_describe(CdalNameOf name_of, CdalCodeOnStack code_on_stack, void* names,
                                void (*emit)(void*, const char*), void* ctx);
// Lock-free: each thread inside a mid hook callback now, with the hook's owner and site.
int cdal_runtime_callbacks_running(void (*emit)(void*, unsigned long tid, const char* owner, std::uintptr_t site),
                                   void* ctx);
#endif

// The session record (src/cdal_session.cpp): hooks.log, its timeline and session.json.
// None of these take the database or the hook mutex; they may be called with either held.

// Starts the session once per process, in the game only (CrimsonDesert.exe, or any process with
// CDAL_SESSION_ANY_PROCESS=1 for tests): rotates hooks.log over 1 MB to hooks.old.log, moves
// session.json to session-prev.json, writes the session line, then arms crash notes. Call it
// with no lock held, after the first successful init.
void cdal_session_start(const std::filesystem::path& dir, const std::string& build, bool matched);

// Logs an early cdal_init failure once per process to hooks.log in the game process
// (or when CDAL_SESSION_ANY_PROCESS=1), so the report tool explains why no session started.
void cdal_session_init_failed(const std::filesystem::path& explicit_dir, const std::string& error);

// Run history (src/cdal_runs.cpp), in two steps, both called only by cdal_session_start. They use the
// heap and never throw.
// 1. Before session.json moves and hooks.log rotates: copies the old run's bsx.log (first: BSX starts it
//    again once its own cdal_init returns), session.json, its part of hooks.log and its notes into
//    <dir>/runs/<start>-<pid>/. Cheap, because the session isn't running yet.
// 2. Once the new session runs: binaries.json (hashing), run.json (last) and pruning. Returns the
//    hooks.log line saying so, or "" when step 1 kept nothing.
struct CdalKeptRun {
    std::filesystem::path folder;  // empty: nothing kept
    std::string name, session, started, pid, log_from, bsx_state;
    std::vector<std::string> copied, missing;
};
CdalKeptRun cdal_session_keep_previous_run(const std::filesystem::path& dir);
std::string cdal_session_finish_kept_run(const std::filesystem::path& dir, const CdalKeptRun& kept);

// True until cdal_session_start has run (or decided this process gets no session). Lock-free.
bool cdal_session_pending();

// For the hook entry points (src/cdal_hooks.cpp): initialises on first use and starts the session.
// Call with no lock held. Never changes the calling thread's last error.
void cdal_runtime_begin();

// Appends "<time>  <line>" to <dir>/hooks.log and to the timeline (only the timeline if dir is empty).
void cdal_session_log(const std::filesystem::path& dir, const std::string& line);

// Heap-free, for the note writers: a line to the session's hooks.log and the timeline.
void cdal_session_log_heap_free(const char* line);

// Heap-free and lock-free: calls emit with each of the last max_lines timeline lines, oldest first.
// Returns how many it emitted.
int cdal_session_timeline(int max_lines, void (*emit)(void* ctx, const char* line), void* ctx);

// What session.json counts. Module is the file name of the mod's code, never a path.
void cdal_session_hook_placed(const char* module, const char* owner);
void cdal_session_hook_refused(const char* module, const char* owner);
void cdal_session_hook_removed(const char* module);
void cdal_session_foreign_hook(const char* module);

// The feature table (C API 6, extended in API 9), kept with the session but in every process.
// Fixed-size, so the note writers can read it without the heap.
struct CdalFeatureRow {
    char module[96];
    char owner[64];
    char feature[64];  // "" for a failed require() outside a reported feature
    std::uint32_t state;  // CDAL_FEATURE_ON / CDAL_FEATURE_OFF
    char reason[240];
    std::uint64_t ids;  // hash of the sorted ID set, 0 if none was given
    std::uint32_t error_code;  // CDAL_FEATURE_ERR_*
};

enum class CdalFeatureUpdate { Unchanged, Updated, Full };

// Records a feature report. An automatic row (a failed require, feature "") is added once per module
// and ID set; a named report replaces the automatic row with the same module and IDs.
CdalFeatureUpdate cdal_session_feature(const CdalFeatureRow& row);
const char* cdal_feature_error_name(std::uint32_t code);

// Lock-free: true while some failed require() has no name and is still off, so a successful one
// may need to switch it back on (cdal_session_require_ok). Keeps the success path cheap.
bool cdal_session_has_unnamed_off();
// A require() of the same module and ID set succeeded: an unnamed row that is off goes on.
// Returns true when one did, so the caller logs it.
bool cdal_session_require_ok(const char* module, std::uint64_t ids);
std::uint32_t cdal_session_feature_count();
bool cdal_session_feature_at(std::uint32_t index, CdalFeatureRow& out);

// Heap-free: calls emit with "owner / feature (module): reason" for each feature that is off.
int cdal_session_features_off(void (*emit)(void* ctx, const char* line), void* ctx);

// Heap-free: calls emit with "<file>: loaded from <loc0> and <loc1>" for each duplicate loaded module.
int cdal_session_duplicates(void (*emit)(void* ctx, const char* line), void* ctx);

// File name of the module holding addr ("" if none), never a path.
std::string cdal_runtime_module_name(std::uintptr_t addr);

// Heap-free: a note was written (file name only). Logs it, adds it to session.json and, if state is
// not null, sets the session's state ("crashed"), then writes session.json at once.
void cdal_session_note_written(const char* file_name, const char* state);

#ifdef _WIN32
// The session's folder (empty before a session), for the watchdog's notes. Stays valid.
const wchar_t* cdal_session_dir();
// Pre-hashes cdal.dll and BSX*.asi once at crash-note arm time (heap allowed, no new DLL imports).
std::string cdal_runs_self_sha12();
std::string cdal_runs_bsx_tag(const std::filesystem::path& cdal_dir);
#endif
// Heap-free and lock-free: the session's game build ("" before a session).
const char* cdal_session_build();
// Heap-free: sets the session's state ("running", "hung") and writes session.json now.
void cdal_session_set_state(const char* state);
// Heap-free: the longest time the game's window stopped answering this run, in seconds.
void cdal_session_window_stall(std::uint32_t seconds);
// Heap-free: the longest time Game::Update stopped running while the window answered, in seconds.
void cdal_session_frame_stall(std::uint32_t seconds);

// The hang watchdog (src/cdal_watchdog.cpp): started by cdal_session_start in the game, unless
// CDAL\hang-notes.off exists. Windows only.
void cdal_watchdog_start(const std::filesystem::path& dir);
// Frames the game drew since the watchdog's frame signal went on; 0 without it. Lock-free.
std::uint64_t cdal_watchdog_frames();
