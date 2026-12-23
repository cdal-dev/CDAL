// SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0
// BSX.World/1 with a fake game: who may read and when, what the structures hold, and where commands go.
#include "../src/loader.hpp"
#include "../src/world.hpp"
#ifdef _WIN32
#include "../src/physics_ray.hpp"
#endif

#include <cmath>
#include <cstddef>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <string>
#include <thread>
#include <vector>

namespace fs = std::filesystem;

#define CHECK(x)                                                                             \
    do {                                                                                     \
        if (!(x)) {                                                                          \
            std::fprintf(stderr, "CHECK FAILED at %s:%d: %s\n", __FILE__, __LINE__, #x);     \
            return 1;                                                                        \
        }                                                                                    \
    } while (false)

namespace {

struct FakeGame {
    int installs = 0, snapshots = 0;
    std::uint32_t last_limit = 0;
    bool last_environment = false;
    std::string gate, install_error, snapshot_error;
    bsx::WorldView view;
    std::uintptr_t stat_actor = 0;
    std::vector<std::uint32_t> requested;
    std::vector<std::string> logs;

    FakeGame() {
        view.sequence = 9;
        view.controlled = 0x12340000;
        view.controlled_key = 77;
        view.total_count = 3;
        for (int i = 0; i < 3; ++i) {
            bsx_world_actor_v1 a{};
            a.struct_size = sizeof a;
            a.actor = 0x12340000u + static_cast<unsigned>(i) * 0x1000u;
            a.key = 77u + static_cast<unsigned>(i);
            a.controlled = i == 0;
            a.kind = i == 0 ? BSX_WORLD_ACTOR_NORMAL : BSX_WORLD_ACTOR_OTHER;
            a.has_position = 1;
            a.position[0] = -100.5 + i;
            view.actors.push_back(a);
        }
        auto& player = view.actors[0];
        player.has_yaw = 1;
        player.yaw_deg = 45.0;
        player.has_character_row = 1;
        player.character_row = 12;
        player.has_faction = 1;
        player.faction = 4;
        player.has_dead = 1;
        view.has_in_battle = true;
        view.has_in_town = view.in_town = true;
        view.has_weather_mask = true;
        view.weather_mask = 5;
        view.has_weather_ctrl = 1;
        view.weather_override_count = 2;
        view.weather_precipitation = 0.75f;
    }

    bsx::WorldBackend backend() {
        bsx::WorldBackend b;
        b.build_gate = [this] { return gate; };
        b.install = [this] { ++installs; return install_error; };
        b.snapshot = [this](std::uint32_t limit, bool environment, bsx::WorldView& out, std::string& err) {
            ++snapshots;
            last_limit = limit;
            last_environment = environment;
            if (!snapshot_error.empty()) { err = snapshot_error; return false; }
            out = view;
            if (out.actors.size() > limit) out.actors.resize(limit);
            return true;
        };
        b.read_stat = [this](std::uintptr_t actor, std::uint32_t stat_id, bsx_world_stat_v1& out, std::string&) {
            stat_actor = actor;
            out.stat_id = stat_id;
            out.current = 295000;
            out.max = 315000;
            return true;
        };
        b.request_lifecycle_event = [this](std::uint32_t event) { requested.push_back(event); };
        b.log = [this](bsx_log_level, const std::string& line) { logs.push_back(line); };
        return b;
    }
};

struct Reader {
    bsx_world_service_v1* s;
    char err[256]{};
    bsx_world_player_state_v1 state{};
    bsx_result player() {
        state = {};
        state.struct_size = sizeof state;
        return s->snapshot_player_state(s->context, &state, err, sizeof err);
    }
    bool said(const char* text) const { return std::strstr(err, text) != nullptr; }
};

int test_gates_and_install() {
    FakeGame game;
    bsx::WorldManager world(game.backend());
    Reader r{world.service()};
    CHECK(r.s->struct_size == sizeof(bsx_world_service_v1) && r.s->api_version == BSX_WORLD_VERSION);
    CHECK(BSX_WORLD_HAS(r.s, raycast) && BSX_WORLD_HAS(r.s, read_ui_state));

    // Nobody asked: a frame hooks nothing and asks for no events.
    world.on_event(BSX_EVENT_FRAME, nullptr);
    CHECK(game.installs == 0 && game.requested.empty());

    // Asking for the service places the hook on the next frame, before the world is ready.
    world.note_service_queried();
    CHECK(game.installs == 0);
    world.on_event(BSX_EVENT_FRAME, nullptr);
    CHECK(game.installs == 1 && game.requested.size() == 9);
    CHECK(r.player() == BSX_E_UNAVAILABLE && r.said("world is not ready"));
    world.on_event(BSX_EVENT_WORLD_READY, nullptr);
    CHECK(r.player() == BSX_OK && r.err[0] == '\0');
    world.on_event(BSX_EVENT_FRAME, nullptr);
    CHECK(game.installs == 1 && game.requested.size() == 9);

    // Another thread is refused.
    bsx_result other = BSX_OK;
    std::string why;
    std::thread([&] {
        Reader off{world.service()};
        other = off.player();
        why = off.err;
    }).join();
    CHECK(other == BSX_E_UNAVAILABLE && why.find("game thread") != std::string::npos);

    // Leaving the world stops reads. A replayed save load is not a new load.
    bsx_save_load_event load{};
    load.struct_size = sizeof load;
    load.flags = BSX_EVENT_FLAG_REPLAYED;
    world.on_event(BSX_EVENT_SAVE_LOAD, &load);
    CHECK(r.player() == BSX_OK);
    load.flags = 0;
    world.on_event(BSX_EVENT_SAVE_LOAD, &load);
    CHECK(r.player() == BSX_E_UNAVAILABLE && r.said("world is not ready"));
    for (const std::uint32_t leave : {BSX_EVENT_LOAD_REQUEST, BSX_EVENT_TITLE_SCREEN}) {
        world.on_event(BSX_EVENT_WORLD_READY, nullptr);
        CHECK(r.player() == BSX_OK);
        world.on_event(leave, nullptr);
        CHECK(r.player() == BSX_E_UNAVAILABLE);
    }
    return 0;
}

int test_refusals() {
    // A build BSX is not checked on: refused with the gate's reason, nothing hooked, and open later.
    {
        FakeGame game;
        game.gate = "not checked on this build";
        bsx::WorldManager world(game.backend());
        Reader r{world.service()};
        world.note_service_queried();
        world.on_event(BSX_EVENT_FRAME, nullptr);
        world.on_event(BSX_EVENT_WORLD_READY, nullptr);
        CHECK(r.player() == BSX_E_UNAVAILABLE && r.said("not checked") && game.installs == 0 && game.requested.empty());
        game.gate.clear();
        CHECK(r.player() == BSX_OK && game.installs == 1);
    }
    // The two switches name themselves.
    for (const bool reads : {false, true}) {
        FakeGame game;
        auto backend = game.backend();
        backend.enabled = reads;
        backend.world_ready_events = false;
        bsx::WorldManager world(std::move(backend));
        Reader r{world.service()};
        world.note_service_queried();
        world.on_event(BSX_EVENT_FRAME, nullptr);
        CHECK(r.player() == BSX_E_UNAVAILABLE && r.said(reads ? "WorldReady=1" : "WorldReads=0"));
        CHECK(game.installs == 0 && game.requested.empty());
    }
    // A failed install is tried once, logged once, and every read gives the reason.
    {
        FakeGame game;
        game.install_error = "Actor::Key: no value";
        bsx::WorldManager world(game.backend());
        Reader r{world.service()};
        world.note_service_queried();
        for (int i = 0; i < 3; ++i) world.on_event(BSX_EVENT_FRAME, nullptr);
        world.on_event(BSX_EVENT_WORLD_READY, nullptr);
        CHECK(r.player() == BSX_E_UNAVAILABLE && r.said("Actor::Key") && game.installs == 1 && game.logs.size() == 1);
    }
    // No backend at all, as in a BSX built without hooks.
    {
        bsx::WorldManager world;
        Reader r{world.service()};
        world.on_event(BSX_EVENT_FRAME, nullptr);
        world.on_event(BSX_EVENT_WORLD_READY, nullptr);
        CHECK(r.player() == BSX_E_UNAVAILABLE && r.said("can't read"));
    }
    return 0;
}

int test_reads() {
    FakeGame game;
    bsx::WorldManager world(game.backend());
    Reader r{world.service()};
    auto* s = r.s;
    char* err = r.err;
    world.on_event(BSX_EVENT_FRAME, nullptr);
    world.on_event(BSX_EVENT_WORLD_READY, nullptr);

    CHECK(r.player() == BSX_OK && game.last_environment);
    const auto& p = r.state;
    CHECK(p.struct_size == sizeof p && p.world_ready && p.sequence == 9 && p.controlled_actor == 0x12340000 &&
          p.controlled_key == 77 && p.actor_total_count == 3);
    CHECK(p.has_position && p.position[0] == -100.5 && p.has_yaw && p.yaw_deg == 45.0);
    CHECK(p.has_character_row && p.character_row == 12 && p.has_faction && p.faction == 4);
    CHECK(p.has_controlled_dead && !p.controlled_dead && p.has_in_town && p.in_town && !p.has_in_safe_zone);
    CHECK(p.has_weather_mask && p.weather_mask == 5 && !p.has_cutscene && !p.in_movie);

    // Battle: the game's own test until it sends an event, then the event.
    CHECK(p.has_battle && !p.in_battle);
    bsx_battle_state_event battle{};
    battle.struct_size = sizeof battle;
    battle.in_battle = 1;
    world.on_event(BSX_EVENT_BATTLE_STATE, &battle);
    CHECK(r.player() == BSX_OK && p.has_battle && p.in_battle);
    game.view.has_in_battle = false;
    world.on_event(BSX_EVENT_TITLE_SCREEN, nullptr);
    world.on_event(BSX_EVENT_WORLD_READY, nullptr);
    CHECK(r.player() == BSX_OK && !p.has_battle && !p.in_battle);
    world.on_event(BSX_EVENT_MOVIE, nullptr);
    CHECK(r.player() == BSX_OK && p.in_movie);
    world.on_event(BSX_EVENT_MOVIE_AFTER, nullptr);
    world.on_event(BSX_EVENT_MOVIE_AFTER, nullptr);  // one more than there were movies
    CHECK(r.player() == BSX_OK && !p.in_movie);

    // Actors: the buffer limits the copy, the total stays, and the environment isn't read.
    bsx_world_actor_v1 actors[8]{};
    std::size_t count = 99, total = 99;
    CHECK(s->snapshot_actors(s->context, actors, 8, &count, &total, err, sizeof r.err) == BSX_OK);
    CHECK(count == 3 && total == 3 && !game.last_environment && actors[0].controlled && actors[1].key == 78);
    CHECK(s->snapshot_actors(s->context, actors, 2, &count, &total, err, sizeof r.err) == BSX_OK);
    CHECK(count == 2 && total == 3 && game.last_limit == 2);
    CHECK(s->snapshot_actors(s->context, nullptr, 0, &count, &total, err, sizeof r.err) == BSX_OK);
    CHECK(count == 0 && total == 3);
    CHECK(s->snapshot_actors(s->context, actors, 8, &count, nullptr, nullptr, 0) == BSX_OK && count == 3);

    bsx_world_weather_v1 weather{};
    weather.struct_size = sizeof weather;
    CHECK(s->snapshot_weather(s->context, &weather, err, sizeof r.err) == BSX_OK);
    CHECK(weather.has_weather_ctrl && weather.override_count == 2 && weather.precipitation == 0.75f &&
          weather.weather_mask == 5);

    // Actor 0 is the player.
    bsx_world_stat_v1 stat{};
    stat.struct_size = sizeof stat;
    CHECK(s->read_stat(s->context, 0, 3, &stat, err, sizeof r.err) == BSX_OK && game.stat_actor == 0x12340000);
    CHECK(stat.struct_size == sizeof stat && stat.stat_id == 3 && stat.current == 295000 && stat.max == 315000);
    CHECK(s->read_stat(s->context, 0x12341000, 0, &stat, err, sizeof r.err) == BSX_OK && game.stat_actor == 0x12341000);
    game.view.controlled = 0;
    CHECK(s->read_stat(s->context, 0, 0, &stat, err, sizeof r.err) == BSX_E_UNAVAILABLE && r.said("player unavailable"));

    // Bad arguments never reach the game.
    const int before = game.snapshots;
    bsx_world_player_state_v1 small{};
    small.struct_size = 4;
    CHECK(s->snapshot_player_state(s->context, &small, err, sizeof r.err) == BSX_E_ARGS);
    weather.struct_size = 0;
    CHECK(s->snapshot_weather(s->context, &weather, err, sizeof r.err) == BSX_E_ARGS);
    CHECK(s->snapshot_actors(s->context, nullptr, 4, &count, nullptr, err, sizeof r.err) == BSX_E_ARGS);
    CHECK(s->snapshot_actors(s->context, actors, 8, nullptr, nullptr, err, sizeof r.err) == BSX_E_ARGS);
    CHECK(s->read_stat(s->context, 0, 65535, &stat, err, sizeof r.err) == BSX_E_ARGS);
    CHECK(s->snapshot_player_state(nullptr, &small, err, sizeof r.err) == BSX_E_ARGS);
    CHECK(game.snapshots == before);

    // The game's reason reaches the caller, cut to the buffer.
    game.snapshot_error = "actor snapshot is stale";
    CHECK(r.player() == BSX_E_UNAVAILABLE && std::string(err) == "actor snapshot is stale");
    char tiny[6]{};
    r.state.struct_size = sizeof r.state;
    CHECK(s->snapshot_player_state(s->context, &r.state, tiny, sizeof tiny) == BSX_E_UNAVAILABLE);
    CHECK(std::string(tiny) == "actor");
    return 0;
}

int test_raycast() {
    FakeGame game;
    int casts = 0;
    std::uint32_t layer = 0;
    std::string ray_error;
    auto backend = game.backend();
    backend.raycast = [&](const float start[3], const float end[3], std::uint32_t l, bsx_world_ray_hit_v1& out,
                          std::string& err) {
        ++casts;
        layer = l;
        if (!ray_error.empty()) { err = ray_error; return false; }
        if (end[1] > start[1]) return true;  // nothing above
        out.hit = 1;
        out.position[1] = 7.0f;
        out.normal[1] = 1.0f;
        out.distance = start[1] - 7.0f;
        out.fraction = out.distance / (start[1] - end[1]);
        return true;
    };
    game.install_error = "no hook here";  // a ray doesn't need the actor list
    bsx::WorldManager world(std::move(backend));
    const auto* s = world.service();
    char err[256]{};
    const float eye[3]{10, 9, 20}, down[3]{10, 5, 20}, up[3]{10, 11, 20}, far_away[3]{10, 9, 1021};
    bsx_world_ray_hit_v1 hit{};
    hit.struct_size = sizeof hit;
    const auto cast = [&](const float* from, const float* to, std::uint32_t l = 0) {
        return s->raycast(s->context, from, to, l, &hit, err, sizeof err);
    };
    world.on_event(BSX_EVENT_FRAME, nullptr);
    CHECK(cast(eye, down) == BSX_E_UNAVAILABLE && std::strstr(err, "world is not ready") && casts == 0);
    world.on_event(BSX_EVENT_WORLD_READY, nullptr);
    CHECK(cast(eye, down, 0x37) == BSX_OK && !err[0] && casts == 1 && layer == 0x37);
    CHECK(hit.hit == 1 && hit.position[1] == 7.0f && hit.normal[1] == 1.0f && hit.distance == 2.0f &&
          hit.fraction == 0.5f && hit.struct_size == sizeof hit);
    CHECK(cast(eye, up) == BSX_OK && hit.hit == 0 && hit.distance == 0.0f && layer == 0);

    // Bad arguments never reach the game.
    casts = 0;
    const float bad[3]{NAN, 0, 0};
    CHECK(cast(nullptr, down) == BSX_E_ARGS && cast(eye, nullptr) == BSX_E_ARGS && cast(eye, eye) == BSX_E_ARGS);
    CHECK(cast(eye, bad) == BSX_E_ARGS && cast(eye, far_away) == BSX_E_ARGS && std::strstr(err, "1000 metres"));
    CHECK(cast(eye, down, 0x200) == BSX_E_ARGS && std::strstr(err, "layer"));
    CHECK(s->raycast(s->context, eye, down, 0, nullptr, err, sizeof err) == BSX_E_ARGS);
    hit.struct_size = 4;
    CHECK(cast(eye, down) == BSX_E_ARGS && casts == 0);
    hit.struct_size = sizeof hit;

    bsx_result other = BSX_OK;
    std::thread([&] { other = s->raycast(s->context, eye, down, 0, &hit, nullptr, 0); }).join();
    CHECK(other == BSX_E_UNAVAILABLE && casts == 0);
    ray_error = "physics world context unavailable";
    CHECK(cast(eye, down) == BSX_E_UNAVAILABLE && ray_error == err);
    return 0;
}

#ifdef _WIN32
// The layer a cast asks the game for. The numbers are made up: the real ones come from CDAL.
int test_ray_layer() {
    namespace ray = bsx::physics_ray;
    static int casts;
    static std::uint32_t asked;
    casts = 0;
    asked = 0;
    const auto collect = [](void*, const void* query, std::uint8_t, void**) -> std::uint8_t {
        ++casts;
        std::memcpy(&asked, static_cast<const char*>(query) + 0x08, sizeof asked);
        return 0;
    };
    using CollectHits = std::uint8_t (*)(void*, const void*, std::uint8_t, void**);
    std::uintptr_t context[1]{}, manager[4]{}, world[32]{};
    const auto address = [](const void* p) { return reinterpret_cast<std::uintptr_t>(p); };
    manager[ray::kOffPhysicsManagerContext / sizeof manager[0]] = address(context);
    world[ray::kOffWorldPhysicsManager / sizeof world[0]] = address(manager);
    const std::uintptr_t global = address(world);

    ray::Addresses addrs;
    addrs.world_global = address(&global);
    addrs.collect_hits = reinterpret_cast<std::uintptr_t>(static_cast<CollectHits>(collect));
    const float eye[3]{10, 9, 20}, down[3]{10, 5, 20};
    ray::Hit hit;
    CHECK(addrs.ready() && ray::cast(addrs, eye, down, 0, hit) == ray::Result::NoLayer && casts == 0);
    CHECK(std::strstr(ray::reason(ray::Result::NoLayer), "layer"));
    CHECK(ray::cast(addrs, eye, down, 0x37, hit) == ray::Result::Ok && casts == 1 && asked == 0x37 && !hit.hit);
    addrs.ground_layer = 0x123;
    CHECK(ray::cast(addrs, eye, down, 0, hit) == ray::Result::Ok && casts == 2 && asked == 0x123);
    CHECK(ray::cast(addrs, eye, down, 0x37, hit) == ray::Result::Ok && casts == 3 && asked == 0x37);
    return 0;
}
#else
int test_ray_layer() { return 0; }
#endif

int test_ui_state() {
    FakeGame game;
    bsx::UiWatch* watch = nullptr;
    int ui_installs = 0, camera_asks = 0;
    bool can_cutscene = true, in_cutscene = true, knows_photo = false, photo = true;
    std::string ui_error;
    const auto make = [&] {
        auto backend = game.backend();
        backend.install_ui = [&](bsx::UiWatch& w) { ++ui_installs; watch = &w; return ui_error; };
        backend.watch_camera = [&] { ++camera_asks; };
        backend.photo_mode = [&](bool& out) { out = photo; return knows_photo; };
        backend.cutscene = [&](bool& out) { out = in_cutscene; return can_cutscene; };
        return backend;
    };
    char err[256]{};
    bsx_world_ui_state_v1 ui{};
    {
        bsx::WorldManager world(make());
        const auto* s = world.service();
        const auto read = [&] {
            ui = {};
            ui.struct_size = sizeof ui;
            return s->read_ui_state(s->context, &ui, err, sizeof err);
        };
        // Nobody asked: nothing is hooked, also when other parts of the service are in use.
        world.note_service_queried();
        world.on_event(BSX_EVENT_FRAME, nullptr);
        CHECK(ui_installs == 0 && camera_asks == 0);
        CHECK(s->read_ui_state(s->context, &ui, err, sizeof err) == BSX_E_ARGS);
        game.gate = "not checked";
        CHECK(read() == BSX_E_UNAVAILABLE && std::strstr(err, "not checked"));
        game.gate.clear();

        // The first call only asks. Nothing is known, and no field claims to be.
        CHECK(read() == BSX_OK && ui_installs == 0);
        CHECK(!ui.has_ui && !ui.has_cutscene && !ui.has_photo_mode && !ui.has_hud && !ui.world_ready && ui.menu_time_scale == 1.0f);
        world.on_event(BSX_EVENT_FRAME, nullptr);
        world.on_event(BSX_EVENT_FRAME, nullptr);
        CHECK(ui_installs == 1 && camera_asks == 1 && watch);

        // In the title screen the menus can be read, a cutscene can't.
        watch->menu_open = watch->main_menu_open = true;
        watch->menu_time_scale = 0.0f;
        watch->active_control_count = 12;
        watch->seen = true;
        CHECK(read() == BSX_OK && ui.has_ui && ui.menu_open && ui.main_menu_open && !ui.world_map_open);
        CHECK(ui.menu_time_scale == 0.0f && ui.active_control_count == 12 && !ui.has_cutscene && !ui.has_hud);

        world.on_event(BSX_EVENT_WORLD_READY, nullptr);
        world.on_event(BSX_EVENT_FRAME, nullptr);
        watch->hud_hidden = watch->hud_known = true;
        knows_photo = true;
        world.on_event(BSX_EVENT_MOVIE, nullptr);
        // Any thread may read.
        bsx_result other = BSX_E_ARGS;
        std::thread([&] { other = read(); }).join();
        CHECK(other == BSX_OK && ui.world_ready && ui.has_cutscene && ui.in_cutscene && ui.in_movie);
        CHECK(ui.has_photo_mode && ui.photo_mode && ui.has_hud && ui.hud_hidden && ui.struct_size == sizeof ui);
        world.on_event(BSX_EVENT_MOVIE_AFTER, nullptr);
        in_cutscene = photo = false;
        world.on_event(BSX_EVENT_FRAME, nullptr);
        CHECK(read() == BSX_OK && ui.has_cutscene && !ui.in_cutscene && !ui.in_movie && ui.has_photo_mode && !ui.photo_mode);
        can_cutscene = false;
        world.on_event(BSX_EVENT_FRAME, nullptr);
        CHECK(read() == BSX_OK && !ui.has_cutscene);

        // A load forgets what the old world showed.
        world.on_event(BSX_EVENT_LOAD_REQUEST, nullptr);
        CHECK(read() == BSX_OK && !ui.has_ui && !ui.has_hud && !ui.has_cutscene && !ui.world_ready);
        CHECK(ui_installs == 1);
    }
    // WorldReads=0 keeps the actor list hook away; the menus still work. A UI that can't be read says why.
    game.installs = 0;
    ui_installs = 0;
    can_cutscene = true;
    auto backend = make();
    backend.enabled = false;
    bsx::WorldManager world(std::move(backend));
    const auto* s = world.service();
    ui.struct_size = sizeof ui;
    CHECK(s->read_ui_state(s->context, &ui, err, sizeof err) == BSX_OK);
    world.on_event(BSX_EVENT_WORLD_READY, nullptr);
    world.on_event(BSX_EVENT_FRAME, nullptr);
    CHECK(ui_installs == 1 && game.installs == 0);
    CHECK(s->read_ui_state(s->context, &ui, err, sizeof err) == BSX_OK && !ui.has_cutscene);

    ui_error = "the game's UI has no address on this game build";
    bsx::WorldManager broken(make());
    s = broken.service();
    CHECK(s->read_ui_state(s->context, &ui, err, sizeof err) == BSX_OK);
    broken.on_event(BSX_EVENT_FRAME, nullptr);
    CHECK(s->read_ui_state(s->context, &ui, err, sizeof err) == BSX_E_UNAVAILABLE && ui_error == err);
    CHECK(!game.logs.empty() && game.logs.back().find(ui_error) != std::string::npos);
    return 0;
}

struct Commands {
    bsx_world_service_v1 table{};
    std::string last;
    Commands() {
        table.struct_size = offsetof(bsx_world_service_v1, raycast);  // what BSX.Lua registers, in every release
        table.api_version = 1;
        table.context = this;
        table.queue_stat_add = [](void* c, std::uint32_t id, std::int64_t delta, char*, std::size_t) {
            static_cast<Commands*>(c)->last = "stat " + std::to_string(id) + " " + std::to_string(delta);
            return BSX_OK;
        };
        table.queue_inventory_add = [](void* c, std::uint16_t row, std::int64_t n, char*, std::size_t) {
            static_cast<Commands*>(c)->last = "add " + std::to_string(row) + " " + std::to_string(n);
            return BSX_OK;
        };
        table.queue_inventory_remove = [](void* c, std::uint16_t b, std::int16_t slot, std::int64_t n, char*, std::size_t) {
            static_cast<Commands*>(c)->last = "remove " + std::to_string(b) + " " + std::to_string(slot) + " " + std::to_string(n);
            return BSX_OK;
        };
        table.queue_set_time = [](void* c, std::uint8_t h, std::uint8_t m, std::uint8_t s, std::uint8_t same, char*, std::size_t) {
            static_cast<Commands*>(c)->last = "time " + std::to_string(h) + " " + std::to_string(m) + " " +
                std::to_string(s) + " " + std::to_string(same);
            return BSX_OK;
        };
        table.queue_set_weather = [](void* c, float a, float b, float d, float e, float f, float g, float h, char*, std::size_t) {
            const bool in_order = a == 1 && b == 2 && d == 3 && e == 4 && f == 5 && g == 6 && h == 7;
            static_cast<Commands*>(c)->last = in_order ? "weather" : "weather out of order";
            return BSX_OK;
        };
        table.queue_reset_weather = [](void* c, char*, std::size_t) {
            static_cast<Commands*>(c)->last = "reset";
            return BSX_OK;
        };
        table.queue_teleport = [](void* c, float x, float y, float z, std::uint8_t has_yaw, float yaw, char* err, std::size_t cap) {
            const bool in_order = x == 1 && y == 2 && z == 3 && has_yaw == 1 && yaw == 90;
            static_cast<Commands*>(c)->last = in_order ? "teleport" : "teleport out of order";
            std::snprintf(err, cap, "queue full");
            return BSX_E_UNAVAILABLE;
        };
    }
};

int test_commands(const fs::path& scratch) {
    bsx::Config config;
    config.plugin_dir = scratch / "plugins";
    config.log_path = scratch / "bsx.log";
    fs::create_directories(config.plugin_dir);
    bsx::Loader loader(config);
    auto plugin = [](bsx_plugin& p, const char* name) {
        p.name = name;
        p.api_version = 3;
        p.state = BSX_PLUGIN_LOADED;
        p.ready = p.decided = true;
    };
    bsx_plugin lua, other;
    plugin(lua, "BSX.Lua");
    plugin(other, "Other");

    // The service is there without BSX.Lua. Its commands say what they need.
    auto* s = static_cast<bsx_world_service_v1*>(loader.get_public_service(BSX_WORLD_SERVICE_V1));
    CHECK(s && s == loader.get_service(BSX_WORLD_SERVICE_V1) && s == loader.world()->service());
    char err[128]{};
    CHECK(s->queue_stat_add(s->context, 0, 5, err, sizeof err) == BSX_E_UNAVAILABLE);
    CHECK(std::strstr(err, "BSX.Lua") && std::strstr(err, "ServerCommands=1"));

    // Only BSX.Lua may provide them, and the service stays BSX's own.
    Commands commands;
    CHECK(loader.register_service(&other, BSX_WORLD_SERVICE_V1, &commands.table) == BSX_E_ARGS);
    bsx_world_service_v1 old{};
    old.struct_size = 8;
    CHECK(loader.register_service(&lua, BSX_WORLD_SERVICE_V1, &old) == BSX_E_ARGS);
    CHECK(loader.register_service(&lua, BSX_WORLD_SERVICE_V1, &commands.table) == BSX_OK);
    CHECK(loader.register_service(&lua, BSX_WORLD_SERVICE_V1, &commands.table) == BSX_OK);
    CHECK(loader.get_service(BSX_WORLD_SERVICE_V1) == s);

    CHECK(s->queue_stat_add(s->context, 3, -5, err, sizeof err) == BSX_OK && commands.last == "stat 3 -5" && !err[0]);
    CHECK(s->queue_inventory_add(s->context, 2075, 250, err, sizeof err) == BSX_OK && commands.last == "add 2075 250");
    CHECK(s->queue_inventory_remove(s->context, 1, 2, 3, err, sizeof err) == BSX_OK && commands.last == "remove 1 2 3");
    CHECK(s->queue_set_time(s->context, 14, 30, 5, 1, err, sizeof err) == BSX_OK && commands.last == "time 14 30 5 1");
    CHECK(s->queue_set_weather(s->context, 1, 2, 3, 4, 5, 6, 7, err, sizeof err) == BSX_OK && commands.last == "weather");
    CHECK(s->queue_reset_weather(s->context, err, sizeof err) == BSX_OK && commands.last == "reset");
    CHECK(s->queue_teleport(s->context, 1, 2, 3, 1, 90, err, sizeof err) == BSX_E_UNAVAILABLE);
    CHECK(commands.last == "teleport" && std::string(err) == "queue full");

    // Once BSX.Lua is stopped its table is no longer called.
    loader.world()->on_plugin_stopped(&other);
    CHECK(s->queue_reset_weather(s->context, nullptr, 0) == BSX_OK);
    commands.last.clear();
    loader.world()->on_plugin_stopped(&lua);
    CHECK(s->queue_reset_weather(s->context, err, sizeof err) == BSX_E_UNAVAILABLE && commands.last.empty());

    // Loader events reach the service, and its log lines reach bsx.log.
    FakeGame game;
    auto backend = game.backend();
    backend.log = nullptr;
    game.install_error = "no hook here";
    loader.set_world_backend(std::move(backend));
    loader.send(BSX_EVENT_FRAME, nullptr);
    CHECK(game.installs == 1);
    loader.flush_log();
    std::FILE* f = std::fopen(config.log_path.string().c_str(), "rb");
    CHECK(f);
    char text[4096]{};
    const auto n = std::fread(text, 1, sizeof text - 1, f);
    std::fclose(f);
    CHECK(n > 0 && std::strstr(text, "BSX.World/1: reads are off: no hook here"));
    return 0;
}

}  // namespace

int main(int argc, char** argv) {
    if (argc != 2) return 2;
    const fs::path scratch = argv[1];
    fs::remove_all(scratch);
    if (test_gates_and_install() || test_refusals() || test_reads() || test_raycast() || test_ray_layer() ||
        test_ui_state() || test_commands(scratch)) return 1;
    std::puts("BSX world service tests passed");
    return 0;
}
