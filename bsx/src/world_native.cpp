// SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0
#include "world_native.hpp"
#include "loader.hpp"
#include "world.hpp"

#if defined(_WIN32) && defined(CDAL_HAS_HOOKS)
#include "actor_snapshot.hpp"

#include <cdal/hooks.hpp>

namespace bsx {
namespace {
namespace game = actor_snapshot;

struct NativeWorld {
    game::Layout layout;
    game::Capture capture;
    cdal::hooks::MidHook* list_hook = nullptr;  // process lifetime, like every BSX hook
};
NativeWorld g_world;

void report_feature(bool on, const std::string& reason, const std::vector<std::uint32_t>& ids) noexcept {
    // Through GetProcAddress: a cdal.dll from before feature reports has no such export.
    using Report = cdal_result (*)(const cdal_feature_report*);
    const HMODULE module = ::GetModuleHandleW(L"cdal.dll");
    const auto report = module ? reinterpret_cast<Report>(
        reinterpret_cast<void (*)()>(::GetProcAddress(module, "cdal_report_feature"))) : nullptr;
    if (!report) return;
    cdal_feature_report r{};
    r.struct_size = sizeof r;
    r.owner = "BSX";
    r.feature = "World reads";
    r.state = on ? CDAL_FEATURE_ON : CDAL_FEATURE_OFF;
    r.reason = on ? nullptr : reason.c_str();
    r.ids = ids.data();
    r.id_count = static_cast<std::uint32_t>(ids.size());
    (void)report(&r);
}

// The game holds the actor manager's read lock here and is about to walk the list. RDI is the manager.
void actor_list_read(cdal_context& ctx) {
    auto& c = g_world.capture;
    if (c.capture_busy.test_and_set(std::memory_order_acquire)) return;
    game::capture_actors(g_world.layout, c, static_cast<std::uintptr_t>(ctx.rdi),
                         [](std::uintptr_t, game::CapturedFocusedPlayer&) noexcept {});
    c.capture_busy.clear(std::memory_order_release);
}

std::string install() {
    std::vector<std::uint32_t> ids;
    std::string error;
    if (game::resolve_layout(g_world.layout, ids, error)) {
        auto hook = cdal::hooks::MidHook::create(cdal::ids::ClientActorManager::ActorListRead, actor_list_read,
                                                 {"BSX.World", 0}, &error);
        if (hook) {
            g_world.list_hook = new cdal::hooks::MidHook(std::move(hook));
            report_feature(true, {}, ids);
            return {};
        }
    }
    if (error.empty()) error = "the actor list hook could not be placed";
    report_feature(false, error, ids);
    return error;
}

// A private copy of the last list, refused when it is old or belongs to a world that is gone.
bool copy_latest(game::CaptureBuffer& out, std::string& error) {
    auto& c = g_world.capture;
    ::AcquireSRWLockShared(&c.lock);
    out = c.latest;
    ::ReleaseSRWLockShared(&c.lock);
    if (!out.sequence || !out.manager) {
        error = "actor snapshot not captured yet";
        return false;
    }
    if (::GetTickCount64() - out.tick_ms > game::stale_snapshot_ms ||
        !game::live_manager_matches(g_world.layout, out.manager)) {
        error = "actor snapshot is stale";
        return false;
    }
    return true;
}

bsx_world_actor_v1 public_actor(const game::CapturedActor& in) noexcept {
    bsx_world_actor_v1 out{};
    out.struct_size = sizeof out;
    out.key = in.key;
    out.actor = in.address;
    out.controlled = in.controlled;
    out.kind = in.kind == 1 ? BSX_WORLD_ACTOR_NORMAL : in.kind == 2 ? BSX_WORLD_ACTOR_CHILD : BSX_WORLD_ACTOR_OTHER;
    out.has_dead = in.has_dead;
    out.dead = in.dead;
    out.has_position = in.has_position;
    out.has_yaw = in.has_yaw;
    out.has_character_row = in.has_char_row;
    out.has_faction = in.has_faction;
    out.character_row = in.char_row;
    out.faction = in.faction;
    std::copy(std::begin(in.position), std::end(in.position), out.position);
    out.yaw_deg = in.yaw_deg;
    return out;
}

bool snapshot(std::uint32_t max_actors, bool environment, WorldView& out, std::string& error) {
    game::CaptureBuffer list;
    if (!copy_latest(list, error)) return false;
    out.sequence = list.sequence;
    out.controlled = list.controlled;
    out.controlled_key = list.controlled_key;
    out.total_count = list.total_count;
    const std::uint32_t count = (std::min)(list.copied_count, (std::min)(max_actors, game::max_captured_actors));
    out.actors.reserve(count);
    for (std::uint32_t i = 0; i < count; ++i) out.actors.push_back(public_actor(list.actors[i]));
    if (!environment) return true;
    if (list.controlled_key) {
        std::uint64_t handle = 0;
        if (game::seh_probe_cutscene(g_world.layout, list.manager, list.controlled_key, handle)) {
            out.has_cutscene = true;
            out.in_cutscene = (handle & 0x1FFFFFFFull) != 0;
        }
        game::seh_probe_controlled_env(g_world.layout, list.manager, list.controlled_key, list.controlled, out);
    }
    game::seh_read_weather_ctrl(g_world.layout, out);
    return true;
}

struct StatRead {
    std::uint32_t stat_id = 0;
    std::int64_t current = 0, stored = 0, base_max = 0, override_max = 0, max = 0;
    std::uint16_t remainder = 0;
};

bool read_stat(std::uintptr_t actor, std::uint32_t stat_id, bsx_world_stat_v1& out, std::string& error) {
    game::CaptureBuffer list;
    if (!copy_latest(list, error)) return false;
    const auto end = list.actors + list.copied_count;
    const auto found = std::find_if(list.actors, end, [&](const auto& a) { return a.address == actor; });
    if (found == end || !found->key) {
        error = "actor is not in the current snapshot";
        return false;
    }
    switch (game::seh_check_stat_cached(g_world.layout, stat_id)) {
    case 0: break;
    case 1: error = "row outside definition capacity"; return false;
    case 2: error = "definition row not loaded"; return false;
    default: error = "unreadable stat definition row"; return false;
    }
    StatRead stat;
    switch (game::seh_read_stat(g_world.layout, list.manager, found->key, actor,
                                static_cast<std::uint16_t>(stat_id), stat)) {
    case game::StatErr::Ok: break;
    case game::StatErr::ScopeUnavailable: error = "actor scope unavailable"; return false;
    case game::StatErr::LockBusy: error = "actor read lock busy"; return false;
    case game::StatErr::NoStatus: error = "actor has no status component"; return false;
    case game::StatErr::NoEntry: error = "stat entry not present"; return false;
    case game::StatErr::Fault: error = "fault while reading stat entry"; return false;
    }
    out.stat_id = stat.stat_id;
    out.current = stat.current;
    out.stored = stat.stored;
    out.base_max = stat.base_max;
    out.override_max = stat.override_max;
    out.max = stat.max;
    out.remainder = stat.remainder;
    return true;
}

}  // namespace

void attach_native_world(Loader& loader, bool enabled, bool world_ready_events,
                         std::function<std::string()> build_gate) {
    WorldBackend backend;
    backend.enabled = enabled;
    backend.world_ready_events = world_ready_events;
    backend.build_gate = std::move(build_gate);
    backend.install = install;
    backend.snapshot = snapshot;
    backend.read_stat = read_stat;
    loader.set_world_backend(std::move(backend));
}

}  // namespace bsx
#else
namespace bsx {
void attach_native_world(Loader&, bool, bool, std::function<std::string()>) {}
}  // namespace bsx
#endif
