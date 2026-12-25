// SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0
// game.lights, included after the read_opt_* readers in modules.cpp. The list and the fades: script_lights.hpp.
struct LightUserdata { Script* script; uint64_t generation; uint64_t id; };

const char* light_gate(Script& s) {
    const char* why = photo_change_gate(s, true, "script lights require exact game build match");
    if (why) return why;
    const auto& r = s.owner.requirements;
    if (!r.light_spawn || !r.light_change || !r.light_stop || !r.light_alive) return "script lights unavailable";
    return nullptr;
}

// Reads the fields spawn() and set() share, and refuses a name it doesn't know (a typo would do nothing otherwise).
bool read_light_options(lua_State* L, int idx, bool spawning, script_lights::Change& c, script_lights::Spec& spec,
                        std::string& err) {
    lua_pushnil(L);
    while (lua_next(L, idx)) {
        lua_pop(L, 1);
        const std::string_view key = lua_type(L, -1) == LUA_TSTRING ? lua_tostring(L, -1) : "";
        bool known = false;
        for (const char* k : {"x", "y", "z", "r", "g", "b", "intensity", "range", "softness"}) known |= key == k;
        if (spawning) for (const char* k : {"duration", "fade_in", "fade_out"}) known |= key == k;
        if (!known) {
            err = "unknown light option " + (key.empty() ? std::string("(not a name)") : std::string(key.substr(0, 40)));
            lua_pop(L, 1);
            return false;
        }
    }
    bool has[3]{};
    double xyz[3]{};
    static constexpr const char* axes[3] = {"x", "y", "z"};
    for (int i = 0; i < 3; ++i)
        if (!read_opt_finite(L, idx, axes[i], has[i], xyz[i], -1e7, 1e7, "x, y and z must be finite numbers", err)) return false;
    c.has_pos = has[0] && has[1] && has[2];
    if (!c.has_pos && (spawning || has[0] || has[1] || has[2])) { err = "x, y and z are needed together"; return false; }
    for (int i = 0; i < 3; ++i) c.pos[i] = static_cast<float>(xyz[i]);
    int64_t r = 255, g = 255, b = 255;
    double intensity = spec.intensity, range = spec.range, softness = spec.softness;
    if (!read_opt_int(L, idx, "r", c.has_r, r, 0, 255, "r must be 0..255", err) ||
        !read_opt_int(L, idx, "g", c.has_g, g, 0, 255, "g must be 0..255", err) ||
        !read_opt_int(L, idx, "b", c.has_b, b, 0, 255, "b must be 0..255", err) ||
        !read_opt_finite(L, idx, "intensity", c.has_intensity, intensity, 0.0, 150.0, "intensity must be 0..150", err) ||
        !read_opt_finite(L, idx, "range", c.has_range, range, 0.5, 50.0, "range must be 0.5..50", err) ||
        !read_opt_finite(L, idx, "softness", c.has_softness, softness, 0.01, 3.0, "softness must be 0.01..3", err)) return false;
    c.r = static_cast<uint8_t>(r);
    c.g = static_cast<uint8_t>(g);
    c.b = static_cast<uint8_t>(b);
    c.intensity = static_cast<float>(intensity);
    c.range = static_cast<float>(range);
    c.softness = static_cast<float>(softness);
    if (!spawning) return true;

    bool set = false, set_in = false, set_out = false;
    double duration = spec.duration, fade_in = 0.0, fade_out = 0.0;
    if (!read_opt_finite(L, idx, "duration", set, duration, 0.05, 300.0, "duration must be 0.05..300 seconds", err)) return false;
    fade_out = (std::min)(0.25, duration / 2.0);
    if (!read_opt_finite(L, idx, "fade_in", set_in, fade_in, 0.0, duration, "fade_in must be 0..duration", err) ||
        !read_opt_finite(L, idx, "fade_out", set_out, fade_out, 0.0, duration, "fade_out must be 0..duration", err)) return false;
    std::copy(std::begin(c.pos), std::end(c.pos), std::begin(spec.pos));
    spec.r = c.r;
    spec.g = c.g;
    spec.b = c.b;
    spec.intensity = c.intensity;
    spec.range = c.range;
    spec.softness = c.softness;
    spec.duration = static_cast<float>(duration);
    spec.fade_in = static_cast<float>(fade_in);
    spec.fade_out = static_cast<float>(fade_out);
    return true;
}

bool read_light_fade(lua_State* L, int idx, double& fade) {
    if (lua_isnoneornil(L, idx)) return true;
    fade = lua_type(L, idx) == LUA_TNUMBER ? lua_tonumber(L, idx) : -1.0;
    return fade >= 0.0 && fade <= 30.0;
}

LightUserdata* check_light(lua_State* L) { return static_cast<LightUserdata*>(luaL_checkudata(L, 1, "bsx.light")); }

int lights_available(lua_State* L) {
    auto& s = script(L);
    const auto& r = s.owner.requirements;
    bool ok = false;
    if (r.lights_available && r.light_spawn) {
        Watchdog::HostPause pause(s.owner.watchdog);
        ok = r.lights_available(r.user);
    }
    lua_pushboolean(L, ok);
    return 1;
}

int lights_spawn(lua_State* L) {
    auto& s = script(L);
    if (const auto why = light_gate(s)) return failure(L, why);
    if (lua_type(L, 1) != LUA_TTABLE || lua_gettop(L) != 1) return failure(L, "spawn expects one options table");
    script_lights::Change c{};
    script_lights::Spec spec{};
    std::string reason;
    if (!read_light_options(L, 1, true, c, spec, reason)) return failure(L, reason.c_str());
    uint64_t id = 0;
    bool ok = false;
    {
        Watchdog::HostPause pause(s.owner.watchdog);
        ok = s.owner.requirements.light_spawn(s.owner.requirements.user, s.spawn_owner, spec, id, reason);
    }
    if (!ok) return failure(L, reason.empty() ? "the light could not be made" : reason.c_str());
    s.used_lights = true;
    auto* ud = static_cast<LightUserdata*>(lua_newuserdata(L, sizeof(LightUserdata)));
    *ud = {&s, s.generation, id};
    luaL_getmetatable(L, "bsx.light");
    lua_setmetatable(L, -2);
    return 1;
}

int light_set(lua_State* L) {
    const auto* ud = check_light(L);
    auto& s = script(L);
    if (const auto why = light_gate(s)) return failure(L, why);
    if (lua_type(L, 2) != LUA_TTABLE || lua_gettop(L) != 2) return failure(L, "set expects one options table");
    script_lights::Change c{};
    script_lights::Spec unused{};
    std::string reason;
    if (!read_light_options(L, 2, false, c, unused, reason)) return failure(L, reason.c_str());
    if (ud->script != &s || ud->generation != s.generation ||
        !s.owner.requirements.light_change(s.owner.requirements.user, s.spawn_owner, ud->id, c))
        return failure(L, "the light has ended");
    lua_pushboolean(L, 1);
    return 1;
}

int light_stop(lua_State* L) {
    const auto* ud = check_light(L);
    auto& s = script(L);
    double fade = 0.0;
    if (!read_light_fade(L, 2, fade)) return failure(L, "fade must be 0..30 seconds");
    const auto& r = s.owner.requirements;
    lua_pushboolean(L, ud->script == &s && ud->generation == s.generation && r.light_stop &&
                       r.light_stop(r.user, s.spawn_owner, ud->id, static_cast<float>(fade)));
    return 1;
}

int light_alive(lua_State* L) {
    const auto* ud = check_light(L);
    auto& s = script(L);
    const auto& r = s.owner.requirements;
    lua_pushboolean(L, ud->script == &s && ud->generation == s.generation && r.light_alive &&
                       r.light_alive(r.user, s.spawn_owner, ud->id));
    return 1;
}

int lights_stop_all(lua_State* L) {
    auto& s = script(L);
    double fade = 0.0;
    if (!read_light_fade(L, 1, fade)) return failure(L, "fade must be 0..30 seconds");
    const auto& r = s.owner.requirements;
    lua_pushnumber(L, r.light_stop_owner ? r.light_stop_owner(r.user, s.spawn_owner, static_cast<float>(fade)) : 0u);
    return 1;
}

void register_light_type(lua_State* L) {
    if (luaL_newmetatable(L, "bsx.light")) {
        lua_newtable(L);
        lua_pushcfunction(L, light_set); lua_setfield(L, -2, "set");
        lua_pushcfunction(L, light_stop); lua_setfield(L, -2, "stop");
        lua_pushcfunction(L, light_alive); lua_setfield(L, -2, "alive");
        lua_setfield(L, -2, "__index");
        lua_pushboolean(L, 0); lua_setfield(L, -2, "__metatable");
    }
    lua_pop(L, 1);
}
