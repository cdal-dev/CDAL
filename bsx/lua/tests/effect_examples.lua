-- Run with LuaJIT and the bsx/lua source directory as arg[1]. Exercise the
-- actual scripts with controllable event order, time and Changes availability.
local root = assert(arg[1])
local function noop() end

local function sandbox(package_dir)
    local dir = root .. "/" .. package_dir .. "/"
    local s = { now = 0, events = {}, controls = {}, labels = {}, keys = {}, spawns = 0, stops = 0 }
    local T = setmetatable({ list = function(keys) return keys end }, {
        __call = function(_, key, vars)
            if key == "status.line" then return vars.status end
            return key
        end,
    })
    local function widget(_, label, ...)
        for _, v in ipairs({...}) do
            if type(v) == "function" then s.controls[label] = v end
        end
        return label or true
    end
    local panel = setmetatable({
        text = function(_, label) s.labels[label] = true; return label end,
        set_text = function(_, _, label) s.labels[label] = true end,
        set_value = function(_, _, value)
            if type(value) == "string" and #value > 127 then s.input_overflow = true end
        end,
    }, { __index = function() return widget end })
    local bsx = {
        log = noop, after = noop, every = noop,
        i18n = { load = function() return T end },
        ui = { panel = function() return panel end, toast = noop },
        on = function(event, callback) s.events[event] = callback end,
        hotkey = function(chord, callback)
            assert(not s.keys[chord], "duplicate hotkey " .. chord)
            s.keys[chord] = callback
            return { off = function() s.keys[chord] = nil end }
        end,
    }
    s.game = {
        actors = setmetatable({}, { __call = function() return nil, "mock world" end }),
        vfx = {
            available = function()
                return { available = true, can_tether = true, can_set_target = false,
                         can_playback = true, can_restart = true, can_looping = true }
            end,
            sockets = function() return { "Hand_R", "Hand_L", "Spine" } end,
        },
    }
    function s.spawn()
        s.spawns = s.spawns + 1
        if s.reject or s.spawns == s.reject_at then return nil, "refused" end
        return {
            alive = function() return not s.expired end,
            stop = function() s.stops = s.stops + 1 end,
            set_transform = noop,
        }
    end
    local env = setmetatable({
        game = s.game, bsx = bsx, os = { clock = function() return s.now end },
        config = { bool = function(_, _, default) return default end },
    }, { __index = _G })
    local modules = {}
    function env.require(name)
        if not modules[name] then
            local chunk = assert(loadfile(dir .. name:gsub("%.", "/") .. ".lua"))
            modules[name] = setfenv(chunk, env)()
        end
        return modules[name]
    end
    function s.emit(event, payload)
        if s.events[event] then s.events[event](payload) end
    end
    function s.load() env.require("main") end
    s.env = env
    return s
end

-- Missing and stale approvals both omit spawn. A present function may still
-- decline a request. Neither case should disable a script or retry every frame.
for name, button in pairs({
    vfx_beam_tether = "btn.respawn", vfx_socket_layers = "btn.attach",
    vfx_playback_controls = "btn.spawn", raycast_projectiles = "btn.launch",
}) do
    for _, status in ipairs({"status.read_only", "status.spawn_failed"}) do
        local s = sandbox("examples/" .. name)
        if status == "status.spawn_failed" then
            s.game.vfx.spawn, s.reject = s.spawn, true
        end
        s.load()
        s.emit("world_ready")
        s.emit("frame")
        assert(s.labels[status], name .. " missing " .. status)
        local before = s.spawns
        for _ = 1, 60 do s.emit("frame") end
        assert(s.spawns == before, name .. " retried without input")
        s.labels = {}
        s.controls[button]()
        assert(s.labels[status], name .. " retry missing " .. status)
    end
end

for _, name in ipairs({ "vfx_socket_layers", "vfx_playback_controls", "raycast_projectiles" }) do
    local s = sandbox("examples/" .. name)
    s.game.vfx.spawn, s.reject_at = s.spawn, 2
    s.load()
    s.emit("world_ready")
    s.emit("frame")
    for _ = 1, 60 do s.emit("frame") end
    assert(s.stops == s.spawns - 1 and s.labels["status.spawn_failed"], name .. " leaked a partial launch")
end

do
    local s = sandbox("examples/raycast_projectiles")
    local rays = {}
    s.game.actors = nil
    s.game.player_position = function() return { x = 1, y = 2, z = 3 } end
    s.game.world = { raycast_segment = function(_, _, z1, _, _, z2)
        rays[#rays + 1] = z2 - z1
    end }
    s.game.vfx.spawn = s.spawn
    s.load()
    -- A script reloaded mid-world receives no world_ready replay.
    s.controls["btn.launch"]()
    s.now = 1 / 30
    s.emit("frame")
    assert(#rays == 4 and math.abs(rays[1] - 16 / 30) < 1e-6, "live movement needs elapsed time")
    s.now = 3.1
    s.emit("frame")
    assert(#rays == 4, "expired misses kept raycasting")
    s.controls["btn.launch"]()
    s.expired, s.now = true, 3.2
    s.emit("frame")
    assert(#rays == 4, "dead effect kept raycasting")
    s.expired = false
    for _, event in ipairs({"save_load", "load_request", "title_screen"}) do
        s.emit("world_ready")
        s.emit("frame")
        local stops = s.stops
        s.emit(event)
        s.now = s.now + 0.1
        s.emit("frame")
        assert(s.stops == stops + 4 and #rays == 4, "world change left active effects on " .. event)
    end
end

for _, approved in ipairs({ false, true }) do
    local s = sandbox("examples/spellcraft_recipes")
    if approved then s.game.vfx.spawn = s.spawn end
    local lib = s.env.require("lib.spellcraft_recipe")
    local engine, new = nil, lib.new
    function lib.new(opts)
        engine = new(opts)
        engine.resolver = { load = noop, resolve_slot = function() return "fx.effect" end }
        function engine:load_presets_dir()
            self.presets = {}
            for i = 1, 5 do
                self.presets[i] = { id = "test" .. i, name = "Test " .. i,
                    motion = { mode = "straight", speed = 16 },
                    triggers = { { type = "hotkey", default = "alt+" .. i } } }
            end
        end
        function engine:get_player_context()
            return { px = 0, py = 0, pz = 0, yaw = 0, p_actor = 0, pk = 0, actors = {} }
        end
        return engine
    end
    s.load()
    s.controls["btn.reload"]()
    if approved then
        s.controls["lbl.proj_speed"](1.5)
        for i = 1, 5 do
            local fire = assert(s.keys["alt+" .. i])
            fire()
            fire()
            assert(#engine.projectiles == i, "hotkey ignored cooldown")
            local pr = engine.projectiles[i]
            assert(pr.recipe.id == "test" .. i and pr.speed == 24, "wrong recipe or multiplier")
        end
        s.env.on_unload()
    else
        s.controls["btn.cast"]()
        assert(s.labels["status.read_only"] and engine.stats.casts == 0)
    end
    assert(next(s.keys) == nil, "stale or unapproved hotkey")
end

for _, approved in ipairs({ false, true }) do
    local s = sandbox("cookbook/spellcraft_enchants")
    if approved then s.game.vfx.spawn = s.spawn end
    s.game.player_state = function() return { weapon_out = true } end
    s.game.actors = setmetatable({}, { __call = function() return {
        { actor = 10, key = 1, controlled = true, x = 0, y = 0, z = 0 },
        { actor = 20, key = 2, x = 0, y = 0, z = 1 },
    } end })
    local rolls = 0
    s.env.math = setmetatable({ random = function()
        rolls = rolls + 1
        return rolls == 1 and 75 or 25
    end }, { __index = math })
    local P = s.env.require("presets")
    local layer = P.make_blank_enchant("short", "Short")
    layer.hotkey = "ctrl+f7"
    layer.proc_chance, layer.proc_cd = 50, 0
    layer.hit_effect, layer.kill_effect = "hit.effect", "kill.effect"
    layer.splash_effect, layer.kill_splash_dmg, layer.splash_dmg = "", 0, 0
    P.load_json = function() return { layer } end
    local studio = s.env.require("ui_studio")
    local ctx, ui, build = nil, nil, studio.build
    function studio.build(context, presets, catalogs)
        ctx = context
        catalogs.ensure_vfx_catalog = noop
        catalogs.resolve_vfx = function(path) return path or "" end
        ui = build(context, presets, catalogs)
        return ui
    end
    s.load()
    if not approved then
        local before = layer.manual_active
        if s.keys["ctrl+f7"] then s.keys["ctrl+f7"]() end
        assert(before == layer.manual_active and not ctx._stores_dirty, "saved chord changed a read-only layer")
        ctx.rebuild_hotkeys()
        assert(next(s.keys) == nil, "saved chord bound without Changes approval")
    else
        assert(s.keys["ctrl+f7"], "approved layer hotkey not bound")
    end
    local hit = { is_player_attacker = true, target_key = 2 }
    local kill = { is_player_killer = true, target_key = 2 }
    s.emit("combat_damage", hit)
    s.emit("attack_hit", hit)
    if not approved then
        s.emit("kill", kill)
        assert(s.labels["status.read_only"] and rolls == 0 and s.spawns == 0)
    else
        assert(rolls == 1 and s.spawns == 0, "one hit must get one roll")
        s.emit("attack_hit", hit)
        assert(rolls == 2 and s.spawns == 1, "second hit lost")
        layer.require_hotkey, layer.manual_active = true, false
        s.emit("kill", kill)
        assert(s.spawns == 1, "inactive kill effect")
        layer.require_active = false
        s.emit("kill", kill)
        assert(s.spawns == 2, "explicit inactive override ignored")
        layer.require_active, layer.require_hotkey = true, false
        layer.only_guard_surge, layer.surge_dur = true, 1
        local long = P.copy_shallow(layer)
        long.id, long.surge_dur = "long", 20
        ctx.enchants[2] = long
        s.emit("just_action")
        s.now = 2
        s.emit("kill", kill)
        assert(s.spawns == 3, "guard duration must be per layer")
        s.emit("title_screen")
        s.emit("kill", kill)
        assert(s.spawns == 3, "guard state survived world exit")

        local prefix = "effect/" .. string.rep("long/", 27)
        for i = 1, 2 do
            local path = prefix .. i .. ".effect"
            ctx.vfx_catalog_all[i] = {
                path = path, disp = P.trim_text(path, 120), low = path, kind = "action", element = "fire",
            }
        end
        ui.refresh_vfx_browser("2.effect", true)
        local label = ctx.vfx_catalog_all[1].disp
        s.controls["lbl.pick_effect"](1, label)
        s.controls["lbl.game_catalog"](1, label)
        s.controls["btn.to_hit"]()
        assert(layer.effect == prefix .. "1.effect" and layer.hit_effect == prefix .. "2.effect")
        assert(not s.input_overflow, "long catalog path written to a 127-byte text field")
    end
end
print("BSX Lua effect examples passed")
