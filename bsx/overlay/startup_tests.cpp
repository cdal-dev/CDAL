// SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0
#include "overlay.hpp"
#include <cdal/cdal.h>
#include <iostream>
#include <stdexcept>
#include <string>
#include <cstring>

// Link the real plugin entry point and scheduler, but no renderer, ImGui, CDAL
// DLL, DXGI or D3D library. These substitutes deliberately stall discovery.
extern "C" int bsx_plugin_load(const bsx_interface*);
extern "C" CDAL_API const char* cdal_library_version() { return "test"; }
extern "C" CDAL_API const char* cdal_build_name() { return "test"; }
#define CHECK(x) do { if (!(x)) throw std::runtime_error(#x); } while (false)
namespace {
DWORD load_thread = 0;
HANDLE entered = nullptr, release_discovery = nullptr, returned = nullptr, status_event = nullptr;
std::string mode;
std::mutex messages_mutex;
std::string messages;
std::atomic<unsigned> caller_calls{0}, renderer_calls{0}, frame_calls{0}, gate_reads{0};
void check_thread() { if (GetCurrentThreadId() == load_thread) ++caller_calls; }
void message(const char* text) {
    check_thread(); std::lock_guard<std::mutex> lock(messages_mutex);
    messages += text; messages += '\n';
}
bool logged(const char* text) {
    std::lock_guard<std::mutex> lock(messages_mutex);
    return messages.find(text) != std::string::npos;
}
bsx_event_fn toggle = nullptr;
bsx_overlay_state_service_v2* pointer_service = nullptr;
bsx_hotkeys_service_v1 hotkeys{sizeof hotkeys, 1,
    [](bsx_plugin*, uint32_t key, uint32_t modifiers, bsx_event_fn fn, void*, const char*, uint64_t* token) {
        check_thread(); CHECK(key == 0x79 && modifiers == 0); toggle = fn; *token = 1; return BSX_OK;
    }, [](bsx_plugin*, uint64_t) { return BSX_OK; }};
}
namespace bsx::overlay {
void start_frame_generation(App&) {
    check_thread(); CHECK(renderer_calls != 0);
    // Optional observation may fail after graphics discovery is already active.
    if (mode == "success") throw std::runtime_error("fake optional observer failure");
}
bool start_reshade(App&, HMODULE) {
    check_thread(); SetEvent(entered);
    WaitForSingleObject(release_discovery, INFINITE); // fake wedged external call
    SetEvent(returned);
    return mode == "reshade" || mode == "timeout" || mode == "no_frame";
}
bool start_renderer(App& a, HMODULE) {
    check_thread(); ++renderer_calls;
    if (mode == "no_dxgi") return false;
    if (mode == "failure") { a.disable("off: fake DXGI discovery failed"); return false; }
    a.startup.complete(); // fake an exact creation + queue witness
    a.api.set_status(a.api.self, "on: fake DXGI discovery complete");
    return true;
}
void discover_renderer(App&) { check_thread(); }
void renderer_frame(App&) { ++frame_calls; }
}
int main(int argc, char** argv) {
    using namespace bsx::overlay;
    try {
        CHECK(argc == 2); mode = argv[1]; load_thread = GetCurrentThreadId();
        CHECK(GetModuleHandleW(L"dxgi.dll") == nullptr && GetModuleHandleW(L"d3d12.dll") == nullptr);
        entered = CreateEventW(nullptr, TRUE, FALSE, nullptr);
        release_discovery = CreateEventW(nullptr, TRUE, FALSE, nullptr);
        returned = CreateEventW(nullptr, TRUE, FALSE, nullptr);
        status_event = CreateEventW(nullptr, TRUE, FALSE, nullptr);
        CHECK(entered && release_discovery && returned && status_event);
        bsx_interface api{}; api.struct_size = sizeof api; api.api_version = 3;
        api.bsx_version = "test"; api.plugin_dir_utf8 = ".";
        api.log = [](bsx_plugin*, bsx_log_level, const char* text) { message(text); };
        api.set_status = [](bsx_plugin*, const char* text) { message(text); SetEvent(status_event); };
        api.register_service = [](bsx_plugin*, const char* name, void* service) {
            if (std::strcmp(name, BSX_OVERLAY_STATE_SERVICE_V2) == 0)
                pointer_service = static_cast<bsx_overlay_state_service_v2*>(service);
            return BSX_OK;
        };
        api.get_service = [](const char* name) -> void* {
            check_thread(); return mode != "no_keys" && std::strcmp(name, BSX_HOTKEYS_SERVICE) == 0 ? &hotkeys : nullptr;
        };
        api.subscribe = [](bsx_plugin*, uint32_t, bsx_event_fn, void*) { check_thread(); return BSX_OK; };
        api.unsubscribe = [](bsx_plugin*, uint32_t, bsx_event_fn) { check_thread(); return BSX_OK; };
        if (mode != "disabled_missing_api") api.config_int = [](bsx_plugin*, const char* section, const char* key, int32_t fallback) -> int32_t {
            if (std::strcmp(key, "Enabled") != 0) { check_thread(); return fallback; }
            CHECK(GetCurrentThreadId() == load_thread);
            CHECK(std::strcmp(section, "Overlay") == 0 && fallback == 0); ++gate_reads;
            if (mode == "disabled_default") return fallback;
            if (mode == "disabled_zero") return 0;
            if (mode == "disabled_invalid") return 2;
            if (mode == "disabled_negative") return -1;
            return 1;
        };
        const auto begin = Startup::Clock::now();
        api.api_version = 2; CHECK(bsx_plugin_load(&api) == 0); api.api_version = 3;
        CHECK(bsx_plugin_load(&api) == 1);
        CHECK(Startup::Clock::now() - begin < std::chrono::milliseconds(500));
        if (mode.find("disabled_") == 0) {
            CHECK(app == nullptr); // no App means start_async could not be entered
            CHECK(caller_calls == 1 && renderer_calls == 0 && frame_calls == 0 && !toggle);
            CHECK(gate_reads == (mode == "disabled_missing_api" ? 0u : 1u));
            CHECK(logged("off: experimental overlay disabled") && logged("[Overlay] Enabled=1") &&
                  logged("BSX/plugins/BSX.Overlay.dll.ini"));
            CHECK(messages.find('\n') == messages.size() - 1); // exactly one plugin log
            CHECK(WaitForSingleObject(entered, 0) == WAIT_TIMEOUT);
            CHECK(WaitForSingleObject(status_event, 0) == WAIT_TIMEOUT);
            CHECK(bsx_plugin_load(&api) == 1 && caller_calls == 1); // no duplicate log/retry
            frame_callback(BSX_EVENT_FRAME, nullptr, nullptr);
            toggle_callback(BSX_EVENT_KEY, nullptr, nullptr);
            CHECK(!app && frame_calls == 0);
            CHECK(!GetModuleHandleW(L"dxgi.dll") && !GetModuleHandleW(L"d3d12.dll") && !GetModuleHandleW(L"D3D12Core.dll"));
            std::cout << "PASS " << mode << ": one off log; no App, worker, subscription, hotkey, ReShade, graphics or framegen setup\n";
            return 0;
        }
        CHECK(gate_reads == 1);
        if (mode == "no_keys") {
            CHECK(WaitForSingleObject(status_event, 5000) == WAIT_OBJECT_0);
            CHECK(app->off && logged("shared hotkeys unavailable") && caller_calls == 0 && renderer_calls == 0);
            std::cout << "PASS startup refuses missing shared hotkeys\n"; return 0;
        }
        CHECK(WaitForSingleObject(entered, 5000) == WAIT_OBJECT_0);
        CHECK(caller_calls == 0 && renderer_calls == 0 && app->startup.pending());
        // This would block indefinitely if FRAME tried to join discovery or
        // take a lock held by it. No render/model work is permitted while pending.
        const bool no_frame = mode == "no_frame";
        const bool blocked = mode == "timeout" || no_frame;
        if (!no_frame) frame_callback(BSX_EVENT_FRAME, nullptr, nullptr);
        CHECK(frame_calls == 0);
        if (blocked) {
            CHECK(WaitForSingleObject(status_event, 5000) == WAIT_OBJECT_0);
            CHECK(app->off && !app->startup.ready() && logged("discovery timeout"));
            CHECK(logged(no_frame ? "before first FRAME" : "after first FRAME"));
            CHECK(logged("checking ReShade add-on API"));
        }
        SetEvent(release_discovery);
        CHECK(WaitForSingleObject(returned, 5000) == WAIT_OBJECT_0);
        // A late worker return or another FRAME cannot undo cancellation.
        const auto until = Startup::Clock::now() + std::chrono::seconds(5);
        while (app->startup.pending() && Startup::Clock::now() < until) Sleep(10);
        CHECK(!app->startup.pending());
        if (blocked || mode == "no_dxgi") {
            while ((!app->off || !logged("discovery timeout")) && Startup::Clock::now() < until) Sleep(10);
            CHECK(app->off && !app->startup.complete() && logged("discovery timeout"));
            frame_callback(BSX_EVENT_FRAME, nullptr, nullptr);
            CHECK(!app->startup.ready() && frame_calls == 0);
        } else if (mode == "failure") {
            CHECK(app->off && logged("fake DXGI discovery failed"));
        } else CHECK(app->startup.ready() && !app->off);
        if (app->startup.ready()) {
            CHECK(toggle); toggle(BSX_EVENT_KEY, nullptr, nullptr); CHECK(app->open);
            CHECK(pointer_service && pointer_service->is_open(pointer_service->context));
            float x = 0, y = 0;
            uint8_t buttons = 0;
            pointer_service->mouse_state(pointer_service->context, &x, &y, &buttons);
            CHECK(x < -8192 && y < -8192 && buttons == 0);
            const bool down[] = {true, false, true};
            app->publish_pointer(31.5f, 92.0f, down, true);
            pointer_service->mouse_state(pointer_service->context, &x, &y, &buttons);
            CHECK(x == 31.5f && y == 92.0f && buttons == 5 && pointer_service->is_ui_hovered(pointer_service->context));
            toggle(BSX_EVENT_KEY, nullptr, nullptr); CHECK(!app->open);
            pointer_service->mouse_state(pointer_service->context, &x, &y, &buttons);
            CHECK(!buttons && !pointer_service->is_ui_hovered(pointer_service->context));
        }
        if (blocked || mode == "reshade") CHECK(renderer_calls == 0);
        if (mode == "success") {
            while (!logged("framegen observer") && Startup::Clock::now() < until) Sleep(1);
            CHECK(!app->off && logged("framegen observer"));
            HANDLE locked = CreateEventW(nullptr, TRUE, FALSE, nullptr);
            HANDLE unlock = CreateEventW(nullptr, TRUE, FALSE, nullptr);
            CHECK(locked && unlock);
            std::thread renderer([&] {
                std::lock_guard<std::recursive_mutex> lock(app->mutex);
                SetEvent(locked); WaitForSingleObject(unlock, INFINITE);
            });
            CHECK(WaitForSingleObject(locked, 5000) == WAIT_OBJECT_0);
            frame_callback(BSX_EVENT_FRAME, nullptr, nullptr);
            CHECK(frame_calls == 0); // a busy renderer cannot hold up FRAME
            CHECK(app->game_frames == 2); // includes the pending observation-only FRAME
            std::thread foreign_frame([] { frame_callback(BSX_EVENT_FRAME, nullptr, nullptr); });
            foreign_frame.join(); CHECK(app->game_frames == 2);
            SetEvent(unlock); renderer.join();
            CloseHandle(locked); CloseHandle(unlock);
        }
        CHECK(caller_calls == 0);
        CHECK(GetModuleHandleW(L"dxgi.dll") == nullptr && GetModuleHandleW(L"d3d12.dll") == nullptr);
        std::cout << "PASS startup " << mode << ": after opt-in read, load only schedules; no DXGI or discovery wait\n";
        return 0;
    } catch (const std::exception& e) { std::cerr << e.what() << '\n'; return 1; }
}
