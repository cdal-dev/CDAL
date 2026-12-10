// Fake IDs and native sites through the real shared hook chain; no game files/process.
// SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0
#include "../src/after_events.hpp"
#include "../src/loader.hpp"
#include <cdal/ids.h>
#include <array>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <future>
#include <new>
#include <stdexcept>
#include <thread>
#include <vector>

static thread_local bool count_allocations;
static thread_local unsigned allocations;
void* operator new(std::size_t size) {
    if (count_allocations) ++allocations;
    if (auto* p = std::malloc(size ? size : 1)) return p;
    throw std::bad_alloc();
}
void operator delete(void* p) noexcept { std::free(p); }
void operator delete(void* p, std::size_t) noexcept { std::free(p); }
void* operator new[](std::size_t size) { return ::operator new(size); }
void operator delete[](void* p) noexcept { ::operator delete(p); }
void operator delete[](void* p, std::size_t) noexcept { ::operator delete(p); }

static int failures;
#define CHECK(c) do { if (!(c)) { std::fprintf(stderr, "%d: %s\n", __LINE__, #c); ++failures; } } while (0)
#if defined(_MSC_VER)
#define NOINLINE __declspec(noinline)
#else
#define NOINLINE __attribute__((noinline))
#endif
using P = std::uintptr_t;
using namespace std::chrono_literals;
namespace {
constexpr std::array<std::uint32_t, 8> ids{CDAL_ID_SaveGame_LoadSlot, CDAL_ID_ClientEquipment_Equip,
    CDAL_ID_ClientEquipment_Unequip, CDAL_ID_LoadingManager_QueueRequest, CDAL_ID_ClientEquipment_Swap,
    CDAL_ID_UsableItem_Use, CDAL_ID_Movie_Open, CDAL_ID_Hud_SetBattleStateClass};
constexpr std::array<std::uint32_t, 8> before{BSX_EVENT_SAVE_LOAD, BSX_EVENT_EQUIP, BSX_EVENT_UNEQUIP,
    BSX_EVENT_LOAD_REQUEST, BSX_EVENT_WEAPON_SWAP, BSX_EVENT_QUICK_SLOT_USE, BSX_EVENT_MOVIE, BSX_EVENT_BATTLE_STATE};
std::array<P, 8> forwarded{};
std::array<unsigned, BSX_EVENT_REVIVE + 1> calls{};
std::array<int, 16> order{};
unsigned order_count{};
std::int32_t code = -1234567, alternate = 91;
bool alternate_return{}, throw_native{}, movie_result{}, mutate_path{}, unreadable_result{};
std::atomic<bool> hold_native{}, native_entered{}, release_native{};
std::uint32_t missing_id{}, bad_site{}, bad_offset{};
bool exact = true;
const char* build_name = "1.0.0.3446";
struct Receiver { P vtable; std::array<unsigned char, 56> fields{}; };
constexpr P request_offset = 13, manager_offset = 29;

void entered(unsigned event) {
    ++calls[event]; order[order_count++] = 2;
    if (throw_native) throw std::runtime_error("native exception");
    if (hold_native) {
        native_entered = true;
        while (!release_native.load()) std::this_thread::yield();
    }
}
NOINLINE std::uint32_t* BSX_MSABI save_site(void* obj, std::uint32_t* out, const std::uint64_t* key, std::uint32_t arg) {
    entered(BSX_EVENT_SAVE_LOAD_AFTER);
    forwarded = {P(obj), P(out), P(key), arg};
    *out = 0xFEDCBA98u;
    return out;
}
NOINLINE std::int32_t* BSX_MSABI equip_site(void* obj, std::int32_t* out, std::uint16_t a, std::uint16_t b, std::uint16_t c) {
    entered(BSX_EVENT_EQUIP_AFTER); forwarded = {P(obj), P(out), a, b, c}; *out = code;
    return alternate_return ? &alternate : out;
}
NOINLINE std::int32_t* BSX_MSABI unequip_site(void* obj, std::int32_t* out, std::uint16_t tag) {
    entered(BSX_EVENT_UNEQUIP_AFTER); forwarded = {P(obj), P(out), tag}; *out = code;
    return unreadable_result ? reinterpret_cast<std::int32_t*>(1) : out;
}
NOINLINE void BSX_MSABI queue_site(void* obj, const void* request) {
    entered(BSX_EVENT_LOAD_REQUEST_AFTER); forwarded = {P(obj), P(request)};
    static_cast<unsigned char*>(obj)[manager_offset] = 4;
}
NOINLINE std::int32_t* BSX_MSABI swap_site(void* obj, std::int32_t* out, std::uint16_t a, std::uint16_t b) {
    entered(BSX_EVENT_WEAPON_SWAP_AFTER); forwarded = {P(obj), P(out), a, b}; *out = code; return out;
}
NOINLINE std::int32_t* BSX_MSABI use_site(void* obj, std::int32_t* out, void* actor, std::uint16_t storage,
    std::uint16_t index, std::uint64_t amount, std::uint16_t parameter, void* auxiliary) {
    entered(BSX_EVENT_QUICK_SLOT_USE_AFTER);
    forwarded = {P(obj), P(out), P(actor), storage, index, amount, parameter, P(auxiliary)};
    *out = code; *static_cast<unsigned char*>(auxiliary) = 0xC3; return out;
}
NOINLINE bool BSX_MSABI movie_site(void* obj, const char* path) {
    entered(BSX_EVENT_MOVIE_AFTER); forwarded = {P(obj), P(path)};
    if (mutate_path) const_cast<char*>(path)[0] = 'z';
    return movie_result;
}
NOINLINE void BSX_MSABI battle_site(void* obj, std::uint8_t battle) {
    entered(BSX_EVENT_BATTLE_STATE_AFTER); forwarded = {P(obj), battle};
}
const std::array<P, 8> addresses{P(save_site), P(equip_site), P(unequip_site), P(queue_site),
    P(swap_site), P(use_site), P(movie_site), P(battle_site)};
P vtable[]{P(equip_site)};
P address(std::uint32_t id) {
    if (id == bad_site) return 1;
    if (id == CDAL_ID_pa_ClientEquipSlotActorComponent_vftable) return P(vtable);
    for (std::size_t i = 0; i < ids.size(); ++i) if (ids[i] == id) return addresses[i];
    return 0;
}
cdal_result require(const std::uint32_t* needed, std::uint32_t count, char* error, std::size_t capacity) {
    for (std::uint32_t i = 0; i < count; ++i) if (needed[i] == missing_id) {
        std::snprintf(error, capacity, "missing ID %u", missing_id); return CDAL_E_UNRESOLVED;
    }
    return CDAL_OK;
}
cdal_result value(std::uint32_t id, std::uint64_t* out) {
    if (id == bad_offset) return CDAL_E_UNRESOLVED;
    if (id == CDAL_ID_LoadingRequest_Stage) *out = request_offset;
    else if (id == CDAL_ID_LoadingManager_Stage) *out = manager_offset;
    else return CDAL_E_UNKNOWN_ID;
    return CDAL_OK;
}
const char* build() { return build_name; }
int matched() { return exact; }
bool unchecked = false;
int supports(std::uint32_t id, int checked) { return exact && id != missing_id && !(checked && unchecked); }
bsx::EventIds api{require, address, value, build, supports};
std::vector<cdal_hook_handle> legacy_handles;
std::string install_before(std::uint32_t id, void* detour, void** original) {
    cdal_hook_options options{sizeof options, "BSX", 1000};
    cdal_hook_handle handle{};
    if (cdal_hook_function(address(id), detour, original, &options, &handle) != CDAL_OK) return cdal_last_error();
    legacy_handles.push_back(handle); return {};
}
struct Seen {
    unsigned count{};
    bsx_save_load_after_event save{};
    bsx_equip_after_event equip{};
    bsx_unequip_after_event unequip{};
    bsx_load_request_after_event queue{};
    bsx_weapon_swap_after_event swap{};
    bsx_quick_slot_use_after_event use{};
    bsx_movie_after_event movie{};
    bsx_battle_state_after_event battle{};
};
void observe(std::uint32_t event, const void* data, void* user) {
    auto& seen = *static_cast<Seen*>(user);
    ++seen.count; order[order_count++] = 3;
    switch (event) {
    case BSX_EVENT_SAVE_LOAD_AFTER: seen.save = *static_cast<const bsx_save_load_after_event*>(data); break;
    case BSX_EVENT_EQUIP_AFTER: seen.equip = *static_cast<const bsx_equip_after_event*>(data); break;
    case BSX_EVENT_UNEQUIP_AFTER: seen.unequip = *static_cast<const bsx_unequip_after_event*>(data); break;
    case BSX_EVENT_LOAD_REQUEST_AFTER: seen.queue = *static_cast<const bsx_load_request_after_event*>(data); break;
    case BSX_EVENT_WEAPON_SWAP_AFTER: seen.swap = *static_cast<const bsx_weapon_swap_after_event*>(data); break;
    case BSX_EVENT_QUICK_SLOT_USE_AFTER: seen.use = *static_cast<const bsx_quick_slot_use_after_event*>(data); break;
    case BSX_EVENT_MOVIE_AFTER: seen.movie = *static_cast<const bsx_movie_after_event*>(data); break;
    case BSX_EVENT_BATTLE_STATE_AFTER: seen.battle = *static_cast<const bsx_battle_state_after_event*>(data); break;
    }
}
void before_observe(std::uint32_t, const void*, void*) { order[order_count++] = 1; }
void throwing(std::uint32_t, const void*, void*) { throw std::runtime_error("plugin exception"); }
void ready(bsx_plugin& plugin) {
    plugin.name = "after-fixture"; plugin.decided = true; plugin.state = BSX_PLUGIN_LOADED; plugin.ready = true;
}
// Volatile function pointers keep the compiler from bypassing the patched entries.
bsx::SaveAfterFn volatile call_save = save_site;
bsx::EquipAfterFn volatile call_equip = equip_site;
bsx::UnequipAfterFn volatile call_unequip = unequip_site;
bsx::QueueAfterFn volatile call_queue = queue_site;
bsx::SwapAfterFn volatile call_swap = swap_site;
bsx::UseAfterFn volatile call_use = use_site;
bsx::MovieAfterFn volatile call_movie = movie_site;
bsx::BattleAfterFn volatile call_battle = battle_site;
std::atomic<bool> callback_entered{}, callback_release{};
void blocking(std::uint32_t, const void*, void*) {
    callback_entered = true;
    while (!callback_release.load()) std::this_thread::yield();
}
struct SelfRemoval { bsx::Loader* loader; bsx_plugin* plugin; unsigned calls{}; };
void self_remove(std::uint32_t event, const void*, void* user) {
    auto& state = *static_cast<SelfRemoval*>(user);
    ++state.calls;
    CHECK(state.loader->unsubscribe(state.plugin, event, self_remove) == BSX_OK);
}

void tests(const std::filesystem::path& path, const char* name) {
    std::filesystem::create_directories(path);
    build_name = name;
    movie_result = false;
    callback_entered = false; callback_release = false;
    bsx::AfterEvents* after{};
    bsx::Config config; config.plugin_dir = path / "plugins"; config.log_path = path / "after.log";
    config.enable_event = [&](std::uint32_t event) {
        return event >= BSX_EVENT_SAVE_LOAD_AFTER && event <= BSX_EVENT_BATTLE_STATE_AFTER
            ? after->enable(event) : std::string{};
    };
    bsx::Loader loader(config); loader.run();
    bsx::AfterEvents events(loader, api, matched); after = &events;
    bsx_plugin plugin, old, faulty; ready(plugin); ready(old); ready(faulty);
    old.api_version = 2; old.min_api_version = 2;
    Seen seen;
    // Install the unchanged request observers too, testing their real order in the chain.
    bsx::GameEvents requests(loader, install_before, api);
    bsx::EventContext context{&loader, P(vtable)};
    std::array<void*, 3> originals{};
    const std::array<bsx::NotifyFn, 3> callbacks{bsx::on_save_load, bsx::on_equip, bsx::on_unequip};
    for (std::size_t i = 0; i < before.size(); ++i) {
        if (i < 3) {
            void* thunk = bsx::make_notify_thunk(callbacks[i], &context, &originals[i]);
            CHECK(thunk && install_before(ids[i], thunk, &originals[i]).empty());
        } else CHECK(requests.enable(before[i]).empty());
        CHECK(loader.subscribe(&old, before[i], before_observe, nullptr) == BSX_OK);
    }
    for (std::uint32_t event = BSX_EVENT_SAVE_LOAD_AFTER; event <= BSX_EVENT_BATTLE_STATE_AFTER; ++event) {
        CHECK(loader.subscribe(&plugin, event, observe, &seen) == BSX_OK);
    }
    Receiver object{P(vtable)}, actor{P(vtable)};
    std::array<unsigned char, 64> request{}; request[request_offset] = 3;
    reinterpret_cast<unsigned char*>(&object)[manager_offset] = 6;
    std::int32_t out{}; std::uint32_t save_out{}; std::uint64_t key = 0xFEDCBA9876543210ull;
    const auto check_order = [&] { CHECK(order_count == 3 && order[0] == 1 && order[1] == 2 && order[2] == 3); order_count = 0; };
    CHECK(call_save(&object, &save_out, &key, 0x87654321u) == &save_out); check_order();
    CHECK(save_out == 0xFEDCBA98u && seen.save.result == save_out && seen.save.key == key &&
          seen.save.argument == 0x87654321u && seen.save.flags == 0 && seen.save.native_result == &save_out);
    CHECK(call_equip(&object, &out, 0x1234, 0x5678, 0x9ABC) == &out); check_order();
    CHECK(out == code && seen.equip.result == code && seen.equip.tag == 0x9ABC && forwarded[4] == 0x9ABC);
    CHECK(call_unequip(&object, &out, 0xABCD) == &out); check_order();
    CHECK(seen.unequip.tag == 0xABCD && seen.unequip.bucket == 0xFFFF && seen.unequip.index == 0xFFFF);
    call_queue(&object, request.data()); check_order();
    CHECK(seen.queue.requested_stage == 3 && seen.queue.previous_stage == 6 && seen.queue.current_stage == 4);
    CHECK(call_swap(&object, &out, 0x1234, 0xABCD) == &out); check_order();
    CHECK(seen.swap.slot == 0x1234 && seen.swap.slot2 == 0xABCD && seen.swap.result == code);
    unsigned char auxiliary = 0;
    CHECK(call_use(&object, &out, &actor, 0xFEDC, 0xABCD, UINT64_C(0xFEDCBA9876543210), 0x1234, &auxiliary) == &out);
    check_order();
    CHECK((forwarded == std::array<P, 8>{P(&object), P(&out), P(&actor), 0xFEDC, 0xABCD,
        UINT64_C(0xFEDCBA9876543210), 0x1234, P(&auxiliary)}));
    CHECK(auxiliary == 0xC3 && seen.use.result == code && seen.use.amount == UINT64_C(0xFEDCBA9876543210));
    CHECK(!call_movie(&object, "movie.mp4")); check_order();
    CHECK(seen.movie.result == 0 && !std::strcmp(seen.movie.path, "movie.mp4"));
    movie_result = true; CHECK(call_movie(&object, "second.mp4")); check_order(); CHECK(seen.movie.result == 1);
    call_battle(&object, 1); check_order(); CHECK(seen.battle.in_battle == 1);
    // Warmed normal capture and dispatch do not allocate, including the large path payload.
    allocations = 0; count_allocations = true;
    for (unsigned i = 0; i < 100; ++i) {
        call_equip(&object, &out, 1, 2, 3); order_count = 0;
        call_use(&object, &out, &actor, 1, 2, UINT64_MAX, 0xFFFF, &auxiliary); order_count = 0;
        call_movie(&object, "allocation-check"); order_count = 0;
    }
    count_allocations = false;
    CHECK(allocations == 0);
    // Self-unsubscribe cancels later deliveries while this callback is allowed to finish.
    SelfRemoval self{&loader, &plugin};
    CHECK(loader.subscribe(&plugin, BSX_EVENT_BATTLE_STATE_AFTER, self_remove, &self) == BSX_OK);
    call_battle(&object, 0); check_order();
    call_battle(&object, 1); check_order();
    CHECK(self.calls == 1);
    // The before-copy survives native mutation of input memory.
    char mutable_path[] = "before.mp4";
    mutate_path = true; CHECK(call_movie(&object, mutable_path)); check_order(); mutate_path = false;
    CHECK(mutable_path[0] == 'z' && !std::strcmp(seen.movie.path, "before.mp4"));
    std::array<char, 600> long_path{}; long_path.fill('x'); long_path.back() = 0;
    CHECK(call_movie(&object, long_path.data())); check_order();
    CHECK(seen.movie.path_truncated == 1 && seen.movie.path[510] == 'x' && seen.movie.path[511] == 0);
    // The actual returned pointer, even one substituted by another hook, is preserved.
    alternate_return = true;
    CHECK(call_equip(&object, &out, 1, 2, 3) == &alternate); check_order();
    CHECK(seen.equip.native_result == &alternate && seen.equip.result == alternate && out == code);
    alternate_return = false;
    // Native unwind is untouched and does not synthesize an after event.
    auto count = seen.count; throw_native = true;
    try { call_movie(&object, "throws"); CHECK(false); } catch (const std::runtime_error&) {}
    throw_native = false; CHECK(seen.count == count); order_count = 0;
    // A callback exception disables that plugin, while later callbacks and native return survive.
    CHECK(loader.unsubscribe(&plugin, BSX_EVENT_EQUIP_AFTER, observe) == BSX_OK);
    CHECK(loader.subscribe(&faulty, BSX_EVENT_EQUIP_AFTER, throwing, nullptr) == BSX_OK);
    CHECK(loader.subscribe(&plugin, BSX_EVENT_EQUIP_AFTER, observe, &seen) == BSX_OK);
    CHECK(call_equip(&object, &out, 1, 2, 3) == &out); check_order();
    CHECK(faulty.callbacks_off && out == code);
    // Unsubscribe while native work is in flight cancels delivery at the after boundary.
    hold_native = true; native_entered = false; release_native = false;
    auto running = std::async(std::launch::async, [&] { return call_movie(&object, "in-flight"); });
    while (!native_entered.load()) std::this_thread::yield();
    count = seen.count;
    CHECK(loader.unsubscribe(&plugin, BSX_EVENT_MOVIE_AFTER, observe) == BSX_OK);
    release_native = true; CHECK(running.get()); hold_native = false;
    CHECK(seen.count == count); order_count = 0;
    // Unsubscribe also drains an already-active callback on another thread.
    CHECK(loader.subscribe(&plugin, BSX_EVENT_MOVIE_AFTER, blocking, nullptr) == BSX_OK);
    running = std::async(std::launch::async, [&] { return call_movie(&object, "callback"); });
    while (!callback_entered.load()) std::this_thread::yield();
    auto removal = std::async(std::launch::async, [&] { return loader.unsubscribe(&plugin, BSX_EVENT_MOVIE_AFTER, blocking); });
    CHECK(removal.wait_for(30ms) == std::future_status::timeout);
    callback_release = true; CHECK(removal.get() == BSX_OK); CHECK(running.get()); order_count = 0;
    unreadable_result = true;
    CHECK(call_unequip(&object, &out, 1) == reinterpret_cast<std::int32_t*>(1)); order_count = 0;
    CHECK(!loader.event_enabled(BSX_EVENT_UNEQUIP_AFTER) && loader.event_enabled(BSX_EVENT_EQUIP_AFTER));
    unreadable_result = false;
    // Bad receivers disable only the after event; native forwarding remains intact.
    object.vtable = 0;
    for (unsigned i = 0; i < bsx::ReceiverCheck::kLimit; ++i) {
        CHECK(call_equip(&object, &out, 1, 2, 3) == &out); order_count = 0;
    }
    CHECK(!loader.event_enabled(BSX_EVENT_EQUIP_AFTER));
    CHECK(loader.event_enabled(BSX_EVENT_MOVIE_AFTER));
    CHECK(loader.subscribe(&plugin, BSX_EVENT_EQUIP_AFTER, observe, &seen) == BSX_E_UNAVAILABLE);
    object.vtable = P(vtable);
    for (auto h : legacy_handles) CHECK(cdal_unhook(h) == CDAL_OK);
    legacy_handles.clear();
}

void refusal_tests(const std::filesystem::path& path) {
    for (int test = 0; test < 5; ++test) {
        bsx::AfterEvents* after{};
        bsx::Config config; config.plugin_dir = path / "empty";
        config.enable_event = [&](std::uint32_t event) { return after->enable(event); };
        bsx::Loader loader(config); loader.run();
        bsx::AfterEvents events(loader, api, matched); after = &events;
        bsx_plugin plugin; ready(plugin); Seen seen;
        exact = test != 0;
        build_name = test == 1 ? "1.0.0.9999" : "1.0.0.3460";
        unchecked = test == 1;
        missing_id = test == 2 ? CDAL_ID_LoadingRequest_Stage : 0;
        bad_site = test == 3 ? CDAL_ID_LoadingManager_QueueRequest : 0;
        bad_offset = test == 4 ? CDAL_ID_LoadingManager_Stage : 0;
        CHECK(loader.subscribe(&plugin, BSX_EVENT_LOAD_REQUEST_AFTER, observe, &seen) == BSX_E_UNAVAILABLE);
        if (test >= 2) CHECK(loader.subscribe(&plugin, BSX_EVENT_MOVIE_AFTER, observe, &seen) == BSX_OK);
        exact = true; unchecked = false; build_name = "1.0.0.3446"; missing_id = bad_site = bad_offset = 0;
    }
}

NOINLINE std::uint32_t* BSX_MSABI save_site_5(void* obj, std::uint32_t* out, const std::uint64_t* key,
                                              std::uint32_t arg, std::uint64_t scratch) {
    entered(BSX_EVENT_SAVE_LOAD_AFTER);
    // Clobber the 5th-argument stack home slot as 1.0.0.3999 SaveGame::LoadSlot does (PF-039).
    *reinterpret_cast<volatile std::uint64_t*>(&scratch) = 0xCAFEBABE12345678ULL;
    forwarded = {P(obj), P(out), P(key), arg};
    *out = 0x12345678u;
    return out;
}
NOINLINE std::uint32_t* BSX_MSABI queue_out_site(void* obj, std::uint32_t* out, const void* request) {
    entered(BSX_EVENT_LOAD_REQUEST_AFTER);
    forwarded = {P(obj), P(out), P(request)};
    static_cast<unsigned char*>(obj)[manager_offset] = 7;
    if (out) *out = 0;
    return out;
}
bsx::QueueOutAfterFn volatile call_queue_out = queue_out_site;

void queue_out_and_save5_tests(const std::filesystem::path& path) {
    std::filesystem::create_directories(path);
    auto out_api = api;
    out_api.build = +[]() -> const char* { return "1.0.0.3999"; };
    out_api.address = +[](std::uint32_t id) -> P {
        if (id == CDAL_ID_SaveGame_LoadSlot) return P(save_site_5);
        if (id == CDAL_ID_LoadingManager_QueueRequest) return 0;
        if (id == CDAL_ID_LoadingManager_QueueRequestOut) return P(queue_out_site);
        return address(id);
    };
    bsx::AfterEvents* after{};
    bsx::Config config; config.plugin_dir = path / "plugins"; config.log_path = path / "after-3999.log";
    config.enable_event = [&](std::uint32_t event) {
        return event >= BSX_EVENT_SAVE_LOAD_AFTER && event <= BSX_EVENT_BATTLE_STATE_AFTER
            ? after->enable(event) : std::string{};
    };
    bsx::Loader loader(config); loader.run();
    bsx::AfterEvents events(loader, out_api, matched); after = &events;
    bsx_plugin plugin; ready(plugin); Seen seen;
    CHECK(loader.subscribe(&plugin, BSX_EVENT_SAVE_LOAD_AFTER, observe, &seen) == BSX_OK);
    CHECK(loader.subscribe(&plugin, BSX_EVENT_LOAD_REQUEST_AFTER, observe, &seen) == BSX_OK);
    Receiver object{P(vtable)};
    std::array<unsigned char, 64> request{}; request[request_offset] = 5;
    reinterpret_cast<unsigned char*>(&object)[manager_offset] = 2;
    std::uint32_t save_out{}, queue_ret = 99;
    std::uint64_t key = 0x0123456789ABCDEFULL;
    order_count = 0;
    CHECK(reinterpret_cast<bsx::SaveAfterFn>(save_site_5)(&object, &save_out, &key, 0x11223344u) == &save_out);
    CHECK(save_out == 0x12345678u && seen.save.result == 0x12345678u && seen.save.key == key &&
          seen.save.argument == 0x11223344u && seen.save.native_result == &save_out);
    order_count = 0;
    CHECK(call_queue_out(&object, &queue_ret, request.data()) == &queue_ret);
    CHECK(queue_ret == 0 && seen.queue.requested_stage == 5 && seen.queue.previous_stage == 2 &&
          seen.queue.current_stage == 7);
}
}
int main(int argc, char** argv) {
    CHECK(argc == 2);
    if (argc != 2) return 1;
    const std::filesystem::path path = argv[1];
    std::filesystem::create_directories(path);
    tests(path / "3446", "1.0.0.3446");
    tests(path / "3460", "1.0.0.3460");
    tests(path / "3462", "1.0.0.3462");
    tests(path / "future", "future-data");
    refusal_tests(path);
    queue_out_and_save5_tests(path / "3999");
    std::printf("after events: %s (3446/3460/3462; eight typed sites, stack forwarding, results, faults, unsubscribe, gates)\n",
                failures ? "FAIL" : "PASS");
    return failures ? 1 : 0;
}
