// SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <bsx/reload_hook.h>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <string>
#include <thread>

#define CHECK(test) do { if (!(test)) { \
    std::fprintf(stderr, "test_reload.cpp(%d) failed: %s\n", __LINE__, #test); std::exit(1); \
} } while (false)

BSX_RELOAD_MODEL(uint32_t, 1);
namespace fs = std::filesystem;
using namespace std::chrono_literals;
namespace {
bsx_event_fn send = nullptr;
uint32_t model = 0;
bool allow = false, crashing = false;
unsigned declines = 0;
bsx_reload_info state{};
const auto owner = GetCurrentThreadId();

bsx_result subscribe(bsx_plugin*, uint32_t event, bsx_event_fn fn, void*) {
    CHECK(event == BSX_EVENT_FRAME && !send);
    if (!allow) return BSX_E_UNAVAILABLE;
    send = fn;
    return BSX_OK;
}
void frame(uint32_t, const void*, void* user) {
    CHECK(user == &model);
    static bool first = true;
    if (first) {
        first = false;
        send(BSX_EVENT_FRAME, nullptr, nullptr);
        std::thread other([] {
            CHECK(!bsx_reload_update(&model));
            send(BSX_EVENT_FRAME, nullptr, nullptr);
        });
        other.join();
        CHECK(!bsx_reload_update_v1(&model, 2, sizeof(model), alignof(uint32_t)));
        CHECK(!bsx_reload_update(nullptr));
    }
    const auto previous = model;
    const auto ok = bsx_reload_update(&model);
    state = bsx_reload_status();
    if (crashing) {
        CHECK(ok == (state.generation > 4) && (ok || model == previous));
        return;
    }
    CHECK(ok == (state.generation != 0));
    CHECK(model == previous + (ok ? 1u : 0u)); // declined trials never leak their writes
}
template<class Ready>
void wait(Ready ready) {
    const auto until = std::chrono::steady_clock::now() + 6s;
    do {
        send(BSX_EVENT_FRAME, nullptr, nullptr);
        if (!state.busy && ready()) return;
        std::this_thread::sleep_for(2ms);
    } while (std::chrono::steady_clock::now() < until);
    std::fprintf(stderr, "timeout: %s\n", state.message);
    std::exit(1);
}
}

int main(int argc, char** argv) {
    CHECK(argc == 7);
    auto root = fs::absolute("reload " + std::to_string(GetCurrentProcessId()) + "-" +
                             std::to_string(GetTickCount64()));
    CHECK(fs::create_directory(root));
    const auto dir = root / "Probe", a = dir / "Probe.A.dll", b = dir / "Probe.B.dll";
    CHECK(fs::create_directory(dir));
    CHECK(fs::copy_file(argv[1], a));

    const auto utf8 = root.u8string();
    bsx_interface api{};
    api.struct_size = sizeof(api);
    api.api_version = 3;
    api.plugin_dir_utf8 = reinterpret_cast<const char*>(utf8.c_str());
    api.subscribe = subscribe;
    api.log = [](bsx_plugin*, bsx_log_level, const char* text) {
        CHECK(GetCurrentThreadId() == owner);
        std::puts(text);
        declines += std::strstr(text, "declined") != nullptr;
    };
    bsx_reload_hook packet{1, {12}, -1};
    CHECK(!bsx_reload_hook_call(&packet) && packet.result == -1);
    CHECK(!bsx_reload_update(&model));
    CHECK(bsx_reload_subscribe(&api, nullptr, nullptr) == BSX_E_ARGS);
    CHECK(bsx_reload_subscribe(&api, frame, &model) == BSX_E_UNAVAILABLE);
    allow = true;
    CHECK(bsx_reload_subscribe(&api, frame, &model) == BSX_OK);
    CHECK(bsx_reload_subscribe(&api, frame, &model) == BSX_E_BUSY);
    // A first DLL that declines is tried again, with one log line, until it accepts.
    wait([] { return declines != 0; });
    const auto pause = std::chrono::steady_clock::now() + 1200ms;
    while (std::chrono::steady_clock::now() < pause) wait([] { return true; });
    CHECK(declines == 1 && !model && state.slot == '-');
    CHECK(SetEnvironmentVariableA("BSX_RELOAD_TEST_READY", "1"));
    wait([] { return state.slot == 'A'; });
    CHECK(model >= 1 && !bsx_reload_update(&model));
    CHECK(bsx_reload_status().generation == 0);

    CHECK(bsx_reload_hook_call(&packet) && packet.result == 13 && packet.input[0] == 12);
    packet.kind = 3;
    packet.result = -1;
    CHECK(!bsx_reload_hook_call(&packet) && packet.result == -1);
    for (int i = 2; i < 6; ++i) {
        CHECK(fs::copy_file(argv[i], b, fs::copy_options::overwrite_existing));
        bsx_reload_request();
        wait([&] { return std::string(state.message).find(i == 2 ? "declined" : "rejected") != std::string::npos; });
        CHECK(state.generation == 1 && !GetModuleHandleW(b.c_str()) && GetModuleHandleW(a.c_str()));
    }

    // New code that crashes in its trial counts as declined: the previous DLL runs that same frame.
    CHECK(fs::copy_file(argv[6], b, fs::copy_options::overwrite_existing));
    bsx_reload_request();
    wait([&] { return std::string(state.message).find("crashed (0xC0000005 at DLL+0x") != std::string::npos; });
    CHECK(state.generation == 1 && state.slot == 'A' && !GetModuleHandleW(b.c_str()));

    auto publish = [&] {
        CHECK(fs::copy_file(argv[1], dir / "stage.tmp"));
        fs::rename(dir / "stage.tmp", dir / "Probe.next.dll");
    };
    auto gate = reinterpret_cast<LONG(*)(LONG)>(
        reinterpret_cast<void(*)()>(GetProcAddress(GetModuleHandleW(a.c_str()), "test_gate")));
    CHECK(gate);
    packet.kind = 2;
    std::thread caller([&] { CHECK(bsx_reload_hook_call(&packet)); });
    const auto deadline = std::chrono::steady_clock::now() + 6s;
    while (!gate(0) && std::chrono::steady_clock::now() < deadline) std::this_thread::sleep_for(1ms);
    CHECK(gate(0) == 1);
    publish();
    const auto next = dir / "Probe.1.dll";
    while (!GetModuleHandleW(next.c_str()) && std::chrono::steady_clock::now() < deadline) {
        send(BSX_EVENT_FRAME, nullptr, nullptr);
        std::this_thread::sleep_for(2ms);
    }
    CHECK(GetModuleHandleW(next.c_str()));
    auto previous = model;
    for (int i = 0; i < 10; ++i) send(BSX_EVENT_FRAME, nullptr, nullptr);
    CHECK(state.busy && state.generation == 1 && model == previous + 10 && GetModuleHandleW(a.c_str()));
    CHECK(gate(1) == 1);
    caller.join();
    CHECK(packet.result == 13);
    wait([] { return state.generation == 2; });
    CHECK(state.slot == '1' && !GetModuleHandleW(a.c_str()));
    // A crash in the hook decision keeps the resident fallback until the next reload.
    packet = {4, {12}, -1};
    std::thread([&] { CHECK(!bsx_reload_hook_call(&packet)); }).join();
    packet.kind = 1;
    CHECK(!bsx_reload_hook_call(&packet) && packet.result == -1);
    send(BSX_EVENT_FRAME, nullptr, nullptr);
    CHECK(std::string(state.message).find("hook decision in DLL 1 crashed") != std::string::npos);
    for (unsigned n = 3; n <= 4; ++n) {
        publish();
        wait([&] { return state.generation == n; });
        CHECK(state.slot == (n % 2 ? '2' : '1'));
        CHECK(!GetModuleHandleW(a.c_str()));
        CHECK(bsx_reload_hook_call(&packet) && packet.result == 13);
        packet.result = -1;
    }
    // The accepted DLL crashes later: it isn't called again, and the next build takes over.
    crashing = true;
    model = 500000;
    send(BSX_EVENT_FRAME, nullptr, nullptr);
    CHECK(std::string(state.message).find("update in DLL 1 crashed") != std::string::npos && state.generation == 4);
    model = 1;
    send(BSX_EVENT_FRAME, nullptr, nullptr);
    publish();
    wait([] { return state.generation == 5; });
    crashing = false;
    CHECK(state.slot == '2' && model > 1);
    // A foreign reference must stop future reloads without touching the live image.
    HMODULE held = LoadLibraryW((dir / "Probe.2.dll").c_str());
    CHECK(held);
    bsx_reload_request();
    wait([] { return state.stopped; });
    CHECK(state.slot == 'A' && state.generation == 6 && FreeLibrary(held));
    bsx_reload_request();
    for (int i = 0; i < 10; ++i) send(BSX_EVENT_FRAME, nullptr, nullptr);
    CHECK(state.stopped && state.slot == 'A' && state.generation == 6);
    std::puts("PASS: FRAME bounds, rollback, schema, owner, crashes, retries, watch slots and uncertain release");
}
