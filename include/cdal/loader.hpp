// CDAL loader: finds cdal.dll, checks its version, and says why when it can't be used.
//
// For a mod that must start without CDAL, or that wants to tell the player to install or update it. A mod
// linked to cdal.lib the normal way doesn't load at all when cdal.dll is missing or too old, so it can't say so.
//
//   #define CDAL_SHARED
//   #include <cdal/cdal.hpp>
//   #include <cdal/hooks.hpp>
//   #include <cdal/loader.hpp>
//
//   // On a worker thread, before any other cdal:: or cdal_ call:
//   const auto runtime = cdal::loader::load({0, 9});         // this mod needs CDAL 0.9 or newer
//   if (!runtime) { log(runtime.message); return; }          // one plain sentence for the player
//   if (!cdal::init()) { log(cdal::last_error()); return; }  // then as always: init() and require()
//
// Link cdal.lib and delayimp.lib with /DELAYLOAD:cdal.dll, so that Windows looks for cdal.dll at the first call
// and not when the mod loads. Without cdal.lib, take each function by name instead:
//
//   const auto init = CDAL_FUNCTION(runtime, cdal_init);  // null when this cdal.dll doesn't have it
//
// A good result says that cdal.dll is there and new enough. It says nothing about the game build or any
// address: every feature still needs its own require().
//
// SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0
#pragma once

#include "cdal.h"
#include "hooks.h"

#include <cstdint>
#include <initializer_list>
#include <string>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

// The named function of a loaded cdal.dll with its type from cdal.h or hooks.h, or null.
#define CDAL_FUNCTION(runtime, name) ((runtime).function<decltype(&::name)>(#name))

namespace cdal::loader {

// {0, 9} is 0.9.0.
struct Version {
    unsigned first = 0, second = 0, third = 0;

    bool operator<(const Version& o) const {
        if (first != o.first) return first < o.first;
        if (second != o.second) return second < o.second;
        return third < o.third;
    }
    std::string str() const {
        return std::to_string(first) + "." + std::to_string(second) + "." + std::to_string(third);
    }
};

// The oldest cdal.dll load() accepts, whatever the mod asks for: the first with a race-free hook manager.
inline constexpr Version kOldest{0, 2, 1};

// Reads "0.9.2". Text after the third number, as in "0.11.0-dev", is ignored. False for anything else.
inline bool parse_version(const char* text, Version& out) {
    if (!text) return false;
    unsigned part[3] = {};
    for (int i = 0; i < 3; ++i) {
        if (*text < '0' || *text > '9') return false;
        while (*text >= '0' && *text <= '9') {
            part[i] = part[i] * 10 + static_cast<unsigned>(*text++ - '0');
            if (part[i] > 99999) return false;
        }
        if (i < 2 && *text++ != '.') return false;
    }
    out = {part[0], part[1], part[2]};
    return true;
}

enum class Status {
    NotFound,         // no cdal.dll in the game folder: CDAL isn't installed
    LoadFailed,       // Windows refused to load it; win32_error says why
    NotCdal,          // it isn't CDAL's cdal.dll, or its version can't be read
    TooOld,           // older than the mod needs
    MissingFunction,  // new enough, but without a function the mod listed
    Ok,
};

struct Runtime {
    Status status = Status::NotFound;
    std::string message;            // what is wrong and what the player can do; empty when Ok
    std::string version;            // the version found, "" when none could be read
    std::uint32_t api = 0;          // its cdal_api_version()
    std::wstring path;              // the file; it can hold the player's name, so think before logging it
    unsigned long win32_error = 0;  // for LoadFailed
    void* module = nullptr;         // the HMODULE, only when Ok; stays loaded until the game closes

    explicit operator bool() const { return status == Status::Ok; }

    template <class Fn>
    Fn function(const char* name) const {
#ifdef _WIN32
        if (!module) return nullptr;
        return reinterpret_cast<Fn>(
            reinterpret_cast<void (*)()>(::GetProcAddress(static_cast<HMODULE>(module), name)));
#else
        (void)name;
        return nullptr;
#endif
    }
};

namespace detail {
inline Runtime& fail(Runtime& r, Status status, const std::string& what, const std::string& install) {
    r.status = status;
    r.message = what + " Install " + install + " from https://github.com/cdal-dev/CDAL/releases and restart the game.";
    r.module = nullptr;
    return r;
}

#ifdef _WIN32
inline std::wstring module_path(HMODULE module) {
    std::wstring s(MAX_PATH, L'\0');
    for (;;) {
        const DWORD n = ::GetModuleFileNameW(module, &s[0], static_cast<DWORD>(s.size()));
        if (n == 0) return {};
        if (n < s.size()) {
            s.resize(n);
            return s;
        }
        s.resize(s.size() * 2);
    }
}
#endif
}  // namespace detail

// Loads cdal.dll and checks that it is at_least the version the mod needs (the table in MOD_AUTHORS.md, "What to
// ship") and has every function listed in functions. A cdal.dll another mod already loaded is the one it uses,
// because hooks are shared only within one copy. Otherwise it loads the one in directory (default: the folder of
// the game's exe). On success the DLL stays loaded until the game closes. It doesn't start CDAL and can be
// called again. Never call it from DllMain.
inline Runtime load(Version at_least, std::initializer_list<const char*> functions = {},
                    const std::wstring& directory = {}) {
    Runtime r;
    const Version need = at_least < kOldest ? kOldest : at_least;
    const std::string wanted = "CDAL " + need.str() + " or newer";
#ifdef _WIN32
    HMODULE m = nullptr;
    if (!::GetModuleHandleExW(0, L"cdal.dll", &m)) {
        std::wstring folder = directory;
        if (folder.empty()) {
            folder = detail::module_path(nullptr);
            const auto slash = folder.find_last_of(L"\\/");
            folder.resize(slash == std::wstring::npos ? 0 : slash);
        }
        r.path = folder + L"\\cdal.dll";
        if (folder.empty() || ::GetFileAttributesW(r.path.c_str()) == INVALID_FILE_ATTRIBUTES)
            return detail::fail(r, Status::NotFound,
                                "CDAL is not installed: there is no cdal.dll in the game folder.",
                                wanted);
        // For a damaged DLL, Windows would show its own error box and hold this thread until someone clicks it.
        DWORD mode = 0;
        const BOOL quiet = ::SetThreadErrorMode(::GetThreadErrorMode() | SEM_FAILCRITICALERRORS, &mode);
        m = ::LoadLibraryExW(r.path.c_str(), nullptr, LOAD_WITH_ALTERED_SEARCH_PATH);
        const DWORD error = ::GetLastError();
        if (quiet) ::SetThreadErrorMode(mode, nullptr);
        if (!m) {
            r.win32_error = error;
            return detail::fail(r, Status::LoadFailed,
                                "cdal.dll is in the game folder, but Windows could not load it (error " +
                                    std::to_string(r.win32_error) + ").",
                                wanted);
        }
    }
    r.path = detail::module_path(m);
    r.module = m;

    const auto version_fn = CDAL_FUNCTION(r, cdal_library_version);
    const auto api_fn = CDAL_FUNCTION(r, cdal_api_version);
    const char* text = version_fn ? version_fn() : nullptr;
    Version found;
    if (!api_fn || !parse_version(text, found)) {
        ::FreeLibrary(m);
        return detail::fail(r, Status::NotCdal, "The cdal.dll in use is not a CDAL version this mod can read.",
                            "the newest CDAL");
    }
    r.version = text;
    r.api = api_fn();
    if (found < need) {
        ::FreeLibrary(m);
        return detail::fail(r, Status::TooOld, "CDAL " + r.version + " is too old for this mod.", wanted);
    }
    for (const char* name : functions) {
        if (::GetProcAddress(m, name)) continue;
        ::FreeLibrary(m);
        return detail::fail(r, Status::MissingFunction,
                            "CDAL " + r.version + " has no function " + name + ", which this mod needs.",
                            "the newest CDAL");
    }
    // Hooks and *original pointers lead into cdal.dll, so it must never unload.
    HMODULE pinned = nullptr;
    ::GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_PIN,
                         reinterpret_cast<LPCWSTR>(api_fn), &pinned);
    r.status = Status::Ok;
    return r;
#else
    (void)functions;
    (void)directory;
    return detail::fail(r, Status::NotFound, "cdal.dll runs only on Windows.", wanted);
#endif
}

}  // namespace cdal::loader
