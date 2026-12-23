// SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0
// game.appearance: the live look of the controlled character, its material colours, and appearance_ready.
// The adapter does one native call at a time. This file keeps who asked for what, puts values back when a script
// stops, and writes colours again after the game replaced a part.
#include "host_internal.hpp"
#include "appearance_live.hpp"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <set>

namespace bsx::lua {
namespace {
constexpr auto poll_every = std::chrono::milliseconds(50);
constexpr auto settle_time = std::chrono::milliseconds(200);
constexpr auto change_window = std::chrono::seconds(5); // a head can arrive in more than one step
constexpr std::size_t max_colors = 256;
constexpr const char* change_unavailable = "server commands are disabled; enable [Lua] ServerCommands=1 in BSX.Lua.dll.ini";
}

struct AppearanceRuntime {
    struct LookOverride { Script* script; bool mesh; uint16_t index; uint8_t value; };
    struct LookBase { bool mesh; uint16_t index; uint8_t before, worn; };
    struct Character {
        std::uintptr_t actor = 0;
        uint32_t key = 0;
        std::vector<LookOverride> overrides; // the last active one of a slot wins
        std::vector<LookBase> bases;         // what the character wore before any script
        bool dirty = false;
    };
    std::vector<Character> characters;
    struct Staged { Script* script; AppearanceLookChange change; };
    std::vector<Staged> staged; // set_mesh_part and set_decoration, until rebuild

    struct Slot {
        uint32_t part = 0, material = 0, param = 0;
        bool operator==(const Slot& o) const noexcept { return part == o.part && material == o.material && param == o.param; }
    };
    struct ColorOverride { Script* script; uint64_t id; Slot slot; uint32_t argb; };
    struct ColorBase { Slot slot; uint32_t before = 0, written = 0; unsigned rewrites = 0; Clock::time_point since{}; };
    std::vector<ColorOverride> colors;
    std::vector<ColorBase> color_bases;
    std::map<std::string, uint32_t> keys; // names seen in part_materials

    bool fired = false;
    AppearanceSignature last;
    uint64_t candidate = 0;
    Clock::time_point candidate_since{}, next_poll{}, next_retry{}, changed_until{};
    bool change_pending = false;
    std::vector<std::string> ready_parts;
};

namespace {
int fail(lua_State* L, std::string_view why) {
    lua_pushnil(L);
    lua_pushlstring(L, why.data(), why.size());
    return 2;
}
Script& script_of(lua_State* L) {
    void* user = nullptr;
    lua_getallocf(L, &user);
    return *static_cast<Script*>(user);
}
bool active(const Script* s) noexcept { return s && !s->stopping && !s->paused.load(std::memory_order_relaxed); }

AppearanceRuntime& runtime_of(Runtime& r) {
    if (!r.appearance) r.appearance = std::make_shared<AppearanceRuntime>();
    auto& a = *r.appearance;
    if (r.appearance_world_left.exchange(false, std::memory_order_acq_rel)) {
        // Another save has its own characters. Colours stay asked for and are written again.
        a.characters.clear();
        a.staged.clear();
        a.color_bases.clear();
        a.fired = false;
        a.last = {};
        a.candidate = 0;
        a.change_pending = false;
        a.changed_until = {};
    }
    return a;
}
AppearanceRuntime::Character& character_of(AppearanceRuntime& a, const AppearanceLook& look) {
    for (auto& c : a.characters) if (c.actor == look.actor && c.key == look.actor_key) return c;
    if (a.characters.size() >= 8) a.characters.erase(a.characters.begin());
    a.characters.push_back({look.actor, look.actor_key, {}, {}, false});
    return a.characters.back();
}
int16_t& slot_of(AppearanceLookChange& c, bool mesh, uint16_t index) { return mesh ? c.mesh[index] : c.params[index]; }
uint8_t value_of(const AppearanceLook& l, bool mesh, uint16_t index) { return mesh ? l.mesh[index] : l.params[index]; }
void note_change(AppearanceRuntime& a) {
    a.change_pending = true;
    a.changed_until = Clock::now() + change_window;
    a.candidate = 0;
}

// A script can also stop at the title screen or while the game closes: nothing is put back then.
bool can_change(const Runtime& r) {
    return r.world_ready.load(std::memory_order_acquire) && std::this_thread::get_id() == r.game_thread;
}

bool native_look(Runtime& r, AppearanceLook& look, std::string& error) {
    if (!r.requirements.appearance_look) { error = "the live look is not available"; return false; }
    Watchdog::HostPause pause(r.watchdog);
    return r.requirements.appearance_look(r.requirements.user, look, error);
}
bool native_apply(Runtime& r, const AppearanceLookChange& change, AppearanceLook& worn, std::string& error) {
    if (!r.requirements.appearance_apply) { error = "the live look is not available"; return false; }
    Watchdog::HostPause pause(r.watchdog);
    return r.requirements.appearance_apply(r.requirements.user, change, worn, error);
}

// Gives every slot its last active script value, or what the character wore before. A value that is no longer the
// one a script put there was changed by the player or the game, and is left alone.
bool reconcile_look(Runtime& r, AppearanceRuntime::Character& c, std::string& error) {
    if (!can_change(r)) { error = "world is not ready"; return false; }
    AppearanceLook look, worn;
    if (!native_look(r, look, error)) return false;
    if (look.actor != c.actor || look.actor_key != c.key) { error = "another character is controlled"; return false; }
    if (!look.busy.empty()) { error = look.busy; return false; }
    AppearanceLookChange change;
    bool any = false;
    for (auto it = c.bases.begin(); it != c.bases.end();) {
        const auto now = value_of(look, it->mesh, it->index);
        const auto same_slot = [&](const auto& o) { return o.mesh == it->mesh && o.index == it->index; };
        if (now != it->worn) {
            c.overrides.erase(std::remove_if(c.overrides.begin(), c.overrides.end(), same_slot), c.overrides.end());
            it = c.bases.erase(it);
            continue;
        }
        uint8_t want = it->before;
        for (const auto& o : c.overrides) if (same_slot(o) && active(o.script)) want = o.value;
        if (want != now) { slot_of(change, it->mesh, it->index) = want; any = true; }
        ++it;
    }
    if (any) {
        if (!native_apply(r, change, worn, error)) return false;
        note_change(*r.appearance);
    } else {
        worn = look;
    }
    for (auto it = c.bases.begin(); it != c.bases.end();) {
        it->worn = value_of(worn, it->mesh, it->index);
        const bool wanted = std::any_of(c.overrides.begin(), c.overrides.end(),
            [&](const auto& o) { return o.mesh == it->mesh && o.index == it->index; });
        it = wanted ? it + 1 : c.bases.erase(it);
    }
    c.dirty = false;
    return true;
}

bool change_look(Script& s, const AppearanceLookChange& change, AppearanceLook& worn, std::string& error) {
    auto& r = s.owner;
    auto& a = runtime_of(r);
    AppearanceLook before;
    if (!native_look(r, before, error)) return false;
    if (!before.busy.empty()) { error = before.busy; return false; }
    if (appearance_live::refused(before, change, error)) return false;
    if (!native_apply(r, change, worn, error)) return false;
    note_change(a);
    auto& c = character_of(a, before);
    const auto keep = [&](bool mesh, uint16_t index) {
        c.overrides.erase(std::remove_if(c.overrides.begin(), c.overrides.end(), [&](const auto& o) {
            return o.script == &s && o.mesh == mesh && o.index == index; }), c.overrides.end());
        const auto now = value_of(worn, mesh, index), was = value_of(before, mesh, index);
        c.overrides.push_back({&s, mesh, index, now}); // the game may have limited the asked value
        for (auto& b : c.bases) {
            if (b.mesh != mesh || b.index != index) continue;
            if (b.worn != was) b.before = was; // the player changed it in between
            b.worn = now;
            return;
        }
        c.bases.push_back({mesh, index, was, now});
    };
    for (uint16_t i = 0; i < change.mesh.size(); ++i) if (change.mesh[i] >= 0) keep(true, i);
    for (uint16_t i = 0; i < change.params.size(); ++i) if (change.params[i] >= 0) keep(false, i);
    return true;
}

bool sync_colors(Runtime& r, std::string& error, std::vector<AppearanceColorWrite>* results = nullptr) {
    using Result = AppearanceColorWrite::Result;
    auto& a = runtime_of(r);
    if (!can_change(r)) { error = "world is not ready"; return false; }
    if (!r.requirements.appearance_write_colors) { error = "material colours are not available"; return false; }
    std::vector<AppearanceColorWrite> writes;
    const auto slot = [](const AppearanceColorWrite& w) { return AppearanceRuntime::Slot{w.part, w.material, w.param}; };
    const auto want = [&](const AppearanceRuntime::Slot& at, uint32_t argb) {
        for (auto& w : writes) if (slot(w) == at) { w.argb = argb; return; }
        AppearanceColorWrite w;
        w.part = at.part; w.material = at.material; w.param = at.param; w.argb = argb;
        writes.push_back(w);
    };
    for (const auto& b : a.color_bases) want(b.slot, b.before);
    for (const auto& c : a.colors) if (active(c.script)) want(c.slot, c.argb);
    if (writes.empty()) return true;
    {
        Watchdog::HostPause pause(r.watchdog);
        if (!r.requirements.appearance_write_colors(r.requirements.user, writes, error)) return false;
    }
    const auto now = Clock::now();
    for (const auto& w : writes) {
        const auto at = slot(w);
        const bool wanted = std::any_of(a.colors.begin(), a.colors.end(), [&](const auto& c) { return c.slot == at && active(c.script); });
        auto base = std::find_if(a.color_bases.begin(), a.color_bases.end(), [&](const auto& b) { return b.slot == at; });
        if (w.result == Result::Busy) continue;
        if (w.result == Result::Missing || !wanted) {
            if (base != a.color_bases.end()) a.color_bases.erase(base);
            continue;
        }
        if (base == a.color_bases.end()) {
            a.color_bases.push_back({at, w.before, w.argb, 0, now});
            continue;
        }
        if (w.result == Result::Written && w.before != base->written) {
            base->before = w.before; // the game wrote its own colour, or the part is new
            if (now - base->since > change_window) { base->since = now; base->rewrites = 0; }
            if (++base->rewrites > 20) {
                std::string name;
                if (r.requirements.appearance_name) (void)r.requirements.appearance_name(r.requirements.user, w.param, name);
                r.log(BSX_LOG_WARN, "the game keeps changing the colour " + name + " itself; the script's colour for it is off");
                a.colors.erase(std::remove_if(a.colors.begin(), a.colors.end(), [&](const auto& c) { return c.slot == at; }), a.colors.end());
                a.color_bases.erase(base);
                continue;
            }
        }
        base->written = w.argb;
    }
    if (results) *results = std::move(writes);
    return true;
}

bool parse_color(std::string_view text, uint32_t& argb) {
    if ((text.size() != 7 && text.size() != 9) || text[0] != '#') return false;
    uint32_t v = 0;
    for (const char ch : text.substr(1)) {
        const int d = ch >= '0' && ch <= '9' ? ch - '0' : ch >= 'a' && ch <= 'f' ? ch - 'a' + 10 : ch >= 'A' && ch <= 'F' ? ch - 'A' + 10 : -1;
        if (d < 0) return false;
        v = v << 4 | static_cast<uint32_t>(d);
    }
    argb = text.size() == 7 ? 0xFF000000u | v : v >> 8 | v << 24; // written #rrggbbaa, as the game writes it
    return true;
}
void push_color(lua_State* L, uint32_t argb) {
    char text[16];
    std::snprintf(text, sizeof text, "#%06x%02x", unsigned(argb & 0xFFFFFFu), unsigned(argb >> 24));
    lua_pushstring(L, text);
}

bool byte_at(lua_State* L, int index, uint8_t& out) {
    if (lua_type(L, index) != LUA_TNUMBER) return false;
    const double v = lua_tonumber(L, index);
    if (!(v >= 0 && v <= 255) || v != std::floor(v)) return false;
    out = static_cast<uint8_t>(v);
    return true;
}
constexpr const char* mesh_part_help = "a mesh part is body, head, hair, beard, part_4, face_details, eyebrows, or its number 0 to 6";
bool mesh_part_at(lua_State* L, int index, uint8_t& out) {
    if (lua_type(L, index) == LUA_TSTRING) {
        const std::string_view name = lua_tostring(L, index);
        for (uint8_t i = 0; i < appearance_mesh_parts; ++i) if (name == appearance_mesh_names[i]) { out = i; return true; }
        return false;
    }
    return byte_at(L, index, out) && out < appearance_mesh_parts;
}
bool decoration_at(lua_State* L, int index, uint8_t& out) {
    return byte_at(L, index, out) && out < std::tuple_size_v<decltype(AppearanceLook::params)>;
}

void push_result(lua_State* L, const AppearanceLookChange& change, const AppearanceLook& worn) {
    const auto pair = [&](int asked, uint8_t got) {
        lua_createtable(L, 0, 2);
        lua_pushnumber(L, asked); lua_setfield(L, -2, "asked");
        lua_pushnumber(L, got); lua_setfield(L, -2, "worn");
    };
    lua_createtable(L, 0, 2);
    lua_newtable(L);
    for (uint32_t i = 0; i < appearance_mesh_parts; ++i) {
        if (change.mesh[i] < 0) continue;
        pair(change.mesh[i], worn.mesh[i]);
        lua_setfield(L, -2, appearance_mesh_names[i]);
    }
    lua_setfield(L, -2, "mesh");
    lua_newtable(L);
    for (uint32_t i = 0; i < change.params.size(); ++i) {
        if (change.params[i] < 0) continue;
        pair(change.params[i], worn.params[i]);
        lua_rawseti(L, -2, static_cast<int>(i));
    }
    lua_setfield(L, -2, "params");
}

const char* read_gate(Script& s) {
    if (std::this_thread::get_id() != s.owner.game_thread) return "the look can only be read on the game thread";
    if (!s.owner.world_ready.load(std::memory_order_acquire)) return "world is not ready";
    return nullptr;
}

int lua_state(lua_State* L) {
    if (lua_gettop(L) != 0) return fail(L, "state takes no arguments");
    auto& s = script_of(L);
    if (const char* why = read_gate(s)) return fail(L, why);
    AppearanceLook look;
    std::string error;
    if (!native_look(s.owner, look, error)) return fail(L, error);
    lua_createtable(L, 0, 8);
    lua_pushnumber(L, look.actor_key); lua_setfield(L, -2, "actor_key");
    lua_pushboolean(L, look.busy.empty()); lua_setfield(L, -2, "ready");
    if (!look.busy.empty()) { lua_pushlstring(L, look.busy.data(), look.busy.size()); lua_setfield(L, -2, "reason"); }
    lua_createtable(L, 0, appearance_mesh_parts);
    for (uint32_t i = 0; i < appearance_mesh_parts; ++i) {
        lua_createtable(L, 0, 4);
        lua_pushnumber(L, i); lua_setfield(L, -2, "part");
        lua_pushstring(L, appearance_mesh_names[i]); lua_setfield(L, -2, "name");
        lua_pushnumber(L, look.mesh[i]); lua_setfield(L, -2, "value");
        lua_pushnumber(L, look.mesh_options[i]); lua_setfield(L, -2, "options");
        lua_pushvalue(L, -1);
        lua_setfield(L, -3, appearance_mesh_names[i]);
        lua_rawseti(L, -2, static_cast<int>(i));
    }
    lua_setfield(L, -2, "mesh");
    const auto bytes = [&](const char* name, const auto& values) {
        lua_createtable(L, static_cast<int>(look.param_count), 1);
        for (uint32_t i = 0; i < look.param_count; ++i) { lua_pushnumber(L, values[i]); lua_rawseti(L, -2, static_cast<int>(i)); }
        lua_setfield(L, -2, name);
    };
    bytes("params", look.params);
    bytes("param_min", look.param_min);
    bytes("param_max", look.param_max);
    bytes("param_default", look.param_default);
    lua_pushnumber(L, look.param_count); lua_setfield(L, -2, "param_count");
    return 1;
}

int lua_apply(lua_State* L) {
    auto& s = script_of(L);
    if (const char* why = appearance_change_gate(s, change_unavailable)) return fail(L, why);
    if (lua_gettop(L) != 1 || lua_type(L, 1) != LUA_TTABLE) return fail(L, "apply takes one table: { mesh = {...}, params = {...} }");
    AppearanceLookChange change;
    bool any = false;
    lua_pushnil(L);
    while (lua_next(L, 1)) {
        const std::string_view field = lua_type(L, -2) == LUA_TSTRING ? lua_tostring(L, -2) : "";
        const bool mesh = field == "mesh";
        if (!mesh && field != "params") return fail(L, "apply knows only mesh and params");
        if (lua_type(L, -1) != LUA_TTABLE) return fail(L, "mesh and params must be tables");
        const int table = lua_gettop(L);
        lua_pushnil(L);
        while (lua_next(L, table)) {
            uint8_t index = 0, value = 0;
            if (mesh ? !mesh_part_at(L, -2, index) : !decoration_at(L, -2, index))
                return fail(L, mesh ? mesh_part_help : "params is indexed by number, 0 to 249");
            if (!byte_at(L, -1, value)) return fail(L, "a value must be an integer from 0 to 255");
            slot_of(change, mesh, index) = value;
            any = true;
            lua_pop(L, 1);
        }
        lua_pop(L, 1);
    }
    if (!any) return fail(L, "apply needs at least one mesh part or parameter");
    AppearanceLook worn;
    std::string error;
    if (!change_look(s, change, worn, error)) return fail(L, error);
    push_result(L, change, worn);
    return 1;
}

AppearanceLookChange& staged_for(Script& s) {
    auto& a = runtime_of(s.owner);
    for (auto& e : a.staged) if (e.script == &s) return e.change;
    a.staged.push_back({&s, {}});
    return a.staged.back().change;
}
int stage(lua_State* L, bool mesh) {
    auto& s = script_of(L);
    if (const char* why = appearance_change_gate(s, change_unavailable)) return fail(L, why);
    uint8_t index = 0, value = 0;
    if (mesh ? !mesh_part_at(L, 1, index) : !decoration_at(L, 1, index))
        return fail(L, mesh ? mesh_part_help : "index must be an integer from 0 to 249");
    if (!byte_at(L, 2, value)) return fail(L, "value must be an integer from 0 to 255");
    AppearanceLook look;
    AppearanceLookChange one;
    std::string error;
    slot_of(one, mesh, index) = value;
    if (!native_look(s.owner, look, error) || appearance_live::refused(look, one, error)) return fail(L, error);
    slot_of(staged_for(s), mesh, index) = value;
    lua_pushboolean(L, 1);
    return 1;
}
int lua_set_mesh_part(lua_State* L) { return stage(L, true); }
int lua_set_decoration(lua_State* L) { return stage(L, false); } // an old script's third argument means nothing
int lua_rebuild(lua_State* L) {
    if (lua_gettop(L) != 0) return fail(L, "rebuild takes no arguments");
    auto& s = script_of(L);
    if (const char* why = appearance_change_gate(s, change_unavailable)) return fail(L, why);
    const AppearanceLookChange change = staged_for(s);
    AppearanceLook worn;
    std::string error;
    if (!change_look(s, change, worn, error)) return fail(L, error); // still staged: call rebuild again later
    staged_for(s) = {};
    lua_pushboolean(L, 1);
    push_result(L, change, worn);
    return 2;
}

bool native_materials(Script& s, std::vector<AppearancePartMaterials>& parts, std::string& error) {
    auto& r = s.owner;
    if (!r.requirements.appearance_materials) { error = "material colours are not available"; return false; }
    {
        Watchdog::HostPause pause(r.watchdog);
        if (!r.requirements.appearance_materials(r.requirements.user, parts, error)) return false;
    }
    auto& keys = runtime_of(r).keys;
    if (keys.size() > 4096) keys.clear();
    for (const auto& p : parts) {
        if (!p.name.empty()) keys[p.name] = p.key;
        for (const auto& m : p.materials) for (const auto& c : m.colors) if (!c.name.empty()) keys[c.name] = c.key;
    }
    return true;
}
int lua_part_materials(lua_State* L) {
    auto& s = script_of(L);
    if (lua_gettop(L) != 0) return fail(L, "part_materials takes no arguments");
    if (const char* why = read_gate(s)) return fail(L, why);
    std::vector<AppearancePartMaterials> parts;
    std::string error;
    if (!native_materials(s, parts, error)) return fail(L, error);
    lua_createtable(L, static_cast<int>(parts.size()), 0);
    int n = 0;
    for (const auto& p : parts) {
        lua_createtable(L, 0, 3);
        lua_pushnumber(L, p.key); lua_setfield(L, -2, "key");
        lua_pushlstring(L, p.name.data(), p.name.size()); lua_setfield(L, -2, "name");
        lua_createtable(L, static_cast<int>(p.materials.size()), 0);
        int k = 0;
        for (const auto& m : p.materials) {
            lua_createtable(L, 0, 2);
            lua_pushlstring(L, m.name.data(), m.name.size()); lua_setfield(L, -2, "name");
            lua_createtable(L, 0, static_cast<int>(m.colors.size()));
            for (const auto& c : m.colors) {
                if (c.name.empty()) continue;
                push_color(L, c.argb);
                lua_setfield(L, -2, c.name.c_str());
            }
            lua_setfield(L, -2, "colors");
            lua_rawseti(L, -2, ++k);
        }
        lua_setfield(L, -2, "materials");
        lua_rawseti(L, -2, ++n);
    }
    return 1;
}

int lua_set_material_color(lua_State* L) {
    auto& s = script_of(L);
    if (const char* why = appearance_change_gate(s, change_unavailable)) return fail(L, why);
    if (lua_gettop(L) != 4 || lua_type(L, 1) != LUA_TSTRING || lua_type(L, 2) != LUA_TNUMBER || lua_type(L, 3) != LUA_TSTRING ||
        lua_type(L, 4) != LUA_TSTRING) return fail(L, "set_material_color(part, material, name, color) takes a part name, a number, a name and a color");
    const double number = lua_tonumber(L, 2);
    if (!(number >= 1 && number <= 256) || number != std::floor(number)) return fail(L, "material is a number, from 1");
    uint32_t argb = 0;
    std::size_t length = 0;
    const char* text = lua_tolstring(L, 4, &length);
    if (!parse_color({text, length}, argb)) return fail(L, "a color is \"#rrggbb\" or \"#rrggbbaa\"");
    const std::string part = lua_tostring(L, 1), name = lua_tostring(L, 3);
    auto& a = runtime_of(s.owner);
    std::string error;
    if (!a.keys.count(part) || !a.keys.count(name)) {
        std::vector<AppearancePartMaterials> parts;
        if (!native_materials(s, parts, error)) return fail(L, error);
    }
    const auto missing = [&] {
        return fail(L, "the character has no color " + name + " on material " + std::to_string(int(number)) + " of " + part +
            "; part_materials() lists them");
    };
    const auto p = a.keys.find(part), c = a.keys.find(name);
    if (p == a.keys.end() || c == a.keys.end()) return missing();
    const AppearanceRuntime::Slot at{p->second, static_cast<uint32_t>(number) - 1, c->second};
    const auto previous = a.colors;
    uint64_t id = 0;
    for (auto it = a.colors.begin(); it != a.colors.end(); ++it)
        if (it->script == &s && it->slot == at) { id = it->id; a.colors.erase(it); break; }
    if (!id) id = s.next_handle_id++;
    if (a.colors.size() >= max_colors) { a.colors = previous; return fail(L, "at most 256 material colors can be set at a time"); }
    a.colors.push_back({&s, id, at, argb});
    std::vector<AppearanceColorWrite> results;
    if (!sync_colors(s.owner, error, &results)) { a.colors = previous; return fail(L, error); }
    for (const auto& w : results) {
        if (w.part != at.part || w.material != at.material || w.param != at.param) continue;
        if (w.result == AppearanceColorWrite::Result::Missing) { a.colors = previous; return missing(); }
    }
    push_lua_handle(L, s, HandleRef::cb_material_color, id);
    return 1;
}

uint64_t hash_of(const AppearanceSignature& s) {
    uint64_t h = 0xCBF29CE484222325ULL;
    appearance_live::mix(h, s.actor);
    appearance_live::mix(h, s.actor_key);
    appearance_live::mix(h, s.look);
    for (const auto& p : s.parts) { appearance_live::mix(h, p.key); appearance_live::mix(h, p.mesh); appearance_live::mix(h, p.slots); }
    return h ? h : 1;
}
bool same_parts(const AppearanceSignature& a, const AppearanceSignature& b) {
    return a.parts.size() == b.parts.size() && std::equal(a.parts.begin(), a.parts.end(), b.parts.begin(),
        [](const auto& x, const auto& y) { return x.key == y.key && x.mesh == y.mesh && x.slots == y.slots; });
}

void poll_ready(Runtime& r, AppearanceRuntime& a, Clock::time_point now) {
    if (!r.requirements.appearance_signature) return;
    AppearanceSignature sig;
    std::string error;
    {
        Watchdog::HostPause pause(r.watchdog);
        if (!r.requirements.appearance_signature(r.requirements.user, sig, error) || sig.busy || sig.parts.empty()) {
            a.candidate = 0;
            return;
        }
    }
    const bool same_actor = a.fired && sig.actor == a.last.actor && sig.actor_key == a.last.actor_key;
    if (same_actor && !a.change_pending && sig.look == a.last.look && same_parts(sig, a.last)) { a.candidate = 0; return; }
    const auto hash = hash_of(sig);
    if (hash != a.candidate) { a.candidate = hash; a.candidate_since = now; return; }
    if (now - a.candidate_since < settle_time) return;
    const char* reason = !a.fired ? "load" : !same_actor ? "character"
        : a.change_pending || now < a.changed_until || sig.look != a.last.look ? "customization" : "equipment";
    a.ready_parts.clear();
    for (const auto& p : sig.parts) {
        const bool old = same_actor && std::any_of(a.last.parts.begin(), a.last.parts.end(),
            [&](const auto& q) { return q.key == p.key && q.mesh == p.mesh && q.slots == p.slots; });
        if (old) continue;
        std::string name;
        if (r.requirements.appearance_name && r.requirements.appearance_name(r.requirements.user, p.key, name)) a.ready_parts.push_back(std::move(name));
    }
    Event ev{};
    ev.type = BSX_EVENT_APPEARANCE_READY;
    ev.actor_key = sig.actor_key;
    ev.generation = r.world_generation.load(std::memory_order_acquire);
    std::snprintf(ev.tag_text.data(), ev.tag_text.size(), "%s", reason);
    a.last = std::move(sig);
    a.fired = true;
    a.change_pending = false;
    a.candidate = 0;
    r.record_event_spy(ev);
    const auto keep = r.appearance; // a callback may start a load
    for (auto& s : r.scripts) {
        if (!r.world_ready.load(std::memory_order_acquire)) break;
        r.emit(*s, ev);
    }
}
} // namespace

void poll_appearance(Runtime& r) {
    bool want_ready = false;
    for (const auto& s : r.scripts) {
        if (!s || s->state != "on" || !active(s.get())) continue;
        for (const auto& cb : s->callbacks) want_ready = want_ready || (cb.active && cb.event == BSX_EVENT_APPEARANCE_READY);
    }
    if (!want_ready && !r.appearance) return;
    auto& a = runtime_of(r);
    const auto now = Clock::now();
    if (now < a.next_poll) return;
    a.next_poll = now + poll_every;
    std::string ignored;
    if (now >= a.next_retry) {
        a.next_retry = now + settle_time;
        for (std::size_t i = 0; i < a.characters.size(); ++i)
            if (a.characters[i].dirty) (void)reconcile_look(r, a.characters[i], ignored);
    }
    if (!a.colors.empty() || !a.color_bases.empty()) (void)sync_colors(r, ignored);
    if (want_ready) poll_ready(r, a, now);
    else if (!r.limits.dev_mode) a.fired = false;
}

void appearance_scripts_changed(Script& s) {
    auto& r = s.owner;
    if (!r.appearance) return;
    auto& a = runtime_of(r);
    std::string ignored;
    for (auto& c : a.characters) {
        if (std::none_of(c.overrides.begin(), c.overrides.end(), [&](const auto& o) { return o.script == &s; })) continue;
        c.dirty = true; // tried again while the character is busy or another one is controlled
        (void)reconcile_look(r, c, ignored);
    }
    if (std::any_of(a.colors.begin(), a.colors.end(), [&](const auto& c) { return c.script == &s; })) (void)sync_colors(r, ignored);
}

void cleanup_appearance(Script& s) {
    auto& r = s.owner;
    if (!r.appearance) return;
    auto& a = runtime_of(r);
    a.staged.erase(std::remove_if(a.staged.begin(), a.staged.end(), [&](const auto& e) { return e.script == &s; }), a.staged.end());
    std::string ignored;
    for (auto& c : a.characters) {
        const auto count = c.overrides.size();
        c.overrides.erase(std::remove_if(c.overrides.begin(), c.overrides.end(), [&](const auto& o) { return o.script == &s; }), c.overrides.end());
        if (c.overrides.size() == count) continue;
        c.dirty = true;
        (void)reconcile_look(r, c, ignored);
    }
    const auto count = a.colors.size();
    a.colors.erase(std::remove_if(a.colors.begin(), a.colors.end(), [&](const auto& c) { return c.script == &s; }), a.colors.end());
    if (a.colors.size() != count) (void)sync_colors(r, ignored);
}

bool is_material_color_active(const Script& s, uint64_t id) {
    const auto& a = s.owner.appearance;
    return a && std::any_of(a->colors.begin(), a->colors.end(), [&](const auto& c) { return c.script == &s && c.id == id; });
}
bool cancel_material_color(Script& s, uint64_t id) {
    if (!is_material_color_active(s, id)) return false;
    auto& a = runtime_of(s.owner);
    a.colors.erase(std::remove_if(a.colors.begin(), a.colors.end(), [&](const auto& c) { return c.script == &s && c.id == id; }), a.colors.end());
    std::string ignored;
    (void)sync_colors(s.owner, ignored); // when busy, the next polls put the game's colour back
    return true;
}

void push_appearance_ready(lua_State* L, Script& s) {
    const auto& a = s.owner.appearance;
    lua_createtable(L, a ? static_cast<int>(a->ready_parts.size()) : 0, 0);
    int n = 0;
    if (a) for (const auto& name : a->ready_parts) { lua_pushlstring(L, name.data(), name.size()); lua_rawseti(L, -2, ++n); }
}

// The game.appearance table is on top of the stack.
void add_appearance_functions(lua_State* L, Script& s) {
    const auto function = [](lua_State* state, const char* name, lua_CFunction fn) {
        lua_pushcfunction(state, fn);
        lua_setfield(state, -2, name);
    };
    const int api = s.manifest.lua_api;
    if (api >= 10) {
        function(L, "state", lua_state);
        function(L, "part_materials", lua_part_materials);
    }
    if (!s.changes_allowed || s.console) return;
    if (api >= 7) {
        function(L, "set_decoration", lua_set_decoration);
        function(L, "rebuild", lua_rebuild);
    }
    if (api >= 10) {
        function(L, "apply", lua_apply);
        function(L, "set_mesh_part", lua_set_mesh_part);
        function(L, "set_material_color", lua_set_material_color);
    }
}
} // namespace bsx::lua
