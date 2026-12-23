// SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0
#include "world_native.hpp"
#include "loader.hpp"
#include "world.hpp"

#if defined(_WIN32) && defined(CDAL_HAS_HOOKS)
#include "actor_snapshot.hpp"
#include "camera.hpp"
#include "physics_ray.hpp"
#include "ui_controls.hpp"

#include <cdal/hooks.hpp>

namespace bsx {
namespace {
namespace game = actor_snapshot;

struct NativeWorld {
    game::Layout layout;
    game::Capture capture;
    cdal::hooks::MidHook* list_hook = nullptr;  // process lifetime, like every BSX hook

    bool ray_resolved = false;  // game thread only
    physics_ray::Addresses ray;

    UiWatch* ui = nullptr;
    ui_controls::ScreenLayout screens;
    ui_controls::FindByNameFn find_by_name = nullptr;
    std::uintptr_t hidden_class = 0;  // where the game keeps the number of its class for a hidden view
    std::uint64_t hud_checked_at = 0;
    cdal::hooks::MidHook* ui_hook = nullptr;
};
NativeWorld g_world;

// How often the HUD views are looked up by name. The rest of the UI state is read every time the game asks for it.
constexpr std::uint64_t kHudCheckMs = 100;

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

bool raycast(const float start[3], const float end[3], std::uint32_t layer, bsx_world_ray_hit_v1& out,
             std::string& error) {
    if (!g_world.ray_resolved) {
        g_world.ray = physics_ray::resolve();
        g_world.ray_resolved = true;
    }
    if (!g_world.ray.ready()) {
        error = "the physics query has no address on this game build";
        return false;
    }
    physics_ray::Hit hit;
    const auto result = physics_ray::cast(g_world.ray, start, end, layer ? layer : physics_ray::kDefaultLayer, hit);
    if (result != physics_ray::Result::Ok) {
        error = physics_ray::reason(result);
        return false;
    }
    out.hit = hit.hit;
    if (!hit.hit) return true;
    std::copy(std::begin(hit.position), std::end(hit.position), out.position);
    std::copy(std::begin(hit.normal), std::end(hit.normal), out.normal);
    out.distance = hit.distance;
    out.fraction = hit.fraction;
    return true;
}

bool read_cutscene(bool& in_cutscene) {
    auto& c = g_world.capture;
    ::AcquireSRWLockShared(&c.lock);
    const std::uintptr_t manager = c.latest.sequence ? c.latest.manager : 0;
    const std::uint32_t key = c.latest.controlled_key;
    const std::uint64_t tick = c.latest.tick_ms;
    ::ReleaseSRWLockShared(&c.lock);
    if (!manager || !key || ::GetTickCount64() - tick > game::stale_snapshot_ms ||
        !game::live_manager_matches(g_world.layout, manager))
        return false;
    std::uint64_t handle = 0;
    if (!game::seh_probe_cutscene(g_world.layout, manager, key, handle)) return false;
    in_cutscene = (handle & 0x1FFFFFFFull) != 0;
    return true;
}

// The minimap and the health bar carry the game's hidden class. The game puts it there itself
// to hide a view, and so does BSX.Lua when a script hides the HUD. Behind the map or a menu they do not both have it. Unknown until the game has made both views.
bool read_hud_hidden(void* manager, bool& hidden) noexcept {
    std::uint32_t class_id = 0;
    if (!g_world.find_by_name || !ui_controls::seh_read_u32(g_world.hidden_class, class_id) || !class_id) return false;
    hidden = true;
    for (const char* name : {"MinimapView", "StatusGaugeView"}) {
        void* view = nullptr;
        void* holder = nullptr;
        bool has = false;
        if (!ui_controls::seh_call_find(g_world.find_by_name, manager, name, view) || !view ||
            !ui_controls::seh_read_style_holder(view, holder) || !ui_controls::seh_has_class(holder, class_id, has))
            return false;
        hidden = hidden && has;
    }
    return true;
}

// The game is about to ask its open screens how fast time should run. RCX is the UI control manager.
void menu_time_scale_read(cdal_context& ctx) {
    auto& ui = *g_world.ui;
    ui_controls::Screens screens;
    if (!ui_controls::seh_sample_screens(static_cast<std::uintptr_t>(ctx.rcx), g_world.screens, screens)) return;
    ui.menu_open.store(screens.menu_open, std::memory_order_relaxed);
    ui.world_map_open.store(screens.world_map_open, std::memory_order_relaxed);
    ui.main_menu_open.store(screens.main_menu_open, std::memory_order_relaxed);
    ui.menu_time_scale.store(screens.menu_time_scale, std::memory_order_relaxed);
    ui.active_control_count.store(screens.active_control_count, std::memory_order_relaxed);
    ui.seen.store(true, std::memory_order_release);

    const std::uint64_t now = ::GetTickCount64();
    if (now - g_world.hud_checked_at < kHudCheckMs) return;
    g_world.hud_checked_at = now;
    bool hidden = false;
    const bool known = read_hud_hidden(reinterpret_cast<void*>(ctx.rcx), hidden);
    ui.hud_hidden.store(hidden, std::memory_order_relaxed);
    ui.hud_known.store(known, std::memory_order_release);
}

std::string install_ui(UiWatch& watch) {
    namespace ids = cdal::ids;
    const auto address = [](std::uint32_t id) -> std::uintptr_t {
        return cdal_build_supports(id, 0) ? cdal_address(id) : 0;
    };
    const auto offset = [](std::uint32_t id, std::uintptr_t& out) {
        std::uint64_t value = 0;
        if (!cdal_build_supports(id, 0) || cdal_value(id, &value) != CDAL_OK || value > 0x2000u) return false;
        out = static_cast<std::uintptr_t>(value);
        return true;
    };
    auto& at = g_world.screens;
    const auto time_scale = address(ids::UiControlManager::GetMenuTimeScale);
    if (!time_scale || !offset(ids::UiControl::DescriptorLink, at.off_desc_link) ||
        !offset(ids::UiControlDescriptor::RequestedTimeScale, at.off_req_scale))
        return "the game's UI has no address on this game build";
    std::string why;
    const auto code = cdal::hooks::read_original(time_scale, 176, nullptr, &why);
    if (code.size() < 120) return why.empty() ? "the code of UiControlManager::GetMenuTimeScale can't be read" : why;
    if (!ui_controls::parse_descriptor_offsets(code, at))
        return "UiControlManager::GetMenuTimeScale has another shape on this game build";
    at.vt_world_map = address(ids::pa::uiCommonScript::UIGamePlayControlRootWorldMap::vftable);
    at.vt_main_menu = address(ids::pa::uiCommonScript::UIGamePlayControl_Root_MainMenu::vftable);
    g_world.find_by_name = reinterpret_cast<ui_controls::FindByNameFn>(address(ids::UiControlManager::FindByName));
    g_world.hidden_class = address(ids::pa::IndexedStringA::Global_CppNone);
    g_world.ui = &watch;
    auto hook = cdal::hooks::MidHook::create(ids::UiControlManager::GetMenuTimeScale, menu_time_scale_read,
                                             {"BSX.World", 0}, &why);
    if (!hook) return why.empty() ? "the UI hook could not be placed" : why;
    g_world.ui_hook = new cdal::hooks::MidHook(std::move(hook));
    return {};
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
    backend.raycast = raycast;
    backend.cutscene = read_cutscene;
    backend.install_ui = install_ui;
    backend.watch_camera = [&loader] { if (auto* camera = loader.camera()) camera->note_service_queried(); };
    backend.photo_mode = [&loader](bool& photo) {
        const auto* camera = loader.camera();
        return camera && camera->photo_mode(photo);
    };
    loader.set_world_backend(std::move(backend));
}

}  // namespace bsx
#else
namespace bsx {
void attach_native_world(Loader&, bool, bool, std::function<std::string()>) {}
}  // namespace bsx
#endif
