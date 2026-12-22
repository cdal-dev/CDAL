// SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0
#include "overlay.hpp"
#include "custom_ui_renderer.hpp"
#include "player_page.hpp"
#include "hub_chrome.hpp"
#include "bidi_arabic.hpp"
#include "font_atlas.hpp"
#include "hotkey_capture.hpp"
#include "hdr_format.hpp"
#include "input.hpp"
#include "item_width.hpp"
#include "presentation.hpp"
#include "theme.hpp"
#include "../src/window_input.hpp"
#include <cdal/hooks.hpp>
#include <d3d12.h>
#include <dxgi1_6.h>
#include <wrl/client.h>
#include <imgui.h>
#include <imgui_impl_dx12.h>
#include <imgui_impl_win32.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <condition_variable>
#include <filesystem>
#include <set>
#include <stdexcept>
#include <cstdio>
#include <cstring>
#include <type_traits>

namespace bsx::overlay {
using Microsoft::WRL::ComPtr;
namespace {
using Present = HRESULT (STDMETHODCALLTYPE*)(IDXGISwapChain*, UINT, UINT);
using Present1 = HRESULT (STDMETHODCALLTYPE*)(IDXGISwapChain1*, UINT, UINT, const DXGI_PRESENT_PARAMETERS*);
using Resize = HRESULT (STDMETHODCALLTYPE*)(IDXGISwapChain*, UINT, UINT, UINT, DXGI_FORMAT, UINT);
using Resize1 = HRESULT (STDMETHODCALLTYPE*)(IDXGISwapChain3*, UINT, UINT, UINT, DXGI_FORMAT, UINT, const UINT*, IUnknown* const*);
using Create = HRESULT (STDMETHODCALLTYPE*)(IDXGIFactory*, IUnknown*, DXGI_SWAP_CHAIN_DESC*, IDXGISwapChain**);
using CreateHwnd = HRESULT (STDMETHODCALLTYPE*)(IDXGIFactory2*, IUnknown*, HWND, const DXGI_SWAP_CHAIN_DESC1*, const DXGI_SWAP_CHAIN_FULLSCREEN_DESC*, IDXGIOutput*, IDXGISwapChain1**);
using CreateCore = HRESULT (STDMETHODCALLTYPE*)(IDXGIFactory2*, IUnknown*, IUnknown*, const DXGI_SWAP_CHAIN_DESC1*, IDXGIOutput*, IDXGISwapChain1**);
using CreateComposition = HRESULT (STDMETHODCALLTYPE*)(IDXGIFactory2*, IUnknown*, const DXGI_SWAP_CHAIN_DESC1*, IDXGIOutput*, IDXGISwapChain1**);
using Factory = HRESULT (WINAPI*)(REFIID, void**);
using Factory2 = HRESULT (WINAPI*)(UINT, REFIID, void**);
template<class Fn> struct ObservedHook {
    cdal::hooks::FunctionHook<Fn> hook;
    uintptr_t address = 0; // guarded by Renderer::discovery_mutex
    bool installing = false;
#ifdef BSX_OVERLAY_TEST
    Fn test_next = nullptr; // test-owned native functions; no installed hooks
    Fn original() const { return test_next; }
#else
    Fn original() const { return hook.original(); }
#endif
};
thread_local unsigned present_depth = 0;
struct Context {
    ImGuiContext* before;
    explicit Context(ImGuiContext* context) : before(ImGui::GetCurrentContext()) { ImGui::SetCurrentContext(context); }
    ~Context() { ImGui::SetCurrentContext(before); }
};
void check(HRESULT result, const char* what) { if (FAILED(result)) throw std::runtime_error(what); }
template<class Draw> void with_back_buffer(IDXGISwapChain3* swap, UINT index, Draw draw) {
    ComPtr<ID3D12Resource> resource;
    check(swap->GetBuffer(index, IID_PPV_ARGS(&resource)), "DX12 back buffer unavailable");
    draw(resource.Get()); // the sole owned buffer reference dies even if drawing throws
}
uintptr_t identity(IUnknown* object) {
    ComPtr<IUnknown> p;
    return object && SUCCEEDED(object->QueryInterface(IID_PPV_ARGS(&p))) ? reinterpret_cast<uintptr_t>(p.Get()) : 0;
}
template<class T> uintptr_t method(T* object, size_t index) { return reinterpret_cast<uintptr_t>((*reinterpret_cast<void***>(object))[index]); }
HMODULE module_handle(uintptr_t address) {
    HMODULE module = nullptr;
    if (!GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
            reinterpret_cast<LPCSTR>(address), &module)) return nullptr;
    return module;
}
std::string module_path(uintptr_t address) {
    HMODULE module = module_handle(address); wchar_t path[MAX_PATH * 4]{};
    if (!module) return "unknown";
    const auto size = GetModuleFileNameW(module, path, static_cast<DWORD>(std::size(path)));
    if (!size || size >= std::size(path)) return "unknown";
    std::error_code ec;
    const auto norm = std::filesystem::path(path).lexically_normal().u8string();
    return std::string(reinterpret_cast<const char*>(norm.data()), norm.size());
}
bool same_module_address(uintptr_t a_addr, uintptr_t b_addr) {
    HMODULE ma = module_handle(a_addr), mb = module_handle(b_addr);
    if (ma && mb) return ma == mb;
    const auto pa = module_path(a_addr), pb = module_path(b_addr);
    return pa != "unknown" && _stricmp(pa.c_str(), pb.c_str()) == 0;
}
std::string module_name(uintptr_t address) {
    HMODULE module = module_handle(address); char path[MAX_PATH]{};
    if (!module) return "unknown";
    const auto size = GetModuleFileNameA(module, path, MAX_PATH);
    if (!size || size >= MAX_PATH) return "unknown";
    const std::string name(path);
    const auto slash = name.find_last_of("\\/");
    return slash == std::string::npos ? name : name.substr(slash + 1);
}
thread_local Renderer* active_dx12_renderer = nullptr;
thread_local SkinRenderEnv tls_dx12_skin_env{};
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
}
struct Renderer {
    App& a;
    HMODULE module;
    std::mutex discovery_mutex;
    std::condition_variable discovery_cv;
    ObservedHook<Factory> factory, factory1;
    ObservedHook<Factory2> factory2;
    ObservedHook<Present> present;
    ObservedHook<Present1> present1;
    ObservedHook<Resize> resize;
    ObservedHook<Resize1> resize1;
    ObservedHook<Create> create;
    ObservedHook<CreateHwnd> create_hwnd;
    ObservedHook<CreateCore> create_core;
    ObservedHook<CreateComposition> create_composition;
    std::atomic<bool> hooks_ready{false};
    std::atomic<bool> has_unbound_queues{false};
    std::vector<std::array<uintptr_t, 4>> pending_factory_methods;
    struct PendingCreation {
        uintptr_t pointer = 0; // address token only: never dereferenced on the worker
        HWND window = nullptr;
        uintptr_t present = 0, present1 = 0, resize = 0;
        ComPtr<IUnknown> object;
        uint64_t frame = 0;
    };
    std::mutex pending_mutex;
    std::array<PendingCreation, 16> pending_creations{};
    std::atomic<bool> missed_creation{false};
    std::atomic<uint64_t> creation_epoch{0}, inspected_epoch{0};
    struct Queue { uintptr_t pointer = 0, chain = 0; HWND window = nullptr; ComPtr<ID3D12CommandQueue> queue; };
    std::vector<Queue> queues;
    QueueWitnesses witnesses;
    uintptr_t chain = 0; // non-owning COM identity, not a callable interface
    std::array<uintptr_t, 2> advanced_methods{}; // copied on Present, hooked on worker
    ComPtr<ID3D12Device> device;
    ComPtr<ID3D12CommandQueue> queue;
    ComPtr<ID3D12DescriptorHeap> rtv, srv;
    ComPtr<ID3D12Fence> fence;
    SwapChainMode hdr_mode = SwapChainMode::Unsupported;
    UINT hdr_width = 0, hdr_height = 0;
    ComPtr<ID3D12Resource> hdr_ui_rt;
    ComPtr<ID3D12Resource> hdr_bg_copy;
    D3D12_CPU_DESCRIPTOR_HANDLE hdr_ui_rtv{};
    D3D12_GPU_DESCRIPTOR_HANDLE hdr_srv_gpu{};
    ComPtr<ID3D12RootSignature> hdr_root_sig;
    ComPtr<ID3D12PipelineState> hdr_pso;
    struct Buffer {
        ComPtr<ID3D12CommandAllocator> allocator;
        ComPtr<ID3D12GraphicsCommandList> commands;
        D3D12_CPU_DESCRIPTOR_HANDLE rtv{};
        UINT64 last_fence = 0;
    };
    std::vector<Buffer> buffers;
    SubmissionRing submissions;
    InputQueue input_events;
    GameReleases game_releases; // window thread only
    std::array<PresentCounter, 16> counters{};
    ULONGLONG diagnostic_time = GetTickCount64();
    uint64_t input_received = 0, input_forwarded = 0, diagnostic_frames = 0;
    PresentationRate rate;
    std::array<bool, 64> descriptors{};
    UINT descriptor_size = 0;
    UINT64 submitted = 0;
    HANDLE event = nullptr;
    ImGuiContext* context = nullptr;
    HWND window = nullptr; // renderer mutex; the input filter receives its HWND
    std::atomic<bool> win_ready{false};
    bool dx_ready = false, draw_ready = false, warned_queue = false, ever_initialized = false;
    std::chrono::steady_clock::time_point ui_time{};
    unsigned resizing = 0;
    uint64_t creations = 0, replacements = 0, resize_calls = 0, cleanup_failures = 0;
    std::atomic<uint64_t> creation_calls{0}, creation_failures{0};
    std::atomic<HRESULT> last_create{S_OK};
    HRESULT last_resize = S_OK;
    bool gpu_abandoned = false;
    ULONGLONG gpu_stalled = 0;             // tick of the first fence wait that ran out
    std::atomic<bool> window_lost{false};  // set on the window thread
    HWND waiting_window = nullptr;         // logged once
    std::vector<ComPtr<IUnknown>> abandoned_resources;
    std::vector<uint64_t> pending_texture_uploads;
    std::vector<bsx_lua_draw_primitive_v4> present_draws;
    std::set<std::string> wrappers_logged; // modules already reported once by install()
    struct UploadedTexture {
        uint64_t texture_id = 0;
        uint32_t width = 0, height = 0;
        size_t descriptor_index = SIZE_MAX;
        D3D12_GPU_DESCRIPTOR_HANDLE gpu{};
        ComPtr<ID3D12Resource> resource;
    };
    ImFont* default_font() noexcept {
        return draw_fonts[0] ? draw_fonts[0] : ImGui::GetFont();
    }
    std::array<ImFont*, BSX_LUA_FONT_COUNT> draw_fonts{};
    std::map<std::string, ImFont*> custom_fonts;
    uint64_t loaded_custom_font_gen = 0;
    FontProfile loaded_font_profile = FontProfile::Base;
    int loaded_font_px = 16;
    OverlayTheme loaded_theme = OverlayTheme::CrimsonDark;
    float loaded_ui_scale = 1.0f;
    int loaded_overlay_alpha = 96;
    bool font_atlas_ready = false;
    DXGI_FORMAT init_rtv_format = DXGI_FORMAT_R8G8B8A8_UNORM;
    ImVector<ImWchar> font_cjk_ranges;
    std::vector<UploadedTexture> lua_textures;
    struct CustomDx12Texture {
        std::string path;
        uint32_t width = 0, height = 0;
        size_t descriptor_index = SIZE_MAX;
        D3D12_GPU_DESCRIPTOR_HANDLE gpu{};
        ComPtr<ID3D12Resource> resource;
        bool failed = false;
    };
    std::vector<CustomDx12Texture> custom_ui_textures;
    std::vector<std::string> pending_custom_texture_uploads;
    CustomUiRenderer custom_ui_renderer;
    PlayerPageHost page_host;
    ImGui_ImplDX12_InitInfo make_dx12_init_info(int num_frames, DXGI_FORMAT rtv_format) noexcept {
        ImGui_ImplDX12_InitInfo info{};
        info.Device = device.Get();
        info.CommandQueue = queue.Get();
        info.NumFramesInFlight = num_frames;
        info.RTVFormat = rtv_format;
        info.DSVFormat = DXGI_FORMAT_UNKNOWN;
        info.SrvDescriptorHeap = srv.Get();
        info.UserData = this;
        info.SrvDescriptorAllocFn = [](ImGui_ImplDX12_InitInfo* init, D3D12_CPU_DESCRIPTOR_HANDLE* cpu, D3D12_GPU_DESCRIPTOR_HANDLE* gpu) {
            auto& r = *static_cast<Renderer*>(init->UserData);
            for (size_t i = 0; i < r.descriptors.size(); ++i) if (!r.descriptors[i]) {
                r.descriptors[i] = true;
                *cpu = r.srv->GetCPUDescriptorHandleForHeapStart();
                *gpu = r.srv->GetGPUDescriptorHandleForHeapStart();
                cpu->ptr += i * r.descriptor_size;
                gpu->ptr += i * r.descriptor_size;
                return;
            }
            throw std::runtime_error("overlay descriptor heap exhausted");
        };
        info.SrvDescriptorFreeFn = [](ImGui_ImplDX12_InitInfo* init, D3D12_CPU_DESCRIPTOR_HANDLE cpu, D3D12_GPU_DESCRIPTOR_HANDLE) {
            auto& r = *static_cast<Renderer*>(init->UserData);
            const auto i = (cpu.ptr - r.srv->GetCPUDescriptorHandleForHeapStart().ptr) / r.descriptor_size;
            if (i < r.descriptors.size()) r.descriptors[i] = false;
        };
        return info;
    }
    bool ensure_win32_backend() {
        auto& io = ImGui::GetIO();
        if (io.BackendPlatformUserData) return true;
        if (!ImGui_ImplWin32_Init(window)) return false;
        io.BackendFlags &= ~(ImGuiBackendFlags_HasMouseCursors | ImGuiBackendFlags_HasSetMousePos |
                             ImGuiBackendFlags_PlatformHasViewports | ImGuiBackendFlags_HasMouseHoveredViewport);
        return true;
    }
    // ImGui_ImplDX12_Shutdown() calls ImGui::DestroyPlatformWindows(), which invokes
    // ImGui_ImplWin32_DestroyWindow(main_viewport) and frees main_viewport->PlatformUserData
    // while leaving Platform_GetWindowDpiScale registered. Shut down Win32 in tandem so
    // ensure_win32_backend() restores PlatformUserData and PlatformHandle before the next
    // ImGui::NewFrame() (PF-112).
    void shutdown_dx12_and_win32_backends() {
        if (dx_ready) {
            ImGui_ImplDX12_Shutdown();
            dx_ready = false;
        }
        if (ImGui::GetIO().BackendPlatformUserData) {
            ImGui_ImplWin32_Shutdown();
        }
    }
    // Live font profile or UI scale switch between frames.
    // Must use ImGui_ImplDX12_Shutdown + Init (not InvalidateDeviceObjects + CreateDeviceObjects)
    // because ImGui 1.91.9b frees the font SRV descriptor in InvalidateDeviceObjects and only
    // allocates a new one in Init.
    bool rebuild_fonts_if_needed() {
        if (!dx_ready || !context || !device || !queue || !srv || gpu_abandoned || resizing || a.off) return true;
        const FontProfile wanted = font_profile_for_locale(a.locale.display_index);
        const float wanted_scale = clamp_ui_scale(a.current_ui_scale);
        const int wanted_px = ui_font_pixel_size(wanted_scale);
        const uint64_t wanted_cfont_gen = a.custom_ui.font_generation();
        if (wanted == loaded_font_profile && wanted_px == loaded_font_px &&
            wanted_cfont_gen == loaded_custom_font_gen) return true;
        if (FAILED(device->GetDeviceRemovedReason())) {
            lose_chain("DX12 device removed");
            return false;
        }
        if (!gpu_ready(submitted)) return false;
        draw_ready = false;
        Context current(context);
        shutdown_dx12_and_win32_backends();
        auto& io = ImGui::GetIO();
        const auto cfonts = a.custom_ui.collect_custom_fonts();
        build_overlay_font_atlas(io.Fonts, wanted, a.api.plugin_dir_utf8, draw_fonts, font_cjk_ranges,
                                 wanted_scale, &cfonts, &custom_fonts);
        io.FontDefault = draw_fonts[0];
        if (!ensure_win32_backend()) {
            gpu_abandoned = true;
            throw std::runtime_error("ImGui Win32 font rebuild initialization failed");
        }
        ImGui_ImplDX12_InitInfo info = make_dx12_init_info(static_cast<int>(buffers.size()), init_rtv_format);
        if (!ImGui_ImplDX12_Init(&info)) {
            gpu_abandoned = true;
            throw std::runtime_error("ImGui DX12 font rebuild initialization failed");
        }
        if (!submissions.reset(buffers.size())) {
            gpu_abandoned = true;
            throw std::runtime_error("DX12 submission ring reset failed during font rebuild");
        }
        dx_ready = true;
        bool created = false;
        try {
            created = ImGui_ImplDX12_CreateDeviceObjects();
        } catch (...) {
            gpu_abandoned = true;
            throw;
        }
        if (!created) {
            gpu_abandoned = true;
            throw std::runtime_error("ImGui DX12 font rebuild device objects failed");
        }
        release_font_atlas_cpu_buffers(io.Fonts, font_cjk_ranges);
        font_atlas_ready = false;
        loaded_font_profile = wanted;
        loaded_font_px = wanted_px;
        loaded_custom_font_gen = wanted_cfont_gen;
        return true;
    }
    void clear_lua_textures() noexcept {
        for (const auto& t : lua_textures) {
            if (t.descriptor_index < descriptors.size()) descriptors[t.descriptor_index] = false;
        }
        lua_textures.clear();
        for (const auto& t : custom_ui_textures) {
            if (t.descriptor_index < descriptors.size()) descriptors[t.descriptor_index] = false;
        }
        custom_ui_textures.clear();
        pending_custom_texture_uploads.clear();
        custom_fonts.clear();
    }
    void sync_lua_textures() {
        if (lua_textures.empty()) return;
        bool any_stale = false;
        for (const auto& t : lua_textures) {
            bool referenced = false;
            for (const auto& d : a.model.draws) {
                if (d.kind == BSX_LUA_DRAW_IMAGE && d.texture_id == t.texture_id) { referenced = true; break; }
            }
            if (!referenced) { any_stale = true; break; }
        }
        if (!any_stale || !idle(true)) return;
        for (auto it = lua_textures.begin(); it != lua_textures.end();) {
            bool referenced = false;
            for (const auto& d : a.model.draws) {
                if (d.kind == BSX_LUA_DRAW_IMAGE && d.texture_id == it->texture_id) { referenced = true; break; }
            }
            if (!referenced) {
                if (it->descriptor_index < descriptors.size()) descriptors[it->descriptor_index] = false;
                it = lua_textures.erase(it);
            } else {
                ++it;
            }
        }
    }
    D3D12_GPU_DESCRIPTOR_HANDLE find_lua_texture(uint64_t texture_id) const noexcept {
        for (const auto& t : lua_textures) {
            if (t.texture_id == texture_id) return t.gpu;
        }
        return {};
    }
    void queue_lua_texture_upload(uint64_t texture_id) {
        if (!texture_id || lua_textures.size() >= 32 || pending_texture_uploads.size() >= 32) return;
        for (uint64_t id : pending_texture_uploads) {
            if (id == texture_id) return;
        }
        pending_texture_uploads.push_back(texture_id);
    }
    D3D12_GPU_DESCRIPTOR_HANDLE ensure_lua_texture(uint64_t texture_id) {
        if (!texture_id || !dx_ready || gpu_abandoned || !device || !queue || !srv || !fence || !event) return {};
        if (const auto existing = find_lua_texture(texture_id); existing.ptr) return existing;
        if (lua_textures.size() >= 32) return {};
        uint32_t w = 0, h = 0;
        std::vector<uint8_t> rgba;
        if (!copy_texture(a.api, texture_id, w, h, rgba) || w == 0 || h == 0) return {};
        size_t slot = SIZE_MAX;
        for (size_t i = 0; i < descriptors.size(); ++i) {
            if (!descriptors[i]) { slot = i; break; }
        }
        if (slot == SIZE_MAX) return {};

        D3D12_HEAP_PROPERTIES default_heap{};
        default_heap.Type = D3D12_HEAP_TYPE_DEFAULT;
        D3D12_RESOURCE_DESC tex_desc{};
        tex_desc.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
        tex_desc.Width = w;
        tex_desc.Height = h;
        tex_desc.DepthOrArraySize = 1;
        tex_desc.MipLevels = 1;
        tex_desc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
        tex_desc.SampleDesc.Count = 1;
        ComPtr<ID3D12Resource> tex;
        if (FAILED(device->CreateCommittedResource(&default_heap, D3D12_HEAP_FLAG_NONE, &tex_desc,
                D3D12_RESOURCE_STATE_COPY_DEST, nullptr, IID_PPV_ARGS(&tex))) || !tex) return {};

        const UINT src_pitch = w * 4u;
        const UINT row_pitch = (src_pitch + D3D12_TEXTURE_DATA_PITCH_ALIGNMENT - 1u) &
                               ~UINT(D3D12_TEXTURE_DATA_PITCH_ALIGNMENT - 1u);
        const UINT64 upload_bytes = UINT64(row_pitch) * h;

        D3D12_HEAP_PROPERTIES upload_heap{};
        upload_heap.Type = D3D12_HEAP_TYPE_UPLOAD;
        D3D12_RESOURCE_DESC buf_desc{};
        buf_desc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
        buf_desc.Width = upload_bytes;
        buf_desc.Height = 1;
        buf_desc.DepthOrArraySize = 1;
        buf_desc.MipLevels = 1;
        buf_desc.SampleDesc.Count = 1;
        buf_desc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
        ComPtr<ID3D12Resource> upload;
        if (FAILED(device->CreateCommittedResource(&upload_heap, D3D12_HEAP_FLAG_NONE, &buf_desc,
                D3D12_RESOURCE_STATE_GENERIC_READ, nullptr, IID_PPV_ARGS(&upload))) || !upload) return {};

        void* mapped = nullptr;
        D3D12_RANGE empty_range{0, 0};
        if (FAILED(upload->Map(0, &empty_range, &mapped)) || !mapped) return {};
        auto* dst_rows = static_cast<uint8_t*>(mapped);
        for (uint32_t row = 0; row < h; ++row) {
            std::memcpy(dst_rows + size_t(row) * row_pitch, rgba.data() + size_t(row) * src_pitch, src_pitch);
        }
        upload->Unmap(0, nullptr);

        ComPtr<ID3D12CommandAllocator> alloc;
        ComPtr<ID3D12GraphicsCommandList> cmd;
        if (FAILED(device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&alloc))) ||
            FAILED(device->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, alloc.Get(), nullptr, IID_PPV_ARGS(&cmd)))) {
            return {};
        }
        D3D12_TEXTURE_COPY_LOCATION src_loc{};
        src_loc.pResource = upload.Get();
        src_loc.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
        src_loc.PlacedFootprint.Footprint.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
        src_loc.PlacedFootprint.Footprint.Width = w;
        src_loc.PlacedFootprint.Footprint.Height = h;
        src_loc.PlacedFootprint.Footprint.Depth = 1;
        src_loc.PlacedFootprint.Footprint.RowPitch = row_pitch;

        D3D12_TEXTURE_COPY_LOCATION dst_loc{};
        dst_loc.pResource = tex.Get();
        dst_loc.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
        dst_loc.SubresourceIndex = 0;
        cmd->CopyTextureRegion(&dst_loc, 0, 0, 0, &src_loc, nullptr);

        D3D12_RESOURCE_BARRIER barrier{};
        barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
        barrier.Transition.pResource = tex.Get();
        barrier.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
        barrier.Transition.StateBefore = D3D12_RESOURCE_STATE_COPY_DEST;
        barrier.Transition.StateAfter = D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE;
        cmd->ResourceBarrier(1, &barrier);
        if (FAILED(cmd->Close())) return {};

        ID3D12CommandList* lists[] = {cmd.Get()};
        queue->ExecuteCommandLists(1, lists);
        const UINT64 next_fence = submitted + 1;
        if (FAILED(queue->Signal(fence.Get(), next_fence))) {
            abandoned_resources.push_back(std::move(tex));
            abandoned_resources.push_back(std::move(upload));
            abandoned_resources.push_back(std::move(alloc));
            abandoned_resources.push_back(std::move(cmd));
            gpu_abandoned = true;
            return {};
        }
        submitted = next_fence;
        if (!completed(submitted, true)) {
            abandoned_resources.push_back(std::move(tex));
            abandoned_resources.push_back(std::move(upload));
            abandoned_resources.push_back(std::move(alloc));
            abandoned_resources.push_back(std::move(cmd));
            gpu_abandoned = true;
            return {};
        }

        D3D12_SHADER_RESOURCE_VIEW_DESC srv_desc{};
        srv_desc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
        srv_desc.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
        srv_desc.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
        srv_desc.Texture2D.MipLevels = 1;

        D3D12_CPU_DESCRIPTOR_HANDLE cpu = srv->GetCPUDescriptorHandleForHeapStart();
        D3D12_GPU_DESCRIPTOR_HANDLE gpu = srv->GetGPUDescriptorHandleForHeapStart();
        cpu.ptr += slot * descriptor_size;
        gpu.ptr += slot * descriptor_size;
        device->CreateShaderResourceView(tex.Get(), &srv_desc, cpu);
        descriptors[slot] = true;
        lua_textures.push_back({texture_id, w, h, slot, gpu, std::move(tex)});
        return gpu;
    }
    ImFont* resolve_custom_font(const char* key) noexcept {
        if (!key || !key[0]) return nullptr;
        if (const auto it = custom_fonts.find(key); it != custom_fonts.end()) return it->second;
        const int slot = builtin_custom_font_slot(key);
        if (slot >= 0 && static_cast<size_t>(slot) < draw_fonts.size()) {
            return draw_fonts[static_cast<size_t>(slot)];
        }
        return nullptr;
    }
    CustomUiTextureRef find_or_queue_custom_texture(const char* resolved_utf8_path) {
        if (!resolved_utf8_path || !resolved_utf8_path[0]) return {};
        for (const auto& t : custom_ui_textures) {
            if (t.path == resolved_utf8_path) {
                if (t.failed || !t.gpu.ptr) return {};
                return {static_cast<ImTextureID>(t.gpu.ptr), static_cast<float>(t.width), static_cast<float>(t.height)};
            }
        }
        if (custom_ui_textures.size() < 24 && pending_custom_texture_uploads.size() < 24) {
            for (const auto& p : pending_custom_texture_uploads) {
                if (p == resolved_utf8_path) return {};
            }
            pending_custom_texture_uploads.emplace_back(resolved_utf8_path);
        }
        return {};
    }
    void upload_custom_texture(const std::string& resolved_utf8_path) {
        if (resolved_utf8_path.empty() || !dx_ready || gpu_abandoned || !device || !queue || !srv || !fence || !event) return;
        for (const auto& t : custom_ui_textures) {
            if (t.path == resolved_utf8_path) return;
        }
        if (custom_ui_textures.size() >= 24) return;
        uint32_t w = 0, h = 0;
        std::vector<uint8_t> rgba;
        if (!decode_image_rgba_wic(std::filesystem::u8path(resolved_utf8_path), w, h, rgba) || w == 0 || h == 0) {
            custom_ui_textures.push_back({resolved_utf8_path, 0, 0, SIZE_MAX, {}, nullptr, true});
            return;
        }
        size_t slot = SIZE_MAX;
        for (size_t i = 0; i < descriptors.size(); ++i) {
            if (!descriptors[i]) { slot = i; break; }
        }
        if (slot == SIZE_MAX) return;
        D3D12_HEAP_PROPERTIES default_heap{};
        default_heap.Type = D3D12_HEAP_TYPE_DEFAULT;
        D3D12_RESOURCE_DESC tex_desc{};
        tex_desc.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
        tex_desc.Width = w;
        tex_desc.Height = h;
        tex_desc.DepthOrArraySize = 1;
        tex_desc.MipLevels = 1;
        tex_desc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
        tex_desc.SampleDesc.Count = 1;
        ComPtr<ID3D12Resource> tex;
        if (FAILED(device->CreateCommittedResource(&default_heap, D3D12_HEAP_FLAG_NONE, &tex_desc,
                D3D12_RESOURCE_STATE_COPY_DEST, nullptr, IID_PPV_ARGS(&tex))) || !tex) return;
        const UINT src_pitch = w * 4u;
        const UINT row_pitch = (src_pitch + D3D12_TEXTURE_DATA_PITCH_ALIGNMENT - 1u) &
                               ~UINT(D3D12_TEXTURE_DATA_PITCH_ALIGNMENT - 1u);
        D3D12_HEAP_PROPERTIES upload_heap{};
        upload_heap.Type = D3D12_HEAP_TYPE_UPLOAD;
        D3D12_RESOURCE_DESC buf_desc{};
        buf_desc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
        buf_desc.Width = UINT64(row_pitch) * h;
        buf_desc.Height = 1;
        buf_desc.DepthOrArraySize = 1;
        buf_desc.MipLevels = 1;
        buf_desc.SampleDesc.Count = 1;
        buf_desc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
        ComPtr<ID3D12Resource> upload;
        if (FAILED(device->CreateCommittedResource(&upload_heap, D3D12_HEAP_FLAG_NONE, &buf_desc,
                D3D12_RESOURCE_STATE_GENERIC_READ, nullptr, IID_PPV_ARGS(&upload))) || !upload) return;
        void* mapped = nullptr;
        D3D12_RANGE empty_range{0, 0};
        if (FAILED(upload->Map(0, &empty_range, &mapped)) || !mapped) return;
        auto* dst_rows = static_cast<uint8_t*>(mapped);
        for (uint32_t row = 0; row < h; ++row) {
            std::memcpy(dst_rows + size_t(row) * row_pitch, rgba.data() + size_t(row) * src_pitch, src_pitch);
        }
        upload->Unmap(0, nullptr);
        ComPtr<ID3D12CommandAllocator> alloc;
        ComPtr<ID3D12GraphicsCommandList> cmd;
        if (FAILED(device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&alloc))) ||
            FAILED(device->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, alloc.Get(), nullptr, IID_PPV_ARGS(&cmd)))) {
            return;
        }
        D3D12_TEXTURE_COPY_LOCATION src_loc{};
        src_loc.pResource = upload.Get();
        src_loc.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
        src_loc.PlacedFootprint.Footprint.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
        src_loc.PlacedFootprint.Footprint.Width = w;
        src_loc.PlacedFootprint.Footprint.Height = h;
        src_loc.PlacedFootprint.Footprint.Depth = 1;
        src_loc.PlacedFootprint.Footprint.RowPitch = row_pitch;
        D3D12_TEXTURE_COPY_LOCATION dst_loc{};
        dst_loc.pResource = tex.Get();
        dst_loc.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
        dst_loc.SubresourceIndex = 0;
        cmd->CopyTextureRegion(&dst_loc, 0, 0, 0, &src_loc, nullptr);
        D3D12_RESOURCE_BARRIER barrier{};
        barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
        barrier.Transition = {tex.Get(), D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES,
                              D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE};
        cmd->ResourceBarrier(1, &barrier);
        if (FAILED(cmd->Close())) return;
        ID3D12CommandList* lists[] = {cmd.Get()};
        queue->ExecuteCommandLists(1, lists);
        const UINT64 next_fence = submitted + 1;
        if (FAILED(queue->Signal(fence.Get(), next_fence))) {
            abandoned_resources.push_back(std::move(tex));
            abandoned_resources.push_back(std::move(upload));
            abandoned_resources.push_back(std::move(alloc));
            abandoned_resources.push_back(std::move(cmd));
            gpu_abandoned = true;
            return;
        }
        submitted = next_fence;
        if (!completed(submitted, true)) {
            abandoned_resources.push_back(std::move(tex));
            abandoned_resources.push_back(std::move(upload));
            abandoned_resources.push_back(std::move(alloc));
            abandoned_resources.push_back(std::move(cmd));
            gpu_abandoned = true;
            return;
        }
        D3D12_SHADER_RESOURCE_VIEW_DESC srv_desc{};
        srv_desc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
        srv_desc.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
        srv_desc.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
        srv_desc.Texture2D.MipLevels = 1;
        D3D12_CPU_DESCRIPTOR_HANDLE cpu = srv->GetCPUDescriptorHandleForHeapStart();
        D3D12_GPU_DESCRIPTOR_HANDLE gpu = srv->GetGPUDescriptorHandleForHeapStart();
        cpu.ptr += slot * descriptor_size;
        gpu.ptr += slot * descriptor_size;
        device->CreateShaderResourceView(tex.Get(), &srv_desc, cpu);
        descriptors[slot] = true;
        custom_ui_textures.push_back({resolved_utf8_path, w, h, slot, gpu, std::move(tex), false});
    }
    explicit Renderer(App& app_, HMODULE module_) : a(app_), module(module_) { queues.reserve(16); }
    template<class Fn> bool install(ObservedHook<Fn>& target, uintptr_t address, Fn detour, std::unique_lock<std::mutex>& lock) {
        for (;;) {
            if (a.off || (!a.startup.pending() && !a.startup.ready())) return false;
            if (target.address == address) return true;
            if (!target.installing) break;
            discovery_cv.wait(lock);
        }
        if (target.address) {
            if (same_module_address(target.address, address)) return true;
            const auto first = module_name(target.address), second = module_name(address);
            const auto first_path = module_path(target.address), second_path = module_path(address);
            // A wrapper such as NVIDIA Streamline (sl.interposer.dll, loaded for DLSS) hands out
            // its own factory and swap-chain objects and calls down into dxgi.dll. Keep the hook
            // on the dxgi.dll implementation it calls; if that never sees a Present, discovery
            // times out and switches the overlay off as before.
            HMODULE dxgi_mod = GetModuleHandleW(L"dxgi.dll");
            HMODULE first_mod = module_handle(target.address), second_mod = module_handle(address);
            if (((dxgi_mod && first_mod == dxgi_mod && second_mod != dxgi_mod) ||
                 (_stricmp(first.c_str(), "dxgi.dll") == 0 && _stricmp(second.c_str(), "dxgi.dll") != 0))) {
                if (wrappers_logged.insert(second_path).second) {
                    const auto line = "Overlay: " + second_path + " also implements hooked DXGI methods; keeping " +
                                      first_path + " hooks it calls into (wrapper composition unverified in game)";
                    a.log(line.c_str());
                }
                return !a.off;
            }
            // Name both normalized module paths: the in-game log is the only place that shows which wrapper it was.
            throw std::runtime_error("off: multiple DXGI/DX12 method implementations (" + first_path + " and " + second_path +
                                     "); restart without conflicting wrappers");
        }
        if (_stricmp(module_name(address).c_str(), "D3D12Core.dll") == 0)
            throw std::runtime_error("off: D3D12Core hook target refused; queue observation must remain passive");
        const cdal::hooks::Options owner{"BSX.Overlay", 0}; std::string error;
        target.installing = true;
        lock.unlock();
        bool ok = false;
        try {
            ok = target.hook.install_at(address, detour, owner, &error);
        } catch (...) {
            lock.lock();
            target.installing = false;
            discovery_cv.notify_all();
            throw;
        }
        lock.lock();
        target.installing = false;
        discovery_cv.notify_all();
        if (!ok)
            throw std::runtime_error("off: CDAL overlay hook: " + error);
        target.address = address;
        return !a.off;
    }
    template<class Swap> void retain_creation(Swap* swap, IUnknown* object, HWND hwnd) {
        if (a.off || !swap || !object) return;
        // Copy method addresses while the caller owns the returned interface.
        // Never AddRef the chain or hand a callable chain pointer to the worker.
        // No QI/GetDesc, hooks, renderer lock, GPU work or host callbacks here.
        PendingCreation copy;
        copy.pointer = reinterpret_cast<uintptr_t>(swap); copy.window = hwnd;
        copy.present = method(swap, 8); copy.resize = method(swap, 13);
        if constexpr (std::is_same_v<Swap, IDXGISwapChain1>) copy.present1 = method(swap, 22);
        copy.frame = a.creation.stamp(); copy.object = object;
        ComPtr<IUnknown> displaced;
        std::unique_lock<std::mutex> lock(pending_mutex, std::defer_lock);
        for (int attempt = 0; attempt < 64 && !lock.try_lock(); ++attempt) {
            YieldProcessor();
        }
        if (lock.owns_lock()) {
            const auto retain = [&](PendingCreation& pending) {
                displaced = std::move(pending.object);
                pending = std::move(copy);
                ++creation_epoch;
                if (a.startup.pending()) a.startup.advance(Startup::Step::later_frame);
            };
            for (auto& pending : pending_creations) if (pending.pointer == copy.pointer || (hwnd && pending.window == hwnd)) {
                retain(pending); return;
            }
            for (auto& pending : pending_creations) if (!pending.pointer) {
                retain(pending); return;
            }
            missed_creation = true;
            return;
        }
        missed_creation = true;
    }
    Queue* observe_present(IDXGISwapChain* swap) {
        // Every interface below dies inside this Present call. A stale address
        // from creation is used only for equality, never to acquire an object.
        const auto key = identity(swap);
        ComPtr<IDXGISwapChain> base; ComPtr<IDXGISwapChain1> one;
        swap->QueryInterface(IID_PPV_ARGS(&base)); swap->QueryInterface(IID_PPV_ARGS(&one));
        const auto matches = [&](const Queue& q) {
            return q.chain == key || q.pointer == reinterpret_cast<uintptr_t>(swap) ||
                q.pointer == reinterpret_cast<uintptr_t>(base.Get()) || q.pointer == reinterpret_cast<uintptr_t>(one.Get());
        };
        const auto found = std::find_if(queues.begin(), queues.end(), matches);
        if (!key || found == queues.end()) return nullptr;
        if (!found->chain) {
            found->chain = key;
            if (!witnesses.capture(key, identity(found->queue.Get()))) return nullptr;
        }
        bool any_unbound = false;
        for (const auto& q : queues) if (!q.chain) any_unbound = true;
        has_unbound_queues.store(any_unbound, std::memory_order_release);
        ComPtr<IDXGISwapChain3> three;
        if (SUCCEEDED(swap->QueryInterface(IID_PPV_ARGS(&three)))) {
            std::lock_guard<std::mutex> lock(pending_mutex);
            advanced_methods = {method(three.Get(), 22), method(three.Get(), 39)};
        }
        return &*found;
    }
    void presented(IDXGISwapChain* swap) {
        const auto key = identity(swap);
        witnesses.presented(key);
        if (hooks_ready && a.startup.pending() && witnesses.select(key) && a.startup.complete()) {
            if (a.config.start_open) a.open = true;
            a.log("DX12 discovery complete: exact creation queue and successful game Present witnessed after FRAME; no D3D12Core hooks.");
            a.api.set_status(a.api.self, "on: DX12 creation queue/Present witnessed; waiting for UI");
        }
    }
    void release_input() {
        a.open = false;
        input_events.reset();
        // The pinned shared handler becomes a no-op when the renderer is off.
    }
    bool completed(UINT64 value, bool wait) {
        if (!fence || !value || fence->GetCompletedValue() >= value) return true;
        if (!wait) return false;
        if (FAILED(device->GetDeviceRemovedReason())) return true;
        const ULONGLONG start = GetTickCount64();
        for (;;) {
            if (fence->GetCompletedValue() >= value) return true;
            if (FAILED(device->GetDeviceRemovedReason())) return true;
            const ULONGLONG elapsed = GetTickCount64() - start;
            if (elapsed >= 500) return false;
            ::ResetEvent(event);
            if (fence->GetCompletedValue() >= value) return true;
            if (FAILED(fence->SetEventOnCompletion(value, event))) return false;
            const DWORD wr = WaitForSingleObject(event, static_cast<DWORD>(500 - elapsed));
            if (fence->GetCompletedValue() >= value) return true;
            if (wr != WAIT_OBJECT_0) return false;
        }
    }
    bool idle(bool wait) { return completed(submitted, wait); }
    // Before a frame reuses what the GPU may still read. A long stall (shader compilation, a
    // loading screen) costs overlay frames, not the overlay: wait once, then only poll.
    bool gpu_ready(UINT64 value) {
        if (completed(value, false)) {
            if (gpu_stalled) a.log("Overlay: the GPU caught up; drawing again.");
            gpu_stalled = 0;
            return true;
        }
        const auto now = GetTickCount64();
        if (!gpu_stalled) {
            if (completed(value, true)) return true;
            gpu_stalled = now;
            a.log("Overlay: the GPU is busy; overlay frames are skipped until it catches up.");
        } else if (now - gpu_stalled > 30000) {
            gpu_abandoned = true; draw_ready = false;
            stop("off: overlay GPU work never finished; in-flight resources retained");
        }
        return false;
    }
    // The device or the game window behind the selected chain is gone. Forget that chain; the
    // game's next one is witnessed and selected like the first.
    void lose_chain(const char* why) {
        const auto gone = chain;
        chain = 0; rate = {};
        a.close_solo_requested = true; a.clear_input = true;
        release_input();
        retire_gpu(); // switches the overlay off when it can't release its own work
        witnesses.erase(gone);
        for (auto it = queues.begin(); it != queues.end();) it = it->chain == gone ? queues.erase(it) : std::next(it);
        warned_queue = false;
        if (a.off) return;
        const auto line = std::string("Overlay: ") + why + "; waiting for the game's new swap chain.";
        a.log(line.c_str());
        a.api.set_status(a.api.self, "paused: waiting for the game to restore its graphics");
    }
    bool attach_input() {
        auto* input = static_cast<WindowInputService*>(a.api.get_service(window_input_service));
        win_ready = input && input->struct_size >= offsetof(WindowInputService, snapshot) && input->version == 1 && input->set_filter &&
            input->set_filter(input->context, reinterpret_cast<uintptr_t>(window), input_filter, this);
        return win_ready;
    }
    void release_buffers() {
        draw_ready = false;
        clear_lua_textures();
        if (dx_ready) { Context current(context); shutdown_dx12_and_win32_backends(); }
        buffers.clear(); rtv.Reset(); srv.Reset(); descriptors.fill(false);
        hdr_ui_rt.Reset(); hdr_bg_copy.Reset(); hdr_root_sig.Reset(); hdr_pso.Reset();
        hdr_mode = SwapChainMode::Unsupported;
        hdr_width = 0; hdr_height = 0;
        hdr_ui_rtv = {}; hdr_srv_gpu = {};
    }
    void retire_gpu() {
        // No game chain/back-buffer refs exist here. If the GPU cannot be
        // fenced, preserve only our own upload/command/descriptor allocations;
        // never destroy resources that may still be executing or veto DXGI.
        bool safe = false;
        observe_noexcept([&] { safe = idle(true); });
        if (safe && !gpu_abandoned) {
            bool released = false;
            observe_noexcept([&] { release_buffers(); released = true; });
            if (released) {
                fence.Reset(); queue.Reset(); device.Reset(); submitted = 0; gpu_stalled = 0;
                if (event) { CloseHandle(event); event = nullptr; }
                return;
            }
        }
        ++cleanup_failures; gpu_abandoned = true; draw_ready = false;
        // Set these before logging: even a throwing host must not resume draws.
        a.off = true; a.open = false; a.startup.cancel();
        observe_noexcept([&] { a.log("off: overlay GPU cleanup incomplete; own GPU allocations retained, no chain/buffer refs; native DXGI call still forwarded."); });
    }
    void publish(const PendingCreation& captured, ComPtr<ID3D12CommandQueue> q) {
        std::lock_guard<std::recursive_mutex> lock(a.mutex);
        for (auto it = queues.begin(); it != queues.end();) {
            if (it->pointer == captured.pointer || (captured.window && it->window == captured.window)) {
                if (chain && chain == it->chain) { retire_gpu(); chain = 0; rate = {}; }
                witnesses.erase(it->chain); it = queues.erase(it); ++replacements;
            } else ++it;
        }
        if (a.off || !q) return; // even an unsupported replacement retires the old identity
        if (queues.size() == 16) { stop("off: too many DX12 swap chains (16)"); return; }
        queues.push_back({captured.pointer, 0, captured.window, std::move(q)}); ++creations;
        has_unbound_queues.store(true, std::memory_order_release);
        if (a.config.debug) {
            char line[320]{};
            std::snprintf(line, sizeof line, "Overlay Debug: creation inspected pointer=%p hwnd=%p queue=%p replacements=%llu retained_chain_refs=0 retained_buffer_refs=0",
                reinterpret_cast<void*>(captured.pointer), captured.window, queues.back().queue.Get(), replacements);
            a.log(line);
        }
    }
    void stop(const char* reason) {
        std::lock_guard<std::recursive_mutex> lock(a.mutex);
        a.disable(reason); release_input();
    }
    void trace_create(HRESULT hr, HWND hwnd, void* output_slot) {
        ++creation_calls; if (FAILED(hr)) ++creation_failures; last_create = hr;
        if (!a.config.debug) return;
        char line[288]{};
        std::snprintf(line, sizeof line, "Overlay Debug: create forwarded thread=%lu hwnd=%p out_slot=%p hr=0x%08lX retained_chain_refs=0 retained_buffer_refs=0",
            GetCurrentThreadId(), hwnd, output_slot, static_cast<unsigned long>(hr));
        a.log(line);
    }
    PresentCounter* count_present(IDXGISwapChain* swap, bool outer) {
        if (!a.config.debug) return nullptr;
        const auto key = reinterpret_cast<uintptr_t>(swap);
        for (auto& row : counters) if (row.chain == key || !row.chain) {
            row.chain = key; ++row.presents; if (!outer) ++row.nested; return &row;
        }
        return nullptr; // bounded: no allocation or unbounded log growth
    }
    void diagnostics() {
        if (!a.config.debug) return;
        const auto now = GetTickCount64();
        if (now - diagnostic_time < 1000) return;
        const auto received = input_events.received.load(), forwarded = input_events.forwarded.load();
        const auto frames = a.game_frames.load();
        const auto elapsed_frames = frames - diagnostic_frames;
        const auto* provider = frame_generation_provider([](const wchar_t* name) { return GetModuleHandleW(name) != nullptr; });
        char line[768]{};
        std::snprintf(line, sizeof line,
            "Overlay Debug: interval_ms=%llu framegen_enabled=%s source=%s ffx_request=%s provider_loaded=%ls path=%s game_frames=%llu rate_presents=%llu rate_frames=%llu configure_calls=%llu configure_failed=%llu configure_rejected=%llu input_received=%llu input_forwarded=%llu input_overflows=%llu open=%u off=%u",
            now - diagnostic_time, fg_name(a.framegen.enabled()), a.framegen.source(), fg_name(a.framegen.request()),
            provider ? provider : L"none", a.framegen.path(), elapsed_frames, rate.sample_presents, rate.sample_frames,
            a.framegen.calls.load(), a.framegen.failures.load(), a.framegen.rejected.load(),
            received - input_received, forwarded - input_forwarded, input_events.overflows.load(), unsigned(a.open.load()), unsigned(a.off.load()));
        a.log(line);
        auto* input = static_cast<WindowInputService*>(a.api.get_service(window_input_service));
        WindowInputSnapshot keys;
        if (input && input->version == 1 && input->struct_size >= sizeof(*input) && input->snapshot && input->snapshot(input->context, &keys)) {
            std::snprintf(line, sizeof line,
                "Overlay Debug input: swap_hwnd=%p attached=%p requested=%p pending=%p foreground=%p focus=%p foreground_focus=%p window_thread=%u foreground_thread=%u focused=%u raw_keyboard_target=%p raw_keyboard_flags=0x%X registrations=%u registration_error=%u",
                window ? window : (queues.empty() ? nullptr : queues.front().window), reinterpret_cast<void*>(keys.attached), reinterpret_cast<void*>(keys.requested), reinterpret_cast<void*>(keys.pending),
                reinterpret_cast<void*>(keys.foreground), reinterpret_cast<void*>(keys.focus), reinterpret_cast<void*>(keys.foreground_focus),
                keys.window_thread, keys.foreground_thread, keys.focused, reinterpret_cast<void*>(keys.keyboard_target), keys.keyboard_flags, keys.registration_count, keys.registration_error);
            a.log(line);
            std::snprintf(line, sizeof line,
                "Overlay Debug keys: messages=%llu keys_before_focus=%llu keys_to_observer=%llu keys_focus_dropped=%llu raw_messages=%llu raw_keyboard=%llu focus_changes=%llu consumed=%llu last_message=0x%X last_key=%u last_modifiers=%u KEY_delivered=%llu resets=%llu toggle_matches=%llu toggle_ignored=%llu",
                keys.messages, keys.keys_before, keys.keys_forwarded, keys.keys_focus_dropped, keys.raw, keys.raw_keyboard, keys.focus_changes, keys.consumed,
                keys.last_message, keys.last_key, keys.last_modifiers, a.key_events.load(), a.key_resets.load(), a.toggle_matches.load(), a.toggle_ignored.load());
            a.log(line);
        } else a.log("Overlay Debug input: shared window snapshot unavailable; matching updated BSX loader needed.");
        std::snprintf(line, sizeof line,
            "Overlay Debug lifetime: selected_identity=%p creation_calls=%llu creation_failed=%llu create_hr=0x%08lX inspected=%llu replacements=%llu resize_calls=%llu resize_hr=0x%08lX cleanup_failures=%llu owned_queues=%zu gpu_abandoned=%u retained_chain_refs=0 retained_buffer_refs=0",
            reinterpret_cast<void*>(chain), creation_calls.load(), creation_failures.load(), static_cast<unsigned long>(last_create.load()), creations, replacements,
            resize_calls, static_cast<unsigned long>(last_resize), cleanup_failures, queues.size(), unsigned(gpu_abandoned));
        a.log(line);
        for (auto& row : counters) if (row.chain) {
            std::snprintf(line, sizeof line,
                "Overlay Debug: swap=%p presents=%llu nested=%llu accepted=%llu presents_per_FRAME=%.3f drawn=%llu back_buffer=%d gpu_waits=%llu",
                reinterpret_cast<void*>(row.chain), row.presents, row.nested, row.accepted,
                elapsed_frames ? double(row.accepted) / double(elapsed_frames) : 0.0,
                row.drawn, row.back_buffer, row.waits);
            a.log(line); row.presents = row.nested = row.drawn = row.waits = row.accepted = 0;
        }
        input_received = received; input_forwarded = forwarded; diagnostic_time = now; diagnostic_frames = frames;
    }
    bool initialize(IDXGISwapChain3* swap) {
        if (!chain) {
            DXGI_SWAP_CHAIN_DESC desc{};
            if (FAILED(swap->GetDesc(&desc)) || !desc.OutputWindow || !IsWindowVisible(desc.OutputWindow)) return false;
            DWORD process = 0; GetWindowThreadProcessId(desc.OutputWindow, &process);
            RECT rect{}; GetClientRect(desc.OutputWindow, &rect);
            if (process != GetCurrentProcessId() || rect.right < 320 || rect.bottom < 240) return false;
            const auto key = identity(swap);
            const auto witnessed_queue = witnesses.select(key);
            const auto found = std::find_if(queues.begin(), queues.end(), [&](const auto& q) { return q.chain == key && identity(q.queue.Get()) == witnessed_queue; });
            if (found == queues.end()) {
                if (!warned_queue) { a.log("DX12 overlay waiting: exact swap-chain creation queue and successful Present must be witnessed; no queue guessing."); warned_queue = true; }
                return false;
            }
            if (context && (window != desc.OutputWindow || !win_ready)) {
                // The game made a new window. Its input arrives once the old one is gone.
                const HWND before = window;
                window = desc.OutputWindow;
                if (!attach_input()) {
                    window = before;
                    if (waiting_window != desc.OutputWindow) {
                        waiting_window = desc.OutputWindow;
                        a.log("Overlay: the game draws to a new window; waiting until its input can be followed.");
                    }
                    return false;
                }
                waiting_window = nullptr;
                Context current(context);
                if (ImGui::GetIO().BackendPlatformUserData) ImGui_ImplWin32_Shutdown(); // it holds the old window
                a.log("Overlay: now on the game's new window.");
            }
            chain = key;
            queue = found->queue;
            if (queue->GetDesc().NodeMask > 1) throw std::runtime_error("linked-adapter overlay queues are not supported");
            check(swap->GetDevice(IID_PPV_ARGS(&device)), "DX12 swap-chain device unavailable");
            ComPtr<ID3D12Device> queue_device; check(queue->GetDevice(IID_PPV_ARGS(&queue_device)), "DX12 queue device unavailable");
            if (identity(device.Get()) != identity(queue_device.Get())) throw std::runtime_error("DX12 queue/device mismatch");
            window = desc.OutputWindow;
            check(device->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&fence)), "DX12 fence creation failed");
            event = CreateEventW(nullptr, FALSE, FALSE, nullptr);
            if (!event) throw std::runtime_error("DX12 fence event creation failed");
            if (!context) {
            context = ImGui::CreateContext();
            if (!context) throw std::runtime_error("ImGui context creation failed");
            Context current(context);
            auto& io = ImGui::GetIO(); io.IniFilename = nullptr; io.LogFilename = nullptr;
            io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
            // Cursor motion comes from copied raw deltas while open. Do not
            // warp, unclip or alter the game's ShowCursor counter.
            io.ConfigFlags |= ImGuiConfigFlags_NoMouseCursorChange;
            draw_fonts.fill(nullptr);
            const float init_scale = resolve_ui_scale(a.config.ui_scale_pct, get_window_dpi_safe(window), static_cast<float>(rect.bottom));
            a.current_ui_scale = init_scale;
            loaded_theme = a.config.theme;
            loaded_ui_scale = init_scale;
            loaded_overlay_alpha = std::clamp(a.config.overlay_alpha, 50, 100);
            apply_bsx_style(ImGui::GetStyle(), loaded_theme, loaded_ui_scale, static_cast<float>(loaded_overlay_alpha) / 100.0f);
            if (!ensure_win32_backend()) throw std::runtime_error("ImGui Win32 initialization failed");
            if (!attach_input())
                throw std::runtime_error("overlay shared window input unavailable or window mismatch");
            }
        }
        if (chain != identity(swap)) return false;
        check(device->GetDeviceRemovedReason(), "DX12 device removed before overlay initialization");
        if (dx_ready) return true;
        DXGI_SWAP_CHAIN_DESC desc{}; check(swap->GetDesc(&desc), "DX12 swap-chain description failed");
        if (desc.BufferCount < 2 || desc.BufferCount > 16 || desc.SampleDesc.Count != 1)
            throw std::runtime_error("unsupported DX12 buffer count or multisampling");
        DXGI_OUTPUT_DESC1 out_desc{};
        bool has_cs = false;
        {
            ComPtr<IDXGIOutput> output;
            ComPtr<IDXGIOutput6> output6;
            if (SUCCEEDED(swap->GetContainingOutput(&output)) && output &&
                SUCCEEDED(output.As(&output6)) && SUCCEEDED(output6->GetDesc1(&out_desc))) {
                has_cs = true;
            }
        }
        const SwapChainMode detected_mode = classify_swap_chain_mode(desc.BufferDesc.Format, out_desc.ColorSpace, has_cs);
        if (detected_mode == SwapChainMode::Unsupported)
            throw std::runtime_error("unsupported DX12 swap-chain format or color space for overlay");
        if (detected_mode != SwapChainMode::Sdr8Direct && (desc.BufferDesc.Width == 0 || desc.BufferDesc.Height == 0))
            throw std::runtime_error("DX12 swap-chain dimensions unavailable for HDR overlay");
        hdr_mode = detected_mode;
        hdr_width = desc.BufferDesc.Width;
        hdr_height = desc.BufferDesc.Height;
        D3D12_DESCRIPTOR_HEAP_DESC heap{}; heap.Type = D3D12_DESCRIPTOR_HEAP_TYPE_RTV;
        heap.NumDescriptors = (hdr_mode == SwapChainMode::Sdr8Direct) ? desc.BufferCount : (desc.BufferCount + 1);
        check(device->CreateDescriptorHeap(&heap, IID_PPV_ARGS(&rtv)), "DX12 RTV heap failed");
        heap.Type = D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV; heap.NumDescriptors = 64; heap.Flags = D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE;
        check(device->CreateDescriptorHeap(&heap, IID_PPV_ARGS(&srv)), "DX12 SRV heap failed");
        descriptor_size = device->GetDescriptorHandleIncrementSize(heap.Type);
        const UINT rtv_inc = device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_RTV);
        buffers.resize(desc.BufferCount);
        if (!submissions.reset(desc.BufferCount)) throw std::runtime_error("unsupported DX12 submission ring");
        auto handle = rtv->GetCPUDescriptorHandleForHeapStart();
        for (UINT i = 0; i < desc.BufferCount; ++i) {
            auto& b = buffers[i];
            check(device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&b.allocator)), "DX12 command allocator failed");
            check(device->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, b.allocator.Get(), nullptr, IID_PPV_ARGS(&b.commands)), "DX12 command list failed");
            check(b.commands->Close(), "DX12 initial command list close failed");
            b.rtv = handle;
            handle.ptr += rtv_inc;
        }
        if (hdr_mode != SwapChainMode::Sdr8Direct) {
            hdr_ui_rtv = handle;
            descriptors[62] = true;
            descriptors[63] = true;

            D3D12_HEAP_PROPERTIES default_heap{};
            default_heap.Type = D3D12_HEAP_TYPE_DEFAULT;
            D3D12_RESOURCE_DESC rt_desc{};
            rt_desc.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
            rt_desc.Width = hdr_width;
            rt_desc.Height = hdr_height;
            rt_desc.DepthOrArraySize = 1;
            rt_desc.MipLevels = 1;
            rt_desc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
            rt_desc.SampleDesc.Count = 1;
            rt_desc.Layout = D3D12_TEXTURE_LAYOUT_UNKNOWN;
            rt_desc.Flags = D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET;
            D3D12_CLEAR_VALUE clear_val{};
            clear_val.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
            check(device->CreateCommittedResource(
                &default_heap, D3D12_HEAP_FLAG_NONE, &rt_desc, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE,
                &clear_val, IID_PPV_ARGS(&hdr_ui_rt)), "DX12 HDR UI render target failed");
            device->CreateRenderTargetView(hdr_ui_rt.Get(), nullptr, hdr_ui_rtv);

            if (hdr_mode == SwapChainMode::Hdr10PqComposite) {
                D3D12_RESOURCE_DESC bg_desc = rt_desc;
                bg_desc.Format = desc.BufferDesc.Format;
                bg_desc.Flags = D3D12_RESOURCE_FLAG_NONE;
                check(device->CreateCommittedResource(
                    &default_heap, D3D12_HEAP_FLAG_NONE, &bg_desc, D3D12_RESOURCE_STATE_COPY_DEST,
                    nullptr, IID_PPV_ARGS(&hdr_bg_copy)), "DX12 HDR background copy texture failed");
            }

            const D3D12_CPU_DESCRIPTOR_HANDLE srv_start = srv->GetCPUDescriptorHandleForHeapStart();
            D3D12_CPU_DESCRIPTOR_HANDLE srv_ui_cpu{srv_start.ptr + size_t{62} * descriptor_size};
            D3D12_CPU_DESCRIPTOR_HANDLE srv_bg_cpu{srv_start.ptr + size_t{63} * descriptor_size};
            hdr_srv_gpu = D3D12_GPU_DESCRIPTOR_HANDLE{srv->GetGPUDescriptorHandleForHeapStart().ptr + size_t{62} * descriptor_size};

            D3D12_SHADER_RESOURCE_VIEW_DESC srv_desc{};
            srv_desc.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
            srv_desc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
            srv_desc.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
            srv_desc.Texture2D.MipLevels = 1;
            device->CreateShaderResourceView(hdr_ui_rt.Get(), &srv_desc, srv_ui_cpu);
            if (hdr_bg_copy) {
                srv_desc.Format = desc.BufferDesc.Format;
                device->CreateShaderResourceView(hdr_bg_copy.Get(), &srv_desc, srv_bg_cpu);
            } else {
                device->CreateShaderResourceView(hdr_ui_rt.Get(), &srv_desc, srv_bg_cpu);
            }

            ComPtr<ID3DBlob> vs, ps;
            std::string shader_err;
            if (!compile_hdr_composite_shaders(vs, ps, shader_err))
                throw std::runtime_error(shader_err);

            D3D12_DESCRIPTOR_RANGE srv_range{};
            srv_range.RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
            srv_range.NumDescriptors = 2;
            srv_range.BaseShaderRegister = 0;
            srv_range.OffsetInDescriptorsFromTableStart = D3D12_DESCRIPTOR_RANGE_OFFSET_APPEND;

            D3D12_ROOT_PARAMETER root_params[2]{};
            root_params[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
            root_params[0].Constants.ShaderRegister = 0;
            root_params[0].Constants.Num32BitValues = 4;
            root_params[0].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
            root_params[1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
            root_params[1].DescriptorTable.NumDescriptorRanges = 1;
            root_params[1].DescriptorTable.pDescriptorRanges = &srv_range;
            root_params[1].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;

            D3D12_STATIC_SAMPLER_DESC sampler{};
            sampler.Filter = D3D12_FILTER_MIN_MAG_MIP_LINEAR;
            sampler.AddressU = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
            sampler.AddressV = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
            sampler.AddressW = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
            sampler.ComparisonFunc = D3D12_COMPARISON_FUNC_ALWAYS;
            sampler.MaxLOD = D3D12_FLOAT32_MAX;
            sampler.ShaderRegister = 0;
            sampler.ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;

            D3D12_ROOT_SIGNATURE_DESC rs_desc{};
            rs_desc.NumParameters = 2;
            rs_desc.pParameters = root_params;
            rs_desc.NumStaticSamplers = 1;
            rs_desc.pStaticSamplers = &sampler;
            rs_desc.Flags = D3D12_ROOT_SIGNATURE_FLAG_DENY_HULL_SHADER_ROOT_ACCESS |
                            D3D12_ROOT_SIGNATURE_FLAG_DENY_DOMAIN_SHADER_ROOT_ACCESS |
                            D3D12_ROOT_SIGNATURE_FLAG_DENY_GEOMETRY_SHADER_ROOT_ACCESS;

            ComPtr<ID3DBlob> rs_blob, rs_err;
            check(D3D12SerializeRootSignature(&rs_desc, D3D_ROOT_SIGNATURE_VERSION_1, &rs_blob, &rs_err),
                  "DX12 HDR composite root signature serialization failed");
            check(device->CreateRootSignature(0, rs_blob->GetBufferPointer(), rs_blob->GetBufferSize(),
                                            IID_PPV_ARGS(&hdr_root_sig)),
                  "DX12 HDR composite root signature creation failed");

            D3D12_GRAPHICS_PIPELINE_STATE_DESC pso_desc{};
            pso_desc.pRootSignature = hdr_root_sig.Get();
            pso_desc.VS = {vs->GetBufferPointer(), vs->GetBufferSize()};
            pso_desc.PS = {ps->GetBufferPointer(), ps->GetBufferSize()};
            pso_desc.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID;
            pso_desc.RasterizerState.CullMode = D3D12_CULL_MODE_NONE;
            pso_desc.RasterizerState.DepthClipEnable = FALSE;
            auto& rt_blend = pso_desc.BlendState.RenderTarget[0];
            rt_blend.RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_ALL;
            if (hdr_mode != SwapChainMode::Hdr10PqComposite) {
                rt_blend.BlendEnable = TRUE;
                rt_blend.SrcBlend = D3D12_BLEND_ONE;
                rt_blend.DestBlend = D3D12_BLEND_INV_SRC_ALPHA;
                rt_blend.BlendOp = D3D12_BLEND_OP_ADD;
                rt_blend.SrcBlendAlpha = D3D12_BLEND_ONE;
                rt_blend.DestBlendAlpha = D3D12_BLEND_INV_SRC_ALPHA;
                rt_blend.BlendOpAlpha = D3D12_BLEND_OP_ADD;
            }
            pso_desc.SampleMask = UINT_MAX;
            pso_desc.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
            pso_desc.NumRenderTargets = 1;
            pso_desc.RTVFormats[0] = desc.BufferDesc.Format;
            pso_desc.SampleDesc.Count = 1;
            check(device->CreateGraphicsPipelineState(&pso_desc, IID_PPV_ARGS(&hdr_pso)),
                  "DX12 HDR composite pipeline state failed");
        }
        Context current(context);
        // After a swap-chain resize, release_font_atlas_cpu_buffers() freed CPU font buffers after the
        // prior upload; rebuild the atlas if needed before creating new DX12 device objects.
        auto& io = ImGui::GetIO();
        const FontProfile wanted_profile = font_profile_for_locale(a.locale.display_index);
        const float wanted_scale = clamp_ui_scale(a.current_ui_scale);
        const int wanted_px = ui_font_pixel_size(wanted_scale);
        const uint64_t wanted_cfont_gen = a.custom_ui.font_generation();
        if (!font_atlas_ready || loaded_font_profile != wanted_profile ||
            loaded_font_px != wanted_px || loaded_custom_font_gen != wanted_cfont_gen) {
            const auto cfonts = a.custom_ui.collect_custom_fonts();
            build_overlay_font_atlas(io.Fonts, wanted_profile, a.api.plugin_dir_utf8, draw_fonts, font_cjk_ranges,
                                     wanted_scale, &cfonts, &custom_fonts);
            io.FontDefault = draw_fonts[0];
            loaded_font_profile = wanted_profile;
            loaded_font_px = wanted_px;
            loaded_custom_font_gen = wanted_cfont_gen;
            font_atlas_ready = true;
        }
        if (!ensure_win32_backend()) throw std::runtime_error("ImGui Win32 initialization failed");
        init_rtv_format = (hdr_mode == SwapChainMode::Sdr8Direct) ? desc.BufferDesc.Format : DXGI_FORMAT_R8G8B8A8_UNORM;
        ImGui_ImplDX12_InitInfo info = make_dx12_init_info(static_cast<int>(desc.BufferCount), init_rtv_format);
        if (!ImGui_ImplDX12_Init(&info)) throw std::runtime_error("ImGui DX12 initialization failed");
        dx_ready = true;
        bool created = false;
        try {
            created = ImGui_ImplDX12_CreateDeviceObjects();
        } catch (...) {
            gpu_abandoned = true;
            throw;
        }
        if (!created) {
            gpu_abandoned = true;
            throw std::runtime_error("ImGui DX12 device objects failed");
        }
        release_font_atlas_cpu_buffers(io.Fonts, font_cjk_ranges);
        font_atlas_ready = false;
        ever_initialized = true;
        if (hdr_mode == SwapChainMode::Sdr8Direct) {
            a.api.set_status(a.api.self, "on: DX12 status window; toggle with configured key");
        } else {
            char status_msg[128]{};
            std::snprintf(status_msg, sizeof status_msg,
                          "on: DX12 status window (%s, %d nits); toggle with configured key",
                          swap_chain_mode_name(hdr_mode), a.config.hdr_paper_white_nits);
            a.api.set_status(a.api.self, status_msg);
            char log_msg[160]{};
            std::snprintf(log_msg, sizeof log_msg,
                          "Overlay DX12 swap-chain mode=%s format=%u colorspace=%u size=%ux%u paper_white_nits=%d",
                          swap_chain_mode_name(hdr_mode),
                          static_cast<unsigned>(desc.BufferDesc.Format),
                          has_cs ? static_cast<unsigned>(out_desc.ColorSpace) : 0u,
                          hdr_width, hdr_height, a.config.hdr_paper_white_nits);
            a.log(log_msg);
        }
        return true;
    }
    static bool draws_equal(const std::vector<bsx_lua_draw_primitive_v4>& lhs,
                            const std::vector<bsx_lua_draw_primitive_v4>& rhs) noexcept {
        if (lhs.size() != rhs.size()) return false;
        for (size_t i = 0; i < lhs.size(); ++i) {
            const auto& x = lhs[i];
            const auto& y = rhs[i];
            if (x.kind != y.kind || x.color != y.color || x.filled != y.filled ||
                x.font_id != y.font_id || x.text_style != y.text_style ||
                x.x1 != y.x1 || x.y1 != y.y1 || x.x2 != y.x2 || x.y2 != y.y2 ||
                x.x3 != y.x3 || x.y3 != y.y3 || x.radius != y.radius ||
                x.thickness != y.thickness || x.font_scale != y.font_scale ||
                x.texture_id != y.texture_id) {
                return false;
            }
            if (x.text[0] != y.text[0] ||
                (x.text[0] != '\0' && std::strncmp(x.text, y.text, sizeof(x.text)) != 0)) {
                return false;
            }
            if (x.owner[0] != y.owner[0] ||
                (x.owner[0] != '\0' && std::strncmp(x.owner, y.owner, sizeof(x.owner)) != 0)) {
                return false;
            }
        }
        return true;
    }
    void render(IDXGISwapChain* swap, UINT flags, bool outer) {
        std::lock_guard<std::recursive_mutex> lock(a.mutex);
        auto* counter = count_present(swap, outer);
        diagnostics();
        if (window_lost.exchange(false) && !a.off && chain) lose_chain("the game window closed");
        if (missed_creation || creation_epoch != inspected_epoch) return; // replacement unknown or inspection pending
        if (outer && !a.off && (!hooks_ready.load(std::memory_order_acquire) || has_unbound_queues.load(std::memory_order_acquire))) {
            observe_present(swap);
        }
        if (!outer || a.off || !a.startup.ready() || resizing || (flags & DXGI_PRESENT_TEST)) return;
        const bool fresh_draws_active = (chain || ever_initialized) && has_active_draws(a.api);
        if (fresh_draws_active) a.has_draws.store(true, std::memory_order_relaxed);
        const bool overlay_active = a.open.load() || a.has_hud.load() || a.custom_ui.has_visible_surface() ||
            a.has_skin_hud.load(std::memory_order_relaxed) ||
            ((chain || ever_initialized) && (a.has_toasts.load() || a.has_draws.load() || fresh_draws_active));
        if (!chain && !overlay_active) return; // discovery never creates overlay GPU objects; wait for F10 or HUD
        ComPtr<IDXGISwapChain3> live;
        if (FAILED(swap->QueryInterface(IID_PPV_ARGS(&live))) || !initialize(live.Get())) return;
        if (FAILED(device->GetDeviceRemovedReason())) { lose_chain("DX12 device removed"); return; }
        if (!rebuild_fonts_if_needed()) return;
        // Refresh script foreground primitives at Present time when the menu is not
        // taking interactive input. BSX.Overlay (BSX_PLUGIN_EARLY) subscribes to FRAME
        // before BSX.Lua and App::frame() skips under try_to_lock contention; rebuilding
        // here removes both the 1-frame subscriber lag and dropped nameplate frames.
        if (dx_ready && !resizing && !a.off && !a.is_interactive()) {
            snapshot_draws_into(a.api, present_draws);
            const bool has_fresh = !present_draws.empty();
            a.has_draws.store(has_fresh, std::memory_order_relaxed);
            const bool draws_changed = !draws_equal(a.model.draws, present_draws);
            if (draws_changed || (!draw_ready && (overlay_active || has_fresh))) {
                a.model.draws.swap(present_draws);
                build_ui(true);
            }
        }
        if (!pending_texture_uploads.empty()) {
            const auto to_upload = std::move(pending_texture_uploads);
            pending_texture_uploads.clear();
            for (uint64_t tid : to_upload) {
                (void)ensure_lua_texture(tid);
                if (gpu_abandoned) {
                    stop("off: overlay texture upload fence timeout; in-flight resources retained");
                    return;
                }
            }
        }
        if (!pending_custom_texture_uploads.empty()) {
            const auto to_upload = std::move(pending_custom_texture_uploads);
            pending_custom_texture_uploads.clear();
            for (const auto& p : to_upload) {
                upload_custom_texture(p);
                if (gpu_abandoned) {
                    stop("off: overlay custom texture upload fence timeout; in-flight resources retained");
                    return;
                }
            }
        }
        sync_lua_textures();
        const bool still_active = a.open.load() || a.has_hud.load() || a.has_toasts.load() ||
                                  a.has_draws.load() || a.custom_ui.has_visible_surface() ||
                                  a.has_skin_hud.load(std::memory_order_relaxed);
        if (!draw_ready || !still_active) return;
        if (flags & DXGI_PRESENT_DO_NOT_WAIT) { stop("off: nonblocking Present cannot guarantee continuous overlay submission"); return; }
        Context current(context);
        const auto* data = ImGui::GetDrawData();
        if (!data || data->DisplaySize.x <= 0 || data->DisplaySize.y <= 0) return;
        const auto index = live->GetCurrentBackBufferIndex();
        if (index >= buffers.size()) throw std::runtime_error("DX12 back-buffer index out of range");
        if (counter) counter->back_buffer = static_cast<int>(index);
        auto& b = buffers[index];
        auto& slot = buffers[submissions.slot()];
        // Wait for both the submission allocator slot and the back-buffer RTV before reuse.
        const UINT64 required_fence = (std::max)(submissions.required(), b.last_fence);
        if (counter && !completed(required_fence, false)) ++counter->waits;
        if (!gpu_ready(required_fence)) return;
        // Borrow just this buffer. The game owns its lifetime after Present;
        // D3D12 command lists and descriptors do not AddRef resources.
        with_back_buffer(live.Get(), index, [&](ID3D12Resource* resource) {
        device->CreateRenderTargetView(resource, nullptr, b.rtv);
        auto* commands = slot.commands.Get();
        check(slot.allocator->Reset(), "DX12 allocator reset failed");
        check(commands->Reset(slot.allocator.Get(), nullptr), "DX12 command list reset failed");
        ID3D12DescriptorHeap* heaps[] = {srv.Get()};
        if (hdr_mode == SwapChainMode::Sdr8Direct) {
            D3D12_RESOURCE_BARRIER barrier{}; barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
            barrier.Transition.pResource = resource; barrier.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
            barrier.Transition.StateBefore = D3D12_RESOURCE_STATE_PRESENT; barrier.Transition.StateAfter = D3D12_RESOURCE_STATE_RENDER_TARGET;
            commands->ResourceBarrier(1, &barrier); commands->OMSetRenderTargets(1, &b.rtv, FALSE, nullptr);
            commands->SetDescriptorHeaps(1, heaps);
            ImGui_ImplDX12_RenderDrawData(ImGui::GetDrawData(), commands);
            std::swap(barrier.Transition.StateBefore, barrier.Transition.StateAfter); commands->ResourceBarrier(1, &barrier);
        } else {
            auto transition = [](ID3D12GraphicsCommandList* cmd, ID3D12Resource* res,
                                 D3D12_RESOURCE_STATES before, D3D12_RESOURCE_STATES after) {
                D3D12_RESOURCE_BARRIER b{};
                b.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
                b.Transition.pResource = res;
                b.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
                b.Transition.StateBefore = before;
                b.Transition.StateAfter = after;
                cmd->ResourceBarrier(1, &b);
            };
            transition(commands, hdr_ui_rt.Get(), D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, D3D12_RESOURCE_STATE_RENDER_TARGET);
            const float clear_rgba[4]{0.0f, 0.0f, 0.0f, 0.0f};
            commands->ClearRenderTargetView(hdr_ui_rtv, clear_rgba, 0, nullptr);
            commands->OMSetRenderTargets(1, &hdr_ui_rtv, FALSE, nullptr);
            commands->SetDescriptorHeaps(1, heaps);
            ImGui_ImplDX12_RenderDrawData(ImGui::GetDrawData(), commands);
            transition(commands, hdr_ui_rt.Get(), D3D12_RESOURCE_STATE_RENDER_TARGET, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);

            if (hdr_mode == SwapChainMode::Hdr10PqComposite) {
                transition(commands, resource, D3D12_RESOURCE_STATE_PRESENT, D3D12_RESOURCE_STATE_COPY_SOURCE);
                commands->CopyResource(hdr_bg_copy.Get(), resource);
                D3D12_RESOURCE_BARRIER post_copy[2]{};
                post_copy[0].Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
                post_copy[0].Transition = {hdr_bg_copy.Get(), D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES,
                                           D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE};
                post_copy[1].Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
                post_copy[1].Transition = {resource, D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES,
                                           D3D12_RESOURCE_STATE_COPY_SOURCE, D3D12_RESOURCE_STATE_RENDER_TARGET};
                commands->ResourceBarrier(2, post_copy);
            } else {
                transition(commands, resource, D3D12_RESOURCE_STATE_PRESENT, D3D12_RESOURCE_STATE_RENDER_TARGET);
            }

            D3D12_VIEWPORT vp{0.0f, 0.0f, static_cast<float>(hdr_width), static_cast<float>(hdr_height), 0.0f, 1.0f};
            D3D12_RECT scissor{0, 0, static_cast<LONG>(hdr_width), static_cast<LONG>(hdr_height)};
            commands->RSSetViewports(1, &vp);
            commands->RSSetScissorRects(1, &scissor);
            commands->OMSetRenderTargets(1, &b.rtv, FALSE, nullptr);
            commands->SetPipelineState(hdr_pso.Get());
            commands->SetGraphicsRootSignature(hdr_root_sig.Get());
            commands->SetDescriptorHeaps(1, heaps);
            struct HdrCompositeConstants {
                float paper_white_nits;
                uint32_t mode;
                float pad[2];
            } params{static_cast<float>(a.config.hdr_paper_white_nits), static_cast<uint32_t>(hdr_mode), {0.0f, 0.0f}};
            commands->SetGraphicsRoot32BitConstants(0, 4, &params, 0);
            commands->SetGraphicsRootDescriptorTable(1, hdr_srv_gpu);
            commands->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
            commands->DrawInstanced(3, 1, 0, 0);

            transition(commands, resource, D3D12_RESOURCE_STATE_RENDER_TARGET, D3D12_RESOURCE_STATE_PRESENT);
            if (hdr_mode == SwapChainMode::Hdr10PqComposite) {
                transition(commands, hdr_bg_copy.Get(), D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, D3D12_RESOURCE_STATE_COPY_DEST);
            }
        }
        check(commands->Close(), "DX12 overlay command list close failed");
        ID3D12CommandList* lists[] = {commands}; queue->ExecuteCommandLists(1, lists);
        const UINT64 next_fence = submitted + 1;
        check(queue->Signal(fence.Get(), next_fence), "DX12 overlay fence signal failed");
        submitted = next_fence;
        b.last_fence = submitted;
        submissions.submitted(submitted);
        if (counter) ++counter->drawn;
        });
    }
    void build_ui(bool from_present = false) {
        if (!dx_ready || resizing || a.off) return;
        Context current(context);
        RECT rect{}; GetClientRect(window, &rect);
        const float vw = static_cast<float>((std::max)(rect.right, LONG(0)));
        const float vh = static_cast<float>((std::max)(rect.bottom, LONG(0)));
        if (rect.right > 64 && rect.bottom > 64) {
            set_draw_viewport(a.api, vw, vh);
        }
        const auto viewport_dpi = get_window_dpi_safe(window);
        a.observe_viewport(rect.right, rect.bottom, viewport_dpi);
        const float ui_scale = resolve_ui_scale(a.config.ui_scale_pct, viewport_dpi, vh);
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
        const float seconds = ui_time == std::chrono::steady_clock::time_point{} ? 1.0f / 60 : std::chrono::duration<float>(now - ui_time).count();
        ui_time = now;
        ImGui_ImplDX12_NewFrame();
        if (a.close_solo_requested.exchange(false, std::memory_order_acq_rel)) {
            a.open_solo_owners.clear();
            a.sync_surface_flags();
        }
        const bool menu_open = a.open.load();
        const bool menu_play = menu_open && a.play_through.load(std::memory_order_relaxed);
        const bool menu_interactive = !from_present && menu_open && !menu_play;
        const bool solo_hide_main = menu_open && a.has_solo_hud.load(std::memory_order_relaxed) &&
                                    !a.solo_show_main.load(std::memory_order_relaxed);
        const bool show_main_window = menu_open && !solo_hide_main;
        const bool any_interactive = !from_present && a.is_interactive();
        const bool want_hud = menu_open ? a.has_hud.load() : a.has_pinned_hud.load();
        const bool want_toasts = a.has_toasts.load();
        const bool want_draws = a.has_draws.load();
        const bool want_solo_bar = solo_hide_main && menu_interactive;
        const bool want_custom = a.custom_ui.has_visible_surface();
        const bool want_skin_hud = a.has_skin_hud.load(std::memory_order_relaxed);
        if (rect.right > 64 && rect.bottom > 64) {
            a.last_viewport_w = float(rect.right);
            a.last_viewport_h = float(rect.bottom);
        }
        if (from_present) {
            auto& io = ImGui::GetIO();
            io.DisplaySize = ImVec2((std::max)(float(rect.right), 0.0f), (std::max)(float(rect.bottom), 0.0f));
            io.DeltaTime = std::isfinite(seconds) && seconds > 1e-5f ? (std::min)(seconds, 0.25f) : 1.0f / 60.0f;
            io.MouseDrawCursor = false;
        } else {
            if (a.clear_input.exchange(false)) input_events.reset();
            // Query OS cursor visibility read-only so no second arrow is drawn
            // when the game or desktop already displays the Windows cursor.
            CURSORINFO ci{sizeof ci};
            const bool os_cursor_visible = GetCursorInfo(&ci) && (ci.flags & CURSOR_SHOWING) != 0 && ci.hCursor != nullptr;
            POINT pt{};
            const bool has_os_pos = GetCursorPos(&pt) && ScreenToClient(window, &pt);
            if (!any_interactive) {
                a.capturing_hotkey = false;
                a.capture_is_overlay_toggle = false;
                a.capture_mod_hotkey_owner.clear();
            }
            input_events.frame(ImGui::GetIO(), float(rect.right), float(rect.bottom), seconds, any_interactive,
                               os_cursor_visible, has_os_pos, float(pt.x), float(pt.y));
        }
        ImGui::NewFrame();
        forward_nested_wheel();
        if (show_main_window || want_solo_bar || want_hud || want_toasts || want_draws || want_custom || want_skin_hud) {
            tls_dx12_skin_env.skins_dir = a.ui_skins.skins_dir();
            tls_dx12_skin_env.ui_scale = ui_scale;
            tls_dx12_skin_env.menu_open = menu_open;
            tls_dx12_skin_env.user = this;
            tls_dx12_skin_env.resolve_font = [](void* u, const char* key) {
                return static_cast<Renderer*>(u)->resolve_custom_font(key);
            };
            tls_dx12_skin_env.resolve_texture = [](void* u, const char* path) -> CustomUiTextureRef {
                return static_cast<Renderer*>(u)->find_or_queue_custom_texture(path);
            };
            if (want_skin_hud) {
                draw_all_skin_hud_decorations(ImGui::GetBackgroundDrawList(), a.ui_skins, tls_dx12_skin_env,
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
                [](float width) { ImGui::SetNextItemWidth(width); },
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
                [](const char* label, char* buf, size_t cap, float height) {
                    const auto s = shape_imgui_label(label);
                    fit_labeled_item_width(s.c_str());
                    return ImGui::InputTextMultiline(s.c_str(), buf, cap, ImVec2(0.0f, height), 0, nullptr, nullptr);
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
                [](float width) { ImGui::Indent(width); },
                [](float width) { ImGui::Unindent(width); },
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
                    const float rad = skin->style.radius.value_or(0.0f) * tls_dx12_skin_env.ui_scale;
                    draw_skin_backdrop(dl, *skin, tls_dx12_skin_env, p0, p1, rad);
                },
                [](const UiSkin* skin) -> bool {
                    if (!skin) return false;
                    return draw_skin_header_image(*skin, tls_dx12_skin_env, ImGui::GetContentRegionAvail().x);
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
                    draw_skin_decorations(dl, *skin, layer, tls_dx12_skin_env, p0, p1);
                },
                draw_player_header};
            install_player_controls(ui);
            ui.title_font = draw_fonts[BSX_LUA_FONT_CLEAN];
            page_host.attach(ui, tls_dx12_skin_env);
            const bool was_capturing = a.capturing_hotkey;
            const bool reset_now = !from_present && a.reset_layout_requested;
            if (reset_now) a.reset_layout_requested = false;
            if (show_main_window) {
                bool open = true;
                const float bg_alpha = menu_play
                    ? (static_cast<float>(std::clamp(a.config.pinned_alpha, 20, 100)) / 100.0f)
                    : (static_cast<float>(std::clamp(a.config.overlay_alpha, 50, 100)) / 100.0f);
                const ImGuiWindowFlags win_flags = menu_play
                    ? (ImGuiWindowFlags_NoInputs | ImGuiWindowFlags_NoNav | ImGuiWindowFlags_NoFocusOnAppearing)
                    : 0;
                ImGui::SetNextWindowBgAlpha(bg_alpha);
                const HubChrome chrome(a);
                const bool placed = chrome.position(a, vw, vh, ui_scale, reset_now);
                if (chrome.begin(a, menu_play ? nullptr : &open, win_flags)) {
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
                if (!open) {
                    a.open = false;
                    a.play_through = false;
                    a.solo_show_main = false;
                    a.clear_input = true;
                    a.capturing_hotkey = false;
                } else if (!from_present) {
                    const ImGuiIO& shortcut_io = ImGui::GetIO();
                    const bool popup_open = ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopupId);
                    if (should_esc_close_overlay(menu_interactive, shortcut_io.WantTextInput, popup_open,
                                                 was_capturing, ImGui::IsKeyPressed(ImGuiKey_Escape, false))) {
                        apply_esc_close(a);
                    } else if (menu_interactive && a.active_tab == 1 && !was_capturing && !popup_open &&
                               shortcut_io.KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_F, false)) {
                        a.focus_mods_search = true;
                    }
                }
            }
            if (want_solo_bar) {
                const float pill_x = (std::max)(float(rect.right) - 16.0f, 16.0f);
                ImGui::SetNextWindowBgAlpha(0.90f);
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
                draw_toasts(a, begin_toast, text_line, end_toast, float(rect.right));
            }
            if (want_draws) {
                if (!from_present) snapshot_draws_into(a.api, a.model.draws);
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
                        if (!active_dx12_renderer) return;
                        const auto gpu = active_dx12_renderer->find_lua_texture(texture_id);
                        if (!gpu.ptr) {
                            active_dx12_renderer->queue_lua_texture_upload(texture_id);
                            return;
                        }
                        if (auto* dl = ImGui::GetForegroundDrawList()) {
                            dl->AddImage(static_cast<ImTextureID>(gpu.ptr), ImVec2(x1, y1), ImVec2(x2, y2),
                                         ImVec2(0.0f, 0.0f), ImVec2(1.0f, 1.0f), tint);
                        }
                    },
                    [](float x, float y, uint32_t col, float scale, uint8_t font_id, uint8_t text_style, const char* txt) {
                        auto* dl = ImGui::GetForegroundDrawList();
                        if (!dl || !txt || !txt[0]) return;
                        const auto shaped = shape_imgui_text(txt);
                        const char* draw_txt = shaped.c_str();
                        ImFont* def_font = active_dx12_renderer ? active_dx12_renderer->default_font() : ImGui::GetFont();
                        ImFont* font = def_font;
                        if (active_dx12_renderer && font_id < active_dx12_renderer->draw_fonts.size() &&
                            active_dx12_renderer->draw_fonts[font_id]) {
                            font = active_dx12_renderer->draw_fonts[font_id];
                        }
                        // Automatically fall back to default_font() (draw_fonts[0]) when a stylized
                        // draw font lacks CJK/Arabic/extended glyphs for the drawn text.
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
                    },
                };
                active_dx12_renderer = this;
                draw_script_primitives(a, fg);
                active_dx12_renderer = nullptr;
            }
            if (want_custom) {
                CustomUiRenderEnv env{};
                env.viewport_w = vw > 0.0f ? vw : 1920.0f;
                env.viewport_h = vh > 0.0f ? vh : 1080.0f;
                env.ui_scale = ui_scale;
                env.dt = seconds;
                env.interactive_allowed = !from_present;
                env.user = this;
                env.resolve_font = [](void* u, const char* key) -> ImFont* {
                    return static_cast<Renderer*>(u)->resolve_custom_font(key);
                };
                env.resolve_texture = [](void* u, const char* path) -> CustomUiTextureRef {
                    return static_cast<Renderer*>(u)->find_or_queue_custom_texture(path);
                };
                env.read_bound_widget = [](void* u, const char* def_owner, const char* spec,
                                           BoundWidgetSnapshot& out) -> bool {
                    return read_app_bound_widget(static_cast<Renderer*>(u)->a, def_owner, spec, out);
                };
                env.write_bound_widget = [](void* u, const char* def_owner, const char* spec,
                                            const BoundWidgetWrite& wr) -> bool {
                    return write_app_bound_widget(static_cast<Renderer*>(u)->a, def_owner, spec, wr);
                };
                custom_ui_renderer.render(a.custom_ui, env);
            }
        }
        if (!from_present) {
            const auto& io = ImGui::GetIO();
            if (!menu_open && any_interactive) {
                const bool popup_open = ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopupId);
                if (should_esc_close_overlay(any_interactive, io.WantTextInput, popup_open,
                                             a.capturing_hotkey || custom_ui_renderer.is_capturing_hotkey(),
                                             ImGui::IsKeyPressed(ImGuiKey_Escape, false))) {
                    apply_esc_close(a);
                }
            }
            const bool ui_hov = any_interactive && (ImGui::IsWindowHovered(ImGuiHoveredFlags_AnyWindow) ||
                                                    ImGui::IsAnyItemHovered() || ImGui::IsAnyItemActive());
            a.publish_pointer(io.MousePos.x, io.MousePos.y, io.MouseDown, ui_hov);
        }
        ImGui::Render(); draw_ready = show_main_window || want_solo_bar || want_hud || want_toasts || want_draws || a.custom_ui.has_visible_surface() || a.has_skin_hud.load(std::memory_order_relaxed);
    }
    bool input(HWND hwnd, UINT message, WPARAM wparam, LPARAM lparam, intptr_t& result) {
        try {
            // Never take a.mutex here: Present may be waiting for GPU/driver
            // work, including messages dispatched on this very window thread.
            if (message == WM_KILLFOCUS || message == WM_NCDESTROY || (message == WM_ACTIVATEAPP && !wparam)) {
                a.open = false; a.play_through = false; a.solo_show_main = false; a.has_interactive_solo = false; a.close_solo_requested = true;
                a.clear_input = true; input_events.reset(); game_releases.reset();
                if (message == WM_NCDESTROY) { win_ready = false; window_lost = true; } // render() drops the chain
                return false;
            }
            if (a.off || !win_ready || !a.is_interactive() || GetForegroundWindow() != hwnd) {
                game_releases.reset(); // the game sees everything again
                return false;
            }
            bool queued = true, game_too = false;
            if (message == WM_INPUT) {
                InputEvent e;
                if (GET_RAWINPUT_CODE_WPARAM(wparam) == RIM_INPUT && read_raw_mouse(hwnd, lparam, e)) queued = input_events.push(e);
                game_too = game_releases.passes_raw(lparam);
                // The handle has been decoded, never queued. Preserve cleanup.
                if (!game_too) result = DefWindowProcW(hwnd, message, wparam, lparam);
            } else if (overlay_input_message(message)) {
                queued = input_events.push(copy_input_message(hwnd, message, wparam, lparam));
                game_too = game_releases.passes(message, wparam, lparam);
                result = message == WM_UNICHAR || message == WM_XBUTTONDOWN || message == WM_XBUTTONUP || message == WM_XBUTTONDBLCLK ? TRUE : 0;
            } else return false;
            if (!queued) { a.open = false; a.play_through = false; a.solo_show_main = false; a.clear_input = true; a.log("Overlay input queue overflow; window closed and input reset."); }
            return !game_too;
        } catch (...) { a.disable("off: overlay input exception"); }
        return false;
    }
    static bool input_filter(uintptr_t hwnd, uint32_t message, uintptr_t wp, intptr_t lp, intptr_t* result, void* user) {
        auto& r = *static_cast<Renderer*>(user);
        struct Call { Renderer& r; uintptr_t hwnd; uint32_t msg; uintptr_t wp; intptr_t lp; intptr_t* result; bool consumed = false; } c{r, hwnd, message, wp, lp, result};
        if (!guarded([](void* p) {
            auto& c = *static_cast<Call*>(p);
            c.consumed = c.r.input(reinterpret_cast<HWND>(c.hwnd), c.msg, c.wp, c.lp, *c.result);
        }, &c)) { r.a.disable("off: overlay input native fault"); return false; }
        return c.consumed;
    }
};
namespace {
Renderer& renderer() { return *app->renderer.load(); }
void render_safely(IDXGISwapChain* chain, UINT flags, bool outer) {
    if (app->off && !app->config.debug) return;
    struct Call { IDXGISwapChain* chain; UINT flags; bool outer; } c{chain, flags, outer};
    try {
        if (!guarded([](void* p) { auto& c = *static_cast<Call*>(p); renderer().render(c.chain, c.flags, c.outer); }, &c))
            renderer().stop("off: overlay rendering native fault");
    } catch (const std::exception& e) { renderer().stop(e.what()); }
    catch (...) { renderer().stop("off: overlay rendering exception"); }
}
void after_present(IDXGISwapChain* swap, HRESULT hr, bool outer, UINT flags) {
    if (hr == S_OK && outer && !(flags & DXGI_PRESENT_TEST)) {
        auto& r = renderer(); std::lock_guard<std::recursive_mutex> lock(r.a.mutex);
        if (!r.a.off) r.presented(swap);
        for (auto& row : r.counters) if (row.chain == reinterpret_cast<uintptr_t>(swap)) { ++row.accepted; break; }
        // Do not aggregate independent chains, nested Present1->Present calls,
        // failed/nonblocking retries or occlusion into frame-generation evidence.
        if (!r.a.off && r.chain && r.chain == identity(swap))
            r.rate.present(r.a.game_frames.load(), r.a.framegen);
    }
    if (hr == DXGI_ERROR_DEVICE_REMOVED || hr == DXGI_ERROR_DEVICE_RESET) {
        auto& r = renderer(); std::lock_guard<std::recursive_mutex> lock(r.a.mutex);
        if (!r.chain || r.chain != identity(swap)) return;
        r.lose_chain("Present reported a removed or reset device");
    }
}
void presented(IDXGISwapChain* swap, HRESULT hr, bool outer = false, UINT flags = 0) noexcept {
    struct Call { IDXGISwapChain* swap; HRESULT hr; bool outer; UINT flags; } c{swap, hr, outer, flags};
    try {
        if (!guarded([](void* p) { const auto& c = *static_cast<Call*>(p); after_present(c.swap, c.hr, c.outer, c.flags); }, &c))
            renderer().stop("off: post-Present observation fault; native result preserved");
    } catch (...) { app->off = true; app->open = false; app->startup.cancel(); }
}
struct PresentScope { bool outer = present_depth++ == 0; ~PresentScope() { --present_depth; } };
HRESULT STDMETHODCALLTYPE present(IDXGISwapChain* s, UINT interval, UINT flags) {
    PresentScope scope;
    return forward_dxgi(renderer().present.original(), [&] { render_safely(s, flags, scope.outer); },
        [&](HRESULT hr) { presented(s, hr, scope.outer, flags); }, s, interval, flags);
}
HRESULT STDMETHODCALLTYPE present1(IDXGISwapChain1* s, UINT interval, UINT flags, const DXGI_PRESENT_PARAMETERS* parameters) {
    PresentScope scope;
    return forward_dxgi(renderer().present1.original(), [&] { render_safely(s, flags, scope.outer); },
        [&](HRESULT hr) { presented(s, hr, scope.outer, flags); }, s, interval, flags, parameters);
}
void before_resize(IDXGISwapChain* s) {
    auto& r = renderer();
    try {
        std::lock_guard<std::recursive_mutex> lock(r.a.mutex);
        ++r.resize_calls; ++r.resizing;
        if (r.chain && r.chain == identity(s)) {
            r.chain = 0; r.retire_gpu();
        }
    } catch (...) {
        r.a.off = true; r.a.open = false; r.a.startup.cancel();
        observe_noexcept([&] { r.a.log("off: resize cleanup threw; no persistent chain/buffer refs; native call still forwarded."); });
    }
}
void after_resize(IDXGISwapChain* swap, HRESULT hr, UINT count, UINT w, UINT h, DXGI_FORMAT format, UINT flags,
        const UINT* masks = nullptr, IUnknown* const* queues = nullptr) {
    auto& r = renderer(); std::lock_guard<std::recursive_mutex> lock(r.a.mutex);
    if (r.resizing) --r.resizing;
    r.last_resize = hr;
    if (queues && SUCCEEDED(hr)) {
        const auto key = identity(swap);
        for (const auto& q : r.queues) if (q.chain == key)
            r.stop("off: ResizeBuffers1 supplied presentation queues; restart without frame generation");
    }
    if (r.a.config.debug) {
        char line[448]{};
        std::snprintf(line, sizeof line, "Overlay Debug: resize forwarded swap=%p thread=%lu count=%u width=%u height=%u format=%u flags=0x%X masks=%p queues=%p hr=0x%08lX cleanup_failures=%llu retained_chain_refs=0 retained_buffer_refs=0",
            swap, GetCurrentThreadId(), count, w, h, unsigned(format), flags, masks, queues, static_cast<unsigned long>(hr), r.cleanup_failures);
        r.a.log(line);
    }
}
HRESULT STDMETHODCALLTYPE resize(IDXGISwapChain* s, UINT count, UINT w, UINT h, DXGI_FORMAT format, UINT flags) {
    return forward_dxgi(renderer().resize.original(), [&] { before_resize(s); },
        [&](HRESULT hr) { after_resize(s, hr, count, w, h, format, flags); }, s, count, w, h, format, flags);
}
HRESULT STDMETHODCALLTYPE resize1(IDXGISwapChain3* s, UINT count, UINT w, UINT h, DXGI_FORMAT format, UINT flags, const UINT* masks, IUnknown* const* queues) {
    return forward_dxgi(renderer().resize1.original(), [&] { before_resize(s); },
        [&](HRESULT hr) { after_resize(s, hr, count, w, h, format, flags, masks, queues); }, s, count, w, h, format, flags, masks, queues);
}
void inspect_creation(const Renderer::PendingCreation& captured) {
    if (app->off || !captured.pointer || !captured.object) return;
    app->startup.advance(Startup::Step::queue);
    try {
        auto& r = renderer();
        // This is the worker, never a creation/FRAME callback. Dropping a
        // replacement observation on contention could leave a stale identity.
        std::unique_lock<std::mutex> lock(r.discovery_mutex);
        if (app->off) return;
        ComPtr<ID3D12CommandQueue> q;
        if (FAILED(captured.object->QueryInterface(IID_PPV_ARGS(&q))) || q->GetDesc().Type != D3D12_COMMAND_LIST_TYPE_DIRECT) {
            r.publish(captured, {}); // cannot preserve a previous same-HWND witness
            return;
        }
        const auto present_module = module_name(captured.present);
        if (app->config.debug) {
            char line[512]{};
            std::snprintf(line, sizeof line, "Overlay Debug: captured swap=%p queue=%p hwnd=%p Present=%p module=%s retained_chain_refs=0",
                reinterpret_cast<void*>(captured.pointer), q.Get(), captured.window,
                reinterpret_cast<void*>(captured.present), present_module.c_str());
            app->log(line);
            const auto execute_address = method(q.Get(), 10);
            std::snprintf(line, sizeof line, "Overlay Debug: queue ExecuteCommandLists=%p module_path=%s (observation only; never hooked)",
                reinterpret_cast<void*>(execute_address), module_path(execute_address).c_str());
            app->log(line);
        }
        if (_stricmp(present_module.c_str(), "dxgi.dll") != 0)
            app->log("Overlay: proxy Present observed; drawing on the witnessed creation queue; generated-frame composition is unverified.");
        app->startup.advance(Startup::Step::swap_hooks);
        if (!r.install(r.resize, captured.resize, resize, lock) ||
            !r.install(r.present, captured.present, present, lock) ||
            (captured.present1 && !r.install(r.present1, captured.present1, present1, lock))) return;
        lock.unlock();
        r.publish(captured, std::move(q));
        app->startup.advance(Startup::Step::present);
        app->log("CDAL DXGI swap-chain hooks installed after a later FRAME, owner BSX.Overlay, priority 0; no D3D12Core/queue hooks.");
    } catch (const std::exception& e) { app->disable(e.what()); }
    catch (...) { app->disable("off: DX12 queue capture failed"); }
}
HRESULT STDMETHODCALLTYPE create(IDXGIFactory* f, IUnknown* q, DXGI_SWAP_CHAIN_DESC* desc, IDXGISwapChain** out) {
    const auto hr = forward_creation(app->creation, out, [&] { return renderer().create.original()(f, q, desc, out); },
        [&](auto* swap) { renderer().retain_creation(swap, q, desc ? desc->OutputWindow : nullptr); });
    observe_noexcept([&] { renderer().trace_create(hr, desc ? desc->OutputWindow : nullptr, out); }); return hr;
}
HRESULT STDMETHODCALLTYPE create_hwnd(IDXGIFactory2* f, IUnknown* q, HWND hwnd, const DXGI_SWAP_CHAIN_DESC1* desc, const DXGI_SWAP_CHAIN_FULLSCREEN_DESC* fullscreen, IDXGIOutput* output, IDXGISwapChain1** out) {
    const auto hr = forward_creation(app->creation, out, [&] { return renderer().create_hwnd.original()(f, q, hwnd, desc, fullscreen, output, out); },
        [&](auto* swap) { renderer().retain_creation(swap, q, hwnd); });
    observe_noexcept([&] { renderer().trace_create(hr, hwnd, out); }); return hr;
}
HRESULT STDMETHODCALLTYPE create_core(IDXGIFactory2* f, IUnknown* q, IUnknown* window, const DXGI_SWAP_CHAIN_DESC1* desc, IDXGIOutput* output, IDXGISwapChain1** out) {
    const auto hr = forward_creation(app->creation, out, [&] { return renderer().create_core.original()(f, q, window, desc, output, out); },
        [&](auto* swap) { renderer().retain_creation(swap, q, nullptr); });
    observe_noexcept([&] { renderer().trace_create(hr, nullptr, out); }); return hr;
}
HRESULT STDMETHODCALLTYPE create_composition(IDXGIFactory2* f, IUnknown* q, const DXGI_SWAP_CHAIN_DESC1* desc, IDXGIOutput* output, IDXGISwapChain1** out) {
    const auto hr = forward_creation(app->creation, out, [&] { return renderer().create_composition.original()(f, q, desc, output, out); },
        [&](auto* swap) { renderer().retain_creation(swap, q, nullptr); });
    observe_noexcept([&] { renderer().trace_create(hr, nullptr, out); }); return hr;
}
bool install_factory_hooks(Renderer& r, const std::array<uintptr_t, 4>& methods, std::unique_lock<std::mutex>& lock) {
    r.a.startup.advance(Startup::Step::factory_hooks);
    if (!r.install(r.create, methods[0], create, lock) ||
        !r.install(r.create_hwnd, methods[1], create_hwnd, lock) ||
        !r.install(r.create_core, methods[2], create_core, lock) ||
        !r.install(r.create_composition, methods[3], create_composition, lock)) return false;
    r.a.startup.advance(Startup::Step::creation);
    return true;
}
void capture_factory(void* object) {
    if (!object || app->off) return;
    try {
        auto& r = renderer();
        ComPtr<IDXGIFactory2> f;
        if (FAILED(static_cast<IUnknown*>(object)->QueryInterface(IID_PPV_ARGS(&f)))) return;
        const std::array<uintptr_t, 4> methods{
            method(f.Get(), 10), method(f.Get(), 15), method(f.Get(), 16), method(f.Get(), 24)
        };
        std::unique_lock<std::mutex> lock(r.discovery_mutex, std::try_to_lock);
        if (!lock) {
            std::lock_guard<std::mutex> plock(r.pending_mutex);
            if (r.pending_factory_methods.size() < 16) r.pending_factory_methods.push_back(methods);
            return;
        }
        if (app->off) return;
        install_factory_hooks(r, methods, lock);
    } catch (const std::exception& e) { app->disable(e.what()); }
    catch (...) { app->disable("off: DXGI factory observation failed"); }
}
HRESULT WINAPI factory(REFIID iid, void** out) {
    return forward_dxgi(renderer().factory.original(), [] {},
        [&](HRESULT hr) { if (SUCCEEDED(hr) && out) capture_factory(*out); }, iid, out);
}
HRESULT WINAPI factory1(REFIID iid, void** out) {
    return forward_dxgi(renderer().factory1.original(), [] {},
        [&](HRESULT hr) { if (SUCCEEDED(hr) && out) capture_factory(*out); }, iid, out);
}
HRESULT WINAPI factory2(UINT flags, REFIID iid, void** out) {
    return forward_dxgi(renderer().factory2.original(), [] {},
        [&](HRESULT hr) { if (SUCCEEDED(hr) && out) capture_factory(*out); }, flags, iid, out);
}
}
void discover_renderer(App& a) {
    auto* r = a.renderer.load();
    if (!r || a.off) return;
    if (r->missed_creation.load()) {
        a.disable("off: bounded swap-chain creation observation was busy/full; restart to retry"); return;
    }
    std::vector<std::array<uintptr_t, 4>> pending_factories;
    std::vector<Renderer::PendingCreation> ready_creations;
    std::array<uintptr_t, 2> methods{};
    {
        std::lock_guard<std::mutex> lock(r->pending_mutex);
        pending_factories.swap(r->pending_factory_methods);
        for (auto& pending : r->pending_creations) {
            if (!pending.pointer || !a.creation.may_inspect(pending.frame)) continue;
            ready_creations.push_back(std::move(pending));
            pending = {};
        }
        if (std::none_of(r->pending_creations.begin(), r->pending_creations.end(), [](const auto& p) { return p.pointer != 0; }))
            r->inspected_epoch = r->creation_epoch.load();
        methods = r->advanced_methods;
    }
    if (!pending_factories.empty()) {
        try {
            std::unique_lock<std::mutex> lock(r->discovery_mutex);
            for (const auto& m : pending_factories) {
                if (a.off || !install_factory_hooks(*r, m, lock)) break;
            }
        } catch (const std::exception& e) { a.disable(e.what()); return; }
        catch (...) { a.disable("off: DXGI factory observation failed"); return; }
    }
    for (auto& retained : ready_creations) {
        if (a.off) return;
        inspect_creation(retained);
    }
    if (!a.off && methods[0] && methods[1]) {
        try {
            std::unique_lock<std::mutex> lock(r->discovery_mutex);
            if (r->install(r->present1, methods[0], present1, lock) && r->install(r->resize1, methods[1], resize1, lock))
                r->hooks_ready = true;
        } catch (const std::exception& e) { a.disable(e.what()); }
        catch (...) { a.disable("off: DXGI SwapChain3 hook installation failed"); }
    }
}
bool start_renderer(App& a, HMODULE module) {
    a.startup.advance(Startup::Step::dxgi);
    HMODULE dxgi = nullptr;
    if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_PIN, L"dxgi.dll", &dxgi)) return false;
    if (!a.startup.pending()) return false;
    a.renderer = new Renderer(a, module);
    auto& r = *a.renderer.load();
    try {
        std::unique_lock<std::mutex> lock(r.discovery_mutex);
        a.startup.advance(Startup::Step::exports);
        const auto address = [&](const char* name) {
            const auto p = GetProcAddress(dxgi, name);
            if (!p) throw std::runtime_error("off: DXGI factory export unavailable");
            return reinterpret_cast<uintptr_t>(p);
        };
        if (!r.install(r.factory, address("CreateDXGIFactory"), factory, lock) ||
            !r.install(r.factory1, address("CreateDXGIFactory1"), factory1, lock) ||
            !r.install(r.factory2, address("CreateDXGIFactory2"), factory2, lock)) return false;
        a.startup.advance(Startup::Step::factory);
        a.log("DXGI export observers installed asynchronously; no dummy window/device/swap chain created.");
        return true;
    } catch (const std::exception& e) { a.disable(e.what()); }
    catch (...) { a.disable("off: DXGI export hook installation failed"); }
    // Partial installs remain pinned passthroughs. Never unhook/join a thread
    // which might be waiting in a third-party DXGI callback during discovery.
    return false;
}
void renderer_frame(App& a) { if (auto* r = a.renderer.load()) r->build_ui(); }
}
