-- Photo Studio: Lua API 4 screenshot studio with Free Cam, roll tilt, DOF override,
-- raycast/camera teleports, time/weather presets, and persistent camera bookmarks.

local T = bsx.i18n.load()

local function clamp(v, lo, hi)
    if type(v) ~= "number" or v ~= v then return lo end
    if v < lo then return lo end
    if v > hi then return hi end
    return v
end

local function trim_utf8(text, max_bytes, ellipsis)
    local s = tostring(text or ""):gsub("[%z\1-\31]", " ")
    if #s <= max_bytes then return s end
    local suf = ellipsis or "..."
    local cap = math.max(1, max_bytes - #suf)
    while cap > 1 do
        local b = string.byte(s, cap + 1)
        if not b or b < 0x80 or b >= 0xC0 then break end
        cap = cap - 1
    end
    return string.sub(s, 1, cap) .. suf
end

local function clamp_text(text)
    return trim_utf8(text, 127, "...")
end

local function toast_msg(msg, level)
    if bsx.ui and bsx.ui.toast then
        bsx.ui.toast(trim_utf8(msg, 159, "..."), { level = level or "info", duration_ms = 2600 })
    end
end

local function json_encode_flat(tbl)
    local keys = {}
    for k in pairs(tbl) do
        if type(k) == "string" then keys[#keys + 1] = k end
    end
    table.sort(keys)
    local lines = { "{" }
    for i = 1, #keys do
        local k = keys[i]
        local v = tbl[k]
        local vs
        if type(v) == "boolean" then
            vs = v and "true" or "false"
        elseif type(v) == "number" then
            vs = string.format("%.6f", v)
        else
            vs = '"' .. tostring(v or ""):gsub('\\', '\\\\'):gsub('"', '\\"') .. '"'
        end
        local comma = (i < #keys) and "," or ""
        lines[#lines + 1] = '  "' .. k .. '": ' .. vs .. comma
    end
    lines[#lines + 1] = "}"
    return table.concat(lines, "\n") .. "\n"
end

local function json_decode_flat(text)
    if type(text) ~= "string" then return nil end
    local out = {}
    local pos = 1
    local len = #text
    while pos <= len do
        local nl = string.find(text, "\n", pos, true)
        local line = nl and string.sub(text, pos, nl - 1) or string.sub(text, pos)
        pos = nl and (nl + 1) or (len + 1)
        local q1 = string.find(line, '"', 1, true)
        if q1 then
            local q2 = string.find(line, '"', q1 + 1, true)
            if q2 then
                local col = string.find(line, ":", q2 + 1, true)
                if col then
                    local key = string.sub(line, q1 + 1, q2 - 1)
                    local val_str = string.sub(line, col + 1)
                    -- trim whitespace and trailing comma with zero-quantifier plain finds
                    while #val_str > 0 and (string.sub(val_str, 1, 1) == " " or string.sub(val_str, 1, 1) == "\t") do
                        val_str = string.sub(val_str, 2)
                    end
                    while #val_str > 0 do
                        local last = string.sub(val_str, -1)
                        if last == " " or last == "\t" or last == "\r" or last == "," then
                            val_str = string.sub(val_str, 1, -2)
                        else
                            break
                        end
                    end
                    if val_str == "true" then
                        out[key] = true
                    elseif val_str == "false" then
                        out[key] = false
                    elseif string.sub(val_str, 1, 1) == '"' and string.sub(val_str, -1) == '"' and #val_str >= 2 then
                        out[key] = string.sub(val_str, 2, -2)
                    else
                        local num = tonumber(val_str)
                        if num ~= nil then out[key] = num end
                    end
                end
            end
        end
    end
    return out
end

local freecam_hotkey = config.string("PhotoStudio", "FreeCamHotkey", "f8")
local freecam_speed = clamp(config.float("PhotoStudio", "FreeCamSpeed", 20.0), 1.0, 200.0)
local fov_deg = clamp(config.float("PhotoStudio", "FovDeg", 65.0), 30.0, 140.0)
local roll_deg = clamp(config.float("PhotoStudio", "RollDeg", 0.0), -180.0, 180.0)
local slowmo_speed = clamp(config.float("PhotoStudio", "SlowMoSpeed", 0.05), 0.05, 1.0)
local dof_override = false
local dof_enabled = config.bool("PhotoStudio", "DofEnabled", false)
local dof_focus = clamp(config.float("PhotoStudio", "DofFocus", 5.0), 0.5, 250.0)
local dof_focal = clamp(config.float("PhotoStudio", "DofFocal", 35.0), 10.0, 200.0)
local dof_aperture = clamp(config.float("PhotoStudio", "DofAperture", 2.8), 1.0, 22.0)
local dof_bokeh = clamp(config.float("PhotoStudio", "DofBokeh", 4.0), 0.0, 16.0)

local freecam_active = false
local fov_active = false
local world_ready = false
local logged_ready = false

local TIME_KEYS = { "time.dawn", "time.noon", "time.golden", "time.dusk", "time.midnight" }
local TIME_HM = { { 6, 0 }, { 12, 0 }, { 17, 30 }, { 19, 30 }, { 0, 0 } }
local WEATHER_KEYS = { "weather.clear", "weather.partly_cloudy", "weather.overcast", "weather.dense_fog", "weather.light_rain", "weather.storm", "weather.snow" }
local WEATHER_PRESETS = {
    { rain = 0.0,  snow = 0.0, precipitation = 0.0,  humidity = 0.20, cloudiness = 0.05, wind_direction = 90,  wind_speed = 2,  fog = 0.0,  cloud_density = 0.04, cloud_alpha = 0.06, sun_brightness = 1.0 },
    { rain = 0.0,  snow = 0.0, precipitation = 0.0,  humidity = 0.40, cloudiness = 0.45, wind_direction = 100, wind_speed = 5,  fog = 0.06, cloud_density = 0.42, cloud_alpha = 0.68, sun_brightness = 0.90 },
    { rain = 0.0,  snow = 0.0, precipitation = 0.05, humidity = 0.72, cloudiness = 0.95, wind_direction = 120, wind_speed = 7,  fog = 0.28, cloud_density = 0.80, cloud_alpha = 0.94, sun_brightness = 0.56 },
    { rain = 0.0,  snow = 0.0, precipitation = 0.0,  humidity = 0.96, cloudiness = 0.65, wind_direction = 90,  wind_speed = 3,  fog = 0.92, cloud_density = 0.60, cloud_alpha = 0.80, sun_brightness = 0.58 },
    { rain = 0.45, snow = 0.0, precipitation = 0.45, humidity = 0.82, cloudiness = 0.82, wind_direction = 150, wind_speed = 10, fog = 0.35, cloud_density = 0.72, cloud_alpha = 0.88, sun_brightness = 0.50 },
    { rain = 1.0,  snow = 0.0, precipitation = 1.0,  humidity = 0.95, cloudiness = 1.0,  wind_direction = 225, wind_speed = 24, fog = 0.52, cloud_density = 0.92, cloud_alpha = 1.0,  sun_brightness = 0.36 },
    { rain = 0.0,  snow = 0.9, precipitation = 0.9,  humidity = 0.85, cloudiness = 0.92, wind_direction = 0,   wind_speed = 11, fog = 0.40, cloud_density = 0.80, cloud_alpha = 0.92, sun_brightness = 0.55 },
}
local BM_KEYS = { "slot.1", "slot.2", "slot.3" }

local time_idx = 2
local weather_idx = 1
local bm_idx = 1
local bookmarks = { {}, {}, {} }

local panel = bsx.ui.panel(T("panel.main_title"))
local dof_panel = bsx.ui.panel(T("panel.dof_title"))

local status_id, pose_id, dof_status_id
local freecam_cb_id, freecam_hk_id, speed_slider_id, fov_slider_id, roll_slider_id
local bm_info_id, bm_combo_id
local dof_ov_cb_id, dof_en_cb_id, dof_focus_id, dof_focal_id, dof_aperture_id, dof_bokeh_id
local freecam_hotkey_handle = nil

local last_status_key, last_status_vars = "status.waiting_world", nil
local last_dof_key, last_dof_vars = "status.dof_waiting", nil
local last_pose_vars = nil

local function render_status()
    if status_id then
        panel:set_text(status_id, clamp_text(T(last_status_key, last_status_vars)))
    end
end

local function set_status_key(key, vars)
    last_status_key = key
    last_status_vars = vars
    render_status()
end

local function render_dof_status()
    if dof_status_id then
        local vars = last_dof_vars
        if last_dof_key == "status.dof_active" and vars then
            vars = {
                state = dof_enabled and T("state.on") or T("state.off"),
                ap = vars.ap,
                focus = vars.focus,
                focal = vars.focal,
            }
        elseif last_dof_key == "status.env_applied" and vars then
            vars = {
                time = T(TIME_KEYS[vars.time_idx] or TIME_KEYS[1]),
                weather = T(WEATHER_KEYS[vars.weather_idx] or WEATHER_KEYS[1]),
            }
        end
        dof_panel:set_text(dof_status_id, clamp_text(T(last_dof_key, vars)))
    end
end

local function set_dof_status_key(key, vars)
    last_dof_key = key
    last_dof_vars = vars
    render_dof_status()
end

local function render_pose()
    if not pose_id then return end
    if last_pose_vars then
        panel:set_text(pose_id, clamp_text(T("status.pose", last_pose_vars)))
    else
        panel:set_text(pose_id, clamp_text(T("status.pose_init")))
    end
end

local function update_bookmark_info()
    if not bm_info_id then return end
    local b = bookmarks[bm_idx]
    if b and b.set then
        panel:set_text(bm_info_id, clamp_text(T("bm.info_set", {
            slot = bm_idx,
            x = string.format("%.1f", b.x or 0),
            y = string.format("%.1f", b.y or 0),
            z = string.format("%.1f", b.z or 0),
            fov = string.format("%.0f", b.fov or 65),
            roll = string.format("%.0f", b.roll or 0),
        })))
    else
        panel:set_text(bm_info_id, clamp_text(T("bm.info_empty", { slot = bm_idx })))
    end
end

local function load_bookmarks_disk()
    if not (bsx.fs and bsx.fs.read) then return update_bookmark_info() end
    local rok, raw = pcall(bsx.fs.read, "bookmarks.json")
    local flat = (rok and type(raw) == "string") and json_decode_flat(raw) or nil
    if not flat then return update_bookmark_info() end
    for i = 1, 3 do
        local pfx = "b" .. tostring(i) .. "_"
        if flat[pfx .. "set"] == true then
            bookmarks[i] = {
                set = true,
                x = tonumber(flat[pfx .. "x"]) or 0,
                y = tonumber(flat[pfx .. "y"]) or 0,
                z = tonumber(flat[pfx .. "z"]) or 0,
                fov = tonumber(flat[pfx .. "fov"]) or 65,
                roll = tonumber(flat[pfx .. "roll"]) or 0,
                dof_ov = flat[pfx .. "dof_ov"] == true,
                dof_en = flat[pfx .. "dof_en"] == true,
                dof_focus = tonumber(flat[pfx .. "dof_focus"]) or 5.0,
                dof_focal = tonumber(flat[pfx .. "dof_focal"]) or 35.0,
                dof_aperture = tonumber(flat[pfx .. "dof_aperture"]) or 2.8,
                dof_bokeh = tonumber(flat[pfx .. "dof_bokeh"]) or 4.0,
            }
        end
    end
    update_bookmark_info()
end

local function save_bookmarks_disk()
    if not (bsx.fs and bsx.fs.write) then return false, "bsx.fs.write unavailable" end
    local flat = {}
    for i = 1, 3 do
        local b = bookmarks[i]
        local pfx = "b" .. tostring(i) .. "_"
        flat[pfx .. "set"] = b.set == true
        if b.set then
            flat[pfx .. "x"] = b.x or 0
            flat[pfx .. "y"] = b.y or 0
            flat[pfx .. "z"] = b.z or 0
            flat[pfx .. "fov"] = b.fov or 65
            flat[pfx .. "roll"] = b.roll or 0
            flat[pfx .. "dof_ov"] = b.dof_ov == true
            flat[pfx .. "dof_en"] = b.dof_en == true
            flat[pfx .. "dof_focus"] = b.dof_focus or 5.0
            flat[pfx .. "dof_focal"] = b.dof_focal or 35.0
            flat[pfx .. "dof_aperture"] = b.dof_aperture or 2.8
            flat[pfx .. "dof_bokeh"] = b.dof_bokeh or 4.0
        end
    end
    return bsx.fs.write("bookmarks.json", json_encode_flat(flat))
end

local function apply_freecam(on, via_hotkey)
    freecam_active = on == true
    panel:set_value(freecam_cb_id, freecam_active)
    if not world_ready then
        set_status_key(freecam_active and "status.freecam_staged" or "status.freecam_off_staged")
        return
    end
    local ok, why = game.camera.set_free_cam(freecam_active)
    if ok then
        local key = freecam_active and "status.freecam_on" or "status.freecam_off"
        set_status_key(key)
        if via_hotkey then toast_msg(T(key), "info") end
        bsx.log("photo_studio: " .. (freecam_active
            and "Free Cam ON (Arrows+PgUp/PgDn or WASD+E/Q, Shift fast, Alt fine; player frozen)"
            or "Free Cam OFF"))
    else
        freecam_active = false
        panel:set_value(freecam_cb_id, false)
        set_status_key("status.freecam_blocked", { reason = tostring(why) })
        toast_msg(T("status.freecam_blocked", { reason = tostring(why) }), "warn")
    end
end

local function rebind_freecam_hotkey(key)
    if freecam_hotkey_handle then bsx.off(freecam_hotkey_handle); freecam_hotkey_handle = nil end
    if type(key) ~= "string" or key == "" then return end
    local ok, res = pcall(bsx.hotkey, key, function()
        apply_freecam(not freecam_active, true)
    end)
    if ok and res then freecam_hotkey_handle = res end
end

local function apply_dof_override()
    if not world_ready then
        set_dof_status_key(dof_override and "status.dof_staged" or "status.dof_native")
        return
    end
    if not dof_override then
        local ok, why = game.camera.set_dof(nil)
        if ok then
            set_dof_status_key("status.dof_restored")
        else
            set_dof_status_key("status.dof_reset_failed", { reason = tostring(why) })
        end
        return
    end
    local ok, why = game.camera.set_dof({
        enabled = dof_enabled,
        focus_distance = dof_focus,
        focal_length = dof_focal,
        aperture = dof_aperture,
        bokeh_size = dof_bokeh,
    })
    if ok then
        set_dof_status_key("status.dof_active", {
            ap = string.format("%.1f", dof_aperture),
            focus = string.format("%.1f", dof_focus),
            focal = string.format("%.0f", dof_focal),
        })
    else
        set_dof_status_key("status.dof_failed", { reason = tostring(why) })
    end
end

local function apply_game_speed(spd, label)
    if not world_ready then return set_status_key("status.waiting_short") end
    local ok, why
    if spd == nil then
        ok, why = game.world.set_game_speed(nil)
    else
        ok, why = game.world.set_game_speed(clamp(spd, 0.05, 5.0))
    end
    if ok then
        set_status_key("status.speed", { label = label })
        toast_msg(T("status.speed", { label = label }), "info")
    else
        set_status_key("status.speed_failed", { reason = tostring(why) })
    end
end

local function build_ui()
    status_id = panel:text(clamp_text(T("status.waiting_world")))
    pose_id = panel:text(clamp_text(T("status.pose_init")))
    dof_status_id = dof_panel:text(clamp_text(T("status.dof_waiting")))

    panel:section(T("sec.freecam"), true)
    freecam_cb_id = panel:checkbox(T("cb.freecam"), freecam_active, function(on)
        apply_freecam(on, false)
    end)
    panel:same_line()
    freecam_hk_id = panel:hotkey(T("hk.freecam"), freecam_hotkey, function(new_key)
        freecam_hotkey = new_key
        rebind_freecam_hotkey(new_key)
        set_status_key("status.freecam_hotkey", { key = tostring(new_key) })
    end)
    speed_slider_id = panel:slider(T("slider.cam_speed"), 1.0, 200.0, freecam_speed, function(val)
        freecam_speed = math.floor(clamp(val, 1.0, 200.0) * 10 + 0.5) / 10
        if world_ready then
            local ok, why = game.camera.set_free_cam_speed(freecam_speed)
            if not ok then set_status_key("status.cam_speed_failed", { reason = tostring(why) }) end
        end
    end)
    fov_slider_id = panel:slider(T("slider.fov"), 30.0, 140.0, fov_deg, function(val)
        fov_active = true
        fov_deg = math.floor(clamp(val, 30.0, 140.0) + 0.5)
        if world_ready then
            local ok, why = game.camera.set_fov(fov_deg)
            if not ok then set_status_key("status.fov_failed", { reason = tostring(why) }) end
        end
    end)
    roll_slider_id = panel:slider(T("slider.roll"), -180.0, 180.0, roll_deg, function(val)
        roll_deg = math.floor(clamp(val, -180.0, 180.0) * 10 + 0.5) / 10
        if world_ready then
            local ok, why = game.camera.set_roll(roll_deg)
            if not ok then set_status_key("status.roll_failed", { reason = tostring(why) }) end
        end
    end)
    panel:button(T("btn.freeze_speed"), function() apply_game_speed(slowmo_speed, string.format("%.2fx", slowmo_speed)) end)
    panel:same_line()
    panel:button(T("btn.slow_speed"), function() apply_game_speed(0.25, "0.25x") end)
    panel:same_line()
    panel:button(T("btn.normal_speed"), function() apply_game_speed(nil, T("speed.native")) end)
    panel:button(T("btn.tp_cam"), function()
        if not world_ready then return set_status_key("status.waiting_short") end
        local pose, pwhy = game.camera.pose()
        if not pose then return set_status_key("status.pose_unavailable", { reason = tostring(pwhy) }) end
        local ok, why = game.world.teleport(pose.x, pose.y, pose.z)
        if ok then
            set_status_key("status.tp_cam_ok", {
                x = string.format("%.1f", pose.x),
                y = string.format("%.1f", pose.y),
                z = string.format("%.1f", pose.z),
            })
            toast_msg(T("toast.tp_cam"), "info")
        else
            set_status_key("status.tp_failed", { reason = tostring(why) })
        end
    end)
    panel:same_line()
    panel:button(T("btn.tp_crosshair"), function()
        if not world_ready then return set_status_key("status.waiting_short") end
        local hit, rwhy = game.world.raycast(400.0)
        if not hit then return set_status_key("status.raycast_failed", { reason = tostring(rwhy) }) end
        if not hit.hit then return set_status_key("status.raycast_no_hit") end
        local ok, why = game.world.teleport(hit.x, hit.y, hit.z, nil, true)
        if ok then
            set_status_key("status.tp_crosshair_ok", {
                dist = string.format("%.1f", hit.distance or 0),
                x = string.format("%.1f", hit.x),
                y = string.format("%.1f", hit.y),
                z = string.format("%.1f", hit.z),
            })
            toast_msg(T("toast.tp_crosshair", { dist = string.format("%.0f", hit.distance or 0) }), "info")
        else
            set_status_key("status.tp_failed", { reason = tostring(why) })
        end
    end)
    panel:same_line()
    panel:button(T("btn.reset_view"), function()
        freecam_active = false
        fov_active = false
        roll_deg = 0.0
        fov_deg = 65.0
        panel:set_value(freecam_cb_id, false)
        panel:set_value(roll_slider_id, 0.0)
        panel:set_value(fov_slider_id, 65.0)
        if world_ready then
            game.camera.set_free_cam(false)
            game.camera.set_roll(0.0)
            game.camera.set_fov(nil)
            game.world.set_game_speed(nil)
        end
        set_status_key("status.view_restored")
        toast_msg(T("toast.view_restored"), "info")
    end)
    panel:end_section()

    panel:section(T("sec.bookmarks"), true)
    bm_info_id = panel:text(clamp_text(T("bm.info_empty", { slot = bm_idx })))
    bm_combo_id = panel:combo(T("combo.bookmark"), T.list(BM_KEYS), bm_idx, function(idx)
        bm_idx = idx
        update_bookmark_info()
    end)
    panel:button(T("btn.save_shot"), function()
        if not world_ready then return set_status_key("status.waiting_short") end
        local pose, why = game.camera.pose()
        if not pose then return set_status_key("status.pose_unavailable", { reason = tostring(why) }) end
        bookmarks[bm_idx] = {
            set = true,
            x = pose.x,
            y = pose.y,
            z = pose.z,
            fov = fov_active and fov_deg or (pose.fov > 1 and pose.fov or fov_deg),
            roll = roll_deg,
            dof_ov = dof_override,
            dof_en = dof_enabled,
            dof_focus = dof_focus,
            dof_focal = dof_focal,
            dof_aperture = dof_aperture,
            dof_bokeh = dof_bokeh,
        }
        update_bookmark_info()
        local ok, sw = save_bookmarks_disk()
        if ok then
            set_status_key("status.shot_saved", { slot = bm_idx })
            toast_msg(T("toast.shot_saved", { slot = bm_idx }), "info")
        else
            set_status_key("status.shot_saved_mem", { reason = tostring(sw) })
        end
    end)
    panel:same_line()
    panel:button(T("btn.load_shot"), function()
        if not world_ready then return set_status_key("status.waiting_short") end
        local b = bookmarks[bm_idx]
        if not (b and b.set) then return set_status_key("status.slot_empty", { slot = bm_idx }) end
        if not freecam_active then apply_freecam(true, false) end
        local ok, why = game.camera.set_free_cam_pos(b.x, b.y, b.z)
        if not ok then return set_status_key("status.shot_load_failed", { reason = tostring(why) }) end
        fov_active = true
        fov_deg = clamp(b.fov or 65.0, 30.0, 140.0)
        roll_deg = clamp(b.roll or 0.0, -180.0, 180.0)
        panel:set_value(fov_slider_id, fov_deg)
        panel:set_value(roll_slider_id, roll_deg)
        game.camera.set_fov(fov_deg)
        game.camera.set_roll(roll_deg)
        dof_override = b.dof_ov == true
        dof_enabled = b.dof_en == true
        dof_focus = clamp(b.dof_focus or 5.0, 0.5, 250.0)
        dof_focal = clamp(b.dof_focal or 35.0, 10.0, 200.0)
        dof_aperture = clamp(b.dof_aperture or 2.8, 1.0, 22.0)
        dof_bokeh = clamp(b.dof_bokeh or 4.0, 0.0, 16.0)
        dof_panel:set_value(dof_ov_cb_id, dof_override)
        dof_panel:set_value(dof_en_cb_id, dof_enabled)
        dof_panel:set_value(dof_focus_id, dof_focus)
        dof_panel:set_value(dof_focal_id, dof_focal)
        dof_panel:set_value(dof_aperture_id, dof_aperture)
        dof_panel:set_value(dof_bokeh_id, dof_bokeh)
        apply_dof_override()
        set_status_key("status.shot_loaded", { slot = bm_idx })
        toast_msg(T("toast.shot_loaded", { slot = bm_idx }), "info")
    end)
    panel:same_line()
    panel:button(T("btn.save_ini"), function()
        if not (config.set and config.save) then return set_status_key("status.config_unavailable") end
        config.set("PhotoStudio", "FreeCamHotkey", freecam_hotkey)
        config.set("PhotoStudio", "FreeCamSpeed", freecam_speed)
        config.set("PhotoStudio", "FovDeg", fov_deg)
        config.set("PhotoStudio", "RollDeg", roll_deg)
        config.set("PhotoStudio", "DofEnabled", dof_enabled)
        config.set("PhotoStudio", "DofFocus", dof_focus)
        config.set("PhotoStudio", "DofFocal", dof_focal)
        config.set("PhotoStudio", "DofAperture", dof_aperture)
        config.set("PhotoStudio", "DofBokeh", dof_bokeh)
        local ok, why = config.save()
        if ok then
            set_status_key("status.ini_saved")
            toast_msg(T("toast.ini_saved"), "info")
        else
            set_status_key("status.ini_failed", { reason = tostring(why) })
        end
    end)
    panel:end_section()

    dof_panel:section(T("sec.dof"), true)
    dof_ov_cb_id = dof_panel:checkbox(T("cb.dof_override"), dof_override, function(on)
        dof_override = on == true
        apply_dof_override()
    end)
    dof_panel:same_line()
    dof_en_cb_id = dof_panel:checkbox(T("cb.dof_blur"), dof_enabled, function(on)
        dof_enabled = on == true
        dof_override = true
        dof_panel:set_value(dof_ov_cb_id, true)
        apply_dof_override()
    end)
    dof_focus_id = dof_panel:slider(T("slider.dof_focus"), 0.5, 250.0, dof_focus, function(val)
        dof_focus = math.floor(clamp(val, 0.5, 250.0) * 10 + 0.5) / 10
        if dof_override then apply_dof_override() end
    end)
    dof_focal_id = dof_panel:slider(T("slider.dof_focal"), 10.0, 200.0, dof_focal, function(val)
        dof_focal = math.floor(clamp(val, 10.0, 200.0) + 0.5)
        if dof_override then apply_dof_override() end
    end)
    dof_aperture_id = dof_panel:slider(T("slider.dof_aperture"), 1.0, 22.0, dof_aperture, function(val)
        dof_aperture = math.floor(clamp(val, 1.0, 22.0) * 10 + 0.5) / 10
        if dof_override then apply_dof_override() end
    end)
    dof_bokeh_id = dof_panel:slider(T("slider.dof_bokeh"), 0.0, 16.0, dof_bokeh, function(val)
        dof_bokeh = math.floor(clamp(val, 0.0, 16.0) * 10 + 0.5) / 10
        if dof_override then apply_dof_override() end
    end)
    dof_panel:button(T("btn.preset_portrait"), function()
        dof_override = true
        dof_enabled = true
        dof_focus, dof_focal, dof_aperture, dof_bokeh = 3.0, 85.0, 1.8, 8.0
        dof_panel:set_value(dof_ov_cb_id, true)
        dof_panel:set_value(dof_en_cb_id, true)
        dof_panel:set_value(dof_focus_id, dof_focus)
        dof_panel:set_value(dof_focal_id, dof_focal)
        dof_panel:set_value(dof_aperture_id, dof_aperture)
        dof_panel:set_value(dof_bokeh_id, dof_bokeh)
        apply_dof_override()
    end)
    dof_panel:same_line()
    dof_panel:button(T("btn.preset_landscape"), function()
        dof_override = true
        dof_enabled = true
        dof_focus, dof_focal, dof_aperture, dof_bokeh = 60.0, 24.0, 11.0, 1.5
        dof_panel:set_value(dof_ov_cb_id, true)
        dof_panel:set_value(dof_en_cb_id, true)
        dof_panel:set_value(dof_focus_id, dof_focus)
        dof_panel:set_value(dof_focal_id, dof_focal)
        dof_panel:set_value(dof_aperture_id, dof_aperture)
        dof_panel:set_value(dof_bokeh_id, dof_bokeh)
        apply_dof_override()
    end)
    dof_panel:same_line()
    dof_panel:button(T("btn.preset_native_dof"), function()
        dof_override = false
        dof_panel:set_value(dof_ov_cb_id, false)
        apply_dof_override()
    end)
    dof_panel:end_section()

    dof_panel:section(T("sec.env"), true)
    dof_panel:combo(T("combo.time"), T.list(TIME_KEYS), time_idx, function(idx) time_idx = idx end)
    dof_panel:combo(T("combo.weather"), T.list(WEATHER_KEYS), weather_idx, function(idx) weather_idx = idx end)
    dof_panel:button(T("btn.apply_env"), function()
        if not world_ready then return set_dof_status_key("status.waiting_short") end
        local hm = TIME_HM[time_idx] or { 12, 0 }
        local ok_t, why_t = game.world.set_time(hm[1], hm[2], 0, true)
        local ok_w, why_w = game.world.set_weather(WEATHER_PRESETS[weather_idx] or WEATHER_PRESETS[1])
        if ok_t and ok_w then
            set_dof_status_key("status.env_applied", { time_idx = time_idx, weather_idx = weather_idx })
            toast_msg(T("status.env_applied", {
                time = T(TIME_KEYS[time_idx] or TIME_KEYS[1]),
                weather = T(WEATHER_KEYS[weather_idx] or WEATHER_KEYS[1]),
            }), "info")
        else
            set_dof_status_key("status.env_partial", { reason = tostring(why_t or why_w) })
        end
    end)
    dof_panel:same_line()
    dof_panel:button(T("btn.reset_env"), function()
        if not world_ready then return set_dof_status_key("status.waiting_short") end
        local ok, why = game.world.reset_weather()
        if ok then
            set_dof_status_key("status.weather_cleared")
        else
            set_dof_status_key("status.reset_failed", { reason = tostring(why) })
        end
    end)
    dof_panel:end_section()

    render_status()
    render_pose()
    update_bookmark_info()
    render_dof_status()
end

build_ui()

bsx.on("language_changed", function()
    panel:set_title(T("panel.main_title"))
    panel:clear()
    dof_panel:set_title(T("panel.dof_title"))
    dof_panel:clear()
    build_ui()
end)

local function reset_state()
    world_ready = false
    logged_ready = false
    freecam_active = false
    fov_active = false
    dof_override = false
    roll_deg = 0.0
    last_pose_vars = nil
    panel:set_value(freecam_cb_id, false)
    panel:set_value(roll_slider_id, 0.0)
    dof_panel:set_value(dof_ov_cb_id, false)
    set_status_key("status.waiting_world")
    set_dof_status_key("status.dof_waiting")
    render_pose()
end

local function on_world_entered()
    if world_ready then return end
    world_ready = true
    rebind_freecam_hotkey(freecam_hotkey)
    load_bookmarks_disk()
    if freecam_speed ~= 20.0 then game.camera.set_free_cam_speed(freecam_speed) end
    if roll_deg ~= 0.0 then game.camera.set_roll(roll_deg) end
    if not logged_ready then
        logged_ready = true
        set_status_key("status.ready", { key = tostring(freecam_hotkey) })
        set_dof_status_key("status.dof_ready")
        bsx.log("PHOTO_STUDIO_READY")
    end
end

bsx.on("world_ready", on_world_entered)
bsx.on("save_load", reset_state)
pcall(bsx.on, "title_screen", reset_state)

local poll_tick = 0
bsx.on("frame", function()
    if not world_ready then
        local ps = game.player_state()
        if ps and ps.world_ready then on_world_entered() end
        return
    end
    poll_tick = poll_tick + 1
    if poll_tick >= 15 then
        poll_tick = 0
        local pose = game.camera.pose()
        local pos = game.player_position()
        if pose then
            local pstr = pos and string.format("(%.1f,%.1f,%.1f)", pos.x, pos.y, pos.z) or "--"
            last_pose_vars = {
                x = string.format("%.1f", pose.x),
                y = string.format("%.1f", pose.y),
                z = string.format("%.1f", pose.z),
                fov = string.format("%.0f", pose.fov),
                player = pstr,
            }
            render_pose()
        end
    end
end)
