// SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0
#include "detached_renderer.hpp"
#include "overlay.hpp"
#include "../src/window_input.hpp"
#include <atomic>
#include <chrono>
#include <cstring>
#include <iostream>
#include <mutex>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

#define CHECK(x) do { if (!(x)) throw std::runtime_error(std::string("CHECK failed: ") + #x); } while (false)

namespace bsx::overlay {
App* app = nullptr;
void App::log(const char* text) {
    if (api.log) api.log(api.self, BSX_LOG_INFO, text);
}
void App::disable(const char* reason) {
    startup.cancel();
    open = false;
    play_through = false;
    if (!off.exchange(true)) {
        if (api.log) api.log(api.self, BSX_LOG_ERROR, reason);
        if (api.set_status) api.set_status(api.self, reason);
    }
}
bool guarded(void (*fn)(void*), void* context) noexcept {
    __try { fn(context); return true; }
    __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
bool guarded(void (*fn)(void*), void* context, NativeFaultInfo*) noexcept {
    return guarded(fn, context);
}
} // namespace bsx::overlay

using namespace bsx::overlay;

namespace {

struct LogCapture {
    std::mutex mutex;
    std::vector<std::string> lines;
    std::string status;

    void add(const char* text) {
        if (!text) return;
        std::lock_guard<std::mutex> lock(mutex);
        lines.emplace_back(text);
        std::cout << "  log: " << text << '\n'; // ctest shows it only when the test fails
    }
    void set_status(const char* text) {
        if (!text) return;
        std::lock_guard<std::mutex> lock(mutex);
        status = text;
    }
    bool contains(const char* sub) {
        std::lock_guard<std::mutex> lock(mutex);
        for (const auto& l : lines) {
            if (l.find(sub) != std::string::npos) return true;
        }
        return false;
    }
};

LogCapture* g_log = nullptr;

struct FakeWindowInput {
    std::atomic<HWND> attached{nullptr};
    std::atomic<bool> refuse_filter{false};
    bsx::WindowFilter filter = nullptr;
    void* filter_user = nullptr;
    bsx::WindowInputService service{};

    FakeWindowInput() {
        service.struct_size = sizeof(service);
        service.version = 1;
        service.context = this;
        service.set_filter = [](void* ctx, uintptr_t hwnd, bsx::WindowFilter fn, void* user) -> bool {
            auto* self = static_cast<FakeWindowInput*>(ctx);
            if (!self || self->refuse_filter.load() || !hwnd || !fn) return false;
            self->filter = fn;
            self->filter_user = user;
            return true;
        };
        service.snapshot = [](void* ctx, bsx::WindowInputSnapshot* out) -> bool {
            auto* self = static_cast<FakeWindowInput*>(ctx);
            if (!self || !out || out->struct_size < sizeof(*out)) return false;
            *out = {};
            out->attached = reinterpret_cast<uintptr_t>(self->attached.load(std::memory_order_acquire));
            return true;
        };
    }
};

struct FakeTextures {
    uint64_t id = 42;
    uint32_t width = 16;
    uint32_t height = 16;
    std::vector<uint8_t> rgba;
    bsx_lua_textures_service_v1 service{};

    FakeTextures() : rgba(16u * 16u * 4u, 255u) {
        service.struct_size = sizeof(service);
        service.api_version = BSX_LUA_TEXTURES_VERSION;
        service.context = this;
        service.copy_texture = [](void* ctx, uint64_t tex_id, uint32_t* w, uint32_t* h,
                                  uint8_t* out, size_t cap, size_t* needed) -> int {
            auto* self = static_cast<FakeTextures*>(ctx);
            if (!self || tex_id != self->id) return 0;
            if (w) *w = self->width;
            if (h) *h = self->height;
            if (needed) *needed = self->rgba.size();
            if (!out || cap == 0) return 1;
            if (cap < self->rgba.size()) return 0;
            std::memcpy(out, self->rgba.data(), self->rgba.size());
            return 1;
        };
    }
};

FakeWindowInput* g_fake_wi = nullptr;
FakeTextures* g_fake_tex = nullptr;
std::atomic<HWND> g_fake_fg{nullptr};
std::atomic<bool> g_fake_iconic{false};
std::atomic<bool> g_fake_dwm{true};
std::atomic<bool> g_fake_excl_fs{false};

struct SyntheticTargetWindow {
    std::thread thread;
    HANDLE ready_event = nullptr;
    std::atomic<HWND> hwnd{nullptr};
    std::atomic<DWORD> tid{0};
    std::atomic<bool> stop{false};

    static LRESULT CALLBACK proc(HWND h, UINT m, WPARAM w, LPARAM l) {
        return DefWindowProcW(h, m, w, l);
    }

    bool start(int x, int y, int client_w, int client_h) {
        ready_event = CreateEventW(nullptr, TRUE, FALSE, nullptr);
        if (!ready_event) return false;
        thread = std::thread([=] {
            tid.store(GetCurrentThreadId(), std::memory_order_release);
            WNDCLASSEXW wc{};
            wc.cbSize = sizeof(wc);
            wc.lpfnWndProc = proc;
            wc.hInstance = GetModuleHandleW(nullptr);
            wc.lpszClassName = L"BSXDetachedTestTargetWindow";
            RegisterClassExW(&wc);
            HWND w = CreateWindowExW(
                0, L"BSXDetachedTestTargetWindow", L"Synthetic Game",
                WS_POPUP | WS_VISIBLE,
                x, y, client_w, client_h,
                nullptr, nullptr, wc.hInstance, nullptr);
            hwnd.store(w, std::memory_order_release);
            SetEvent(ready_event);
            MSG msg{};
            while (!stop.load(std::memory_order_acquire)) {
                while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
                    if (msg.message == WM_QUIT) {
                        stop.store(true, std::memory_order_release);
                        break;
                    }
                    TranslateMessage(&msg);
                    DispatchMessageW(&msg);
                }
                if (stop.load(std::memory_order_acquire)) break;
                MsgWaitForMultipleObjects(0, nullptr, FALSE, 10, QS_ALLINPUT);
            }
            if (w) DestroyWindow(w);
            hwnd.store(nullptr, std::memory_order_release);
        });
        WaitForSingleObject(ready_event, 5000);
        return hwnd.load(std::memory_order_acquire) != nullptr;
    }

    void move_and_resize(int x, int y, int w, int h) {
        HWND target = hwnd.load(std::memory_order_acquire);
        if (target) {
            SetWindowPos(target, nullptr, x, y, w, h, SWP_NOZORDER | SWP_NOACTIVATE);
        }
    }

    ~SyntheticTargetWindow() {
        stop.store(true, std::memory_order_release);
        const DWORD t = tid.load(std::memory_order_acquire);
        if (t) PostThreadMessageW(t, WM_QUIT, 0, 0);
        if (thread.joinable()) thread.join();
        if (ready_event) CloseHandle(ready_event);
    }
};

void init_test_app(App& a, LogCapture& log) {
    g_log = &log;
    a.api = {};
    a.api.struct_size = sizeof(a.api);
    a.api.api_version = 3;
    a.api.bsx_version = "test";
    a.api.plugin_dir_utf8 = ".";
    a.api.log = [](bsx_plugin*, bsx_log_level, const char* text) {
        if (g_log) g_log->add(text);
    };
    a.api.set_status = [](bsx_plugin*, const char* text) {
        if (g_log) g_log->set_status(text);
    };
    a.api.get_service = [](const char* name) -> void* {
        if (!name) return nullptr;
        if (g_fake_wi && std::strcmp(name, bsx::window_input_service) == 0) {
            return &g_fake_wi->service;
        }
        if (g_fake_tex && std::strcmp(name, BSX_LUA_TEXTURES_SERVICE) == 0) {
            return &g_fake_tex->service;
        }
        return nullptr;
    };
}

template <class Pred>
bool wait_until(Pred&& pred, int timeout_ms = 3000) {
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(timeout_ms);
    while (std::chrono::steady_clock::now() < deadline) {
        if (pred()) return true;
        Sleep(10);
    }
    return pred();
}

void test_backend_parsing() {
    CHECK(parse_detached_backend_choice("auto") == DetachedBackendChoice::Auto);
    CHECK(parse_detached_backend_choice("  AUTO \t") == DetachedBackendChoice::Auto);
    CHECK(parse_detached_backend_choice("detached") == DetachedBackendChoice::Detached);
    CHECK(parse_detached_backend_choice("Detached") == DetachedBackendChoice::Detached);
    CHECK(parse_detached_backend_choice("dcomp") == DetachedBackendChoice::Detached);
    CHECK(parse_detached_backend_choice("DirectComposition") == DetachedBackendChoice::Detached);
    CHECK(parse_detached_backend_choice("dx12") == DetachedBackendChoice::Dx12);
    CHECK(parse_detached_backend_choice("D3D12") == DetachedBackendChoice::Dx12);
    CHECK(parse_detached_backend_choice("reshade") == DetachedBackendChoice::Reshade);
    CHECK(parse_detached_backend_choice("ReShade") == DetachedBackendChoice::Reshade);
    CHECK(parse_detached_backend_choice("") == DetachedBackendChoice::Auto);
    CHECK(parse_detached_backend_choice("unknown_value") == DetachedBackendChoice::Auto);

    bsx_interface api{};
    CHECK(read_detached_backend_choice(api) == DetachedBackendChoice::Auto);
    static const char* configured = "detached";
    api.config_string = [](bsx_plugin*, const char*, const char*, const char*, char* out, size_t cap) -> size_t {
        const size_t n = std::strlen(configured);
        if (out && cap > 0) {
            const size_t cp = n < cap - 1 ? n : cap - 1;
            std::memcpy(out, configured, cp);
            out[cp] = '\0';
        }
        return n;
    };
    CHECK(read_detached_backend_choice(api) == DetachedBackendChoice::Detached);
    configured = "dx12";
    CHECK(read_detached_backend_choice(api) == DetachedBackendChoice::Dx12);
    configured = "reshade";
    CHECK(read_detached_backend_choice(api) == DetachedBackendChoice::Reshade);
    std::cout << "PASS backend parsing\n";
}

// Windows offers no swap chains to a process in session 0, such as a CI runner that is a service.
bool in_session_0() {
    DWORD session = 1;
    return ProcessIdToSessionId(GetCurrentProcessId(), &session) && session == 0;
}

// False when this machine can't run the rest: session 0, and the real swap chain failed there.
bool test_fallback_logic() {
    bool swap_chain = true;
    DetachedTestConfig cfg{};
    cfg.is_dwm_enabled = []() -> bool { return g_fake_dwm.load(); };
    cfg.foreground_window = []() -> HWND { return g_fake_fg.load(); };
    cfg.is_iconic = [](HWND) -> bool { return g_fake_iconic.load(); };
    cfg.force_warp = true;
    set_detached_test_config_for_tests(&cfg);

    // 1. DWM disabled -> clean false without disabling App so Backend=auto can fall back.
    {
        App a;
        LogCapture log;
        FakeWindowInput wi;
        g_fake_wi = &wi;
        g_fake_tex = nullptr;
        g_fake_dwm = false;
        init_test_app(a, log);
        CHECK(!start_detached_renderer(a, GetModuleHandleW(nullptr)));
        CHECK(!a.off && a.startup.pending() && !detached_renderer_active(a));
        CHECK(log.contains("DWM composition is disabled"));
        g_fake_dwm = true;
    }

    // 2. Missing BSX.WindowInput/1 -> clean false without disabling App.
    {
        App a;
        LogCapture log;
        g_fake_wi = nullptr;
        init_test_app(a, log);
        CHECK(!start_detached_renderer(a, GetModuleHandleW(nullptr)));
        CHECK(!a.off && a.startup.pending() && !detached_renderer_active(a));
        CHECK(log.contains("BSX.WindowInput/1"));
    }

    // 3. Simulated D3D11 failure -> clean false without disabling App.
    {
        App a;
        LogCapture log;
        FakeWindowInput wi;
        g_fake_wi = &wi;
        init_test_app(a, log);
        cfg.simulate_d3d11_failure = true;
        CHECK(!start_detached_renderer(a, GetModuleHandleW(nullptr)));
        CHECK(!a.off && a.startup.pending() && !detached_renderer_active(a));
        CHECK(log.contains("simulated D3D11"));
        cfg.simulate_d3d11_failure = false;
    }

    // 4. Simulated CreateSwapChainForComposition failure -> clean false.
    {
        App a;
        LogCapture log;
        FakeWindowInput wi;
        g_fake_wi = &wi;
        init_test_app(a, log);
        cfg.simulate_swapchain_failure = true;
        CHECK(!start_detached_renderer(a, GetModuleHandleW(nullptr)));
        CHECK(!a.off && a.startup.pending() && !detached_renderer_active(a));
        CHECK(log.contains("simulated CreateSwapChainForComposition"));
        cfg.simulate_swapchain_failure = false;
    }

    // 5. Simulated DComp failure -> clean false without disabling App. In session 0 the real
    //    swap chain before it fails first, and that has to end just as cleanly.
    {
        App a;
        LogCapture log;
        FakeWindowInput wi;
        g_fake_wi = &wi;
        init_test_app(a, log);
        cfg.simulate_dcomp_failure = true;
        CHECK(!start_detached_renderer(a, GetModuleHandleW(nullptr)));
        CHECK(!a.off && a.startup.pending() && !detached_renderer_active(a));
        swap_chain = !(in_session_0() && log.contains("CreateSwapChainForComposition failed"));
        CHECK(!swap_chain || log.contains("simulated DCompositionCreateDevice"));
        cfg.simulate_dcomp_failure = false;
    }

    // 6. Startup cancelled while waiting for game_hwnd -> exits cleanly with no leak.
    {
        App a;
        LogCapture log;
        FakeWindowInput wi;
        wi.attached = nullptr;
        g_fake_wi = &wi;
        init_test_app(a, log);
        std::thread canceler([&] {
            Sleep(60);
            a.startup.cancel();
        });
        CHECK(!start_detached_renderer(a, GetModuleHandleW(nullptr)));
        canceler.join();
        CHECK(!a.startup.pending() && !detached_renderer_active(a));
    }

    set_detached_test_config_for_tests(nullptr);
    g_fake_wi = nullptr;
    std::cout << "PASS fallback and preflight logic\n";
    return swap_chain;
}

void test_detached_lifecycle_and_rendering() {
    SyntheticTargetWindow target;
    CHECK(target.start(120, 100, 640, 480));
    HWND target_hwnd = target.hwnd.load(std::memory_order_acquire);
    CHECK(target_hwnd && IsWindow(target_hwnd));

    SyntheticTargetWindow other;
    CHECK(other.start(40, 40, 320, 240));
    HWND other_hwnd = other.hwnd.load(std::memory_order_acquire);
    CHECK(other_hwnd && IsWindow(other_hwnd));

    DetachedTestConfig cfg{};
    cfg.is_dwm_enabled = []() -> bool { return true; };
    cfg.foreground_window = []() -> HWND { return g_fake_fg.load(); };
    cfg.is_iconic = [](HWND) -> bool { return g_fake_iconic.load(); };
    cfg.is_exclusive_fullscreen = []() -> bool { return g_fake_excl_fs.load(); };
    cfg.force_warp = true;
    set_detached_test_config_for_tests(&cfg);

    g_fake_fg = target_hwnd;
    g_fake_iconic = false;
    g_fake_excl_fs = false;

    FakeWindowInput wi;
    wi.attached.store(target_hwnd, std::memory_order_release);
    FakeTextures tex;
    g_fake_wi = &wi;
    g_fake_tex = &tex;

    App a;
    LogCapture log;
    init_test_app(a, log);
    a.model.versions = "BSX test / CDAL test";
    a.config.debug = false;

    CHECK(start_detached_renderer(a, GetModuleHandleW(nullptr)));
    CHECK(a.startup.ready() && !a.off && detached_renderer_active(a));
    CHECK(wi.filter != nullptr && wi.filter_user == &a);
    CHECK(a.framegen.enabled() != FgState::on);
    CHECK(GetModuleHandleW(L"d3d12.dll") == nullptr);

    DetachedDiagnostics diag{};
    CHECK(detached_renderer_diagnostics(a, diag));
    CHECK(diag.overlay_hwnd != nullptr && IsWindow(diag.overlay_hwnd));
    CHECK(diag.target_hwnd == target_hwnd);
    CHECK(diag.using_warp);
    CHECK(diag.font_mouse_cursor_valid); // PF-111 invariant

    // Verify exact window styles and unowned contract (never cross-thread GWLP_HWNDPARENT).
    const LONG_PTR ex_style = GetWindowLongPtrW(diag.overlay_hwnd, GWL_EXSTYLE);
    constexpr LONG_PTR kRequiredEx = WS_EX_TOPMOST | WS_EX_LAYERED | WS_EX_NOREDIRECTIONBITMAP |
                                     WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE | WS_EX_TRANSPARENT;
    CHECK((ex_style & kRequiredEx) == kRequiredEx);
    CHECK(GetWindowLongPtrW(diag.overlay_hwnd, GWLP_HWNDPARENT) == 0);
    CHECK(GetWindow(diag.overlay_hwnd, GW_OWNER) == nullptr);
    wchar_t cls[64]{};
    CHECK(GetClassNameW(diag.overlay_hwnd, cls, 64) > 0);
    CHECK(std::wcscmp(cls, L"BSXOverlayHostClass") == 0);

    // 1. Idle state must keep overlay window hidden.
    CHECK(!IsWindowVisible(diag.overlay_hwnd));
    CHECK(!diag.visible);

    // 2. Opening overlay shows window synced to target client rect and renders ImGui frames.
    a.open = true;
    detached_renderer_frame(a);
    CHECK(wait_until([&] {
        return detached_renderer_diagnostics(a, diag) && diag.visible && diag.rendered_frames >= 2;
    }));
    CHECK(IsWindowVisible(diag.overlay_hwnd) != FALSE);
    CHECK((GetWindowLongPtrW(diag.overlay_hwnd, GWL_EXSTYLE) & WS_EX_TOPMOST) != 0);
    CHECK(log.contains("Overlay detached first present:"));
    CHECK(log.contains("Overlay detached first menu present:"));
    CHECK(!diag.exclusive_fullscreen);

    RECT client_rc{};
    CHECK(GetClientRect(target_hwnd, &client_rc));
    POINT origin{client_rc.left, client_rc.top};
    CHECK(ClientToScreen(target_hwnd, &origin));
    RECT ov_rc{};
    CHECK(GetWindowRect(diag.overlay_hwnd, &ov_rc));
    CHECK(ov_rc.left == origin.x && ov_rc.top == origin.y);
    CHECK((ov_rc.right - ov_rc.left) == (client_rc.right - client_rc.left));
    CHECK((ov_rc.bottom - ov_rc.top) == (client_rc.bottom - client_rc.top));
    CHECK(diag.swap_width == static_cast<uint32_t>(client_rc.right - client_rc.left));
    CHECK(diag.swap_height == static_cast<uint32_t>(client_rc.bottom - client_rc.top));

    // 3. Moving and resizing target window updates overlay rect and resizes D3D11 swap chain.
    const uint64_t resizes_before = diag.resize_count;
    target.move_and_resize(180, 140, 800, 600);
    detached_renderer_wake_for_tests(a);
    CHECK(wait_until([&] {
        return detached_renderer_diagnostics(a, diag) &&
               diag.swap_width == 800u && diag.swap_height == 600u &&
               diag.resize_count > resizes_before;
    }));
    CHECK(GetClientRect(target_hwnd, &client_rc));
    origin = {client_rc.left, client_rc.top};
    CHECK(ClientToScreen(target_hwnd, &origin));
    CHECK(GetWindowRect(diag.overlay_hwnd, &ov_rc));
    CHECK(ov_rc.left == origin.x && ov_rc.top == origin.y);
    CHECK((ov_rc.right - ov_rc.left) == 800 && (ov_rc.bottom - ov_rc.top) == 600);

    // 4. BSX.Lua.Textures/1 upload via D3D11Texture2D + SRV cache, then prune when cleared.
    {
        std::lock_guard<std::recursive_mutex> lock(a.mutex);
        bsx_lua_draw_primitive_v4 img{};
        img.kind = BSX_LUA_DRAW_IMAGE;
        img.x1 = 10.0f; img.y1 = 10.0f; img.x2 = 42.0f; img.y2 = 42.0f;
        img.color = 0xFFFFFFFFu;
        img.texture_id = tex.id;
        a.model.draws.push_back(img);
        a.has_draws = true;
    }
    const uint64_t frames_before_tex = diag.rendered_frames;
    detached_renderer_frame(a);
    CHECK(wait_until([&] {
        return detached_renderer_diagnostics(a, diag) &&
               diag.rendered_frames > frames_before_tex + 1 &&
               diag.uploaded_textures == 1u;
    }));
    {
        std::lock_guard<std::recursive_mutex> lock(a.mutex);
        a.model.draws.clear();
        a.has_draws = false;
    }
    const uint64_t frames_after_clear = diag.rendered_frames;
    detached_renderer_frame(a);
    CHECK(wait_until([&] {
        return detached_renderer_diagnostics(a, diag) &&
               diag.rendered_frames > frames_after_clear + 1 &&
               diag.uploaded_textures == 0u;
    }));

    // 5. Auto-hide on focus loss (Alt+Tab) and minimize, restore on refocus.
    g_fake_fg = other_hwnd;
    detached_renderer_wake_for_tests(a);
    CHECK(wait_until([&] {
        return detached_renderer_diagnostics(a, diag) && !diag.visible && !IsWindowVisible(diag.overlay_hwnd);
    }));

    g_fake_fg = target_hwnd;
    detached_renderer_wake_for_tests(a);
    CHECK(wait_until([&] {
        return detached_renderer_diagnostics(a, diag) && diag.visible && IsWindowVisible(diag.overlay_hwnd);
    }));

    g_fake_iconic = true;
    detached_renderer_wake_for_tests(a);
    CHECK(wait_until([&] {
        return detached_renderer_diagnostics(a, diag) && !diag.visible && !IsWindowVisible(diag.overlay_hwnd);
    }));

    g_fake_iconic = false;
    detached_renderer_wake_for_tests(a);
    CHECK(wait_until([&] {
        return detached_renderer_diagnostics(a, diag) && diag.visible && IsWindowVisible(diag.overlay_hwnd);
    }));

    // 6. WM_KILLFOCUS closes interactive menu and hides window immediately.
    intptr_t filter_res = 0;
    CHECK(!wi.filter(reinterpret_cast<uintptr_t>(target_hwnd), WM_KILLFOCUS, 0, 0, &filter_res, wi.filter_user));
    CHECK(!a.open.load());
    CHECK(wait_until([&] {
        return detached_renderer_diagnostics(a, diag) && !diag.visible && !IsWindowVisible(diag.overlay_hwnd);
    }));

    // 6a. Regression: WM_KILLFOCUS while target stays foreground must NOT permanently
    //     latch focus_lost when user triggers toggle hotkey (detached_renderer_notify_user_open).
    a.open = true;
    detached_renderer_notify_user_open(a);
    CHECK(wait_until([&] {
        return detached_renderer_diagnostics(a, diag) && diag.visible && IsWindowVisible(diag.overlay_hwnd) != FALSE;
    }));
    CHECK(log.contains("cleared stale focus_lost latch"));

    // 6b. Regression: WM_KILLFOCUS while target stays foreground also recovers when a
    //     live key message arrives for the foreground target window without WM_SETFOCUS.
    CHECK(!wi.filter(reinterpret_cast<uintptr_t>(target_hwnd), WM_KILLFOCUS, 0, 0, &filter_res, wi.filter_user));
    CHECK(wait_until([&] {
        return detached_renderer_diagnostics(a, diag) && !diag.visible && !IsWindowVisible(diag.overlay_hwnd);
    }));
    CHECK(!wi.filter(reinterpret_cast<uintptr_t>(target_hwnd), WM_KEYDOWN, VK_F10, 0x00440001, &filter_res, wi.filter_user));
    a.open = true;
    detached_renderer_frame(a);
    CHECK(wait_until([&] {
        return detached_renderer_diagnostics(a, diag) && diag.visible && IsWindowVisible(diag.overlay_hwnd) != FALSE;
    }));

    // 6c. Suppression diagnostic logs when menu is open while target is not foreground.
    g_fake_fg = other_hwnd;
    detached_renderer_wake_for_tests(a);
    CHECK(wait_until([&] {
        return detached_renderer_diagnostics(a, diag) && !diag.visible &&
               log.contains("Overlay detached menu suppressed:");
    }));
    g_fake_fg = target_hwnd;
    detached_renderer_wake_for_tests(a);
    CHECK(wait_until([&] {
        return detached_renderer_diagnostics(a, diag) && diag.visible && IsWindowVisible(diag.overlay_hwnd) != FALSE;
    }));

    // Restore via WM_SETFOCUS path as well.
    CHECK(!wi.filter(reinterpret_cast<uintptr_t>(target_hwnd), WM_KILLFOCUS, 0, 0, &filter_res, wi.filter_user));
    CHECK(wait_until([&] {
        return detached_renderer_diagnostics(a, diag) && !diag.visible && !IsWindowVisible(diag.overlay_hwnd);
    }));
    CHECK(!wi.filter(reinterpret_cast<uintptr_t>(target_hwnd), WM_SETFOCUS, 0, 0, &filter_res, wi.filter_user));
    a.open = true;
    detached_renderer_frame(a);
    CHECK(wait_until([&] {
        return detached_renderer_diagnostics(a, diag) && diag.visible;
    }));

    // 7. Input filter consumes mouse/key events while interactive; Esc respects guards.
    CHECK(wi.filter(reinterpret_cast<uintptr_t>(target_hwnd), WM_MOUSEMOVE, 0, MAKELPARAM(100, 100), &filter_res, wi.filter_user));

    // 7a. Esc does NOT close while capturing_hotkey is true.
    {
        std::lock_guard<std::recursive_mutex> lock(a.mutex);
        a.capturing_hotkey = true;
    }
    const uint64_t f_before_esc1 = diag.rendered_frames;
    CHECK(wi.filter(reinterpret_cast<uintptr_t>(target_hwnd), WM_KEYDOWN, VK_ESCAPE, 0x00010001, &filter_res, wi.filter_user));
    CHECK(wi.filter(reinterpret_cast<uintptr_t>(target_hwnd), WM_KEYUP, VK_ESCAPE, static_cast<intptr_t>(0xC0010001u), &filter_res, wi.filter_user));
    CHECK(wait_until([&] {
        return detached_renderer_diagnostics(a, diag) && diag.rendered_frames > f_before_esc1 + 1;
    }));
    CHECK(a.open.load() && !a.play_through.load());
    {
        std::lock_guard<std::recursive_mutex> lock(a.mutex);
        a.capturing_hotkey = false;
    }

    // Wait one clean frame with no Escape pressed before next Esc test.
    const uint64_t f_settle = diag.rendered_frames;
    CHECK(wait_until([&] {
        return detached_renderer_diagnostics(a, diag) && diag.rendered_frames > f_settle + 1;
    }));

    // 7b. Esc switches to play_through when keep_visible is enabled.
    a.keep_visible = true;
    a.play_through = false;
    CHECK(wi.filter(reinterpret_cast<uintptr_t>(target_hwnd), WM_KEYDOWN, VK_ESCAPE, 0x00010001, &filter_res, wi.filter_user));
    CHECK(wi.filter(reinterpret_cast<uintptr_t>(target_hwnd), WM_KEYUP, VK_ESCAPE, static_cast<intptr_t>(0xC0010001u), &filter_res, wi.filter_user));
    CHECK(wait_until([&] { return a.play_through.load(); }));
    CHECK(a.open.load());

    // 7c. Esc closes overlay when keep_visible is disabled and hides host window.
    a.keep_visible = false;
    a.play_through = false;
    a.open = true;
    detached_renderer_frame(a);
    const uint64_t f_reopen = diag.rendered_frames;
    CHECK(wait_until([&] {
        return detached_renderer_diagnostics(a, diag) && diag.rendered_frames > f_reopen + 1;
    }));
    CHECK(wi.filter(reinterpret_cast<uintptr_t>(target_hwnd), WM_KEYDOWN, VK_ESCAPE, 0x00010001, &filter_res, wi.filter_user));
    CHECK(wi.filter(reinterpret_cast<uintptr_t>(target_hwnd), WM_KEYUP, VK_ESCAPE, static_cast<intptr_t>(0xC0010001u), &filter_res, wi.filter_user));
    CHECK(wait_until([&] {
        return !a.open.load() && detached_renderer_diagnostics(a, diag) && !diag.visible && !IsWindowVisible(diag.overlay_hwnd);
    }));

    // 8. DXGI_ERROR_DEVICE_REMOVED recovery recreates D3D11 + DComp + ImGui cleanly.
    a.open = true;
    detached_renderer_frame(a);
    CHECK(wait_until([&] {
        return detached_renderer_diagnostics(a, diag) && diag.visible;
    }));
    const uint64_t frames_before_dev_lost = diag.rendered_frames;
    CHECK(detached_renderer_inject_device_removed_for_tests(a));
    CHECK(wait_until([&] {
        return detached_renderer_diagnostics(a, diag) &&
               diag.device_recoveries >= 1u &&
               diag.rendered_frames > frames_before_dev_lost &&
               diag.visible && !a.off;
    }, 5000));
    CHECK(log.contains("recovered after DXGI device removal/reset"));

    // 8b. Exclusive fullscreen pauses detached overlay, releases input, and resumes when cleared.
    g_fake_excl_fs = true;
    detached_renderer_wake_for_tests(a);
    CHECK(wait_until([&] {
        return detached_renderer_diagnostics(a, diag) && diag.exclusive_fullscreen &&
               !diag.visible && !IsWindowVisible(diag.overlay_hwnd);
    }));
    CHECK(log.contains("exclusive fullscreen (QUNS=3)"));
    CHECK(!wi.filter(reinterpret_cast<uintptr_t>(target_hwnd), WM_MOUSEMOVE, 0, MAKELPARAM(50, 50), &filter_res, wi.filter_user));

    g_fake_excl_fs = false;
    detached_renderer_wake_for_tests(a);
    CHECK(wait_until([&] {
        return detached_renderer_diagnostics(a, diag) && !diag.exclusive_fullscreen &&
               diag.visible && IsWindowVisible(diag.overlay_hwnd) != FALSE;
    }));
    CHECK(log.contains("exclusive fullscreen cleared"));

    // 8c. The game replaces its window: the overlay hides, then follows to the new one.
    SyntheticTargetWindow second;
    CHECK(second.start(140, 140, 640, 480));
    CHECK(!wi.filter(reinterpret_cast<uintptr_t>(target_hwnd), WM_NCDESTROY, 0, 0, &filter_res, wi.filter_user));
    wi.attached = nullptr;
    CHECK(wait_until([&] {
        return detached_renderer_diagnostics(a, diag) && !diag.visible && !diag.target_hwnd;
    }));
    CHECK(!a.off && !a.open && log.contains("the game window closed"));
    const HWND second_hwnd = second.hwnd.load();
    wi.attached = second_hwnd;
    g_fake_fg = second_hwnd;
    a.open = true;
    detached_renderer_frame(a);
    CHECK(wait_until([&] {
        return detached_renderer_diagnostics(a, diag) && diag.visible && diag.target_hwnd == second_hwnd;
    }, 5000));
    CHECK(log.contains("now on the game's new window"));

    // 9. Clean shutdown destroys host window, joins thread, and renders late filter calls safe.
    const HWND saved_overlay_hwnd = diag.overlay_hwnd;
    detached_renderer_shutdown(a);
    CHECK(!detached_renderer_active(a));
    CHECK(!IsWindow(saved_overlay_hwnd));
    CHECK(!wi.filter(reinterpret_cast<uintptr_t>(target_hwnd), WM_MOUSEMOVE, 0, 0, &filter_res, wi.filter_user));

    set_detached_test_config_for_tests(nullptr);
    g_fake_wi = nullptr;
    g_fake_tex = nullptr;
    std::cout << "PASS detached lifecycle, geometry sync, focus auto-hide, Esc close, Lua texture, and device recovery\n";
}

} // namespace

int main() {
    try {
        test_backend_parsing();
        if (!test_fallback_logic()) {
            std::cout << "SKIP detached lifecycle: no swap chains in session 0\n";
            return 77; // SKIP_RETURN_CODE in CMakeLists.txt
        }
        test_detached_lifecycle_and_rendering();
        std::cout << "PASS bsx_overlay_detached_tests\n";
        return 0;
    } catch (const std::exception& e) {
        std::cerr << "FAIL: " << e.what() << '\n';
        return 1;
    }
}
