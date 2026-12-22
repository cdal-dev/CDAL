// SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0
#include "../src/loader.hpp"
#include "../src/window_input.hpp"
#include <cstdio>
#include <fstream>
#include <iterator>
#include <stdexcept>
#if defined(_WIN32)
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#endif

static int failures = 0;
#define CHECK(c) do { if (!(c)) { std::fprintf(stderr, "%d: %s\n", __LINE__, #c); ++failures; } } while (0)
namespace {
constexpr uint32_t down = 0x100, up = 0x101;
constexpr intptr_t scan = (0x3f << 16) | 1; // F5
struct Seen {
    std::vector<bsx_key_event> keys;
    std::thread::id thread;
};
void record(uint32_t event, const void* data, void* user) {
    auto& seen = *static_cast<Seen*>(user);
    CHECK(event == BSX_EVENT_KEY);
    seen.keys.push_back(*static_cast<const bsx_key_event*>(data));
    seen.thread = std::this_thread::get_id();
}
void plugin(bsx_plugin& p, const char* name) {
    p.name = name; p.api_version = 3; p.state = BSX_PLUGIN_LOADED; p.ready = p.decided = true;
}
void frame(bsx::Loader& l) { const bsx_frame_event e{sizeof e, 1}; l.send(BSX_EVENT_FRAME, &e); }
std::string read(const std::filesystem::path& p) { std::ifstream f(p); return {std::istreambuf_iterator<char>(f), {}}; }

#if defined(_WIN32)
std::atomic<unsigned> forwarded{0};
LRESULT CALLBACK window_proc(HWND w, UINT msg, WPARAM wp, LPARAM lp) {
    if (msg == WM_KEYDOWN || msg == WM_KEYUP) { ++forwarded; return 12345; }
    if (msg == WM_DESTROY) PostQuitMessage(0);
    return DefWindowProcW(w, msg, wp, lp);
}
void window_test(bsx::Config config) {
    config.log_path = config.log_path.parent_path() / "window.log";
    bsx::Loader loader(config);
    bsx_plugin p; plugin(p, "window"); Seen seen;
    CHECK(loader.subscribe(&p, BSX_EVENT_KEY, record, &seen) == BSX_OK);
    std::atomic<HWND> hwnd{nullptr};
    std::thread window_thread([&] {
        WNDCLASSW cls{}; cls.lpfnWndProc = window_proc; cls.hInstance = GetModuleHandleW(nullptr); cls.lpszClassName = L"BSXOfflineKeys";
        RegisterClassW(&cls);
        const auto w = CreateWindowExW(0, cls.lpszClassName, L"Offline test", WS_OVERLAPPEDWINDOW, 0, 0, 640, 480,
                                      nullptr, nullptr, cls.hInstance, nullptr);
        hwnd = w; // deliberately hidden: no activation, injected hardware input or game window
        MSG msg{};
        while (GetMessageW(&msg, nullptr, 0, 0) > 0) DispatchMessageW(&msg);
        UnregisterClassW(cls.lpszClassName, cls.hInstance);
    });
    for (int i = 0; i < 400 && !hwnd.load(); ++i) Sleep(5);
    const auto w = hwnd.load(); CHECK(w != nullptr);
    if (w) {
        bsx::WindowInput input(loader, loader.key_observer());
        CHECK(input.request_window(reinterpret_cast<uintptr_t>(w)));
        input.poll();
        for (int i = 0; i < 400 && !input.window(); ++i) Sleep(5);
        CHECK(input.window() == reinterpret_cast<uintptr_t>(w));
        if (!input.window()) { PostMessageW(w, WM_CLOSE, 0, 0); window_thread.join(); return; }
        input.poll(); // remove the temporary installation courier
        auto* service = input.service();
        bsx::WindowInputSnapshot diagnostic;
        CHECK(service->snapshot(service->context, &diagnostic));
        CHECK(diagnostic.attached == reinterpret_cast<uintptr_t>(w));
        CHECK(diagnostic.requested == diagnostic.attached && diagnostic.window_thread == GetWindowThreadProcessId(w, nullptr));
        frame(loader); seen.keys.clear();
        SendMessageW(w, WM_SETFOCUS, 0, 0);
        const auto before = forwarded.load();
        CHECK(SendMessageW(w, WM_KEYDOWN, VK_F5, scan) == 12345);
        CHECK(SendMessageW(w, WM_KEYUP, VK_F5, scan | (intptr_t(1) << 31)) == 12345);
        CHECK(forwarded == before + 2 && seen.keys.empty());
        frame(loader);
        CHECK(seen.keys.size() == 2 && seen.thread == std::this_thread::get_id());
        CHECK(service->snapshot(service->context, &diagnostic));
        CHECK(diagnostic.keys_before == 2 && diagnostic.keys_forwarded == 2 && diagnostic.keys_focus_dropped == 0);
        const bsx::WindowFilter filter = [](uintptr_t, uint32_t msg, uintptr_t key, intptr_t, intptr_t* result, void*) {
            if (msg == WM_KEYDOWN && key == VK_F6) { *result = 6789; return true; }
            return false;
        };
        CHECK(service->set_filter(service->context, reinterpret_cast<uintptr_t>(w), filter, nullptr));
        CHECK(service->set_filter(service->context, reinterpret_cast<uintptr_t>(w), filter, nullptr)); // the same again
        CHECK(!service->set_filter(service->context, reinterpret_cast<uintptr_t>(w), filter, &seen));  // one handler only
        CHECK(SendMessageW(w, WM_KEYDOWN, VK_F6, scan) == 6789);
        CHECK(forwarded == before + 2); // overlay-like handling, same observer still sees F6
        frame(loader); CHECK(seen.keys.back().virtual_key == VK_F6);
        SendMessageW(w, WM_KILLFOCUS, 0, 0); frame(loader);
        CHECK(seen.keys.back().virtual_key == 0 && (seen.keys.back().flags & BSX_KEY_RESET));
        CHECK(SendMessageW(w, WM_KEYDOWN, VK_F5, scan) == 12345); // forwarded to native, focus filter drops observation
        CHECK(service->snapshot(service->context, &diagnostic));
        CHECK(diagnostic.keys_before == 4 && diagnostic.keys_forwarded == 3 && diagnostic.keys_focus_dropped == 1);
        CHECK(diagnostic.consumed == 1 && diagnostic.focus_changes >= 2 && !diagnostic.focused);
        CHECK(diagnostic.last_key == VK_F5);
        frame(loader); CHECK(seen.keys.back().virtual_key == 0);
        // Attached while another window was in front, then brought to the front
        // with no activation message reaching the subclass (3460 relaunch).
        static HWND front = nullptr; front = w;
        bsx::set_foreground_source_for_tests([] { return reinterpret_cast<uintptr_t>(front); });
        SendMessageW(w, WM_SYSKEYDOWN, VK_F10, scan); // native default handling
        CHECK(service->snapshot(service->context, &diagnostic));
        CHECK(diagnostic.focused && diagnostic.keys_forwarded == 4 && diagnostic.keys_focus_dropped == 1);
        frame(loader); CHECK(seen.keys.back().virtual_key == VK_F10);
        SendMessageW(w, WM_KILLFOCUS, 0, 0);
        front = nullptr; // another window in front: a stray key stays dropped
        CHECK(SendMessageW(w, WM_KEYDOWN, VK_F5, scan) == 12345);
        CHECK(service->snapshot(service->context, &diagnostic));
        CHECK(!diagnostic.focused && diagnostic.keys_focus_dropped == 2);
        bsx::set_foreground_source_for_tests(nullptr);
        PostMessageW(w, WM_CLOSE, 0, 0);
        window_thread.join(); CHECK(!input.window());
        // The game makes a new window: the same handler follows it there, another one can't.
        HWND next = CreateWindowExW(0, L"STATIC", L"", WS_POPUP, 0, 0, 640, 480, nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);
        CHECK(next && !service->set_filter(service->context, reinterpret_cast<uintptr_t>(next), filter, &seen));
        CHECK(service->set_filter(service->context, reinterpret_cast<uintptr_t>(next), filter, nullptr));
        const auto pump = [] { MSG m; while (PeekMessageW(&m, nullptr, 0, 0, PM_REMOVE)) DispatchMessageW(&m); };
        for (int i = 0; i < 400 && !input.window(); ++i) { input.poll(); pump(); Sleep(5); }
        CHECK(input.window() == reinterpret_cast<uintptr_t>(next));
        CHECK(SendMessageW(next, WM_KEYDOWN, VK_F6, scan) == 6789);
        DestroyWindow(next); CHECK(!input.window());
    } else { // only the synthetic test thread is addressed
        PostThreadMessageW(GetThreadId(window_thread.native_handle()), WM_QUIT, 0, 0); window_thread.join();
    }
}
#endif
}

int main(int argc, char** argv) {
    if (argc != 2) return 2;
    const std::filesystem::path root = argv[1]; std::filesystem::create_directories(root);
    bsx::Config config; config.plugin_dir = root / "absent"; config.log_path = root / "keys.log";
    std::vector<uint32_t> enabled;
    config.enable_event = [&](uint32_t e) { enabled.push_back(e); return std::string{}; };
    {
        bsx::Loader l(config); bsx_plugin a, b; plugin(a, "Plugin A"); plugin(b, "Plugin B");
        Seen raw, first, second;
        auto* service = static_cast<bsx_hotkeys_service_v1*>(l.get_service(BSX_HOTKEYS_SERVICE));
        CHECK(service && service->api_version == 1 && service->struct_size == sizeof(*service));
        uint64_t one = 0, two = 0;
        CHECK(service->register_key(&a, 0x74, BSX_KEY_MOD_CTRL, record, &first, "a", &one) == BSX_OK);
        CHECK(service->register_key(&b, 0x74, BSX_KEY_MOD_CTRL, record, &second, "b", &two) == BSX_OK);
        CHECK(enabled == std::vector<uint32_t>({BSX_EVENT_FRAME, BSX_EVENT_KEY}));
        CHECK(l.subscribe(&a, BSX_EVENT_KEY, record, &raw) == BSX_OK);
        CHECK(l.register_service(&a, BSX_HOTKEYS_SERVICE, &a) == BSX_E_ARGS);
        CHECK(l.register_service(&a, BSX_COSAVE_SERVICE, &a) == BSX_E_ARGS);
        CHECK(service->register_key(&a, 256, 0, record, &first, nullptr, &one) == BSX_E_ARGS);
        CHECK(service->register_key(&a, 1, 16, record, &first, nullptr, &one) == BSX_E_ARGS);
        CHECK(service->remove(&b, one) == BSX_E_NOT_FOUND);
        std::thread producer([&] {
            auto& q = l.key_observer();
            q.observe(down, 0x74, scan, BSX_KEY_MOD_CTRL);
            q.observe(down, 0x74, scan | (intptr_t(1) << 30), BSX_KEY_MOD_CTRL);
            q.observe(up, 0x74, scan | (intptr_t(1) << 31), BSX_KEY_MOD_CTRL);
            q.observe(down, 0x74, scan, BSX_KEY_MOD_CTRL | BSX_KEY_MOD_SHIFT);
            q.observe(0x104, 0x41, scan | (intptr_t(1) << 24), BSX_KEY_MOD_ALT);
            q.observe(0x102, 'a', 0, 0); // text is not a key event
            q.observe(down, 256, 0, 0);
        }); producer.join();
        CHECK(raw.keys.empty() && first.keys.empty());
        frame(l);
        CHECK(raw.keys.size() == 5 && first.keys.size() == 1 && second.keys.size() == 1);
        CHECK(raw.thread == std::this_thread::get_id() && first.thread == raw.thread);
        CHECK(raw.keys[0].scan_code == 0x3f && raw.keys[1].repeat == 1 && raw.keys[2].down == 0);
        CHECK(raw.keys[4].flags == BSX_KEY_EXTENDED && raw.keys[4].modifiers == BSX_KEY_MOD_ALT);
        l.flush_log(); CHECK(read(config.log_path).find("hotkey conflict: VK 116 modifiers 1 [b] with Plugin A [a]; both still fire") != std::string::npos);
        // Wrong-thread FRAME cannot deliver queued input.
        l.key_observer().observe(up, 0x41, scan, 0);
        std::thread wrong([&] { frame(l); }); wrong.join(); CHECK(raw.keys.size() == 5);
        frame(l); CHECK(raw.keys.size() == 6);
        // Unsubscribe only removes raw subscriptions, not service registrations.
        CHECK(l.unsubscribe(&a, BSX_EVENT_KEY, record) == BSX_OK);
        l.key_observer().observe(down, 0x74, scan, BSX_KEY_MOD_CTRL);
        CHECK(service->remove(&a, one) == BSX_OK); frame(l);
        CHECK(first.keys.size() == 1 && second.keys.size() == 2 && raw.keys.size() == 6);
        CHECK(service->remove(&a, one) == BSX_E_NOT_FOUND);
        CHECK(l.subscribe(&a, BSX_EVENT_KEY, record, &raw) == BSX_OK);
        l.key_observer().observe(0x8, 0, 0, 0); frame(l);
        CHECK(raw.keys.back().virtual_key == 0 && (raw.keys.back().flags & BSX_KEY_RESET));
        CHECK(!raw.keys[raw.keys.size() - 2].down && (raw.keys[raw.keys.size() - 2].flags & BSX_KEY_RESET));
        const auto hot_count = second.keys.size();
        for (int i = 0; i < 300; ++i) l.key_observer().observe(down, 0x74, scan | (intptr_t(1) << 30), BSX_KEY_MOD_CTRL);
        frame(l); CHECK(second.keys.size() == hot_count);
        l.flush_log(); CHECK(read(config.log_path).find("queue overflow/contention") != std::string::npos);
        // Faults cancel only the offending plugin; another owner's key survives.
        bsx_plugin bad; plugin(bad, "Faulty"); uint64_t bad_token = 0;
        CHECK(service->register_key(&bad, 0x74, 1, [](uint32_t, const void*, void*) { throw std::runtime_error("test"); },
            nullptr, nullptr, &bad_token) == BSX_OK);
        l.key_observer().observe(down, 0x74, scan, 1); frame(l);
        CHECK(bad.callbacks_off && second.keys.size() == hot_count + 1);
        CHECK(service->remove(&bad, bad_token) == BSX_E_NOT_FOUND);
        b.ready = false; l.key_observer().observe(down, 0x74, scan, 1); frame(l);
        CHECK(second.keys.size() == hot_count + 1); b.ready = true;
        // A reset during a drain invalidates its remaining copied downs.
        CHECK(l.subscribe(&a, BSX_EVENT_KEY, [](uint32_t, const void* data, void* user) {
            const auto& e = *static_cast<const bsx_key_event*>(data);
            if (e.virtual_key == 0x72 && e.down) static_cast<bsx::Loader*>(user)->key_observer().reset();
        }, &l) == BSX_OK);
        l.key_observer().observe(down, 0x72, scan, 0);
        l.key_observer().observe(down, 0x74, scan, 1); frame(l);
        CHECK(second.keys.size() == hot_count + 1); frame(l);
        CHECK(raw.keys.back().virtual_key == 0 && (raw.keys.back().flags & BSX_KEY_RESET));
        struct Removal { bsx::Loader* loader; bsx_plugin* owner; uint64_t token = 0; unsigned calls = 0; } self{&l, &a};
        CHECK(service->register_key(&a, 0x73, 0, [](uint32_t, const void*, void* user) {
            auto& r = *static_cast<Removal*>(user); ++r.calls;
            CHECK(r.loader->remove_hotkey(r.owner, r.token) == BSX_OK);
        }, &self, "self removal", &self.token) == BSX_OK);
        l.key_observer().observe(down, 0x73, scan, 0);
        l.key_observer().observe(down, 0x73, scan, 0); frame(l);
        CHECK(self.calls == 1);
    }
    config.keys = false;
    {
        bsx::Loader l(config); bsx_plugin p; plugin(p, "Disabled"); Seen s; uint64_t token = 777;
        CHECK(l.subscribe(&p, BSX_EVENT_KEY, record, &s) == BSX_E_UNAVAILABLE);
        CHECK(l.register_hotkey(&p, 0x74, 0, record, &s, nullptr, &token) == BSX_E_UNAVAILABLE && token == 777);
    }
    config.keys = true;
    {   // [BSX] Gamepad=1: controller buttons become KEY events at FRAME, with BSX_KEY_GAMEPAD.
        struct Pad { bsx::PadState state; bool connected = true, focused = true; unsigned reads = 0; } pad;
        auto source = [](void* user, uint32_t index, bsx::PadState& out) {
            auto& p = *static_cast<Pad*>(user);
            if (index != 0) return false;
            ++p.reads; if (!p.connected) return false;
            out = p.state; return true;
        };
        auto focus = [](void* user) { return static_cast<Pad*>(user)->focused; };
        auto pad_config = config; pad_config.gamepad = true;
        bsx::Loader l(pad_config); bsx_plugin p; plugin(p, "Pad"); Seen raw, hot; uint64_t token = 0;
        l.set_gamepad_source_for_tests(source, &pad, focus);
        CHECK(l.subscribe(&p, BSX_EVENT_KEY, record, &raw) == BSX_OK);
        CHECK(l.register_hotkey(&p, 0xC3, 0, record, &hot, "pad A", &token) == BSX_OK);
        frame(l); CHECK(raw.keys.empty());
        pad.state.buttons = 0x1000 | 0x0001; // A and d-pad up
        frame(l);
        CHECK(raw.keys.size() == 2 && hot.keys.size() == 1);
        CHECK(raw.keys[0].virtual_key == 0xC3 && raw.keys[0].down == 1 && raw.keys[0].flags == BSX_KEY_GAMEPAD &&
              raw.keys[0].scan_code == 0 && raw.keys[0].modifiers == 0);
        CHECK(raw.keys[1].virtual_key == 0xCB && raw.keys[1].down == 1);
        frame(l); CHECK(raw.keys.size() == 2); // held: no repeats
        pad.state.buttons = 0x0001; pad.state.right_trigger = 200; pad.state.left_x = -20000;
        frame(l);
        CHECK(raw.keys.size() == 5 && hot.keys.size() == 1);
        CHECK(raw.keys[2].virtual_key == 0xC3 && raw.keys[2].down == 0);   // A up
        CHECK(raw.keys[3].virtual_key == 0xCA && raw.keys[3].down == 1);   // right trigger
        CHECK(raw.keys[4].virtual_key == 0xD6 && raw.keys[4].down == 1);   // left stick left
        pad.focused = false; frame(l);  // focus loss releases every held button
        CHECK(raw.keys.size() == 8);
        for (size_t i = 5; i < 8; ++i) CHECK(raw.keys[i].down == 0 && (raw.keys[i].flags & BSX_KEY_GAMEPAD));
        pad.focused = true; pad.connected = false; frame(l); // the next read sees no controller
        const unsigned reads = pad.reads;
        for (unsigned i = 0; i < bsx::GamepadObserver::retry_polls; ++i) frame(l);
        CHECK(pad.reads == reads); // a missing controller is not asked again at once
        pad.connected = true; pad.state = {}; pad.state.buttons = 0x1000; frame(l);
        CHECK(pad.reads == reads + 1 && hot.keys.size() == 2);
        pad_config.gamepad = false;
    }
    {   // Mouse middle (VK_MBUTTON=0x04) and X1/X2 side buttons (0x05/0x06); L/R clicks ignored.
        bsx::Loader l(config); bsx_plugin p; plugin(p, "Mouse"); Seen raw, hot; uint64_t tok = 0;
        CHECK(l.subscribe(&p, BSX_EVENT_KEY, record, &raw) == BSX_OK);
        CHECK(l.register_hotkey(&p, 0x05, 1, record, &hot, "ctrl+mouse4", &tok) == BSX_OK);
        l.key_observer().observe(0x0201, 0, 0, 0); // WM_LBUTTONDOWN ignored
        l.key_observer().observe(0x0204, 0, 0, 0); // WM_RBUTTONDOWN ignored
        l.key_observer().observe(0x0207, 0, 0, 0); // WM_MBUTTONDOWN
        l.key_observer().observe(0x0208, 0, 0, 0); // WM_MBUTTONUP
        l.key_observer().observe(0x020B, uintptr_t(1) << 16, 0, 1); // WM_XBUTTONDOWN X1 + Ctrl
        l.key_observer().observe(0x020B, uintptr_t(2) << 16, 0, 0); // WM_XBUTTONDOWN X2
        l.key_observer().observe(0x020C, uintptr_t(2) << 16, 0, 0); // WM_XBUTTONUP X2
        frame(l);
        CHECK(raw.keys.size() == 5 && hot.keys.size() == 1);
        CHECK(raw.keys[0].virtual_key == 0x04 && raw.keys[0].down == 1);
        CHECK(raw.keys[1].virtual_key == 0x04 && raw.keys[1].down == 0);
        CHECK(raw.keys[2].virtual_key == 0x05 && raw.keys[2].down == 1 && raw.keys[2].modifiers == 1);
        CHECK(raw.keys[3].virtual_key == 0x06 && raw.keys[3].down == 1);
        CHECK(raw.keys[4].virtual_key == 0x06 && raw.keys[4].down == 0);
        CHECK(hot.keys[0].virtual_key == 0x05 && hot.keys[0].modifiers == 1);
    }
#if defined(_WIN32)
    window_test(config);
#endif
    if (!failures) std::puts("PASS keys: window forwarding, FRAME delivery, hotkeys, conflicts, cancellation, focus/overflow, isolation and gamepad buttons");
    return failures ? 1 : 0;
}
