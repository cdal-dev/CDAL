-- Camera & Gamepad Studio: interactive Lua API 9 camera rig and right-stick response bench.

local panel = bsx.ui.panel("Camera & Gamepad Studio")
local status_id = panel:text("Waiting for world_ready...")
local readback_id = panel:text("Dist: 1.00 | Offset: (0.00, 0.00, 0.00) | GP: x1.00")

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
}

local s_dist, s_ox, s_oy, s_oz, s_yaw, s_pitch, s_sway
local c_pzoom, c_shake
local s_gpx, s_gpy, s_gidz, s_godz, s_gcurv

local function refresh_ui()
    panel:set_value(s_dist, state.distance_scale)
    panel:set_value(s_ox, state.offset_x)
    panel:set_value(s_oy, state.offset_y)
    panel:set_value(s_oz, state.offset_z)
    panel:set_value(s_yaw, state.yaw_speed)
    panel:set_value(s_pitch, state.pitch_speed)
    panel:set_value(s_sway, state.sway_scale)
    panel:set_value(c_pzoom, state.pitch_zoom)
    panel:set_value(c_shake, state.camera_shake)
    panel:set_value(s_gpx, state.gp_sens_x)
    panel:set_value(s_gpy, state.gp_sens_y)
    panel:set_value(s_gidz, state.gp_inner_dz)
    panel:set_value(s_godz, state.gp_outer_dz)
    panel:set_value(s_gcurv, state.gp_curve)
    local rig = game.camera.rig()
    local gp = game.input.gamepad_camera()
    if rig and gp then
        panel:set_text(readback_id, string.format(
            "Dist: %.2f | Off: (%.2f, %.2f, %.2f) | GP: %.2f/%.2f dz=%.2f curve=%.2f",
            rig.distance_scale, rig.offset_x, rig.offset_y, rig.offset_z,
            gp.sensitivity_x, gp.sensitivity_y, gp.inner_deadzone, gp.curve))
    end
end

local function apply_all(msg)
    if not is_world_ready() then
        panel:set_text(status_id, "Wait for world_ready before applying camera settings")
        return false
    end
    local ok1, e1 = game.camera.set_rig({
        distance_scale = state.distance_scale,
        offset_x = state.offset_x,
        offset_y = state.offset_y,
        offset_z = state.offset_z,
        yaw_speed = state.yaw_speed,
        pitch_speed = state.pitch_speed,
        sway_scale = state.sway_scale,
        pitch_zoom = state.pitch_zoom,
        camera_shake = state.camera_shake,
    })
    local ok2, e2 = game.input.set_gamepad_camera({
        sensitivity_x = state.gp_sens_x,
        sensitivity_y = state.gp_sens_y,
        inner_deadzone = state.gp_inner_dz,
        outer_deadzone = state.gp_outer_dz,
        curve = state.gp_curve,
    })
    if not ok1 or not ok2 then
        panel:set_text(status_id, "Apply error: " .. tostring(e1 or e2))
        return false
    end
    panel:set_text(status_id, msg or "Applied live camera and gamepad rig")
    refresh_ui()
    return true
end

local function run_self_test()
    if not is_world_ready() then
        bsx.log("FAIL self_test: world not ready")
        return
    end
    local ok, err = game.camera.set_rig({
        distance_scale = 1.45,
        offset_x = 0.35,
        offset_y = 0.12,
        offset_z = -0.25,
        yaw_speed = 1.5,
        pitch_speed = 1.3,
        sway_scale = 0.4,
        pitch_zoom = false,
        camera_shake = false,
    })
    if not ok then
        bsx.log("FAIL camera.set_rig: " .. tostring(err))
        panel:set_text(status_id, "Self-test FAILED (camera)")
        return
    end
    local rig = game.camera.rig()
    local gok, gerr = game.input.set_gamepad_camera({
        sensitivity_x = 1.75,
        sensitivity_y = 1.45,
        inner_deadzone = 0.06,
        outer_deadzone = 0.05,
        curve = 0.72,
    })
    if not gok then
        bsx.log("FAIL input.set_gamepad_camera: " .. tostring(gerr))
        panel:set_text(status_id, "Self-test FAILED (gamepad)")
        return
    end
    local gp = game.input.gamepad_camera()
    local pass = rig and math.abs(rig.distance_scale - 1.45) < 0.02
        and rig.pitch_zoom == false and rig.camera_shake == false
        and gp and math.abs(gp.curve - 0.72) < 0.02
    game.camera.reset_rig()
    game.input.reset_gamepad_camera()
    local r2 = game.camera.rig()
    local reverted = r2 and math.abs(r2.distance_scale - 1.0) < 0.02
        and r2.pitch_zoom == true and r2.camera_shake == true
    if pass and reverted then
        bsx.log("PASS camera_gamepad_studio self_test")
        panel:set_text(status_id, "Self-test PASSED (readback + reset verified)")
    else
        bsx.log("FAIL camera_gamepad_studio self_test readback/reset mismatch")
        panel:set_text(status_id, "Self-test FAILED (readback mismatch)")
    end
    refresh_ui()
end

panel:section("Presets")
panel:button("Snappy Action", function()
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
    apply_all("Preset: Snappy Action")
end)
panel:same_line()
panel:button("Cinematic Shoulder", function()
    state.distance_scale = 0.90
    state.offset_x = 0.45
    state.offset_y = 0.14
    state.offset_z = 0.25
    state.yaw_speed = 0.85
    state.pitch_speed = 0.85
    state.sway_scale = 1.15
    state.pitch_zoom = true
    state.camera_shake = true
    apply_all("Preset: Cinematic Shoulder")
end)
panel:same_line()
panel:button("Wide Exploration", function()
    state.distance_scale = 1.65
    state.offset_x = 0.0
    state.offset_y = 0.20
    state.offset_z = -0.35
    state.pitch_zoom = false
    state.camera_shake = false
    apply_all("Preset: Wide Exploration")
end)
panel:same_line()
panel:button("Reset All", function()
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
    if is_world_ready() then
        game.camera.reset_rig()
        game.input.reset_gamepad_camera()
    end
    panel:set_text(status_id, "Reset to vanilla defaults")
    refresh_ui()
end)

panel:section("TPS Camera Rig")
s_dist = panel:slider("Distance Scale", 0.4, 3.0, state.distance_scale, function(v) state.distance_scale = v; apply_all() end)
s_ox = panel:slider("Shoulder Offset X", -1.5, 1.5, state.offset_x, function(v) state.offset_x = v; apply_all() end)
s_oy = panel:slider("Height Offset Y", -1.5, 1.5, state.offset_y, function(v) state.offset_y = v; apply_all() end)
s_oz = panel:slider("Pivot Offset Z", -2.5, 2.5, state.offset_z, function(v) state.offset_z = v; apply_all() end)
s_yaw = panel:slider("Yaw Turn Speed", 0.2, 3.5, state.yaw_speed, function(v) state.yaw_speed = v; apply_all() end)
s_pitch = panel:slider("Pitch Turn Speed", 0.2, 3.5, state.pitch_speed, function(v) state.pitch_speed = v; apply_all() end)
s_sway = panel:slider("Velocity Sway Scale", 0.0, 2.5, state.sway_scale, function(v) state.sway_scale = v; apply_all() end)
c_pzoom = panel:checkbox("Pitch Auto-Zoom", state.pitch_zoom, function(v) state.pitch_zoom = v; apply_all() end)
c_shake = panel:checkbox("Camera Shake", state.camera_shake, function(v) state.camera_shake = v; apply_all() end)

panel:section("Gamepad Right Stick")
s_gpx = panel:slider("Stick Sens X", 0.25, 4.0, state.gp_sens_x, function(v) state.gp_sens_x = v; apply_all() end)
s_gpy = panel:slider("Stick Sens Y", 0.25, 4.0, state.gp_sens_y, function(v) state.gp_sens_y = v; apply_all() end)
s_gidz = panel:slider("Inner Deadzone", 0.0, 0.45, state.gp_inner_dz, function(v) state.gp_inner_dz = v; apply_all() end)
s_godz = panel:slider("Outer Deadzone", 0.0, 0.35, state.gp_outer_dz, function(v) state.gp_outer_dz = v; apply_all() end)
s_gcurv = panel:slider("Response Curve", 0.35, 2.5, state.gp_curve, function(v) state.gp_curve = v; apply_all() end)

panel:section("Verification")
panel:button("Run Self-Test", run_self_test)

bsx.on("save_load", function()
    world_ready = false
    panel:set_text(status_id, "Loading save; waiting for world_ready...")
end)

bsx.on("world_ready", function()
    world_ready = true
    panel:set_text(status_id, "World ready")
    refresh_ui()
end)

if is_world_ready() then
    panel:set_text(status_id, "World ready (reloaded)")
    refresh_ui()
end
