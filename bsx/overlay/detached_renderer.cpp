// SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0
#include "detached_renderer.hpp"
#include "custom_ui_renderer.hpp"
#include "player_page.hpp"
#include "hub_chrome.hpp"
#include "overlay.hpp"
#include "bidi_arabic.hpp"
#include "font_atlas.hpp"
#include "hotkey_capture.hpp"
#include "input.hpp"
#include "item_width.hpp"
#include "theme.hpp"
#include "../src/window_input.hpp"

#include <d3d11.h>
#include <dxgi1_2.h>
#include <dcomp.h>
#include <dwmapi.h>
#include <shellapi.h>
#include <wrl/client.h>

#include <imgui.h>
#include <imgui_impl_dx11.h>
#include <imgui_impl_win32.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <memory>
#include <mutex>
#include <stdexcept>
#include <string>
#include <thread>
#include <utility>
#include <vector>

namespace bsx::overlay {
using Microsoft::WRL::ComPtr;

namespace {

using PFN_D3D11CreateDevice = HRESULT (WINAPI*)(
    IDXGIAdapter*, D3D_DRIVER_TYPE, HMODULE, UINT,
    const D3D_FEATURE_LEVEL*, UINT, UINT,
    ID3D11Device**, D3D_FEATURE_LEVEL*, ID3D11DeviceContext**);

using PFN_DCompositionCreateDevice = HRESULT (WINAPI*)(
    IDXGIDevice*, REFIID, void**);

struct System32GraphicsApi {
    HMODULE d3d11_mod = nullptr;
    HMODULE dcomp_mod = nullptr;
    PFN_D3D11CreateDevice create_device = nullptr;
    PFN_DCompositionCreateDevice create_dcomp = nullptr;
};

HMODULE load_system32_dll(const wchar_t* filename) noexcept {
    if (!filename || !filename[0]) return nullptr;
    wchar_t sys_dir[MAX_PATH]{};
    const UINT len = GetSystemDirectoryW(sys_dir, MAX_PATH);
    if (len == 0 || len >= MAX_PATH - 32) return nullptr;
    std::wstring full(sys_dir, len);
    if (!full.empty() && full.back() != L'\\') full.push_back(L'\\');
    full += filename;
    // Use LOAD_WITH_ALTERED_SEARCH_PATH so System32 dependencies resolve from
    // System32 rather than the game's bin64 proxy folder.
    HMODULE mod = LoadLibraryExW(full.c_str(), nullptr, LOAD_WITH_ALTERED_SEARCH_PATH);
    if (!mod) mod = LoadLibraryW(full.c_str());
    return mod;
}

bool resolve_system32_graphics(System32GraphicsApi& out, std::string& err) {
    static std::mutex load_mutex;
    static System32GraphicsApi cached{};
    std::lock_guard<std::mutex> lock(load_mutex);
    if (!cached.d3d11_mod) {
        cached.d3d11_mod = load_system32_dll(L"d3d11.dll");
        if (!cached.d3d11_mod) {
            err = "System32 d3d11.dll unavailable";
            return false;
        }
        cached.create_device = reinterpret_cast<PFN_D3D11CreateDevice>(
            GetProcAddress(cached.d3d11_mod, "D3D11CreateDevice"));
    }
    if (!cached.create_device) {
        err = "System32 d3d11.dll missing D3D11CreateDevice export";
        return false;
    }
    if (!cached.dcomp_mod) {
        cached.dcomp_mod = load_system32_dll(L"dcomp.dll");
        if (!cached.dcomp_mod) {
            err = "System32 dcomp.dll unavailable";
            return false;
        }
        cached.create_dcomp = reinterpret_cast<PFN_DCompositionCreateDevice>(
            GetProcAddress(cached.dcomp_mod, "DCompositionCreateDevice"));
    }
    if (!cached.create_dcomp) {
        err = "System32 dcomp.dll missing DCompositionCreateDevice export";
        return false;
    }
    out = cached;
    return true;
}

std::atomic<const DetachedTestConfig*> g_test_config{nullptr};

bool check_dwm_enabled() noexcept {
    if (const auto* tc = g_test_config.load(std::memory_order_acquire); tc && tc->is_dwm_enabled) {
        return tc->is_dwm_enabled();
    }
    BOOL enabled = FALSE;
    return SUCCEEDED(DwmIsCompositionEnabled(&enabled)) && enabled == TRUE;
}

HWND query_foreground_window() noexcept {
    if (const auto* tc = g_test_config.load(std::memory_order_acquire); tc && tc->foreground_window) {
        return tc->foreground_window();
    }
    return GetForegroundWindow();
}

bool query_is_iconic(HWND hwnd) noexcept {
    if (const auto* tc = g_test_config.load(std::memory_order_acquire); tc && tc->is_iconic) {
        return tc->is_iconic(hwnd);
    }
    return IsIconic(hwnd) != FALSE;
}

int query_notification_state() noexcept {
    if (const auto* tc = g_test_config.load(std::memory_order_acquire); tc && tc->is_exclusive_fullscreen) {
        return tc->is_exclusive_fullscreen()
            ? static_cast<int>(QUNS_RUNNING_D3D_FULL_SCREEN)
            : static_cast<int>(QUNS_ACCEPTS_NOTIFICATIONS);
    }
    QUERY_USER_NOTIFICATION_STATE state = QUNS_ACCEPTS_NOTIFICATIONS;
    if (SUCCEEDED(SHQueryUserNotificationState(&state))) {
        return static_cast<int>(state);
    }
    return static_cast<int>(QUNS_ACCEPTS_NOTIFICATIONS);
}

bool is_target_above_overlay(HWND target, HWND overlay) noexcept {
    if (!target || !overlay) return false;
    HWND cur = GetWindow(overlay, GW_HWNDPREV);
    for (int steps = 0; cur && steps < 64; ++steps) {
        if (cur == target) return true;
        cur = GetWindow(cur, GW_HWNDPREV);
    }
    return false;
}

struct TargetGeometry {
    int x = 0, y = 0;
    int width = 0, height = 0;
    bool valid = false;
};

TargetGeometry query_target_client_rect(HWND target) noexcept {
    TargetGeometry g{};
    if (!target || !IsWindow(target)) return g;
    RECT rc{};
    if (!GetClientRect(target, &rc)) return g;
    const int w = rc.right - rc.left;
    const int h = rc.bottom - rc.top;
    if (w <= 0 || h <= 0) return g;
    POINT pt{rc.left, rc.top};
    if (!ClientToScreen(target, &pt)) return g;
    g.x = pt.x;
    g.y = pt.y;
    g.width = w;
    g.height = h;
    g.valid = true;
    return g;
}

struct Context {
    ImGuiContext* before;
    explicit Context(ImGuiContext* ctx) noexcept : before(ImGui::GetCurrentContext()) {
        ImGui::SetCurrentContext(ctx);
    }
    ~Context() { ImGui::SetCurrentContext(before); }
};

thread_local bool g_reset_hud_pos = false;
thread_local float g_hud_vw = 1920.0f, g_hud_vh = 1080.0f;
thread_local bool clamp_item_widths = false;
struct ScopedItemWidthClamp {
    bool prev;
    explicit ScopedItemWidthClamp(bool enable) noexcept : prev(clamp_item_widths) { clamp_item_widths = enable; }
    ~ScopedItemWidthClamp() noexcept { clamp_item_widths = prev; }
};

void fit_labeled_item_width(const char* label) {
    if (!clamp_item_widths || !label || !label[0]) return;
    const float label_w = ImGui::CalcTextSize(label, nullptr, true, -1.0f).x;
    if (label_w <= 0.0f) return;
    const float avail_x = ImGui::GetContentRegionAvail().x;
    const float planned_w = ImGui::CalcItemWidth();
    const float fitted = fit_labeled_width(planned_w, avail_x, label_w, ImGui::GetStyle().ItemInnerSpacing.x);
    if (fitted < planned_w) ImGui::SetNextItemWidth(fitted);
}

constexpr wchar_t kHostWindowClass[] = L"BSXOverlayHostClass";
constexpr uint32_t kInitialSurfaceSize = 64u;
constexpr const char* kDetachedOn = "on: detached DirectComposition overlay; toggle with configured key";
// Losses without a stable minute in between; past that the overlay itself may be the cause.
constexpr unsigned kMaxDeviceRecoveries = 5u;
constexpr unsigned kMaxFailedRecoveries = 12u; // about five minutes with the back-off

struct DetachedRenderer;
thread_local DetachedRenderer* tls_detached_renderer = nullptr;
thread_local SkinRenderEnv tls_skin_env{};

LRESULT CALLBACK host_wnd_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp);
void CALLBACK win_event_proc(HWINEVENTHOOK, DWORD event, HWND hwnd, LONG id_object, LONG id_child, DWORD, DWORD);

struct DetachedRenderer {
    App& a;
    HMODULE module = nullptr;
    System32GraphicsApi gfx{};

    HANDLE wake_event = nullptr;
    HANDLE init_event = nullptr;
    std::thread worker_thread;
    std::atomic<DWORD> worker_tid{0};
    std::atomic<bool> stop_requested{false};
    std::atomic<bool> init_ok{false};
    std::string init_error;

    std::atomic<HWND> target_hwnd{nullptr};
    std::atomic<bool> target_attached_dirty{false};
    std::atomic<bool> win_ready{false};
    std::atomic<bool> window_lost{false}; // set on the window thread
    WindowInputService* input = nullptr;  // set before attach_target
    WindowFilter filter = nullptr;
    std::atomic<bool> focus_lost{false};
    std::atomic<bool> stale_focus_cleared{false};
    std::atomic<uint64_t> user_open_seq{0};
    std::atomic<bool> win_event_dirty{false};
    std::atomic<bool> inject_device_removed{false};

    // Owned exclusively by DetachedOverlayThread:
    std::chrono::steady_clock::time_point next_window_check{}, last_recovery{}, next_recovery{};
    bool target_lost = false;
    unsigned recent_recoveries = 0, failed_recoveries = 0;
    HWND overlay_hwnd = nullptr;
    HWINEVENTHOOK hook_fg = nullptr;
    HWINEVENTHOOK hook_min = nullptr;
    HWINEVENTHOOK hook_loc = nullptr;

    ComPtr<ID3D11Device> d3d_device;
    ComPtr<ID3D11DeviceContext> d3d_context;
    ComPtr<IDXGIDevice> dxgi_device;
    ComPtr<IDXGIFactory2> dxgi_factory;
    ComPtr<IDXGISwapChain1> swap_chain;
    ComPtr<ID3D11RenderTargetView> rtv;
    ComPtr<IDCompositionDevice> dcomp_device;
    ComPtr<IDCompositionTarget> dcomp_target;
    ComPtr<IDCompositionVisual> dcomp_visual;

    ImGuiContext* context = nullptr;
    bool dx11_ready = false;
    bool using_warp = false;
    bool font_mouse_cursor_valid = false;
    std::array<ImFont*, BSX_LUA_FONT_COUNT> draw_fonts{};
    std::map<std::string, ImFont*> custom_fonts;
    uint64_t loaded_custom_font_gen = 0;
    FontProfile loaded_font_profile = FontProfile::Base;
    int loaded_font_px = 16;
    OverlayTheme loaded_theme = OverlayTheme::CrimsonDark;
    float loaded_ui_scale = 1.0f;
    int loaded_overlay_alpha = 96;
    ImVector<ImWchar> font_cjk_ranges;

    struct LuaTexture {
        uint64_t texture_id = 0;
        uint32_t width = 0, height = 0;
        ComPtr<ID3D11Texture2D> texture;
        ComPtr<ID3D11ShaderResourceView> srv;
    };
    std::vector<LuaTexture> lua_textures;
    struct CustomUiTexture {
        std::string path;
        uint32_t width = 0, height = 0;
        ComPtr<ID3D11Texture2D> texture;
        ComPtr<ID3D11ShaderResourceView> srv;
        bool failed = false;
    };
    std::vector<CustomUiTexture> custom_ui_textures;
    CustomUiRenderer custom_ui_renderer;
    PlayerPageHost page_host;

    InputQueue input_events;
    GameReleases game_releases; // window thread only
    std::chrono::steady_clock::time_point ui_time{};
    std::chrono::steady_clock::time_point last_topmost_sync{};
    ULONGLONG diagnostic_time = GetTickCount64();
    uint64_t last_input_received = 0, last_input_forwarded = 0;

    bool prev_fg_was_target = false;
    bool prev_menu_or_solo = false;
    uint64_t logged_user_open_seq = 0;
    bool logged_first_present = false;
    bool logged_first_menu_present = false;
    bool logged_exclusive_warning = false;
    ULONGLONG last_present_warn_tick = 0;
    ULONGLONG last_suppress_log_tick = 0;
    HRESULT last_logged_present_hr = S_OK;
    int last_rect_x = 0, last_rect_y = 0, last_rect_w = 0, last_rect_h = 0;
    UINT swap_width = 0, swap_height = 0;
    float last_main_win_x = 0.0f, last_main_win_y = 0.0f;
    float last_main_win_w = 0.0f, last_main_win_h = 0.0f;
    bool last_main_win_drawn = false;
    bool last_main_win_collapsed = false;

    // Thread-safe diagnostic mirrors:
    mutable std::mutex diag_mutex;
    std::atomic<bool> window_visible{false};
    std::atomic<bool> exclusive_fullscreen{false};
    std::atomic<int32_t> last_present_hr{0};
    std::atomic<uint64_t> rendered_frames{0};
    std::atomic<uint64_t> resize_count{0};
    std::atomic<uint64_t> device_recoveries{0};
    DetachedDiagnostics diag_snapshot{};

    DetachedRenderer(App& app_, HMODULE mod_, const System32GraphicsApi& gfx_)
        : a(app_), module(mod_), gfx(gfx_) {
        wake_event = CreateEventW(nullptr, FALSE, FALSE, nullptr);
        init_event = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    }

    ~DetachedRenderer() {
        stop_and_join();
        if (wake_event) { CloseHandle(wake_event); wake_event = nullptr; }
        if (init_event) { CloseHandle(init_event); init_event = nullptr; }
    }

    void wake() noexcept {
        if (wake_event) SetEvent(wake_event);
    }

    bool is_window_visible() const noexcept {
        return window_visible.load(std::memory_order_relaxed);
    }

    void update_diagnostics() noexcept {
        std::lock_guard<std::mutex> lock(diag_mutex);
        diag_snapshot.overlay_hwnd = overlay_hwnd;
        diag_snapshot.target_hwnd = target_hwnd.load(std::memory_order_relaxed);
        diag_snapshot.rect_x = last_rect_x;
        diag_snapshot.rect_y = last_rect_y;
        diag_snapshot.rect_width = last_rect_w;
        diag_snapshot.rect_height = last_rect_h;
        diag_snapshot.swap_width = swap_width;
        diag_snapshot.swap_height = swap_height;
        diag_snapshot.visible = window_visible.load(std::memory_order_relaxed);
        diag_snapshot.using_warp = using_warp;
        diag_snapshot.font_mouse_cursor_valid = font_mouse_cursor_valid;
        diag_snapshot.exclusive_fullscreen = exclusive_fullscreen.load(std::memory_order_relaxed);
        diag_snapshot.last_present_hr = last_present_hr.load(std::memory_order_relaxed);
        diag_snapshot.rendered_frames = rendered_frames.load(std::memory_order_relaxed);
        diag_snapshot.resize_count = resize_count.load(std::memory_order_relaxed);
        diag_snapshot.device_recoveries = device_recoveries.load(std::memory_order_relaxed);
        diag_snapshot.uploaded_textures = lua_textures.size();
    }

    DetachedDiagnostics snapshot_diagnostics() const noexcept {
        std::lock_guard<std::mutex> lock(diag_mutex);
        DetachedDiagnostics copy = diag_snapshot;
        copy.target_hwnd = target_hwnd.load(std::memory_order_acquire);
        copy.visible = window_visible.load(std::memory_order_acquire);
        copy.exclusive_fullscreen = exclusive_fullscreen.load(std::memory_order_acquire);
        copy.last_present_hr = last_present_hr.load(std::memory_order_acquire);
        copy.rendered_frames = rendered_frames.load(std::memory_order_acquire);
        copy.resize_count = resize_count.load(std::memory_order_acquire);
        copy.device_recoveries = device_recoveries.load(std::memory_order_acquire);
        return copy;
    }

    bool start_thread() {
        if (!wake_event || !init_event) {
            init_error = "cannot create detached overlay synchronization events";
            return false;
        }
        worker_thread = std::thread([this] { thread_main(); });
        const DWORD wait_rc = WaitForSingleObject(init_event, 10000);
        if (wait_rc != WAIT_OBJECT_0) {
            init_error = "detached overlay thread initialization timed out";
            stop_and_join();
            return false;
        }
        if (!init_ok.load(std::memory_order_acquire)) {
            stop_and_join();
            return false;
        }
        return true;
    }

    void notify_user_open() noexcept {
        HWND target = target_hwnd.load(std::memory_order_acquire);
        if (target && query_foreground_window() == target) {
            if (focus_lost.exchange(false, std::memory_order_acq_rel)) {
                stale_focus_cleared.store(true, std::memory_order_release);
            }
            win_event_dirty.store(true, std::memory_order_release);
        }
        user_open_seq.fetch_add(1, std::memory_order_release);
        wake();
    }

    void attach_target(HWND target) noexcept {
        target_hwnd.store(target, std::memory_order_release);
        target_attached_dirty.store(true, std::memory_order_release);
        win_ready.store(true, std::memory_order_release);
        focus_lost.store(false, std::memory_order_release);
        wake();
    }

    void stop_and_join() noexcept {
        stop_requested.store(true, std::memory_order_release);
        win_ready.store(false, std::memory_order_release);
        wake();
        const DWORD tid = worker_tid.load(std::memory_order_acquire);
        if (tid != 0) {
            PostThreadMessageW(tid, WM_QUIT, 0, 0);
        }
        if (worker_thread.joinable()) {
            if (std::this_thread::get_id() != worker_thread.get_id()) {
                worker_thread.join();
            } else {
                worker_thread.detach();
            }
        }
    }

    ImFont* default_font() noexcept {
        return draw_fonts[0] ? draw_fonts[0] : ImGui::GetFont();
    }

    bool ensure_win32_backend() {
        auto& io = ImGui::GetIO();
        if (io.BackendPlatformUserData) return true;
        if (!ImGui_ImplWin32_Init(overlay_hwnd)) return false;
        io.BackendFlags &= ~(ImGuiBackendFlags_HasMouseCursors | ImGuiBackendFlags_HasSetMousePos |
                             ImGuiBackendFlags_PlatformHasViewports | ImGuiBackendFlags_HasMouseHoveredViewport);
        return true;
    }

    // Paired DX11 + Win32 shutdown prevents PF-112 (DestroyPlatformWindows leaving
    // main_viewport->PlatformUserData null while Win32 callbacks stay registered).
    void shutdown_dx11_and_win32_backends() noexcept {
        if (!context) return;
        Context current(context);
        if (dx11_ready) {
            ImGui_ImplDX11_Shutdown();
            dx11_ready = false;
        }
        if (ImGui::GetIO().BackendPlatformUserData) {
            ImGui_ImplWin32_Shutdown();
        }
    }

    bool create_host_window() {
        HINSTANCE inst = module ? module : GetModuleHandleW(nullptr);
        WNDCLASSEXW wc{};
        wc.cbSize = sizeof(wc);
        wc.style = CS_HREDRAW | CS_VREDRAW;
        wc.lpfnWndProc = host_wnd_proc;
        wc.hInstance = inst;
        wc.lpszClassName = kHostWindowClass;
        if (!RegisterClassExW(&wc) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS) {
            init_error = "RegisterClassExW(BSXOverlayHostClass) failed";
            return false;
        }
        // Unowned WS_POPUP with TOPMOST | LAYERED | NOREDIRECTIONBITMAP | TOOLWINDOW | NOACTIVATE | TRANSPARENT.
        // WS_EX_LAYERED paired with WS_EX_TRANSPARENT is required for win32k kernel-level cross-thread
        // mouse click-through; without WS_EX_LAYERED, HTTRANSPARENT only skips same-thread windows,
        // starving the game window of mouse events and overriding its ShowCursor(FALSE) state.
        // Never set cross-thread GWLP_HWNDPARENT.
        constexpr DWORD kExStyle = WS_EX_TOPMOST | WS_EX_LAYERED | WS_EX_NOREDIRECTIONBITMAP |
                                   WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE | WS_EX_TRANSPARENT;
        overlay_hwnd = CreateWindowExW(
            kExStyle, kHostWindowClass, L"BSX Overlay Host",
            WS_POPUP,
            0, 0, static_cast<int>(kInitialSurfaceSize), static_cast<int>(kInitialSurfaceSize),
            nullptr, nullptr, inst, this);
        if (!overlay_hwnd) {
            init_error = "CreateWindowExW(BSXOverlayHostClass) failed";
            return false;
        }
        return true;
    }

    bool create_rtv() {
        rtv.Reset();
        ComPtr<ID3D11Texture2D> back_buffer;
        if (FAILED(swap_chain->GetBuffer(0, IID_PPV_ARGS(&back_buffer))) || !back_buffer) {
            return false;
        }
        return SUCCEEDED(d3d_device->CreateRenderTargetView(back_buffer.Get(), nullptr, &rtv)) && rtv != nullptr;
    }

    bool create_d3d11_and_dcomp(UINT width, UINT height, std::string& err) {
        const auto* tc = g_test_config.load(std::memory_order_acquire);
        if (tc && tc->simulate_d3d11_failure) {
            err = "simulated D3D11 device creation failure";
            return false;
        }
        const UINT flags = D3D11_CREATE_DEVICE_BGRA_SUPPORT;
        static constexpr D3D_FEATURE_LEVEL kLevels[] = {
            D3D_FEATURE_LEVEL_11_1,
            D3D_FEATURE_LEVEL_11_0,
            D3D_FEATURE_LEVEL_10_1,
            D3D_FEATURE_LEVEL_10_0
        };
        auto try_create = [&](D3D_DRIVER_TYPE driver) -> HRESULT {
            D3D_FEATURE_LEVEL achieved{};
            HRESULT hr = gfx.create_device(
                nullptr, driver, nullptr, flags,
                kLevels, static_cast<UINT>(std::size(kLevels)), D3D11_SDK_VERSION,
                &d3d_device, &achieved, &d3d_context);
            if (hr == E_INVALIDARG) {
                hr = gfx.create_device(
                    nullptr, driver, nullptr, flags,
                    kLevels + 1, static_cast<UINT>(std::size(kLevels) - 1), D3D11_SDK_VERSION,
                    &d3d_device, &achieved, &d3d_context);
            }
            return hr;
        };

        HRESULT hr = E_FAIL;
        using_warp = false;
        if (!tc || !tc->force_warp) {
            hr = try_create(D3D_DRIVER_TYPE_HARDWARE);
        }
        if (FAILED(hr) || !d3d_device || !d3d_context) {
            d3d_device.Reset();
            d3d_context.Reset();
            hr = try_create(D3D_DRIVER_TYPE_WARP);
            using_warp = SUCCEEDED(hr);
        }
        if (FAILED(hr) || !d3d_device || !d3d_context) {
            err = "System32 D3D11CreateDevice failed (hardware and WARP)";
            return false;
        }

        if (FAILED(d3d_device.As(&dxgi_device)) || !dxgi_device) {
            err = "ID3D11Device::QueryInterface(IDXGIDevice) failed";
            return false;
        }
        ComPtr<IDXGIAdapter> adapter;
        if (FAILED(dxgi_device->GetAdapter(&adapter)) || !adapter) {
            err = "IDXGIDevice::GetAdapter failed";
            return false;
        }
        if (FAILED(adapter->GetParent(IID_PPV_ARGS(&dxgi_factory))) || !dxgi_factory) {
            err = "IDXGIAdapter::GetParent(IDXGIFactory2) failed";
            return false;
        }

        if (tc && tc->simulate_swapchain_failure) {
            err = "simulated CreateSwapChainForComposition failure";
            return false;
        }
        DXGI_SWAP_CHAIN_DESC1 sc_desc{};
        sc_desc.Width = (std::max)(width, 1u);
        sc_desc.Height = (std::max)(height, 1u);
        sc_desc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
        sc_desc.Stereo = FALSE;
        sc_desc.SampleDesc.Count = 1;
        sc_desc.SampleDesc.Quality = 0;
        sc_desc.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
        sc_desc.BufferCount = 2;
        sc_desc.Scaling = DXGI_SCALING_STRETCH;
        sc_desc.SwapEffect = DXGI_SWAP_EFFECT_FLIP_SEQUENTIAL;
        sc_desc.AlphaMode = DXGI_ALPHA_MODE_PREMULTIPLIED;
        sc_desc.Flags = 0;
        hr = dxgi_factory->CreateSwapChainForComposition(
            dxgi_device.Get(), &sc_desc, nullptr, &swap_chain);
        if (FAILED(hr) || !swap_chain) {
            err = "IDXGIFactory2::CreateSwapChainForComposition failed";
            return false;
        }
        swap_width = sc_desc.Width;
        swap_height = sc_desc.Height;

        if (!create_rtv()) {
            err = "D3D11 CreateRenderTargetView failed";
            return false;
        }

        if (tc && tc->simulate_dcomp_failure) {
            err = "simulated DCompositionCreateDevice failure";
            return false;
        }
        hr = gfx.create_dcomp(dxgi_device.Get(), __uuidof(IDCompositionDevice),
                              reinterpret_cast<void**>(dcomp_device.GetAddressOf()));
        if (FAILED(hr) || !dcomp_device) {
            err = "System32 DCompositionCreateDevice failed";
            return false;
        }
        hr = dcomp_device->CreateTargetForHwnd(overlay_hwnd, TRUE, &dcomp_target);
        if (FAILED(hr) || !dcomp_target) {
            err = "IDCompositionDevice::CreateTargetForHwnd failed";
            return false;
        }
        hr = dcomp_device->CreateVisual(&dcomp_visual);
        if (FAILED(hr) || !dcomp_visual) {
            err = "IDCompositionDevice::CreateVisual failed";
            return false;
        }
        hr = dcomp_visual->SetContent(swap_chain.Get());
        if (FAILED(hr)) {
            err = "IDCompositionVisual::SetContent failed";
            return false;
        }
        hr = dcomp_target->SetRoot(dcomp_visual.Get());
        if (FAILED(hr)) {
            err = "IDCompositionTarget::SetRoot failed";
            return false;
        }
        hr = dcomp_device->Commit();
        if (FAILED(hr)) {
            err = "IDCompositionDevice::Commit failed";
            return false;
        }
        return true;
    }

    bool init_imgui_and_fonts(std::string& err) {
        const HWND target = target_hwnd.load(std::memory_order_relaxed);
        const float vh = static_cast<float>(last_rect_h > 0 ? last_rect_h : 1080);
        const float init_scale = resolve_ui_scale(a.config.ui_scale_pct, get_window_dpi_safe(target), vh);
        const int init_alpha = std::clamp(a.config.overlay_alpha, 50, 100);
        if (!context) {
            context = ImGui::CreateContext();
            if (!context) {
                err = "ImGui::CreateContext failed";
                return false;
            }
            Context current(context);
            auto& io = ImGui::GetIO();
            io.IniFilename = nullptr;
            io.LogFilename = nullptr;
            io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
            io.ConfigFlags |= ImGuiConfigFlags_NoMouseCursorChange;
            draw_fonts.fill(nullptr);
            apply_bsx_style(ImGui::GetStyle(), a.config.theme, init_scale, static_cast<float>(init_alpha) / 100.0f);
            loaded_theme = a.config.theme;
            loaded_ui_scale = init_scale;
            loaded_overlay_alpha = init_alpha;
        }
        Context current(context);
        auto& io = ImGui::GetIO();
        const FontProfile wanted = font_profile_for_locale(a.locale.display_index);
        const auto cfonts = a.custom_ui.collect_custom_fonts();
        const uint64_t cfont_gen = a.custom_ui.font_generation();
        build_overlay_font_atlas(io.Fonts, wanted, a.api.plugin_dir_utf8, draw_fonts, font_cjk_ranges,
                                 init_scale, &cfonts, &custom_fonts);
        io.FontDefault = draw_fonts[0];
        loaded_font_profile = wanted;
        loaded_font_px = ui_font_pixel_size(init_scale);
        loaded_custom_font_gen = cfont_gen;
        a.current_ui_scale = init_scale;

        if (!ensure_win32_backend()) {
            err = "ImGui_ImplWin32_Init failed";
            return false;
        }
        if (!ImGui_ImplDX11_Init(d3d_device.Get(), d3d_context.Get())) {
            shutdown_dx11_and_win32_backends();
            err = "ImGui_ImplDX11_Init failed";
            return false;
        }
        dx11_ready = true;
        if (!ImGui_ImplDX11_CreateDeviceObjects()) {
            shutdown_dx11_and_win32_backends();
            err = "ImGui_ImplDX11_CreateDeviceObjects failed";
            return false;
        }
        // PF-111: free CPU font/pixel buffers while preserving CustomRects & PackIdMouseCursors.
        release_font_atlas_cpu_buffers(io.Fonts, font_cjk_ranges);
        font_mouse_cursor_valid = (io.Fonts && io.Fonts->PackIdMouseCursors >= 0);
        return true;
    }

    void release_graphics() noexcept {
        lua_textures.clear();
        custom_ui_textures.clear();
        custom_fonts.clear();
        shutdown_dx11_and_win32_backends();
        if (d3d_context) {
            ID3D11RenderTargetView* null_rtv = nullptr;
            d3d_context->OMSetRenderTargets(1, &null_rtv, nullptr);
            d3d_context->ClearState();
            d3d_context->Flush();
        }
        rtv.Reset();
        if (dcomp_visual) dcomp_visual->SetContent(nullptr);
        if (dcomp_target) dcomp_target->SetRoot(nullptr);
        if (dcomp_device) dcomp_device->Commit();
        dcomp_visual.Reset();
        dcomp_target.Reset();
        dcomp_device.Reset();
        swap_chain.Reset();
        dxgi_factory.Reset();
        dxgi_device.Reset();
        d3d_context.Reset();
        d3d_device.Reset();
        swap_width = 0;
        swap_height = 0;
    }

    bool rebuild_fonts_if_needed(int viewport_h) {
        if (!dx11_ready || !context || !d3d_device || a.off) return true;
        const FontProfile wanted = font_profile_for_locale(a.locale.display_index);
        const HWND target = target_hwnd.load(std::memory_order_relaxed);
        const float wanted_scale = resolve_ui_scale(
            a.config.ui_scale_pct, get_window_dpi_safe(target),
            static_cast<float>(viewport_h > 0 ? viewport_h : 1080));
        a.current_ui_scale = wanted_scale;
        const int wanted_px = ui_font_pixel_size(wanted_scale);
        const uint64_t wanted_cfont_gen = a.custom_ui.font_generation();
        if (wanted == loaded_font_profile && wanted_px == loaded_font_px &&
            wanted_cfont_gen == loaded_custom_font_gen) return true;
        Context current(context);
        shutdown_dx11_and_win32_backends();
        auto& io = ImGui::GetIO();
        const auto cfonts = a.custom_ui.collect_custom_fonts();
        build_overlay_font_atlas(io.Fonts, wanted, a.api.plugin_dir_utf8, draw_fonts, font_cjk_ranges,
                                 wanted_scale, &cfonts, &custom_fonts);
        io.FontDefault = draw_fonts[0];
        if (!ensure_win32_backend()) {
            a.disable("off: detached Win32 backend rebuild failed");
            return false;
        }
        if (!ImGui_ImplDX11_Init(d3d_device.Get(), d3d_context.Get())) {
            shutdown_dx11_and_win32_backends();
            a.disable("off: detached D3D11 backend rebuild failed");
            return false;
        }
        dx11_ready = true;
        if (!ImGui_ImplDX11_CreateDeviceObjects()) {
            shutdown_dx11_and_win32_backends();
            a.disable("off: detached D3D11 font atlas rebuild failed");
            return false;
        }
        release_font_atlas_cpu_buffers(io.Fonts, font_cjk_ranges);
        font_mouse_cursor_valid = (io.Fonts && io.Fonts->PackIdMouseCursors >= 0);
        loaded_font_profile = wanted;
        loaded_font_px = wanted_px;
        loaded_custom_font_gen = wanted_cfont_gen;
        return true;
    }

    void sync_lua_textures_locked() {
        if (lua_textures.empty()) return;
        for (auto it = lua_textures.begin(); it != lua_textures.end();) {
            bool referenced = false;
            for (const auto& d : a.model.draws) {
                if (d.kind == BSX_LUA_DRAW_IMAGE && d.texture_id == it->texture_id) {
                    referenced = true;
                    break;
                }
            }
            if (!referenced) it = lua_textures.erase(it);
            else ++it;
        }
    }

    ID3D11ShaderResourceView* ensure_lua_texture(uint64_t texture_id) {
        if (!texture_id || !d3d_device || !dx11_ready) return nullptr;
        for (const auto& t : lua_textures) {
            if (t.texture_id == texture_id) return t.srv.Get();
        }
        if (lua_textures.size() >= 32) return nullptr;
        uint32_t w = 0, h = 0;
        std::vector<uint8_t> rgba;
        if (!copy_texture(a.api, texture_id, w, h, rgba) || w == 0 || h == 0) return nullptr;
        if (rgba.size() < static_cast<size_t>(w) * static_cast<size_t>(h) * 4u) return nullptr;

        D3D11_TEXTURE2D_DESC desc{};
        desc.Width = w;
        desc.Height = h;
        desc.MipLevels = 1;
        desc.ArraySize = 1;
        desc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
        desc.SampleDesc.Count = 1;
        desc.Usage = D3D11_USAGE_IMMUTABLE;
        desc.BindFlags = D3D11_BIND_SHADER_RESOURCE;

        D3D11_SUBRESOURCE_DATA init_data{};
        init_data.pSysMem = rgba.data();
        init_data.SysMemPitch = w * 4u;

        ComPtr<ID3D11Texture2D> tex;
        if (FAILED(d3d_device->CreateTexture2D(&desc, &init_data, &tex)) || !tex) return nullptr;

        D3D11_SHADER_RESOURCE_VIEW_DESC srv_desc{};
        srv_desc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
        srv_desc.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D;
        srv_desc.Texture2D.MipLevels = 1;
        ComPtr<ID3D11ShaderResourceView> srv;
        if (FAILED(d3d_device->CreateShaderResourceView(tex.Get(), &srv_desc, &srv)) || !srv) return nullptr;

        ID3D11ShaderResourceView* raw = srv.Get();
        lua_textures.push_back({texture_id, w, h, std::move(tex), std::move(srv)});
        return raw;
    }

    ImFont* resolve_custom_font(const char* key) noexcept {
        if (!key || !key[0]) return nullptr;
        if (const auto it = custom_fonts.find(key); it != custom_fonts.end()) {
            return it->second;
        }
        const int slot = builtin_custom_font_slot(key);
        if (slot >= 0 && static_cast<size_t>(slot) < draw_fonts.size()) {
            return draw_fonts[static_cast<size_t>(slot)];
        }
        return nullptr;
    }

    CustomUiTextureRef ensure_custom_texture(const char* resolved_utf8_path) {
        if (!resolved_utf8_path || !resolved_utf8_path[0] || !d3d_device || !dx11_ready) return {};
        for (const auto& t : custom_ui_textures) {
            if (t.path == resolved_utf8_path) {
                if (t.failed || !t.srv) return {};
                return {reinterpret_cast<ImTextureID>(t.srv.Get()),
                        static_cast<float>(t.width), static_cast<float>(t.height)};
            }
        }
        if (custom_ui_textures.size() >= BSX_CUSTOM_UI_MAX_TEXTURES) return {};

        uint32_t w = 0, h = 0;
        std::vector<uint8_t> rgba;
        const std::filesystem::path fpath = std::filesystem::u8path(resolved_utf8_path);
        if (!decode_image_rgba_wic(fpath, w, h, rgba) || w == 0 || h == 0 ||
            rgba.size() < static_cast<size_t>(w) * static_cast<size_t>(h) * 4u) {
            custom_ui_textures.push_back({resolved_utf8_path, 0, 0, nullptr, nullptr, true});
            return {};
        }

        D3D11_TEXTURE2D_DESC desc{};
        desc.Width = w;
        desc.Height = h;
        desc.MipLevels = 1;
        desc.ArraySize = 1;
        desc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
        desc.SampleDesc.Count = 1;
        desc.Usage = D3D11_USAGE_IMMUTABLE;
        desc.BindFlags = D3D11_BIND_SHADER_RESOURCE;

        D3D11_SUBRESOURCE_DATA init_data{};
        init_data.pSysMem = rgba.data();
        init_data.SysMemPitch = w * 4u;

        ComPtr<ID3D11Texture2D> tex;
        if (FAILED(d3d_device->CreateTexture2D(&desc, &init_data, &tex)) || !tex) return {};

        D3D11_SHADER_RESOURCE_VIEW_DESC srv_desc{};
        srv_desc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
        srv_desc.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D;
        srv_desc.Texture2D.MipLevels = 1;
        ComPtr<ID3D11ShaderResourceView> srv;
        if (FAILED(d3d_device->CreateShaderResourceView(tex.Get(), &srv_desc, &srv)) || !srv) return {};

        ID3D11ShaderResourceView* raw = srv.Get();
        custom_ui_textures.push_back({resolved_utf8_path, w, h, std::move(tex), std::move(srv), false});
        return {reinterpret_cast<ImTextureID>(raw), static_cast<float>(w), static_cast<float>(h)};
    }

    void install_win_event_hooks() noexcept {
        uninstall_win_event_hooks();
        HWND target = target_hwnd.load(std::memory_order_acquire);
        if (!target || !IsWindow(target)) return;
        DWORD target_pid = 0;
        const DWORD target_tid = GetWindowThreadProcessId(target, &target_pid);
        hook_fg = SetWinEventHook(
            EVENT_SYSTEM_FOREGROUND, EVENT_SYSTEM_FOREGROUND,
            nullptr, win_event_proc, 0, 0,
            WINEVENT_OUTOFCONTEXT | WINEVENT_SKIPOWNTHREAD);
        hook_min = SetWinEventHook(
            EVENT_SYSTEM_MINIMIZESTART, EVENT_SYSTEM_MINIMIZEEND,
            nullptr, win_event_proc, target_pid, target_tid,
            WINEVENT_OUTOFCONTEXT | WINEVENT_SKIPOWNTHREAD);
        hook_loc = SetWinEventHook(
            EVENT_OBJECT_LOCATIONCHANGE, EVENT_OBJECT_LOCATIONCHANGE,
            nullptr, win_event_proc, target_pid, target_tid,
            WINEVENT_OUTOFCONTEXT | WINEVENT_SKIPOWNTHREAD);
    }

    void uninstall_win_event_hooks() noexcept {
        if (hook_loc) { UnhookWinEvent(hook_loc); hook_loc = nullptr; }
        if (hook_min) { UnhookWinEvent(hook_min); hook_min = nullptr; }
        if (hook_fg) { UnhookWinEvent(hook_fg); hook_fg = nullptr; }
    }

    void hide_window() noexcept {
        if (overlay_hwnd && window_visible.exchange(false, std::memory_order_acq_rel)) {
            ShowWindow(overlay_hwnd, SW_HIDE);
            update_diagnostics();
        }
    }

    bool sync_window_rect(const TargetGeometry& g, HWND target, bool force_sync = false) noexcept {
        if (!overlay_hwnd || !g.valid) return false;
        const auto now = std::chrono::steady_clock::now();
        const bool was_visible = window_visible.load(std::memory_order_relaxed);
        const bool win_visible = IsWindowVisible(overlay_hwnd) != FALSE;
        const bool event_dirty = win_event_dirty.exchange(false, std::memory_order_acq_rel);
        const bool moved_or_resized = (g.x != last_rect_x || g.y != last_rect_y ||
                                       g.width != last_rect_w || g.height != last_rect_h);
        const bool target_above = is_target_above_overlay(target, overlay_hwnd);
        const bool periodic_z_sync = force_sync || event_dirty || !was_visible || !win_visible ||
            moved_or_resized || target_above ||
            (now - last_topmost_sync >= std::chrono::milliseconds(500));
        if (periodic_z_sync) {
            SetWindowPos(overlay_hwnd, HWND_TOPMOST, g.x, g.y, g.width, g.height,
                         SWP_NOACTIVATE | SWP_SHOWWINDOW);
            last_rect_x = g.x;
            last_rect_y = g.y;
            last_rect_w = g.width;
            last_rect_h = g.height;
            last_topmost_sync = now;
            window_visible.store(true, std::memory_order_release);
            update_diagnostics();
        }
        return !was_visible || !win_visible || force_sync || target_above;
    }

    // The game window is gone: hide, and look for its successor every half second.
    void lose_target() noexcept {
        win_ready.store(false, std::memory_order_release);
        target_hwnd.store(nullptr, std::memory_order_release);
        prev_fg_was_target = false;
        target_lost = true;
        uninstall_win_event_hooks();
        hide_window();
        next_window_check = std::chrono::steady_clock::now() + std::chrono::milliseconds(500);
        a.log("Overlay detached: the game window closed; waiting for a new one.");
        if (a.api.set_status) a.api.set_status(a.api.self, "paused: waiting for the game window");
        update_diagnostics();
    }
    void find_new_target() {
        const auto now = std::chrono::steady_clock::now();
        if (!target_lost || now < next_window_check) return;
        next_window_check = now + std::chrono::milliseconds(500);
        WindowInputSnapshot snap{};
        if (!input->snapshot(input->context, &snap) || !snap.attached ||
            !IsWindow(reinterpret_cast<HWND>(snap.attached)) ||
            !input->set_filter(input->context, snap.attached, filter, &a)) return;
        target_lost = false;
        attach_target(reinterpret_cast<HWND>(snap.attached));
        a.log("Overlay detached: now on the game's new window.");
        if (a.api.set_status) a.api.set_status(a.api.self, kDetachedOn);
    }

    bool handle_device_removed() {
        const auto now = std::chrono::steady_clock::now();
        if (now < next_recovery) return false; // the last try failed; a driver update takes a while
        if (!failed_recoveries && now - last_recovery > std::chrono::minutes(1)) recent_recoveries = 0;
        hide_window();
        logged_first_present = false;
        logged_first_menu_present = false;
        prev_menu_or_solo = false;
        const UINT target_w = swap_width > 0 ? swap_width : kInitialSurfaceSize;
        const UINT target_h = swap_height > 0 ? swap_height : kInitialSurfaceSize;
        release_graphics();
        if (recent_recoveries >= kMaxDeviceRecoveries) {
            a.disable("off: detached D3D11 device removed/reset repeatedly; recovery limit reached");
            update_diagnostics();
            return false;
        }
        std::string err;
        if (!create_d3d11_and_dcomp(target_w, target_h, err) || !init_imgui_and_fonts(err)) {
            release_graphics();
            if (++failed_recoveries >= kMaxFailedRecoveries) {
                const std::string msg = "off: detached D3D11 device recovery failed (" + err + ")";
                a.disable(msg.c_str());
            } else {
                next_recovery = std::chrono::steady_clock::now() + std::chrono::seconds((std::min)(1u << (failed_recoveries - 1), 30u));
                if (failed_recoveries == 1) {
                    const std::string msg = "Overlay detached: graphics device lost and not back yet (" + err + "); trying again.";
                    a.log(msg.c_str());
                    if (a.api.set_status) a.api.set_status(a.api.self, "paused: waiting for the graphics device");
                }
            }
            update_diagnostics();
            return false;
        }
        if (failed_recoveries && a.api.set_status) a.api.set_status(a.api.self, kDetachedOn);
        failed_recoveries = 0;
        next_recovery = {};
        ++recent_recoveries;
        last_recovery = std::chrono::steady_clock::now();
        device_recoveries.fetch_add(1, std::memory_order_acq_rel);
        a.log("Overlay detached D3D11 device recovered after DXGI device removal/reset.");
        update_diagnostics();
        return true;
    }

    bool ensure_swap_chain_size(UINT width, UINT height) {
        width = (std::max)(width, 1u);
        height = (std::max)(height, 1u);
        if (!swap_chain || !d3d_device || !d3d_context) {
            return handle_device_removed();
        }
        if (width == swap_width && height == swap_height && rtv) return true;

        ID3D11RenderTargetView* null_rtv = nullptr;
        d3d_context->OMSetRenderTargets(1, &null_rtv, nullptr);
        rtv.Reset();
        d3d_context->Flush();

        const HRESULT hr = swap_chain->ResizeBuffers(2, width, height, DXGI_FORMAT_B8G8R8A8_UNORM, 0);
        if (hr == DXGI_ERROR_DEVICE_REMOVED || hr == DXGI_ERROR_DEVICE_RESET) {
            return handle_device_removed();
        }
        if (FAILED(hr)) {
            a.disable("off: detached D3D11 swap-chain ResizeBuffers failed");
            return false;
        }
        if (!create_rtv()) {
            a.disable("off: detached D3D11 RTV recreation after resize failed");
            return false;
        }
        swap_width = width;
        swap_height = height;
        if (dcomp_device) (void)dcomp_device->Commit();
        ++resize_count;
        update_diagnostics();
        return true;
    }

    void diagnostics_log(const TargetGeometry& g, bool fg_match, int quns, HWND target) {
        if (!a.config.debug) return;
        const ULONGLONG now = GetTickCount64();
        if (now - diagnostic_time < 1000) return;
        const uint64_t rec = input_events.received.load(std::memory_order_relaxed);
        const uint64_t fwd = input_events.forwarded.load(std::memory_order_relaxed);
        const bool tgt_above = is_target_above_overlay(target, overlay_hwnd);
        char line[448]{};
        std::snprintf(
            line, sizeof line,
            "Overlay Debug (detached): rect=(%d,%d %dx%d) swap=%ux%u visible=%u fg=%u quns=%d excl=%u hr=0x%08lX target_above=%u warp=%u frames=%llu resizes=%llu recoveries=%llu textures=%zu input_received=%llu input_forwarded=%llu open=%u off=%u",
            g.x, g.y, g.width, g.height,
            swap_width, swap_height,
            unsigned(window_visible.load(std::memory_order_relaxed)),
            unsigned(fg_match),
            quns,
            unsigned(exclusive_fullscreen.load(std::memory_order_relaxed)),
            static_cast<unsigned long>(last_present_hr.load(std::memory_order_relaxed)),
            unsigned(tgt_above),
            unsigned(using_warp),
            rendered_frames.load(std::memory_order_relaxed),
            resize_count.load(std::memory_order_relaxed),
            device_recoveries.load(std::memory_order_relaxed),
            lua_textures.size(),
            rec - last_input_received,
            fwd - last_input_forwarded,
            unsigned(a.open.load(std::memory_order_relaxed)),
            unsigned(a.off.load(std::memory_order_relaxed)));
        a.log(line);
        last_input_received = rec;
        last_input_forwarded = fwd;
        diagnostic_time = now;
    }

    // Must be called with a.mutex held. Releases nothing until caller unlocks a.mutex.
    bool build_ui_locked(int width, int height) {
        if (!dx11_ready || !context || a.off) return false;
        Context current(context);
        const float vw = static_cast<float>((std::max)(width, 0));
        const float vh = static_cast<float>((std::max)(height, 0));
        if (width > 64 && height > 64) {
            a.last_viewport_w = vw;
            a.last_viewport_h = vh;
            set_draw_viewport(a.api, vw, vh);
        }
        if (a.close_solo_requested.exchange(false, std::memory_order_acq_rel)) {
            a.open_solo_owners.clear();
            a.sync_surface_flags();
        }
        HWND target = target_hwnd.load(std::memory_order_relaxed);
        const auto viewport_dpi = get_window_dpi_safe(target);
        a.observe_viewport(width, height, viewport_dpi);
        const float ui_scale = resolve_ui_scale(a.config.ui_scale_pct, viewport_dpi, vh > 0.0f ? vh : 1080.0f);
        a.current_ui_scale = ui_scale;
        const int wanted_alpha = std::clamp(a.config.overlay_alpha, 50, 100);
        if (a.style_dirty.exchange(false, std::memory_order_acq_rel) ||
            loaded_theme != a.config.theme ||
            std::fabs(loaded_ui_scale - ui_scale) > 0.01f ||
            loaded_overlay_alpha != wanted_alpha) {
            loaded_theme = a.config.theme;
            loaded_ui_scale = ui_scale;
            loaded_overlay_alpha = wanted_alpha;
            apply_bsx_style(ImGui::GetStyle(), loaded_theme, loaded_ui_scale, static_cast<float>(loaded_overlay_alpha) / 100.0f);
        }
        const auto now = std::chrono::steady_clock::now();
        const float seconds = ui_time == std::chrono::steady_clock::time_point{}
            ? (1.0f / 60.0f)
            : std::chrono::duration<float>(now - ui_time).count();
        ui_time = now;

        ImGui_ImplDX11_NewFrame();

        const bool menu_open = a.open.load(std::memory_order_relaxed);
        const bool menu_play = menu_open && a.play_through.load(std::memory_order_relaxed);
        const bool menu_interactive = menu_open && !menu_play;
        const bool solo_hide_main = menu_open && a.has_solo_hud.load(std::memory_order_relaxed) &&
                                    !a.solo_show_main.load(std::memory_order_relaxed);
        const bool show_main_window = menu_open && !solo_hide_main;
        const bool want_solo_bar = solo_hide_main && menu_interactive;
        const bool any_interactive = a.is_interactive();
        const bool want_hud = menu_open
            ? a.has_hud.load(std::memory_order_relaxed)
            : a.has_pinned_hud.load(std::memory_order_relaxed);
        const bool want_toasts = a.has_toasts.load(std::memory_order_relaxed);
        const bool want_draws = a.has_draws.load(std::memory_order_relaxed);
        const bool want_custom = a.custom_ui.has_visible_surface();
        const bool want_skin_hud = a.has_skin_hud.load(std::memory_order_relaxed);

        if (a.clear_input.exchange(false, std::memory_order_acq_rel)) {
            input_events.reset();
        }
        CURSORINFO ci{sizeof ci};
        const bool os_cursor_visible = GetCursorInfo(&ci) && (ci.flags & CURSOR_SHOWING) != 0;
        POINT pt{};
        const bool has_os_pos = target && GetCursorPos(&pt) && ScreenToClient(target, &pt);
        if (!any_interactive) {
            a.capturing_hotkey = false;
            a.capture_is_overlay_toggle = false;
            a.capture_mod_hotkey_owner.clear();
        }
        input_events.frame(ImGui::GetIO(), static_cast<float>(width), static_cast<float>(height),
                           seconds, any_interactive, os_cursor_visible, has_os_pos,
                           static_cast<float>(pt.x), static_cast<float>(pt.y));

        ImGui::NewFrame();
        forward_nested_wheel();

        // Snapshot modal/input state BEFORE contents() runs so pressing Esc to
        // cancel hotkey capture, close a popup, or cancel text editing does not
        // also dismiss the overlay on the same frame.
        const auto& io_pre = ImGui::GetIO();
        const bool was_capturing_hotkey = a.capturing_hotkey;
        const bool had_text_input = io_pre.WantTextInput;
        const bool had_popup = ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopupId);

        if (menu_open || want_hud || want_toasts || want_draws || want_custom || want_skin_hud) {
            tls_skin_env.skins_dir = a.ui_skins.skins_dir();
            tls_skin_env.ui_scale = ui_scale;
            tls_skin_env.menu_open = menu_open;
            tls_skin_env.user = this;
            tls_skin_env.resolve_font = [](void* u, const char* key) {
                return static_cast<DetachedRenderer*>(u)->resolve_custom_font(key);
            };
            tls_skin_env.resolve_texture = [](void* u, const char* path) -> CustomUiTextureRef {
                return static_cast<DetachedRenderer*>(u)->ensure_custom_texture(path);
            };
            if (want_skin_hud) {
                draw_all_skin_hud_decorations(ImGui::GetBackgroundDrawList(), a.ui_skins, tls_skin_env,
                                              vw > 0.0f ? vw : 1920.0f, vh > 0.0f ? vh : 1080.0f);
            }
            WidgetsV1 ui{
                [](const char* text) { ImGui::TextUnformatted(shape_imgui_text(text).c_str()); },
                [] { ImGui::Separator(); },
                [](const char* label) { return ImGui::CollapsingHeader(shape_imgui_label(label).c_str(), ImGuiTreeNodeFlags_DefaultOpen); },
                [](char* data, size_t size) { return ImGui::InputText("##console", data, size, ImGuiInputTextFlags_EnterReturnsTrue); },
                [](const char* label) { return ImGui::Button(shape_imgui_label(label).c_str()); },
                [](const char* label, bool* value) { return ImGui::Checkbox(shape_imgui_label(label).c_str(), value); },
                [](const char* label, float* value, float lo, float hi) { const auto s = shape_imgui_label(label); fit_labeled_item_width(s.c_str()); return ImGui::SliderFloat(s.c_str(), value, lo, hi, "%.2f"); },
                [](int id) { ImGui::PushID(id); },
                [] { ImGui::PopID(); },
                [] { ImGui::SameLine(0.0f, -1.0f); },
                [](float frac, const char* ov) { const auto s = shape_imgui_text(ov); ImGui::ProgressBar(frac, ImVec2(-1.0f, 0.0f), (ov && ov[0]) ? s.c_str() : nullptr); },
                [](const char* label, int* cur, const char* items_nul) { const auto s = shape_imgui_label(label); const auto si = shape_imgui_items_nul(items_nul); fit_labeled_item_width(s.c_str()); return ImGui::Combo(s.c_str(), cur, si.c_str(), -1); },
                [](const char* label, char* data, size_t size) { const auto s = shape_imgui_label(label); fit_labeled_item_width(s.c_str()); return ImGui::InputText(s.c_str(), data, size, ImGuiInputTextFlags_EnterReturnsTrue); },
                [](const char* label, bool default_open) {
                    return ImGui::CollapsingHeader(shape_imgui_label(label).c_str(), default_open ? ImGuiTreeNodeFlags_DefaultOpen : 0);
                },
                nullptr,
                [](char* data, size_t size, bool (*on_hist)(char*, size_t, int, void*), void* user) {
                    struct HistCtx { bool (*fn)(char*, size_t, int, void*); void* u; } hctx{on_hist, user};
                    auto cb = [](ImGuiInputTextCallbackData* d) -> int {
                        if (!d || !(d->EventFlag & ImGuiInputTextFlags_CallbackHistory) || !d->UserData) return 0;
                        const auto* c = static_cast<const HistCtx*>(d->UserData);
                        const int dir = d->EventKey == ImGuiKey_UpArrow ? -1 : (d->EventKey == ImGuiKey_DownArrow ? 1 : 0);
                        if (dir != 0 && c->fn && c->fn(d->Buf, static_cast<size_t>(d->BufSize), dir, c->u)) {
                            const int nlen = static_cast<int>(std::strlen(d->Buf));
                            d->BufTextLen = nlen;
                            d->CursorPos = d->SelectionStart = d->SelectionEnd = nlen;
                            d->BufDirty = true;
                        }
                        return 0;
                    };
                    return ImGui::InputText("##console", data, size,
                        ImGuiInputTextFlags_EnterReturnsTrue | ImGuiInputTextFlags_CallbackHistory, cb, &hctx);
                },
                [](char* out, size_t cap, bool* cancelled, bool* cleared) {
                    return poll_imgui_hotkey_capture(
                        ImGui::GetIO(), [](ImGuiKey k) { return ImGui::IsKeyPressed(k, false); },
                        out, cap, cancelled, cleared);
                },
                [](const char* label, float col[4]) { const auto s = shape_imgui_label(label); fit_labeled_item_width(s.c_str()); return ImGui::ColorEdit4(s.c_str(), col, 0); },
                [](const char* str_id) { return ImGui::BeginTabBar(str_id, 0); },
                [] { ImGui::EndTabBar(); },
                [](const char* label) { return ImGui::BeginTabItem(shape_imgui_label(label).c_str(), nullptr, 0); },
                [] { ImGui::EndTabItem(); },
                [](const char* str_id, float w, float h, bool border) {
                    return ImGui::BeginChild(str_id, ImVec2(w, h),
                        border ? ImGuiChildFlags_Borders : ImGuiChildFlags_None, 0);
                },
                [] { ImGui::EndChild(); },
                [](const char* label, bool selected) { return ImGui::Selectable(shape_imgui_label(label).c_str(), selected, 0, ImVec2(0, 0)); },
                [](float w) { ImGui::SetNextItemWidth(w); },
                [] { return ImGui::IsItemHovered(0); },
                [] { return ImGui::BeginTooltip(); },
                [] { ImGui::EndTooltip(); },
                [](const char* label, bool default_open) {
                    return ImGui::TreeNodeEx(shape_imgui_label(label).c_str(), default_open ? ImGuiTreeNodeFlags_DefaultOpen : 0);
                },
                [] { ImGui::TreePop(); },
                [](const char* label, float* v, float speed, float vmin, float vmax) {
                    const auto s = shape_imgui_label(label);
                    fit_labeled_item_width(s.c_str());
                    return ImGui::DragFloat(s.c_str(), v, speed, vmin, vmax, "%.2f", 0);
                },
                [](const char* label, char* buf, size_t cap, float h) {
                    const auto s = shape_imgui_label(label);
                    fit_labeled_item_width(s.c_str());
                    return ImGui::InputTextMultiline(s.c_str(), buf, cap, ImVec2(0.0f, h), 0, nullptr, nullptr);
                },
                [](const char* str_id, int columns) {
                    return ImGui::BeginTable(str_id, columns,
                        ImGuiTableFlags_BordersInnerV | ImGuiTableFlags_RowBg | ImGuiTableFlags_SizingStretchProp,
                        ImVec2(0.0f, 0.0f), 0.0f);
                },
                [] { ImGui::EndTable(); },
                [] { ImGui::TableNextRow(0, 0.0f); },
                [] { return ImGui::TableNextColumn(); },
                [](const char* label) { ImGui::TableSetupColumn(shape_imgui_label(label).c_str(), 0, 0.0f, 0); },
                [] { ImGui::TableHeadersRow(); },
                [](const char* text, const float col[4]) {
                    const auto s = shape_imgui_text(text);
                    if (col) {
                        ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(col[0], col[1], col[2], col[3]));
                        ImGui::TextUnformatted(s.c_str());
                        ImGui::PopStyleColor(1);
                    } else {
                        ImGui::TextUnformatted(s.c_str());
                    }
                },
                [](int idx, const float col[4]) {
                    if (col) ImGui::PushStyleColor(map_overlay_style_color(idx), ImVec4(col[0], col[1], col[2], col[3]));
                    else ImGui::PushStyleColor(map_overlay_style_color(idx), ImVec4(1.0f, 1.0f, 1.0f, 1.0f));
                },
                [](int count) { ImGui::PopStyleColor(count); },
                [](const char* label, char* data, size_t size) { const auto s = shape_imgui_label(label); fit_labeled_item_width(s.c_str()); return ImGui::InputText(s.c_str(), data, size, 0); },
                [](const char* label, const char* preview) { const auto s = shape_imgui_label(label); const auto sp = shape_imgui_text(preview); fit_labeled_item_width(s.c_str()); return ImGui::BeginCombo(s.c_str(), sp.c_str(), 0); },
                [] { ImGui::EndCombo(); },
                [] { ImGui::SetKeyboardFocusHere(0); },
                [](const char* label, int* v, int vmin, int vmax, const char* fmt) {
                    const auto s = shape_imgui_label(label);
                    fit_labeled_item_width(s.c_str());
                    return ImGui::SliderInt(s.c_str(), v, vmin, vmax, (fmt && fmt[0]) ? fmt : "%d");
                },
                [](const char* text) {
                    ImGui::PushTextWrapPos(0.0f);
                    ImGui::TextUnformatted(shape_imgui_text(text).c_str());
                    ImGui::PopTextWrapPos();
                },
                [](const char* label) { ImGui::SeparatorText(shape_imgui_label(label).c_str()); },
                [] { ImGui::Spacing(); },
                [](float w) { ImGui::Indent(w); },
                [](float w) { ImGui::Unindent(w); },
                [](bool disabled) { ImGui::BeginDisabled(disabled); },
                [] { ImGui::EndDisabled(); },
                [](const char* str_id, float label_width) {
                    const bool ok = ImGui::BeginTable(str_id, 2,
                        ImGuiTableFlags_NoBordersInBody | ImGuiTableFlags_SizingStretchProp | ImGuiTableFlags_NoSavedSettings,
                        ImVec2(0.0f, 0.0f), 0.0f);
                    if (ok) {
                        if (label_width > 0.0f) {
                            ImGui::TableSetupColumn("##fl", ImGuiTableColumnFlags_WidthFixed, label_width);
                            ImGui::TableSetupColumn("##fc", ImGuiTableColumnFlags_WidthStretch, 1.0f);
                        } else {
                            ImGui::TableSetupColumn("##fl", ImGuiTableColumnFlags_WidthStretch, 0.38f);
                            ImGui::TableSetupColumn("##fc", ImGuiTableColumnFlags_WidthStretch, 0.62f);
                        }
                    }
                    return ok;
                },
                [](int idx, float val) { ImGui::PushStyleVar(map_overlay_style_var(idx), val); },
                [](int idx, float x, float y) { ImGui::PushStyleVar(map_overlay_style_var(idx), ImVec2(x, y)); },
                [](int count) { if (count > 0) ImGui::PopStyleVar(count); },
                [](float scale) { ImGui::SetWindowFontScale(scale > 0.0f ? scale : 1.0f); },
                [](const char* label, float w, float h) { return ImGui::Button(shape_imgui_label(label).c_str(), ImVec2(w, h)); },
                [](float frac, float w, float h, const char* ov) {
                    const auto s = shape_imgui_text(ov);
                    ImGui::ProgressBar(frac, ImVec2(w, h), (ov && ov[0]) ? s.c_str() : nullptr);
                },
                [](float h) {
                    const float font_h = ImGui::GetFontSize();
                    const float pad_y = (std::max)(2.0f, (h - font_h) * 0.5f);
                    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(ImGui::GetStyle().FramePadding.x, pad_y));
                },
                [] { ImGui::PopStyleVar(1); },
                [](const UiSkin* skin) {
                    if (!skin) return;
                    ImDrawList* dl = ImGui::GetWindowDrawList();
                    if (!dl) return;
                    ImVec2 p0 = dl->GetClipRectMin();
                    ImVec2 p1 = dl->GetClipRectMax();
                    if (p1.x <= p0.x + 1.0f || p1.y <= p0.y + 1.0f) {
                        p0 = ImGui::GetWindowPos();
                        const ImVec2 wsz = ImGui::GetWindowSize();
                        p1 = ImVec2(p0.x + wsz.x, p0.y + wsz.y);
                    }
                    const float rad = skin->style.radius.value_or(0.0f) * tls_skin_env.ui_scale;
                    draw_skin_backdrop(dl, *skin, tls_skin_env, p0, p1, rad);
                },
                [](const UiSkin* skin) -> bool {
                    if (!skin) return false;
                    return draw_skin_header_image(*skin, tls_skin_env, ImGui::GetContentRegionAvail().x);
                },
                [](const UiSkin* skin, UiSkinDecoLayer layer) {
                    if (!skin) return;
                    ImDrawList* dl = ImGui::GetWindowDrawList();
                    if (!dl) return;
                    ImVec2 p0 = dl->GetClipRectMin();
                    ImVec2 p1 = dl->GetClipRectMax();
                    if (p1.x <= p0.x + 1.0f || p1.y <= p0.y + 1.0f) {
                        p0 = ImGui::GetWindowPos();
                        const ImVec2 wsz = ImGui::GetWindowSize();
                        p1 = ImVec2(p0.x + wsz.x, p0.y + wsz.y);
                    }
                    draw_skin_decorations(dl, *skin, layer, tls_skin_env, p0, p1);
                },
                draw_player_header
            };
            install_player_controls(ui);
            ui.title_font = draw_fonts[BSX_LUA_FONT_CLEAN];
            page_host.attach(ui, tls_skin_env);

            const bool reset_now = a.reset_layout_requested;
            if (reset_now) a.reset_layout_requested = false;

            last_main_win_drawn = false;
            last_main_win_collapsed = false;
            if (show_main_window) {
                bool open_flag = true;
                const float bg_alpha = menu_play
                    ? (static_cast<float>(std::clamp(a.config.pinned_alpha, 20, 100)) / 100.0f)
                    : (static_cast<float>(wanted_alpha) / 100.0f);
                const ImGuiWindowFlags win_flags = menu_play
                    ? (ImGuiWindowFlags_NoInputs | ImGuiWindowFlags_NoNav | ImGuiWindowFlags_NoFocusOnAppearing)
                    : 0;
                ImGui::SetNextWindowBgAlpha(bg_alpha);
                const HubChrome chrome(a);
                const bool placed = chrome.position(a, vw, vh, ui_scale, reset_now);
                const bool begun = chrome.begin(a, menu_play ? nullptr : &open_flag, win_flags);
                {
                    const ImVec2 wpos = ImGui::GetWindowPos();
                    const ImVec2 wsz = ImGui::GetWindowSize();
                    last_main_win_x = wpos.x;
                    last_main_win_y = wpos.y;
                    last_main_win_w = wsz.x;
                    last_main_win_h = wsz.y;
                    last_main_win_drawn = begun;
                    last_main_win_collapsed = ImGui::IsWindowCollapsed();
                }
                if (begun) {
                    if (menu_interactive && !placed) {
                        const ImVec2 pos = ImGui::GetWindowPos();
                        const ImVec2 sz = ImGui::GetWindowSize();
                        if (std::isfinite(pos.x) && std::isfinite(pos.y) && std::isfinite(sz.x) && std::isfinite(sz.y) &&
                            sz.x >= 260.0f && sz.y >= 180.0f) {
                            const bool changed = !a.window_geometry.valid ||
                                std::fabs(pos.x - a.window_geometry.x) > 1.5f ||
                                std::fabs(pos.y - a.window_geometry.y) > 1.5f ||
                                std::fabs(sz.x - a.window_geometry.w) > 1.5f ||
                                std::fabs(sz.y - a.window_geometry.h) > 1.5f;
                            if (changed) {
                                a.window_geometry = {true, pos.x, pos.y, sz.x, sz.y};
                                a.hud_positions_dirty = true;
                            }
                        }
                    }
                    chrome.header(a, ui_scale);
                    ScopedItemWidthClamp clamp(true);
                    contents(a, ui);
                }
                ImGui::End();
                if (!open_flag) {
                    a.open = false;
                    a.play_through = false;
                    a.solo_show_main = false;
                    a.clear_input = true;
                    a.capturing_hotkey = false;
                }
            }
            if (want_solo_bar) {
                const float pill_x = (std::max)(vw - 16.0f, 16.0f);
                ImGui::SetNextWindowBgAlpha(0.92f);
                ImGui::SetNextWindowPos(ImVec2(pill_x, 16.0f), ImGuiCond_Always, ImVec2(1.0f, 0.0f));
                const ImGuiWindowFlags pill_flags = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove |
                    ImGuiWindowFlags_NoNav | ImGuiWindowFlags_AlwaysAutoResize |
                    ImGuiWindowFlags_NoFocusOnAppearing | ImGuiWindowFlags_NoSavedSettings;
                if (ImGui::Begin("###BSX solo bar", nullptr, pill_flags)) {
                    const std::string raw_menu = std::string(tr(a.locale.display_index, StrId::OverlayShowBsxMenu)) + "##solo_show_main";
                    const auto menu_lbl = shape_imgui_label(raw_menu.c_str());
                    if (ImGui::Button(menu_lbl.c_str())) {
                        a.solo_show_main.store(true, std::memory_order_relaxed);
                        a.force_refresh.store(true, std::memory_order_release);
                    }
                    ImGui::SameLine(0.0f, -1.0f);
                    if (ImGui::Button("X##solo_close")) {
                        a.open = false;
                        a.play_through = false;
                        a.solo_show_main = false;
                        a.clear_input = true;
                        a.capturing_hotkey = false;
                    }
                }
                ImGui::End();
            }

            if (want_hud) {
                auto begin_hud_v2 = [](const HudWindowSpec& spec, float* out_x, float* out_y,
                                       float* out_w, float* out_h) -> bool {
                    ImGui::SetNextWindowBgAlpha(spec.alpha);
                    const ImGuiCond pcond = (g_reset_hud_pos || spec.force_pos) ? ImGuiCond_Always : ImGuiCond_FirstUseEver;
                    const ImGuiCond scond = (g_reset_hud_pos || spec.force_size) ? ImGuiCond_Always : ImGuiCond_FirstUseEver;
                    const float safe_x = spec.x >= 0.0f ? (std::min)(spec.x, (std::max)(0.0f, g_hud_vw - 80.0f)) : 24.0f;
                    const float safe_y = spec.y >= 0.0f ? (std::min)(spec.y, (std::max)(0.0f, g_hud_vh - 48.0f)) : 24.0f;
                    ImGui::SetNextWindowPos(ImVec2(safe_x, safe_y), pcond);
                    const bool explicit_size = spec.w >= 120.0f || spec.h >= 60.0f;
                    if (explicit_size) {
                        const float req_w = spec.w > 0.0f ? spec.w : 420.0f;
                        const float req_h = spec.h > 0.0f ? spec.h : 320.0f;
                        const float cw = (std::min)(req_w, g_hud_vw > 0.0f ? g_hud_vw : req_w);
                        const float ch = (std::min)(req_h, g_hud_vh > 0.0f ? g_hud_vh : req_h);
                        ImGui::SetNextWindowSize(ImVec2(cw, ch), scond);
                    }
                    ImGuiWindowFlags flags = ImGuiWindowFlags_NoFocusOnAppearing;
                    if (spec.no_title_bar) flags |= ImGuiWindowFlags_NoTitleBar;
                    if (spec.mod_window) flags |= ImGuiWindowFlags_NoCollapse;
                    if (!spec.interactive) {
                        if (!spec.mod_window) flags |= ImGuiWindowFlags_NoTitleBar;
                        flags |= ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove |
                                 ImGuiWindowFlags_NoInputs | ImGuiWindowFlags_NoNav;
                    } else if (!spec.resizable) {
                        flags |= ImGuiWindowFlags_NoResize;
                    }
                    if (!spec.resizable && !explicit_size) {
                        flags |= ImGuiWindowFlags_AlwaysAutoResize;
                    }
                    const auto shaped = shape_imgui_label(spec.title);
                    const bool ok = ImGui::Begin(shaped.c_str(), spec.interactive ? spec.open_flag : nullptr, flags);
                    if (ok) {
                        clamp_item_widths = explicit_size;
                        if (out_x && out_y) {
                            const ImVec2 pos = ImGui::GetWindowPos();
                            *out_x = pos.x;
                            *out_y = pos.y;
                        }
                        if (out_w && out_h) {
                            const ImVec2 sz = ImGui::GetWindowSize();
                            *out_w = sz.x;
                            *out_h = sz.y;
                        }
                    }
                    return ok;
                };
                auto end_hud = [] { clamp_item_widths = false; ImGui::End(); };
                g_reset_hud_pos = reset_now;
                g_hud_vw = vw > 0.0f ? vw : 1920.0f;
                g_hud_vh = vh > 0.0f ? vh : 1080.0f;
                draw_hud_panels_v2(a, ui, begin_hud_v2, end_hud);
                g_reset_hud_pos = false;
            }

            if (want_toasts) {
                auto begin_toast = [](const char* id, float alpha, float right_x, float y, float* out_h) -> bool {
                    ImGui::SetNextWindowBgAlpha(alpha);
                    ImGui::SetNextWindowPos(ImVec2(right_x, y), ImGuiCond_Always, ImVec2(1.0f, 0.0f));
                    const ImGuiWindowFlags flags = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoInputs |
                        ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoNav |
                        ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoFocusOnAppearing;
                    const bool ok = ImGui::Begin(id, nullptr, flags);
                    if (ok && out_h) *out_h = ImGui::GetWindowHeight();
                    return ok;
                };
                auto text_line = [](uint32_t level, const char* text) {
                    const auto shaped = shape_imgui_text(text);
                    ImGui::PushStyleColor(ImGuiCol_Text, toast_level_color(level));
                    ImGui::TextUnformatted(shaped.c_str());
                    ImGui::PopStyleColor();
                };
                auto end_toast = [] { ImGui::End(); };
                draw_toasts(a, begin_toast, text_line, end_toast, static_cast<float>(width));
            }

            if (want_draws) {
                const ForegroundDrawApi fg{
                    [](float x1, float y1, float x2, float y2, uint32_t col, float th) {
                        if (auto* dl = ImGui::GetForegroundDrawList())
                            dl->AddLine(ImVec2(x1, y1), ImVec2(x2, y2), col, th);
                    },
                    [](float x1, float y1, float x2, float y2, uint32_t col, bool filled, float th) {
                        if (auto* dl = ImGui::GetForegroundDrawList()) {
                            if (filled) dl->AddRectFilled(ImVec2(x1, y1), ImVec2(x2, y2), col);
                            else dl->AddRect(ImVec2(x1, y1), ImVec2(x2, y2), col, 0.0f, 0, th);
                        }
                    },
                    [](float cx, float cy, float r, uint32_t col, bool filled, float th) {
                        if (auto* dl = ImGui::GetForegroundDrawList()) {
                            if (filled) dl->AddCircleFilled(ImVec2(cx, cy), r, col);
                            else dl->AddCircle(ImVec2(cx, cy), r, col, 0, th);
                        }
                    },
                    [](float x, float y, uint32_t col, const char* txt) {
                        if (auto* dl = ImGui::GetForegroundDrawList()) {
                            const auto shaped = shape_imgui_text(txt);
                            dl->AddText(ImVec2(x, y), col, shaped.c_str());
                        }
                    },
                    [](float x, float y, uint32_t col, float scale, const char* txt) {
                        if (auto* dl = ImGui::GetForegroundDrawList()) {
                            const auto shaped = shape_imgui_text(txt);
                            ImFont* font = ImGui::GetFont();
                            const float base = ImGui::GetFontSize();
                            if (scale > 0.0f && scale != 1.0f && font && base > 0.0f) {
                                dl->AddText(font, base * scale, ImVec2(x, y), col, shaped.c_str());
                            } else {
                                dl->AddText(ImVec2(x, y), col, shaped.c_str());
                            }
                        }
                    },
                    [](float x1, float y1, float x2, float y2, float x3, float y3, uint32_t col, bool filled, float th) {
                        if (auto* dl = ImGui::GetForegroundDrawList()) {
                            if (filled) dl->AddTriangleFilled(ImVec2(x1, y1), ImVec2(x2, y2), ImVec2(x3, y3), col);
                            else dl->AddTriangle(ImVec2(x1, y1), ImVec2(x2, y2), ImVec2(x3, y3), col, th);
                        }
                    },
                    [](uint64_t texture_id, float x1, float y1, float x2, float y2, uint32_t tint) {
                        if (!tls_detached_renderer) return;
                        ID3D11ShaderResourceView* srv = tls_detached_renderer->ensure_lua_texture(texture_id);
                        if (!srv) return;
                        if (auto* dl = ImGui::GetForegroundDrawList()) {
                            dl->AddImage(reinterpret_cast<ImTextureID>(srv), ImVec2(x1, y1), ImVec2(x2, y2),
                                         ImVec2(0.0f, 0.0f), ImVec2(1.0f, 1.0f), tint);
                        }
                    },
                    [](float x, float y, uint32_t col, float scale, uint8_t font_id, uint8_t text_style, const char* txt) {
                        auto* dl = ImGui::GetForegroundDrawList();
                        if (!dl || !txt || !txt[0]) return;
                        const auto shaped = shape_imgui_text(txt);
                        const char* draw_txt = shaped.c_str();
                        ImFont* def_font = tls_detached_renderer ? tls_detached_renderer->default_font() : ImGui::GetFont();
                        ImFont* font = def_font;
                        if (tls_detached_renderer && font_id < tls_detached_renderer->draw_fonts.size() &&
                            tls_detached_renderer->draw_fonts[font_id]) {
                            font = tls_detached_renderer->draw_fonts[font_id];
                        }
                        if (font && def_font && font != def_font && !font_has_all_glyphs(font, draw_txt)) {
                            font = def_font;
                        }
                        const float s = (scale > 0.0f) ? scale : 1.0f;
                        const float base = ImGui::GetFontSize() > 0.0f ? ImGui::GetFontSize() : 16.0f;
                        const float px = (font_id == BSX_LUA_FONT_DEFAULT || font == def_font) ? (base * s) : (16.0f * s);
                        if (!font) {
                            dl->AddText(ImVec2(x, y), col, draw_txt);
                            return;
                        }
                        auto emit = [&](float tx, float ty, uint32_t c) {
                            dl->AddText(font, px, ImVec2(tx, ty), c, draw_txt);
                        };
                        if (text_style == BSX_LUA_TEXT_STYLE_SHADOW ||
                            text_style == BSX_LUA_TEXT_STYLE_OUTLINE ||
                            text_style == BSX_LUA_TEXT_STYLE_HEAVY_OUTLINE) {
                            const uint32_t a_ch = (col >> 24) & 0xFFu;
                            const uint32_t out_col = (a_ch << 24);
                            if (text_style == BSX_LUA_TEXT_STYLE_SHADOW) {
                                const float off = (std::max)(1.0f, (std::min)(3.0f, px * 0.08f));
                                emit(x + off, y + off, (((a_ch * 235u) / 255u) << 24));
                            } else if (text_style == BSX_LUA_TEXT_STYLE_OUTLINE) {
                                const float o = (std::max)(1.0f, (std::min)(2.2f, px * 0.08f));
                                static constexpr float kDirs[8][2] = {
                                    {-1, -1}, {0, -1}, {1, -1}, {-1, 0}, {1, 0}, {-1, 1}, {0, 1}, {1, 1}
                                };
                                for (const auto& d : kDirs) emit(x + d[0] * o, y + d[1] * o, out_col);
                                emit(x + o, y + o + 1.0f, out_col);
                            } else {
                                const float o2 = (std::max)(2.0f, (std::min)(3.4f, px * 0.13f));
                                const float o1 = o2 * 0.55f;
                                static constexpr float kOuter[8][2] = {
                                    {-1, -1}, {0, -1}, {1, -1}, {-1, 0}, {1, 0}, {-1, 1}, {0, 1}, {1, 1}
                                };
                                static constexpr float kInner[4][2] = {
                                    {0, -1}, {-1, 0}, {1, 0}, {0, 1}
                                };
                                for (const auto& d : kOuter) emit(x + d[0] * o2, y + d[1] * o2, out_col);
                                for (const auto& d : kInner) emit(x + d[0] * o1, y + d[1] * o1, out_col);
                                emit(x + o2 * 0.6f, y + o2 + 1.0f, out_col);
                            }
                        }
                        emit(x, y, col);
                    }
                };
                draw_script_primitives(a, fg);
            }

            if (want_custom) {
                CustomUiRenderEnv env{};
                env.viewport_w = vw > 0.0f ? vw : 1920.0f;
                env.viewport_h = vh > 0.0f ? vh : 1080.0f;
                env.ui_scale = ui_scale;
                env.dt = seconds;
                env.interactive_allowed = true;
                env.user = this;
                env.resolve_font = [](void* u, const char* key) -> ImFont* {
                    return static_cast<DetachedRenderer*>(u)->resolve_custom_font(key);
                };
                env.resolve_texture = [](void* u, const char* path) -> CustomUiTextureRef {
                    return static_cast<DetachedRenderer*>(u)->ensure_custom_texture(path);
                };
                env.read_bound_widget = [](void* u, const char* def_owner, const char* spec,
                                           BoundWidgetSnapshot& out) -> bool {
                    return read_app_bound_widget(static_cast<DetachedRenderer*>(u)->a, def_owner, spec, out);
                };
                env.write_bound_widget = [](void* u, const char* def_owner, const char* spec,
                                            const BoundWidgetWrite& wr) -> bool {
                    return write_app_bound_widget(static_cast<DetachedRenderer*>(u)->a, def_owner, spec, wr);
                };
                custom_ui_renderer.render(a.custom_ui, env);
            }
        }

        const auto& io_post = ImGui::GetIO();
        // Esc-to-close when interactive and no text input, popup, or hotkey capture owns Esc.
        const bool popup_now = ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopupId);
        if (should_esc_close_overlay(any_interactive,
                                     had_text_input || io_post.WantTextInput,
                                     had_popup || popup_now,
                                     was_capturing_hotkey || a.capturing_hotkey || custom_ui_renderer.is_capturing_hotkey(),
                                     ImGui::IsKeyPressed(ImGuiKey_Escape, false))) {
            apply_esc_close(a);
        } else if (menu_interactive && a.active_tab == 1 &&
                   !was_capturing_hotkey && !a.capturing_hotkey &&
                   !had_popup && !popup_now &&
                   io_post.KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_F, false)) {
            a.focus_mods_search = true;
        }

        const bool ui_hov = any_interactive &&
            (ImGui::IsWindowHovered(ImGuiHoveredFlags_AnyWindow) ||
             ImGui::IsAnyItemHovered() || ImGui::IsAnyItemActive());
        a.publish_pointer(io_post.MousePos.x, io_post.MousePos.y, io_post.MouseDown, ui_hov);

        ImGui::Render();
        const bool open_now = a.open.load(std::memory_order_relaxed);
        const bool hud_vis = open_now ? a.has_hud.load(std::memory_order_relaxed)
                                      : a.has_pinned_hud.load(std::memory_order_relaxed);
        return open_now || hud_vis || want_toasts || want_draws || a.custom_ui.has_visible_surface() ||
               a.has_skin_hud.load(std::memory_order_relaxed);
    }

    void render_frame(const TargetGeometry& g, HWND target_win, bool newly_shown, int quns) {
        if (!d3d_device || !d3d_context || !swap_chain || !rtv) {
            (void)handle_device_removed();
            return;
        }
        if (inject_device_removed.exchange(false, std::memory_order_acq_rel) ||
            FAILED(d3d_device->GetDeviceRemovedReason())) {
            (void)handle_device_removed();
            return;
        }

        const auto frame_start = std::chrono::steady_clock::now();
        bool has_draw_data = false;
        {
            std::lock_guard<std::recursive_mutex> lock(a.mutex);
            if (a.off.load(std::memory_order_relaxed)) {
                hide_window();
                return;
            }
            if (!rebuild_fonts_if_needed(g.height)) {
                hide_window();
                return;
            }
            if (has_active_draws(a.api)) {
                snapshot_draws_into(a.api, a.model.draws);
                a.has_draws.store(!a.model.draws.empty(), std::memory_order_relaxed);
            }
            sync_lua_textures_locked();
            has_draw_data = build_ui_locked(g.width, g.height);
        }
        // a.mutex is released before any D3D11 submission or Present(1, 0).

        if (!has_draw_data) {
            hide_window();
            return;
        }

        // Premultiplied alpha surface cleared to transparent black so DWM composites
        // cleanly over SDR and Windows HDR desktops alike.
        const float clear_rgba[4]{0.0f, 0.0f, 0.0f, 0.0f};
        ID3D11RenderTargetView* target = rtv.Get();
        d3d_context->OMSetRenderTargets(1, &target, nullptr);
        d3d_context->ClearRenderTargetView(target, clear_rgba);
        int cmd_lists = 0;
        int total_vtx = 0;
        {
            Context current(context);
            if (ImDrawData* dd = ImGui::GetDrawData(); dd && dd->DisplaySize.x > 0.0f && dd->DisplaySize.y > 0.0f) {
                cmd_lists = dd->CmdListsCount;
                total_vtx = dd->TotalVtxCount;
                ImGui_ImplDX11_RenderDrawData(dd);
            }
        }

        const HRESULT hr = swap_chain->Present(1, 0);
        if (newly_shown && dcomp_device) {
            (void)dcomp_device->Commit();
        }
        last_present_hr.store(static_cast<int32_t>(hr), std::memory_order_relaxed);
        if (hr == DXGI_ERROR_DEVICE_REMOVED || hr == DXGI_ERROR_DEVICE_RESET) {
            (void)handle_device_removed();
            return;
        }

        const bool frame_menu_or_solo =
            a.open.load(std::memory_order_relaxed) ||
            a.has_interactive_solo.load(std::memory_order_relaxed);
        if (frame_menu_or_solo && !logged_first_menu_present) {
            const DWORD ov_ex = overlay_hwnd ? static_cast<DWORD>(GetWindowLongPtrW(overlay_hwnd, GWL_EXSTYLE)) : 0u;
            const BOOL ov_vis = overlay_hwnd ? IsWindowVisible(overlay_hwnd) : FALSE;
            const bool tgt_above = is_target_above_overlay(target_win, overlay_hwnd);
            char line[448]{};
            std::snprintf(
                line, sizeof line,
                "Overlay detached first menu present: target=%p rect=(%d,%d %dx%d) ov=%p vis=%d ex=0x%08lX swap=%ux%u quns=%d hr=0x%08lX cmds=%d vtx=%d win=(%.0f,%.0f %.0fx%.0f drawn=%u col=%u) target_above=%u warp=%u",
                static_cast<void*>(target_win), g.x, g.y, g.width, g.height,
                static_cast<void*>(overlay_hwnd), int(ov_vis != FALSE), static_cast<unsigned long>(ov_ex),
                swap_width, swap_height, quns, static_cast<unsigned long>(hr),
                cmd_lists, total_vtx,
                last_main_win_x, last_main_win_y, last_main_win_w, last_main_win_h,
                unsigned(last_main_win_drawn), unsigned(last_main_win_collapsed),
                unsigned(tgt_above), unsigned(using_warp));
            a.log(line);
            logged_first_menu_present = true;
        }

        if (!logged_first_present) {
            const DWORD t_style = target_win ? static_cast<DWORD>(GetWindowLongPtrW(target_win, GWL_STYLE)) : 0u;
            const DWORD t_ex = target_win ? static_cast<DWORD>(GetWindowLongPtrW(target_win, GWL_EXSTYLE)) : 0u;
            const DWORD ov_ex = overlay_hwnd ? static_cast<DWORD>(GetWindowLongPtrW(overlay_hwnd, GWL_EXSTYLE)) : 0u;
            const BOOL ov_vis = overlay_hwnd ? IsWindowVisible(overlay_hwnd) : FALSE;
            const bool tgt_above = is_target_above_overlay(target_win, overlay_hwnd);
            const UINT dpi = get_window_dpi_safe(target_win);
            char line[448]{};
            std::snprintf(
                line, sizeof line,
                "Overlay detached first present: target=%p style=0x%08lX ex=0x%08lX rect=(%d,%d %dx%d) ov=%p vis=%d ex=0x%08lX dpi=%u swap=%ux%u quns=%d hr=0x%08lX cmds=%d vtx=%d target_above=%u warp=%u",
                static_cast<void*>(target_win), static_cast<unsigned long>(t_style), static_cast<unsigned long>(t_ex),
                g.x, g.y, g.width, g.height,
                static_cast<void*>(overlay_hwnd), int(ov_vis != FALSE), static_cast<unsigned long>(ov_ex),
                dpi, swap_width, swap_height, quns, static_cast<unsigned long>(hr),
                cmd_lists, total_vtx, unsigned(tgt_above), unsigned(using_warp));
            a.log(line);
            logged_first_present = true;
        } else if (hr != S_OK) {
            const ULONGLONG now_tick = GetTickCount64();
            if (hr != last_logged_present_hr || now_tick - last_present_warn_tick >= 5000) {
                const BOOL ov_vis = overlay_hwnd ? IsWindowVisible(overlay_hwnd) : FALSE;
                const bool tgt_above = is_target_above_overlay(target_win, overlay_hwnd);
                char line[256]{};
                std::snprintf(
                    line, sizeof line,
                    "Overlay detached Present returned 0x%08lX (quns=%d, ov_vis=%d, target_above=%u).",
                    static_cast<unsigned long>(hr), quns, int(ov_vis != FALSE), unsigned(tgt_above));
                a.log(line);
                last_logged_present_hr = hr;
                last_present_warn_tick = now_tick;
            }
        }

        ++rendered_frames;
        update_diagnostics();

        // Guard against spinning when Present(1, 0) does not block on vsync
        // (e.g. WARP software adapter or DXGI_STATUS_OCCLUDED).
        const auto elapsed_ms = std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::steady_clock::now() - frame_start).count();
        if (hr == DXGI_STATUS_OCCLUDED) {
            (void)MsgWaitForMultipleObjects(1, &wake_event, FALSE, 16, QS_ALLINPUT);
        } else if (using_warp && elapsed_ms < 16) {
            const DWORD pad = static_cast<DWORD>(16 - elapsed_ms);
            (void)MsgWaitForMultipleObjects(1, &wake_event, FALSE, pad, QS_ALLINPUT);
        } else if (elapsed_ms < 2) {
            (void)MsgWaitForMultipleObjects(1, &wake_event, FALSE, 4, QS_ALLINPUT);
        }
    }

    void thread_body() {
        const HRESULT com_hr = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
        tls_detached_renderer = this;
        worker_tid.store(GetCurrentThreadId(), std::memory_order_release);

        std::string err;
        bool started = create_host_window() &&
                       create_d3d11_and_dcomp(kInitialSurfaceSize, kInitialSurfaceSize, err) &&
                       init_imgui_and_fonts(err);
        if (!started) {
            if (!err.empty()) init_error = err;
            release_graphics();
            if (context) {
                ImGui::DestroyContext(context);
                context = nullptr;
            }
            if (overlay_hwnd) {
                DestroyWindow(overlay_hwnd);
                overlay_hwnd = nullptr;
            }
            init_ok.store(false, std::memory_order_release);
            SetEvent(init_event);
            tls_detached_renderer = nullptr;
            if (SUCCEEDED(com_hr)) CoUninitialize();
            return;
        }

        update_diagnostics();
        init_ok.store(true, std::memory_order_release);
        SetEvent(init_event);

        while (!stop_requested.load(std::memory_order_acquire)) {
            MSG msg{};
            while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
                if (msg.message == WM_QUIT) {
                    stop_requested.store(true, std::memory_order_release);
                    break;
                }
                TranslateMessage(&msg);
                DispatchMessageW(&msg);
            }
            if (stop_requested.load(std::memory_order_acquire)) break;

            if (target_attached_dirty.exchange(false, std::memory_order_acq_rel)) {
                install_win_event_hooks();
            }

            if (a.off.load(std::memory_order_relaxed)) {
                hide_window();
                (void)MsgWaitForMultipleObjects(1, &wake_event, FALSE, 250, QS_ALLINPUT);
                continue;
            }

            HWND target = target_hwnd.load(std::memory_order_acquire);
            if (!target) {
                find_new_target();
                (void)MsgWaitForMultipleObjects(1, &wake_event, FALSE, 50, QS_ALLINPUT);
                continue;
            }
            if (window_lost.exchange(false, std::memory_order_acq_rel) || !IsWindow(target)) {
                lose_target();
                continue;
            }

            const HWND cur_fg = query_foreground_window();
            const bool is_fg = (cur_fg == target);
            if (is_fg && !prev_fg_was_target) {
                // Target regained foreground (Alt+Tab back or synthetic focus switch).
                focus_lost.store(false, std::memory_order_relaxed);
            } else if (is_fg && focus_lost.load(std::memory_order_relaxed) &&
                       g_test_config.load(std::memory_order_acquire) == nullptr) {
                // Recover from transient WM_KILLFOCUS when the target thread still owns Win32 focus.
                GUITHREADINFO gui{sizeof gui};
                const DWORD target_tid = GetWindowThreadProcessId(target, nullptr);
                if (target_tid && GetGUIThreadInfo(target_tid, &gui) && gui.hwndFocus == target) {
                    focus_lost.store(false, std::memory_order_relaxed);
                }
            }
            prev_fg_was_target = is_fg;

            const bool fg_match = is_fg && !focus_lost.load(std::memory_order_relaxed);
            const bool iconic = query_is_iconic(target);
            const int quns = (fg_match && !iconic)
                ? query_notification_state()
                : static_cast<int>(QUNS_ACCEPTS_NOTIFICATIONS);
            if (stale_focus_cleared.exchange(false, std::memory_order_acq_rel)) {
                a.log("Overlay detached: cleared stale focus_lost latch on user toggle while game window is foreground.");
            }
            const uint64_t cur_open_seq = user_open_seq.load(std::memory_order_acquire);
            if (cur_open_seq != logged_user_open_seq) {
                logged_user_open_seq = cur_open_seq;
                if (cur_open_seq <= 5 || a.config.debug) {
                    char line[256]{};
                    std::snprintf(
                        line, sizeof line,
                        "Overlay detached toggle open: seq=%llu open=%u solo=%u is_fg=%u focus_lost=%u iconic=%u quns=%d",
                        static_cast<unsigned long long>(cur_open_seq),
                        unsigned(a.open.load(std::memory_order_relaxed)),
                        unsigned(a.has_interactive_solo.load(std::memory_order_relaxed)),
                        unsigned(is_fg),
                        unsigned(focus_lost.load(std::memory_order_relaxed)),
                        unsigned(iconic), quns);
                    a.log(line);
                }
            }
            const bool excl_fs = fg_match && !iconic && (quns == static_cast<int>(QUNS_RUNNING_D3D_FULL_SCREEN));
            exclusive_fullscreen.store(excl_fs, std::memory_order_release);
            if (excl_fs) {
                if (!logged_exclusive_warning) {
                    logged_exclusive_warning = true;
                    a.log("Overlay detached: target window is in exclusive fullscreen (QUNS=3); Windows DWM cannot display a detached overlay above exclusive fullscreen. Switch Display Mode to Borderless Windowed, or set [Overlay] Backend=dx12 in BSX.Overlay.dll.ini and restart.");
                    if (a.api.set_status) {
                        a.api.set_status(a.api.self, "on: detached overlay paused (exclusive fullscreen; switch to Borderless Windowed or Backend=dx12)");
                    }
                    update_diagnostics();
                }
            } else if (logged_exclusive_warning) {
                logged_exclusive_warning = false;
                a.log("Overlay detached: exclusive fullscreen cleared; detached DirectComposition overlay resumed.");
                if (a.api.set_status) {
                    a.api.set_status(a.api.self, kDetachedOn);
                }
                update_diagnostics();
            }

            const bool fresh_draws = has_active_draws(a.api);
            if (fresh_draws) a.has_draws.store(true, std::memory_order_relaxed);
            const bool menu_open_now = a.open.load(std::memory_order_relaxed);
            const bool solo_open_now = a.has_interactive_solo.load(std::memory_order_relaxed);
            const bool custom_vis_now = a.custom_ui.has_visible_surface();
            const bool custom_inter_now = a.custom_ui.has_interactive_surface();
            const bool want_surface =
                menu_open_now || solo_open_now || custom_vis_now ||
                a.has_skin_hud.load(std::memory_order_relaxed) ||
                (menu_open_now ? a.has_hud.load(std::memory_order_relaxed)
                               : a.has_pinned_hud.load(std::memory_order_relaxed)) ||
                a.has_toasts.load(std::memory_order_relaxed) ||
                a.has_draws.load(std::memory_order_relaxed) ||
                fresh_draws;

            const TargetGeometry geom = (fg_match && !iconic && !excl_fs && want_surface)
                ? query_target_client_rect(target)
                : TargetGeometry{};

            const bool should_show = fg_match && !iconic && !excl_fs && want_surface && geom.valid;
            diagnostics_log(geom, fg_match, quns, target);

            if (!should_show) {
                prev_menu_or_solo = false;
                if (menu_open_now || solo_open_now) {
                    const ULONGLONG now_tick = GetTickCount64();
                    if (last_suppress_log_tick == 0 || now_tick - last_suppress_log_tick >= 5000) {
                        char line[320]{};
                        std::snprintf(
                            line, sizeof line,
                            "Overlay detached menu suppressed: cur_fg=%p target=%p is_fg=%u focus_lost=%u iconic=%u excl_fs=%u quns=%d geom_valid=%u open=%u solo=%u",
                            static_cast<void*>(cur_fg), static_cast<void*>(target),
                            unsigned(is_fg), unsigned(focus_lost.load(std::memory_order_relaxed)),
                            unsigned(iconic), unsigned(excl_fs), quns, unsigned(geom.valid),
                            unsigned(menu_open_now), unsigned(solo_open_now));
                        a.log(line);
                        last_suppress_log_tick = now_tick;
                    }
                }
                hide_window();
                if (!a.is_interactive() || excl_fs) {
                    const bool down[3]{false, false, false};
                    a.publish_pointer(-FLT_MAX, -FLT_MAX, down, false);
                }
                const DWORD idle_ms = (!fg_match || iconic) ? 250u : 100u;
                (void)MsgWaitForMultipleObjects(1, &wake_event, FALSE, idle_ms, QS_ALLINPUT);
                continue;
            }

            if (!ensure_swap_chain_size(static_cast<UINT>(geom.width), static_cast<UINT>(geom.height))) {
                if (a.off.load(std::memory_order_relaxed)) {
                    hide_window();
                    continue;
                }
                (void)MsgWaitForMultipleObjects(1, &wake_event, FALSE, 16, QS_ALLINPUT);
                continue;
            }
            const bool menu_or_solo_now = menu_open_now || solo_open_now || custom_inter_now;
            const bool menu_just_opened = menu_or_solo_now && !prev_menu_or_solo;
            prev_menu_or_solo = menu_or_solo_now;
            const bool need_dcomp_commit = sync_window_rect(geom, target, menu_just_opened);

            render_frame(geom, target, need_dcomp_commit, quns);
        }

        uninstall_win_event_hooks();
        hide_window();
        release_graphics();
        if (context) {
            ImGui::DestroyContext(context);
            context = nullptr;
        }
        if (overlay_hwnd) {
            DestroyWindow(overlay_hwnd);
            overlay_hwnd = nullptr;
        }
        update_diagnostics();
        tls_detached_renderer = nullptr;
        worker_tid.store(0, std::memory_order_release);
        if (SUCCEEDED(com_hr)) CoUninitialize();
    }

    void thread_main() noexcept {
        try {
            if (!guarded([](void* p) { static_cast<DetachedRenderer*>(p)->thread_body(); }, this)) {
                if (!init_ok.load(std::memory_order_acquire)) {
                    init_error = "detached overlay thread native fault during startup";
                    SetEvent(init_event);
                } else {
                    a.disable("off: detached overlay thread native fault");
                }
            }
        } catch (const std::exception& e) {
            if (!init_ok.load(std::memory_order_acquire)) {
                init_error = e.what();
                SetEvent(init_event);
            } else {
                const std::string msg = std::string("off: detached overlay exception: ") + e.what();
                a.disable(msg.c_str());
            }
        } catch (...) {
            if (!init_ok.load(std::memory_order_acquire)) {
                init_error = "detached overlay unknown exception during startup";
                SetEvent(init_event);
            } else {
                a.disable("off: detached overlay unknown exception");
            }
        }
    }

    bool handle_input(HWND hwnd, UINT message, WPARAM wparam, LPARAM lparam, intptr_t& result) {
        try {
            // Never take a.mutex here: DetachedOverlayThread or App::frame may hold it.
            if (message == WM_KILLFOCUS || message == WM_NCDESTROY || (message == WM_ACTIVATEAPP && !wparam)) {
                a.open = false;
                a.play_through = false;
                a.has_interactive_solo = false;
                a.close_solo_requested = true;
                a.clear_input = true;
                input_events.reset();
                game_releases.reset();
                focus_lost.store(true, std::memory_order_release);
                wake();
                if (message == WM_NCDESTROY) {
                    win_ready.store(false, std::memory_order_release);
                    window_lost.store(true, std::memory_order_release);
                    wake();
                }
                return false;
            }
            if (message == WM_SETFOCUS || (message == WM_ACTIVATEAPP && wparam)) {
                focus_lost.store(false, std::memory_order_release);
                wake();
                return false;
            }
            const bool is_live_input =
                message == WM_KEYDOWN || message == WM_SYSKEYDOWN ||
                message == WM_KEYUP || message == WM_SYSKEYUP ||
                message == WM_LBUTTONDOWN || message == WM_RBUTTONDOWN ||
                message == WM_MBUTTONDOWN || message == WM_XBUTTONDOWN ||
                message == WM_MOUSEMOVE || message == WM_INPUT;
            if (is_live_input && focus_lost.load(std::memory_order_relaxed) &&
                query_foreground_window() == hwnd) {
                focus_lost.store(false, std::memory_order_release);
                win_event_dirty.store(true, std::memory_order_release);
                wake();
            }
            if (a.off.load(std::memory_order_relaxed) ||
                !win_ready.load(std::memory_order_acquire) ||
                !a.is_interactive() ||
                exclusive_fullscreen.load(std::memory_order_relaxed) ||
                query_foreground_window() != hwnd) {
                game_releases.reset(); // the game sees everything again
                return false;
            }
            bool queued = true, game_too = false;
            if (message == WM_INPUT) {
                InputEvent e;
                if (GET_RAWINPUT_CODE_WPARAM(wparam) == RIM_INPUT && read_raw_mouse(hwnd, lparam, e)) {
                    queued = input_events.push(e);
                }
                game_too = game_releases.passes_raw(lparam);
                // Decode synchronously while HRAWINPUT is valid and let DefWindowProc clean up.
                if (!game_too) result = DefWindowProcW(hwnd, message, wparam, lparam);
            } else if (overlay_input_message(message)) {
                queued = input_events.push(copy_input_message(hwnd, message, wparam, lparam));
                game_too = game_releases.passes(message, wparam, lparam);
                result = (message == WM_UNICHAR || message == WM_XBUTTONDOWN ||
                          message == WM_XBUTTONUP || message == WM_XBUTTONDBLCLK) ? TRUE : 0;
            } else {
                return false;
            }
            if (!queued) {
                a.open = false;
                a.play_through = false;
                a.clear_input = true;
                a.log("Overlay input queue overflow; window closed and input reset.");
            }
            wake();
            return !game_too;
        } catch (...) {
            a.disable("off: overlay input exception");
        }
        return false;
    }
};

LRESULT CALLBACK host_wnd_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
    case WM_MOUSEACTIVATE:
        return MA_NOACTIVATE;
    case WM_NCHITTEST:
        return HTTRANSPARENT;
    case WM_ERASEBKGND:
        return 1;
    case WM_DPICHANGED:
        if (tls_detached_renderer) {
            tls_detached_renderer->win_event_dirty.store(true, std::memory_order_relaxed);
            tls_detached_renderer->wake();
        }
        return 0;
    case WM_DESTROY:
        return 0;
    default:
        return DefWindowProcW(hwnd, msg, wp, lp);
    }
}

void CALLBACK win_event_proc(HWINEVENTHOOK, DWORD event, HWND hwnd, LONG id_object, LONG id_child, DWORD, DWORD) {
    DetachedRenderer* r = tls_detached_renderer;
    if (!r) return;
    HWND target = r->target_hwnd.load(std::memory_order_relaxed);
    if (!target) return;
    if (event == EVENT_SYSTEM_FOREGROUND) {
        if (hwnd == target) {
            r->focus_lost.store(false, std::memory_order_relaxed);
            r->win_event_dirty.store(true, std::memory_order_relaxed);
            r->wake();
        } else {
            r->hide_window();
            r->wake();
        }
        return;
    }
    if (event == EVENT_SYSTEM_MINIMIZESTART && hwnd == target) {
        r->hide_window();
        r->wake();
        return;
    }
    if (event == EVENT_SYSTEM_MINIMIZEEND && hwnd == target) {
        r->win_event_dirty.store(true, std::memory_order_relaxed);
        r->wake();
        return;
    }
    if (event == EVENT_OBJECT_LOCATIONCHANGE && hwnd == target &&
        id_object == OBJID_WINDOW && id_child == CHILDID_SELF) {
        r->win_event_dirty.store(true, std::memory_order_relaxed);
        r->wake();
    }
}

// Per-App detached renderer registry. Never locked together with a.mutex.
// WindowInputService::set_filter keeps a process-lifetime raw user pointer;
// routing through this registry makes detached_renderer_shutdown completely
// race-free even if target window messages arrive during teardown.
struct RegistryEntry {
    const App* owner = nullptr;
    std::shared_ptr<DetachedRenderer> renderer;
};

std::mutex g_registry_mutex;
std::vector<RegistryEntry> g_registry;

std::shared_ptr<DetachedRenderer> find_detached(const App& a) noexcept {
    std::lock_guard<std::mutex> lock(g_registry_mutex);
    for (const auto& e : g_registry) {
        if (e.owner == &a) return e.renderer;
    }
    return nullptr;
}

void register_detached(const App& a, std::shared_ptr<DetachedRenderer> r) {
    std::lock_guard<std::mutex> lock(g_registry_mutex);
    for (auto& e : g_registry) {
        if (e.owner == &a) {
            e.renderer = std::move(r);
            return;
        }
    }
    g_registry.push_back({&a, std::move(r)});
}

std::shared_ptr<DetachedRenderer> unregister_detached(const App& a) {
    std::lock_guard<std::mutex> lock(g_registry_mutex);
    for (auto it = g_registry.begin(); it != g_registry.end(); ++it) {
        if (it->owner == &a) {
            auto r = std::move(it->renderer);
            g_registry.erase(it);
            return r;
        }
    }
    return nullptr;
}

bool detached_input_filter(uintptr_t hwnd, uint32_t message, uintptr_t wp, intptr_t lp,
                           intptr_t* result, void* user) {
    auto* owner = static_cast<const App*>(user);
    if (!owner) return false;
    std::shared_ptr<DetachedRenderer> r = find_detached(*owner);
    if (!r) return false;
    struct Call {
        DetachedRenderer& r;
        uintptr_t hwnd;
        uint32_t msg;
        uintptr_t wp;
        intptr_t lp;
        intptr_t* result;
        bool consumed = false;
    } c{*r, hwnd, message, wp, lp, result};
    if (!guarded([](void* p) {
            auto& call = *static_cast<Call*>(p);
            call.consumed = call.r.handle_input(
                reinterpret_cast<HWND>(call.hwnd), call.msg, call.wp, call.lp, *call.result);
        }, &c)) {
        r->a.disable("off: detached overlay input native fault");
        return false;
    }
    return c.consumed;
}

} // namespace

bool start_detached_renderer(App& a, HMODULE module) {
    if (!a.startup.pending() || a.off) return false;
    a.startup.advance(Startup::Step::detached_window);

    // 1. Fast preflight before waiting on game_hwnd or installing any filter,
    //    so Backend=auto can fall back to ReShade/DX12 before swap-chain creation.
    if (!check_dwm_enabled()) {
        a.log("Overlay detached preflight: DWM composition is disabled.");
        return false;
    }
    System32GraphicsApi gfx{};
    std::string err;
    if (!resolve_system32_graphics(gfx, err)) {
        const std::string msg = "Overlay detached preflight: " + err + ".";
        a.log(msg.c_str());
        return false;
    }
    auto* input = a.api.get_service
        ? static_cast<WindowInputService*>(a.api.get_service(window_input_service))
        : nullptr;
    if (!input || input->version != 1 || input->struct_size < sizeof(*input) ||
        !input->set_filter || !input->snapshot) {
        a.log("Overlay detached preflight: BSX.WindowInput/1 service with snapshot/set_filter unavailable.");
        return false;
    }

    // 2. Spin up DetachedOverlayThread and prove System32 D3D11 + DirectComposition + ImGui DX11.
    auto renderer = std::make_shared<DetachedRenderer>(a, module, gfx);
    if (!renderer->start_thread()) {
        const std::string msg = "Overlay detached init failed: " +
            (renderer->init_error.empty() ? std::string("unknown error") : renderer->init_error) + ".";
        a.log(msg.c_str());
        return false;
    }

    // 3. Passively discover game_hwnd via BSX.WindowInput/1 within Startup's 120s/30s watchdog.
    {
        char status[160]{};
        std::snprintf(status, sizeof status,
                      "pending: waiting for game window (detached DirectComposition; %lld s / %lld s)",
                      a.startup.before_frame.count() / 1000, a.startup.after_frame.count() / 1000);
        a.api.set_status(a.api.self, status);
    }

    HWND game_hwnd = nullptr;
    while (a.startup.pending() && !a.off.load(std::memory_order_relaxed)) {
        WindowInputSnapshot snap{};
        if (input->snapshot(input->context, &snap) && snap.attached) {
            HWND candidate = reinterpret_cast<HWND>(snap.attached);
            if (IsWindow(candidate)) {
                game_hwnd = candidate;
                break;
            }
        }
        Sleep(10);
    }

    if (!game_hwnd || !a.startup.pending() || a.off.load(std::memory_order_relaxed)) {
        renderer->stop_and_join();
        return false;
    }

    // 4. Register in slot before set_filter so incoming messages resolve immediately.
    register_detached(a, renderer);
    if (!input->set_filter(input->context, reinterpret_cast<uintptr_t>(game_hwnd),
                           detached_input_filter, const_cast<App*>(&a))) {
        (void)unregister_detached(a);
        renderer->stop_and_join();
        a.log("Overlay detached init failed: BSX.WindowInput/1 set_filter refused target window.");
        return false;
    }

    // Suppress Frame Generation flicker warning in detached mode (no DXGI/ID-76 hooks).
    a.framegen.rate(false);
    renderer->input = input;
    renderer->filter = detached_input_filter;
    renderer->attach_target(game_hwnd);

    a.detached = true;
    a.active_backend.store(OverlayBackend::Detached, std::memory_order_relaxed);
    if (!a.startup.complete()) {
        a.detached = false;
        a.active_backend.store(OverlayBackend::Auto, std::memory_order_relaxed);
        (void)unregister_detached(a);
        renderer->stop_and_join();
        return false;
    }

    if (a.config.start_open) a.open = true;
    a.log("Detached DirectComposition overlay active (System32 D3D11 + DComp); zero DXGI/DX12/ID-76 hooks.");
    a.api.set_status(a.api.self, kDetachedOn);
    renderer->wake();
    return true;
}

void detached_renderer_frame(App& a) {
    auto r = find_detached(a);
    if (!r) return;
    const bool open_now = a.open.load(std::memory_order_relaxed);
    const bool want = open_now ||
                      a.has_interactive_solo.load(std::memory_order_relaxed) ||
                      a.custom_ui.has_visible_surface() ||
                      (open_now ? a.has_hud.load(std::memory_order_relaxed)
                                : a.has_pinned_hud.load(std::memory_order_relaxed)) ||
                      a.has_toasts.load(std::memory_order_relaxed) ||
                      a.has_draws.load(std::memory_order_relaxed);
    if (want || r->is_window_visible()) {
        r->wake();
    }
}

void detached_renderer_notify_user_open(App& a) {
    auto r = find_detached(a);
    if (r) {
        r->notify_user_open();
    }
}

void detached_renderer_shutdown(App& a) {
    auto r = unregister_detached(a);
    if (r) {
        r->stop_and_join();
    }
}

bool detached_renderer_active(const App& a) noexcept {
    return find_detached(a) != nullptr;
}

void set_detached_test_config_for_tests(const DetachedTestConfig* cfg) noexcept {
    g_test_config.store(cfg, std::memory_order_release);
}

bool detached_renderer_diagnostics(const App& a, DetachedDiagnostics& out) noexcept {
    auto r = find_detached(a);
    if (!r) return false;
    out = r->snapshot_diagnostics();
    return true;
}

bool detached_renderer_inject_device_removed_for_tests(App& a) noexcept {
    auto r = find_detached(a);
    if (!r) return false;
    r->inject_device_removed.store(true, std::memory_order_release);
    r->wake();
    return true;
}

void detached_renderer_wake_for_tests(App& a) noexcept {
    auto r = find_detached(a);
    if (r) r->wake();
}

} // namespace bsx::overlay
