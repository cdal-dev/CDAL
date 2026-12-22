// BSX.Control/1: one owner at a time, what ends a lease, and how BSX Lua shares it.
#include "../src/loader.hpp"
#include "../src/control.hpp"
#include "../src/timer_hold.hpp"
#include "../lua/control_lease.hpp"
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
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
// The fixture mod of the BSX.Events/1 test: callbacks have to live in a module of their own.
template <class Fn>
Fn fixture(const std::filesystem::path& mod, const char* name) {
#if defined(_WIN32)
    const auto module = LoadLibraryW(mod.c_str());
    return module ? reinterpret_cast<Fn>(reinterpret_cast<void*>(GetProcAddress(module, name))) : nullptr;
#else
    void* module = dlopen(mod.c_str(), RTLD_NOW | RTLD_LOCAL);
    return module ? reinterpret_cast<Fn>(dlsym(module, name)) : nullptr;
#endif
}

std::string read(const std::filesystem::path& path) {
    std::ifstream f(path);
    return {std::istreambuf_iterator<char>(f), {}};
}
std::size_t count(const std::string& text, const char* what) {
    std::size_t n = 0;
    for (auto at = text.find(what); at != std::string::npos; at = text.find(what, at + 1)) ++n;
    return n;
}
constexpr std::uint32_t SPEED = BSX_CONTROL_TIME_SCALE;
}  // namespace

int main(int argc, char** argv) {
    if (argc != 4) return 2;
    const std::filesystem::path mod = std::filesystem::path(argv[1]) / "mod_a.asi", scratch = argv[3];
    const auto get_callback = fixture<bsx_event_fn (*)()>(mod, "mod_callback");
    const auto crash_next = fixture<void (*)()>(mod, "mod_crash_next");
    if (!get_callback || !crash_next) { std::fprintf(stderr, "can't load the fixture mod\n"); return 1; }
    const auto on_frame = get_callback();
    std::filesystem::create_directories(scratch);
    bsx::Config config;
    config.plugin_dir = scratch / "no-plugins";
    config.log_path = scratch / "bsx.log";
    std::string frame_error;
    config.enable_event = [&](std::uint32_t event) { return event == BSX_EVENT_FRAME ? frame_error : std::string(); };
    const bsx_frame_event frame{sizeof frame, 1};
    char err[256];

    {   // Without FRAME, or on a build BSX wasn't checked on, the reason reaches the mod.
        frame_error = "no frame hook here";
        bsx::Loader loader(config);
        loader.run();
        auto* c = static_cast<bsx_control_service_v1*>(loader.get_public_service(BSX_CONTROL_SERVICE_V1));
        CHECK(!c->is_available(c->context, SPEED, err, sizeof err) && std::strstr(err, "can't change the game"));
        std::string gate = "not checked on this build";
        int installs = 0;
        loader.control()->set_game([&] { return gate; }, [&](std::uint32_t) { ++installs; return std::string(); });
        CHECK(!c->is_available(c->context, SPEED, err, sizeof err) && gate == err);
        gate.clear();
        CHECK(!c->is_available(c->context, SPEED, err, sizeof err) && std::strstr(err, "no frame hook here") && !installs);
        frame_error.clear();
    }
    {   // A hook that can't be placed is tried once, and the reason stays.
        bsx::Loader loader(config);
        loader.run();
        auto* c = loader.control()->service();
        int installs = 0;
        loader.control()->set_game({}, [&](std::uint32_t) { ++installs; return std::string("the code moved"); });
        CHECK(!c->is_available(c->context, SPEED, err, sizeof err) && std::strstr(err, "next frame") && !installs);
        for (int i = 0; i < 3; ++i) loader.send(BSX_EVENT_FRAME, &frame);
        CHECK(!c->is_available(c->context, SPEED, err, sizeof err) && std::strstr(err, "the code moved") && installs == 1);
    }

    bsx::Loader loader(config);
    loader.run();
    int installs = 0;
    std::thread::id installed_on;
    loader.control()->set_game({}, [&](std::uint32_t) { ++installs; installed_on = std::this_thread::get_id(); return std::string(); });
    CHECK(loader.get_service(BSX_CONTROL_SERVICE_V1) == loader.get_public_service(BSX_CONTROL_SERVICE_V1));
    auto* c = static_cast<bsx_control_service_v1*>(loader.get_public_service(BSX_CONTROL_SERVICE_V1));
    auto* ev = static_cast<bsx_events_service_v1*>(loader.get_public_service(BSX_EVENTS_SERVICE_V1));
    if (!c || !ev || c->struct_size != sizeof *c || c->api_version != BSX_CONTROL_VERSION) return 1;
    const auto connect = [&](const char* name) {
        const bsx_events_client_v1 info{sizeof info, BSX_API_VERSION, name, nullptr, reinterpret_cast<const void*>(on_frame)};
        bsx_plugin* out = nullptr;
        CHECK(ev->connect(ev->context, &info, &out, err, sizeof err) == BSX_OK);
        return out;
    };
    auto* slow = connect("Slow Mod");
    auto* fast = connect("Fast Mod");
    bsx_control_lease lease = 0, other = 0;
    const auto take = [&](bsx_plugin* who, float value, bsx_control_lease& out, const char* label = nullptr,
                          std::uint32_t flags = 0) {
        return c->acquire(c->context, who, label, SPEED, flags, value, &out, err, sizeof err);
    };
    const auto speed = [&] { return loader.control()->time_scale(); };
    const auto owner = [&] {
        bsx_control_owner_v1 o{};
        o.struct_size = sizeof o;
        CHECK(c->get_owner(c->context, SPEED, &o) == BSX_OK);
        return o;
    };

    // Bad input takes nothing.
    int stranger = 0;
    CHECK(c->supports(c->context, SPEED) && !c->supports(c->context, 0) && !c->supports(c->context, 99));
    CHECK(c->acquire(c->context, slow, nullptr, 99, 0, 1, &lease, err, sizeof err) == BSX_E_ARGS);
    CHECK(c->acquire(c->context, slow, nullptr, SPEED, 0, 1, nullptr, err, sizeof err) == BSX_E_ARGS);
    CHECK(take(nullptr, 1, lease) == BSX_E_ARGS && take(reinterpret_cast<bsx_plugin*>(&stranger), 1, lease) == BSX_E_ARGS);
    CHECK(take(slow, 1, lease, nullptr, 8) == BSX_E_ARGS);
    for (const float bad : {0.0f, -1.0f, 5.1f, NAN, INFINITY}) CHECK(take(slow, bad, lease) == BSX_E_ARGS && !lease);
    CHECK(installs == 0 && !owner().active);

    // The hook is placed on the game thread, on the first frame after someone asks.
    CHECK(take(slow, 0.5f, lease) == BSX_E_UNAVAILABLE && std::strstr(err, "next frame"));
    std::thread game([&] { loader.send(BSX_EVENT_FRAME, &frame); });
    const auto game_id = game.get_id();
    game.join();
    CHECK(installs == 1 && installed_on == game_id && c->is_available(c->context, SPEED, err, sizeof err) && !err[0]);

    // One owner; the other mod hears who, and changes nothing.
    CHECK(take(slow, 0.5f, lease, "bullet time") == BSX_OK && lease && speed() == 0.5f);
    CHECK(take(fast, 2.0f, other) == BSX_E_BUSY && !other && std::strstr(err, "Slow Mod:bullet time") && speed() == 0.5f);
    CHECK(take(fast, 2.0f, other, nullptr, BSX_CONTROL_FLAG_SELF_APPLIED) == BSX_E_BUSY);
    CHECK(!std::strcmp(owner().owner, "Slow Mod:bullet time") && owner().value == 0.5f);
    CHECK(c->set_value(c->context, lease, 0.25f, err, sizeof err) == BSX_OK && speed() == 0.25f);
    CHECK(c->set_value(c->context, lease, 0.0f, err, sizeof err) == BSX_E_ARGS && speed() == 0.25f);
    CHECK(c->set_value(c->context, lease + 1, 1.0f, err, sizeof err) == BSX_E_NOT_FOUND);
    CHECK(c->release(c->context, lease + 1) == BSX_E_NOT_FOUND && c->is_active(c->context, lease));
    CHECK(c->release(c->context, lease) == BSX_OK && speed() == 1.0f && !c->is_active(c->context, lease));
    CHECK(c->release(c->context, lease) == BSX_E_NOT_FOUND && c->release(c->context, 0) == BSX_E_NOT_FOUND);

    // A mod that applies it itself still owns it, and BSX leaves the game alone.
    CHECK(take(fast, 0.0f, other, nullptr, BSX_CONTROL_FLAG_SELF_APPLIED) == BSX_OK && speed() == 1.0f);
    CHECK(owner().flags == BSX_CONTROL_FLAG_SELF_APPLIED && take(slow, 0.5f, lease) == BSX_E_BUSY);
    CHECK(c->release(c->context, other) == BSX_OK);

    // A long label is cut, never in the middle of a character.
    std::string label;
    for (int i = 0; i < 40; ++i) label += "\xC3\xA9";
    CHECK(take(slow, 0.5f, lease, label.c_str()) == BSX_OK);
    const std::string cut = owner().owner;
    CHECK(cut.size() < BSX_CONTROL_MAX_OWNER && cut.size() >= BSX_CONTROL_MAX_OWNER - 2 && (cut.size() - 9) % 2 == 0);
    CHECK(c->release(c->context, lease) == BSX_OK);

    // The world changes: every kind of load ends the lease. A replayed SAVE_LOAD is old news.
    bsx_save_load_event load{};
    load.struct_size = sizeof load;
    constexpr std::uint32_t loads[]{BSX_EVENT_SAVE_LOAD, BSX_EVENT_LOAD_REQUEST, BSX_EVENT_TITLE_SCREEN};
    for (const auto event : loads) {
        CHECK(take(slow, 0.5f, lease) == BSX_OK);
        if (event == BSX_EVENT_SAVE_LOAD) {
            load.flags = BSX_EVENT_FLAG_REPLAYED;
            loader.control()->on_event(event, &load);
            CHECK(c->is_active(c->context, lease));
            load.flags = 0;
        }
        loader.send(event, event == BSX_EVENT_SAVE_LOAD ? &load : nullptr);
        CHECK(!c->is_active(c->context, lease) && speed() == 1.0f && !owner().active);
        CHECK(c->set_value(c->context, lease, 0.5f, err, sizeof err) == BSX_E_NOT_FOUND);
    }

    // BSX Lua shares one lease for its scripts, takes it back after a load, and stays out while a mod has it.
    {
        bsx::lua::ControlLease lua(SPEED);
        std::string why;
        CHECK(lua.hold(0.5f, why) && lua.keep()); // a BSX without the service: Lua works alone
        CHECK(!owner().active);
        auto* host = connect("BSX Lua");
        lua.bind(c, host);
        CHECK(lua.hold(0.5f, why) && lua.keep() && !std::strcmp(owner().owner, "BSX Lua") && speed() == 1.0f);
        CHECK(lua.hold(0.01f, why) && owner().value == 0.01f); // a hit stop is slower than BSX itself allows
        CHECK(take(fast, 2.0f, other) == BSX_E_BUSY);
        loader.send(BSX_EVENT_LOAD_REQUEST, nullptr);
        CHECK(!owner().active && lua.keep() && owner().active);
        loader.send(BSX_EVENT_LOAD_REQUEST, nullptr);
        CHECK(take(fast, 2.0f, other) == BSX_OK);
        CHECK(!lua.keep() && !lua.keep() && !lua.hold(0.5f, why) && why.find("Fast Mod") != std::string::npos);
        CHECK(speed() == 2.0f);
        CHECK(c->release(c->context, other) == BSX_OK);
        int waited = 0;
        while (!lua.keep() && waited < 1000) ++waited;
        CHECK(waited <= 60 && owner().active);
        lua.release();
        CHECK(!owner().active);
        CHECK(lua.hold(0.5f, why));
        lua.bind(nullptr, nullptr);
        CHECK(!owner().active);
    }

    // Threads racing for it: never two owners.
    {
        std::atomic<int> holders{0}, clashes{0}, wins{0};
        std::vector<std::thread> threads;
        for (int t = 0; t < 4; ++t) threads.emplace_back([&, t] {
            for (int i = 0; i < 2000; ++i) {
                bsx_control_lease mine = 0;
                if (c->acquire(c->context, t % 2 ? slow : fast, nullptr, SPEED, 0, 0.5f, &mine, nullptr, 0) != BSX_OK) continue;
                if (holders.fetch_add(1)) ++clashes;
                ++wins;
                holders.fetch_sub(1);
                if (c->release(c->context, mine) != BSX_OK) ++clashes;
            }
        });
        for (int i = 0; i < 2000; ++i) (void)speed();
        for (auto& t : threads) t.join();
        CHECK(!clashes && wins && !owner().active && speed() == 1.0f);
    }

    // Pause and input: each has its own lease and hook, and 0 keeps the lease without doing anything.
    {
        auto& control = *loader.control();
        bsx_control_lease speed_lease = 0, pause = 0, input = 0;
        const auto get = [&](bsx_plugin* who, std::uint32_t what, float value, bsx_control_lease& out, std::uint32_t flags = 0) {
            return c->acquire(c->context, who, nullptr, what, flags, value, &out, err, sizeof err);
        };
        constexpr std::uint32_t PAUSE = BSX_CONTROL_PAUSE, INPUT = BSX_CONTROL_INPUT;
        CHECK(c->supports(c->context, PAUSE) && c->supports(c->context, INPUT));
        CHECK(get(slow, PAUSE, 0.5f, pause) == BSX_E_ARGS && std::strstr(err, "0 or 1"));
        CHECK(get(slow, PAUSE, 1, pause) == BSX_E_UNAVAILABLE && get(fast, INPUT, 1, input) == BSX_E_UNAVAILABLE && installs == 1);
        loader.send(BSX_EVENT_FRAME, &frame);
        CHECK(installs == 3);
        CHECK(take(slow, 0.5f, speed_lease) == BSX_OK && get(slow, PAUSE, 1, pause) == BSX_OK && get(fast, INPUT, 1, input) == BSX_OK);
        CHECK(speed() == 0.5f && control.paused() && control.input_blocked());
        CHECK(c->is_active(c->context, speed_lease) && c->is_active(c->context, pause) && c->is_active(c->context, input));
        CHECK(get(fast, PAUSE, 1, other) == BSX_E_BUSY && std::strstr(err, "the game's pause belongs to Slow Mod"));
        CHECK(c->set_value(c->context, pause, 0, err, sizeof err) == BSX_OK && !control.paused() && c->is_active(c->context, pause));
        CHECK(c->set_value(c->context, pause, 2, err, sizeof err) == BSX_E_ARGS);
        CHECK(c->set_value(c->context, pause, 1, err, sizeof err) == BSX_OK && control.paused());
        CHECK(c->release(c->context, speed_lease) == BSX_OK && control.paused() && control.input_blocked());
        loader.send(BSX_EVENT_TITLE_SCREEN, nullptr);
        CHECK(!control.paused() && !control.input_blocked() && !c->is_active(c->context, pause) && !c->is_active(c->context, input));
        // A mod that stops the world itself: BSX does nothing, and the others know.
        CHECK(get(slow, PAUSE, 1, pause, BSX_CONTROL_FLAG_SELF_APPLIED) == BSX_OK && !control.paused());
        CHECK(get(fast, PAUSE, 1, other) == BSX_E_BUSY && c->release(c->context, pause) == BSX_OK);
    }
    // The HUD: BSX only knows who has it.
    CHECK(c->supports(c->context, BSX_CONTROL_HUD) && !c->is_available(c->context, BSX_CONTROL_HUD, err, sizeof err));
    CHECK(c->acquire(c->context, slow, nullptr, BSX_CONTROL_HUD, 0, 1, &lease, err, sizeof err) == BSX_E_UNAVAILABLE &&
          std::strstr(err, "BSX_CONTROL_FLAG_SELF_APPLIED"));
    CHECK(c->acquire(c->context, slow, nullptr, BSX_CONTROL_HUD, BSX_CONTROL_FLAG_SELF_APPLIED, 1, &lease, err, sizeof err) == BSX_OK);
    CHECK(c->release(c->context, lease) == BSX_OK);

    {   // Stopping the game's timer: what the game had there comes back, unless someone changed it meanwhile.
        std::uint8_t a[0x60]{}, b[0x60]{};
        const auto set = [](std::uint8_t* t, std::uint8_t mode, float scale) { t[0x58] = mode; std::memcpy(t + 0x5C, &scale, 4); };
        const auto is = [](const std::uint8_t* t, std::uint8_t mode, float scale) { return t[0x58] == mode && !std::memcmp(t + 0x5C, &scale, 4); };
        bsx::TimerHold hold;
        const auto step = [&](bool on, std::uint8_t* t) { hold.step(on, t, 0x58, 0x5C); };
        step(false, nullptr); // nothing held: the timer isn't even read
        set(a, 2, 1.0f);
        step(true, a); step(true, a);
        CHECK(is(a, 1, 0.0f));
        step(false, a);
        CHECK(is(a, 2, 1.0f));
        step(true, a);
        set(a, 1, 0.5f); // another mod's speed, written every frame before BSX runs
        step(true, a);
        CHECK(is(a, 1, 0.0f));
        step(false, a);
        CHECK(is(a, 1, 0.5f));
        step(true, a);
        set(a, 0, 3.0f);
        step(false, a);
        CHECK(is(a, 0, 3.0f));
        set(b, 0, 2.0f);
        step(true, a); step(true, b); // the game made a new timer
        CHECK(is(b, 1, 0.0f));
        step(false, b);
        CHECK(is(b, 0, 2.0f));
    }

    // The owner disconnects, or crashes in a callback.
    CHECK(take(fast, 2.0f, other) == BSX_OK && ev->disconnect(ev->context, fast) == BSX_OK);
    CHECK(speed() == 1.0f && !c->is_active(c->context, other));
    CHECK(take(fast, 2.0f, other) == BSX_E_ARGS && std::strstr(err, "disconnected"));
    CHECK(ev->subscribe(ev->context, slow, BSX_EVENT_FRAME, on_frame, nullptr, err, sizeof err) == BSX_OK);
    CHECK(take(slow, 0.5f, lease) == BSX_OK);
    crash_next();
    loader.send(BSX_EVENT_FRAME, &frame);
    CHECK(speed() == 1.0f && !c->is_active(c->context, lease));

    loader.flush_log();
    const auto log = read(scratch / "bsx.log");
    CHECK(count(log, "Slow Mod:bullet time controls the game's speed") == 1);
    CHECK(count(log, "Fast Mod can't have the game's speed: it belongs to Slow Mod:bullet time") == 1); // asked twice
    CHECK(count(log, "Slow Mod no longer controls the game's speed: a save is loading") == 1);
    if (!failures) std::puts("bsx_control: ok");
    return failures != 0;
}
