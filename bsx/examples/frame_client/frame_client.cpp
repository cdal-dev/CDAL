// Frame Client: a standalone .asi (not a BSX plugin) that gets game events from BSX.
//
// It connects to BSX.Events/1, counts frames, and notes each save load and world change in
// FrameClient.log beside the .asi. It touches no game memory and places no hook. Without BSX it
// says so and does nothing, which is where a real mod would use its own fallback.
//
// SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#include <bsx/events.h>

#include <atomic>
#include <cstdio>
#include <iterator>
#include <mutex>
#include <string>

namespace {

HMODULE g_module = nullptr;
std::atomic<std::uint64_t> g_frames{0};

void note(const std::string& line) {
    static std::mutex mutex;
    std::lock_guard<std::mutex> lock(mutex);
    static const std::wstring path = [] {
        std::wstring p(32768, L'\0');
        p.resize(GetModuleFileNameW(g_module, p.data(), static_cast<DWORD>(p.size())));
        return p.substr(0, p.find_last_of(L"\\/") + 1) + L"FrameClient.log";
    }();
    if (std::FILE* f = _wfopen(path.c_str(), L"ab")) {
        std::fprintf(f, "%s\n", line.c_str());
        std::fclose(f);
    }
}

// Runs on the game thread, every frame: keep it short, and never wait for another thread here.
void on_event(uint32_t event, const void*, void*) {
    switch (event) {
        case BSX_EVENT_FRAME: g_frames.fetch_add(1, std::memory_order_relaxed); break;
        case BSX_EVENT_SAVE_LOAD: note("a save is loading"); break;
        case BSX_EVENT_WORLD_READY: note("the world is ready, frame " + std::to_string(g_frames.load())); break;
        default: break;
    }
}

const bsx_events_service_v1* find_events() {
    HMODULE bsx = GetModuleHandleW(L"BSX.asi");
    const auto get = bsx ? reinterpret_cast<bsx_get_service_fn>(
        reinterpret_cast<void (*)()>(GetProcAddress(bsx, "bsx_get_service"))) : nullptr;
    const auto* events = get ? static_cast<const bsx_events_service_v1*>(get(BSX_EVENTS_SERVICE_V1)) : nullptr;
    return events && events->struct_size >= sizeof(*events) && events->api_version >= BSX_EVENTS_VERSION ? events : nullptr;
}

DWORD WINAPI run(LPVOID) {
    const bsx_events_client_v1 info{sizeof info, BSX_API_VERSION, "Frame Client", "1.0", g_module};
    char err[256]{};
    // BSX starts after its own delay ([BSX] Delay, 20 s by default), so ask once a second for a while.
    for (int second = 0; second < 180; ++second, Sleep(1000)) {
        const auto* events = find_events();
        bsx_plugin* self = nullptr;
        if (!events) continue;
        const auto connected = events->connect(events->context, &info, &self, err, sizeof err);
        if (connected == BSX_E_UNAVAILABLE) continue; // still starting, or switched off: err says which
        if (connected != BSX_OK) break;
        // Each event can be off on its own, for example on a game build BSX wasn't checked on yet.
        const uint32_t wanted[]{BSX_EVENT_FRAME, BSX_EVENT_SAVE_LOAD, BSX_EVENT_WORLD_READY};
        for (const uint32_t event : wanted)
            if (events->subscribe(events->context, self, event, on_event, nullptr, err, sizeof err) != BSX_OK)
                note(std::string("without one event: ") + err);
        note("connected to BSX");
        return 0;
    }
    note(std::string("no BSX events, so this mod would use its own fallback: ") + (err[0] ? err : "BSX.asi was not found"));
    return 0;
}

// ASI loaders also load every .asi into helper processes such as crashpad_handler.exe.
bool in_game_process() {
    wchar_t path[1024];
    const DWORD n = GetModuleFileNameW(nullptr, path, static_cast<DWORD>(std::size(path)));
    const std::wstring full(path, n);
    const auto slash = full.find_last_of(L"\\/");
    const std::wstring name = slash == std::wstring::npos ? full : full.substr(slash + 1);
    return CompareStringOrdinal(name.c_str(), -1, L"CrimsonDesert.exe", -1, TRUE) == CSTR_EQUAL;
}

}  // namespace

BOOL WINAPI DllMain(HINSTANCE module, DWORD reason, LPVOID) {
    if (reason == DLL_PROCESS_ATTACH && in_game_process()) {
        g_module = module;
        DisableThreadLibraryCalls(module);
        if (HANDLE thread = CreateThread(nullptr, 0, run, nullptr, 0, nullptr)) CloseHandle(thread);
    }
    return TRUE;
}
