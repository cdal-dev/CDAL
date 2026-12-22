// Opt-in stat observations through the real notify thunk and dispatcher; no game files.
// SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0
#include "../src/game_events.hpp"
#include "../src/loader.hpp"
#include <cdal/ids.h>
#include <array>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iterator>
#include <new>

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
using P = std::uintptr_t;
static_assert(BSX_API_VERSION >= 3 && BSX_EVENT_BATTLE_STATE == 15 && BSX_EVENT_STAT_CHANGE == 16);
static_assert(sizeof(bsx_stat_change_event) == 48 && offsetof(bsx_stat_change_event, delta) == 24);

namespace {
constexpr uint32_t stat_ids[]{CDAL_ID_StatusComponent_ApplyStatDelta,
    CDAL_ID_pa_ClientChildOnlyInGameActor_vftable, CDAL_ID_pa_ClientUserActor_vftable,
    CDAL_ID_pa_ServerUserActor_vftable, CDAL_ID_pa_ServerChildOnlyInGameActor_vftable};
constexpr uint32_t player_ids[]{CDAL_ID_WorldSystem_sInstance, CDAL_ID_WorldSystem_ActorManager,
    CDAL_ID_ClientActorManager_ControlledActor, CDAL_ID_Actor_Components,
    CDAL_ID_ActorComponents_Status, CDAL_ID_CommonStatusActorComponent_StatContainer};
constexpr P offsets[]{0, 16, 24, 32, 40, 48}; // deliberately different from the game's values
std::array<P, 11> forwarded{};
std::array<std::array<P, 1>, 4> vtables{};
unsigned native_calls, calls, requires, installs;
uint32_t missing_id, bad_address, bad_value;
bool hook_fails;
P world_global;
void* thunk;
bsx_stat_change_event seen{};
uint64_t* result_pointer;

// 64-bit sentinel words in all stack slots detect truncation or lost arguments;
// the native flags themselves consume only the low byte of slots 6 through 10.
P BSX_MSABI native(void* container, P stat, P time, P delta, void* source,
                   P f6, P f7, P f8, P f9, P f10, uint64_t* result) {
    ++native_calls;
    forwarded = {reinterpret_cast<P>(container), stat, time, delta, reinterpret_cast<P>(source),
                 f6, f7, f8, f9, f10, reinterpret_cast<P>(result)};
    *result = 0xfedcba9876543210ULL;
    return 0x123456789abcdef0ULL;
}
const char* build() { return "stat-fixture"; }
cdal_result require_ids(const uint32_t* ids, uint32_t count, char* error, size_t size) {
    ++requires;
    CHECK((count == std::size(stat_ids) && std::memcmp(ids, stat_ids, sizeof stat_ids) == 0) ||
          (count == std::size(player_ids) && std::memcmp(ids, player_ids, sizeof player_ids) == 0));
    for (uint32_t i = 0; i < count; ++i) if (ids[i] == missing_id) {
        std::snprintf(error, size, "missing ID %u", missing_id); return CDAL_E_UNRESOLVED;
    }
    return CDAL_OK;
}
P address(uint32_t id) {
    if (id == bad_address) return 1;
    if (id == stat_ids[0]) return reinterpret_cast<P>(&native);
    if (id == player_ids[0]) return reinterpret_cast<P>(&world_global);
    for (size_t i = 1; i < std::size(stat_ids); ++i)
        if (id == stat_ids[i]) return reinterpret_cast<P>(vtables[i - 1].data());
    return 0;
}
cdal_result value(uint32_t id, uint64_t* out) {
    if (id == bad_value) return CDAL_E_UNRESOLVED;
    for (size_t i = 1; i < std::size(player_ids); ++i) if (id == player_ids[i]) {
        *out = offsets[i]; return CDAL_OK;
    }
    return CDAL_E_UNKNOWN_ID;
}
std::string install(uint32_t id, void* detour, void** original) {
    ++installs; CHECK(id == stat_ids[0]);
    if (hook_fails) return "stat hook conflict";
    thunk = detour; *original = reinterpret_cast<void*>(&native); return {};
}
void observe(uint32_t event, const void* payload, void*) {
    CHECK(event == BSX_EVENT_STAT_CHANGE && *result_pointer == 7); // before native write
    ++calls; seen = *static_cast<const bsx_stat_change_event*>(payload);
}
bsx::EventIds ids{require_ids, address, value, build};

struct Fixture {
    bsx::GameEvents* events{};
    bsx::Loader loader;
    bsx::GameEvents adapter;
    bsx_plugin plugin;
    Fixture(const std::filesystem::path& path, bool enabled = false, bool player = false)
        : loader(config(path)), adapter(loader, install, ids, {enabled, player}) {
        events = &adapter; loader.run();
        plugin.name = "stat-fixture"; plugin.decided = true; plugin.ready = true; plugin.state = BSX_PLUGIN_LOADED;
    }
    bsx::Config config(const std::filesystem::path& path) {
        std::filesystem::create_directories(path);
        bsx::Config c; c.plugin_dir = path / "none"; c.log_path = path / "stat.log";
        c.enable_event = [this](uint32_t event) { return events->enable(event); }; return c;
    }
    bsx_result subscribe() { return loader.subscribe(&plugin, BSX_EVENT_STAT_CHANGE, observe, nullptr); }
};
void invoke(void* container, void* source, int64_t delta = -123456789012345LL) {
    uint64_t result = 7, bits{}; result_pointer = &result;
    std::memcpy(&bits, &delta, sizeof bits);
    const P stat = 0xa1b2c3d4e5f61234ULL, time = 0x3141592653589793ULL;
    const std::array<P, 5> flags{0x123456789abcdef1ULL, 0x23456789abcdef12ULL,
        0x3456789abcdef123ULL, 0x456789abcdef1234ULL, 0x56789abcdef12345ULL};
    const auto before = native_calls;
    const auto result_value = reinterpret_cast<decltype(&native)>(thunk)(
        container, stat, time, bits, source, flags[0], flags[1], flags[2], flags[3], flags[4], &result);
    CHECK(native_calls == before + 1 && result_value == 0x123456789abcdef0ULL && result == 0xfedcba9876543210ULL);
    CHECK((forwarded == std::array<P, 11>{reinterpret_cast<P>(container), stat, time, bits,
        reinterpret_cast<P>(source), flags[0], flags[1], flags[2], flags[3], flags[4], reinterpret_cast<P>(&result)}));
}
void run(const std::filesystem::path& scratch) {
    for (auto& table : vtables) table[0] = reinterpret_cast<P>(&native);
    {
        requires = installs = 0; Fixture f(scratch / "off");
        CHECK(f.subscribe() == BSX_E_UNAVAILABLE && f.subscribe() == BSX_E_UNAVAILABLE);
        CHECK(requires == 0 && installs == 0);
        f.loader.flush_log(); std::ifstream file(scratch / "off/stat.log");
        std::string log{std::istreambuf_iterator<char>(file), {}};
        CHECK(log.find("switched off in bsx.ini ([BSX] StatChange=0)") != std::string::npos);
    }
    {
        requires = installs = calls = 0; Fixture f(scratch / "on", true);
        CHECK(f.subscribe() == BSX_OK && requires == 1 && installs == 1);
        P container = 0; std::array<P, 15> source{};
        for (auto& table : vtables) {
            source[0] = reinterpret_cast<P>(table.data());
            invoke(&container, source.data());
            CHECK(seen.struct_size == sizeof seen && seen.stat_id == 0x1234 && seen.delta == -123456789012345LL);
            CHECK(seen.stat_container == &container && seen.source_raw == source.data() &&
                  seen.source_actor == source.data() && seen.source_kind == BSX_STAT_SOURCE_ACTOR);
        }
        invoke(&container, nullptr, 0); // before-call observation includes native no-op requests
        CHECK(seen.delta == 0 && seen.source_kind == BSX_STAT_SOURCE_NULL && !seen.source_actor && !seen.source_raw);
        invoke(&container, reinterpret_cast<void*>(1), INT64_MIN);
        CHECK(seen.delta == INT64_MIN && seen.source_raw == reinterpret_cast<void*>(1) &&
              seen.source_kind == BSX_STAT_SOURCE_UNKNOWN && !seen.source_actor);
        source[0] = 0; source[13] = reinterpret_cast<P>(vtables[0].data()); // fake +0x68 bait
        invoke(&container, source.data(), INT64_MAX);
        CHECK(seen.delta == INT64_MAX && seen.source_kind == BSX_STAT_SOURCE_UNKNOWN && !seen.source_actor);
        allocations = 0; count_allocations = true;
        for (int i = 0; i < 10000; ++i) invoke(&container, source.data());
        count_allocations = false; CHECK(allocations == 0 && calls == 10007);
        CHECK(f.loader.unsubscribe(&f.plugin, BSX_EVENT_STAT_CHANGE, observe) == BSX_OK);
        invoke(&container, nullptr); CHECK(calls == 10007);
        CHECK(f.subscribe() == BSX_OK && installs == 1);
        invoke(&container, nullptr); CHECK(calls == 10008);
    }
    for (auto id : stat_ids) {
        requires = installs = 0; missing_id = id; Fixture f(scratch / "missing", true);
        CHECK(f.subscribe() == BSX_E_UNAVAILABLE && f.subscribe() == BSX_E_UNAVAILABLE);
        CHECK(requires == 1 && installs == 0 && f.loader.event_enabled(BSX_EVENT_FRAME));
    }
    missing_id = 0;
    for (auto id : stat_ids) {
        bad_address = id; installs = 0; Fixture f(scratch / "address", true);
        CHECK(f.subscribe() == BSX_E_UNAVAILABLE && installs == 0);
    }
    bad_address = 0;
    { hook_fails = true; Fixture f(scratch / "hook", true); CHECK(f.subscribe() == BSX_E_UNAVAILABLE); }
    hook_fails = false;
    for (auto id : player_ids) {
        missing_id = id; installs = 0; Fixture f(scratch / "player-missing", true, true);
        CHECK(f.subscribe() == BSX_E_UNAVAILABLE && installs == 0);
    }
    missing_id = 0;
    for (size_t i = 1; i < std::size(player_ids); ++i) {
        bad_value = player_ids[i]; installs = 0; Fixture f(scratch / "player-value", true, true);
        CHECK(f.subscribe() == BSX_E_UNAVAILABLE && installs == 0);
    }
    bad_value = 0;
    {
        Fixture f(scratch / "player", true, true); CHECK(f.subscribe() == BSX_OK);
        std::array<P, 8> world{}, manager{}, actor{}, components{}, status{};
        P container{}, other{};
        world_global = reinterpret_cast<P>(world.data());
        world[offsets[1]/8] = reinterpret_cast<P>(manager.data());
        manager[offsets[2]/8] = reinterpret_cast<P>(actor.data());
        actor[offsets[3]/8] = reinterpret_cast<P>(components.data());
        components[offsets[4]/8] = reinterpret_cast<P>(status.data());
        status[offsets[5]/8] = reinterpret_cast<P>(&container);
        const auto before = calls;
        invoke(&other, nullptr); CHECK(calls == before);
        invoke(&container, nullptr); CHECK(calls == before + 1);
        for (auto* link : {&world_global, &world[offsets[1]/8], &manager[offsets[2]/8], &actor[offsets[3]/8],
                           &components[offsets[4]/8], &status[offsets[5]/8]}) {
            const auto saved = *link;
            for (P bad : {P(0), P(1), UINTPTR_MAX}) {
                *link = bad; invoke(&container, nullptr); CHECK(calls == before + 1);
            }
            *link = saved;
        }
        allocations = 0; count_allocations = true;
        for (int i = 0; i < 1000; ++i) invoke(&container, nullptr);
        count_allocations = false; CHECK(allocations == 0 && calls == before + 1001);
    }
}
}
int main(int argc, char** argv) {
    if (argc != 2) return 2;
    run(argv[1]);
    if (!failures) std::puts("STAT_CHANGE passed: opt-in gate, eleven arguments/return/output preserved, before-call payload, four actor vtables, unknown/null, player filter, missing IDs/hooks and zero-allocation hot path");
    return failures ? 1 : 0;
}
