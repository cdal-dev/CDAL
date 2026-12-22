// Real CDAL chains with fake native objects; no game process or files.
// SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0
#include "../src/combat_events.hpp"
#include "../src/loader.hpp"
#include <cdal/ids.h>
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <new>
#include <stdexcept>
#include <thread>
#if defined(_WIN32)
#include <windows.h>
#endif

static thread_local bool counting;
static thread_local unsigned allocations;
void* operator new(std::size_t size) {
    if (counting) ++allocations;
    if (auto* p = std::malloc(size ? size : 1)) return p;
    throw std::bad_alloc();
}
void operator delete(void* p) noexcept { std::free(p); }
void operator delete(void* p, std::size_t) noexcept { std::free(p); }
void* operator new[](std::size_t n) { return ::operator new(n); }
void operator delete[](void* p) noexcept { ::operator delete(p); }
void operator delete[](void* p, std::size_t) noexcept { ::operator delete(p); }
#if defined(_MSC_VER)
#define NOINLINE __declspec(noinline)
#else
#define NOINLINE __attribute__((noinline))
#endif
static std::atomic<unsigned> failures{};
#define CHECK(c) do { if (!(c)) { std::fprintf(stderr, "%d: %s\n", __LINE__, #c); ++failures; } } while (0)
using P = std::uintptr_t;
namespace {
struct Lock { P* vtable{}; std::mutex mutex; };
thread_local unsigned held;
std::atomic<unsigned> acquires{}, releases{}, native_calls{};
std::array<P, 7> forwarded{};
std::uint32_t missing{}, fail_support{};
unsigned requirements{};
bool exact = true, throw_native{}, change_dead = true, alternate_return{}, bad_return{};
std::int32_t result_code{}, alternate_code{};
std::atomic<bool> wait_native{}, entered{}, leave_native{};
const char* build_name = "1.0.0.3460";
std::size_t dead_offset = 0x293;
void* BSX_MSABI acquire(void* out, void* lock) {
    auto* l = static_cast<Lock*>(lock); l->mutex.lock();
    *static_cast<void**>(out) = lock; ++held; ++acquires; return out;
}
void BSX_MSABI release(void* lock, std::uint8_t mode) {
    CHECK(mode == 1 && held == 1); --held; ++releases;
    static_cast<Lock*>(lock)->mutex.unlock();
}
P vtable[5]{0, 0, 0, 0, P(release)};
struct Objects {
    Lock lock{vtable};
    std::array<unsigned char, 0x80> actor{};
    std::array<unsigned char, 0x400> component{};
    std::array<unsigned char, 0x40> result{};
    explicit Objects(std::uint32_t key = 0xABC12345) {
        const P owner = P(actor.data()), mutex = P(&lock);
        std::memcpy(component.data() + 8, &owner, 8);
        std::memcpy(actor.data() + 8, &mutex, 8);
        std::memcpy(actor.data() + 0x60, &key, 4);
        const std::uint32_t attacker = 0xFFFFFFFF, skill = 0xFEDCBA98;
        std::memcpy(result.data(), &attacker, 4); std::memcpy(result.data() + 0x20, &skill, 4);
    }
};
void native_entry() {
    CHECK(held == 0); ++native_calls;
    if (throw_native) throw std::runtime_error("native fixture exception");
    if (wait_native) { entered = true; while (!leave_native.load()) std::this_thread::yield(); }
}
NOINLINE void BSX_MSABI hit(void* object, const void* result) {
    native_entry(); forwarded = {P(object), P(result)};
}
void set_dead(void* object, bool dead) {
    P actor{}, lock{};
    std::memcpy(&actor, static_cast<unsigned char*>(object) + 8, 8);
    std::memcpy(&lock, reinterpret_cast<void*>(actor + 8), 8);
    std::lock_guard<std::mutex> guard(reinterpret_cast<Lock*>(lock)->mutex);
    if (change_dead) static_cast<unsigned char*>(object)[dead_offset] = dead ? 1 : 0;
}
NOINLINE std::int32_t* BSX_MSABI death(void* object, std::int32_t* out, std::uint32_t source,
    std::uint8_t reason, std::uint8_t a, std::uint64_t scalar, std::uint8_t b) {
    native_entry(); forwarded = {P(object), P(out), source, reason, a, P(scalar), b};
    set_dead(object, true); *out = result_code;
    return bad_return ? reinterpret_cast<std::int32_t*>(1) : alternate_return ? &alternate_code : out;
}
NOINLINE std::int32_t* BSX_MSABI revive(void* object, std::int32_t* out, std::uint64_t scalar) {
    native_entry(); forwarded = {P(object), P(out), P(scalar)};
    set_dead(object, false); *out = result_code; return out;
}
bsx::HitFn volatile call_hit = hit;
bsx::DeathFn volatile call_death = death;
bsx::ReviveFn volatile call_revive = revive;
P address(std::uint32_t id) {
    if (id == CDAL_ID_ClientAttackActorComponent_HandleTargetResult) return P(hit);
    if (id == CDAL_ID_ClientStatusActorComponent_HandleDeadNotification) return P(death);
    if (id == CDAL_ID_ClientStatusActorComponent_Revive) return P(revive);
    if (id == CDAL_ID_ReadLockScope_Acquire) return P(acquire);
    return 0;
}
cdal_result require(const std::uint32_t* ids, std::uint32_t count, char* error, std::size_t capacity) {
    ++requirements;
    for (std::uint32_t i = 0; i < count; ++i) if (ids[i] == missing) {
        std::snprintf(error, capacity, "missing ID %u", missing); return CDAL_E_UNRESOLVED;
    }
    return CDAL_OK;
}
cdal_result value(std::uint32_t id, std::uint64_t* out) {
    if (id == CDAL_ID_Actor_Key) *out = 0x60;
    else if (id == CDAL_ID_CommonStatusActorComponent_DeadFlag) *out = dead_offset;
    else return CDAL_E_UNKNOWN_ID;
    return CDAL_OK;
}
const char* build() { return build_name; }
int matched() { return exact; }
bool unchecked = false;
int supports(std::uint32_t id, int checked) { return exact && id != missing && !(checked && unchecked); }
std::string support(std::uint32_t event) { return fail_support == event ? "fixture boundary unavailable" : ""; }
bsx::EventIds ids{require, address, value, build, supports};
void ready(bsx_plugin& p) {
    p.name = "combat-fixture"; p.decided = true; p.state = BSX_PLUGIN_LOADED; p.ready = true; p.api_version = 3;
}
struct Seen {
    unsigned hits{}, deaths{}, revives{}, keys{};
    bsx_hit_event hit{}; bsx_death_event death{}; bsx_revive_event revive{};
    std::thread::id thread;
    const std::thread::id frame_thread = std::this_thread::get_id();
    std::uint64_t last_sequence{};
};
void observe(std::uint32_t event, const void* data, void* user) {
    auto& s = *static_cast<Seen*>(user); s.thread = std::this_thread::get_id(); CHECK(held == 0);
    std::uint64_t seq{};
    if (event == BSX_EVENT_HIT) { ++s.hits; s.hit = *static_cast<const bsx_hit_event*>(data); seq = s.hit.sequence; }
    if (event == BSX_EVENT_DEATH) { ++s.deaths; s.death = *static_cast<const bsx_death_event*>(data); seq = s.death.sequence; }
    if (event == BSX_EVENT_REVIVE) { ++s.revives; s.revive = *static_cast<const bsx_revive_event*>(data); seq = s.revive.sequence; }
    CHECK(seq > s.last_sequence); s.last_sequence = seq;
}
void throwing(std::uint32_t, const void*, void*) { throw std::runtime_error("plugin failure"); }
void frame(bsx::Loader& loader) { const bsx_frame_event e{sizeof e, 1}; loader.send(BSX_EVENT_FRAME, &e); }
bsx::Config config(const std::filesystem::path& path, bsx::CombatEvents*& events) {
    std::filesystem::create_directories(path);
    bsx::Config c; c.plugin_dir = path / "plugins"; c.log_path = path / "combat.log";
    c.enable_event = [&events](std::uint32_t e) {
        return e >= BSX_EVENT_HIT && e <= BSX_EVENT_REVIVE ? events->enable(e) : support(e);
    }; return c;
}
void exercise(const std::filesystem::path& path, const char* name) {
    build_name = name; dead_offset = std::strcmp(name, "1.0.0.2976") ? 0x293 : 0x273;
    bsx::CombatEvents* events{}; bsx::Loader loader(config(path, events)); loader.run();
    bsx::CombatEvents combat(loader, true, support, ids, matched); events = &combat;
    bsx_plugin plugin, faulty; ready(plugin); ready(faulty); Seen seen;
    for (auto e : {BSX_EVENT_HIT, BSX_EVENT_DEATH, BSX_EVENT_REVIVE}) CHECK(loader.subscribe(&plugin, e, observe, &seen) == BSX_OK);
    CHECK(loader.subscribe(&plugin, BSX_EVENT_KEY, [](std::uint32_t e, const void* data, void* user) {
        auto& s = *static_cast<Seen*>(user);
        const auto& key = *static_cast<const bsx_key_event*>(data);
        CHECK(e == BSX_EVENT_KEY && key.virtual_key == 0x74 && key.down && held == 0);
        CHECK(s.frame_thread == std::this_thread::get_id());
        ++s.keys;
    }, &seen) == BSX_OK);
    CHECK(loader.subscribe(&plugin, 999, observe, &seen) == BSX_E_UNKNOWN_EVENT);
    Objects objects; std::int32_t out{};
    std::thread worker([&] {
        allocations = 0; counting = true;
        call_hit(objects.component.data(), objects.result.data());
        CHECK(call_death(objects.component.data(), &out, 0xFFFFFFFF, 0xA1, 0xB2, UINT64_MAX, 0xC3) == &out);
        CHECK(forwarded[2] == 0xFFFFFFFF && forwarded[3] == 0xA1 && forwarded[4] == 0xB2 && forwarded[5] == UINT64_MAX && forwarded[6] == 0xC3);
        call_death(objects.component.data(), &out, 4, 1, 2, 3, 4); // already dead
        CHECK(call_revive(objects.component.data(), &out, UINT64_MAX) == &out);
        CHECK(forwarded[2] == UINT64_MAX);
        call_revive(objects.component.data(), &out, 42); // already not dead
        loader.key_observer().observe(0x100, 0x74, (0x3f << 16) | 1, BSX_KEY_MOD_CTRL);
        counting = false; CHECK(allocations == 0);
    }); worker.join();
    CHECK(seen.hits == 0 && seen.deaths == 0 && seen.revives == 0 && seen.keys == 0);
    objects.result.fill(0); // borrowed record expired; queued scalars retain their values
    frame(loader);
    CHECK(seen.hits == 1 && seen.deaths == 1 && seen.revives == 1 && seen.keys == 1);
    CHECK(seen.hit.attacker_key == 0xFFFFFFFF && seen.hit.target_key == 0xABC12345 && seen.hit.skill_key == 0xFEDCBA98);
    CHECK(seen.death.actor_key == seen.hit.target_key && seen.death.source_key == 0xFFFFFFFF);
    CHECK(seen.thread == std::this_thread::get_id());
#if defined(_WIN32)
    CHECK(seen.hit.producer_thread != GetCurrentThreadId());
#endif
    // Only death subscribed: the installed revive observer must still rearm it.
    CHECK(loader.unsubscribe(&plugin, BSX_EVENT_REVIVE, observe) == BSX_OK);
    call_death(objects.component.data(), &out, 0, 1, 2, 3, 4);
    call_revive(objects.component.data(), &out, 1);
    call_death(objects.component.data(), &out, 5, 1, 2, 3, 4);
    frame(loader); CHECK(seen.deaths == 3 && seen.revives == 1);
    // Failed return / unchanged dead byte / already-dead first sighting are not edges.
    Objects failed(9); result_code = 7;
    call_death(failed.component.data(), &out, 8, 1, 2, 3, 4); result_code = 0;
    call_death(failed.component.data(), &out, 8, 1, 2, 3, 4);
    Objects unchanged(10); change_dead = false;
    call_death(unchanged.component.data(), &out, 8, 1, 2, 3, 4); change_dead = true;
    frame(loader); CHECK(seen.deaths == 3);
    Objects alternative(11); alternate_return = true; alternate_code = -9;
    CHECK(call_death(alternative.component.data(), &out, 8, 1, 2, 3, 4) == &alternate_code);
    alternate_return = false; frame(loader); CHECK(seen.deaths == 3);
    Objects unreadable(12); bad_return = true;
    CHECK(call_death(unreadable.component.data(), &out, 8, 1, 2, 3, 4) == reinterpret_cast<std::int32_t*>(1));
    bad_return = false;
    call_hit(reinterpret_cast<void*>(1), objects.result.data()); // guarded failure still forwards
    const auto hits = seen.hits;
    throw_native = true;
    try { call_hit(objects.component.data(), objects.result.data()); CHECK(false); } catch (const std::runtime_error&) {}
    throw_native = false; frame(loader); CHECK(seen.hits == hits);
    // Each lifecycle boundary cancels pending and in-flight observations, not save replays.
    for (auto boundary : std::array<std::uint32_t, 3>{BSX_EVENT_SAVE_LOAD, BSX_EVENT_LOAD_REQUEST, BSX_EVENT_TITLE_SCREEN}) {
        call_hit(objects.component.data(), objects.result.data()); loader.send(boundary, nullptr); frame(loader);
        CHECK(seen.hits == hits);
    }
    call_hit(objects.component.data(), objects.result.data());
    bsx_save_load_event replay{sizeof replay, 1, 0, BSX_EVENT_FLAG_REPLAYED}; loader.send(BSX_EVENT_SAVE_LOAD, &replay);
    frame(loader); CHECK(seen.hits == hits + 1);
    wait_native = true; entered = false; leave_native = false;
    std::thread inflight([&] { call_hit(objects.component.data(), objects.result.data()); });
    while (!entered.load()) std::this_thread::yield();
    loader.send(BSX_EVENT_LOAD_REQUEST, nullptr); leave_native = true; inflight.join(); wait_native = false;
    frame(loader); CHECK(seen.hits == hits + 1);
    // Bounded storage and allocation-free overflow; losses are reported on FRAME.
    counting = true; allocations = 0;
    for (std::size_t i = 0; i < bsx::CombatEvents::capacity + 3; ++i) call_hit(objects.component.data(), objects.result.data());
    counting = false; CHECK(allocations == 0);
    frame(loader); CHECK(seen.hits == hits + 1 + bsx::CombatEvents::capacity);
    loader.flush_log(); std::ifstream log(path / "combat.log"); std::string text((std::istreambuf_iterator<char>(log)), {});
    CHECK(text.find("combat observations dropped") != std::string::npos);
    // More actors than the table remembers: the oldest are forgotten, new deaths still arrive.
    {
        const auto before = seen.deaths;
        constexpr std::uint32_t crowd = 1500;
        for (std::uint32_t i = 0; i < crowd; ++i) {
            Objects one(0x10000 + i);
            call_death(one.component.data(), &out, 1, 1, 2, 3, 4);
            if (i % 100 == 99) frame(loader);
        }
        frame(loader); CHECK(seen.deaths == before + crowd);
    }
    // The game function and its caller see LastError as if BSX were not there.
#if defined(_WIN32)
    SetLastError(1234); call_hit(objects.component.data(), objects.result.data()); CHECK(GetLastError() == 1234);
    frame(loader);
#endif
    // Callback fault recovery stays in Loader, with no native lock held.
    CHECK(loader.subscribe(&faulty, BSX_EVENT_HIT, throwing, nullptr) == BSX_OK);
    call_hit(objects.component.data(), objects.result.data()); frame(loader); CHECK(faulty.callbacks_off);
    const auto final_hits = seen.hits;
    call_hit(objects.component.data(), objects.result.data());
    CHECK(loader.unsubscribe(&plugin, BSX_EVENT_HIT, observe) == BSX_OK);
    frame(loader); CHECK(seen.hits == final_hits);
    CHECK(acquires == releases);
}
void gates(const std::filesystem::path& root) {
    for (int test = 0; test < 6; ++test) {
        const auto path = root / std::to_string(test);
        bsx::CombatEvents* events{}; bsx::Loader loader(config(path, events)); loader.run();
        bsx::CombatEvents combat(loader, test != 0, support, ids, matched); events = &combat;
        bsx_plugin plugin; ready(plugin); Seen seen; requirements = 0;
        exact = test != 1; build_name = test == 2 ? "1.0.0.9999" : "1.0.0.3460";
        unchecked = test == 2;
        missing = test == 3 ? CDAL_ID_Actor_Key : test == 5 ? CDAL_ID_ClientStatusActorComponent_Revive : 0;
        fail_support = test == 4 ? BSX_EVENT_FRAME : 0;
        CHECK(loader.subscribe(&plugin, BSX_EVENT_DEATH, observe, &seen) == BSX_E_UNAVAILABLE);
        if (test == 0) CHECK(requirements == 0 && combat.enable(BSX_EVENT_HIT).find("CombatEvents=0") != std::string::npos);
        if (test == 5) CHECK(loader.subscribe(&plugin, BSX_EVENT_HIT, observe, &seen) == BSX_OK);
        exact = true; unchecked = false; build_name = "1.0.0.3460"; missing = fail_support = 0;
    }
}
}
int main(int argc, char** argv) {
    if (argc != 2) return 1;
    const std::filesystem::path path = argv[1];
    for (auto build : {"1.0.0.2976", "1.0.0.3392", "1.0.0.3424", "1.0.0.3446", "1.0.0.3460", "1.0.0.3462"}) exercise(path / build, build);
    exercise(path / "future", "future-data");
    gates(path / "gates");
    std::printf("combat events: %s (five fake layouts; forwarding, scopes, transitions, queue, FRAME, lifecycle, gates)\n", failures ? "FAIL" : "PASS");
    return failures ? 1 : 0;
}
