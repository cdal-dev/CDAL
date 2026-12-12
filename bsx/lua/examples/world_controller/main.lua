-- World Controller: Lua API 4 changes-tier overlay panel for time, weather, speed scale, waypoints, and map pin teleport.

local T = bsx.i18n.load()

-- Unapproved Changes scripts still get the read-only world and UI tables.
local function request_change(fn, ...)
    if not fn then return nil, T("status.read_only") end
    return fn(...)
end

local function clamp(value, low, high)
    if type(value) ~= "number" or value ~= value then return low end
    if value < low then return low end
    if value > high then return high end
    return value
end

local function is_finite(v)
    return type(v) == "number" and v == v and v > -math.huge and v < math.huge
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

local same_day = config.bool("Controller", "SameDay", true)
local selected_hour = math.floor(clamp(config.int("Controller", "DefaultHour", 12), 0, 23))

local TIME_PRESET_KEYS = { "time.dawn", "time.noon", "time.dusk", "time.midnight" }
local TIME_PRESET_HOURS = { 6, 12, 18, 0 }
local WEATHER_KEYS = {
    "weather.clear", "weather.partly_cloudy", "weather.overcast", "weather.dense_fog",
    "weather.light_rain", "weather.storm", "weather.snow", "weather.blizzard",
}
local WEATHER_CANONICAL = {
    "Clear", "Partly Cloudy", "Overcast", "Dense Fog",
    "Light Rain", "Storm", "Snow", "Blizzard",
}
local WEATHER_PRESETS = {
    { rain = 0.0,  snow = 0.0, precipitation = 0.0,  humidity = 0.20, cloudiness = 0.05, wind_direction = 90,  wind_speed = 2,  fog = 0.0,  cloud_density = 0.04, cloud_alpha = 0.06, cloud_speed = 0.5, sun_brightness = 1.0,  wetness = 0.0,  dust = 0.0 },
    { rain = 0.0,  snow = 0.0, precipitation = 0.0,  humidity = 0.40, cloudiness = 0.45, wind_direction = 100, wind_speed = 5,  fog = 0.06, cloud_density = 0.42, cloud_alpha = 0.68, cloud_speed = 0.8, sun_brightness = 0.90, wetness = 0.0,  dust = 0.0 },
    { rain = 0.0,  snow = 0.0, precipitation = 0.05, humidity = 0.72, cloudiness = 0.95, wind_direction = 120, wind_speed = 7,  fog = 0.28, cloud_density = 0.80, cloud_alpha = 0.94, cloud_speed = 1.0, sun_brightness = 0.56, wetness = 0.10, dust = 0.0 },
    { rain = 0.0,  snow = 0.0, precipitation = 0.0,  humidity = 0.96, cloudiness = 0.65, wind_direction = 90,  wind_speed = 3,  fog = 0.92, cloud_density = 0.60, cloud_alpha = 0.80, cloud_speed = 0.4, sun_brightness = 0.58, wetness = 0.15, dust = 0.0 },
    { rain = 0.45, snow = 0.0, precipitation = 0.45, humidity = 0.82, cloudiness = 0.82, wind_direction = 135, wind_speed = 10, fog = 0.35, cloud_density = 0.72, cloud_alpha = 0.88, cloud_speed = 1.2, sun_brightness = 0.50, wetness = 0.60, dust = 0.0 },
    { rain = 1.0,  snow = 0.0, precipitation = 1.0,  humidity = 0.95, cloudiness = 1.0,  wind_direction = 225, wind_speed = 24, fog = 0.52, cloud_density = 0.92, cloud_alpha = 1.0,  cloud_speed = 2.2, sun_brightness = 0.36, wetness = 1.0,  dust = 0.0 },
    { rain = 0.0,  snow = 0.9, precipitation = 0.9,  humidity = 0.85, cloudiness = 0.92, wind_direction = 0,   wind_speed = 11, fog = 0.40, cloud_density = 0.80, cloud_alpha = 0.92, cloud_speed = 1.0, sun_brightness = 0.55, wetness = 0.0,  dust = 0.0 },
    { rain = 0.0,  snow = 1.0, precipitation = 1.0,  humidity = 0.98, cloudiness = 1.0,  wind_direction = 315, wind_speed = 28, fog = 0.78, cloud_density = 0.96, cloud_alpha = 1.0,  cloud_speed = 2.6, sun_brightness = 0.40, wetness = 0.0,  dust = 0.5 },
}
local SLOT_KEYS = { "slot.1", "slot.2", "slot.3", "slot.4" }
local WP_DEFAULT_KEYS = { "wp.default_1", "wp.default_2", "wp.default_3", "wp.default_4" }

local QUICK_PANELS = {
    "InventoryEquipmentPanel",
    "QuestMenuPanel",
    "QuestMenuPanel2",
    "SkillTreePanel",
    "KnowledgePanel2",
    "WorldMapView",
    "ChallengeMenuPanel2",
    "FactionQuestMenuPanel",
    "PlayGuideView",
    "AlertHistoryView",
    "PetView",
    "LogoutView",
}

local wx_cur = {
    rain = 0.0, snow = 0.0, precipitation = 0.0, humidity = 0.20, cloudiness = 0.05,
    wind_direction = 90.0, wind_speed = 2.0, fog = 0.0, cloud_density = 0.04,
    cloud_alpha = 0.06, cloud_speed = 0.5, sun_brightness = 1.0, wetness = 0.0, dust = 0.0,
}
local wx_dirty = false
local last_wx_push = 0.0
local last_wx_log = 0.0

local time_preset_idx = 2
local weather_preset_idx = 1
local active_slot = 1
local world_ready = false
local logged_panel = false
local logged_ready = false
local freeze_time = false
local freeze_countdown = 0
local world_speed = 1.0
local allow_bus_teleports = config.bool("Controller", "AllowBusTeleports", true)
local quick_panel_idx = 1
local map_zoom_scale = 1.0
local last_speed_log = 0

local function empty_waypoints()
    local slots = {}
    for i, key in ipairs(WP_DEFAULT_KEYS) do
        slots[i] = { label = T(key), custom_label = false, set = false }
    end
    return slots
end

local waypoints, retry_waypoints_at = empty_waypoints(), nil

local panel = bsx.ui.panel(T("panel.main_title"))
local tools_panel = bsx.ui.panel(T("panel.tools_title"))

local status_id, time_combo_id, hour_slider_id, freeze_cb_id, weather_combo_id, speed_slider_id
local slot_combo_id, label_input_id, slot_info_id, pin_info_id
local tools_status_id, map_zoom_info_id, map_zoom_slider_id, observed_panels_id
local sld_cloud_id, sld_rain_id, sld_snow_id, sld_fog_id, sld_wind_id, sld_cspeed_id, sld_sun_id, sld_dust_id

local last_status_key, last_status_vars = "status.waiting_world", nil
local last_tools_key, last_tools_vars = "status.tools_waiting", nil

local function render_status()
    if not status_id then return end
    local vars = last_status_vars
    if last_status_key == "status.weather_applied" and vars and vars.weather_idx then
        vars = { preset = T(WEATHER_KEYS[vars.weather_idx] or WEATHER_KEYS[1]) }
    end
    panel:set_text(status_id, clamp_text(T(last_status_key, vars)))
end

local function set_status(key, vars)
    last_status_key = key
    last_status_vars = vars
    render_status()
end

local function render_tools_status()
    if tools_status_id then
        tools_panel:set_text(tools_status_id, clamp_text(T(last_tools_key, last_tools_vars)))
    end
end

local function set_tools_status(key, vars)
    last_tools_key = key
    last_tools_vars = vars
    render_tools_status()
end

local function sanitize_label(text, fallback)
    local s = tostring(text or ""):gsub("[%z|\r\n]", " "):gsub("^%s+", ""):gsub("%s+$", "")
    if s == "" then return fallback end
    return trim_utf8(s, 32, "")
end

local function update_slot_ui()
    local wp = waypoints[active_slot]
    if label_input_id then panel:set_value(label_input_id, wp.label) end
    if not slot_info_id then return end
    if wp.set then
        local yaw = wp.yaw_deg and T("wp.info_yaw", { yaw = string.format("%.0f", wp.yaw_deg) }) or ""
        panel:set_text(slot_info_id, clamp_text(T("wp.info_set", {
            label = wp.label,
            x = string.format("%.1f", wp.x),
            y = string.format("%.1f", wp.y),
            z = string.format("%.1f", wp.z),
            yaw = yaw,
        })))
    else
        panel:set_text(slot_info_id, clamp_text(T("wp.info_empty", { label = wp.label })))
    end
end

local function encode_waypoint(wp)
    return string.format("%s|%.17g|%.17g|%.17g|%s",
        sanitize_label(wp.label, T("wp.fallback")), wp.x, wp.y, wp.z,
        wp.yaw_deg and string.format("%.17g", wp.yaw_deg) or "")
end

local function split_pipe_fields(raw)
    local parts = {}
    local pos = 1
    while true do
        local sep = string.find(raw, "|", pos, true)
        if not sep then
            parts[#parts + 1] = string.sub(raw, pos)
            break
        end
        parts[#parts + 1] = string.sub(raw, pos, sep - 1)
        pos = sep + 1
    end
    return parts
end

local function load_waypoints()
    local slots = empty_waypoints()
    retry_waypoints_at = nil
    for i = 1, #slots do
        local raw, why = bsx.save.get("wc.wp." .. tostring(i))
        if why then
            if why == "co-save is waiting for the loaded slot" then
                if last_status_key ~= "status.wp_loading" then set_status("status.wp_loading") end
                retry_waypoints_at = os.clock() + 0.25
            end
            return
        end
        if type(raw) == "string" then
            local parts = split_pipe_fields(raw)
            local x, y, z = tonumber(parts[2]), tonumber(parts[3]), tonumber(parts[4])
            local yaw = tonumber(parts[5])
            if (#parts == 4 or #parts == 5) and parts[1] ~= ""
                and is_finite(x) and is_finite(y) and is_finite(z)
                and (not parts[5] or parts[5] == "" or is_finite(yaw)) then
                slots[i] = {
                    label = sanitize_label(parts[1], T("wp.slot_fallback", { slot = i })),
                    custom_label = true, set = true, x = x, y = y, z = z, yaw_deg = yaw,
                }
            end
        end
    end
    waypoints = slots
    update_slot_ui()
end

local function waypoints_ready()
    if world_ready and not retry_waypoints_at then return true end
    set_status(world_ready and "status.wp_loading" or "status.waiting_world")
    update_slot_ui()
    return false
end

local function store_waypoint(wp)
    local ok, why = bsx.save.set("wc.wp." .. tostring(active_slot), encode_waypoint(wp))
    -- CoSave is optional. A failed write is usable only in this world.
    update_slot_ui()
    if not ok then
        set_status("status.wp_temporary", { reason = tostring(why) })
        bsx.log("world_controller: Temporary waypoint: " .. tostring(why))
    end
    return ok
end

local function sync_weather_sliders(p)
    for k, v in pairs(p) do wx_cur[k] = v end
    if sld_cloud_id then tools_panel:set_value(sld_cloud_id, wx_cur.cloudiness) end
    if sld_rain_id then tools_panel:set_value(sld_rain_id, wx_cur.rain) end
    if sld_snow_id then tools_panel:set_value(sld_snow_id, wx_cur.snow) end
    if sld_fog_id then tools_panel:set_value(sld_fog_id, wx_cur.fog) end
    if sld_wind_id then tools_panel:set_value(sld_wind_id, wx_cur.wind_speed) end
    if sld_cspeed_id then tools_panel:set_value(sld_cspeed_id, wx_cur.cloud_speed) end
    if sld_sun_id then tools_panel:set_value(sld_sun_id, wx_cur.sun_brightness) end
    if sld_dust_id then tools_panel:set_value(sld_dust_id, wx_cur.dust) end
end

local function push_weather_tbl(tbl, preset_idx, always_log)
    local ok, why = request_change(game.world.set_weather, tbl)
    if not ok then
        local log_msg = "Weather blocked: " .. tostring(why)
        set_status("status.weather_blocked", { reason = tostring(why) })
        return bsx.log("world_controller: " .. log_msg)
    end
    local log_note
    if preset_idx then
        set_status("status.weather_applied", { weather_idx = preset_idx })
        log_note = "Applied weather: " .. (WEATHER_CANONICAL[preset_idx] or "Clear")
    else
        local c = string.format("%.0f", (tbl.cloudiness or 0) * 100)
        local f = string.format("%.0f", (tbl.fog or 0) * 100)
        local r = string.format("%.0f", (tbl.rain or 0) * 100)
        set_status("status.weather_custom", { clouds = c, fog = f, rain = r })
        log_note = string.format("Weather clouds=%s%% fog=%s%% rain=%s%%", c, f, r)
    end
    local now = os.clock()
    if always_log or (now - last_wx_log >= 0.6) then
        last_wx_log = now
        bsx.bus.emit("world_controller.applied", {
            kind = "weather",
            preset = preset_idx and ("Applied weather: " .. (WEATHER_CANONICAL[preset_idx] or "Clear")) or "custom",
        })
        bsx.log("world_controller: " .. log_note)
    end
end

local function apply_speed(val, always_log)
    local target = clamp(val, 0.1, 2.0)
    local ok, why = request_change(game.world.set_time_scale, target)
    if not ok then
        if speed_slider_id then panel:set_value(speed_slider_id, world_speed) end
        local log_msg = "Speed blocked: " .. tostring(why)
        set_status("status.speed_blocked", { reason = tostring(why) })
        return bsx.log("world_controller: " .. log_msg)
    end
    world_speed = target
    if speed_slider_id then panel:set_value(speed_slider_id, world_speed) end
    local spd_str = string.format("%.2f", world_speed)
    set_status("status.speed_applied", { speed = spd_str })
    bsx.bus.emit("world_controller.applied", { kind = "time_scale", scale = world_speed })
    local now = os.clock()
    if always_log or (now - last_speed_log >= 0.5) then
        last_speed_log = now
        bsx.log("world_controller: World speed " .. spd_str .. "x")
    end
end

local function on_wx_slider()
    wx_cur.cloud_density = wx_cur.cloudiness <= 0.08 and 0.04 or clamp(0.25 + wx_cur.cloudiness * 0.68, 0.0, 0.98)
    wx_cur.cloud_alpha = wx_cur.cloudiness <= 0.08 and 0.06 or clamp(0.45 + wx_cur.cloudiness * 0.55, 0.0, 1.0)
    wx_cur.precipitation = math.max(wx_cur.rain, wx_cur.snow)
    wx_cur.humidity = math.max(wx_cur.fog, wx_cur.precipitation)
    wx_cur.wetness = clamp(wx_cur.rain * 0.9, 0.0, 1.0)
    wx_dirty = true
end

local function update_pin_status()
    if pin_info_id then
        local pin = game.world.map_marker()
        if pin then
            panel:set_text(pin_info_id, clamp_text(T("status.pin_coords", {
                x = string.format("%.1f", pin.x),
                y = string.format("%.1f", pin.y),
                z = string.format("%.1f", pin.z),
            })))
        else
            panel:set_text(pin_info_id, clamp_text(T("status.pin_hint")))
        end
    end
    if map_zoom_info_id then
        local zoom = game.world.map_zoom and game.world.map_zoom()
        if zoom then
            tools_panel:set_text(map_zoom_info_id, clamp_text(T("status.map_zoom_info", {
                zoom = string.format("%.2f", zoom),
                scale = string.format("%.2f", map_zoom_scale),
            })))
        else
            tools_panel:set_text(map_zoom_info_id, clamp_text(T("status.map_zoom_init")))
        end
    end
    if observed_panels_id then
        local obs = game.ui and game.ui.observed_panels and game.ui.observed_panels()
        local cnt = obs and #obs or 0
        tools_panel:set_text(observed_panels_id, clamp_text(T("status.observed_ui", { count = cnt })))
    end
end

local function build_main_panel()
    status_id = panel:text(clamp_text(T("status.waiting_world")))

    panel:section(T("sec.time_weather"), true)
    time_combo_id = panel:combo(T("combo.time_preset"), T.list(TIME_PRESET_KEYS), time_preset_idx, function(idx)
        time_preset_idx = idx
        selected_hour = TIME_PRESET_HOURS[idx] or 12
        panel:set_value(hour_slider_id, selected_hour)
    end)

    hour_slider_id = panel:slider(T("slider.hour"), 0.0, 23.0, selected_hour, function(value)
        selected_hour = math.floor(clamp(value + 0.5, 0, 23))
    end)

    panel:button(T("btn.apply_time"), function()
        local hour = math.floor(clamp(selected_hour, 0, 23))
        local ok, why = request_change(game.world.set_time, hour, 0, 0, same_day)
        if not ok then
            local log_msg = "Time blocked: " .. tostring(why)
            set_status("status.time_blocked", { reason = tostring(why) })
            return bsx.log("world_controller: " .. log_msg)
        end
        local hh = string.format("%02d", hour)
        set_status("status.time_applied", { hour = hh, same_day = tostring(same_day) })
        bsx.bus.emit("world_controller.applied", { kind = "time", hour = hour })
        bsx.log(string.format("world_controller: Applied time %s:00 (same_day=%s)", hh, tostring(same_day)))
    end)
    panel:same_line()
    freeze_cb_id = panel:checkbox(T("cb.freeze_time"), freeze_time, function(checked)
        freeze_time = checked
        freeze_countdown = 0
        local hh = string.format("%02d", math.floor(clamp(selected_hour, 0, 23)))
        if checked then
            set_status("status.freeze_on", { hour = hh })
            bsx.log(string.format("world_controller: Freeze Time enabled (%s:00)", hh))
        else
            set_status("status.freeze_off")
            bsx.log("world_controller: Freeze Time disabled")
        end
    end)

    weather_combo_id = panel:combo(T("combo.weather_preset"), T.list(WEATHER_KEYS), weather_preset_idx, function(idx)
        weather_preset_idx = idx
        local preset = WEATHER_PRESETS[idx] or WEATHER_PRESETS[1]
        sync_weather_sliders(preset)
    end)

    panel:button(T("btn.apply_weather"), function()
        local preset = WEATHER_PRESETS[weather_preset_idx] or WEATHER_PRESETS[1]
        sync_weather_sliders(preset)
        wx_dirty = false
        push_weather_tbl(wx_cur, weather_preset_idx, true)
    end)
    panel:same_line()
    panel:button(T("btn.reset_weather"), function()
        wx_dirty = false
        local ok, why = request_change(game.world.reset_weather)
        if not ok then
            local log_msg = "Weather reset blocked: " .. tostring(why)
            set_status("status.weather_reset_blocked", { reason = tostring(why) })
            return bsx.log("world_controller: " .. log_msg)
        end
        set_status("status.weather_reset")
        bsx.bus.emit("world_controller.applied", { kind = "weather_reset" })
        bsx.log("world_controller: Reset weather override")
    end)

    speed_slider_id = panel:slider(T("slider.world_speed"), 0.1, 2.0, world_speed, function(value)
        apply_speed(value, false)
    end)
    panel:button(T("btn.speed_05x"), function() apply_speed(0.5, true) end)
    panel:same_line()
    panel:button(T("btn.speed_10x"), function() apply_speed(1.0, true) end)
    panel:same_line()
    panel:button(T("btn.speed_15x"), function() apply_speed(1.5, true) end)
    panel:end_section()

    panel:section(T("sec.waypoints"), true)
    slot_combo_id = panel:combo(T("combo.wp_slot"), T.list(SLOT_KEYS), active_slot, function(idx)
        active_slot = idx
        update_slot_ui()
    end)

    label_input_id = panel:input_text(T("input.label"), waypoints[active_slot].label, function(text)
        if not waypoints_ready() then return end
        local wp = waypoints[active_slot]
        wp.label = sanitize_label(text, T("wp.slot_fallback", { slot = active_slot }))
        wp.custom_label = true
        if wp.set then store_waypoint(wp) else update_slot_ui() end
    end)

    slot_info_id = panel:text(clamp_text(T("wp.info_empty", { label = waypoints[active_slot].label })))

    panel:button(T("btn.save_here"), function()
        if not waypoints_ready() then return end
        local pos, why = game.player_position()
        if not pos then
            local log_msg = "Position unavailable: " .. tostring(why)
            set_status("status.pos_unavailable", { reason = tostring(why) })
            return bsx.log("world_controller: " .. log_msg)
        end
        local wp = waypoints[active_slot]
        wp.set = true
        wp.x, wp.y, wp.z, wp.yaw_deg = pos.x, pos.y, pos.z, pos.yaw_deg
        if not store_waypoint(wp) then return end
        set_status("status.wp_saved", {
            label = wp.label,
            x = string.format("%.1f", wp.x),
            y = string.format("%.1f", wp.y),
            z = string.format("%.1f", wp.z),
        })
        bsx.log(string.format("world_controller: Saved %s at (%.1f, %.1f, %.1f)", wp.label, wp.x, wp.y, wp.z))
    end)
    panel:same_line()
    panel:button(T("btn.teleport"), function()
        if not waypoints_ready() then return end
        local wp = waypoints[active_slot]
        if not wp.set then
            set_status("status.wp_no_coords", { label = wp.label })
            return bsx.log("world_controller: " .. wp.label .. " has no saved coordinates")
        end
        local ok, why = request_change(game.world.teleport, wp.x, wp.y, wp.z, wp.yaw_deg)
        if not ok then
            local log_msg = "Teleport blocked: " .. tostring(why)
            set_status("status.tp_blocked", { reason = tostring(why) })
            return bsx.log("world_controller: " .. log_msg)
        end
        set_status("status.tp_queued", { label = wp.label })
        bsx.bus.emit("world_controller.applied", { kind = "teleport", label = wp.label })
        bsx.log("world_controller: Teleport queued to " .. wp.label)
    end)

    pin_info_id = panel:text(clamp_text(T("status.pin_hint")))
    panel:button(T("btn.tp_map_pin"), function()
        local pin, why = game.world.map_marker()
        if not pin then
            local log_msg = "Map Pin unavailable: " .. tostring(why)
            set_status("status.pin_unavailable", { reason = tostring(why) })
            return bsx.log("world_controller: " .. log_msg)
        end
        local ok, tp_why = request_change(game.world.teleport, pin.x, pin.y, pin.z, nil, true)
        if not ok then
            local log_msg = "Map Pin TP blocked: " .. tostring(tp_why)
            set_status("status.pin_tp_blocked", { reason = tostring(tp_why) })
            return bsx.log("world_controller: " .. log_msg)
        end
        set_status("status.pin_tp_ok", {
            x = string.format("%.1f", pin.x),
            y = string.format("%.1f", pin.y + 2.5),
            z = string.format("%.1f", pin.z),
        })
        bsx.bus.emit("world_controller.applied", { kind = "map_pin_teleport" })
        bsx.log(string.format("world_controller: Map Pin TP -> (%.1f, %.1f, %.1f)", pin.x, pin.y + 2.5, pin.z))
    end)
    panel:same_line()
    panel:button(T("btn.up_10m"), function()
        local pos, why = game.player_position()
        if not pos then
            local log_msg = "Position unavailable: " .. tostring(why)
            set_status("status.pos_unavailable", { reason = tostring(why) })
            return bsx.log("world_controller: " .. log_msg)
        end
        local ok, tp_why = request_change(game.world.teleport, pos.x, pos.y + 10.0, pos.z, pos.yaw_deg)
        if not ok then
            local log_msg = "Up TP blocked: " .. tostring(tp_why)
            set_status("status.up_tp_blocked", { reason = tostring(tp_why) })
            return bsx.log("world_controller: " .. log_msg)
        end
        set_status("status.up_tp_ok", {
            x = string.format("%.1f", pos.x),
            y = string.format("%.1f", pos.y + 10.0),
            z = string.format("%.1f", pos.z),
        })
        bsx.bus.emit("world_controller.applied", { kind = "up_teleport" })
        bsx.log(string.format("world_controller: Up +10m -> (%.1f, %.1f, %.1f)", pos.x, pos.y + 10.0, pos.z))
    end)

    panel:checkbox(T("cb.allow_bus_tp"), allow_bus_teleports, function(checked)
        allow_bus_teleports = (checked == true)
        config.set("Controller", "AllowBusTeleports", allow_bus_teleports)
        config.save()
        set_status(allow_bus_teleports and "status.bus_tp_on" or "status.bus_tp_off")
        bsx.log("world_controller: " .. (allow_bus_teleports and "Bus teleports enabled" or "Bus teleports disabled"))
    end)
    panel:end_section()
end

local function build_ui()
    build_main_panel()
    tools_status_id = tools_panel:text(clamp_text(T("status.tools_waiting")))

    tools_panel:section(T("sec.wx_fine"), false)
    sld_cloud_id = tools_panel:slider(T("slider.cloud_cover"), 0.0, 1.0, wx_cur.cloudiness, function(v)
        wx_cur.cloudiness = clamp(v, 0.0, 1.0); on_wx_slider()
    end)
    sld_fog_id = tools_panel:slider(T("slider.fog_haze"), 0.0, 1.0, wx_cur.fog, function(v)
        wx_cur.fog = clamp(v, 0.0, 1.0); on_wx_slider()
    end)
    sld_rain_id = tools_panel:slider(T("slider.rain"), 0.0, 1.0, wx_cur.rain, function(v)
        wx_cur.rain = clamp(v, 0.0, 1.0); on_wx_slider()
    end)
    sld_snow_id = tools_panel:slider(T("slider.snow"), 0.0, 1.0, wx_cur.snow, function(v)
        wx_cur.snow = clamp(v, 0.0, 1.0); on_wx_slider()
    end)
    sld_wind_id = tools_panel:slider(T("slider.wind_speed"), 0.0, 35.0, wx_cur.wind_speed, function(v)
        wx_cur.wind_speed = clamp(v, 0.0, 35.0); on_wx_slider()
    end)
    sld_cspeed_id = tools_panel:slider(T("slider.cloud_speed"), 0.0, 4.0, wx_cur.cloud_speed, function(v)
        wx_cur.cloud_speed = clamp(v, 0.0, 4.0); wx_dirty = true
    end)
    sld_sun_id = tools_panel:slider(T("slider.sun_brightness"), 0.2, 1.6, wx_cur.sun_brightness, function(v)
        wx_cur.sun_brightness = clamp(v, 0.2, 1.6); wx_dirty = true
    end)
    sld_dust_id = tools_panel:slider(T("slider.dust_sand"), 0.0, 10.0, wx_cur.dust, function(v)
        wx_cur.dust = clamp(v, 0.0, 10.0); wx_dirty = true
    end)
    tools_panel:end_section()

    tools_panel:section(T("sec.raycast_map"), true)
    tools_panel:button(T("btn.tp_crosshair"), function()
        if not world_ready then
            set_tools_status("status.waiting_ready")
            return
        end
        local hit, why = game.world.raycast(400.0)
        if not hit then
            local log_msg = "Raycast blocked: " .. tostring(why)
            set_tools_status("status.raycast_blocked", { reason = tostring(why) })
            return bsx.log("world_controller: " .. log_msg)
        end
        if not hit.hit then
            set_tools_status("status.raycast_no_hit")
            return
        end
        local ok, tp_why = request_change(game.world.teleport, hit.x, hit.y, hit.z, nil, true)
        if ok then
            local vars = {
                dist = string.format("%.0f", hit.distance or 0),
                x = string.format("%.1f", hit.x),
                y = string.format("%.1f", hit.y),
                z = string.format("%.1f", hit.z),
            }
            set_tools_status("status.crosshair_tp_ok", vars)
            if bsx.ui.toast then
                bsx.ui.toast(trim_utf8(T("status.crosshair_tp_ok", vars), 159, "..."), { level = "info", duration_ms = 2400 })
            end
            bsx.log(string.format("world_controller: Crosshair TP (%sm) -> (%s, %s, %s)", vars.dist, vars.x, vars.y, vars.z))
        else
            local log_msg = "Crosshair TP failed: " .. tostring(tp_why)
            set_tools_status("status.crosshair_tp_failed", { reason = tostring(tp_why) })
            bsx.log("world_controller: " .. log_msg)
        end
    end)
    map_zoom_info_id = tools_panel:text(clamp_text(T("status.map_zoom_init")))
    local function apply_zoom(value)
        local target = clamp(value, 0.2, 4.0)
        local ok, why = request_change(game.world.set_map_zoom_scale, target)
        if ok then
            map_zoom_scale = target
            set_tools_status("status.map_zoom_scale", { scale = string.format("%.2f", map_zoom_scale) })
        else
            set_tools_status("status.map_zoom_blocked", { reason = tostring(why) })
        end
        tools_panel:set_value(map_zoom_slider_id, map_zoom_scale)
    end
    map_zoom_slider_id = tools_panel:slider(T("slider.map_zoom"), 0.2, 4.0, map_zoom_scale, apply_zoom)
    tools_panel:same_line()
    tools_panel:button(T("btn.speed_10x"), function() apply_zoom(1.0) end)
    tools_panel:end_section()

    tools_panel:section(T("sec.quick_menu"), true)
    tools_panel:combo(T("combo.panel"), QUICK_PANELS, quick_panel_idx, function(idx)
        quick_panel_idx = idx
    end)
    tools_panel:button(T("btn.open_panel"), function()
        local target = QUICK_PANELS[quick_panel_idx] or "InventoryEquipmentPanel"
        local ok, why = request_change(game.ui.open_panel, target)
        if ok then
            set_tools_status("status.open_panel_ok", { target = target })
            if bsx.ui.toast then
                bsx.ui.toast(trim_utf8(T("toast.opened_panel", { target = target }), 159, "..."), { level = "info", duration_ms = 2000 })
            end
            bsx.log("world_controller: Queued open panel: " .. target)
        else
            set_tools_status("status.open_panel_blocked", { reason = tostring(why) })
            bsx.log("world_controller: Open Panel blocked: " .. tostring(why))
        end
    end)
    observed_panels_id = tools_panel:text(clamp_text(T("status.observed_ui", { count = 0 })))
    tools_panel:end_section()

    render_status()
    render_tools_status()
    update_slot_ui()
end

build_ui()

bsx.on("language_changed", function()
    for i = 1, #waypoints do
        if not waypoints[i].custom_label then
            waypoints[i].label = T(WP_DEFAULT_KEYS[i])
        end
    end
    panel:set_title(T("panel.main_title"))
    panel:clear()
    tools_panel:set_title(T("panel.tools_title"))
    tools_panel:clear()
    build_ui()
    if world_ready then
        update_pin_status()
    end
end)

local function count_saved_waypoints()
    local n = 0
    for i = 1, #waypoints do
        if waypoints[i].set then n = n + 1 end
    end
    return n
end

bsx.bus.provide("world_controller.state", function()
    return {
        world_ready = world_ready,
        hour = selected_hour,
        weather_preset = WEATHER_CANONICAL[weather_preset_idx] or "Clear",
        active_slot = active_slot,
        waypoint_count = count_saved_waypoints(),
        freeze_time = freeze_time,
        world_speed = world_speed,
        allow_bus_teleports = allow_bus_teleports,
    }
end)

bsx.bus.provide("world_controller.actor_stat", function(req)
    if type(req) ~= "table" or type(req.key) ~= "number" or req.key < 1 or req.key ~= math.floor(req.key) then
        return { ok = false, reason = "invalid actor_key" }
    end
    local delta = type(req.delta) == "number" and math.floor(req.delta) or 0
    if delta == 0 or delta < -1000000 or delta > 1000000 then
        return { ok = false, reason = "invalid delta" }
    end
    local stat_id = type(req.stat_id) == "number" and math.floor(req.stat_id) or 0
    if not (game.stats and game.stats.add_actor) then
        return { ok = false, reason = "approval or ServerCommands required" }
    end
    local ok, why = game.stats.add_actor(req.key, stat_id, delta)
    if ok then
        set_status("status.actor_stat_ok", {
            key = string.format("%u", req.key),
            stat = tostring(stat_id),
            delta = string.format("%+d", delta),
        })
        bsx.log(string.format("world_controller: Bus actor stat #%u stat=%d delta=%+d", req.key, stat_id, delta))
    else
        set_status("status.actor_stat_blocked", { reason = tostring(why) })
        bsx.log("world_controller: Actor stat blocked: " .. tostring(why))
    end
    return { ok = ok == true, reason = why }
end)

bsx.bus.on("world_controller.teleport_request", function(msg)
    local target_label = (type(msg) == "table" and tostring(msg.label or "bus request")) or "bus request"
    if not allow_bus_teleports then
        local log_note = "Bus teleport ignored (Allow Bus Teleports is off)"
        set_status("status.bus_tp_ignored_off")
        if bsx.ui and bsx.ui.toast then
            bsx.ui.toast(trim_utf8(T("toast.bus_tp_enable_hint"), 159, "..."), { level = "warn", duration_ms = 2600 })
        end
        bsx.bus.emit("world_controller.teleport_result", { ok = false, reason = log_note, label = target_label })
        bsx.log("world_controller: " .. log_note)
        return
    end
    if type(msg) ~= "table" or not is_finite(msg.x) or not is_finite(msg.y) or not is_finite(msg.z) then
        local log_note = "Bus teleport ignored: invalid coordinates"
        set_status("status.bus_tp_invalid")
        if bsx.ui and bsx.ui.toast then
            bsx.ui.toast(trim_utf8(T("status.bus_tp_invalid"), 159, "..."), { level = "warn", duration_ms = 2600 })
        end
        bsx.bus.emit("world_controller.teleport_result", { ok = false, reason = log_note, label = target_label })
        bsx.log("world_controller: " .. log_note)
        return
    end
    local yaw = is_finite(msg.yaw_deg) and msg.yaw_deg or nil
    local ok, why = request_change(game.world.teleport, msg.x, msg.y, msg.z, yaw)
    if not ok then
        local log_note = "Bus teleport blocked: " .. tostring(why)
        set_status("status.bus_tp_blocked", { reason = tostring(why) })
        if bsx.ui and bsx.ui.toast then
            bsx.ui.toast(trim_utf8(T("status.bus_tp_blocked", { reason = tostring(why) }), 159, "..."), { level = "warn", duration_ms = 2800 })
        end
        bsx.bus.emit("world_controller.teleport_result", { ok = false, reason = log_note, label = target_label })
        bsx.log("world_controller: " .. log_note)
        return
    end
    local log_note = string.format("Bus teleport queued -> %s", target_label)
    set_status("status.bus_tp_queued", { label = target_label })
    if bsx.ui and bsx.ui.toast then
        bsx.ui.toast(trim_utf8(T("toast.bus_tp_to", { label = target_label }), 159, "..."), { level = "info", duration_ms = 2200 })
    end
    bsx.bus.emit("world_controller.teleport_result", { ok = true, label = target_label })
    bsx.bus.emit("world_controller.applied", { kind = "bus_teleport", label = target_label })
    bsx.log("world_controller: " .. log_note)
end)

local function try_mark_ready()
    if not world_ready or logged_ready or retry_waypoints_at then return end
    local pos = game.player_position()
    if not pos then return end
    logged_ready = true
    update_pin_status()
    local tm = game.time()
    local time_str = tm and string.format("%02d:%02d", tm.hour or 0, tm.minute or 0) or "--:--"
    local line = string.format("WORLD_CONTROLLER_READY pos=(%.1f,%.1f,%.1f) time=%s",
        pos.x, pos.y, pos.z, time_str)
    set_status("status.ready", {
        x = string.format("%.1f", pos.x),
        y = string.format("%.1f", pos.y),
        z = string.format("%.1f", pos.z),
        time = time_str,
    })
    set_tools_status("status.tools_ready")
    bsx.log(line)
end

local need_waypoints = true
local function on_world_entered()
    if world_ready then return end
    world_ready = true
    if need_waypoints or retry_waypoints_at then
        load_waypoints()
        need_waypoints = false
    end
    try_mark_ready()
end

local function sync_world_ready()
    if world_ready then return end
    local ps = game.player_state()
    if ps and ps.world_ready then
        on_world_entered()
    end
end

-- Same-save travel resets zoom but keeps unsaved waypoints.
local function on_load_request()
    world_ready = false
    logged_ready = false
    freeze_countdown = 0
    -- The host reapplies speed on entry, but clears transient map zoom.
    map_zoom_scale = 1.0
    if map_zoom_slider_id then tools_panel:set_value(map_zoom_slider_id, 1.0) end
    set_status("status.waiting_world")
    set_tools_status("status.tools_waiting")
end

local function on_world_left()
    waypoints, retry_waypoints_at, need_waypoints = empty_waypoints(), nil, true
    update_slot_ui()
    on_load_request()
end

bsx.on("world_ready", on_world_entered)
pcall(bsx.on, "load_request", on_load_request)
bsx.on("save_load", on_world_left)
pcall(bsx.on, "title_screen", on_world_left)

local pin_poll_tick = 0
bsx.on("frame", function()
    if not logged_panel then
        logged_panel = true
        bsx.log("world_controller: panel active dev=" .. tostring(bsx.dev_mode))
    end
    sync_world_ready()
    if world_ready and retry_waypoints_at and os.clock() >= retry_waypoints_at then
        load_waypoints()
    end
    if world_ready and not retry_waypoints_at and not logged_ready then
        try_mark_ready()
    end
    if world_ready then
        if wx_dirty then
            local now = os.clock()
            if (now - last_wx_push) >= 0.06 then
                wx_dirty = false
                last_wx_push = now
                push_weather_tbl(wx_cur, nil, false)
            end
        end
        pin_poll_tick = pin_poll_tick + 1
        if pin_poll_tick >= 60 then
            pin_poll_tick = 0
            update_pin_status()
        end
    end
    if world_ready and freeze_time then
        if freeze_countdown <= 0 then
            local hour = math.floor(clamp(selected_hour, 0, 23))
            local ok, why = request_change(game.world.set_time, hour, 0, 0, same_day)
            if not ok then
                freeze_time = false
                freeze_countdown = 0
                if freeze_cb_id then panel:set_value(freeze_cb_id, false) end
                set_status("status.freeze_failed", { reason = tostring(why) })
                bsx.log("world_controller: Freeze Time disabled: " .. tostring(why))
            else
                freeze_countdown = 60
            end
        else
            freeze_countdown = freeze_countdown - 1
        end
    end
end)
