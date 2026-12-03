// SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0
#include "host_internal.hpp"
#include <algorithm>
#include <cmath>
#include <cstring>
#include <vector>

namespace bsx::lua {
namespace {
constexpr std::size_t bus_string_limit = 4096;
constexpr std::size_t bus_max_depth = 6;
constexpr std::size_t bus_max_entries = 64;
constexpr std::size_t bus_max_nodes = 256;
constexpr std::size_t bus_script_limit = 64;
constexpr std::size_t bus_total_limit = 512;
constexpr std::size_t bus_queue_limit = 256;
constexpr unsigned bus_max_call_depth = 4;

Script& self(lua_State* L) {
    void* ud = nullptr;
    lua_getallocf(L, &ud);
    return *static_cast<Script*>(ud);
}

bool valid_bus_name(std::string_view name) noexcept {
    if (name.empty() || name.size() > 64) return false;
    for (const char ch : name) {
        const auto c = static_cast<unsigned char>(ch);
        const bool ok = (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') ||
                        ch == '.' || ch == '_' || ch == '-' || ch == ':';
        if (!ok) return false;
    }
    return true;
}

std::string bus_name(lua_State* L, int idx) {
    luaL_checktype(L, idx, LUA_TSTRING);
    std::size_t len = 0;
    const char* p = lua_tolstring(L, idx, &len);
    std::string_view sv(p, len);
    if (!valid_bus_name(sv)) luaL_error(L, "invalid bus name: expected 1..64 of A-Z, a-z, 0-9, ., _, :, -");
    return std::string(sv);
}

bool copy_from_lua(lua_State* L, int index, std::size_t depth, std::size_t& nodes,
                   std::vector<const void*>& visiting, BusValue& out, std::string& error) {
    if (!lua_checkstack(L, 4)) { error = "bus Lua stack overflow"; return false; }
    if (++nodes > bus_max_nodes) { error = "bus value node limit"; return false; }
    const int abs = index > 0 ? index : lua_gettop(L) + index + 1;
    switch (lua_type(L, abs)) {
    case LUA_TNIL:
        out = BusValue{}; out.kind = BusValue::Nil; return true;
    case LUA_TBOOLEAN:
        out = BusValue{}; out.kind = BusValue::Bool; out.b = lua_toboolean(L, abs) != 0; return true;
    case LUA_TNUMBER: {
        const double v = lua_tonumber(L, abs);
        if (!std::isfinite(v)) { error = "bus number must be finite"; return false; }
        out = BusValue{}; out.kind = BusValue::Number; out.n = v; return true;
    }
    case LUA_TSTRING: {
        std::size_t len = 0;
        const char* p = lua_tolstring(L, abs, &len);
        if (len > bus_string_limit) { error = "bus string exceeds 4096 bytes"; return false; }
        out = BusValue{}; out.kind = BusValue::String; out.s.assign(p, len); return true;
    }
    case LUA_TTABLE: {
        if (depth >= bus_max_depth) { error = "bus table nesting limit"; return false; }
        const void* ptr = lua_topointer(L, abs);
        if (std::find(visiting.begin(), visiting.end(), ptr) != visiting.end()) {
            error = "bus table cycles are not allowed"; return false;
        }
        visiting.push_back(ptr);
        out = BusValue{}; out.kind = BusValue::Table;
        std::size_t count = 0;
        lua_pushnil(L);
        while (lua_next(L, abs) != 0) {
            if (++count > bus_max_entries) {
                lua_pop(L, 2); visiting.pop_back();
                error = "bus table entry limit (64)"; return false;
            }
            BusValue k, v;
            if (!copy_from_lua(L, -2, depth + 1, nodes, visiting, k, error) ||
                !copy_from_lua(L, -1, depth + 1, nodes, visiting, v, error)) {
                lua_pop(L, 2); visiting.pop_back();
                return false;
            }
            if (k.kind != BusValue::Number && k.kind != BusValue::String) {
                lua_pop(L, 2); visiting.pop_back();
                error = "bus table keys must be numbers or strings"; return false;
            }
            out.items.emplace_back(std::move(k), std::move(v));
            lua_pop(L, 1);
        }
        visiting.pop_back();
        return true;
    }
    default:
        error = "bus values may only contain nil, boolean, finite number, string, or plain tables";
        return false;
    }
}

BusValue serialize_lua(lua_State* L, int index) {
    BusValue out;
    if (lua_isnoneornil(L, index)) return out;
    char err_buf[256]{};
    bool ok = false;
    {
        std::size_t nodes = 0;
        std::vector<const void*> visiting;
        std::string error;
        ok = copy_from_lua(L, index, 0, nodes, visiting, out, error);
        if (!ok) {
            const std::size_t n = (std::min)(error.size(), sizeof(err_buf) - 1);
            if (n) std::memcpy(err_buf, error.data(), n);
        }
    }
    if (!ok) luaL_error(L, "%s", err_buf);
    return out;
}

void push_bus_value(lua_State* L, const BusValue& val) {
    if (!lua_checkstack(L, 4)) luaL_error(L, "bus Lua stack overflow");
    switch (val.kind) {
    case BusValue::Nil: lua_pushnil(L); break;
    case BusValue::Bool: lua_pushboolean(L, val.b ? 1 : 0); break;
    case BusValue::Number: lua_pushnumber(L, val.n); break;
    case BusValue::String: lua_pushlstring(L, val.s.data(), val.s.size()); break;
    case BusValue::Table:
        lua_createtable(L, 0, static_cast<int>(val.items.size()));
        for (const auto& [k, v] : val.items) {
            push_bus_value(L, k);
            push_bus_value(L, v);
            lua_rawset(L, -3);
        }
        break;
    }
}

bool serialize_lua_value_impl(lua_State* L, int index, BusValue& out, std::string& error) {
    out = BusValue{};
    if (lua_isnoneornil(L, index)) return true;
    std::size_t nodes = 0;
    std::vector<const void*> visiting;
    return copy_from_lua(L, index, 0, nodes, visiting, out, error);
}

struct BusSubCall {
    Script* script = nullptr;
    int ref = LUA_NOREF;
    const BusValue* payload = nullptr;
    std::string topic;
};

int bus_sub_body(lua_State* L) {
    const auto* c = static_cast<const BusSubCall*>(lua_touserdata(L, 1));
    lua_settop(L, 0);
    lua_rawgeti(L, LUA_REGISTRYINDEX, c->ref);
    push_bus_value(L, *c->payload);
    lua_pushlstring(L, c->topic.data(), c->topic.size());
    lua_call(L, 2, 0);
    return 0;
}

struct BusProvCall {
    Script* script = nullptr;
    int ref = LUA_NOREF;
    const BusValue* payload = nullptr;
    BusValue result;
    std::string serialize_error;
};

int bus_prov_body(lua_State* L) {
    auto* c = static_cast<BusProvCall*>(lua_touserdata(L, 1));
    lua_settop(L, 0);
    lua_rawgeti(L, LUA_REGISTRYINDEX, c->ref);
    push_bus_value(L, *c->payload);
    lua_call(L, 1, 1);
    std::size_t nodes = 0;
    std::vector<const void*> visiting;
    if (!copy_from_lua(L, -1, 0, nodes, visiting, c->result, c->serialize_error))
        lua_pop(L, 1);
    else
        lua_pop(L, 1);
    return 0;
}

int bus_on(lua_State* L) {
    auto& s = self(L);
    if (s.stopping) return luaL_error(L, "script is stopping");
    const auto topic = bus_name(L, 1);
    luaL_checktype(L, 2, LUA_TFUNCTION);
    const auto mine = std::count_if(s.owner.bus_subs.begin(), s.owner.bus_subs.end(),
        [&](const auto& sub) { return sub.script == &s; });
    if (static_cast<std::size_t>(mine) >= bus_script_limit || s.owner.bus_subs.size() >= bus_total_limit)
        return luaL_error(L, "bus subscription limit");
    lua_pushvalue(L, 2);
    const int ref = luaL_ref(L, LUA_REGISTRYINDEX);
    const uint64_t id = s.next_handle_id++;
    s.owner.bus_subs.push_back({&s, s.generation, id, topic, ref});
    push_lua_handle(L, s, HandleRef::cb_bus_sub, id);
    return 1;
}

int bus_emit(lua_State* L) {
    auto& s = self(L);
    if (s.stopping) return luaL_error(L, "script is stopping");
    const auto topic = bus_name(L, 1);
    auto payload = serialize_lua(L, 2);
    if (s.owner.bus_queue.size() >= bus_queue_limit) {
        lua_pushnil(L);
        lua_pushliteral(L, "bus message queue full");
        return 2;
    }
    const auto subscribers = std::count_if(s.owner.bus_subs.begin(), s.owner.bus_subs.end(),
        [&](const auto& sub) {
            return sub.topic == topic && sub.script->state == "on" && sub.script->generation == sub.generation &&
                   !sub.script->paused.load(std::memory_order_relaxed);
        });
    s.owner.bus_queue.push_back({topic, std::move(payload), &s, s.generation});
    lua_pushnumber(L, static_cast<double>(subscribers));
    return 1;
}

int bus_provide(lua_State* L) {
    auto& s = self(L);
    if (s.stopping) return luaL_error(L, "script is stopping");
    const auto name = bus_name(L, 1);
    luaL_checktype(L, 2, LUA_TFUNCTION);
    const auto existing = std::find_if(s.owner.bus_providers.begin(), s.owner.bus_providers.end(),
        [&](const auto& p) { return p.name == name; });
    if (existing != s.owner.bus_providers.end()) {
        lua_pushnil(L);
        lua_pushliteral(L, "bus provider already registered");
        return 2;
    }
    const auto mine = std::count_if(s.owner.bus_providers.begin(), s.owner.bus_providers.end(),
        [&](const auto& p) { return p.script == &s; });
    if (static_cast<std::size_t>(mine) >= bus_script_limit || s.owner.bus_providers.size() >= bus_total_limit)
        return luaL_error(L, "bus provider limit");
    lua_pushvalue(L, 2);
    const int ref = luaL_ref(L, LUA_REGISTRYINDEX);
    const uint64_t id = s.next_handle_id++;
    s.owner.bus_providers.push_back({&s, s.generation, id, name, ref});
    push_lua_handle(L, s, HandleRef::cb_bus_provider, id);
    return 1;
}

int bus_call(lua_State* L) {
    auto& caller = self(L);
    if (caller.stopping) return luaL_error(L, "script is stopping");
    if (std::this_thread::get_id() != caller.owner.game_thread) {
        lua_pushboolean(L, 0);
        lua_pushliteral(L, "bsx.bus.call requires the game thread");
        return 2;
    }
    const auto name = bus_name(L, 1);
    const auto payload = serialize_lua(L, 2);
    if (caller.owner.bus_call_depth >= bus_max_call_depth) {
        lua_pushboolean(L, 0);
        lua_pushliteral(L, "bus call depth limit");
        return 2;
    }
    Script* target = nullptr;
    uint64_t target_gen = 0;
    int ref = LUA_NOREF;
    for (const auto& p : caller.owner.bus_providers) {
        if (p.name == name) {
            target = p.script;
            target_gen = p.generation;
            ref = p.ref;
            break;
        }
    }
    if (!target || target->generation != target_gen || target->state != "on" || !target->L) {
        lua_pushboolean(L, 0);
        lua_pushliteral(L, "unknown bus provider");
        return 2;
    }
    if (target->stopping || target->paused || target->call_active) {
        lua_pushboolean(L, 0);
        lua_pushliteral(L, "reentrant or unavailable bus provider");
        return 2;
    }
    BusValue result;
    bool ran = false;
    std::string fail_msg;
    {
        struct DepthGuard {
            unsigned& d;
            explicit DepthGuard(unsigned& v) : d(v) { ++d; }
            ~DepthGuard() { --d; }
        } depth_guard(caller.owner.bus_call_depth);

        BusProvCall call{target, ref, &payload, {}, {}};
        std::string run_err;
        if (!target->run_protected(bus_prov_body, &call, &run_err)) {
            fail_msg = std::move(run_err);
        } else if (!call.serialize_error.empty()) {
            fail_msg = std::move(call.serialize_error);
        } else {
            result = std::move(call.result);
            ran = true;
        }
    }
    if (!ran) {
        lua_pushboolean(L, 0);
        lua_pushlstring(L, fail_msg.data(), fail_msg.size());
        return 2;
    }
    lua_pushboolean(L, 1);
    push_bus_value(L, result);
    return 2;
}

struct ModExportCall {
    Script* script = nullptr;
    int ref = LUA_NOREF;
    const std::vector<BusValue>* args = nullptr;
    std::vector<BusValue> results;
    std::string serialize_error;
};

int mod_export_body(lua_State* L) {
    auto* c = static_cast<ModExportCall*>(lua_touserdata(L, 1));
    lua_settop(L, 0);
    lua_rawgeti(L, LUA_REGISTRYINDEX, c->ref);
    for (const auto& a : *c->args) push_bus_value(L, a);
    lua_call(L, static_cast<int>(c->args->size()), LUA_MULTRET);
    const int nret = (std::min)(lua_gettop(L), 4);
    c->results.reserve(static_cast<std::size_t>(nret));
    for (int i = 1; i <= nret; ++i) {
        BusValue v;
        std::size_t nodes = 0;
        std::vector<const void*> visiting;
        if (!copy_from_lua(L, i, 0, nodes, visiting, v, c->serialize_error)) {
            lua_settop(L, 0);
            return 0;
        }
        c->results.push_back(std::move(v));
    }
    lua_settop(L, 0);
    return 0;
}

int mod_proxy_call(lua_State* L) {
    auto& caller = self(L);
    if (caller.stopping) return luaL_error(L, "script is stopping");
    if (std::this_thread::get_id() != caller.owner.game_thread) {
        lua_pushnil(L);
        lua_pushliteral(L, "exported mod calls require the game thread");
        return 2;
    }
    std::size_t flen = 0, nlen = 0;
    const char* fp = lua_tolstring(L, lua_upvalueindex(1), &flen);
    const char* np = lua_tolstring(L, lua_upvalueindex(2), &nlen);
    const std::string_view folder(fp ? fp : "", flen);
    const std::string_view name(np ? np : "", nlen);
    if (caller.owner.mod_call_depth >= bus_max_call_depth) {
        lua_pushnil(L);
        lua_pushliteral(L, "mod call depth limit");
        return 2;
    }
    Script* target = nullptr;
    uint64_t target_gen = 0;
    int ref = LUA_NOREF;
    for (const auto& ex : caller.owner.mod_exports) {
        if (ex.script && ex.script->folder == folder && ex.name == name) {
            target = ex.script;
            target_gen = ex.generation;
            ref = ex.ref;
            break;
        }
    }
    if (!target || target->generation != target_gen || target->state != "on" || !target->L) {
        lua_pushnil(L);
        lua_pushliteral(L, "mod export unavailable");
        return 2;
    }
    if (target->stopping || target->paused || target->call_active) {
        lua_pushnil(L);
        lua_pushliteral(L, "reentrant or unavailable mod export");
        return 2;
    }
    const int argc = (std::min)(lua_gettop(L), 4);
    std::vector<BusValue> args;
    args.reserve(static_cast<std::size_t>(argc));
    for (int i = 1; i <= argc; ++i) {
        BusValue v;
        std::string err;
        if (!serialize_lua_value_impl(L, i, v, err)) {
            lua_pushnil(L);
            lua_pushlstring(L, err.data(), err.size());
            return 2;
        }
        args.push_back(std::move(v));
    }
    std::vector<BusValue> results;
    bool ran = false;
    std::string fail_msg;
    {
        struct DepthGuard {
            unsigned& d;
            explicit DepthGuard(unsigned& v) : d(v) { ++d; }
            ~DepthGuard() { --d; }
        } depth_guard(caller.owner.mod_call_depth);

        ModExportCall call{target, ref, &args, {}, {}};
        std::string run_err;
        if (!target->run_protected(mod_export_body, &call, &run_err)) {
            fail_msg = std::move(run_err);
        } else if (!call.serialize_error.empty()) {
            fail_msg = std::move(call.serialize_error);
        } else {
            results = std::move(call.results);
            ran = true;
        }
    }
    if (!ran) {
        lua_pushnil(L);
        lua_pushlstring(L, fail_msg.data(), fail_msg.size());
        return 2;
    }
    if (results.empty()) return 0;
    for (const auto& r : results) push_bus_value(L, r);
    return static_cast<int>(results.size());
}

int mod_export(lua_State* L) {
    auto& s = self(L);
    if (s.stopping) return luaL_error(L, "script is stopping");
    const auto name = bus_name(L, 1);
    luaL_checktype(L, 2, LUA_TFUNCTION);
    const auto existing = std::find_if(s.owner.mod_exports.begin(), s.owner.mod_exports.end(),
        [&](const auto& ex) { return ex.script == &s && ex.name == name; });
    if (existing != s.owner.mod_exports.end()) {
        lua_pushnil(L);
        lua_pushliteral(L, "export already registered");
        return 2;
    }
    const auto mine = std::count_if(s.owner.mod_exports.begin(), s.owner.mod_exports.end(),
        [&](const auto& ex) { return ex.script == &s; });
    if (static_cast<std::size_t>(mine) >= bus_script_limit || s.owner.mod_exports.size() >= bus_total_limit)
        return luaL_error(L, "mod export limit");
    lua_pushvalue(L, 2);
    const int ref = luaL_ref(L, LUA_REGISTRYINDEX);
    const uint64_t id = s.next_handle_id++;
    s.owner.mod_exports.push_back({&s, s.generation, id, name, ref});
    push_lua_handle(L, s, HandleRef::cb_mod_export, id);
    return 1;
}

int mods_list(lua_State* L) {
    auto& s = self(L);
    lua_newtable(L);
    int arr_idx = 1;
    for (const auto& sc : s.owner.scripts) {
        if (!sc || sc->state != "on" || sc->stopping || sc->paused) continue;
        lua_createtable(L, 0, 5);
        lua_pushlstring(L, sc->folder.data(), sc->folder.size()); lua_setfield(L, -2, "folder");
        lua_pushlstring(L, sc->manifest.name.data(), sc->manifest.name.size()); lua_setfield(L, -2, "name");
        lua_pushlstring(L, sc->manifest.version.data(), sc->manifest.version.size()); lua_setfield(L, -2, "version");
        lua_pushlstring(L, sc->state.data(), sc->state.size()); lua_setfield(L, -2, "state");
        lua_newtable(L);
        int exp_idx = 1;
        for (const auto& ex : s.owner.mod_exports) {
            if (ex.script == sc.get() && ex.generation == sc->generation) {
                lua_pushlstring(L, ex.name.data(), ex.name.size());
                lua_rawseti(L, -2, exp_idx++);
            }
        }
        lua_setfield(L, -2, "exports");
        lua_rawseti(L, -2, arr_idx++);
    }
    return 1;
}

int mods_get(lua_State* L) {
    auto& s = self(L);
    std::size_t len = 0;
    const char* raw = luaL_checklstring(L, 1, &len);
    if (len == 0 || len > 128) {
        lua_pushnil(L);
        lua_pushliteral(L, "invalid mod folder name");
        return 2;
    }
    const std::string_view folder(raw, len);
    Script* target = nullptr;
    for (const auto& sc : s.owner.scripts) {
        if (sc && sc->folder == folder) { target = sc.get(); break; }
    }
    if (!target || target->state != "on" || target->stopping || target->paused || !target->L) {
        lua_pushnil(L);
        const std::string msg = "mod '" + std::string(folder) + "' is not active";
        lua_pushlstring(L, msg.data(), msg.size());
        return 2;
    }
    lua_newtable(L);
    for (const auto& ex : s.owner.mod_exports) {
        if (ex.script == target && ex.generation == target->generation) {
            lua_pushlstring(L, target->folder.data(), target->folder.size());
            lua_pushlstring(L, ex.name.data(), ex.name.size());
            lua_pushcclosure(L, mod_proxy_call, 2);
            lua_setfield(L, -2, ex.name.c_str());
        }
    }
    return 1;
}
} // namespace

bool serialize_lua_value(lua_State* L, int idx, BusValue& out, std::string& error) {
    return serialize_lua_value_impl(L, idx, out, error);
}

void push_serialized_value(lua_State* L, const BusValue& v) {
    push_bus_value(L, v);
}

void setup_bus_module(lua_State* L, int bsx_table) {
    const int abs = bsx_table > 0 ? bsx_table : lua_gettop(L) + bsx_table + 1;
    lua_newtable(L);
    lua_pushcfunction(L, bus_on); lua_setfield(L, -2, "on");
    lua_pushcfunction(L, bus_emit); lua_setfield(L, -2, "emit");
    lua_pushcfunction(L, bus_provide); lua_setfield(L, -2, "provide");
    lua_pushcfunction(L, bus_call); lua_setfield(L, -2, "call");
    lua_setfield(L, abs, "bus");
    lua_pushcfunction(L, mod_export); lua_setfield(L, abs, "export");
    lua_newtable(L);
    lua_pushcfunction(L, mods_list); lua_setfield(L, -2, "list");
    lua_pushcfunction(L, mods_get); lua_setfield(L, -2, "get");
    lua_setfield(L, abs, "mods");
}

void deliver_bus_events(Runtime& runtime) {
    if (runtime.bus_queue.empty()) return;
    std::vector<Runtime::BusMessage> batch;
    batch.swap(runtime.bus_queue);
    for (const auto& msg : batch) {
        const auto subs = runtime.bus_subs; // snapshot against cancel/add during dispatch
        for (const auto& sub : subs) {
            if (!sub.script || sub.script->generation != sub.generation || sub.script->state != "on" ||
                sub.script->paused.load(std::memory_order_relaxed) || !sub.script->L)
                continue;
            if (sub.topic != msg.topic) continue;
            if (!is_bus_handle_active(*sub.script, HandleRef::cb_bus_sub, sub.handle_id)) continue;
            BusSubCall call{sub.script, sub.ref, &msg.payload, msg.topic};
            (void)sub.script->run_protected(bus_sub_body, &call, nullptr);
        }
    }
}

bool cancel_bus_handle(Script& s, HandleRef::Kind kind, uint64_t id) {
    if (kind == HandleRef::cb_bus_sub) {
        auto& subs = s.owner.bus_subs;
        for (auto it = subs.begin(); it != subs.end(); ++it) {
            if (it->script == &s && it->generation == s.generation && it->handle_id == id) {
                if (s.L && !s.stopping && it->ref != LUA_NOREF)
                    luaL_unref(s.L, LUA_REGISTRYINDEX, it->ref);
                subs.erase(it);
                return true;
            }
        }
        return false;
    }
    if (kind == HandleRef::cb_bus_provider) {
        auto& provs = s.owner.bus_providers;
        for (auto it = provs.begin(); it != provs.end(); ++it) {
            if (it->script == &s && it->generation == s.generation && it->handle_id == id) {
                if (s.L && !s.stopping && it->ref != LUA_NOREF)
                    luaL_unref(s.L, LUA_REGISTRYINDEX, it->ref);
                provs.erase(it);
                return true;
            }
        }
        return false;
    }
    if (kind == HandleRef::cb_mod_export) {
        auto& exs = s.owner.mod_exports;
        for (auto it = exs.begin(); it != exs.end(); ++it) {
            if (it->script == &s && it->generation == s.generation && it->id == id) {
                if (s.L && !s.stopping && it->ref != LUA_NOREF)
                    luaL_unref(s.L, LUA_REGISTRYINDEX, it->ref);
                exs.erase(it);
                return true;
            }
        }
        return false;
    }
    return false;
}

bool is_bus_handle_active(const Script& s, HandleRef::Kind kind, uint64_t id) noexcept {
    if (kind == HandleRef::cb_bus_sub) {
        for (const auto& sub : s.owner.bus_subs)
            if (sub.script == &s && sub.generation == s.generation && sub.handle_id == id) return true;
    } else if (kind == HandleRef::cb_bus_provider) {
        for (const auto& p : s.owner.bus_providers)
            if (p.script == &s && p.generation == s.generation && p.handle_id == id) return true;
    } else if (kind == HandleRef::cb_mod_export) {
        for (const auto& ex : s.owner.mod_exports)
            if (ex.script == &s && ex.generation == s.generation && ex.id == id) return true;
    }
    return false;
}

void cleanup_bus(Script& s) {
    auto& subs = s.owner.bus_subs;
    for (auto it = subs.begin(); it != subs.end();) {
        if (it->script == &s) {
            if (s.L && it->ref != LUA_NOREF) luaL_unref(s.L, LUA_REGISTRYINDEX, it->ref);
            it = subs.erase(it);
        } else ++it;
    }
    auto& provs = s.owner.bus_providers;
    for (auto it = provs.begin(); it != provs.end();) {
        if (it->script == &s) {
            if (s.L && it->ref != LUA_NOREF) luaL_unref(s.L, LUA_REGISTRYINDEX, it->ref);
            it = provs.erase(it);
        } else ++it;
    }
    auto& exs = s.owner.mod_exports;
    for (auto it = exs.begin(); it != exs.end();) {
        if (it->script == &s) {
            if (s.L && it->ref != LUA_NOREF) luaL_unref(s.L, LUA_REGISTRYINDEX, it->ref);
            it = exs.erase(it);
        } else ++it;
    }
}
} // namespace bsx::lua
