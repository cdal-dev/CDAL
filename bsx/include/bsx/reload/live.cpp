// SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0
// Optional resident bridge. No service, UI handle or registration belongs to a companion.
#include <bsx/reload_live.h>
#include <bsx/world.h>
#include "dispatch.hpp"
#include <cmath>
#include <cstdio>
#include <cstring>

namespace {
const bsx_interface* api = nullptr;
char owner[BSX_OVERLAY_UI_MAX_TEXT]{};
uint32_t allowed = 0, requested = 0, subscribed = 0, unavailable = 0;
uint64_t last_generation = 0;

// Only FRAME-delivered events are eligible. Overlay actions are deferred to
// FRAME too. Do not extend this list to arbitrary caller-thread events.
struct Source { uint32_t mask, event; };
constexpr Source sources[] = {
    {BSX_LIVE_HIT, BSX_EVENT_HIT}, {BSX_LIVE_DEATH, BSX_EVENT_DEATH},
    {BSX_LIVE_REVIVE, BSX_EVENT_REVIVE}, {BSX_LIVE_KEY, BSX_EVENT_KEY},
    {BSX_LIVE_WORLD_READY, BSX_EVENT_WORLD_READY}, {BSX_LIVE_SAVE_LOADED, BSX_EVENT_SAVE_LOADED},
    {BSX_LIVE_EQUIP, BSX_EVENT_EQUIP_APPLIED}, {BSX_LIVE_UNEQUIP, BSX_EVENT_UNEQUIP_APPLIED}
};
constexpr uint32_t event_mask() {
    uint32_t mask = 0;
    for (auto s : sources) mask |= s.mask;
    return mask;
}
bsx_live_inbox pending{};
void push(const bsx_live_event& event) {
    if (pending.count < BSX_LIVE_CAPACITY) pending.events[pending.count++] = event;
    else if (pending.dropped != UINT32_MAX) ++pending.dropped;
}

template<class T>
bool read(const void* data, T& out) {
    if (!data || static_cast<const T*>(data)->struct_size < sizeof(T)) return false;
    out = *static_cast<const T*>(data);
    out.struct_size = sizeof(T);
    return true;
}

void receive(uint32_t type, const void* data, void*) {
    // A provider can fail an unsubscribe. Stop forwarding immediately
    // and keep its registration so an off/on change cannot duplicate it.
    for (auto s : sources) if (s.event == type && !(requested & s.mask)) return;
    bsx_live_event event{};
    event.type = type;
    switch (type) {
    case BSX_EVENT_HIT:    if (!read(data, event.data.hit)) return; break;
    case BSX_EVENT_DEATH:  if (!read(data, event.data.death)) return; break;
    case BSX_EVENT_REVIVE: if (!read(data, event.data.revive)) return; break;
    case BSX_EVENT_KEY:    if (!read(data, event.data.key)) return; break;
    case BSX_EVENT_WORLD_READY: {
        const auto* e = static_cast<const bsx_world_ready_event*>(data);
        if (!e || e->struct_size < sizeof(*e)) return;
        event.data.world = {e->generation, e->requested_stage, e->follows_save};
        break;
    }
    case BSX_EVENT_SAVE_LOADED: {
        const auto* e = static_cast<const bsx_save_loaded_event*>(data);
        if (!e || e->struct_size < sizeof(*e)) return;
        event.data.save = {e->generation, e->key, e->argument};
        break;
    }
    case BSX_EVENT_EQUIP_APPLIED:
    case BSX_EVENT_UNEQUIP_APPLIED: {
        const auto* e = static_cast<const bsx_equipment_applied_event*>(data);
        constexpr auto prefix = offsetof(bsx_equipment_applied_event, player_flags);
        if (!e || e->struct_size < prefix) return;
        const auto flags = e->struct_size >= prefix + sizeof(e->player_flags) ? e->player_flags : 0u;
        event.data.equipment = {e->generation, e->count, e->cause, flags, e->tag, e->row};
        break;
    }
    default: return;
    }
    push(event);
}

void reconcile(uint32_t wanted, uint64_t generation) {
    if (generation == last_generation && wanted == requested) return;
    requested = wanted;
    if (generation != last_generation) unavailable = 0;
    last_generation = generation;
    unavailable &= wanted;
    for (auto s : sources) {
        const bool on = (wanted & s.mask) != 0;
        if (on == ((subscribed & s.mask) != 0) || (unavailable & s.mask)) continue;
        const auto result = on ? api->subscribe(api->self, s.event, receive, nullptr)
                               : api->unsubscribe(api->self, s.event, receive);
        if (result == BSX_OK || (!on && result == BSX_E_NOT_FOUND)) {
            if (on) subscribed |= s.mask;
            else subscribed &= ~s.mask;
        } else if (on) {
            unavailable |= s.mask; // retry on a new build or an off/on change
        }
        char line[128];
        std::snprintf(line, sizeof(line), "reload event %u %s, result %d", s.event,
                      on ? "subscribe" : "unsubscribe", static_cast<int>(result));
        api->log(api->self, result == BSX_OK ? BSX_LOG_INFO : BSX_LOG_WARN, line);
    }
}

bool valid(const bsx_live_panel& p) {
    if (!std::memchr(p.title, 0, sizeof(p.title)) || (p.count && !p.title[0]) ||
        p.count > BSX_OVERLAY_UI_MAX_WIDGETS) return false;
    for (uint32_t i = 0; i < p.count; ++i) {
        const auto& w = p.widgets[i];
        if (!std::memchr(w.text, 0, sizeof(w.text)) || !std::isfinite(w.value) ||
            !std::isfinite(w.low) || !std::isfinite(w.high)) return false;
        switch (w.kind) {
        case 0: // host status
        case BSX_OVERLAY_UI_TEXT:
        case BSX_OVERLAY_UI_PROGRESS:
            if (w.id) return false;
            break;
        case BSX_OVERLAY_UI_SLIDER:
        case BSX_OVERLAY_UI_CHECKBOX:
        case BSX_OVERLAY_UI_BUTTON:
            if (!w.id || !w.text[0]) return false;
            if (w.kind != BSX_OVERLAY_UI_BUTTON && w.id == BSX_LIVE_SWAP) return false;
            if (w.kind == BSX_OVERLAY_UI_SLIDER && w.low >= w.high) return false;
            for (uint32_t j = 0; j < i; ++j) if (p.widgets[j].id == w.id) return false;
            break;
        default: return false;
        }
    }
    return true;
}

// The overlay assigns fresh widget handles after clear_panel. Match both
// handles and the kind so a queued action cannot target a replacement widget.
const bsx_overlay_ui_service_v1* ui = nullptr;
bsx_live_panel visible{};
uint64_t panel = 0, handles[BSX_OVERLAY_UI_MAX_WIDGETS]{}, drawn_generation = 0;
bool refresh_values = false;
uint32_t player_key = 0, drawn_player_key = 0;

void action(uint64_t pid, uint64_t wid, uint32_t kind, uint8_t checked, float value,
            int32_t, const char*, void*) {
    if (!pid || panel != pid || !wid) return;
    for (uint32_t i = 0; i < visible.count; ++i) {
        const auto& w = visible.widgets[i];
        if (handles[i] != wid || kind != w.kind) continue;
        if (w.id == BSX_LIVE_SWAP) return bsx_reload_request();
        bsx_live_event event{};
        event.type = BSX_LIVE_ACTION;
        event.data.action.id = w.id;
        event.data.action.kind = kind;
        event.data.action.value = kind == BSX_OVERLAY_UI_CHECKBOX ? float(checked != 0) :
                                  kind == BSX_OVERLAY_UI_SLIDER ? value : 1.f;
        refresh_values = true;
        if (std::isfinite(event.data.action.value)) push(event);
        return;
    }
}

bool matching(const bsx_live_panel& p) {
    if (visible.count != p.count) return false;
    for (uint32_t i = 0; i < p.count; ++i) {
        const auto& a = visible.widgets[i];
        const auto& b = p.widgets[i];
        if (a.kind != b.kind || a.id != b.id || a.low != b.low || a.high != b.high) return false;
    }
    return true;
}

bsx_result add(const bsx_live_widget& w, uint64_t* id) {
    void* ctx = ui->context;
    switch (w.kind) {
    case BSX_OVERLAY_UI_BUTTON:
        return ui->add_button(ctx, panel, w.text, action, nullptr, id);
    case BSX_OVERLAY_UI_CHECKBOX:
        return ui->add_checkbox(ctx, panel, w.text, w.value != 0, action, nullptr, id);
    case BSX_OVERLAY_UI_SLIDER:
        return ui->add_slider(ctx, panel, w.text, w.low, w.high, w.value, action, nullptr, id);
    case BSX_OVERLAY_UI_PROGRESS:
        return ui->add_progress(ctx, panel, w.value, w.text, id);
    default: return ui->add_text(ctx, panel, w.text, id);
    }
}

bool remove_panel() {
    if (!panel) return true;
    const auto rc = ui->remove_panel(ui->context, panel);
    if (rc != BSX_OK && rc != BSX_E_NOT_FOUND) return false;
    panel = 0;
    visible = {};
    return true;
}

bool present(bsx_live_panel& p, const bsx_reload_info& state) {
    if (panel && std::strcmp(visible.title, p.title) && !remove_panel()) return false;
    if (!p.title[0]) return true;
    if (!ui) {
        auto* service = static_cast<const bsx_overlay_ui_service_v1*>(
            api->get_service(BSX_OVERLAY_UI_SERVICE_V1));
        if (!service || service->struct_size < sizeof(*service) || service->api_version < 1 ||
            !service->create_panel || !service->clear_panel || !service->remove_panel ||
            !service->add_button || !service->add_checkbox || !service->add_slider ||
            !service->add_progress || !service->add_text || !service->set_text || !service->set_value)
            return false;
        ui = service;
    }
    auto* ctx = ui->context;
    // A click can arrive after FRAME drained the queue but before this refresh.
    // Give the new player fresh widget handles even when the layout is identical.
    const bool rebuild = !panel || state.generation != drawn_generation ||
                         player_key != drawn_player_key || !matching(p);
    if (!panel) {
        if (ui->create_panel(ctx, owner, p.title, &panel) != BSX_OK || !panel) return false;
    } else if (rebuild && ui->clear_panel(ctx, panel) != BSX_OK) return false;
    for (uint32_t i = 0; i < p.count; ++i) {
        auto& w = p.widgets[i];
        if (!w.kind) std::snprintf(w.text, sizeof(w.text), "%.127s", state.message);
        if (rebuild) {
            if (add(w, &handles[i]) != BSX_OK || !handles[i]) return false;
            continue;
        }
        const auto& old = visible.widgets[i];
        if (std::strcmp(old.text, w.text) &&
            ui->set_text(ctx, panel, handles[i], w.text) != BSX_OK) return false;
        if ((refresh_values || old.value != w.value) &&
            (w.kind == BSX_OVERLAY_UI_CHECKBOX || w.kind == BSX_OVERLAY_UI_SLIDER ||
             w.kind == BSX_OVERLAY_UI_PROGRESS) &&
            ui->set_value(ctx, panel, handles[i], w.value != 0, w.value, 0) != BSX_OK) return false;
    }
    if (rebuild) {
        char line[180];
        std::snprintf(line, sizeof(line), "reload panel %s #%llu, %u widgets", p.title,
                      static_cast<unsigned long long>(state.generation), p.count);
        api->log(api->self, BSX_LOG_INFO, line);
    }
    visible = p;
    refresh_values = false;
    drawn_generation = state.generation;
    return true;
}

// Permissions are fixed by the resident plugin before its FRAME registration.
struct Binding { uint32_t button; bsx_live_handler handler; void* user; };
Binding bindings[BSX_OVERLAY_UI_MAX_WIDGETS]{};
const Binding* binding(uint32_t id) {
    for (const auto& entry : bindings) if (entry.button == id) return &entry;
    return nullptr;
}

bool world_enabled = false;
uint32_t watched_stat = 0, sample_delay = 0;
bsx_live_world snapshot{};
bsx_live_receipt receipt{};

const bsx_world_service_v1* world_service() {
    auto* service = static_cast<const bsx_world_service_v1*>(api->get_service(BSX_WORLD_SERVICE_V1));
    if (!service || service->struct_size < sizeof(*service) || service->api_version < 1 ||
        !service->snapshot_player_state || !service->read_stat) return nullptr;
    return service;
}

bool read_player(const bsx_world_service_v1* service, bsx_world_player_state_v1& player) {
    player.struct_size = sizeof(player);
    return service && service->snapshot_player_state(service->context, &player, nullptr, 0) == BSX_OK &&
           player.struct_size >= sizeof(player) && player.world_ready && player.controlled_actor;
}

bool read_stat(const bsx_world_service_v1* service, const bsx_world_player_state_v1& player,
               uint32_t id, int64_t& current, int64_t& maximum) {
    bsx_world_stat_v1 stat{};
    stat.struct_size = sizeof(stat);
    if (service->read_stat(service->context, player.controlled_actor, id, &stat, nullptr, 0) != BSX_OK ||
        stat.struct_size < sizeof(stat) || stat.stat_id != id || stat.max <= 0) return false;
    current = stat.current;
    maximum = stat.max;
    return true;
}

void sample_world() {
    if (!world_enabled) return;
    if (sample_delay) { --sample_delay; return; }
    sample_delay = 11; // Avoid a full player snapshot at render rate.
    const auto* service = world_service();
    bsx_world_player_state_v1 player{};
    snapshot = {};
    player_key = 0;
    if (!read_player(service, player)) return;
    player_key = player.controlled_key;
    snapshot.ready = 1;
    snapshot.has_battle = player.has_battle;
    snapshot.in_battle = player.in_battle;
    snapshot.has_dead = player.has_controlled_dead;
    snapshot.dead = player.controlled_dead;
    if (player.has_position && std::isfinite(player.position[0]) &&
        std::isfinite(player.position[1]) && std::isfinite(player.position[2])) {
        snapshot.has_position = 1;
        std::memcpy(snapshot.position, player.position, sizeof(snapshot.position));
    }
    snapshot.has_hp = read_stat(service, player, 0, snapshot.hp, snapshot.max_hp);
    if (watched_stat) {
        snapshot.stat_id = watched_stat;
        snapshot.has_stat = read_stat(service, player, watched_stat, snapshot.stat, snapshot.max_stat);
    }
}

bool valid(const bsx_state& state) {
    if (state.failed) return false;
    for (const auto& entry : state.entries) {
        if (!entry.kind) continue;
        if (entry.kind > BSX_STATE_BOOL || !entry.key[0] || !std::memchr(entry.key, 0, sizeof(entry.key)) ||
            (entry.kind == BSX_STATE_FLOAT && !std::isfinite(entry.value.f)) ||
            (entry.kind == BSX_STATE_DOUBLE && !std::isfinite(entry.value.d))) return false;
        for (const auto& prev : state.entries) {
            if (&prev == &entry) break;
            if (prev.kind && !std::strcmp(prev.key, entry.key)) return false;
        }
    }
    return true;
}

bool authorized(const bsx_live_command& cmd, bool trial, uint64_t generation) {
    if (!cmd.button) return true;
    if (trial || cmd.button == BSX_LIVE_SWAP || !binding(cmd.button) || generation != drawn_generation)
        return false;
    // Trust only the resident inbox, never the companion's editable copy.
    for (uint32_t i = 0; i < pending.count; ++i) {
        const auto& e = pending.events[i];
        if (e.type == BSX_LIVE_ACTION && e.data.action.kind == BSX_OVERLAY_UI_BUTTON &&
            e.data.action.id == cmd.button) return true;
    }
    return false;
}

void execute(const bsx_live_command& cmd) {
    const auto* entry = binding(cmd.button);
    if (!entry) return;
    receipt.button = cmd.button;
    try {
        receipt.result = entry->handler(cmd.value, entry->user);
    } catch (...) {
        receipt.result = BSX_E_UNAVAILABLE;
    }
    char line[128];
    std::snprintf(line, sizeof(line), "reload action %u, result %d", cmd.button, int(receipt.result));
    api->log(api->self, receipt.result == BSX_OK ? BSX_LOG_INFO : BSX_LOG_WARN, line);
}

// The regular export copies data back on success. Stage that result until
// its event mask and complete panel have also passed resident validation.
struct Call {
    void* model;
    uint32_t bytes;
    size_t offset;
};
unsigned char staging[65536]{};
bsx_live bridge{};
bsx_state committed{};

// The same DLL is checked every FRAME: say once what is wrong with it.
void warn_once(const char* error, char slot, uint64_t generation) {
    static const char* said[4]{};
    static char of = 0;
    static uint64_t at = 0;
    if (of != slot || at != generation) {
        of = slot;
        at = generation;
        for (auto& s : said) s = nullptr;
    }
    for (auto& s : said) {
        if (s == error) return;
        if (s) continue;
        s = error;
        api->log(api->self, BSX_LOG_WARN, error);
        return;
    }
}

int evaluate(int (*update)(void*), void* user, bool trial, char slot, uint64_t generation) {
    auto& call = *static_cast<Call*>(user);
    std::memcpy(staging, call.model, call.bytes);
    bridge = {};
    bridge.slot = slot;
    bridge.state = committed;
    bridge.world = snapshot;
    bridge.generation = generation;
    if (!trial) {
        bridge.receipt = receipt;
        bridge.inbox = pending;
        bridge.unavailable = unavailable;
    }
    std::memcpy(staging + call.offset, &bridge, sizeof(bridge));
    if (update(staging) != 1) return 0;
    std::memcpy(&bridge, staging + call.offset, sizeof(bridge));
    const char* error = nullptr;
    if (bridge.listen & ~allowed) error = "Unsupported reload event mask";
    else if (!valid(bridge.panel)) error = "Invalid reload panel";
    else if (!valid(bridge.state)) error = "Invalid reload state. Check key, type, value and capacity.";
    else if (!authorized(bridge.command, trial, generation))
        error = "Reload command needs one bound button click outside a trial";
    if (error) {
        warn_once(error, slot, generation);
        return 0;
    }
    std::memcpy(call.model, staging, call.bytes);
    return 1;
}
} // namespace

bsx_result bsx_reload_live_bind(uint32_t button, bsx_live_handler handler, void* user) {
    if (api || (button && binding(button))) return BSX_E_BUSY;
    if (!handler || !button || button == BSX_LIVE_SWAP) return BSX_E_ARGS;
    for (auto& entry : bindings) {
        if (entry.button) continue;
        entry = {button, handler, user};
        return BSX_OK;
    }
    return BSX_E_BUSY;
}

bsx_result bsx_reload_live_watch_stat(uint32_t stat_id) {
    if (api) return BSX_E_BUSY;
    if (!stat_id || stat_id >= 65535u) return BSX_E_ARGS;
    watched_stat = stat_id;
    return BSX_OK;
}

static bsx_result heal(int64_t amount, void*) {
    // The sample may have refreshed since this click was queued. Also check
    // the player whose panel was actually shown before evaluating the request.
    if (!world_enabled || !player_key || player_key != drawn_player_key || !snapshot.has_hp)
        return BSX_E_UNAVAILABLE;
    if (amount <= 0 || amount > 1000000) return BSX_E_ARGS;
    const auto* service = world_service();
    bsx_world_player_state_v1 player{};
    int64_t current = 0, maximum = 0;
    if (!read_player(service, player) || !service->queue_stat_add || player.controlled_key != player_key ||
        player.in_movie || (player.has_cutscene && player.in_cutscene) ||
        (player.has_controlled_dead && player.controlled_dead) ||
        !read_stat(service, player, 0, current, maximum) || current <= 0 || current >= maximum)
        return BSX_E_UNAVAILABLE;
    const auto delta = amount < maximum - current ? amount : maximum - current;
    char why[128]{}, line[256];
    const auto rc = service->queue_stat_add(service->context, 0, delta, why, sizeof(why));
    std::snprintf(line, sizeof(line), "reload heal +%lld at %lld/%lld HP, %s%.127s",
                  static_cast<long long>(delta), static_cast<long long>(current),
                  static_cast<long long>(maximum), rc == BSX_OK ? "queued" : "denied ", why);
    api->log(api->self, rc == BSX_OK ? BSX_LOG_INFO : BSX_LOG_WARN, line);
    sample_delay = 0;
    return rc;
}

bsx_result bsx_reload_live_bind_heal(uint32_t button) {
    return bsx_reload_live_bind(button, heal, nullptr);
}

bsx_result bsx_reload_live_subscribe_v1(const bsx_interface* bsx, bsx_event_fn fn, void* user,
                                        const char* name, uint32_t events, uint32_t revision,
                                        uint32_t bytes, uint32_t alignment) {
    if (api) return BSX_E_BUSY;
    if (!bsx || bsx->struct_size < sizeof(*bsx) || !bsx->get_service || !bsx->unsubscribe ||
        !name || !*name || std::strlen(name) >= sizeof(owner) ||
        (events & ~(event_mask() | BSX_LIVE_WORLD))) return BSX_E_ARGS;
    api = bsx;
    allowed = events & event_mask();
    world_enabled = (events & BSX_LIVE_WORLD) != 0;
    bsx_live_copy(owner, name);
    auto result = bsx_reload_subscribe_v1(bsx, fn, user, revision, bytes, alignment);
    if (result != BSX_OK) api = nullptr;
    return result;
}

int bsx_reload_live_update_v1(void* data, uint32_t revision, uint32_t bytes,
                               uint32_t alignment, size_t offset) {
    if (!api || !data || offset > bytes || sizeof(bridge) > bytes - offset ||
        !bsx_reload_detail::ready(revision, bytes, alignment)) return 0;
    static bool delivering = false;
    if (delivering) return 0;
    delivering = true;
    struct Exit { ~Exit() { delivering = false; } } guard;
    sample_world();
    Call call{data, bytes, offset};
    const int ok = bsx_reload_detail::run(&call, revision, bytes, alignment, evaluate);
    const auto state = bsx_reload_status();
    // Inputs belong to this FRAME. A rejected trial offered them exactly
    // once to the previous implementation. Never replay them on a new one.
    pending = {};
    receipt = {};
    if (ok) {
        committed = bridge.state;
        if (bridge.command.button) execute(bridge.command);
        reconcile(bridge.listen, state.generation);
    } else if (!state.generation) {
        if (state.busy && !panel) return 0;
        bridge = {};
        bsx_live_begin(&bridge, owner, 0);
        bsx_live_status(&bridge);
        bsx_live_button(&bridge, BSX_LIVE_SWAP, "Retry DLL A");
    } else {
        return 0;
    }

    static bool waiting = false;
    if (!present(bridge.panel, state)) {
        if (!waiting) api->log(api->self, BSX_LOG_WARN, "Waiting for BSX.Overlay.UI/1 or a free panel");
        waiting = true;
        if (!remove_panel()) visible.count = 0;
    } else {
        drawn_player_key = player_key;
        if (waiting) api->log(api->self, BSX_LOG_INFO, "Reload panel available");
        waiting = false;
    }
    return ok;
}
