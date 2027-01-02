// SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0
#include "host_internal.hpp"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

namespace bsx::lua {
namespace {
constexpr std::size_t bus_string_limit = BSX_LUA_BUS_MAX_STRING_BYTES;
constexpr std::size_t bus_max_depth = BSX_LUA_BUS_MAX_DEPTH;
constexpr std::size_t bus_max_entries = BSX_LUA_BUS_MAX_TABLE_ENTRIES;
// The payload itself, and each key and each value in its tables.
constexpr std::size_t bus_max_nodes = 2 * BSX_LUA_BUS_MAX_TOTAL_ENTRIES + 2;
static_assert(bus_max_nodes == 256);
constexpr std::size_t bus_script_limit = 64;
constexpr std::size_t bus_total_limit = 512;
// Per sender, so one noisy script can't use up the room of the others.
constexpr std::size_t bus_queue_limit = 256;
constexpr std::size_t bus_queue_bytes = 1024 * 1024;
constexpr std::size_t bus_queue_total_limit = 4096;
constexpr std::size_t bus_queue_total_bytes = 8 * 1024 * 1024;
constexpr std::size_t bus_loss_limit = 64; // topics with a reason, for the log; one more line counts the rest
constexpr auto bus_loss_time = std::chrono::seconds(10); // between two lines for the same topic and reason
constexpr int bus_plain_values = 4; // arguments and results of an exported function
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

// Host memory a queued value holds; it is outside the script's own memory cap.
std::size_t bus_value_bytes(const BusValue& v) noexcept {
    std::size_t n = sizeof(BusValue) + v.s.size();
    for (const auto& [key, value] : v.items) n += bus_value_bytes(key) + bus_value_bytes(value);
    return n;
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
    const std::string* sender = nullptr;
};

int bus_sub_body(lua_State* L) {
    const auto* c = static_cast<const BusSubCall*>(lua_touserdata(L, 1));
    lua_settop(L, 0);
    lua_rawgeti(L, LUA_REGISTRYINDEX, c->ref);
    push_bus_value(L, *c->payload);
    lua_pushlstring(L, c->topic.data(), c->topic.size());
    if (c->sender && !c->sender->empty()) lua_pushlstring(L, c->sender->data(), c->sender->size());
    else lua_pushnil(L);
    lua_call(L, 3, 0);
    return 0;
}

// bsx.mods.caller() inside a provider or an exported function.
struct CallerGuard {
    Script& target;
    const std::string* previous;
    CallerGuard(Script& t, const Script& caller) noexcept : target(t), previous(t.bus_caller) { t.bus_caller = &caller.folder; }
    ~CallerGuard() { target.bus_caller = previous; }
    CallerGuard(const CallerGuard&) = delete;
    CallerGuard& operator=(const CallerGuard&) = delete;
};

struct BusProvCall {
    Script* script = nullptr;
    int ref = LUA_NOREF;
    const BusValue* payload = nullptr;
    const std::string* caller = nullptr;
    BusValue result;
    std::string serialize_error;
};

int bus_prov_body(lua_State* L) {
    auto* c = static_cast<BusProvCall*>(lua_touserdata(L, 1));
    lua_settop(L, 0);
    lua_rawgeti(L, LUA_REGISTRYINDEX, c->ref);
    push_bus_value(L, *c->payload);
    lua_pushlstring(L, c->caller->data(), c->caller->size());
    lua_call(L, 2, 1);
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
    const auto bytes = bus_value_bytes(payload);
    if (s.bus_queued >= bus_queue_limit || s.bus_queued_bytes + bytes > bus_queue_bytes ||
        s.owner.bus_queue.size() >= bus_queue_total_limit || s.owner.bus_queue_bytes + bytes > bus_queue_total_bytes) {
        ++s.bus_dropped;
        lua_pushnil(L);
        lua_pushliteral(L, "bus message queue full");
        return 2;
    }
    const auto subscribers = std::count_if(s.owner.bus_subs.begin(), s.owner.bus_subs.end(),
        [&](const auto& sub) {
            return sub.topic == topic && sub.script->state == "on" && sub.script->generation == sub.generation &&
                   !sub.script->paused.load(std::memory_order_relaxed);
        });
    std::ptrdiff_t native_subscribers = 0;
    {
        Watchdog::HostPause pause(s.owner.watchdog);
        std::lock_guard<std::mutex> lock(s.owner.native_bus_mutex);
        native_subscribers = std::count_if(s.owner.native_bus_subs.begin(), s.owner.native_bus_subs.end(),
            [&](const Runtime::NativeBusSub& sub) {
                if (sub.is_prefix) {
                    return topic.size() > sub.filter.size() &&
                           topic.compare(0, sub.filter.size(), sub.filter) == 0;
                }
                return topic == sub.filter;
            });
    }
    s.owner.bus_queue.push_back({topic, std::move(payload), &s, s.generation, s.folder, bytes});
    s.owner.bus_queue_bytes += bytes;
    ++s.bus_queued;
    s.bus_queued_bytes += bytes;
    lua_pushnumber(L, static_cast<double>(subscribers + native_subscribers));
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

        BusProvCall call{target, ref, &payload, &caller.folder, {}, {}};
        CallerGuard caller_guard(*target, caller);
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
    int returned = 0;
};

int mod_export_body(lua_State* L) {
    auto* c = static_cast<ModExportCall*>(lua_touserdata(L, 1));
    lua_settop(L, 0);
    lua_rawgeti(L, LUA_REGISTRYINDEX, c->ref);
    for (const auto& a : *c->args) push_bus_value(L, a);
    lua_call(L, static_cast<int>(c->args->size()), LUA_MULTRET);
    c->returned = lua_gettop(L);
    const int nret = (std::min)(c->returned, bus_plain_values);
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
    const int passed = lua_gettop(L);
    const int argc = (std::min)(passed, bus_plain_values);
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
    int returned = 0;
    bool ran = false;
    std::string fail_msg;
    {
        struct DepthGuard {
            unsigned& d;
            explicit DepthGuard(unsigned& v) : d(v) { ++d; }
            ~DepthGuard() { --d; }
        } depth_guard(caller.owner.mod_call_depth);

        ModExportCall call{target, ref, &args, {}, {}, 0};
        CallerGuard caller_guard(*target, caller);
        std::string run_err;
        if (!target->run_protected(mod_export_body, &call, &run_err)) {
            fail_msg = std::move(run_err);
        } else if (!call.serialize_error.empty()) {
            fail_msg = std::move(call.serialize_error);
        } else {
            results = std::move(call.results);
            returned = call.returned;
            ran = true;
        }
    }
    if (passed > bus_plain_values || returned > bus_plain_values) {
        for (auto& ex : caller.owner.mod_exports) {
            if (ex.script != target || ex.generation != target_gen || ex.name != name || ex.warned) continue;
            ex.warned = true; // once for each registration
            caller.owner.log(BSX_LOG_WARN, "[" + caller.folder + "] " + std::string(folder) + "." + std::string(name) +
                ": exported functions carry " + std::to_string(bus_plain_values) + " arguments and " +
                std::to_string(bus_plain_values) + " results; " + std::to_string(passed) + " passed and " +
                std::to_string(returned) + " returned, the rest were left out (use a table)");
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

int mods_caller(lua_State* L) {
    const auto& s = self(L);
    if (!s.bus_caller) { lua_pushnil(L); return 1; }
    lua_pushlstring(L, s.bus_caller->data(), s.bus_caller->size());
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

bool parse_bus_filter(std::string_view raw, std::string& out_filter, bool& out_is_prefix) noexcept {
    if (raw.empty() || raw.size() > BSX_LUA_BUS_MAX_TOPIC) return false;
    if (raw.size() >= 3 && raw[raw.size() - 2] == '.' && raw[raw.size() - 1] == '*') {
        const auto prefix_base = raw.substr(0, raw.size() - 2);
        if (!valid_bus_name(prefix_base)) return false;
        out_filter.assign(raw.data(), raw.size() - 1); // retains trailing '.'
        out_is_prefix = true;
        return true;
    }
    if (!valid_bus_name(raw)) return false;
    out_filter.assign(raw.data(), raw.size());
    out_is_prefix = false;
    return true;
}

bool native_filter_matches(const Runtime::NativeBusSub& sub, std::string_view topic) noexcept {
    if (sub.is_prefix) {
        return topic.size() > sub.filter.size() &&
               topic.compare(0, sub.filter.size(), sub.filter) == 0;
    }
    return topic == sub.filter;
}

void append_utf8_cp(std::string& out, uint32_t cp) {
    if (cp <= 0x7Fu) {
        out.push_back(static_cast<char>(cp));
    } else if (cp <= 0x7FFu) {
        out.push_back(static_cast<char>(0xC0u | (cp >> 6)));
        out.push_back(static_cast<char>(0x80u | (cp & 0x3Fu)));
    } else if (cp <= 0xFFFFu) {
        out.push_back(static_cast<char>(0xE0u | (cp >> 12)));
        out.push_back(static_cast<char>(0x80u | ((cp >> 6) & 0x3Fu)));
        out.push_back(static_cast<char>(0x80u | (cp & 0x3Fu)));
    } else {
        out.push_back(static_cast<char>(0xF0u | (cp >> 18)));
        out.push_back(static_cast<char>(0x80u | ((cp >> 12) & 0x3Fu)));
        out.push_back(static_cast<char>(0x80u | ((cp >> 6) & 0x3Fu)));
        out.push_back(static_cast<char>(0x80u | (cp & 0x3Fu)));
    }
}

constexpr char long_string[] = "a text is longer than 4096 bytes";
constexpr char deep_tables[] = "tables are nested more than 6 deep";
constexpr char many_entries[] = "a list or object has more than 64 entries";
constexpr char many_values[] = "the lists and objects together have more than 127 entries";
constexpr char long_json[] = "the JSON is longer than 65536 bytes";
constexpr char bad_json[] = "the text isn't valid JSON";

// Remembers a lost message for the log. Call it with native_bus_mutex held; deliver_bus_events() writes the lines.
void note_native_loss(Runtime& r, std::string_view topic, const char* why) {
    static constexpr char rest[] = "too many topics to name each";
    auto& losses = r.native_bus_losses;
    const auto counted = [&] {
        for (auto& loss : losses) if (loss.topic == topic && loss.why == why) { ++loss.count; return true; }
        return false;
    };
    if (counted()) return;
    if (losses.size() >= bus_loss_limit) { topic = "other topics"; why = rest; if (counted()) return; }
    losses.push_back({std::string(topic), why, 1, {}});
}

struct NativeJsonReader {
    const char* data = nullptr;
    std::size_t size = 0;
    std::size_t pos = 0;
    std::size_t nodes = 0;
    const char* why = nullptr; // the limit that stopped it; null for text that isn't valid JSON

    bool over(const char* limit) noexcept { why = limit; return false; }

    void skip_ws() noexcept {
        while (pos < size) {
            const char c = data[pos];
            if (c == ' ' || c == '\t' || c == '\r' || c == '\n') ++pos;
            else break;
        }
    }

    bool parse_hex4(uint32_t& out) noexcept {
        if (pos + 4 > size) return false;
        uint32_t v = 0;
        for (int i = 0; i < 4; ++i) {
            const unsigned char c = static_cast<unsigned char>(data[pos + i]);
            v <<= 4;
            if (c >= '0' && c <= '9') v |= (c - '0');
            else if (c >= 'a' && c <= 'f') v |= (c - 'a' + 10);
            else if (c >= 'A' && c <= 'F') v |= (c - 'A' + 10);
            else return false;
        }
        pos += 4;
        out = v;
        return true;
    }

    bool parse_string(std::string& out) {
        if (pos >= size || data[pos] != '"') return false;
        ++pos;
        out.clear();
        while (pos < size) {
            const unsigned char c = static_cast<unsigned char>(data[pos++]);
            if (c == '"') return true;
            if (c < 0x20u) return false;
            if (c != '\\') {
                if (out.size() + 1 > bus_string_limit) return over(long_string);
                out.push_back(static_cast<char>(c));
                continue;
            }
            if (pos >= size) return false;
            const char esc = data[pos++];
            switch (esc) {
            case '"':  if (out.size() + 1 > bus_string_limit) return over(long_string); out.push_back('"'); break;
            case '\\': if (out.size() + 1 > bus_string_limit) return over(long_string); out.push_back('\\'); break;
            case '/':  if (out.size() + 1 > bus_string_limit) return over(long_string); out.push_back('/'); break;
            case 'b':  if (out.size() + 1 > bus_string_limit) return over(long_string); out.push_back('\b'); break;
            case 'f':  if (out.size() + 1 > bus_string_limit) return over(long_string); out.push_back('\f'); break;
            case 'n':  if (out.size() + 1 > bus_string_limit) return over(long_string); out.push_back('\n'); break;
            case 'r':  if (out.size() + 1 > bus_string_limit) return over(long_string); out.push_back('\r'); break;
            case 't':  if (out.size() + 1 > bus_string_limit) return over(long_string); out.push_back('\t'); break;
            case 'u': {
                uint32_t cp = 0;
                if (!parse_hex4(cp)) return false;
                if (cp >= 0xD800u && cp <= 0xDBFFu) {
                    if (pos + 2 > size || data[pos] != '\\' || data[pos + 1] != 'u') return false;
                    pos += 2;
                    uint32_t low = 0;
                    if (!parse_hex4(low) || low < 0xDC00u || low > 0xDFFFu) return false;
                    cp = 0x10000u + (((cp - 0xD800u) << 10) | (low - 0xDC00u));
                } else if (cp >= 0xDC00u && cp <= 0xDFFFu) {
                    return false;
                }
                std::string encoded;
                append_utf8_cp(encoded, cp);
                if (out.size() + encoded.size() > bus_string_limit) return over(long_string);
                out.append(encoded);
                break;
            }
            default:
                return false;
            }
        }
        return false;
    }

    bool parse_value(std::size_t depth, BusValue& out) {
        if (++nodes > bus_max_nodes) return over(many_values);
        skip_ws();
        if (pos >= size) return false;
        const char c = data[pos];
        if (c == 'n') {
            if (pos + 4 <= size && std::string_view(data + pos, 4) == "null") {
                pos += 4;
                out = BusValue{};
                out.kind = BusValue::Nil;
                return true;
            }
            return false;
        }
        if (c == 't') {
            if (pos + 4 <= size && std::string_view(data + pos, 4) == "true") {
                pos += 4;
                out = BusValue{};
                out.kind = BusValue::Bool;
                out.b = true;
                return true;
            }
            return false;
        }
        if (c == 'f') {
            if (pos + 5 <= size && std::string_view(data + pos, 5) == "false") {
                pos += 5;
                out = BusValue{};
                out.kind = BusValue::Bool;
                out.b = false;
                return true;
            }
            return false;
        }
        if (c == '"') {
            out = BusValue{};
            out.kind = BusValue::String;
            return parse_string(out.s);
        }
        if (c == '[') {
            if (depth >= bus_max_depth) return over(deep_tables);
            ++pos;
            out = BusValue{};
            out.kind = BusValue::Table;
            skip_ws();
            if (pos < size && data[pos] == ']') { ++pos; return true; }
            std::size_t count = 0;
            while (pos < size) {
                if (++count > bus_max_entries) return over(many_entries);
                if (++nodes > bus_max_nodes) return over(many_values);
                BusValue k;
                k.kind = BusValue::Number;
                k.n = static_cast<double>(count);
                BusValue v;
                if (!parse_value(depth + 1, v)) return false;
                out.items.emplace_back(std::move(k), std::move(v));
                skip_ws();
                if (pos < size && data[pos] == ',') { ++pos; continue; }
                if (pos < size && data[pos] == ']') { ++pos; return true; }
                return false;
            }
            return false;
        }
        if (c == '{') {
            if (depth >= bus_max_depth) return over(deep_tables);
            ++pos;
            out = BusValue{};
            out.kind = BusValue::Table;
            skip_ws();
            if (pos < size && data[pos] == '}') { ++pos; return true; }
            std::size_t count = 0;
            while (pos < size) {
                if (++count > bus_max_entries) return over(many_entries);
                if (++nodes > bus_max_nodes) return over(many_values);
                skip_ws();
                BusValue k;
                k.kind = BusValue::String;
                if (!parse_string(k.s)) return false;
                skip_ws();
                if (pos >= size || data[pos] != ':') return false;
                ++pos;
                BusValue v;
                if (!parse_value(depth + 1, v)) return false;
                out.items.emplace_back(std::move(k), std::move(v));
                skip_ws();
                if (pos < size && data[pos] == ',') { ++pos; continue; }
                if (pos < size && data[pos] == '}') { ++pos; return true; }
                return false;
            }
            return false;
        }
        if (c == '-' || (c >= '0' && c <= '9')) {
            const std::size_t start = pos;
            if (data[pos] == '-') ++pos;
            if (pos >= size) return false;
            if (data[pos] == '0') {
                ++pos;
                if (pos < size && data[pos] >= '0' && data[pos] <= '9') return false;
            } else if (data[pos] >= '1' && data[pos] <= '9') {
                while (pos < size && data[pos] >= '0' && data[pos] <= '9') ++pos;
            } else {
                return false;
            }
            if (pos < size && data[pos] == '.') {
                ++pos;
                if (pos >= size || data[pos] < '0' || data[pos] > '9') return false;
                while (pos < size && data[pos] >= '0' && data[pos] <= '9') ++pos;
            }
            if (pos < size && (data[pos] == 'e' || data[pos] == 'E')) {
                ++pos;
                if (pos < size && (data[pos] == '+' || data[pos] == '-')) ++pos;
                if (pos >= size || data[pos] < '0' || data[pos] > '9') return false;
                while (pos < size && data[pos] >= '0' && data[pos] <= '9') ++pos;
            }
            const std::string num_str(data + start, pos - start);
            char* end_p = nullptr;
            const double val = std::strtod(num_str.c_str(), &end_p);
            if (!end_p || end_p != num_str.c_str() + num_str.size() || !std::isfinite(val)) return false;
            out = BusValue{};
            out.kind = BusValue::Number;
            out.n = val;
            return true;
        }
        return false;
    }
};

// Null when it worked, else the reason.
const char* parse_json_to_bus_value(std::string_view src, BusValue& out) {
    NativeJsonReader reader{src.data(), src.size()};
    if (!reader.parse_value(0, out)) return reader.why ? reader.why : bad_json;
    reader.skip_ws();
    return reader.pos == reader.size ? nullptr : bad_json;
}

bool append_json_bytes(std::string& out, std::string_view sv) {
    if (out.size() + sv.size() > BSX_LUA_BUS_MAX_JSON_BYTES) return false;
    out.append(sv);
    return true;
}

bool append_json_char(std::string& out, char c) {
    if (out.size() + 1 > BSX_LUA_BUS_MAX_JSON_BYTES) return false;
    out.push_back(c);
    return true;
}

bool append_json_string(std::string& out, std::string_view s) {
    if (!append_json_char(out, '"')) return false;
    for (unsigned char c : s) {
        switch (c) {
        case '"':  if (!append_json_bytes(out, "\\\"")) return false; break;
        case '\\': if (!append_json_bytes(out, "\\\\")) return false; break;
        case '\b': if (!append_json_bytes(out, "\\b"))  return false; break;
        case '\f': if (!append_json_bytes(out, "\\f"))  return false; break;
        case '\n': if (!append_json_bytes(out, "\\n"))  return false; break;
        case '\r': if (!append_json_bytes(out, "\\r"))  return false; break;
        case '\t': if (!append_json_bytes(out, "\\t"))  return false; break;
        default:
            if (c < 0x20u) {
                char buf[7];
                std::snprintf(buf, sizeof buf, "\\u%04x", unsigned(c));
                if (!append_json_bytes(out, buf)) return false;
            } else {
                if (!append_json_char(out, static_cast<char>(c))) return false;
            }
            break;
        }
    }
    return append_json_char(out, '"');
}

bool encode_bus_number(double v, std::string& out) {
    if (!std::isfinite(v)) return false;
    if (v == 0.0) return append_json_char(out, '0');
    char buf[64];
    if (std::floor(v) == v && std::abs(v) <= 9007199254740992.0) {
        std::snprintf(buf, sizeof buf, "%.0f", v);
    } else {
        std::snprintf(buf, sizeof buf, "%.15g", v);
    }
    return append_json_bytes(out, buf);
}

bool encode_bus_value_json(const BusValue& val, std::string& out, std::size_t depth = 0) {
    if (depth > bus_max_depth) return false;
    switch (val.kind) {
    case BusValue::Nil:
        return append_json_bytes(out, "null");
    case BusValue::Bool:
        return append_json_bytes(out, val.b ? "true" : "false");
    case BusValue::Number:
        return encode_bus_number(val.n, out);
    case BusValue::String:
        return append_json_string(out, val.s);
    case BusValue::Table: {
        if (val.items.empty()) return append_json_bytes(out, "{}");
        const std::size_t n = val.items.size();
        bool is_dense_array = true;
        std::vector<const BusValue*> ordered(n, nullptr);
        for (const auto& [k, v] : val.items) {
            if (k.kind != BusValue::Number || !std::isfinite(k.n) ||
                std::floor(k.n) != k.n || k.n < 1.0 || k.n > static_cast<double>(n)) {
                is_dense_array = false;
                break;
            }
            const auto idx = static_cast<std::size_t>(k.n) - 1;
            if (ordered[idx] != nullptr) {
                is_dense_array = false;
                break;
            }
            ordered[idx] = &v;
        }
        if (is_dense_array) {
            if (!append_json_char(out, '[')) return false;
            for (std::size_t i = 0; i < n; ++i) {
                if (i > 0 && !append_json_char(out, ',')) return false;
                if (!encode_bus_value_json(*ordered[i], out, depth + 1)) return false;
            }
            return append_json_char(out, ']');
        }
        if (!append_json_char(out, '{')) return false;
        bool first = true;
        for (const auto& [k, v] : val.items) {
            if (!first && !append_json_char(out, ',')) return false;
            first = false;
            if (k.kind == BusValue::String) {
                if (!append_json_string(out, k.s)) return false;
            } else if (k.kind == BusValue::Number) {
                std::string knum;
                if (!encode_bus_number(k.n, knum)) return false;
                if (!append_json_string(out, knum)) return false;
            } else {
                return false;
            }
            if (!append_json_char(out, ':')) return false;
            if (!encode_bus_value_json(v, out, depth + 1)) return false;
        }
        return append_json_char(out, '}');
    }
    }
    return false;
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
    lua_pushcfunction(L, mods_caller); lua_setfield(L, -2, "caller");
    lua_setfield(L, abs, "mods");
}

void deliver_bus_events(Runtime& runtime) {
    std::vector<Runtime::BusMessage> inbound;
    std::vector<std::string> lines;
    const auto now = Clock::now();
    {
        std::lock_guard<std::mutex> lock(runtime.native_bus_mutex);
        if (!runtime.native_bus_inbound.empty()) {
            inbound.swap(runtime.native_bus_inbound);
            runtime.native_bus_inbound_bytes = 0;
        }
        auto& losses = runtime.native_bus_losses;
        // A topic that lost nothing since its last line makes room for another one.
        losses.erase(std::remove_if(losses.begin(), losses.end(),
            [&](const auto& loss) { return !loss.count && now - loss.logged >= bus_loss_time; }), losses.end());
        for (auto& loss : losses) {
            if (!loss.count || now - loss.logged < bus_loss_time) continue;
            lines.push_back("BSX.Lua.Bus/1: " + std::to_string(loss.count) + " message(s) on '" + loss.topic +
                "' lost: " + loss.why);
            loss.count = 0;
            loss.logged = now;
        }
    }
    for (const auto& s : runtime.scripts) {
        if (!s) continue;
        s->bus_queued = s->bus_queued_bytes = 0;
        if (!s->bus_dropped || now - s->bus_drop_logged < std::chrono::seconds(10)) continue;
        runtime.log(BSX_LOG_WARN, "[" + s->folder + "] bus message queue full: " + std::to_string(s->bus_dropped) +
            " message(s) not sent (limit per frame: " + std::to_string(bus_queue_limit) + " messages, " +
            std::to_string(bus_queue_bytes / 1024) + " KB)");
        s->bus_dropped = 0;
        s->bus_drop_logged = now;
    }
    for (const auto& line : lines)
        runtime.log(BSX_LOG_WARN, line);
    if (runtime.bus_queue.empty() && inbound.empty()) return;
    std::vector<Runtime::BusMessage> batch;
    batch.swap(runtime.bus_queue);
    runtime.bus_queue_bytes = 0;
    if (!inbound.empty()) {
        batch.reserve(batch.size() + inbound.size());
        for (auto& msg : inbound) batch.push_back(std::move(msg));
    }
    for (const auto& msg : batch) {
        const auto subs = runtime.bus_subs; // snapshot against cancel/add during dispatch
        for (const auto& sub : subs) {
            if (!sub.script || sub.script->generation != sub.generation || sub.script->state != "on" ||
                sub.script->paused.load(std::memory_order_relaxed) || !sub.script->L)
                continue;
            if (sub.topic != msg.topic) continue;
            if (!is_bus_handle_active(*sub.script, HandleRef::cb_bus_sub, sub.handle_id)) continue;
            BusSubCall call{sub.script, sub.ref, &msg.payload, msg.topic, &msg.sender_folder};
            (void)sub.script->run_protected(bus_sub_body, &call, nullptr);
        }
        std::lock_guard<std::mutex> lock(runtime.native_bus_mutex);
        if (runtime.native_bus_subs.empty()) continue;
        bool encoded_attempted = false;
        bool encoded_ok = false;
        std::string json;
        for (auto& nsub : runtime.native_bus_subs) {
            if (!native_filter_matches(nsub, msg.topic)) continue;
            if (!encoded_attempted) {
                encoded_attempted = true;
                encoded_ok = encode_bus_value_json(msg.payload, json);
                if (!encoded_ok) note_native_loss(runtime, msg.topic, long_json);
            }
            if (!encoded_ok) {
                ++nsub.dropped;
                continue;
            }
            if (nsub.pending.size() >= BSX_LUA_BUS_MAX_PENDING_PER_SUB) {
                nsub.pending.pop_front();
                ++nsub.dropped;
            }
            nsub.pending.push_back({msg.topic, json});
        }
    }
}

void Runtime::init_bus_service() {
    bus_api = {
        sizeof(bsx_lua_bus_service_v1), BSX_LUA_BUS_V1_VERSION, this,
        [](void* context, const char* topic_utf8, const char* json_utf8, size_t json_len) noexcept -> int32_t {
            try {
                if (!context || !topic_utf8) return BSX_LUA_BUS_INVALID;
                const std::string_view topic(topic_utf8);
                if (!valid_bus_name(topic)) return BSX_LUA_BUS_INVALID;
                BusValue payload;
                const char* why = nullptr;
                if (json_len > BSX_LUA_BUS_MAX_JSON_BYTES) why = long_json;
                else if (json_utf8) why = parse_json_to_bus_value(std::string_view(json_utf8, json_len), payload);
                else if (json_len) why = bad_json;
                else payload.kind = BusValue::Nil;
                auto& r = *static_cast<Runtime*>(context);
                std::lock_guard<std::mutex> lock(r.native_bus_mutex);
                if (why) {
                    note_native_loss(r, topic, why);
                    return BSX_LUA_BUS_INVALID;
                }
                const auto bytes = bus_value_bytes(payload);
                if (r.native_bus_inbound.size() >= bus_queue_limit ||
                    r.native_bus_inbound_bytes + bytes > bus_queue_total_bytes) return BSX_LUA_BUS_FULL;
                r.native_bus_inbound.push_back({std::string(topic), std::move(payload), nullptr, 0, {}, bytes});
                r.native_bus_inbound_bytes += bytes;
                return BSX_LUA_BUS_OK;
            } catch (...) {
                return BSX_LUA_BUS_UNAVAILABLE;
            }
        },
        [](void* context, const char* topic_filter_utf8, uint64_t* out_subscription_id) noexcept -> int32_t {
            try {
                if (!context || !topic_filter_utf8 || !out_subscription_id) return BSX_LUA_BUS_INVALID;
                std::string filter;
                bool is_prefix = false;
                if (!parse_bus_filter(std::string_view(topic_filter_utf8), filter, is_prefix))
                    return BSX_LUA_BUS_INVALID;
                auto& r = *static_cast<Runtime*>(context);
                std::lock_guard<std::mutex> lock(r.native_bus_mutex);
                if (r.native_bus_subs.size() >= BSX_LUA_BUS_MAX_SUBSCRIPTIONS) return BSX_LUA_BUS_FULL;
                const uint64_t id = r.next_native_bus_sub_id++;
                r.native_bus_subs.push_back({id, std::move(filter), is_prefix, {}, 0});
                *out_subscription_id = id;
                return BSX_LUA_BUS_OK;
            } catch (...) {
                return BSX_LUA_BUS_UNAVAILABLE;
            }
        },
        [](void* context, uint64_t subscription_id) noexcept -> int32_t {
            try {
                if (!context || subscription_id == 0) return BSX_LUA_BUS_INVALID;
                auto& r = *static_cast<Runtime*>(context);
                std::lock_guard<std::mutex> lock(r.native_bus_mutex);
                for (auto it = r.native_bus_subs.begin(); it != r.native_bus_subs.end(); ++it) {
                    if (it->id == subscription_id) {
                        r.native_bus_subs.erase(it);
                        return BSX_LUA_BUS_OK;
                    }
                }
                return BSX_LUA_BUS_NOT_FOUND;
            } catch (...) {
                return BSX_LUA_BUS_UNAVAILABLE;
            }
        },
        [](void* context, uint64_t subscription_id,
           char* out_topic_utf8, size_t topic_capacity,
           char* out_json_utf8, size_t json_capacity,
           size_t* out_json_bytes, uint64_t* out_dropped) noexcept -> int32_t {
            try {
                if (!context || subscription_id == 0) return BSX_LUA_BUS_INVALID;
                auto& r = *static_cast<Runtime*>(context);
                std::lock_guard<std::mutex> lock(r.native_bus_mutex);
                Runtime::NativeBusSub* target = nullptr;
                for (auto& sub : r.native_bus_subs) {
                    if (sub.id == subscription_id) { target = &sub; break; }
                }
                if (!target) return BSX_LUA_BUS_NOT_FOUND;
                if (out_dropped) *out_dropped = target->dropped;
                if (target->pending.empty()) {
                    if (out_json_bytes) *out_json_bytes = 0;
                    if (out_topic_utf8 && topic_capacity) out_topic_utf8[0] = 0;
                    if (out_json_utf8 && json_capacity) out_json_utf8[0] = 0;
                    return BSX_LUA_BUS_EMPTY;
                }
                const auto& front = target->pending.front();
                const std::size_t need_topic = front.topic.size() + 1;
                const std::size_t need_json = front.json.size() + 1;
                if (out_json_bytes) *out_json_bytes = need_json;
                if (!out_topic_utf8 || topic_capacity < need_topic ||
                    !out_json_utf8 || json_capacity < need_json) {
                    return BSX_LUA_BUS_TOO_SMALL;
                }
                std::memcpy(out_topic_utf8, front.topic.data(), front.topic.size());
                out_topic_utf8[front.topic.size()] = 0;
                std::memcpy(out_json_utf8, front.json.data(), front.json.size());
                out_json_utf8[front.json.size()] = 0;
                target->pending.pop_front();
                return BSX_LUA_BUS_OK;
            } catch (...) {
                return BSX_LUA_BUS_UNAVAILABLE;
            }
        }
    };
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
