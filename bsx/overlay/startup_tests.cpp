// SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0
#include "overlay.hpp"
#include "detached_renderer.hpp"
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
std::atomic<unsigned> caller_calls{0}, detached_calls{0}, reshade_calls{0}, renderer_calls{0}, framegen_calls{0}, frame_calls{0}, gate_reads{0};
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
// The Lua host as the overlay sees it: an approval is only queued until reload() runs, like its next FRAME.
struct FakeLua {
    std::string pending = "abc123", state = "errors=0; on (read-only: changes not allowed in BSX.Lua.dll.ini)", queued, commands;
    bool on = true, refuse = false, approved = false, older = false; // older: a host without Approval/3
    void reload(const char* next, bool is_on) { approved = !queued.empty(); pending.clear(); queued.clear(); state = next; on = is_on; }
} lua;
size_t lua_pending(void*, bsx_lua_pending_approval_v2* out, size_t cap) {
    if (lua.pending.empty()) return 0;
    if (out && cap) {
        out[0] = {}; out[0].changes = 1;
        strcpy_s(out[0].folder, "cam_mod"); strcpy_s(out[0].sha256, lua.pending.c_str());
    }
    return 1;
}
bsx_lua_approval_service_v2 approval2{sizeof approval2, BSX_LUA_APPROVAL_V2_VERSION, nullptr, lua_pending,
    [](void*, const char*, uint32_t, uint8_t*, char*, size_t) -> int32_t {
        CHECK(lua.older); lua.queued = lua.pending.empty() ? "files on disk" : lua.pending; return BSX_OK;
    }};
bsx_lua_approval_service_v3 approval3{sizeof approval3, BSX_LUA_APPROVAL_V3_VERSION, nullptr, lua_pending,
    [](void*, const char* folder, const char* sha, uint32_t, uint8_t*, char* err, size_t cap) -> int32_t {
        if (lua.refuse) { strcpy_s(err, cap, "script files changed since load; reload before approving"); return BSX_E_UNAVAILABLE; }
        CHECK(std::strcmp(folder, "cam_mod") == 0); lua.queued = sha; return BSX_OK;
    },
    [](void*, bsx_lua_approved_script_v1* out, size_t cap) -> size_t {
        if (lua.approved && out && cap) strcpy_s(out[0].folder, "cam_mod");
        return lua.approved ? 1 : 0;
    },
    [](void*, const char*, char* err, size_t cap) -> int32_t {
        if (lua.refuse) { strcpy_s(err, cap, "cannot save the approval list"); return BSX_E_UNAVAILABLE; }
        return BSX_OK;
    }};
bsx_lua_console_service_v1 lua_console{sizeof lua_console, 1, nullptr,
    [](void*, char* out, size_t cap) -> size_t { if (cap) *out = 0; return 1; },
    [](void*, const char* text, size_t size) -> int { lua.commands.append(text, size); return 1; },
    [](void*, char* out, size_t cap) -> size_t { if (cap) *out = 0; return 1; }};
bsx_status_service_v1 statuses{sizeof statuses, 1, [] { return uint32_t{1}; }, [](uint32_t, bsx_status_row_v1* row) -> bsx_result {
    *row = {};
    strcpy_s(row->file, "scripts/cam_mod"); strcpy_s(row->name, "Camera Mod"); strcpy_s(row->status, lua.state.c_str());
    row->state = lua.on ? BSX_PLUGIN_LOADED : BSX_PLUGIN_DISABLED;
    return BSX_OK;
}};
}
namespace bsx::overlay {
void start_frame_generation(App&) {
    check_thread(); ++framegen_calls; CHECK(renderer_calls != 0);
    // Optional observation may fail after graphics discovery is already active.
    if (mode == "success") throw std::runtime_error("fake optional observer failure");
}
bool start_detached_renderer(App& a, HMODULE) {
    check_thread(); ++detached_calls;
    if (mode == "detached_timeout") {
        SetEvent(entered);
        WaitForSingleObject(release_discovery, INFINITE);
        SetEvent(returned);
        return false;
    }
    if (mode == "detached_auto" || mode == "detached_explicit") {
        SetEvent(entered);
        WaitForSingleObject(release_discovery, INFINITE);
        SetEvent(returned);
        if (a.startup.complete()) {
            a.api.set_status(a.api.self, "on: fake detached DirectComposition overlay");
            return true;
        }
        return false;
    }
    // Simulate unavailable DWM/DComp so Backend=auto falls back to ReShade -> DX12
    // (and Backend=detached fails cleanly without falling back).
    return false;
}
void detached_renderer_frame(App&) {}
void detached_renderer_notify_user_open(App&) {}
void detached_renderer_shutdown(App&) {}
bool detached_renderer_active(const App&) noexcept {
    return mode == "detached_auto" || mode == "detached_explicit";
}
bool start_reshade(App&, HMODULE) {
    check_thread(); ++reshade_calls; SetEvent(entered);
    WaitForSingleObject(release_discovery, INFINITE); // fake wedged external call
    SetEvent(returned);
    return mode == "reshade" || mode == "explicit_reshade" || mode == "timeout" || mode == "no_frame";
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
void mod_hotkey_callback(uint32_t, const void*, void*);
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
            if (std::strcmp(name, BSX_OVERLAY_HOST_SERVICE_V1) == 0) return nullptr; // a table in BSX.asi: no wait, fine at load
            if (mode == "approval") {
                if (std::strcmp(name, BSX_LUA_APPROVAL_SERVICE_V2) == 0) return &approval2;
                if (std::strcmp(name, BSX_LUA_APPROVAL_SERVICE_V3) == 0) return lua.older ? nullptr : &approval3;
                if (std::strcmp(name, "BSX.Status/1") == 0) return &statuses;
                if (std::strcmp(name, "BSX.Lua.Console/1") == 0) return &lua_console;
            }
            check_thread(); return mode != "no_keys" && std::strcmp(name, BSX_HOTKEYS_SERVICE) == 0 ? &hotkeys : nullptr;
        };
        api.subscribe = [](bsx_plugin*, uint32_t, bsx_event_fn, void*) { check_thread(); return BSX_OK; };
        api.unsubscribe = [](bsx_plugin*, uint32_t, bsx_event_fn) { check_thread(); return BSX_OK; };
        if (mode == "detached_explicit" || mode == "detached_explicit_fail" || mode == "detached_timeout" ||
            mode == "explicit_dx12" || mode == "explicit_reshade" || mode == "explicit_reshade_missing") {
            api.config_string = [](bsx_plugin*, const char* section, const char* key, const char* fallback, char* out, size_t cap) -> size_t {
                check_thread();
                const char* val = fallback ? fallback : "";
                if (section && key && std::strcmp(section, "Overlay") == 0 && std::strcmp(key, "Backend") == 0) {
                    if (mode == "detached_explicit" || mode == "detached_explicit_fail" || mode == "detached_timeout") val = "detached";
                    else if (mode == "explicit_dx12") val = "dx12";
                    else if (mode == "explicit_reshade" || mode == "explicit_reshade_missing") val = "reshade";
                }
                const size_t len = std::strlen(val);
                if (out && cap > 0) {
                    const size_t n = len < cap - 1 ? len : cap - 1;
                    if (n) std::memcpy(out, val, n);
                    out[n] = '\0';
                }
                return len;
            };
        }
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
            CHECK(caller_calls == 1 && detached_calls == 0 && reshade_calls == 0 && renderer_calls == 0 && frame_calls == 0 && !toggle);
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
            CHECK(!GetModuleHandleW(L"dxgi.dll") && !GetModuleHandleW(L"d3d12.dll") &&
                  !GetModuleHandleW(L"D3D12Core.dll") && !GetModuleHandleW(L"dcomp.dll"));
            std::cout << "PASS " << mode << ": one off log; no App, worker, subscription, hotkey, detached, ReShade, graphics or framegen setup\n";
            return 0;
        }
        CHECK(gate_reads == 1);
        if (mode == "no_keys") {
            CHECK(WaitForSingleObject(status_event, 5000) == WAIT_OBJECT_0);
            CHECK(app->off && logged("shared hotkeys unavailable") && caller_calls == 0 && detached_calls == 0 && renderer_calls == 0);
            std::cout << "PASS startup refuses missing shared hotkeys\n"; return 0;
        }
        if (mode == "detached_explicit_fail") {
            CHECK(WaitForSingleObject(status_event, 5000) == WAIT_OBJECT_0);
            CHECK(app->off && !app->startup.ready() && logged("detached DirectComposition backend unavailable"));
            CHECK(detached_calls == 1 && reshade_calls == 0 && renderer_calls == 0 && framegen_calls == 0 && caller_calls == 0);
            std::cout << "PASS startup detached_explicit_fail: honors Backend=detached without falling back\n";
            return 0;
        }
        if (mode == "explicit_dx12") {
            const auto until = Startup::Clock::now() + std::chrono::seconds(5);
            while (app->startup.pending() && Startup::Clock::now() < until) Sleep(10);
            CHECK(app->startup.ready() && !app->off);
            CHECK(detached_calls == 0 && reshade_calls == 0 && renderer_calls == 1 && caller_calls == 0);
            while (framegen_calls == 0 && Startup::Clock::now() < until) Sleep(1);
            CHECK(framegen_calls == 1);
            std::cout << "PASS startup explicit_dx12: skips detached and ReShade\n";
            return 0;
        }
        CHECK(WaitForSingleObject(entered, 5000) == WAIT_OBJECT_0);
        CHECK(caller_calls == 0 && renderer_calls == 0 && app->startup.pending());
        // This would block indefinitely if FRAME tried to join discovery or
        // take a lock held by it. No render/model work is permitted while pending.
        const bool no_frame = mode == "no_frame";
        const bool blocked = mode == "timeout" || no_frame || mode == "detached_timeout";
        if (!no_frame) frame_callback(BSX_EVENT_FRAME, nullptr, nullptr);
        CHECK(frame_calls == 0);
        if (blocked) {
            CHECK(WaitForSingleObject(status_event, 5000) == WAIT_OBJECT_0);
            CHECK(app->off && !app->startup.ready() && logged("discovery timeout"));
            CHECK(logged(no_frame ? "before first FRAME" : "after first FRAME"));
            if (mode == "detached_timeout") CHECK(logged("waiting for game window (detached DirectComposition)"));
            else CHECK(logged("checking ReShade add-on API"));
        }
        SetEvent(release_discovery);
        CHECK(WaitForSingleObject(returned, 5000) == WAIT_OBJECT_0);
        // A late worker return or another FRAME cannot undo cancellation.
        const auto until = Startup::Clock::now() + std::chrono::seconds(5);
        while (app->startup.pending() && Startup::Clock::now() < until) Sleep(10);
        CHECK(!app->startup.pending());
        if (blocked || mode == "no_dxgi" || mode == "explicit_reshade_missing") {
            while ((!app->off || !logged("discovery timeout")) && Startup::Clock::now() < until) Sleep(10);
            CHECK(app->off && !app->startup.complete() && logged("discovery timeout"));
            if (mode == "explicit_reshade_missing") CHECK(detached_calls == 0 && renderer_calls == 0);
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
        if (mode == "approval") {
            // The whole path through FRAME: a click, the service's answer, then the state the runtime reports.
            using Phase = ApprovalNotice::Phase;
            const auto frame = [] { frame_callback(BSX_EVENT_FRAME, nullptr, nullptr); };
            const auto click = [&] {
                app->pending_cap_approvals.push_back({"cam_mod", 0, "abc123"});
                frame();
                CHECK(app->pending_cap_approvals.empty() && app->approval_notices.size() == 1);
                return app->approval_notices[0];
            };
            const auto next = [&] { app->force_refresh = true; frame(); CHECK(app->approval_notices.size() == 1); return app->approval_notices[0]; };
            app->open = true;
            for (const bool works : {false, true}) {
                lua = {};
                CHECK(click().phase == Phase::Queued && lua.queued == "abc123");
                CHECK(next().phase == Phase::Queued && next().text.find("active now") == std::string::npos);
                if (works) lua.reload("errors=0; on", true);
                else lua.reload("errors=1; last error: file size limit; off: file size limit", false);
                const auto shown = next();
                CHECK(shown.phase == (works ? Phase::Active : Phase::Inactive));
                CHECK((shown.text.find("active now") != std::string::npos) == works);
                CHECK((shown.text.find("off: file size limit") != std::string::npos) != works);
            }
            lua = {}; lua.refuse = true;
            app->force_refresh = true; frame(); // the player sees this state when they click
            CHECK(click().phase == Phase::Failed && lua.queued.empty());
            CHECK(next().text == "script files changed since load; reload before approving");
            // It has done its job once the script was reloaded with the newer files, or Reload was pressed.
            const auto left = [&] { app->force_refresh = true; frame(); return app->approval_notices.size(); };
            lua.pending = "def456";
            CHECK(left() == 0);
            lua.pending = "abc123"; CHECK(left() == 0);
            CHECK(click().phase == Phase::Failed && left() == 1);
            app->pending_commands.push_back(":reload cam_mod");
            CHECK(left() == 0 && lua.commands == ":reload cam_mod" && left() == 0);
            // The page can be older than the host at the click. The refusal has to outlive the refresh that catches up.
            enum class Click { OlderHost, OlderHostGone, NewerFiles, Revoke };
            for (const auto what : {Click::OlderHost, Click::OlderHostGone, Click::NewerFiles, Click::Revoke}) {
                const bool revoke = what == Click::Revoke, older = what == Click::OlderHost || what == Click::OlderHostGone;
                for (int end = 0; end < 5; ++end) {
                    lua = {}; lua.older = older;
                    if (revoke) { lua.pending.clear(); lua.approved = true; lua.state = "errors=0; on"; }
                    app->approval_notices.clear();
                    CHECK(left() == 0);
                    const auto shown = app->model.pending_approvals_v2;
                    CHECK(revoke ? shown.empty() : shown.size() == 1 && std::strcmp(shown[0].sha256, "abc123") == 0);
                    // The host moves on, and the page still shows the old row.
                    lua.refuse = !older;
                    lua.pending = what == Click::OlderHostGone ? "" : "def456";
                    if (revoke) { lua.approved = false; lua.state = "errors=0; on (read-only: changes approval hash missing or mismatched)"; }
                    if (revoke) { app->pending_revokes.push_back("cam_mod"); frame(); }
                    else (void)click();
                    CHECK(app->model.pending_approvals_v2.size() == shown.size() && lua.queued.empty());
                    const std::string text = older ? "Failed to approve cam_mod"
                        : revoke ? "cannot save the approval list" : "script files changed since load; reload before approving";
                    const auto readable = [&] {
                        return app->approval_notices.size() == 1 && app->approval_notices[0].phase == Phase::Failed &&
                               app->approval_notices[0].text == text;
                    };
                    CHECK(readable());
                    if (end == 4) { // another click right away takes its place
                        lua.refuse = false; lua.older = false;
                        app->pending_revokes.push_back("other_mod"); frame();
                        CHECK(app->approval_notices.size() == 1 && app->approval_notices[0].folder == "other_mod");
                        continue;
                    }
                    frame(); // the refresh that FRAME put off at the click
                    const auto& now = app->model.pending_approvals_v2;
                    CHECK(lua.pending.empty() ? now.empty() : now.size() == 1 && lua.pending == now[0].sha256);
                    CHECK(readable());
                    CHECK(left() == 1 && readable() && left() == 1 && readable());
                    lua.state.replace(0, 8, "errors=2"); // one more logged error is not another state
                    CHECK(left() == 1 && readable());
                    if (end == 0) lua.pending = "fed789";
                    if (end == 1) lua.approved = !lua.approved, lua.older = false;
                    if (end == 2) lua.state = "errors=1; last error: boom; off: boom", lua.on = false;
                    if (end == 3) app->pending_commands.push_back(":reload cam_mod");
                    CHECK(left() == 0 && left() == 0);
                }
            }
            lua = {}; app->approval_notices.clear();
            // Withdrawing: kept while the script runs read-only, gone when it fails.
            lua = {}; lua.approved = true; lua.pending.clear(); lua.state = "errors=0; on";
            CHECK(left() == 0);
            app->pending_revokes.push_back("cam_mod");
            CHECK(left() == 1 && left() == 1 && app->approval_notices[0].phase == Phase::Revoked);
            lua.reload("errors=0; on (read-only: changes approval withdrawn)", true); lua.pending = "abc123";
            CHECK(left() == 1 && left() == 1);
            lua.state = "errors=1; last error: boom; off: boom"; lua.on = false;
            CHECK(left() == 0);
            app->open = false;
        }
        if (app->startup.ready() && mode != "success") {
            // A mod hotkey never waits for a renderer that holds the lock; the next free FRAME acts on it.
            HANDLE held = CreateEventW(nullptr, TRUE, FALSE, nullptr), release = CreateEventW(nullptr, TRUE, FALSE, nullptr);
            CHECK(held && release);
            std::thread renderer([&] {
                std::lock_guard<std::recursive_mutex> lock(app->mutex);
                SetEvent(held); WaitForSingleObject(release, 5000);
            });
            const bool locked = WaitForSingleObject(held, 5000) == WAIT_OBJECT_0;
            const std::string owner = "SomeMod";
            const auto pressed = Startup::Clock::now();
            mod_hotkey_callback(BSX_EVENT_KEY, nullptr, const_cast<std::string*>(&owner));
            frame_callback(BSX_EVENT_FRAME, nullptr, nullptr);
            const auto took = Startup::Clock::now() - pressed;
            const bool opened_early = app->open;
            SetEvent(release); renderer.join();
            CloseHandle(held); CloseHandle(release);
            CHECK(locked && took < std::chrono::seconds(2) && !opened_early);
            frame_callback(BSX_EVENT_FRAME, nullptr, nullptr);
            CHECK(app->open && app->selected_mod_owner == owner && app->hotkey_requests.empty());
            mod_hotkey_callback(BSX_EVENT_KEY, nullptr, const_cast<std::string*>(&owner));
            frame_callback(BSX_EVENT_FRAME, nullptr, nullptr);
            CHECK(!app->open);
            for (int i = 0; i < 2; ++i)
                std::thread([] { frame_callback(BSX_EVENT_FRAME, nullptr, nullptr); }).join();
            CHECK(logged("the game moved FRAME to another thread"));
            const std::string all = [] { std::lock_guard<std::mutex> lock(messages_mutex); return messages; }();
            CHECK(all.find("moved FRAME") == all.rfind("moved FRAME")); // said once
            app->files.wait_idle();
        }
        if (mode == "detached_auto" || mode == "detached_explicit") {
            CHECK(detached_calls == 1 && reshade_calls == 0 && renderer_calls == 0 && framegen_calls == 0);
        }
        if (mode == "detached_timeout") {
            CHECK(detached_calls == 1 && reshade_calls == 0 && renderer_calls == 0 && framegen_calls == 0);
        }
        if (mode == "explicit_reshade") {
            CHECK(detached_calls == 0 && reshade_calls == 1 && renderer_calls == 0 && framegen_calls == 0);
        }
        if (blocked || mode == "reshade") CHECK(renderer_calls == 0);
        if (mode == "success") {
            CHECK(detached_calls == 1 && logged("falling back to ReShade/DX12 discovery"));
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
        if (mode == "success" || !app->startup.ready()) CHECK(caller_calls == 0);
        CHECK(GetModuleHandleW(L"dxgi.dll") == nullptr && GetModuleHandleW(L"d3d12.dll") == nullptr);
        std::cout << "PASS startup " << mode << ": after opt-in read, load only schedules; no DXGI or discovery wait\n";
        return 0;
    } catch (const std::exception& e) { std::cerr << e.what() << '\n'; return 1; }
}
