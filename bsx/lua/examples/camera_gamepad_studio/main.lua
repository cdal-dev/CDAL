-- Camera & Gamepad Studio: interactive Lua API 9 camera rig and right-stick response bench.

local T = bsx.i18n.load()

local panel = bsx.ui.panel(T("ui.title"))
local status_id
local readback_id

local world_ready = false
local function is_world_ready()
    if world_ready then return true end
    local ps = game.player_state and game.player_state()
    if ps and ps.world_ready then
        world_ready = true
        return true
    end
    return false
end

local state = {
    distance_scale = 1.0,
    offset_x = 0.0,
    offset_y = 0.0,
    offset_z = 0.0,
    yaw_speed = 1.0,
    pitch_speed = 1.0,
    sway_scale = 1.0,
    pitch_zoom = true,
    camera_shake = true,
    gp_sens_x = 1.0,
    gp_sens_y = 1.0,
    gp_inner_dz = 0.15,
    gp_outer_dz = 0.0,
    gp_curve = 1.0,
    status_key = "status.waiting",
    status_vars = nil,
}

local s_dist, s_ox, s_oy, s_oz, s_yaw, s_pitch, s_sway
local c_pzoom, c_shake
local s_gpx, s_gpy, s_gidz, s_godz, s_gcurv

local function clamp_text(text, limit)
    local max_b = limit or 127
    local s = tostring(text or ""):gsub("%z", " ")
    if #s <= max_b then return s end
    local cut = max_b - 3
    while cut > 0 do
        local b = string.byte(s, cut + 1)
        if not b or b < 0x80 or b >= 0xC0 then break end
        cut = cut - 1
    end
    return string.sub(s, 1, cut) .. "..."
end

local function format_status()
    local vars = state.status_vars
    if vars and vars.preset_key then
        local resolved = {}
        for k, v in pairs(vars) do resolved[k] = v end
        resolved.preset = T(vars.preset_key)
        vars = resolved
    end
    return clamp_text(T(state.status_key, vars))
end

local function set_status(key, vars)
    state.status_key = key
    state.status_vars = vars
    if status_id then panel:set_text(status_id, format_status()) end
end

local function format_readback()
    local rig = game.camera.rig()
    local gp = game.input.gamepad_camera()
    if rig and gp then
        return clamp_text(T("readback.live", {
            dist = string.format("%.2f", rig.distance_scale),
            ox = string.format("%.2f", rig.offset_x),
            oy = string.format("%.2f", rig.offset_y),
            oz = string.format("%.2f", rig.offset_z),
            gpx = string.format("%.2f", gp.sensitivity_x),
            gpy = string.format("%.2f", gp.sensitivity_y),
            dz = string.format("%.2f", gp.inner_deadzone),
            curve = string.format("%.2f", gp.curve),
        }))
    end
    return clamp_text(T("readback.default"))
end

local function refresh_ui()
    if s_dist then panel:set_value(s_dist, state.distance_scale) end
    if s_ox then panel:set_value(s_ox, state.offset_x) end
    if s_oy then panel:set_value(s_oy, state.offset_y) end
    if s_oz then panel:set_value(s_oz, state.offset_z) end
    if s_yaw then panel:set_value(s_yaw, state.yaw_speed) end
    if s_pitch then panel:set_value(s_pitch, state.pitch_speed) end
    if s_sway then panel:set_value(s_sway, state.sway_scale) end
    if c_pzoom then panel:set_value(c_pzoom, state.pitch_zoom) end
    if c_shake then panel:set_value(c_shake, state.camera_shake) end
    if s_gpx then panel:set_value(s_gpx, state.gp_sens_x) end
    if s_gpy then panel:set_value(s_gpy, state.gp_sens_y) end
    if s_gidz then panel:set_value(s_gidz, state.gp_inner_dz) end
    if s_godz then panel:set_value(s_godz, state.gp_outer_dz) end
    if s_gcurv then panel:set_value(s_gcurv, state.gp_curve) end
    if readback_id then
        panel:set_text(readback_id, format_readback())
    end
end

-- Keep the last accepted overrides. Reset removes this script's overrides
-- only, so a self-test started without a preset can leave other mods alone.
local applied_rig, applied_pad

local function can_apply()
    if not (game.camera.set_rig and game.input.set_gamepad_camera
        and game.camera.reset_rig and game.input.reset_gamepad_camera) then
        set_status("status.read_only")
        return false
    end
    if not is_world_ready() then
        set_status("status.wait_before_apply")
        return false
    end
    return true
end

local function apply_all(status_key, status_vars)
    if not can_apply() then return false end
    local rig = {
        distance_scale = state.distance_scale,
        offset_x = state.offset_x,
        offset_y = state.offset_y,
        offset_z = state.offset_z,
        yaw_speed = state.yaw_speed,
        pitch_speed = state.pitch_speed,
        sway_scale = state.sway_scale,
        pitch_zoom = state.pitch_zoom,
        camera_shake = state.camera_shake,
    }
    local pad = {
        sensitivity_x = state.gp_sens_x,
        sensitivity_y = state.gp_sens_y,
        inner_deadzone = state.gp_inner_dz,
        outer_deadzone = state.gp_outer_dz,
        curve = state.gp_curve,
    }
    local ok1, e1 = game.camera.set_rig(rig)
    if ok1 then applied_rig = rig end
    local ok2, e2 = game.input.set_gamepad_camera(pad)
    if ok2 then applied_pad = pad end
    refresh_ui()
    if not ok1 or not ok2 then
        set_status("status.apply_err", { err = tostring(e1 or e2) })
        return false
    end
    set_status(status_key or "status.applied", status_vars)
    return true
end

local function matches(expected, actual)
    if not actual then return false end
    for key, value in pairs(expected) do
        if type(value) == "number" then
            if type(actual[key]) ~= "number" or math.abs(value - actual[key]) >= 0.02 then return false end
        elseif actual[key] ~= value then
            return false
        end
    end
    return true
end

local function test_controls()
    local rig = {
        distance_scale = 1.45,
        offset_x = 0.35,
        offset_y = 0.12,
        offset_z = -0.25,
        yaw_speed = 1.5,
        pitch_speed = 1.3,
        sway_scale = 0.4,
        pitch_zoom = false,
        camera_shake = false,
    }
    local pad = {
        sensitivity_x = 1.75,
        sensitivity_y = 1.45,
        inner_deadzone = 0.06,
        outer_deadzone = 0.05,
        curve = 0.72,
    }
    local ok, err = game.camera.set_rig(rig)
    if not ok then return "status.selftest_fail_cam", err end
    local gok, gerr = game.input.set_gamepad_camera(pad)
    if not gok then return "status.selftest_fail_gp", gerr end
    if not matches(rig, game.camera.rig()) or not matches(pad, game.input.gamepad_camera()) then
        return "status.selftest_fail_readback", "temporary values did not match"
    end
end

local function restore_controls(previous, setter, reset)
    for attempt = 1, 2 do
        local called, ok, reason
        if previous then
            called, ok, reason = pcall(setter, previous)
        else
            called, ok, reason = pcall(reset)
        end
        if called and ok then return true end
        bsx.log("self_test restore attempt " .. attempt .. ": " .. tostring(reason or ok))
        -- Drop any partially applied test fields before retrying our old override.
        if previous then pcall(reset) end
    end
    return false
end

local function sync_readback(rig, pad)
    if rig then
        for _, name in ipairs({ "distance_scale", "offset_x", "offset_y", "offset_z", "yaw_speed",
                                "pitch_speed", "sway_scale", "pitch_zoom", "camera_shake" }) do
            if rig[name] ~= nil then state[name] = rig[name] end
        end
    end
    if pad then
        state.gp_sens_x, state.gp_sens_y = pad.sensitivity_x, pad.sensitivity_y
        state.gp_inner_dz, state.gp_outer_dz = pad.inner_deadzone, pad.outer_deadzone
        state.gp_curve = pad.curve
    end
end

local function run_self_test()
    if not can_apply() then return end
    local before_rig, before_pad = game.camera.rig(), game.input.gamepad_camera()
    if not before_rig or not before_pad then
        set_status("status.selftest_fail_readback")
        return
    end
    -- Either setter may fail part way through its fields. Always restore both.
    local called, failure, err = pcall(test_controls)
    local cam_ok = restore_controls(applied_rig, game.camera.set_rig, game.camera.reset_rig)
    local pad_ok = restore_controls(applied_pad, game.input.set_gamepad_camera, game.input.reset_gamepad_camera)
    local after_rig, after_pad = game.camera.rig(), game.input.gamepad_camera()
    if not cam_ok or not pad_ok or not matches(before_rig, after_rig) or not matches(before_pad, after_pad) then
        failure, err = "status.selftest_fail_readback", "restore mismatch"
    elseif not called then
        err, failure = failure, "status.selftest_fail_readback"
    end
    sync_readback(after_rig, after_pad)
    refresh_ui()
    if failure then
        bsx.log("FAIL camera_gamepad_studio self_test: " .. tostring(err))
        set_status(failure)
    else
        bsx.log("PASS camera_gamepad_studio self_test")
        set_status("status.selftest_pass")
    end
end

local function build_panel()
    panel:clear()
    status_id = panel:text(format_status())
    readback_id = panel:text(format_readback())

    panel:section(T("sec.presets"))
    panel:button(T("btn.snappy"), function()
        if not can_apply() then return end
        state.distance_scale = 1.25
        state.offset_x = 0.20
        state.offset_y = 0.08
        state.offset_z = 0.0
        state.yaw_speed = 1.45
        state.pitch_speed = 1.25
        state.sway_scale = 0.5
        state.pitch_zoom = false
        state.camera_shake = true
        state.gp_sens_x = 1.75
        state.gp_sens_y = 1.45
        state.gp_inner_dz = 0.05
        state.gp_outer_dz = 0.06
        state.gp_curve = 0.72
        apply_all("status.preset", { preset_key = "btn.snappy" })
    end)
    panel:same_line()
    panel:button(T("btn.cinematic"), function()
        if not can_apply() then return end
        state.distance_scale = 0.90
        state.offset_x = 0.45
        state.offset_y = 0.14
        state.offset_z = 0.25
        state.yaw_speed = 0.85
        state.pitch_speed = 0.85
        state.sway_scale = 1.15
        state.pitch_zoom = true
        state.camera_shake = true
        apply_all("status.preset", { preset_key = "btn.cinematic" })
    end)
    panel:same_line()
    panel:button(T("btn.wide"), function()
        if not can_apply() then return end
        state.distance_scale = 1.65
        state.offset_x = 0.0
        state.offset_y = 0.20
        state.offset_z = -0.35
        state.pitch_zoom = false
        state.camera_shake = false
        apply_all("status.preset", { preset_key = "btn.wide" })
    end)
    panel:same_line()
    panel:button(T("btn.reset_all"), function()
        if not can_apply() then return end
        local ok1, e1 = game.camera.reset_rig()
        local ok2, e2 = game.input.reset_gamepad_camera()
        if ok1 then applied_rig = nil end
        if ok2 then applied_pad = nil end
        if not ok1 or not ok2 then
            set_status("status.apply_err", { err = tostring(e1 or e2) })
            return
        end
        state.distance_scale = 1.0
        state.offset_x = 0.0
        state.offset_y = 0.0
        state.offset_z = 0.0
        state.yaw_speed = 1.0
        state.pitch_speed = 1.0
        state.sway_scale = 1.0
        state.pitch_zoom = true
        state.camera_shake = true
        state.gp_sens_x = 1.0
        state.gp_sens_y = 1.0
        state.gp_inner_dz = 0.15
        state.gp_outer_dz = 0.0
        state.gp_curve = 1.0
        set_status("status.reset")
        refresh_ui()
    end)

    panel:section(T("sec.camera"))
    s_dist = panel:slider(T("opt.distance_scale"), 0.4, 3.0, state.distance_scale, function(v) state.distance_scale = v; apply_all() end)
    s_ox = panel:slider(T("opt.offset_x"), -1.5, 1.5, state.offset_x, function(v) state.offset_x = v; apply_all() end)
    s_oy = panel:slider(T("opt.offset_y"), -1.5, 1.5, state.offset_y, function(v) state.offset_y = v; apply_all() end)
    s_oz = panel:slider(T("opt.offset_z"), -2.5, 2.5, state.offset_z, function(v) state.offset_z = v; apply_all() end)
    s_yaw = panel:slider(T("opt.yaw_speed"), 0.2, 3.5, state.yaw_speed, function(v) state.yaw_speed = v; apply_all() end)
    s_pitch = panel:slider(T("opt.pitch_speed"), 0.2, 3.5, state.pitch_speed, function(v) state.pitch_speed = v; apply_all() end)
    s_sway = panel:slider(T("opt.sway_scale"), 0.0, 2.5, state.sway_scale, function(v) state.sway_scale = v; apply_all() end)
    c_pzoom = panel:checkbox(T("opt.pitch_zoom"), state.pitch_zoom, function(v) state.pitch_zoom = v; apply_all() end)
    c_shake = panel:checkbox(T("opt.camera_shake"), state.camera_shake, function(v) state.camera_shake = v; apply_all() end)

    panel:section(T("sec.gamepad"))
    s_gpx = panel:slider(T("opt.gp_sens_x"), 0.25, 4.0, state.gp_sens_x, function(v) state.gp_sens_x = v; apply_all() end)
    s_gpy = panel:slider(T("opt.gp_sens_y"), 0.25, 4.0, state.gp_sens_y, function(v) state.gp_sens_y = v; apply_all() end)
    s_gidz = panel:slider(T("opt.gp_inner_dz"), 0.0, 0.45, state.gp_inner_dz, function(v) state.gp_inner_dz = v; apply_all() end)
    s_godz = panel:slider(T("opt.gp_outer_dz"), 0.0, 0.35, state.gp_outer_dz, function(v) state.gp_outer_dz = v; apply_all() end)
    s_gcurv = panel:slider(T("opt.gp_curve"), 0.35, 2.5, state.gp_curve, function(v) state.gp_curve = v; apply_all() end)

    panel:section(T("sec.verification"))
    panel:button(T("btn.selftest"), run_self_test)
end

build_panel()

bsx.on("language_changed", function()
    if panel and panel:active() then
        panel:set_title(T("ui.title"))
        build_panel()
    end
end)

local function leave_world()
    world_ready = false
    set_status("status.loading_save")
end

bsx.on("save_load", leave_world)
bsx.on("title_screen", leave_world)

bsx.on("world_ready", function()
    world_ready = true
    set_status("status.world_ready")
    refresh_ui()
end)

if is_world_ready() then
    set_status("status.world_ready_reloaded")
    refresh_ui()
end
