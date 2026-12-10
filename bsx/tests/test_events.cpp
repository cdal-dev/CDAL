// Actual API 2 request-event installer/observers through notify thunks, with fake native sites and IDs.
#include "../src/game_events.hpp"
#include "../src/guarded_read.hpp"
#include "../src/loader.hpp"
#include <cdal/ids.h>
#include <array>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <iterator>

static int failures;
#define CHECK(c) do { if (!(c)) { std::fprintf(stderr, "%d: %s\n", __LINE__, #c); ++failures; } } while (0)
using P = std::uintptr_t;

// Frozen API-2 prefix: checking every offset prevents an accidental insertion/reorder.
struct EquipmentV2 {
    uint32_t struct_size, cause;
    uint64_t generation;
    void* actor;
    void* equipment;
    uint16_t tag, row;
    uint32_t reserved;
    uint64_t item_word0;
    int64_t count;
};
#define SAME(field) static_assert(offsetof(EquipmentV2, field) == offsetof(bsx_equipment_applied_event, field))
SAME(struct_size); SAME(cause); SAME(generation); SAME(actor); SAME(equipment); SAME(tag);
SAME(row); SAME(reserved); SAME(item_word0); SAME(count);
static_assert(sizeof(EquipmentV2) == 56 && offsetof(bsx_equipment_applied_event, player_flags) == 56);
static_assert(BSX_EVENT_SAVE_LOADED == 6 && BSX_EVENT_EQUIP_APPLIED == 7 && BSX_EVENT_UNEQUIP_APPLIED == 8);
static_assert(BSX_EVENT_WORLD_READY == 9 && BSX_EVENT_TITLE_SCREEN == 10 && BSX_EVENT_LOAD_REQUEST == 11 &&
              BSX_EVENT_WEAPON_SWAP == 12 && BSX_EVENT_QUICK_SLOT_USE == 13 && BSX_EVENT_MOVIE == 14 &&
              BSX_EVENT_BATTLE_STATE == 15);

namespace {
constexpr std::array<uint32_t, 6> hook_ids{CDAL_ID_RootTitle_Tick, CDAL_ID_LoadingManager_QueueRequest,
    CDAL_ID_ClientEquipment_Swap, CDAL_ID_UsableItem_Use, CDAL_ID_Movie_Open, CDAL_ID_Hud_SetBattleStateClass};
std::array<void*, 16> thunks{};
std::array<unsigned, 16> native_calls{};
std::array<P, 8> forwarded{};
unsigned requires = 0, installs = 0;
uint32_t missing_id = 0, failed_value = 0, failed_hook = 0, bad_site = 0;
P world_global = 0, player_manager_offset = 16, player_actor_offset = 24;
float title_delta = 0;

struct Receiver { P vtable; std::array<unsigned char, 56> fields{}; };
struct Request { std::array<unsigned char, 64> bytes{}; };
constexpr P request_stage = 11, manager_stage = 21; // deliberately not the game's offsets

void BSX_MSABI title_site(void* object, float delta) {
    ++native_calls[BSX_EVENT_TITLE_SCREEN]; forwarded[0] = reinterpret_cast<P>(object); title_delta = delta;
}
void BSX_MSABI load_site(void* manager, const Request* request) {
    ++native_calls[BSX_EVENT_LOAD_REQUEST];
    forwarded[0] = reinterpret_cast<P>(manager); forwarded[1] = reinterpret_cast<P>(request);
    if (reinterpret_cast<P>(manager) > 1 && reinterpret_cast<P>(request) > 1)
        reinterpret_cast<unsigned char*>(manager)[manager_stage] = request->bytes[request_stage];
}
int* BSX_MSABI swap_site(void* component, int* result, uint16_t slot, uint16_t slot2) {
    ++native_calls[BSX_EVENT_WEAPON_SWAP];
    forwarded[0] = reinterpret_cast<P>(component); forwarded[1] = reinterpret_cast<P>(result);
    forwarded[2] = slot; forwarded[3] = slot2;
    *result = 17; // failure still has a request notification
    return result;
}
int* BSX_MSABI use_site(void* holder, int* result, void* actor, uint16_t storage, uint16_t index,
                      uint64_t amount, uint16_t parameter, unsigned char* auxiliary) {
    ++native_calls[BSX_EVENT_QUICK_SLOT_USE];
    forwarded = {reinterpret_cast<P>(holder), reinterpret_cast<P>(result), reinterpret_cast<P>(actor),
                  storage, index, amount, parameter, reinterpret_cast<P>(auxiliary)};
    *result = 31; auxiliary[0] = 7; auxiliary[2] = 9;
    return result;
}
bool BSX_MSABI movie_site(void* movie, const char* path) {
    ++native_calls[BSX_EVENT_MOVIE];
    forwarded[0] = reinterpret_cast<P>(movie); forwarded[1] = reinterpret_cast<P>(path);
    return false;
}
void BSX_MSABI battle_site(void* hud, uint8_t battle) {
    ++native_calls[BSX_EVENT_BATTLE_STATE];
    forwarded[0] = reinterpret_cast<P>(hud); forwarded[1] = battle;
}
const std::array<P, 6> native_sites{reinterpret_cast<P>(&title_site), reinterpret_cast<P>(&load_site),
    reinterpret_cast<P>(&swap_site), reinterpret_cast<P>(&use_site), reinterpret_cast<P>(&movie_site),
    reinterpret_cast<P>(&battle_site)};
P equipment_vtable[]{reinterpret_cast<P>(&swap_site)};

const char* build() { return "fake-build"; }
cdal_result require_ids(const uint32_t* ids, uint32_t count, char* error, size_t capacity) {
    ++requires;
    for (uint32_t i = 0; i < count; ++i) if (ids[i] == missing_id) {
        std::snprintf(error, capacity, "missing ID %u", missing_id);
        return CDAL_E_UNRESOLVED;
    }
    return CDAL_OK;
}
P address(uint32_t id) {
    if (id == bad_site) return 1;
    if (id == CDAL_ID_WorldSystem_sInstance) return reinterpret_cast<P>(&world_global);
    if (id == CDAL_ID_pa_ClientEquipSlotActorComponent_vftable) return reinterpret_cast<P>(equipment_vtable);
    for (size_t i = 0; i < hook_ids.size(); ++i) if (id == hook_ids[i]) return native_sites[i];
    return 0;
}
cdal_result value(uint32_t id, uint64_t* out) {
    if (id == failed_value) return CDAL_E_UNRESOLVED;
    switch (id) {
    case CDAL_ID_WorldSystem_ActorManager: *out = player_manager_offset; break;
    case CDAL_ID_ClientActorManager_ControlledActor: *out = player_actor_offset; break;
    case CDAL_ID_LoadingRequest_Stage: *out = request_stage; break;
    case CDAL_ID_LoadingManager_Stage: *out = manager_stage; break;
    default: return CDAL_E_UNKNOWN_ID;
    }
    return CDAL_OK;
}
std::string install(uint32_t id, void* detour, void** original) {
    ++installs;
    if (id == failed_hook) return "fake hook conflict";
    for (size_t i = 0; i < hook_ids.size(); ++i) if (id == hook_ids[i]) {
        *original = reinterpret_cast<void*>(native_sites[i]);
        thunks[BSX_EVENT_TITLE_SCREEN + i] = detour;
        return {};
    }
    return "unexpected hook ID";
}
bsx::EventIds api{require_ids, address, value, build};

struct Seen {
    std::array<unsigned, 16> calls{};
    unsigned expected_native = 0;
    bsx_title_screen_event title{};
    bsx_load_request_event load{};
    bsx_weapon_swap_event swap{};
    bsx_quick_slot_use_event use{};
    bsx_movie_event movie{};
    bsx_battle_state_event battle{};
};
void observe(uint32_t event, const void* data, void* user) {
    auto& seen = *static_cast<Seen*>(user);
    ++seen.calls[event];
    CHECK(native_calls[event] == seen.expected_native); // callback precedes original
    switch (event) {
    case BSX_EVENT_TITLE_SCREEN: seen.title = *static_cast<const bsx_title_screen_event*>(data); break;
    case BSX_EVENT_LOAD_REQUEST: seen.load = *static_cast<const bsx_load_request_event*>(data); break;
    case BSX_EVENT_WEAPON_SWAP: seen.swap = *static_cast<const bsx_weapon_swap_event*>(data); break;
    case BSX_EVENT_QUICK_SLOT_USE: seen.use = *static_cast<const bsx_quick_slot_use_event*>(data); break;
    case BSX_EVENT_MOVIE: seen.movie = *static_cast<const bsx_movie_event*>(data); break;
    case BSX_EVENT_BATTLE_STATE: seen.battle = *static_cast<const bsx_battle_state_event*>(data); break;
    }
}
void ready(bsx_plugin& plugin) {
    plugin.name = "events-fixture"; plugin.decided = true; plugin.state = BSX_PLUGIN_LOADED; plugin.ready = true;
}
std::string read_log(const std::filesystem::path& path) {
    std::ifstream f(path); return {std::istreambuf_iterator<char>(f), {}};
}

void player_tests() {
    Receiver actor{}, other{};
    std::array<unsigned char, 64> world{}, manager{};
    auto put = [](auto& object, P offset, P ptr) { std::memcpy(object.data() + offset, &ptr, sizeof ptr); };
    world_global = reinterpret_cast<P>(world.data());
    put(world, player_manager_offset, reinterpret_cast<P>(manager.data()));
    put(manager, player_actor_offset, reinterpret_cast<P>(&actor));
    bsx::PlayerFilter filter;
    CHECK(filter.controlled_actor() == 0 && filter.flags(&actor) == 0);
    CHECK(filter.initialize(api).empty());
    CHECK(filter.controlled_actor() == reinterpret_cast<P>(&actor));
    CHECK(filter.flags(&actor) == (BSX_PLAYER_KNOWN | BSX_PLAYER_CONTROLLED));
    CHECK(filter.flags(&other) == BSX_PLAYER_KNOWN && filter.flags(nullptr) == 0);
    for (P bad : {P(0), P(1)}) {
        put(manager, player_actor_offset, bad);
        CHECK(filter.controlled_actor() == 0 && filter.flags(&actor) == 0);
        put(world, player_manager_offset, bad);
        CHECK(filter.flags(&actor) == 0);
        put(world, player_manager_offset, reinterpret_cast<P>(manager.data()));
        world_global = bad;
        CHECK(filter.flags(&actor) == 0);
        world_global = reinterpret_cast<P>(world.data());
    }
    put(manager, player_actor_offset, reinterpret_cast<P>(&other));
    CHECK(filter.flags(&actor) == BSX_PLAYER_KNOWN && filter.flags(&other) == 3);
    for (auto id : {CDAL_ID_WorldSystem_sInstance, CDAL_ID_WorldSystem_ActorManager,
                    CDAL_ID_ClientActorManager_ControlledActor}) {
        missing_id = id; bsx::PlayerFilter missing;
        CHECK(missing.initialize(api).find("fake-build: missing ID") != std::string::npos);
        CHECK(missing.flags(&other) == 0);
    }
    missing_id = 0;
    failed_value = CDAL_ID_ClientActorManager_ControlledActor;
    bsx::PlayerFilter bad_value;
    CHECK(!bad_value.initialize(api).empty() && bad_value.flags(&other) == 0);
    failed_value = 0;
    player_actor_offset = UINTPTR_MAX;
    bsx::PlayerFilter overflow;
    CHECK(overflow.initialize(api).empty() && overflow.flags(&other) == 0);
    player_actor_offset = 24;
    bsx_equipment_applied_event expanded{};
    expanded.struct_size = sizeof expanded; expanded.actor = &actor; expanded.count = 8;
    expanded.player_flags = filter.flags(expanded.actor);
    EquipmentV2 old{};
    std::memcpy(&old, &expanded, sizeof old);
    CHECK(old.struct_size == sizeof expanded && old.actor == &actor && old.count == 8);
    world_global = 0;
}

void dispatch_tests(const std::filesystem::path& scratch) {
    bsx::GameEvents* events = nullptr;
    bsx::Config config;
    config.plugin_dir = scratch / "none"; config.log_path = scratch / "events.log";
    config.enable_event = [&](uint32_t id) { return events->enable(id); };
    bsx::Loader loader(config);
    bsx::GameEvents adapter(loader, install, api); events = &adapter;
    loader.run();
    bsx_plugin plugin; ready(plugin); Seen seen;
    requires = installs = 0;
    CHECK(loader.subscribe(&plugin, BSX_EVENT_WORLD_READY, observe, &seen) == BSX_E_UNAVAILABLE);
    CHECK(loader.subscribe(&plugin, BSX_EVENT_WORLD_READY, observe, &seen) == BSX_E_UNAVAILABLE);
    CHECK(requires == 0 && installs == 0);
    for (uint32_t event = BSX_EVENT_TITLE_SCREEN; event <= BSX_EVENT_BATTLE_STATE; ++event) {
        CHECK(loader.subscribe(&plugin, event, observe, &seen) == BSX_OK);
        CHECK(loader.unsubscribe(&plugin, event, observe) == BSX_OK);
        CHECK(loader.subscribe(&plugin, event, observe, &seen) == BSX_OK);
        CHECK(thunks[event] != nullptr);
    }
    CHECK(requires == 6 && installs == 6);
    if (installs != 6) return;
    Receiver receiver{}, actor{}, equipment{reinterpret_cast<P>(equipment_vtable)};
    Request request; request.bytes[request_stage] = 8;
    reinterpret_cast<unsigned char*>(&receiver)[manager_stage] = 6;
    int result = -1; unsigned char auxiliary[4]{};
    auto title = reinterpret_cast<decltype(&title_site)>(thunks[BSX_EVENT_TITLE_SCREEN]);
    auto load = reinterpret_cast<decltype(&load_site)>(thunks[BSX_EVENT_LOAD_REQUEST]);
    auto swap = reinterpret_cast<decltype(&swap_site)>(thunks[BSX_EVENT_WEAPON_SWAP]);
    auto use = reinterpret_cast<decltype(&use_site)>(thunks[BSX_EVENT_QUICK_SLOT_USE]);
    auto movie = reinterpret_cast<decltype(&movie_site)>(thunks[BSX_EVENT_MOVIE]);
    auto battle = reinterpret_cast<decltype(&battle_site)>(thunks[BSX_EVENT_BATTLE_STATE]);
    title(&receiver, 0.125f);
    CHECK(title_delta == 0.125f && seen.title.root == &receiver && seen.title.struct_size == sizeof seen.title);
    load(&receiver, &request);
    CHECK(seen.load.requested_stage == 8 && seen.load.previous_stage == 6 && seen.load.manager == &receiver);
    CHECK(reinterpret_cast<unsigned char*>(&receiver)[manager_stage] == 8);
    CHECK(swap(&equipment, &result, 0x1234, 0xabcd) == &result && result == 17);
    CHECK(seen.swap.equipment == &equipment && seen.swap.slot == 0x1234 && seen.swap.slot2 == 0xabcd);
    CHECK(forwarded[2] == 0x1234 && forwarded[3] == 0xabcd);
    constexpr uint64_t amount = 0x123456789abcdef0ULL;
    CHECK(use(&receiver, &result, &actor, 0x1122, 0x3344, amount, 0x5566, auxiliary) == &result && result == 31);
    CHECK((forwarded == std::array<P, 8>{reinterpret_cast<P>(&receiver), reinterpret_cast<P>(&result),
        reinterpret_cast<P>(&actor), 0x1122, 0x3344, amount, 0x5566, reinterpret_cast<P>(auxiliary)}));
    CHECK(auxiliary[0] == 7 && auxiliary[2] == 9 && seen.use.actor == &actor && seen.use.holder == &receiver &&
          seen.use.storage == 0x1122 && seen.use.index == 0x3344 && seen.use.amount == amount && seen.use.use_parameter == 0x5566);
    const char path[] = "movies/intro.bk2";
    CHECK(!movie(&receiver, path));
    CHECK(seen.movie.movie == &receiver && !seen.movie.path_truncated && std::strcmp(seen.movie.path, path) == 0);
    CHECK(forwarded[1] == reinterpret_cast<P>(path));
    battle(&receiver, 1);
    CHECK(seen.battle.in_battle == 1 && seen.battle.hud == &receiver && forwarded[1] == 1);
    seen.expected_native = 1;
    battle(&receiver, 0);
    CHECK(seen.battle.in_battle == 0);
    std::array<char, BSX_MOVIE_PATH_CAPACITY + 30> long_path{}; long_path.fill('x'); long_path.back() = 0;
    CHECK(!movie(&receiver, long_path.data()));
    CHECK(seen.movie.path_truncated && std::strlen(seen.movie.path) == BSX_MOVIE_PATH_CAPACITY - 1);
    seen.expected_native = 2;
    long_path[BSX_MOVIE_PATH_CAPACITY - 1] = 0;
    CHECK(!movie(&receiver, long_path.data()));
    CHECK(!seen.movie.path_truncated && std::strlen(seen.movie.path) == BSX_MOVIE_PATH_CAPACITY - 1);
    CHECK(loader.unsubscribe(&plugin, BSX_EVENT_TITLE_SCREEN, observe) == BSX_OK);
    title(&receiver, 1.f); CHECK(seen.calls[BSX_EVENT_TITLE_SCREEN] == 1);
    CHECK(loader.subscribe(&plugin, BSX_EVENT_TITLE_SCREEN, observe, &seen) == BSX_OK);

    // Bad reads/values turn off only that observer; the original keeps all arguments. A swap
    // receiver of another class is only skipped (32 in a row would switch the event off).
    const auto before = seen.calls;
    title(reinterpret_cast<void*>(1), 0.5f); CHECK(title_delta == 0.5f);
    load(&receiver, reinterpret_cast<const Request*>(1));
    Receiver wrong{};
    CHECK(swap(&wrong, &result, 5, 6) == &result);
    CHECK(use(&receiver, &result, reinterpret_cast<void*>(1), 2, 3, 4, 5, auxiliary) == &result);
    CHECK(!movie(&receiver, reinterpret_cast<const char*>(1)));
    battle(&receiver, 2);
    CHECK(seen.calls == before && !plugin.callbacks_off);
    for (uint32_t event = BSX_EVENT_TITLE_SCREEN; event <= BSX_EVENT_BATTLE_STATE; ++event) {
        if (event == BSX_EVENT_WEAPON_SWAP) { CHECK(loader.event_enabled(event)); continue; }
        CHECK(!loader.event_enabled(event));
        CHECK(loader.subscribe(&plugin, event, observe, &seen) == BSX_E_UNAVAILABLE);
    }
    CHECK(loader.event_enabled(BSX_EVENT_FRAME));
    const auto calls = native_calls;
    title(&receiver, 2.f); load(&receiver, &request); swap(&equipment, &result, 0, 1);
    use(&receiver, &result, &actor, 1, 2, 3, 4, auxiliary); movie(&receiver, path); battle(&receiver, 1);
    auto expected = before;
    ++expected[BSX_EVENT_WEAPON_SWAP];
    CHECK(seen.calls == expected);
    for (uint32_t event = BSX_EVENT_TITLE_SCREEN; event <= BSX_EVENT_BATTLE_STATE; ++event)
        CHECK(native_calls[event] == calls[event] + 1);
    loader.flush_log();
    const auto log = read_log(config.log_path);
    CHECK(log.find("unknown event") != std::string::npos); // event 9 belongs to the completion adapter
    const auto skipped = log.find("event 12: skipped a call: equipment vtable mismatch");
    CHECK(skipped != std::string::npos && log.find("event 12: skipped", skipped + 1) == std::string::npos);
    for (uint32_t event = BSX_EVENT_TITLE_SCREEN; event <= BSX_EVENT_BATTLE_STATE; ++event) {
        if (event == BSX_EVENT_WEAPON_SWAP) { CHECK(log.find("event 12 (WEAPON_SWAP) switched off") == std::string::npos); continue; }
        static const char* const names[] = {"TITLE_SCREEN", "LOAD_REQUEST", "WEAPON_SWAP", "QUICK_SLOT_USE",
                                            "MOVIE", "BATTLE_STATE"};
        const auto text = "event " + std::to_string(event) + " (" + names[event - BSX_EVENT_TITLE_SCREEN] +
                          ") switched off";
        const auto pos = log.find(text);
        CHECK(pos != std::string::npos && log.find(text, pos + 1) == std::string::npos);
    }
}

void supported_build_tests(const std::filesystem::path& scratch, bool newer) {
    auto build_api = api;
    build_api.build = newer ? +[]() -> const char* { return "1.0.0.3462"; }
                            : +[]() -> const char* { return "1.0.0.3460"; };
    bsx::GameEvents* events = nullptr;
    bsx::Config config;
    config.plugin_dir = scratch / "none"; config.log_path = scratch / (newer ? "3462.log" : "3460.log");
    config.enable_event = [&](uint32_t id) { return events->enable(id); };
    bsx::Loader loader(config);
    bsx::GameEvents adapter(loader, install, build_api); events = &adapter;
    loader.run();
    bsx_plugin plugin; ready(plugin); Seen seen;
    const auto before = installs;
    for (uint32_t event = BSX_EVENT_TITLE_SCREEN; event <= BSX_EVENT_BATTLE_STATE; ++event)
        CHECK(loader.subscribe(&plugin, event, observe, &seen) == BSX_OK);
    CHECK(installs == before + 6);
    CHECK(loader.subscribe(&plugin, BSX_EVENT_WORLD_READY, observe, &seen) == BSX_E_UNAVAILABLE);
}

// With a mid installer, LOAD_REQUEST is a mid hook at the function's entry: no function hook (so other
// mods' function hooks keep the game's return address), arguments from rcx/rdx, and the same event.
cdal_mid_fn mid_fn = nullptr;
void* mid_user = nullptr;
unsigned mid_installs = 0;
uint32_t mid_id = 0;
std::string install_mid(uint32_t id, cdal_mid_fn fn, void* user) {
    ++mid_installs; mid_id = id; mid_fn = fn; mid_user = user;
    return {};
}
void mid_tests(const std::filesystem::path& scratch) {
    bsx::GameEvents* events = nullptr;
    bsx::Config config;
    config.plugin_dir = scratch / "none"; config.log_path = scratch / "mid.log";
    config.enable_event = [&](uint32_t id) { return events->enable(id); };
    bsx::Loader loader(config);
    bsx::GameEvents adapter(loader, install, api); events = &adapter;
    adapter.set_mid_installer(install_mid);
    loader.run();
    bsx_plugin plugin; ready(plugin); Seen seen;
    const auto before = installs;
    CHECK(loader.subscribe(&plugin, BSX_EVENT_LOAD_REQUEST, observe, &seen) == BSX_OK);
    CHECK(installs == before && mid_installs == 1 && mid_id == CDAL_ID_LoadingManager_QueueRequest && mid_fn);
    CHECK(loader.subscribe(&plugin, BSX_EVENT_MOVIE, observe, &seen) == BSX_OK);
    CHECK(installs == before + 1 && mid_installs == 1);  // other events keep their function hooks
    if (!mid_fn) return;
    Receiver receiver{};
    Request request; request.bytes[request_stage] = 4;
    reinterpret_cast<unsigned char*>(&receiver)[manager_stage] = 3;
    cdal_context context{};
    context.rcx = reinterpret_cast<P>(&receiver);
    context.rdx = reinterpret_cast<P>(&request);
    seen.expected_native = native_calls[BSX_EVENT_LOAD_REQUEST];
    mid_fn(&context, mid_user);
    CHECK(seen.calls[BSX_EVENT_LOAD_REQUEST] == 1 && seen.load.manager == &receiver);
    CHECK(seen.load.requested_stage == 4 && seen.load.previous_stage == 3);
    CHECK(context.rcx == reinterpret_cast<P>(&receiver) && context.rdx == reinterpret_cast<P>(&request));
    context.rdx = 1;  // an unreadable request switches only this event off, as with the function hook
    mid_fn(&context, mid_user);
    CHECK(seen.calls[BSX_EVENT_LOAD_REQUEST] == 1 && !loader.event_enabled(BSX_EVENT_LOAD_REQUEST));
}

uint32_t* BSX_MSABI load_out_site(void* manager, uint32_t* out, const Request* request) {
    ++native_calls[BSX_EVENT_LOAD_REQUEST];
    forwarded[0] = reinterpret_cast<P>(manager); forwarded[1] = reinterpret_cast<P>(out);
    forwarded[2] = reinterpret_cast<P>(request);
    if (out) *out = 0;
    if (reinterpret_cast<P>(manager) > 1 && reinterpret_cast<P>(request) > 1)
        reinterpret_cast<unsigned char*>(manager)[manager_stage] = request->bytes[request_stage];
    return out;
}

void queue_out_tests(const std::filesystem::path& scratch) {
    auto out_api = api;
    out_api.build = +[]() -> const char* { return "1.0.0.3999"; };
    out_api.supports = +[](uint32_t id, int) { return id == CDAL_ID_LoadingManager_QueueRequestOut ? 1 : 0; };
    out_api.address = +[](uint32_t id) -> P {
        if (id == CDAL_ID_LoadingManager_QueueRequest) return 0;
        if (id == CDAL_ID_LoadingManager_QueueRequestOut) return reinterpret_cast<P>(&load_out_site);
        return address(id);
    };
    {
        mid_fn = nullptr; mid_user = nullptr; mid_installs = 0; mid_id = 0;
        bsx::GameEvents* events = nullptr;
        bsx::Config config;
        config.plugin_dir = scratch / "none"; config.log_path = scratch / "mid-out.log";
        config.enable_event = [&](uint32_t id) { return events->enable(id); };
        bsx::Loader loader(config);
        bsx::GameEvents adapter(loader, install, out_api); events = &adapter;
        adapter.set_mid_installer(install_mid);
        loader.run();
        bsx_plugin plugin; ready(plugin); Seen seen;
        CHECK(loader.subscribe(&plugin, BSX_EVENT_LOAD_REQUEST, observe, &seen) == BSX_OK);
        CHECK(mid_installs == 1 && mid_id == CDAL_ID_LoadingManager_QueueRequestOut && mid_fn);
        if (!mid_fn) return;
        Receiver receiver{};
        Request request; request.bytes[request_stage] = 7;
        reinterpret_cast<unsigned char*>(&receiver)[manager_stage] = 5;
        uint32_t out = 99;
        cdal_context context{};
        context.rcx = reinterpret_cast<P>(&receiver);
        context.rdx = reinterpret_cast<P>(&out);
        context.r8 = reinterpret_cast<P>(&request);
        seen.expected_native = native_calls[BSX_EVENT_LOAD_REQUEST];
        mid_fn(&context, mid_user);
        CHECK(seen.calls[BSX_EVENT_LOAD_REQUEST] == 1 && seen.load.manager == &receiver);
        CHECK(seen.load.requested_stage == 7 && seen.load.previous_stage == 5);
    }
    {
        auto out_install = +[](uint32_t id, void* detour, void** original) -> std::string {
            if (id != CDAL_ID_LoadingManager_QueueRequestOut) return "unexpected hook ID";
            *original = reinterpret_cast<void*>(&load_out_site);
            thunks[BSX_EVENT_LOAD_REQUEST] = detour;
            return {};
        };
        bsx::GameEvents* events = nullptr;
        bsx::Config config;
        config.plugin_dir = scratch / "none"; config.log_path = scratch / "fn-out.log";
        config.enable_event = [&](uint32_t id) { return events->enable(id); };
        bsx::Loader loader(config);
        bsx::GameEvents adapter(loader, out_install, out_api); events = &adapter;
        loader.run();
        bsx_plugin plugin; ready(plugin); Seen seen;
        CHECK(loader.subscribe(&plugin, BSX_EVENT_LOAD_REQUEST, observe, &seen) == BSX_OK);
        auto fn = reinterpret_cast<decltype(&load_out_site)>(thunks[BSX_EVENT_LOAD_REQUEST]);
        CHECK(fn != nullptr);
        if (!fn) return;
        Receiver receiver{};
        Request request; request.bytes[request_stage] = 9;
        reinterpret_cast<unsigned char*>(&receiver)[manager_stage] = 6;
        uint32_t out = 77;
        seen.expected_native = native_calls[BSX_EVENT_LOAD_REQUEST];
        CHECK(fn(&receiver, &out, &request) == &out && out == 0);
        CHECK(seen.calls[BSX_EVENT_LOAD_REQUEST] == 1 && seen.load.requested_stage == 9 && seen.load.previous_stage == 6);
        CHECK(reinterpret_cast<unsigned char*>(&receiver)[manager_stage] == 9);
    }
}

void unavailable_tests(const std::filesystem::path& scratch) {
    struct Missing { uint32_t event, id; };
    const Missing cases[]{
        {BSX_EVENT_TITLE_SCREEN, CDAL_ID_RootTitle_Tick},
        {BSX_EVENT_LOAD_REQUEST, CDAL_ID_LoadingManager_QueueRequest},
        {BSX_EVENT_LOAD_REQUEST, CDAL_ID_LoadingRequest_Stage},
        {BSX_EVENT_LOAD_REQUEST, CDAL_ID_LoadingManager_Stage},
        {BSX_EVENT_WEAPON_SWAP, CDAL_ID_ClientEquipment_Swap},
        {BSX_EVENT_WEAPON_SWAP, CDAL_ID_pa_ClientEquipSlotActorComponent_vftable},
        {BSX_EVENT_QUICK_SLOT_USE, CDAL_ID_UsableItem_Use},
        {BSX_EVENT_MOVIE, CDAL_ID_Movie_Open},
        {BSX_EVENT_BATTLE_STATE, CDAL_ID_Hud_SetBattleStateClass}
    };
    for (const auto& c : cases) {
        missing_id = c.id; requires = installs = 0;
        bsx::GameEvents* events = nullptr;
        bsx::Config config; config.plugin_dir = scratch / "none";
        config.log_path = scratch / ("missing-" + std::to_string(c.id) + ".log");
        config.enable_event = [&](uint32_t id) { return events->enable(id); };
        bsx::Loader loader(config); bsx::GameEvents adapter(loader, install, api); events = &adapter;
        loader.run(); bsx_plugin plugin; ready(plugin); Seen seen;
        CHECK(loader.subscribe(&plugin, c.event, observe, &seen) == BSX_E_UNAVAILABLE);
        CHECK(loader.subscribe(&plugin, c.event, observe, &seen) == BSX_E_UNAVAILABLE);
        CHECK(requires == 1 && installs == 0);
        missing_id = 0;
        const auto other = c.event == BSX_EVENT_TITLE_SCREEN ? BSX_EVENT_MOVIE : BSX_EVENT_TITLE_SCREEN;
        CHECK(loader.subscribe(&plugin, other, observe, &seen) == BSX_OK);
        loader.flush_log();
        CHECK(read_log(config.log_path).find("fake-build: missing ID " + std::to_string(c.id)) != std::string::npos);
    }
    bsx::Config config; config.plugin_dir = scratch / "none"; config.log_path = scratch / "bad-sites.log";
    bsx::Loader loader(config); loader.run();
    bsx::GameEvents adapter(loader, install, api);
    bad_site = CDAL_ID_RootTitle_Tick;
    CHECK(adapter.enable(BSX_EVENT_TITLE_SCREEN).find("executable") != std::string::npos);
    bad_site = 0; failed_value = CDAL_ID_LoadingManager_Stage;
    CHECK(adapter.enable(BSX_EVENT_LOAD_REQUEST).find("offset lookup failed") != std::string::npos);
    failed_value = 0; failed_hook = CDAL_ID_Movie_Open;
    CHECK(adapter.enable(BSX_EVENT_MOVIE) == "fake hook conflict");
    failed_hook = 0;
}
}

int main(int argc, char** argv) {
    if (argc != 2) return 2;
    std::filesystem::create_directories(argv[1]);
    player_tests();
    dispatch_tests(argv[1]);
    unavailable_tests(argv[1]);
    supported_build_tests(argv[1], false);
    supported_build_tests(argv[1], true);
    mid_tests(argv[1]);
    queue_out_tests(argv[1]);
    if (!failures) std::puts("BSX events passed: six fake sites preserve native arguments/results; subscription (including 3460/3462), missing IDs, sanity switch-off, player guards and API-2 prefix; WORLD_READY uses the completion adapter; LOAD_REQUEST observes through a mid hook when one is available");
    return failures ? 1 : 0;
}
