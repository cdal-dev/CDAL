-- SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0
-- Run with LuaJIT and pass the bsx/lua directory. Drive the real callbacks
-- with deterministic clocks, storage failures and read-only API tables.
local root = assert(arg[1], "expected bsx/lua source directory")
local function noop() end
local function default(_, _, v) return v end

local function fixture()
    local t = {
        event = {}, every = {}, button = {}, input = {}, slider = {}, bus = {}, values = {},
        messages = {}, disk = {}, slot = {}, clock = 1, pos = { x = 10, y = 20, z = 30 },
    }
    local translate = setmetatable({ list = function(keys) return keys end }, {
        __call = function(_, key, vars)
            t.messages[key] = vars or {}
            return key
        end,
    })
    local panel = setmetatable({
        button = function(_, k, fn) t.button[k] = fn end,
        input_text = function(_, k, _, fn) t.input[k] = fn; return k end,
        slider = function(_, k, _, _, _, fn) t.slider[k] = fn; return k end,
        text = function(_, k) return k end,
        set_text = function(_, k, v) t.values[k] = v end,
        set_value = function(_, k, v) t.values[k] = v end,
        listbox = function(_, k, _, _, fn) t.input[k] = fn; return k end,
        set_items = function(_, _, items, index)
            for _, item in ipairs(items) do assert(#item <= 127, "list label too long") end
            t.items, t.index = items, index
        end,
    }, { __index = function() return noop end })
    local config = { int = default, bool = default, float = default, string = default, set = noop, save = noop }
    local bsx = {
        config = config, i18n = { load = function() return translate end },
        on = function(k, fn) t.event[k] = fn end,
        every = function(ms, fn) t.every[ms] = fn end,
        hotkey = noop, log = function(msg) t.log = msg end,
        bus = {
            provide = function(k, fn) t.bus[k] = fn end,
            on = function(k, fn) t.bus[k] = fn end, emit = noop,
        },
        ui = {
            panel = function() return panel end,
            toast = function(msg, opts)
                assert(#msg <= 159)
                t.toast, t.level = msg, opts.level
            end,
        },
        draw = {
            clear = noop, text = noop, rect = function(_, _, w) t.width = w end,
            measure_text = function() return { w = 450, h = 14 } end,
        },
        fs = {
            exists = function(k) return t.disk[k] ~= nil end,
            read = function(k) return t.disk[k] end,
            write = function(k, v)
                if t.disk_error then error("disk full") end
                t.disk[k] = v
                return true
            end,
            delete = function(k)
                if t.disk_error then error("read-only") end
                t.disk[k] = nil
                return true
            end,
        },
        save = {
            get = function(k) return t.slot[k], t.slot_error end,
            set = function(k, v)
                if t.slot_error then return nil, t.slot_error end
                t.slot[k] = v
                return true
            end,
        },
        json = {
            encode = function(obj) t.encoded = obj; return "json" end,
            decode = function() return t.decoded end,
        },
        system = { copy_text = function() t.copied = t.encoded; return true end },
    }
    local game = {
        world = { map_marker = noop }, ui = {}, camera = {}, input = {},
        player_position = function() return t.pos end,
        player_state = function() return { world_ready = true } end, time = noop,
    }
    t.bsx, t.game = bsx, game
    t.load = function(path)
        local env = setmetatable({
            bsx = bsx, config = config, game = game,
            os = { clock = function() return t.clock end, time = function() return 100 end },
        }, { __index = _G })
        local function load_part(name)
            local chunk = assert(loadfile(root .. "/" .. path .. "/" .. name .. ".lua"))
            return setfenv(chunk, env)()
        end
        env.require = load_part
        load_part("main")
        t.unload = env.on_unload
    end
    return t
end

do
    local t = fixture()
    local resets = 0
    t.game.world.set_game_speed = function(speed)
        if not speed then
            resets = resets + 1
            if resets == 1 then return nil, "not ready" end
        end
        t.speed = speed
        return true
    end
    t.load("cookbook/fastload_qol")
    t.event.world_ready()
    assert(resets == 0)
    t.button["btn.toggle_freeze"]()
    t.event.frame()
    assert(t.speed == 0.05 and t.width == 478)
    t.event.title_screen()
    t.event.world_ready()
    assert(resets == 1 and t.speed == 0.05)
    t.clock = 3
    t.event.frame()
    assert(resets == 2 and t.speed == nil)
    t.unload()
    assert(resets == 2)
end

do
    local t = fixture()
    t.load("examples/world_controller")
    local state = t.bus["world_controller.state"]
    t.event.world_ready()
    t.button["btn.apply_time"]()
    assert(t.messages["status.time_blocked"].reason == "status.read_only")
    t.slider["slider.world_speed"](1.5)
    t.slider["slider.map_zoom"](1.8)
    t.button["btn.open_panel"]()
    assert(t.values["slider.world_speed"] == 1 and t.values["slider.map_zoom"] == 1)
    assert(t.messages["status.open_panel_blocked"].reason == "status.read_only")
    t.game.world.set_time_scale = function() return true end
    t.slider["slider.world_speed"](0.5)
    t.game.world.set_map_zoom_scale = function() return true end
    t.slider["slider.map_zoom"](1.8)
    assert(t.values["slider.map_zoom"] == 1.8)
    t.button["btn.save_here"]()
    assert(t.slot["wc.wp.1"] and state().waypoint_count == 1)
    t.event.save_load()
    assert(t.values["slider.map_zoom"] == 1)
    assert(state().waypoint_count == 0)
    t.slot = { ["wc.wp.1"] = "Broken|x|1|2|3" }
    t.event.world_ready()
    assert(state().world_speed == 0.5)
    t.input["input.label"]("New")
    assert(state().waypoint_count == 0 and t.slot["wc.wp.1"] == "Broken|x|1|2|3")
    t.event.title_screen()
    t.slot_error = "co-save is waiting for the loaded slot"
    t.event.world_ready()
    t.button["btn.save_here"]()
    assert(state().waypoint_count == 0)
    t.slot_error, t.clock = nil, 2
    t.slot["wc.wp.1"] = "Fresh|45|50|60|"
    t.event.frame()
    assert(state().waypoint_count == 1 and t.values["input.label"] == "Fresh")
    t.button["btn.teleport"]()
    assert(t.messages["status.tp_blocked"].reason == "status.read_only")
    t.slot_error = "co-save is disabled or unavailable"
    t.button["btn.save_here"]()
    assert(t.messages["status.wp_temporary"].reason == t.slot_error)
    t.slider["slider.map_zoom"](1.8)
    t.event.load_request()
    assert(not state().world_ready and t.values["slider.map_zoom"] == 1)
    t.slot_error, t.slot = nil, {}
    t.event.world_ready({ follows_save = false })
    assert(state().world_ready and state().world_speed == 0.5)
    assert(state().waypoint_count == 1, "same-save travel discarded a temporary waypoint")
    t.game.world.set_map_zoom_scale = function() return nil, "refused" end
    t.slider["slider.map_zoom"](2.3)
    assert(t.values["slider.map_zoom"] == 1, "rejected edit restored pre-travel zoom")
end

do
    local t = fixture()
    local name = string.rep("\228\184\173", 40) .. " A"
    t.disk["bookmarks.json"] = "json"
    t.decoded = {
        { name = name, x = 123456, y = 7890, z = -12345 },
        { name = "B", x = 1, y = 2, z = 3 }, { name = "C", x = 4, y = 5, z = 6 },
    }
    t.load("cookbook/fast_travel_bookmarks")
    assert(t.items[1]:find("... (123456", 1, true))
    assert(#t.items[1]:match("^(.-)%.%.%.") % 3 == 0)
    t.input["list.saved_spots"](3)
    t.input["input.search"](" A")
    assert(#t.items == 1 and t.index == 1)
    t.button["btn.teleport"]()
    assert(t.toast == "status.read_only")
    t.button["btn.copy_json"]()
    assert(t.copied.name == name)
    t.game.world.teleport = function(x) t.warp = x; return true end
    t.button["btn.teleport"]()
    assert(t.warp == 123456)
    t.button["btn.delete"]()
    assert(#t.encoded == 2 and t.encoded[1].name == "B")
    t.input["input.search"]("")
    t.disk_error = true
    t.button["btn.delete"]()
    assert(t.level == "warn" and #t.items == 2)
    t.decoded = { false, {}, t.decoded[1], { name = "Invalid", x = 1, y = 2, z = math.huge } }
    t.load("cookbook/fast_travel_bookmarks")
    assert(#t.items == 1 and t.level == "warn")
end

do
    local t = fixture()
    t.disk["last_location.json"] = "json"
    t.decoded = { x = 100, y = 200, z = 300 }
    t.load("cookbook/resume_anywhere")
    t.event.save_load()
    t.event.save_loaded()
    t.event.world_ready({ follows_save = true })
    assert(not t.width and t.messages["status.read_only"])
    t.disk_error, t.slot_error = true, "co-save is disabled or unavailable"
    t.button["btn.save_now"]()
    assert(t.level == "warn" and t.toast == "status.storage_error")
    t.game.world.teleport = function(x) t.warp = x; return true end
    t.button["btn.tp_now"]()
    assert(t.warp == 100)
    t.slot_error = nil
    t.button["btn.save_now"]()
    assert(t.level == "ok" and t.messages["status.saved"].source == "src.cosave")
    t.button["btn.tp_now"]()
    assert(t.warp == 10)
    t.disk_error = false
    t.button["btn.save_now"]()
    assert(t.messages["status.saved"].source == "src.cosave_disk")
    t.slot_error = "co-save is disabled or unavailable"
    t.button["btn.save_now"]()
    assert(t.messages["status.saved"].source == "src.disk")
end

-- A disk record can belong to a different save. Do not select or erase it
-- while a potentially newer slot is still loading.
local function pending_resume()
    local t = fixture()
    t.disk["last_location.json"] = "disk"
    t.slot_error = "co-save is waiting for the loaded slot"
    t.bsx.json.decode = function(raw)
        if raw == "disk" then return { x = 100, y = 200, z = 300, ts = 10 } end
        if raw == "slot" then return { x = 400, y = 500, z = 600, ts = 20 } end
    end
    t.game.world.teleport = function(x) t.warp = x; return true end
    t.load("cookbook/resume_anywhere")
    return t
end

do
    local t = pending_resume()
    t.event.world_ready({ follows_save = true })
    t.button["btn.tp_now"]()
    t.button["btn.save_now"]()
    t.button["btn.clear"]()
    assert(not t.warp and t.disk["last_location.json"] == "disk" and t.level == "warn")
    t.slot_error, t.slot["ra.state"], t.clock = nil, "slot", 2
    t.event.frame()
    assert(t.warp == 400)
    t.warp = nil
    t.button["btn.tp_now"]()
    assert(t.warp == 400)
    t.disk_error = true
    t.button["btn.clear"]()
    assert(t.level == "warn" and t.slot["ra.state"] == "slot")
    t.disk_error = false
    t.bsx.save.set = function() return nil, "rejected" end
    t.button["btn.clear"]()
    assert(t.level == "warn" and t.disk["last_location.json"] == "disk")
end

do
    local t = pending_resume()
    -- Reloading a script in an existing world does not replay world_ready.
    t.slot_error, t.slot["ra.state"] = nil, "slot"
    t.button["btn.tp_now"]()
    assert(t.warp == 400)
    t.event.save_load()
    t.slot_error, t.slot["ra.state"], t.warp = "co-save is waiting for the loaded slot", nil, nil
    t.event.world_ready({ follows_save = true })
    t.clock, t.slot_error = 8, nil
    t.event.frame()
    assert(not t.warp, "late CoSave caused an unexpected teleport")
    t.button["btn.tp_now"]()
    assert(t.warp == 100, "empty slot should still use the disk fallback")
end

do
    local t = pending_resume()
    t.event.world_ready({ follows_save = true })
    t.event.title_screen()
    t.slot_error, t.slot["ra.state"], t.clock = nil, "slot", 2
    t.event.frame()
    assert(not t.warp, "queued resume survived world exit")
end

do
    local t = fixture()
    t.disk["load_history.csv"] = "Travel,2,100,1,0\n"
    t.bsx.config.bool = function(_, key, v) if key == "SaveCSV" then return false end return v end
    t.load("cookbook/load_profiler")
    t.disk_error = true
    t.button["btn.clear"]()
    assert(t.level == "warn" and t.disk["load_history.csv"])
    t.disk_error = false
    t.button["btn.clear"]()
    assert(t.toast == "toast.cleared" and not t.disk["load_history.csv"])
end

do
    local t = fixture()
    t.load("cookbook/dps_meter")
    t.event.world_ready()
    t.event.combat_damage({ is_player_attacker = true, amount = 100 })
    t.clock = 2
    t.every[250]()
    assert(tonumber(t.messages["hud.line1"].dps) == 100)
    assert(tonumber(t.messages["hud.line1"].dps5) == 20)
    t.event.battle_state({ in_battle = false })
    t.event.combat_damage({ is_player_target = true, amount = 10 })
    t.clock = 3
    t.every[250]()
    local line = t.messages["hud.line1"]
    assert(tonumber(line.dps) == 0 and tonumber(line.dps5) == 0)
    t.event.title_screen()
    t.every[250]()
    assert(t.messages["hud.line1"].state == "hud.state_idle")
    assert(tonumber(t.messages["hud.line2"].dmg) == 100)
end

do
    local t = fixture()
    local camera, input = t.game.camera, t.game.input
    local rig, pad
    camera.rig = function() return rig end
    input.gamepad_camera = function() return pad end
    t.load("examples/camera_gamepad_studio")
    t.button["btn.snappy"]()
    t.button["btn.reset_all"]()
    t.button["btn.selftest"]()
    assert(t.messages["status.read_only"])
    camera.set_rig = function(v) rig = v; return true end
    camera.reset_rig = function() rig = nil; return true end
    input.set_gamepad_camera = function(v) pad = v; return true end
    input.reset_gamepad_camera = function() pad = nil; return true end
    t.load("examples/camera_gamepad_studio")
    t.slider["opt.distance_scale"](1.27)
    t.button["btn.selftest"]()
    assert(t.messages["status.selftest_pass"] and rig.distance_scale == 1.27)
    assert(t.values["opt.distance_scale"] == 1.27)
    input.set_gamepad_camera = function(v)
        pad = v
        if v.curve == 0.72 then return nil, "failed after partial update" end
        return true
    end
    t.button["btn.selftest"]()
    assert(t.messages["status.selftest_fail_gp"] and rig.distance_scale == 1.27 and pad.curve == 1)
    input.set_gamepad_camera = function(v) pad = v; return true end
    local attempts = 0
    camera.set_rig = function(v)
        if v.distance_scale == 1.27 then
            attempts = attempts + 1
            if attempts == 1 then return nil, "transient restore refusal" end
        end
        rig = v
        return true
    end
    t.button["btn.selftest"]()
    assert(attempts == 2 and rig.distance_scale == 1.27 and t.values["opt.distance_scale"] == 1.27)
    local defaults = {}
    for key, value in pairs(rig) do defaults[key] = value end
    defaults.distance_scale = 1
    camera.reset_rig = function() rig = defaults; return true end
    camera.set_rig = function(v)
        if v.distance_scale == 1.27 then return nil, "persistent restore refusal" end
        rig = v
        return true
    end
    t.button["btn.selftest"]()
    assert(t.messages["status.selftest_fail_readback"] and rig == defaults and t.values["opt.distance_scale"] == 1)
end

print("State and persistence examples OK")
