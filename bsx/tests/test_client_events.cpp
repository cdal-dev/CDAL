// BSX.Events/1: standalone mods as event subscribers, their crash rule and their handles.
#include "../src/loader.hpp"
#include "../src/camera.hpp"
#include <cdal/cdal.h>
#include <algorithm>
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <exception>
#include <fstream>
#include <iterator>
#include <thread>
#include <vector>
#if defined(_WIN32)
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#else
#include <dlfcn.h>
#endif

static int failures = 0;
#define CHECK(c) do { if (!(c)) { std::fprintf(stderr, "%d: %s\n", __LINE__, #c); ++failures; } } while (0)

namespace {
void* symbol(void* module, const char* name) {
#if defined(_WIN32)
    return reinterpret_cast<void*>(GetProcAddress(static_cast<HMODULE>(module), name));
#else
    return dlsym(module, name);
#endif
}
struct Mod {
    void* module = nullptr;
    bsx_event_fn callback = nullptr;
    void (*deferred)(void*) = nullptr;
    int (*frames)() = nullptr;
    int (*replays)() = nullptr;
    int (*deferred_calls)() = nullptr;
    void (*crash_next)() = nullptr;
    explicit Mod(const std::filesystem::path& path) {
#if defined(_WIN32)
        module = LoadLibraryW(path.c_str());
#else
        module = dlopen(path.c_str(), RTLD_NOW | RTLD_LOCAL);
#endif
        if (!module) return;
        callback = reinterpret_cast<bsx_event_fn (*)()>(symbol(module, "mod_callback"))();
        deferred = reinterpret_cast<void (*(*)())(void*)>(symbol(module, "mod_deferred"))();
        frames = reinterpret_cast<int (*)()>(symbol(module, "mod_frames"));
        replays = reinterpret_cast<int (*)()>(symbol(module, "mod_replays"));
        deferred_calls = reinterpret_cast<int (*)()>(symbol(module, "mod_deferred_calls"));
        crash_next = reinterpret_cast<void (*)()>(symbol(module, "mod_crash_next"));
    }
    bsx_events_client_v1 info(const char* name, std::uint32_t api = BSX_API_VERSION) const {
        return {sizeof(bsx_events_client_v1), api, name, "1.0", reinterpret_cast<const void*>(callback)};
    }
};
std::string read(const std::filesystem::path& path) {
    std::ifstream f(path);
    return {std::istreambuf_iterator<char>(f), {}};
}
bool feature(const char* owner, cdal_feature_info& out) {
    for (std::uint32_t i = 0; i < cdal_feature_count(); ++i) {
        out = {};
        out.struct_size = sizeof out;
        if (cdal_feature_at(i, &out) == CDAL_OK && !std::strcmp(out.owner, owner) && !std::strcmp(out.feature, "BSX events"))
            return true;
    }
    return false;
}
// Says why, when an exception nobody caught on this thread would end the test without a word.
[[noreturn]] void report_exception() {
    const char* what = "no C++ exception";
    std::exception_ptr error = std::current_exception();
    try {
        if (error) std::rethrow_exception(error);
    } catch (const std::exception& e) { what = e.what(); }
    catch (...) { what = "not a std::exception"; }
    std::fprintf(stderr, "ended early: %s\n", what);
    std::_Exit(3);
}
}  // namespace

int main(int argc, char** argv) {
    std::set_terminate(report_exception);
    if (argc != 4) { std::fprintf(stderr, "needs 3 folders\n"); return 2; }
    const std::filesystem::path mods = argv[1], plugins = argv[2], scratch = argv[3];
    std::filesystem::create_directories(scratch);
    const Mod a(mods / "mod_a.asi"), b(mods / "mod_b.asi");
    if (!a.module || !b.module) { std::fprintf(stderr, "can't load the fixture mods\n"); return 1; }

    bsx::Config config;
    config.plugin_dir = scratch / "no-plugins";
    config.log_path = scratch / "bsx.log";
    std::vector<std::uint32_t> enabled;
    config.enable_event = [&](std::uint32_t event) {
        enabled.push_back(event);
        return event == BSX_EVENT_WORLD_READY ? std::string("no witness on this build") : std::string();
    };
    static std::vector<std::string> contexts;
    config.crash_context_sink = [](const char* text) noexcept { contexts.emplace_back(text ? text : ""); };
    char err[256];
    const bsx_frame_event frame{sizeof frame, 1};

    {
        bsx::Loader loader(config);
        const auto* ev = static_cast<const bsx_events_service_v1*>(loader.get_public_service(BSX_EVENTS_SERVICE_V1));
        CHECK(ev && ev->struct_size == sizeof *ev && ev->api_version == BSX_EVENTS_VERSION);
        if (!ev) return 1;
        CHECK(ev->supports(ev->context, BSX_EVENT_FRAME) && !ev->supports(ev->context, BSX_EVENT_EQUIP) &&
              !ev->supports(ev->context, BSX_EVENT_PLUGINS_LOADED) && !ev->supports(ev->context, 0) &&
              !ev->supports(ev->context, 9999));

        // Too early: the plugin list isn't final, so the answer is "try again", and no handle.
        auto info = a.info("Mod A");
        bsx_plugin* first = reinterpret_cast<bsx_plugin*>(1);
        CHECK(ev->connect(ev->context, &info, &first, err, sizeof err) == BSX_E_UNAVAILABLE && !first);
        CHECK(std::strstr(err, "still starting"));
        loader.run();

        // Bad input never yields a handle.
        const auto refuse = [&](bsx_events_client_v1 bad) {
            bsx_plugin* out = nullptr;
            const auto result = ev->connect(ev->context, &bad, &out, err, sizeof err);
            CHECK(!out && err[0]);
            return result;
        };
        auto bad = info; bad.struct_size = 8;            CHECK(refuse(bad) == BSX_E_ARGS);
        bad = info; bad.api_version = 0;                 CHECK(refuse(bad) == BSX_E_ARGS);
        bad = info; bad.module = nullptr;                CHECK(refuse(bad) == BSX_E_ARGS);
        bad = info; bad.module = &bad;                   CHECK(refuse(bad) == BSX_E_ARGS); // a stack address
        for (const char* name : {(const char*)nullptr, "", "BSX", "bsx.lua", "two\nlines"}) {
            bad = info; bad.name = name;                 CHECK(refuse(bad) == BSX_E_ARGS);
        }
        const std::string longest(BSX_EVENTS_MAX_NAME - 1, 'x'), too_long(BSX_EVENTS_MAX_NAME, 'x');
        bad = info; bad.name = too_long.c_str();         CHECK(refuse(bad) == BSX_E_ARGS);
        CHECK(ev->connect(ev->context, nullptr, &first, nullptr, 0) == BSX_E_ARGS);
        CHECK(ev->connect(ev->context, &info, nullptr, nullptr, 0) == BSX_E_ARGS);

        CHECK(ev->connect(ev->context, &info, &first, err, sizeof err) == BSX_OK && first && !err[0]);
        CHECK(refuse(b.info("Mod A")) == BSX_E_BUSY && std::strstr(err, "mod_a.asi"));
        bsx_plugin* second = nullptr;
        const auto b_info = b.info(longest.c_str());
        CHECK(ev->connect(ev->context, &b_info, &second, err, sizeof err) == BSX_OK && second && second != first);
        cdal_feature_info row{};
        CHECK(feature("Mod A", row) && row.state == CDAL_FEATURE_ON);

        // Subscriptions: only the public events, with BSX's own reason when one is off.
        CHECK(ev->subscribe(ev->context, first, BSX_EVENT_EQUIP, a.callback, nullptr, err, sizeof err) == BSX_E_UNKNOWN_EVENT);
        CHECK(std::strstr(err, "EQUIP") && std::strstr(err, "only for BSX plugins"));
        CHECK(ev->subscribe(ev->context, first, 9999, a.callback, nullptr, err, sizeof err) == BSX_E_UNKNOWN_EVENT);
        CHECK(enabled.empty()); // a refused event never places a hook
        CHECK(ev->subscribe(ev->context, first, BSX_EVENT_WORLD_READY, a.callback, nullptr, err, sizeof err) == BSX_E_UNAVAILABLE);
        CHECK(std::strstr(err, "no witness on this build"));
        CHECK(ev->subscribe(ev->context, first, BSX_EVENT_FRAME, nullptr, nullptr, err, sizeof err) == BSX_E_ARGS);
        CHECK(ev->subscribe(ev->context, first, BSX_EVENT_FRAME, reinterpret_cast<bsx_event_fn>(&row), nullptr, err, sizeof err) == BSX_E_ARGS);
        int not_a_handle = 0;
        CHECK(ev->subscribe(ev->context, reinterpret_cast<bsx_plugin*>(&not_a_handle), BSX_EVENT_FRAME, a.callback, nullptr, err, sizeof err) == BSX_E_ARGS);
        CHECK(ev->subscribe(ev->context, nullptr, BSX_EVENT_FRAME, a.callback, nullptr, nullptr, 0) == BSX_E_ARGS);

        CHECK(ev->subscribe(ev->context, first, BSX_EVENT_FRAME, a.callback, nullptr, err, sizeof err) == BSX_OK);
        CHECK(ev->subscribe(ev->context, second, BSX_EVENT_FRAME, b.callback, nullptr, err, sizeof err) == BSX_OK);
        CHECK(ev->defer(ev->context, first, a.deferred, nullptr, err, sizeof err) == BSX_OK);
        CHECK(a.deferred_calls() == 0);
        loader.send(BSX_EVENT_FRAME, &frame);
        loader.send(BSX_EVENT_FRAME, &frame);
        CHECK(a.frames() == 2 && b.frames() == 2 && a.deferred_calls() == 1);
        CHECK(ev->unsubscribe(ev->context, first, BSX_EVENT_FRAME, a.callback) == BSX_OK);
        CHECK(ev->unsubscribe(ev->context, first, BSX_EVENT_FRAME, a.callback) == BSX_E_NOT_FOUND);
        CHECK(ev->unsubscribe(ev->context, first, BSX_EVENT_EQUIP, a.callback) == BSX_E_UNKNOWN_EVENT);
        loader.send(BSX_EVENT_FRAME, &frame);
        CHECK(a.frames() == 2 && b.frames() == 3);

        // A save that loaded before the mod subscribed reaches it once, flagged.
        const bsx_save_load_event save{sizeof save, 7, 1, 0};
        loader.send(BSX_EVENT_SAVE_LOAD, &save);
        CHECK(ev->subscribe(ev->context, first, BSX_EVENT_SAVE_LOAD, a.callback, nullptr, err, sizeof err) == BSX_OK);
        loader.send(BSX_EVENT_FRAME, &frame);
        loader.send(BSX_EVENT_FRAME, &frame);
        CHECK(a.replays() == 1);

        // The handle owns hotkeys, and the overlay finds the mod by its module.
        const auto* keys = static_cast<const bsx_hotkeys_service_v1*>(loader.get_public_service(BSX_HOTKEYS_SERVICE));
        std::uint64_t token = 0;
        CHECK(keys && keys->register_key(first, 0x70, 0, a.callback, nullptr, "Menu", &token) == BSX_OK && token);
        CHECK(loader.plugin_from_address(reinterpret_cast<const void*>(b.callback)) == second);
        CHECK(loader.register_service(first, BSX_EVENTS_SERVICE_V1, &not_a_handle) == BSX_E_ARGS);

        // A crash: the game thread continues, only this mod loses its events, and it stays off.
        static std::vector<std::string> stopped;
        loader.watch_stopped(second, [](void*, bsx_plugin*, const char* name) { stopped.emplace_back(name); }, nullptr);
        CHECK(ev->subscribe(ev->context, first, BSX_EVENT_FRAME, a.callback, nullptr, err, sizeof err) == BSX_OK);
        contexts.clear();
        a.crash_next();
        loader.send(BSX_EVENT_FRAME, &frame);
        const int at_crash = a.frames(), healthy = b.frames();
        CHECK(ev->defer(ev->context, first, a.deferred, nullptr, err, sizeof err) == BSX_E_ARGS && std::strstr(err, "event 2"));
        loader.send(BSX_EVENT_FRAME, &frame);
        CHECK(a.frames() == at_crash && b.frames() == healthy + 1);
        CHECK(std::find(contexts.begin(), contexts.end(), "BSX client: Mod A (FRAME)") != contexts.end());
        CHECK(stopped == std::vector<std::string>{"Mod A"});
        CHECK(!ev->is_connected(ev->context, first, err, sizeof err) && std::strstr(err, "event 2"));
        CHECK(ev->is_connected(ev->context, second, err, sizeof err) && !err[0]);
        CHECK(refuse(info) == BSX_E_UNAVAILABLE && std::strstr(err, "for this session"));
        CHECK(refuse(a.info("Mod A again")) == BSX_E_UNAVAILABLE); // another name doesn't get around it
        CHECK(ev->disconnect(ev->context, first) == BSX_E_NOT_FOUND);
        CHECK(keys->remove(first, token) == BSX_E_NOT_FOUND); // went away with the mod
        CHECK(feature("Mod A", row) && row.state == CDAL_FEATURE_OFF && std::strstr(row.reason, "event 2"));
        CHECK(read(config.log_path).find("[Mod A] a callback for event 2") != std::string::npos);

        // Disconnect: nothing more arrives, queued calls are dropped, and the name is free again.
        const int before = b.frames(), deferred_before = b.deferred_calls();
        CHECK(ev->defer(ev->context, second, b.deferred, nullptr, err, sizeof err) == BSX_OK);
        CHECK(ev->disconnect(ev->context, second) == BSX_OK && ev->disconnect(ev->context, second) == BSX_E_NOT_FOUND);
        CHECK(ev->disconnect(ev->context, nullptr) == BSX_E_ARGS);
        bsx_plugin* again = nullptr;
        CHECK(ev->connect(ev->context, &b_info, &again, err, sizeof err) == BSX_OK && again && again != second);
        loader.send(BSX_EVENT_FRAME, &frame);
        CHECK(b.frames() == before && b.deferred_calls() == deferred_before);
        CHECK(!ev->is_connected(ev->context, second, err, sizeof err) && std::strstr(err, "disconnected"));

        // Connect, use and disconnect on one thread while frames run on another.
        std::atomic<bool> done{false};
        std::thread game([&] { while (!done.load()) loader.send(BSX_EVENT_FRAME, &frame); });
        CHECK(ev->disconnect(ev->context, again) == BSX_OK);
        unsigned connected = 0;
        for (int i = 0; i < 400; ++i) {
            bsx_plugin* c = nullptr;
            if (ev->connect(ev->context, &b_info, &c, err, sizeof err) != BSX_OK) break;
            ++connected;
            CHECK(ev->subscribe(ev->context, c, BSX_EVENT_FRAME, b.callback, nullptr, err, sizeof err) == BSX_OK);
            CHECK(ev->defer(ev->context, c, b.deferred, nullptr, err, sizeof err) == BSX_OK);
            CHECK(ev->disconnect(ev->context, c) == BSX_OK);
            const int settled = b.frames(); // no callback is running or can start after disconnect
            std::this_thread::yield();
            CHECK(b.frames() == settled);
        }
        done = true;
        game.join();
        CHECK(connected == 256 - 3 && std::strstr(err, "too many connections")); // Mod A and two of Mod B came before
    }
    {
        // A camera lease taken with the handle ends with the connection.
        bsx::Loader loader(config);
        loader.run();
        const auto* ev = static_cast<const bsx_events_service_v1*>(loader.get_public_service(BSX_EVENTS_SERVICE_V1));
        bsx::CameraBackend backend;
        backend.build_gate = [] { return std::string(); };
        backend.install_hooks = [](bool) { return std::string(); };
        backend.has_pose_hook = backend.has_compose_hook = backend.has_fov_hook = [] { return true; };
        backend.require_world_ready = false;
        loader.set_camera_backend(backend);
        auto* camera = loader.camera();
        float matrix[16]{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1}, position[3]{}, local[3]{};
        std::int32_t cell[3]{};
        bool cell_changed = false, matrix_changed = false;
        loader.send(BSX_EVENT_FRAME, &frame);
        camera->on_write_camera_pose(matrix, position, false, cell, false, local, cell_changed, matrix_changed);
        bsx_plugin* mod = nullptr;
        const auto info = b.info("Mod B");
        CHECK(ev->connect(ev->context, &info, &mod, err, sizeof err) == BSX_OK);
        bsx_camera_lease lease = 0;
        CHECK(camera->acquire(mod, nullptr, 0, &lease, err, sizeof err) == BSX_OK && camera->is_active(lease));
        bsx_camera_owner_v1 owner{};
        owner.struct_size = sizeof owner;
        CHECK(camera->get_owner(&owner) == BSX_OK && !std::strcmp(owner.owner, "Mod B"));
        CHECK(ev->disconnect(ev->context, mod) == BSX_OK && !camera->is_active(lease));
        CHECK(camera->acquire(mod, nullptr, 0, &lease, err, sizeof err) == BSX_E_ARGS);
    }
    {
        // Names and modules of BSX plugins are taken. The plugin is a copy in this test's own folder: bsx_safety can
        // run at the same time, and its settings file beside the original plugins makes one of them end the process.
        auto with_plugins = config;
        with_plugins.plugin_dir = scratch / "plugins";
        std::filesystem::remove_all(with_plugins.plugin_dir);
        std::filesystem::create_directories(with_plugins.plugin_dir);
        for (const auto& file : std::filesystem::directory_iterator(plugins))
            if (file.path().stem() == "b_healthy")
                std::filesystem::copy_file(file.path(), with_plugins.plugin_dir / file.path().filename());
        bsx::Loader loader(with_plugins);
        loader.run();
        const auto* ev = static_cast<const bsx_events_service_v1*>(loader.get_service(BSX_EVENTS_SERVICE_V1));
        const auto* count = loader.get_service("healthy-count");
        bsx_plugin* out = nullptr;
        auto info = b.info("Healthy");
        CHECK(ev->connect(ev->context, &info, &out, err, sizeof err) == BSX_E_BUSY && !out);
        info.name = "Sneaky"; info.module = count;
        CHECK(ev->connect(ev->context, &info, &out, err, sizeof err) == BSX_E_ARGS && std::strstr(err, "bsx->subscribe"));
    }
    {
        auto off = config;
        off.mod_events = false;
        bsx::Loader loader(off);
        loader.run();
        const auto* ev = static_cast<const bsx_events_service_v1*>(loader.get_public_service(BSX_EVENTS_SERVICE_V1));
        bsx_plugin* out = nullptr;
        const auto info = b.info("Mod B");
        CHECK(ev->connect(ev->context, &info, &out, err, sizeof err) == BSX_E_UNAVAILABLE && std::strstr(err, "ModEvents=0"));
    }
    if (failures) std::fprintf(stderr, "%d failure(s)\n", failures);
    return failures ? 1 : 0;
}
