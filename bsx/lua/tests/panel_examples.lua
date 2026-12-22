-- SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0
-- LuaJIT panel_examples.lua <bsx/lua>. Run shipped callbacks in isolated script environments.
local root = assert(arg[1])
local function noop() end
local function empty() return {} end
local function default(_, _, value) return value end
local function refused() return nil, "request declined" end
local function accepted() return true end

-- Keep the translation key and any nested status/error text visible to assertions.
local translate = setmetatable({ list = function(keys) return keys end }, {
    __call = function(_, key, vars)
        local v = vars or {}
        local detail = v.extra or v.msg or v.err or v.why or v.list or v.dist
        return detail and (key .. " " .. detail) or key
    end,
})

local function run(path)
    local f = { on = {}, controls = {}, values = {}, logs = {}, keys = {}, saved = {}, timers = {},
                now = 1, viewport = { viewport_w = 3440, viewport_h = 1440 } }
    local panel = setmetatable({
        set_value = function(_, id, value) f.values[id] = value end,
        set_text = function(_, id, text) f.values[id] = text; f.text = text end,
    }, { __index = function()
        -- Capture controls by label, ignoring layout-only calls.
        return function(_, label, ...)
            local callback = select(-1, label, ...)
            if type(callback) == "function" then f.controls[label] = callback end
            return label
        end
    end })
    local function mcm(build)
        local _, items = build()
        local values, changed = {}, {}
        for _, spec in ipairs(items) do
            if spec.key then values[spec.key], changed[spec.key] = spec.default, spec.on_change end
        end
        f.menu = {
            get = function(key) return values[key] end,
            set = function(key, value)
                values[key] = value
                if changed[key] then changed[key](value) end
                return true
            end,
        }
        return f.menu
    end
    local config = { bool = default, int = default, string = default, float = default, save = noop,
        set = function(_, key, value) f.saved[key] = value end }
    local bsx = {
        config = config, i18n = { load = function() return translate end },
        log = function(msg) f.logs[#f.logs + 1] = msg end,
        on = function(name, callback) f.on[name] = callback end,
        every = function(ms, callback) f.on[ms] = callback end,
        after = function(_, callback) f.timers[#f.timers + 1] = callback end,
        hotkey = function(key, callback)
            if key == "F10" then error("busy") end
            assert(not f.keys[key])
            f.keys[key] = callback
            return { off = function() f.keys[key] = nil end }
        end,
        fs = { exists = accepted, read = function() return '{\n"p_42": 0\n}' end },
        json = { decode = function() return { parts = { ["42"] = 0 } } end },
        ui = {
            panel = function() return panel end, mcm = mcm,
            mouse = function() return f.viewport end,
            toast = function(msg, opts) f.toast, f.level = msg, opts.level end,
        },
        system = { info = function() return f.viewport end },
        draw = {
            clear = noop, text = noop, line = noop,
            rect = function(x, _, w) f.x, f.width = x, w end,
            circle = function(x, y) f.cx, f.cy = x, y end,
            measure_text = function() return { w = 450, h = 16 } end,
        },
    }
    -- Read-only hosts still supply readers. Write methods and hook registration are absent.
    local game = {
        player_state = function() return { world_ready = true, in_town = true, in_battle = false } end,
        player = function() return 123456789 end, actors = empty,
        position = function(actor) assert(actor == 123456789); return { x = 1, y = 2, z = 3 } end,
        player_position = function() return { x = 1, y = 2, z = 3 } end,
        camera = { pose = noop, world_to_screen = function() return { x = 20, y = 50, on_screen = true } end },
        stat_name = function() return "Hp" end, stats = { read = empty },
        in_cutscene = function() return false end, ui = { hud_elements = empty },
        appearance = {
            parts = function() return { { name = "Helmet", key = 42, override_mode = -1 } } end,
            customization = empty,
        },
        equipment_snapshot = empty, recipes = { find = empty },
        fishing = { catch_multiplier = noop, bug_catch_multiplier = noop, trap_chance_scale = noop },
        gameplay = { gather_multiplier = noop, interact_hold = noop },
        mounts = { dragon_anywhere = noop, display_stamina_lock = noop }, movement = {},
    }
    f.game = game
    f.env = setmetatable({ bsx = bsx, config = config, game = game,
        os = { clock = function() return f.now end } }, { __index = _G })
    setfenv(assert(loadfile(root .. "/" .. path .. "/main.lua")), f.env)()
    return f
end

do
    local f = run("examples/adaptive_hud_demo")
    for _, action in ipairs({ "btn.minimal_hud", "btn.hide_all", "btn.reset_native" }) do
        f.text = nil
        f.controls[action]()
        assert(f.text:find("status.read_only", 1, true))
        f.on[1000]()
        assert(f.text:find("status.read_only", 1, true))
    end
    f.game.ui.set_letterbox, f.game.ui.set_hud_element = accepted, refused
    f.controls["btn.hide_all"]()
    assert(f.text:find("request declined", 1, true))
    f.env.on_unload()
end

do
    local f = run("examples/appearance_studio")
    f.on.world_ready()
    for _, action in ipairs({ "group.helmet", "btn.hide_0", "btn.clear_overrides", "btn.load_preset" }) do
        f.text = nil
        f.controls[action](true)
        assert(f.text:find("status.read_only", 1, true), action)
    end
    f.game.appearance.set_part_visibility, f.game.appearance.clear_part_overrides = refused, accepted
    f.controls["btn.load_preset"]()
    assert(f.text:find("request declined", 1, true))
end

do
    local f = run("examples/wardrobe_presets")
    for _, action in ipairs({ "btn.apply_slot", "btn.reset" }) do
        f.text = nil
        f.controls[action]()
        assert(f.text:find("status.read_only", 1, true))
    end
end

do
    local f = run("cookbook/godmode_sandbox")
    local calls = 0
    f.game.gameplay.set_damage_taken = function() calls = calls + 1; return true end
    f.on.save_load({ replayed = true })
    f.controls["cb.god_mode"](true)
    assert(calls == 1, "late save replay disabled a ready panel")
    f.on.save_load({ replayed = false })
    f.controls["cb.god_mode"](true)
    assert(calls == 1, "real save load must wait for world readiness")
    f.on.world_ready()
    assert(calls == 2, "ready world did not restore the preference")
end

-- A refused removal keeps the old registration alive. The next update must
-- retain that handle and retry it instead of registering a second multiplier.
local function reject_first_removal(f)
    local counts = { adds = 0, removes = 0, edits = 0 }
    f.game.hooks = { add = function()
        counts.adds = counts.adds + 1
        return {
            set = function() counts.edits = counts.edits + 1; return true end,
            remove = function()
                counts.removes = counts.removes + 1
                if counts.removes == 1 then return false, "still active" end
                return true
            end,
        }
    end }
    return counts
end

do
    local f = run("examples/smart_town_sprint")
    local counts = reject_first_removal(f)
    f.on.world_ready()
    f.on.frame()
    f.controls["Enable town movement boost"](false)
    for i = 2, 3 do f.now = i; f.on.frame() end
    assert(counts.adds == 1 and counts.removes == 2 and f.logs[1] == "still active")
    f.controls["Enable town movement boost"](true)
    f.now = 4
    f.on.frame()
    assert(counts.adds == 2)
end

for _, case in ipairs({
    { "api7_showcase", "opt.wind_hook", "opt.wind_mult" },
    { "world_explorer_api6", "opt.scale_cooldowns", "opt.cooldown_mult" },
    { "world_explorer_api6", "opt.scale_loot", "opt.loot_mult" },
}) do
    local f = run("examples/" .. case[1])
    local counts = reject_first_removal(f)
    f.controls[case[2]](true)
    f.controls[case[3]](1.25)
    assert(counts.adds == 1 and counts.edits == 1)
    f.controls[case[2]](false)
    assert(f.toast == "still active" or f.text:find("still active", 1, true))
    assert(table.remove(f.timers, 1))()
    assert(counts.removes == 2 and counts.adds == 1 and #f.timers == 0)

    f = run("examples/" .. case[1])
    counts = reject_first_removal(f)
    f.controls[case[2]](true)
    f.controls[case[2]](false)
    f.controls[case[2]](true)
    assert(table.remove(f.timers, 1))()
    assert(counts.adds == 1 and counts.removes == 1, "retry removed or duplicated a re-enabled hook")
end

do
    local f = run("examples/world_explorer_api6")
    f.controls["opt.scale_cooldowns"](true)
    assert(f.text:find("hooks.cool_err status.read_only", 1, true))
    f.controls["opt.scale_loot"](true)
    assert(f.text:find("hooks.loot_err status.read_only", 1, true))

    f = run("examples/api7_showcase")
    f.controls["opt.wind_hook"](true)
    assert(f.toast == "status.read_only" and f.level == "warn")
    f.game.hooks = { add = refused }
    f.controls["opt.wind_mult"](1.2)
    assert(f.toast == "request declined")
    f.env.on_unload()

    f = run("examples/smart_town_sprint")
    f.on.world_ready()
    for i = 1, 3 do f.now = i; f.on.frame() end
    assert(#f.logs == 1 and f.logs[1]:find("Approve Changes", 1, true))
    f.game.hooks, f.now = { add = refused }, 4
    f.on.frame()
    assert(f.logs[2] == "request declined")
    f.env.on_unload()
end

do
    local f = run("cookbook/fishing_gathering_qol")
    for _, key in ipairs({ "slider.fish_mult", "slider.bug_mult", "slider.trap_scale",
                          "slider.gather_mult", "check.instant_interact", "check.dragon_anywhere",
                          "check.lock_stamina" }) do
        f.toast = nil
        f.controls[key](key:match("^slider") and 2 or true)
        assert(f.toast == "status.read_only" and f.level == "warn", key)
    end
    f.game.gameplay.set_gather_multiplier = refused
    f.controls["slider.gather_mult"](3)
    assert(f.toast == "request declined")
end

do
    local f = run("cookbook/godmode_sandbox")
    f.controls["cb.god_mode"](true)
    assert(f.text == "status.read_only")
    f.controls["btn.reset_all"]()
    assert(f.toast == "status.read_only" and f.level == "warn")
    f = run("cookbook/godmode_sandbox")
    f.controls["cb.free_fly"](true)
    assert(f.toast == "status.read_only" and f.values["cb.free_fly"] == false)
    f.game.movement.set_free_fly = refused
    f.keys.f7()
    assert(f.text == "request declined" and f.toast == "request declined" and f.level == "warn")
    assert(f.saved.FreeFly == nil and f.saved.NoFallDamage == nil)
    f.game.movement.set_free_fly, f.game.gameplay.set_no_fall_damage = accepted, accepted
    f.keys.f7()
    assert(f.saved.FreeFly and f.saved.NoFallDamage and f.toast == "toast.free_fly_on")
    f.on.title_screen()
    f.keys.f7()
    assert(f.toast == "status.waiting_world" and f.saved.FreeFly)
end

do
    local f = run("examples/where_am_i")
    f.keys["ctrl+f9"]()
    for i, name in ipairs({ "position", "nearest_five", "hp", "in_cutscene" }) do
        f.on.frame { frame = i }
        assert(table.remove(f.timers, 1))()
        local log = f.logs[i + 1]
        assert(log:match("^where_am_i: " .. name .. " elapsed_ms=[%d.]+ frame=" .. i .. " available$"), log)
    end
    assert(#f.timers == 0)
    f.now = f.now + 3
    f.keys["ctrl+f9"]()
    f.on.save_load()
    assert(table.remove(f.timers, 1))()
    assert(#f.logs == 5 and #f.timers == 0)
end

do
    local f = run("examples/hud_overlay")
    -- Actor rows can omit distance. Require the player-position fallback and a full draw.
    f.game.actors = function() return { { actor = 7, character_name = "NPC", x = 4, y = 6, z = 3 } } end
    f.env.bsx.draw.world_label = function(_, _, _, label) f.marker = label; return true end
    f.on.frame()
    assert(f.marker == "NPC hud.dist 5")
    assert(f.cx == 1720 and f.cy == 720 and f.logs[1] == "HUD_OVERLAY_READY")
    f.viewport = { viewport_w = 1280, viewport_h = 720 }
    f.on.frame()
    assert(f.cx == 640 and f.cy == 360)
    assert(f.keys["Ctrl+Alt+H"])
    f.menu.set("ToggleKey", "F8")
    assert(not f.keys["Ctrl+Alt+H"] and f.keys.F8)
    f.keys.F8()
    assert(f.menu.get("Enabled") == false)
    f.menu.set("ToggleKey", "F10") -- busy, keep the previous binding and menu value
    assert(f.menu.get("ToggleKey") == "F8" and f.keys.F8)
    f.keys.F8()
    assert(f.menu.get("Enabled"))
    f.menu.set("ToggleKey", "none")
    assert(next(f.keys) == nil)
end

do
    local f = run("cookbook/perf_hud")
    assert(f.width == 450 + 28 and f.x == 3440 - f.width - 18)
end

print("panel example checks passed")
