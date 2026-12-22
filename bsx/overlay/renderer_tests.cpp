// SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0
// Exercise the actual detours with test-owned native functions and COM vtables.
// No hook installation, GPU device, platform window or game process is used.
#define BSX_OVERLAY_TEST
#include "renderer.cpp"
#include <iostream>
#include <cstring>
#define CHECK(x) do { if (!(x)) throw std::runtime_error(#x); } while (false)

namespace bsx::overlay {
App* app = nullptr;
void App::log(const char* text) { if (api.log) api.log(api.self, BSX_LOG_INFO, text); }
void App::disable(const char* text) { off = true; open = false; startup.cancel(); log(text); }
bool guarded(void (*fn)(void*), void* context) noexcept {
    __try { fn(context); return true; }
    __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
}
using namespace bsx::overlay;
namespace {
struct Fake {
    void** vptr;
    std::array<void*, 40> methods{};
    ULONG refs = 1, adds = 0;
    int fence_mode = 0;
    Fake* buffer = nullptr;
    Fake() : vptr(methods.data()) {
        methods[0] = reinterpret_cast<void*>(query);
        methods[1] = reinterpret_cast<void*>(add);
        methods[2] = reinterpret_cast<void*>(release);
    }
    template<class T> T* as() { return reinterpret_cast<T*>(this); }
    static HRESULT STDMETHODCALLTYPE query(Fake* self, REFIID, void** out) { *out = self; add(self); return S_OK; }
    static ULONG STDMETHODCALLTYPE add(Fake* self) { ++self->adds; return ++self->refs; }
    static ULONG STDMETHODCALLTYPE release(Fake* self) { CHECK(self->refs); return --self->refs; }
    static HRESULT STDMETHODCALLTYPE get_buffer(Fake* self, UINT index, REFIID, void** out) {
        CHECK(index == 2 && self->buffer); *out = self->buffer; add(self->buffer); return S_OK;
    }
    static UINT64 STDMETHODCALLTYPE completed(Fake* self) {
        if (self->fence_mode == 2) throw std::runtime_error("fake cleanup exception");
        return self->fence_mode ? 0 : UINT64_MAX;
    }
    static HRESULT STDMETHODCALLTYPE set_event(Fake*, UINT64, HANDLE) { return E_FAIL; }
    static HRESULT STDMETHODCALLTYPE device_ok(Fake*) { return S_OK; }
};
struct Expected {
    void* swap = nullptr;
    UINT count = 3, width = 640, height = 480, flags = 17, interval = 2;
    DXGI_FORMAT format = DXGI_FORMAT_R8G8B8A8_UNORM;
    const UINT* masks = nullptr;
    IUnknown* const* queues = nullptr;
    const DXGI_PRESENT_PARAMETERS* parameters = nullptr;
    HRESULT result = E_ACCESSDENIED;
    unsigned calls = 0;
} expect;
HRESULT STDMETHODCALLTYPE native_resize(IDXGISwapChain* swap, UINT count, UINT w, UINT h, DXGI_FORMAT format, UINT flags) {
    CHECK(swap == expect.swap && count == expect.count && w == expect.width && h == expect.height && format == expect.format && flags == expect.flags);
    ++expect.calls; CHECK(reinterpret_cast<Fake*>(swap)->refs == 1); return expect.result;
}
HRESULT STDMETHODCALLTYPE native_resize1(IDXGISwapChain3* swap, UINT count, UINT w, UINT h, DXGI_FORMAT format, UINT flags, const UINT* masks, IUnknown* const* queues) {
    CHECK(masks == expect.masks && queues == expect.queues);
    return native_resize(swap, count, w, h, format, flags);
}
HRESULT STDMETHODCALLTYPE native_present(IDXGISwapChain* swap, UINT interval, UINT flags) {
    CHECK(swap == expect.swap && interval == expect.interval && flags == expect.flags);
    ++expect.calls; CHECK(reinterpret_cast<Fake*>(swap)->refs == 1); return expect.result;
}
HRESULT STDMETHODCALLTYPE native_present1(IDXGISwapChain1* swap, UINT interval, UINT flags, const DXGI_PRESENT_PARAMETERS* parameters) {
    CHECK(parameters == expect.parameters); return native_present(swap, interval, flags);
}
struct Fixture {
    App a;
    Fake swap, replacement, buffer, queue, device, fence;
    Renderer r{a, nullptr};
    explicit Fixture(bool ready = true) {
        app = &a; a.renderer = &r;
        if (ready) a.startup.complete();
        a.api.get_service = [](const char*) -> void* { return nullptr; };
        a.api.set_status = [](bsx_plugin*, const char*) {};
        swap.methods[8] = reinterpret_cast<void*>(native_present);
        swap.methods[9] = reinterpret_cast<void*>(Fake::get_buffer); swap.buffer = &buffer;
        swap.methods[13] = reinterpret_cast<void*>(native_resize);
        swap.methods[22] = reinterpret_cast<void*>(native_present1);
        swap.methods[39] = reinterpret_cast<void*>(native_resize1);
        fence.methods[8] = reinterpret_cast<void*>(Fake::completed);
        fence.methods[9] = reinterpret_cast<void*>(Fake::set_event);
        device.methods[37] = reinterpret_cast<void*>(Fake::device_ok);
        r.present.test_next = native_present; r.present1.test_next = native_present1;
        r.resize.test_next = native_resize; r.resize1.test_next = native_resize1;
        expect = {}; expect.swap = &swap;
    }
    void own_gpu(int mode) {
        r.chain = reinterpret_cast<uintptr_t>(&swap); r.submitted = 7;
        fence.fence_mode = mode; r.fence = fence.as<ID3D12Fence>();
        r.device = device.as<ID3D12Device>(); r.queue = queue.as<ID3D12CommandQueue>();
    }
};
void resize_tests() {
    for (int mode : {0, 1, 2}) for (bool version1 : {false, true}) for (HRESULT result : {S_OK, S_FALSE, E_FAIL}) {
        Fixture f; f.own_gpu(mode); expect.result = result;
        UINT masks[] = {1, 2, 3}; IUnknown* queues[] = {f.queue.as<IUnknown>(), nullptr, nullptr};
        expect.masks = masks; expect.queues = queues;
        // Even diagnostics throwing after the native call cannot change its result.
        f.a.config.debug = true;
        f.a.api.log = [](bsx_plugin*, bsx_log_level, const char*) { throw std::runtime_error("fake logger"); };
        const auto hr = version1 ? resize1(f.swap.as<IDXGISwapChain3>(), expect.count, expect.width, expect.height, expect.format, expect.flags, masks, queues) :
            resize(f.swap.as<IDXGISwapChain>(), expect.count, expect.width, expect.height, expect.format, expect.flags);
        CHECK(hr == result && expect.calls == 1 && !f.r.chain);
        CHECK(f.swap.refs == 1 && f.buffer.refs == 1);
        CHECK(f.a.off == (mode != 0));
    }
    // Explicit fence timeout: an unsignalled event, not a failure HRESULT.
    Fixture f; f.own_gpu(1); f.r.event = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    f.fence.methods[9] = reinterpret_cast<void*>(+[](Fake*, UINT64, HANDLE) -> HRESULT { return S_OK; });
    CHECK(resize(f.swap.as<IDXGISwapChain>(), expect.count, expect.width, expect.height, expect.format, expect.flags) == expect.result);
    CHECK(expect.calls == 1 && f.a.off && f.r.gpu_abandoned && f.swap.refs == 1 && f.buffer.refs == 1);
    CloseHandle(f.r.event); f.r.event = nullptr;
}
void present_tests() {
    Fixture f;
    RECT dirty{1,2,3,4}, scroll{5,6,7,8}; POINT offset{9,10};
    DXGI_PRESENT_PARAMETERS parameters{1, &dirty, &scroll, &offset};
    const auto before = parameters;
    f.r.chain = reinterpret_cast<uintptr_t>(&f.swap); present_depth = 1;
    // A selected but closed/nested presentation must not rewrite dirty rects.
    for (const auto* p : {&parameters, static_cast<DXGI_PRESENT_PARAMETERS*>(nullptr)}) {
        expect.calls = 0; expect.parameters = p;
        CHECK(present1(f.swap.as<IDXGISwapChain1>(), expect.interval, expect.flags, p) == expect.result);
        CHECK(expect.calls == 1 && !std::memcmp(&parameters, &before, sizeof before));
    }
    expect.calls = 0;
    CHECK(present(f.swap.as<IDXGISwapChain>(), expect.interval, expect.flags) == expect.result && expect.calls == 1);
    present_depth = 0; f.r.chain = 0;
    for (bool fail : {false, true}) {
        bool called = false;
        try { with_back_buffer(f.swap.as<IDXGISwapChain3>(), 2, [&](ID3D12Resource* buffer) {
            CHECK(buffer == f.buffer.as<ID3D12Resource>() && f.buffer.refs == 2); called = true;
            if (fail) throw std::runtime_error("fake draw failure");
        }); } catch (const std::runtime_error&) { CHECK(fail); }
        CHECK(called && f.buffer.refs == 1 && f.swap.refs == 1);
    }
}
void discovery_step_tests() {
    Fixture f(false);
    using Step = Startup::Step;
    // Simulate already installed factory methods. The deferred path must
    // report the same progress without installing anything in this process.
    const std::array<uintptr_t, 4> methods{1, 2, 3, 4};
    f.r.create.address = methods[0]; f.r.create_hwnd.address = methods[1];
    f.r.create_core.address = methods[2]; f.r.create_composition.address = methods[3];
    f.r.pending_factory_methods.push_back(methods);
    discover_renderer(f.a);
    CHECK(f.a.startup.step == Step::creation);
    f.r.retain_creation(f.swap.as<IDXGISwapChain1>(), f.queue.as<IUnknown>(), nullptr);
    CHECK(f.a.startup.step == Step::later_frame);
    f.r.pending_factory_methods.push_back(methods);
    discover_renderer(f.a);
    CHECK(f.a.startup.step == Step::later_frame && f.r.pending_creations[0].pointer);
    CHECK(f.a.startup.pending() && f.swap.adds == 0 && f.queue.refs == 2);
}
void replacement_tests() {
    Fixture f; const auto hwnd = reinterpret_cast<HWND>(1234);
    f.r.missed_creation = true;
    f.r.render(f.swap.as<IDXGISwapChain>(), 0, true);
    CHECK(f.swap.adds == 0); // a dropped replacement must stop discovery/drawing immediately
    f.r.missed_creation = false;
    f.r.retain_creation(f.swap.as<IDXGISwapChain1>(), f.queue.as<IUnknown>(), hwnd);
    CHECK(f.swap.refs == 1 && f.swap.adds == 0 && f.queue.refs == 2);
    f.r.render(f.swap.as<IDXGISwapChain>(), 0, true);
    CHECK(f.swap.adds == 0); // worker has not inspected this generation yet
    Renderer::PendingCreation copied = std::move(f.r.pending_creations[0]); f.r.pending_creations[0] = {};
    CHECK(copied.pointer == reinterpret_cast<uintptr_t>(&f.swap) && copied.window == hwnd);
    f.r.publish(copied, f.queue.as<ID3D12CommandQueue>()); copied.object.Reset();
    CHECK(f.r.observe_present(f.swap.as<IDXGISwapChain>()) && f.swap.refs == 1);
    f.r.witnesses.presented(reinterpret_cast<uintptr_t>(&f.swap));
    f.own_gpu(0); // an existing selected chain with its own overlay GPU state
    Renderer::PendingCreation next; next.pointer = reinterpret_cast<uintptr_t>(&f.replacement); next.window = hwnd;
    f.r.publish(next, f.queue.as<ID3D12CommandQueue>());
    CHECK(f.r.queues.size() == 1 && f.r.queues[0].pointer == next.pointer && !f.r.chain);
    CHECK(!f.r.witnesses.select(reinterpret_cast<uintptr_t>(&f.swap)) && !f.r.observe_present(f.swap.as<IDXGISwapChain>()));
    CHECK(!f.r.device && !f.r.queue && f.r.replacements == 1 && f.swap.refs == 1 && f.buffer.refs == 1);
    CHECK(Fake::release(&f.swap) == 0); // old object can die immediately; no overlay owner remains
    // A successful creation with an unsupported queue still invalidates the
    // previous same-HWND record, including when an address is reused.
    f.r.publish(next, {});
    CHECK(f.r.queues.empty() && f.r.replacements == 2 && f.replacement.refs == 1);
}
// A lost device or a closed game window drops the chain; the game's next one is taken like the first.
void lost_chain_tests() {
    for (bool window : {false, true}) {
        Fixture f; const auto hwnd = reinterpret_cast<HWND>(1234);
        Renderer::PendingCreation first; first.pointer = reinterpret_cast<uintptr_t>(&f.swap); first.window = hwnd;
        f.r.publish(first, f.queue.as<ID3D12CommandQueue>());
        CHECK(f.r.observe_present(f.swap.as<IDXGISwapChain>()));
        f.r.witnesses.presented(reinterpret_cast<uintptr_t>(&f.swap));
        f.own_gpu(0); f.a.open = true;
        if (window) { f.r.window_lost = true; f.r.render(f.swap.as<IDXGISwapChain>(), 0, true); }
        else after_present(f.swap.as<IDXGISwapChain>(), DXGI_ERROR_DEVICE_REMOVED, true, 0);
        CHECK(!f.a.off && !f.a.open && !f.r.chain && !f.r.device && !f.r.gpu_abandoned && f.r.queues.empty());
        CHECK(!f.r.witnesses.select(reinterpret_cast<uintptr_t>(&f.swap)) && f.swap.refs == 1);
        Renderer::PendingCreation next; next.pointer = reinterpret_cast<uintptr_t>(&f.replacement); next.window = reinterpret_cast<HWND>(5678);
        f.r.publish(next, f.queue.as<ID3D12CommandQueue>());
        CHECK(f.r.observe_present(f.replacement.as<IDXGISwapChain>()));
        f.r.witnesses.presented(reinterpret_cast<uintptr_t>(&f.replacement));
        CHECK(f.r.witnesses.select(reinterpret_cast<uintptr_t>(&f.replacement)) && f.r.queues.size() == 1);
    }
}
void forwarding_tests() {
    GUID id{42}; unsigned calls = 0;
    CHECK(forward_dxgi([&](REFIID received) { CHECK(&received == &id); ++calls; return E_FAIL; },
        [] { throw std::runtime_error("before"); }, [](HRESULT) { throw std::runtime_error("after"); }, id) == E_FAIL);
    CHECK(calls == 1);
    bool threw = false;
    volatile bool fail = true;
    try { forward_dxgi([&]() -> HRESULT { if (fail) throw std::runtime_error("native"); return S_OK; }, [] {}, [](HRESULT) {}); }
    catch (...) { threw = true; }
    CHECK(threw); // native failures are not turned into fabricated HRESULTs
}
struct CreationExpected {
    IDXGIFactory2* factory = reinterpret_cast<IDXGIFactory2*>(100);
    IUnknown* queue = reinterpret_cast<IUnknown*>(200);
    HWND hwnd = reinterpret_cast<HWND>(300);
    IUnknown* window = reinterpret_cast<IUnknown*>(400);
    IDXGIOutput* output = reinterpret_cast<IDXGIOutput*>(500);
    const void* desc = nullptr;
    const DXGI_SWAP_CHAIN_FULLSCREEN_DESC* fullscreen = nullptr;
    void* out_slot = nullptr;
    void* returned = nullptr;
    const GUID* iid = nullptr;
    HRESULT result = S_OK;
    unsigned calls = 0;
} creation;
HRESULT STDMETHODCALLTYPE native_create(IDXGIFactory* f, IUnknown* q, DXGI_SWAP_CHAIN_DESC* desc, IDXGISwapChain** out) {
    CHECK(f == creation.factory && q == creation.queue && desc == creation.desc && out == creation.out_slot);
    ++creation.calls; *out = static_cast<IDXGISwapChain*>(creation.returned); return creation.result;
}
HRESULT STDMETHODCALLTYPE native_hwnd(IDXGIFactory2* f, IUnknown* q, HWND hwnd, const DXGI_SWAP_CHAIN_DESC1* desc,
        const DXGI_SWAP_CHAIN_FULLSCREEN_DESC* full, IDXGIOutput* output, IDXGISwapChain1** out) {
    CHECK(f == creation.factory && q == creation.queue && hwnd == creation.hwnd && desc == creation.desc && full == creation.fullscreen && output == creation.output && out == creation.out_slot);
    ++creation.calls; *out = static_cast<IDXGISwapChain1*>(creation.returned); return creation.result;
}
HRESULT STDMETHODCALLTYPE native_core(IDXGIFactory2* f, IUnknown* q, IUnknown* window, const DXGI_SWAP_CHAIN_DESC1* desc, IDXGIOutput* output, IDXGISwapChain1** out) {
    CHECK(window == creation.window); return native_hwnd(f, q, creation.hwnd, desc, creation.fullscreen, output, out);
}
HRESULT STDMETHODCALLTYPE native_composition(IDXGIFactory2* f, IUnknown* q, const DXGI_SWAP_CHAIN_DESC1* desc, IDXGIOutput* output, IDXGISwapChain1** out) {
    return native_hwnd(f, q, creation.hwnd, desc, creation.fullscreen, output, out);
}
HRESULT WINAPI native_factory(REFIID iid, void** out) {
    CHECK(&iid == creation.iid && out == creation.out_slot); ++creation.calls; *out = creation.returned; return creation.result;
}
HRESULT WINAPI native_factory2(UINT flags, REFIID iid, void** out) { CHECK(flags == 19); return native_factory(iid, out); }
void creation_tests() {
    Fixture f; f.a.off = true; // installed detours must keep forwarding after refusal
    f.a.config.debug = true;
    f.a.api.log = [](bsx_plugin*, bsx_log_level, const char*) { throw std::runtime_error("create diagnostic"); };
    f.r.create.test_next = native_create; f.r.create_hwnd.test_next = native_hwnd;
    f.r.create_core.test_next = native_core; f.r.create_composition.test_next = native_composition;
    f.r.factory.test_next = native_factory; f.r.factory1.test_next = native_factory; f.r.factory2.test_next = native_factory2;
    for (const auto hr : {S_OK, S_FALSE, E_FAIL}) {
        creation = {}; creation.result = hr; creation.returned = &f.swap;
        DXGI_SWAP_CHAIN_DESC desc{}; desc.OutputWindow = creation.hwnd;
        IDXGISwapChain* out = nullptr; creation.desc = &desc; creation.out_slot = &out;
        CHECK(create(creation.factory, creation.queue, &desc, &out) == hr && out == f.swap.as<IDXGISwapChain>());
        DXGI_SWAP_CHAIN_DESC1 desc1{}; DXGI_SWAP_CHAIN_FULLSCREEN_DESC full{}; IDXGISwapChain1* out1 = nullptr;
        creation.desc = &desc1; creation.fullscreen = &full; creation.out_slot = &out1;
        CHECK(create_hwnd(creation.factory, creation.queue, creation.hwnd, &desc1, &full, creation.output, &out1) == hr);
        CHECK(out1 == f.swap.as<IDXGISwapChain1>());
        CHECK(create_core(creation.factory, creation.queue, creation.window, &desc1, creation.output, &out1) == hr);
        CHECK(create_composition(creation.factory, creation.queue, &desc1, creation.output, &out1) == hr);
        GUID id{17}; void* factory_out = nullptr; creation.iid = &id; creation.out_slot = &factory_out;
        CHECK(factory(id, &factory_out) == hr && factory_out == &f.swap);
        CHECK(factory1(id, &factory_out) == hr && factory2(19, id, &factory_out) == hr);
        CHECK(creation.calls == 7 && f.swap.refs == 1 && f.swap.adds == 0);
    }
}
void hdr_tests() {
    CHECK(classify_swap_chain_mode(DXGI_FORMAT_R8G8B8A8_UNORM, DXGI_COLOR_SPACE_RGB_FULL_G22_NONE_P709, true) ==
          SwapChainMode::Sdr8Direct);
    CHECK(classify_swap_chain_mode(DXGI_FORMAT_B8G8R8A8_UNORM_SRGB, DXGI_COLOR_SPACE_RGB_FULL_G22_NONE_P709, false) ==
          SwapChainMode::Sdr8Direct);
    CHECK(classify_swap_chain_mode(DXGI_FORMAT_R16G16B16A16_FLOAT, DXGI_COLOR_SPACE_RGB_FULL_G10_NONE_P709, true) ==
          SwapChainMode::HdrScRgbComposite);
    CHECK(classify_swap_chain_mode(DXGI_FORMAT_R16G16B16A16_FLOAT, DXGI_COLOR_SPACE_RGB_FULL_G22_NONE_P709, false) ==
          SwapChainMode::HdrScRgbComposite);
    CHECK(classify_swap_chain_mode(DXGI_FORMAT_R16G16B16A16_FLOAT, DXGI_COLOR_SPACE_RGB_FULL_G2084_NONE_P2020, true) ==
          SwapChainMode::HdrScRgbComposite);
    CHECK(classify_swap_chain_mode(DXGI_FORMAT_R10G10B10A2_UNORM, DXGI_COLOR_SPACE_RGB_FULL_G2084_NONE_P2020, true) ==
          SwapChainMode::Hdr10PqComposite);
    CHECK(classify_swap_chain_mode(DXGI_FORMAT_R10G10B10A2_UNORM, DXGI_COLOR_SPACE_RGB_FULL_G22_NONE_P709, true) ==
          SwapChainMode::Sdr10Composite);
    CHECK(classify_swap_chain_mode(DXGI_FORMAT_R10G10B10A2_UNORM, DXGI_COLOR_SPACE_RGB_FULL_G22_NONE_P709, false) ==
          SwapChainMode::Sdr10Composite);
    CHECK(classify_swap_chain_mode(DXGI_FORMAT_UNKNOWN, DXGI_COLOR_SPACE_RGB_FULL_G22_NONE_P709, true) ==
          SwapChainMode::Unsupported);
    CHECK(std::strcmp(swap_chain_mode_name(SwapChainMode::Hdr10PqComposite), "HDR10 PQ") == 0);
    CHECK(std::strcmp(swap_chain_mode_name(SwapChainMode::HdrScRgbComposite), "HDR scRGB") == 0);

    ComPtr<ID3DBlob> vs, ps;
    std::string shader_err;
    CHECK(compile_hdr_composite_shaders(vs, ps, shader_err) && vs && ps);
    CHECK(vs->GetBufferSize() > 0 && ps->GetBufferSize() > 0);

    // Resize / buffer cleanup resets HDR composite mode and descriptor/dimension state.
    Fixture f;
    f.own_gpu(0);
    f.r.hdr_mode = SwapChainMode::Hdr10PqComposite;
    f.r.hdr_width = 2560;
    f.r.hdr_height = 1440;
    f.r.descriptors[62] = true;
    f.r.descriptors[63] = true;
    f.r.hdr_ui_rtv.ptr = 123;
    f.r.hdr_srv_gpu.ptr = 456;
    before_resize(f.swap.as<IDXGISwapChain>());
    CHECK(f.r.hdr_mode == SwapChainMode::Unsupported);
    CHECK(f.r.hdr_width == 0 && f.r.hdr_height == 0);
    CHECK(!f.r.descriptors[62] && !f.r.descriptors[63]);
    CHECK(f.r.hdr_ui_rtv.ptr == 0 && f.r.hdr_srv_gpu.ptr == 0);
}
struct FakeSrvHeap final : ID3D12DescriptorHeap {
    ULONG refs = 1;
    SIZE_T cpu_base = 0x10000;
    UINT64 gpu_base = 0x20000;
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID, void** out) override { *out = this; AddRef(); return S_OK; }
    ULONG STDMETHODCALLTYPE AddRef() override { return ++refs; }
    ULONG STDMETHODCALLTYPE Release() override { CHECK(refs); return --refs; }
    HRESULT STDMETHODCALLTYPE GetPrivateData(REFGUID, UINT*, void*) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE SetPrivateData(REFGUID, UINT, const void*) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE SetPrivateDataInterface(REFGUID, const IUnknown*) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE SetName(LPCWSTR) override { return S_OK; }
    HRESULT STDMETHODCALLTYPE GetDevice(REFIID, void**) override { return E_NOTIMPL; }
    D3D12_DESCRIPTOR_HEAP_DESC STDMETHODCALLTYPE GetDesc() override { return {}; }
    D3D12_CPU_DESCRIPTOR_HANDLE STDMETHODCALLTYPE GetCPUDescriptorHandleForHeapStart() override {
        return D3D12_CPU_DESCRIPTOR_HANDLE{cpu_base};
    }
    D3D12_GPU_DESCRIPTOR_HANDLE STDMETHODCALLTYPE GetGPUDescriptorHandleForHeapStart() override {
        return D3D12_GPU_DESCRIPTOR_HANDLE{gpu_base};
    }
};
void font_rebuild_tests() {
    // 1. Live font profile switch on a stalled GPU skips frames without touching ImGui, and gives up only after 30 s.
    {
        Fixture f;
        f.own_gpu(1);
        f.r.event = CreateEventW(nullptr, FALSE, FALSE, nullptr);
        f.fence.methods[9] = reinterpret_cast<void*>(+[](Fake*, UINT64, HANDLE) -> HRESULT { return S_OK; });
        f.r.dx_ready = true;
        f.r.draw_ready = true;
        f.r.context = reinterpret_cast<ImGuiContext*>(1);
        FakeSrvHeap heap;
        f.r.srv = &heap;
        f.r.loaded_font_profile = FontProfile::Base;
        f.a.locale.display_index = locale_index_from_code("JPN");
        CHECK(!f.r.rebuild_fonts_if_needed());
        CHECK(f.r.gpu_stalled && !f.r.gpu_abandoned && !f.a.off);
        const auto again = GetTickCount64();
        for (int i = 0; i < 20; ++i) CHECK(!f.r.rebuild_fonts_if_needed());
        CHECK(GetTickCount64() - again < 400); // only the first frame waits
        f.fence.fence_mode = 0;
        CHECK(f.r.gpu_ready(f.r.submitted) && !f.r.gpu_stalled);
        f.fence.fence_mode = 1;
        f.r.gpu_stalled = GetTickCount64() - 31000;
        CHECK(!f.r.gpu_ready(f.r.submitted) && f.r.gpu_abandoned && !f.r.draw_ready && f.a.off);
        f.r.context = nullptr;
        f.r.dx_ready = false;
        f.r.srv.Reset();
        CloseHandle(f.r.event);
        f.r.event = nullptr;
    }
    // 2. Live font profile switch with device removed retires GPU cleanly.
    {
        Fixture f;
        f.own_gpu(0);
        f.device.methods[37] = reinterpret_cast<void*>(+[](Fake*) -> HRESULT { return DXGI_ERROR_DEVICE_REMOVED; });
        f.r.dx_ready = true;
        f.r.draw_ready = true;
        f.r.context = reinterpret_cast<ImGuiContext*>(1);
        FakeSrvHeap heap;
        f.r.srv = &heap;
        f.r.loaded_font_profile = FontProfile::Base;
        f.a.locale.display_index = locale_index_from_code("KOR");
        CHECK(!f.r.rebuild_fonts_if_needed());
        CHECK(f.a.off && !f.r.draw_ready);
        f.r.context = nullptr;
        f.r.dx_ready = false;
        f.r.srv.Reset();
    }
    // 3. Repeated font SRV descriptor alloc/free stays balanced and never collides with HDR or Lua texture slots.
    {
        Fixture f;
        FakeSrvHeap heap;
        f.r.srv = &heap;
        f.r.descriptor_size = 32;
        f.r.descriptors[1] = true;  // simulated Lua texture
        f.r.descriptors[62] = true; // HDR UI SRV
        f.r.descriptors[63] = true; // HDR BG SRV
        ImGui_ImplDX12_InitInfo info = f.r.make_dx12_init_info(2, DXGI_FORMAT_R8G8B8A8_UNORM);
        for (int iter = 0; iter < 12; ++iter) {
            D3D12_CPU_DESCRIPTOR_HANDLE cpu{};
            D3D12_GPU_DESCRIPTOR_HANDLE gpu{};
            info.SrvDescriptorAllocFn(&info, &cpu, &gpu);
            CHECK(cpu.ptr == heap.cpu_base && gpu.ptr == heap.gpu_base);
            CHECK(f.r.descriptors[0] && f.r.descriptors[1] && f.r.descriptors[62] && f.r.descriptors[63]);
            info.SrvDescriptorFreeFn(&info, cpu, gpu);
            CHECK(!f.r.descriptors[0] && f.r.descriptors[1] && f.r.descriptors[62] && f.r.descriptors[63]);
        }
        f.r.srv.Reset();
    }
    // 4. Pairing Win32 teardown/reinit with DX12 platform-window teardown prevents GetWindowDpiScale AV (PF-112).
    {
        Fixture f;
        ImGuiContext* ctx = ImGui::CreateContext();
        CHECK(ctx != nullptr);
        Context current(ctx);
        auto& io = ImGui::GetIO();
        io.IniFilename = nullptr;
        io.LogFilename = nullptr;
        f.r.context = ctx;
        f.r.window = GetDesktopWindow();
        CHECK(f.r.ensure_win32_backend());
        CHECK(ImGui::GetMainViewport()->PlatformUserData != nullptr);
        // ImGui_ImplDX12_Shutdown() invokes DestroyPlatformWindows() which frees
        // main_viewport->PlatformUserData and PlatformHandle.
        ImGui::DestroyPlatformWindows();
        CHECK(ImGui::GetMainViewport()->PlatformUserData == nullptr);
        f.r.shutdown_dx12_and_win32_backends();
        CHECK(f.r.ensure_win32_backend());
        CHECK(ImGui::GetMainViewport()->PlatformUserData != nullptr &&
              ImGui::GetMainViewport()->PlatformHandle == f.r.window);

        build_overlay_font_atlas(io.Fonts, FontProfile::Jpn, nullptr, f.r.draw_fonts, f.r.font_cjk_ranges);
        unsigned char* tex_px = nullptr;
        int tex_w = 0, tex_h = 0;
        io.Fonts->GetTexDataAsRGBA32(&tex_px, &tex_w, &tex_h);
        CHECK(tex_px != nullptr && tex_w > 0 && tex_h > 0);
        release_font_atlas_cpu_buffers(io.Fonts, f.r.font_cjk_ranges);

        io.DisplaySize = ImVec2(1280.0f, 720.0f);
        io.DeltaTime = 1.0f / 60.0f;
        io.FontDefault = f.r.draw_fonts[0];
        io.MouseDrawCursor = true;
        io.AddMousePosEvent(320.0f, 240.0f);
        ImGui::NewFrame();
        ImGui::Begin("pf112_dpi_test");
        ImGui::TextUnformatted("ok");
        ImGui::End();
        ImGui::Render();
        ImDrawData* dd = ImGui::GetDrawData();
        CHECK(dd != nullptr && dd->Valid && dd->CmdListsCount > 0 && dd->TotalVtxCount > 0);

        f.r.shutdown_dx12_and_win32_backends();
        f.r.context = nullptr;
        ImGui::DestroyContext(ctx);
    }
}
}
int main() {
    try {
        resize_tests(); present_tests(); discovery_step_tests(); replacement_tests(); lost_chain_tests(); forwarding_tests(); creation_tests(); hdr_tests(); font_rebuild_tests();
        std::cout << "PASS native forwarding: exact args/HRESULT, resize cleanup failure/throw/timeout, Present1 parameters, scoped buffer refs, replacement releases old chain, HDR classification and composite shaders\n";
        return 0;
    } catch (const std::exception& e) { std::cerr << e.what() << '\n'; return 1; }
}
