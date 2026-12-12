// SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0
#include "overlay.hpp"
#include <cstdio>

namespace bsx::overlay {
namespace {
const char* describe(Startup::Step step) {
    using Step = Startup::Step;
    switch (step) {
    case Step::queued: return "worker not started";
    case Step::pinning: return "pinning overlay module";
    case Step::subscribing: return "reading configuration/subscribing FRAME";
    case Step::reshade: return "checking ReShade add-on API";
    case Step::dxgi: return "waiting for dxgi.dll";
    case Step::exports: return "installing DXGI export observers";
    case Step::factory: return "waiting for game DXGI factory creation";
    case Step::factory_hooks: return "installing observed factory hooks";
    case Step::creation: return "waiting for game swap-chain creation";
    case Step::later_frame: return "waiting for a later FRAME after swap-chain creation";
    case Step::queue: return "waiting for a direct creation queue";
    case Step::swap_hooks: return "installing deferred DXGI swap-chain hooks";
    case Step::present: return "waiting for successful game Present";
    }
    return "unknown step";
}
DWORD WINAPI watch(void* context) {
    auto& a = *static_cast<App*>(context);
    while (a.startup.pending()) {
        if (const char* phase = a.startup.expire(Startup::Clock::now())) {
            // No renderer mutex, unhook, COM release or join: discovery may be
            // stuck in a third-party call. Keep pinned call-through slots alive.
            char reason[256]{};
            std::snprintf(reason, sizeof reason, "off: overlay discovery timeout (%s, %s); restart to retry",
                          phase, describe(a.startup.step.load()));
            try { a.disable(reason); } catch (...) { a.off = true; }
            break;
        }
        Sleep(10);
    }
    return 0;
}
void discover(void* context) {
    auto& a = *static_cast<App*>(context);
    a.startup.advance(Startup::Step::pinning);
    HMODULE module = nullptr;
    if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_PIN,
            reinterpret_cast<LPCWSTR>(&discover), &module)) {
        a.disable("off: cannot pin overlay module"); return;
    }
    if (!a.startup.pending()) return;
    a.log("Overlay startup queued. Discovery runs off the plugin-load thread.");
    a.startup.advance(Startup::Step::subscribing);
    a.config = configuration(a.api);
    apply_startup_overlay_language_compat(a.api, a.config.language, a.locale);
    a.keep_visible.store(a.config.keep_visible, std::memory_order_relaxed);
    a.active_tab = a.config.default_tab;
    if (!a.startup.pending()) return;
    if (a.api.subscribe(a.api.self, BSX_EVENT_FRAME, frame_callback, nullptr) != BSX_OK) {
        a.disable("off: FRAME unavailable; overlay needs game-thread updates"); return;
    }
    if (!a.startup.pending()) return;
    const auto* hotkeys = static_cast<const bsx_hotkeys_service_v1*>(a.api.get_service(BSX_HOTKEYS_SERVICE));
    if (!hotkeys || hotkeys->struct_size < sizeof(*hotkeys) || hotkeys->api_version != 1 ||
        !hotkeys->register_key || !hotkeys->remove ||
        a.api.subscribe(a.api.self, BSX_EVENT_KEY, key_reset_callback, nullptr) != BSX_OK ||
        hotkeys->register_key(a.api.self, a.config.toggle_key, 0, toggle_callback, nullptr,
                              "overlay toggle", &a.toggle_registration) != BSX_OK) {
        a.disable("off: shared hotkeys unavailable; requires BSX API 3 and [BSX] Keys=1"); return;
    }
    if (!a.startup.pending()) return;
    a.startup.advance(Startup::Step::reshade);
    a.reshade = start_reshade(a, module);
    if (!a.startup.pending()) return;
    if (a.reshade) {
        if (a.startup.complete()) {
            if (a.config.start_open) a.open = true;
            a.api.set_status(a.api.self, "on: ReShade overlay callback");
        }
        return;
    }
    char status[128]{};
    std::snprintf(status, sizeof status, "pending: asynchronous DXGI discovery (%lld s for first FRAME, then %lld s)",
                  a.startup.before_frame.count() / 1000, a.startup.after_frame.count() / 1000);
    a.api.set_status(a.api.self, status);
    while (a.startup.pending()) {
        if (GetModuleHandleW(L"dxgi.dll")) {
            a.reshade = start_reshade(a, module);
            if (!a.startup.pending()) return;
            if (a.reshade) {
                if (a.startup.complete()) {
                    if (a.config.start_open) a.open = true;
                    a.api.set_status(a.api.self, "on: ReShade overlay callback");
                }
                return;
            }
        }
        // False without off means DXGI has not been loaded by the game yet.
        // Do not LoadLibrary it or create a factory/device/window on our behalf.
        if (start_renderer(a, module)) {
            // Creation callbacks copy chain method/address tokens and retain
            // only the supplied queue object. Let a later game FRAME precede
            // worker-side queue QI/hook installation, then require a normal
            // game Present to succeed before allocating any overlay GPU state.
            while (a.startup.pending()) { discover_renderer(a); Sleep(10); }
            if (a.off || !a.startup.ready()) return;
            // Graphics discovery must be observing before optional game hooks
            // do any work. An observer fault must not disable normal rendering.
            try {
                if (!guarded([](void* p) { start_frame_generation(*static_cast<App*>(p)); }, &a))
                    a.log("Overlay framegen observer native fault; normal rendering/present-rate fallback remains enabled.");
            } catch (...) {
                a.log("Overlay framegen observer exception; normal rendering/present-rate fallback remains enabled.");
            }
            // Retain the same worker for later creations; no hook installation
            // or GPU calls are moved onto FRAME or a CreateSwapChain callback.
            while (!a.off) { discover_renderer(a); Sleep(100); }
            return;
        }
        Sleep(10);
    }
}
DWORD WINAPI worker(void* context) {
    auto& a = *static_cast<App*>(context);
    try {
        if (!guarded(discover, context)) a.disable("off: overlay discovery native fault");
    } catch (...) { a.disable("off: overlay discovery exception"); }
    return 0;
}
}
bool start_async(App& a) {
#ifdef BSX_OVERLAY_DISCOVERY_TIMEOUT_MS
    // The offline startup tests accelerate both phases before either thread starts.
    a.startup.before_frame = a.startup.after_frame = std::chrono::milliseconds(BSX_OVERLAY_DISCOVERY_TIMEOUT_MS);
#endif
    // CreateThread returns without waiting for either thread to enter its body.
    // Start the independent watchdog first; a blocked discovery cannot suppress it.
    HANDLE watchdog = CreateThread(nullptr, 0, watch, &a, 0, nullptr);
    if (!watchdog) { a.off = true; a.startup.cancel(); return false; }
    CloseHandle(watchdog);
    HANDLE discovery = CreateThread(nullptr, 0, worker, &a, 0, nullptr);
    if (!discovery) { a.off = true; a.startup.cancel(); return false; }
    CloseHandle(discovery);
    return true;
}
}
