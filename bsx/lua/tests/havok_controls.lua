-- Run with the pinned standalone LuaJIT. Drive the example's real callbacks
-- without a game, an overlay or any writes to the user's profile folder.
local ffi = require("ffi")
local function float(x) return tonumber(ffi.new("float", x)) end
local root = assert(arg[1]) .. "/"
package.path = root .. "?.lua"
local events, timers, widgets, api = {}, {}, {}, {}
local T = setmetatable({ list = function(keys) return keys end }, {
    __call = function(_, key, vars)
        if key == "p.s6" then return vars.act end
        return key
    end,
})
local panel = {}
local function widget(key, value, callback)
    widgets[key] = { value = value, callback = callback }
    return key
end
function panel:slider(key, lo, hi, value, callback)
    widget(key, value, callback)
    widgets[key].lo, widgets[key].hi = lo, hi
    return key
end
function panel:combo(key, _, value, callback) return widget(key, value, callback) end
function panel:listbox(key, items, opts, callback)
    widget(key, opts.selected, callback)
    widgets[key].items = items
    return key
end
function panel:set_items(key, items, selected)
    widgets[key].items, widgets[key].value = items, selected
end
function panel:checkbox(...) return widget(...) end
panel.input_text = panel.checkbox
function panel:button(key, callback) return widget(key, nil, callback) end
local next_text = 0
function panel:text(value)
    next_text = next_text + 1
    return widget(next_text, value)
end
function panel:set_value(key, value) widgets[key].value = value end
panel.set_text = panel.set_value
function panel:section() end
function panel:same_line() end
function panel:tooltip() end
local function edit(key, value)
    local w = assert(widgets[key], key)
    if w.lo then value = float(value) end
    w.value = value
    w.callback(value)
end
local function record(key)
    return function(value) api[key] = value return true end
end
local pos = { x = 1, y = 2, z = 3 }
local trips = 0
bsx = {
    ui = { panel = function() return panel end },
    i18n = { load = function() return T end },
    on = function(name, callback) events[name] = callback end,
    after = function(_, callback) table.insert(timers, callback) end,
}
game = {
    player_state = function() return { world_ready = true } end,
    player_position = function() return pos end,
    blood = { set_settings = record("blood") },
    physics = {
        set_destruction = record("destruction"), set_ragdoll_tuning = record("ragdoll"),
        set_npc_collision = record("collision"),
    },
    world = {
        set_pacify_enemies = record("pacify"),
        teleport = function() trips = trips + 1 return true end,
        spawn_actor = function(_, args) return record("actor")(args) end,
        spawn_prop = function(_, args) return record("prop")(args) end,
    },
}
local profiles = require("profiles")
local ui = require("ui_profiles")
local attach, ctx = ui.attach_controller
ui.attach_controller = function(c) ctx = c attach(c) end
dofile(root .. "main.lua")

-- Exercise every float endpoint, including optional -1 sentinels. An invalid
-- material value causes rejection before any destruction field is dispatched.
local targets = {
    b = {
        dl = "decal_lifetime_scale", df = "decal_fade_scale", mbd = "max_body_decals",
        mhb = "multi_hit_blood_count", pspi = "player_spatter_intensity", pspd = "player_blood_duration_sec",
        sbs = "spawned_blood_scale", msp = "max_spawned_blood_pools", ps = "pool_scale",
        pl = "pool_lifetime_scale", ss = "splatter_scale", sl = "splatter_lifetime_scale",
        drp = "droplet_count_scale", vel = "spray_velocity_scale", grv = "gravity_scale",
        sim = "sim_speed_scale", op = "opacity_scale", wbl = "weapon_blood_lifetime_scale",
        wbo = "weapon_blood_opacity_scale", bws = "body_blood_scale", bst = "body_stain_opacity",
        bsl = "body_slope_sharpness", tr = "blood_tint_r", tg = "blood_tint_g", tb = "blood_tint_b",
    },
    d = {
        dmg = "destruction_damage_scale", frg = "fragility", chn = "chain_reaction_scale",
        cnt = "contact_break_scale", lif = "lifetime_scale", fad = "debris_fade_scale",
        dst = "distance_scale", max = "max_pieces", sct = "debris_scatter_scale",
        mas = "debris_mass", den = "debris_density", rst = "debris_restitution",
        frc = "debris_friction", grv = "debris_gravity_factor", ldp = "debris_linear_damping",
        adp = "debris_angular_damping", mls = "debris_max_linear_speed",
        masp = "debris_max_angular_speed", wgr = "world_gravity_scale",
    },
    r = {
        grv = "gravity_factor", ldp = "linear_damping", adp = "angular_damping",
        dln = "death_launch_scale", imp = "impulse_scale", hrz = "horizontal_scale",
        lft = "upward_lift", vel = "velocity_scale", trn = "transition_scale",
        clf = "corpse_lifetime_sec", cmx = "max_dead_bodies", stf = "motor_stiffness",
        tau = "motor_tau_scale", dmp = "motor_damping_scale", frc = "motor_max_force_scale",
        hgn = "hierarchy_gain_scale", dfl = "directional_falloff", pfl = "point_falloff",
        bwl = "bowling_trip_threshold",
    },
    c = {
        hrd = "hit_reaction_duration_scale", hps = "hit_pushback_scale", fhp = "finisher_hp_threshold",
        phs = "player_hitstop_scale", nhs = "npc_hitstop_scale", pas = "player_attack_anim_speed",
        prs = "player_recovery_speed", nrs = "npc_hit_reaction_speed", acw = "attack_cancel_window_scale",
        fdu = "hit_flinch_duration", fst = "hit_flinch_stiffness", fim = "hit_flinch_impulse",
        fcd = "hit_flinch_cooldown", hdg = "heavy_hit_min_damage", hch = "heavy_hit_chance",
        him = "heavy_hit_impulse", hcd = "heavy_hit_cooldown", bsp = "sprint_bump_min_speed",
        bim = "sprint_bump_impulse", bcd = "sprint_bump_cooldown",
    },
    a = { cnt = "count", dst = "distance", pcnt = "count", pscl = "scale", pdst = "distance" },
}
local batches = { b = "blood", d = "destruction", r = "ragdoll", c = "ragdoll" }
local count = 0
for key, w in pairs(widgets) do
    if w.lo then
        count = count + 1
        local tab, control = key:match("^(%a)%.(%w+)$")
        local target = assert(targets[tab][control], key)
        local batch = batches[tab] or (control:sub(1,1) == "p" and "prop" or "actor")
        for _, v in ipairs({w.lo, (w.lo + w.hi) / 2, w.hi}) do
            api[batch] = nil
            edit(key, v)
            if tab == "a" then edit(batch == "prop" and "a.ssp" or "a.ssa") end
            local actual = assert(api[batch] and api[batch][target], key)
            if v == w.lo or v == w.hi then
                local expected = key == "r.lft" and v * 4 or v
                assert(math.abs(actual - expected) < 1e-6, key .. " sent " .. actual .. " to " .. target)
            end
            assert(api.destruction.debris_restitution <= 0.98, key)
        end
    end
end
assert(count == 88)
edit("a.ssa")
edit("a.ssp")
assert(api.actor.count == 4 and api.actor.distance == 15)
assert(api.prop.count == 10 and api.prop.scale == 2.5 and api.prop.distance == 18)
edit("d.den", 0.01)
assert(api.destruction.debris_density == 0.01)
edit("d.frc", -1)
edit("d.rst", 0.98)
edit("d.wgr", 1.5)
assert(api.destruction.debris_restitution == 0.98 and api.destruction.world_gravity_scale == 1.5)
assert(api.destruction.debris_friction == 0.5 and widgets["d.frc"].value == 0.5)
edit("d.rst", -1)
assert(api.destruction.debris_friction == -1)
edit("d.frc", 2)
assert(api.destruction.debris_restitution == 0 and widgets["d.rst"].value == 0)
edit("r.lft", 2.5)
assert(api.ragdoll.upward_lift == 10)
edit("c.pas", 2)
edit("c.fln", true)
edit("r.p3")
assert(api.ragdoll.player_attack_anim_speed == 2 and api.ragdoll.hit_flinch_enabled)
assert(api.ragdoll.upward_lift == 0)
edit("a.pac", true)
edit("b.en", false)
assert(not api.pacify and not widgets["a.pac"].value)
edit("b.en", true)
assert(api.pacify and widgets["a.pac"].value)

assert(#profiles.list() == 8)
for _, p in ipairs(profiles.list()) do
    assert(ctx.load_profile_by_id(p.id))
    assert(not profiles.is_modified(ctx.cfg))
    assert(widgets["r.lft"].value == p.settings.ragdoll_lift / 4)
    for k, w in pairs(widgets) do
        if w.lo then assert(w.value >= w.lo and w.value <= w.hi, k) end
    end
end
local saved = ctx.cfg.decal_lifetime
edit("b.dl", 3.25)
assert(widgets[ctx.w.s6].value == "p.mod" and profiles.is_modified(ctx.cfg))
bsx.fs = { mkdir = function() end, write = function() error("disk full") end }
bsx.json = { encode = function() return "{}" end }
assert(not ctx.save_active_profile())
assert(profiles.is_modified(ctx.cfg))
assert(ctx.revert_active_profile() and api.blood.decal_lifetime_scale == saved)
assert(widgets[ctx.w.s6].value == "p.svd")
assert(not profiles.set_startup(profiles.get_active_id()) and not profiles.get_startup_id())
local id = profiles.get_active_id()
local removed
bsx.fs.write = function(path)
    if path == "profiles_index.json" then error("index is read-only") end
    return true
end
bsx.fs.delete = function(path) removed = path return true end
assert(not profiles.delete_profile(id) and not removed)
assert(not profiles.duplicate_profile(id) and removed and profiles.count() == 8)
assert(profiles.get(id) and profiles.get_active_id() == id)
bsx.fs.write = function() return true end
bsx.fs.delete = function() error("profile is read-only") end
assert(profiles.set_startup(id))
assert(not profiles.delete_profile(id))
assert(profiles.get(id) and profiles.get_startup_id() == id and profiles.count() == 8)
bsx.fs.delete = function() return true end
assert(profiles.delete_profile(id) and not profiles.get_startup_id() and profiles.count() == 7)
bsx.fs.write = function() error("disk full") end
assert(ctx.restore_default_profiles() == 0 and ctx.prof_ui.feedback == "p.sv_e")
bsx.fs.write = function() return true end
assert(ctx.restore_default_profiles() == 1 and profiles.count() == 8)
game.physics.set_destruction = function() return nil, "rejected" end
assert(not ctx.load_profile_by_id(profiles.list()[1].id))
assert(ctx.prof_ui.feedback == "p.ld_e")
game.physics.set_destruction = record("destruction")
edit("p6", 1)
assert(not ctx.prof_ui.apply_error)

local function tick()
    assert(table.remove(timers, 1))()
end
for _, event in ipairs({"title_screen", "load_request", "save_load"}) do
    edit("a.go")
    local before = trips
    events[event]()
    events.world_ready()
    tick()
    assert(trips == before and not ctx.arena.route_busy and not ctx.arena.return_point and #timers == 0)
end
edit("a.go")
pos = ctx.arena.FIELD_ARRIVAL
edit("a.ret")
assert(ctx.arena.return_point)
while #timers > 0 do tick() end
assert(ctx.arena.return_point and ctx.arena.route_msg == "a.rt_timeout")
edit("a.ret")
pos = { x = 1, y = 2, z = 3 }
tick()
assert(not ctx.arena.return_point and ctx.arena.route_msg == "a.rt_ok")

-- Closing the script revokes panel writes before Lua cleanup runs.
local cleared = false
function panel:set_value() error("script is stopping") end
game.physics.reset = function() cleared = true return true end
on_unload()
assert(cleared and api.pacify == false)
