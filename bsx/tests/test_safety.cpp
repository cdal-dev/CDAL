// Real fixture faults and process-death recovery, without game files or game hooks.
#include "../src/loader.hpp"
#include <cdal/cdal.h>
#include <algorithm>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <iterator>
#include <vector>
#if defined(_WIN32)
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#else
#include <sys/wait.h>
#include <unistd.h>
#endif

static int failures = 0;
#define CHECK(c) do { if (!(c)) { std::fprintf(stderr, "%d: %s\n", __LINE__, #c); ++failures; } } while (0)
std::string read(const std::filesystem::path& path) {
    std::ifstream f(path); return {std::istreambuf_iterator<char>(f), {}};
}
int child(const char* exe, const std::filesystem::path& plugins, const std::filesystem::path& scratch) {
#ifdef _WIN32
    std::wstring cmd = L"\"" + std::filesystem::path(exe).wstring() + L"\" --crash-load \"" +
                       plugins.wstring() + L"\" \"" + scratch.wstring() + L"\"";
    STARTUPINFOW si{}; si.cb = sizeof si;
    PROCESS_INFORMATION pi{};
    if (!CreateProcessW(nullptr, cmd.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi)) return -1;
    const auto wait = WaitForSingleObject(pi.hProcess, 10000);
    DWORD code = 0;
    if (wait != WAIT_OBJECT_0) TerminateProcess(pi.hProcess, 99);
    GetExitCodeProcess(pi.hProcess, &code);
    CloseHandle(pi.hThread); CloseHandle(pi.hProcess);
    return static_cast<int>(code);
#else
    const auto pid = fork();
    if (pid == 0) { execl(exe, exe, "--crash-load", plugins.c_str(), scratch.c_str(), nullptr); _exit(99); }
    int status = 0;
    if (pid < 0 || waitpid(pid, &status, 0) != pid) return -1;
    return WIFEXITED(status) ? WEXITSTATUS(status) : -1;
#endif
}
int main(int argc, char** argv) {
    const bool crash = argc == 4 && std::string(argv[1]) == "--crash-load";
    if ((!crash && argc != 3)) return 2;
    const std::filesystem::path plugins = argv[crash ? 2 : 1], scratch = argv[crash ? 3 : 2];
    std::filesystem::create_directories(scratch);
    const auto marker = scratch / "loading-plugin.txt", ini = scratch / "bsx.ini";
#ifdef _WIN32
    const auto load_ini = plugins / "c_interrupted.dll.ini", deferred_ini = plugins / "b_healthy.dll.ini";
#else
    const auto load_ini = plugins / "c_interrupted.so.ini", deferred_ini = plugins / "b_healthy.so.ini";
#endif
    bsx::Config config;
    config.plugin_dir = plugins;
    config.log_path = scratch / "bsx.log";
    static std::vector<std::string> crash_contexts;
    crash_contexts.clear();
    config.crash_context_sink = [](const char* ctx) noexcept {
        crash_contexts.emplace_back(ctx ? ctx : "<null>");
    };
    int hooks = 0;
    config.enable_event = [&](std::uint32_t) { ++hooks; return std::string(); };
    if (crash) { bsx::Loader loader(config); loader.run(); return 98; }
    std::filesystem::remove(marker); std::filesystem::remove(ini);
    const auto skipped = scratch / "skipped-plugins.txt";
    std::filesystem::remove(skipped);
    std::filesystem::remove(load_ini); std::filesystem::remove(deferred_ini);
    {
        bsx::Loader loader(config); loader.run();
        const auto* healthy = static_cast<const int*>(loader.get_service("healthy-count"));
        const auto* faulty = static_cast<const bsx_interface*>(loader.get_service("Faulty"));
        CHECK(healthy && faulty);
        if (!healthy || !faulty) return 1;
        // BSX.Overlay.Host/1: which plugin an address belongs to, and who was switched off.
        const auto* host = static_cast<const bsx_overlay_host_service_v1*>(loader.get_service(BSX_OVERLAY_HOST_SERVICE_V1));
        CHECK(host && host->struct_size == sizeof(*host) && !loader.get_public_service(BSX_OVERLAY_HOST_SERVICE_V1));
        if (!host) return 1;
        int host_local = 0;
        auto* healthy_plugin = host->plugin_from_address(host->context, healthy);
        CHECK(healthy_plugin && healthy_plugin->name == "Healthy");
        CHECK(!host->plugin_from_address(host->context, nullptr) && !host->plugin_from_address(host->context, &host_local));
        CHECK(!host->plugin_from_address(host->context, reinterpret_cast<const void*>(&child)));
        CHECK(loader.register_service(healthy_plugin, BSX_OVERLAY_HOST_SERVICE_V1, &host_local) == BSX_E_ARGS);
        static std::vector<std::string> stopped;
        stopped.clear();
        CHECK(host->watch_stopped(host->context, nullptr, nullptr, nullptr) == BSX_E_ARGS);
        CHECK(host->watch_stopped(host->context, healthy_plugin, [](void* user, bsx_plugin* p, const char* name) {
            if (p->name == name) static_cast<std::vector<std::string>*>(user)->push_back(name);
        }, &stopped) == BSX_OK);
        const int before = *healthy;
        loader.send(BSX_EVENT_FRAME, nullptr);
        loader.send(BSX_EVENT_FRAME, nullptr);
        CHECK(*healthy == before + 2);
        CHECK(!loader.get_service("Faulty") && faulty->self->callbacks_off);
        CHECK(stopped == std::vector<std::string>{"Faulty"});
        const int enabled = hooks;
        CHECK(faulty->subscribe(faulty->self, BSX_EVENT_SAVE_LOAD, [](uint32_t, const void*, void*) {}, nullptr) == BSX_E_ARGS);
        CHECK(hooks == enabled); // rejected subscriptions must not install a hook
        const auto log = read(config.log_path);
        CHECK(log.find("[Faulty] a callback for event 2") != std::string::npos);
#if defined(_WIN32) && defined(_MSC_VER)
        CHECK(log.find("fault 0xC0000005 at ") != std::string::npos);
#endif
        CHECK(log.find("FAULTY SECOND CALLBACK RAN") == std::string::npos);
        CHECK(!std::filesystem::exists(marker));
    }
    { std::ofstream f(deferred_ini); f << "[Test]\nFaultDeferred=1\n"; }
    {
        bsx::Loader loader(config); loader.run(); loader.send(BSX_EVENT_FRAME, nullptr);
        CHECK(!loader.get_service("Healthy"));
        CHECK(read(config.log_path).find("[Healthy] a deferred call") != std::string::npos);
    }
    {
        auto has_ctx = [&](const std::string& needle) {
            return std::any_of(crash_contexts.begin(), crash_contexts.end(),
                               [&](const std::string& s) { return s.find(needle) != std::string::npos; });
        };
        CHECK(has_ctx("BSX plugin: Faulty (FRAME)"));
        CHECK(has_ctx("BSX plugin: Healthy (deferred)"));
        CHECK(!crash_contexts.empty() && crash_contexts.back() == "<null>");
        auto find_feature = [&](const char* owner, cdal_feature_info& out) -> bool {
            const uint32_t n = cdal_feature_count();
            for (uint32_t i = 0; i < n; ++i) {
                cdal_feature_info info{};
                info.struct_size = sizeof info;
                if (cdal_feature_at(i, &info) == CDAL_OK &&
                    std::strcmp(info.owner, owner) == 0 &&
                    std::strcmp(info.feature, "plugin") == 0) {
                    out = info;
                    return true;
                }
            }
            return false;
        };
        cdal_feature_info info{};
        CHECK(find_feature("Faulty", info) && info.state == CDAL_FEATURE_OFF &&
              std::strstr(info.reason, "event 2") != nullptr);
        CHECK(find_feature("Healthy", info) && info.state == CDAL_FEATURE_OFF &&
              std::strstr(info.reason, "deferred call") != nullptr);
    }
    std::filesystem::remove(deferred_ini);
    { std::ofstream f(ini); f << "[BSX]\nSafeMode=1\n"; }
    {
        bsx::Loader loader(config); loader.run();
        CHECK(loader.plugin_count() == 3 && !loader.is_loaded("Interrupted"));
        loader.flush_log();
        CHECK(read(config.log_path).find("SafeMode=1: no plugins loaded") != std::string::npos);
        CHECK(!std::filesystem::exists(marker));
    }
    std::filesystem::remove(ini);
    { std::ofstream f(load_ini); f << "[Test]\nExitDuringLoad=1\n"; }
    CHECK(child(argv[0], plugins, scratch) == 86);
    CHECK(read(marker).find("Interrupted (c_interrupted.") != std::string::npos);
    {
        bsx::Loader loader(config); loader.run();
        // Only the interrupted plugin is held back; the others load.
        CHECK(loader.plugin_count() == 3 && !loader.is_loaded("Interrupted") && loader.is_loaded("Healthy"));
        loader.flush_log();
        CHECK(read(config.log_path).find("interrupted plugin load: Interrupted") != std::string::npos);
        CHECK(!std::filesystem::exists(marker) && std::filesystem::exists(skipped));
    }
    // That start was clean, so the next one tries again. A second death holds it until it changes.
    CHECK(child(argv[0], plugins, scratch) == 86);
    for (int start = 0; start < 2; ++start) {
        bsx::Loader loader(config); loader.run();
        CHECK(!loader.is_loaded("Interrupted") && loader.is_loaded("Healthy"));
        loader.flush_log();
        CHECK(read(config.log_path).find("the game stopped twice while it was loading") != std::string::npos);
        CHECK(!std::filesystem::exists(marker) && std::filesystem::exists(skipped));
    }
    std::filesystem::remove(load_ini);
    {   // An updated DLL is tried again at once, and a clean load forgets the interruption.
        // This process has the DLL loaded, so the remembered copy is the one made different here.
        auto text = read(skipped);
        const auto name = text.find(load_ini.stem().u8string());
        CHECK(name != std::string::npos && text[name - 1] == '\t');
        text.insert(name - 1, "9");
        { std::ofstream f(skipped, std::ios::binary); f << text; }
        bsx::Loader loader(config); loader.run();
        CHECK(loader.plugin_count() == 3 && loader.is_loaded("Interrupted"));
        CHECK(!std::filesystem::exists(marker) && !std::filesystem::exists(skipped));
    }
    {   // One interruption, one skipped start, then a start that works.
        { std::ofstream f(load_ini); f << "[Test]\nExitDuringLoad=1\n"; }
        CHECK(child(argv[0], plugins, scratch) == 86);
        std::filesystem::remove(load_ini);
        { bsx::Loader loader(config); loader.run(); CHECK(!loader.is_loaded("Interrupted")); }
        { bsx::Loader loader(config); loader.run(); CHECK(loader.is_loaded("Interrupted")); }
        CHECK(!std::filesystem::exists(skipped));
    }
    {   // A marker that names no plugin file still loads nothing, and stays until it is deleted.
        for (const char* text : {"damaged", "Odd (x)\n../x.dll", ""}) {
            { std::ofstream f(marker, std::ios::binary); f << text; }
            bsx::Loader loader(config); loader.run();
            CHECK(loader.plugin_count() == 3 && !loader.is_loaded("Healthy"));
            loader.flush_log();
            CHECK(read(config.log_path).find("SafeMode: interrupted plugin load: ") != std::string::npos);
            CHECK(std::filesystem::exists(marker) && !std::filesystem::exists(skipped));
        }
        std::filesystem::remove(marker);
        bsx::Loader loader(config); loader.run();
        CHECK(loader.is_loaded("Healthy") && loader.is_loaded("Interrupted"));
    }
    if (!failures) std::puts("BSX safety checks passed (callback/defer faults, SafeMode, process-death marker recovery)");
    return failures ? 1 : 0;
}
