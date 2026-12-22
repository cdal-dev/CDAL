-- Resume Anywhere: save exact XYZ/world state and restore seamlessly on save loads / restarts.
-- Covers loading hand-off + terrain streaming hover with a FastLoad-safe fade curtain.

local T = bsx.i18n.load()

local STATE_FILE = "last_location.json"
local COSAVE_KEY = "ra.state"

local auto_save = config.bool("ResumeAnywhere", "AutoSave", false)
local auto_resume = config.bool("ResumeAnywhere", "AutoResume", true)
local snap_to_ground = config.bool("ResumeAnywhere", "SnapToGround", true)
local fade_curtain = config.bool("ResumeAnywhere", "FadeCurtain", true)
local restore_time = config.bool("ResumeAnywhere", "RestoreTime", false)
local restore_weather = config.bool("ResumeAnywhere", "RestoreWeather", false)
local interval_sec = math.max(2, math.min(30, config.int("ResumeAnywhere", "IntervalSec", 5)))

local world_up = false
local load_gen = 0
local last_poll_clock = 0.0
local last_ui_clock = 0.0
local last_saved = nil
local last_source = "none"
local confirmed_write = false
local slot_pending, resume_deadline = false, nil
local SLOT_PENDING = "co-save is waiting for the loaded slot"
local SLOT_DISABLED = "co-save is disabled or unavailable"

local curtain_state = "off" -- "off" | "loading" | "settling" | "fading"
local curtain_alpha = 0
local curtain_tween = nil
local curtain_started = 0.0
local curtain_label_key = "curtain.resuming"
local curtain_label = T("curtain.resuming")
local settle_start = 0.0
local settle_min = 0.9
local settle_max = 5.8
local settle_target = nil
local stable_since = nil
local last_y = nil
local nudge_target = nil
local nudge_until = 0.0
local nudge_next_probe = 0.0
local nudge_count = 0

local panel = bsx.ui and bsx.ui.panel(T("panel.title")) or nil
local status_id, cur_lbl_id, saved_lbl_id
local status_state = { key = "status.waiting" }

local function clamp_utf8(s, max_b)
    s = tostring(s or "")
    if #s <= max_b then return s end
    local i = max_b
    while i > 0 do
        local b = string.byte(s, i)
        if b < 0x80 or b >= 0xC0 then
            local seq = (b >= 0xF0 and 4) or (b >= 0xE0 and 3) or (b >= 0xC0 and 2) or 1
            return string.sub(s, 1, (i + seq - 1 <= max_b) and (i + seq - 1) or (i - 1))
        end
        i = i - 1
    end
    return ""
end

local function source_label(src)
    if src == "Disk" then return T("src.disk") end
    if src == "CoSave" then return T("src.cosave") end
    if src == "CoSave+Disk" then return T("src.cosave_disk") end
    if src == "CoSave (loading)" then return T("src.cosave_loading") end
    if src == "none" then return T("src.none") end
    return tostring(src or "")
end

local function render_status_text()
    local st = status_state
    local vars = nil
    if st.vars then
        vars = {}
        for k, v in pairs(st.vars) do vars[k] = v end
        if st.raw_source ~= nil then vars.source = source_label(st.raw_source) end
        if st.raw_snap ~= nil then vars.snap = st.raw_snap and T("bool.yes") or T("bool.no") end
    elseif st.raw_source ~= nil or st.raw_snap ~= nil then
        vars = {
            source = st.raw_source ~= nil and source_label(st.raw_source) or nil,
            snap = st.raw_snap ~= nil and (st.raw_snap and T("bool.yes") or T("bool.no")) or nil,
        }
    end
    return clamp_utf8(T(st.key, vars), 120)
end

local function set_status_state(key, vars, raw_source, raw_snap)
    status_state = { key = key, vars = vars, raw_source = raw_source, raw_snap = raw_snap }
    local text = render_status_text()
    if panel and status_id then
        panel:set_text(status_id, text)
    end
    return text
end

local function is_finite(v)
    return type(v) == "number" and v == v and math.abs(v) < math.huge
end

local function probe_surface_y(x, y, z)
    if not (game and game.world and game.world.raycast_segment) then return nil end
    if not (is_finite(x) and is_finite(y) and is_finite(z)) then return nil end
    local ok, rh = pcall(game.world.raycast_segment, x, y + 1.8, z, x, y - 2.5, z)
    if ok and type(rh) == "table" and rh.hit and is_finite(rh.y) and rh.y >= (y - 1.8) and rh.y <= (y + 1.6) then
        return rh.y
    end
    return nil
end

local function dist3(a, b)
    if not a or not b then return math.huge end
    local dx = (a.x or 0) - (b.x or 0)
    local dy = (a.y or 0) - (b.y or 0)
    local dz = (a.z or 0) - (b.z or 0)
    return math.sqrt(dx * dx + dy * dy + dz * dz)
end

local function toast(msg, level)
    if bsx.ui and bsx.ui.toast then
        bsx.ui.toast(clamp_utf8(msg, 120), { level = level or "info", duration_ms = 2400 })
    end
end

local cfg_dirty = false
local function flush_cfg()
    if not cfg_dirty then return end
    cfg_dirty = false
    if config and config.save then pcall(config.save) end
end
local function persist_cfg(key, value)
    config.set("ResumeAnywhere", key, value)
    cfg_dirty = true
end
if bsx.every then bsx.every(350, flush_cfg) end
function on_unload()
    flush_cfg()
end

local function draw_curtain(alpha, subtitle)
    if not bsx.draw then return end
    local a = math.max(0, math.min(255, math.floor((alpha or 0) + 0.5)))
    if a <= 0 then
        pcall(bsx.draw.clear)
        return
    end
    local bg = string.format("#0D1015%02X", a)
    local fg = string.format("#E8EAED%02X", a)
    pcall(bsx.draw.clear)
    pcall(bsx.draw.rect, 0, 0, 7680, 4320, bg, true)
    if subtitle and subtitle ~= "" then
        pcall(bsx.draw.text, 48, 48, subtitle, fg, 1.3)
    end
end

local function clear_curtain()
    if curtain_tween then
        pcall(function() curtain_tween:off() end)
        curtain_tween = nil
    end
    curtain_state = "off"
    curtain_alpha = 0
    if bsx.draw then pcall(bsx.draw.clear) end
end

local function start_loading_curtain(subtitle_key)
    if not fade_curtain or not bsx.draw then return end
    if curtain_tween then
        pcall(function() curtain_tween:off() end)
        curtain_tween = nil
    end
    curtain_state = "loading"
    curtain_alpha = 255
    curtain_started = os.clock()
    curtain_label_key = subtitle_key or "curtain.resuming"
    curtain_label = T(curtain_label_key)
    draw_curtain(255, curtain_label)
end

local function fade_out_curtain(dur)
    if curtain_state == "off" then return end
    if not bsx.tween or not bsx.draw or curtain_alpha <= 4 then
        clear_curtain()
        return
    end
    if curtain_tween then
        pcall(function() curtain_tween:off() end)
        curtain_tween = nil
    end
    curtain_state = "fading"
    local h = bsx.tween.to(curtain_alpha, 0, dur or 0.5, {
        ease = "out_cubic",
        on_update = function(val)
            if curtain_state ~= "fading" then return end
            curtain_alpha = val
            draw_curtain(val, "")
        end,
        on_done = function()
            if curtain_state == "fading" then
                clear_curtain()
            end
        end,
    })
    if h then
        curtain_tween = h
    else
        clear_curtain()
    end
end

local function decode_state(raw)
    if type(raw) ~= "string" or raw == "" then return nil end
    local obj = bsx.json.decode(raw)
    if type(obj) ~= "table" then return nil end
    if not is_finite(obj.x) or not is_finite(obj.y) or not is_finite(obj.z) then return nil end
    return obj
end

local function update_coord_labels(pos)
    if not panel then return end
    if cur_lbl_id then
        if pos then
            panel:set_text(cur_lbl_id, clamp_utf8(T("coord.cur", {
                x = string.format("%.1f", pos.x),
                y = string.format("%.1f", pos.y),
                z = string.format("%.1f", pos.z),
            }), 120))
        else
            panel:set_text(cur_lbl_id, T("coord.cur_waiting"))
        end
    end
    if saved_lbl_id then
        if last_saved then
            if pos then
                panel:set_text(saved_lbl_id, clamp_utf8(T("coord.saved_dist", {
                    source = source_label(last_source),
                    x = string.format("%.1f", last_saved.x),
                    y = string.format("%.1f", last_saved.y),
                    z = string.format("%.1f", last_saved.z),
                    dist = string.format("%.1f", dist3(pos, last_saved)),
                }), 120))
            else
                panel:set_text(saved_lbl_id, clamp_utf8(T("coord.saved", {
                    source = source_label(last_source),
                    x = string.format("%.1f", last_saved.x),
                    y = string.format("%.1f", last_saved.y),
                    z = string.format("%.1f", last_saved.z),
                }), 120))
            end
        else
            panel:set_text(saved_lbl_id, T(slot_pending and "src.cosave_loading" or "coord.saved_none"))
        end
    end
end

local function read_slot()
    if not (bsx.save and bsx.save.get) then return nil, SLOT_DISABLED end
    local ok, raw, why = pcall(bsx.save.get, COSAVE_KEY)
    if not ok then return nil, raw end
    return raw, why
end

local function load_saved()
    local raw, why = read_slot()
    slot_pending = why == SLOT_PENDING
    if slot_pending then
        -- A shared disk record can belong to another save. Compare timestamps
        -- only once the slot has loaded, including after a script reload.
        last_saved, last_source = nil, "CoSave (loading)"
        return nil, last_source
    end
    local cs, df = decode_state(not why and raw), nil
    if bsx.fs then
        local ok_f, file_raw = pcall(function()
            if bsx.fs.exists(STATE_FILE) then return bsx.fs.read(STATE_FILE) end
        end)
        if ok_f then df = decode_state(file_raw) end
    end
    if cs and df then
        local cts = is_finite(cs.ts) and cs.ts or 0
        local dts = is_finite(df.ts) and df.ts or 0
        if dts > cts then
            last_saved = df
            last_source = "Disk"
            return df, "Disk"
        end
        last_saved = cs
        last_source = "CoSave"
        return cs, "CoSave"
    elseif cs then
        last_saved = cs
        last_source = "CoSave"
        return cs, "CoSave"
    elseif df then
        last_saved = df
        last_source = "Disk"
        return df, "Disk"
    end
    last_saved = nil
    last_source = "none"
    return nil, "none"
end

local function build_weather_override(w)
    if type(w) ~= "table" then return nil end
    local out = {}
    if is_finite(w.rain_base) then out.rain = w.rain_base end
    if is_finite(w.snow_base) then out.snow = w.snow_base end
    if is_finite(w.precipitation) then out.precipitation = w.precipitation end
    if is_finite(w.humidity) then out.humidity = w.humidity end
    if is_finite(w.cloudiness) then out.cloudiness = w.cloudiness end
    if is_finite(w.wind_direction) then out.wind_direction = w.wind_direction end
    if is_finite(w.wind_speed) then out.wind_speed = w.wind_speed end
    return out
end

local function save_now(manual)
    local _, why = read_slot()
    if why == SLOT_PENDING then
        if manual then toast(T("src.cosave_loading"), "warn") end
        return false
    end
    local pos, p_err = game.player_position()
    if not pos or not is_finite(pos.x) or not is_finite(pos.y) or not is_finite(pos.z) then
        if manual then
            local msg = set_status_state("status.pos_unavailable", { err = tostring(p_err) })
            toast(msg, "warn")
        end
        return false
    end

    local ps = game.player_state and game.player_state() or nil
    if not manual then
        if curtain_state ~= "off" or pos.y <= -300.0 then
            return false
        end
        if ps and (not ps.world_ready or ps.dead or ps.in_cutscene or ps.in_movie) then
            return false
        end
    end
    if not manual and last_saved and dist3(pos, last_saved) < 2.0 then
        return true
    end

    local snap = {
        x = pos.x,
        y = pos.y,
        z = pos.z,
        yaw_deg = is_finite(pos.yaw_deg) and pos.yaw_deg or nil,
        ts = os.time(),
    }
    local tm = game.time and game.time() or nil
    if tm and is_finite(tm.hour) then
        snap.hour = tm.hour
        snap.minute = tm.minute or 0
        snap.second = tm.second or 0
    end
    local w = game.weather and game.weather() or nil
    local wo = build_weather_override(w)
    if wo then
        snap.weather = wo
    end

    local payload, enc_err = bsx.json.encode(snap)
    if not payload then
        if manual then
            set_status_state("status.encode_failed", { err = tostring(enc_err) })
        end
        return false
    end

    local wrote_disk = false
    if bsx.fs and bsx.fs.write then
        local ok_fs, fs_res = pcall(bsx.fs.write, STATE_FILE, payload)
        wrote_disk = ok_fs and fs_res == true
    end
    local wrote_cosave = false
    if bsx.save and bsx.save.set then
        local ok_cs, cs_res = pcall(bsx.save.set, COSAVE_KEY, payload)
        wrote_cosave = ok_cs and cs_res == true
    end

    if not wrote_disk and not wrote_cosave then
        local msg = set_status_state("status.storage_error")
        if manual then toast(msg, "warn") end
        return false
    end
    if resume_deadline then clear_curtain() end
    confirmed_write, slot_pending, resume_deadline = true, false, nil
    last_saved = snap
    last_source = wrote_cosave and (wrote_disk and "CoSave+Disk" or "CoSave") or "Disk"
    update_coord_labels(pos)

    local xyz_vars = {
        x = string.format("%.1f", snap.x),
        y = string.format("%.1f", snap.y),
        z = string.format("%.1f", snap.z),
    }
    if manual then
        local msg = set_status_state("status.saved", xyz_vars, last_source)
        toast(msg, "ok")
        bsx.log(string.format("RESUME_ANYWHERE_SAVED Saved (%s): %.1f, %.1f, %.1f", last_source, snap.x, snap.y, snap.z))
    else
        set_status_state("status.auto_tracked", xyz_vars, last_source)
    end
    return true
end

-- Returns: "ok", use_snap, saved  |  "skip", false, why  |  "retry", false, err
local function restore_now(from_load)
    -- world_ready loaded this slot. Prefer the last confirmed write within the
    -- same world, even if a stale fallback has the same second-resolution ts.
    local saved, src = last_saved, last_source
    if not from_load and not confirmed_write then
        saved, src = load_saved()
    end
    if slot_pending then
        if not from_load then toast(T("src.cosave_loading"), "warn") end
        return "skip", false, "slot pending"
    end
    if not from_load and resume_deadline then
        resume_deadline = nil
        clear_curtain()
    end
    if not saved then
        if not from_load then
            set_status_state("status.no_saved")
            toast(T("toast.no_saved"), "warn")
        end
        return "skip", false, "no saved spot"
    end

    if not game.world.teleport then
        local msg = set_status_state("status.read_only")
        if not from_load then toast(msg, "warn") end
        return "skip", false, msg
    end

    local pos = game.player_position()
    if from_load then
        local cut = game.in_cutscene and game.in_cutscene()
        if cut then
            set_status_state("status.skip_cutscene")
            return "skip", false, "cutscene"
        end
        local ps = game.player_state and game.player_state() or nil
        if ps and (ps.dead or ps.in_cutscene or ps.in_movie) then
            set_status_state("status.skip_dead")
            return "skip", false, "dead or movie"
        end
        if pos and dist3(pos, saved) < 5.0 then
            set_status_state("status.already_near", nil, src)
            return "skip", false, "already there"
        end
    end

    local hdist = math.huge
    if pos and is_finite(pos.x) and is_finite(pos.z) then
        local dx = pos.x - saved.x
        local dz = pos.z - saved.z
        hdist = math.sqrt(dx * dx + dz * dz)
    end
    local use_snap = snap_to_ground and (from_load or (not pos) or (hdist > 120.0))
    local surf_y = probe_surface_y(saved.x, saved.y, saved.z)
    local target_y = surf_y and math.max(saved.y + 0.35, surf_y + 0.40) or (saved.y + 0.35)

    local ok, err = game.world.teleport(saved.x, target_y, saved.z, saved.yaw_deg, use_snap)
    if not ok then
        local msg = set_status_state("status.tp_blocked", { err = tostring(err) })
        if not from_load then toast(msg, "warn") end
        bsx.log("Resume Anywhere: Teleport blocked: " .. tostring(err))
        return "retry", use_snap, msg
    end

    local now_clk = os.clock()
    nudge_target = saved
    nudge_until = now_clk + 3.5
    nudge_next_probe = now_clk + 0.35
    nudge_count = 0

    if restore_time and game.world.set_time and is_finite(saved.hour) then
        pcall(game.world.set_time, saved.hour, saved.minute or 0, saved.second or 0, true)
    end
    if restore_weather and game.world.set_weather and type(saved.weather) == "table" then
        pcall(game.world.set_weather, saved.weather)
    end

    local msg = set_status_state("status.resumed", {
        x = string.format("%.1f", saved.x),
        y = string.format("%.1f", target_y),
        z = string.format("%.1f", saved.z),
    }, src, use_snap)
    if not from_load or not fade_curtain then
        toast(msg, "ok")
    end
    local from_str = pos and string.format("(%.2f, %.2f, %.2f)", pos.x, pos.y, pos.z) or "none"
    bsx.log(string.format("RESUME_ANYWHERE_RESTORED source=%s snap=%s hdist=%.1fm from=%s xyz=(%.2f, %.2f, %.2f)",
        src, tostring(use_snap), hdist, from_str, saved.x, target_y, saved.z))
    return "ok", use_snap, saved
end

local function begin_settle(use_snap, saved)
    if not fade_curtain or not bsx.draw then return end
    curtain_state = "settling"
    curtain_alpha = 255
    curtain_label_key = "curtain.settling"
    curtain_label = T(curtain_label_key)
    settle_start = os.clock()
    settle_min = use_snap and 1.6 or 0.9
    settle_max = use_snap and 7.5 or 2.8
    settle_target = saved
    stable_since = nil
    last_y = nil
    draw_curtain(255, curtain_label)
end

local function clear_saved()
    -- Do not delete the disk fallback until the active slot accepts the clear.
    local previous, why = read_slot()
    if why and why ~= SLOT_DISABLED then
        toast(T(why == SLOT_PENDING and "src.cosave_loading" or "status.storage_error"), "warn")
        return
    end
    if previous ~= nil then
        local ok, removed = pcall(bsx.save.set, COSAVE_KEY, "")
        if not ok or not removed then
            toast(set_status_state("status.storage_error"), "warn")
            return
        end
    end
    local ok, cleared = pcall(function()
        return not bsx.fs or not bsx.fs.exists(STATE_FILE) or bsx.fs.delete(STATE_FILE)
    end)
    if not ok or not cleared then
        if previous ~= nil then pcall(bsx.save.set, COSAVE_KEY, previous) end
        toast(set_status_state("status.storage_error"), "warn")
        return
    end
    nudge_target = nil
    clear_curtain()
    confirmed_write, slot_pending, resume_deadline = false, false, nil
    last_saved, last_source = nil, "none"
    update_coord_labels(game.player_position())
    set_status_state("status.cleared")
    toast(T("toast.cleared"), "info")
end

local function build_panel()
    if not panel then return end
    status_id = panel:text(render_status_text())
    cur_lbl_id = panel:text(T("coord.cur_waiting"))
    saved_lbl_id = panel:text(T("coord.saved_none"))
    panel:separator()
    panel:button(T("btn.save_now"), function() save_now(true) end)
    panel:same_line()
    panel:button(T("btn.tp_now"), function() restore_now(false) end)
    panel:same_line()
    panel:button(T("btn.clear"), clear_saved)
    panel:separator()
    panel:checkbox(T("check.auto_save"), auto_save, function(v)
        auto_save = (v == true)
        persist_cfg("AutoSave", auto_save)
    end)
    panel:checkbox(T("check.auto_resume"), auto_resume, function(v)
        auto_resume = (v == true)
        persist_cfg("AutoResume", auto_resume)
    end)
    panel:checkbox(T("check.fade_curtain"), fade_curtain, function(v)
        fade_curtain = (v == true)
        persist_cfg("FadeCurtain", fade_curtain)
        if not fade_curtain then clear_curtain() end
    end)
    panel:checkbox(T("check.snap_ground"), snap_to_ground, function(v)
        snap_to_ground = (v == true)
        persist_cfg("SnapToGround", snap_to_ground)
    end)
    panel:checkbox(T("check.restore_time"), restore_time, function(v)
        restore_time = (v == true)
        persist_cfg("RestoreTime", restore_time)
    end)
    panel:checkbox(T("check.restore_weather"), restore_weather, function(v)
        restore_weather = (v == true)
        persist_cfg("RestoreWeather", restore_weather)
    end)
    panel:slider(T("slider.interval"), 2, 30, interval_sec, function(v)
        interval_sec = math.floor(v)
        persist_cfg("IntervalSec", interval_sec)
    end)
end

if panel then
    panel:set_theme({ accent = "#D7263D", child_bg = "#141318" })
    build_panel()
end

bsx.on("language_changed", function()
    curtain_label = T(curtain_label_key)
    if panel then
        panel:set_title(T("panel.title"))
        panel:clear()
        build_panel()
        local pos = world_up and game.player_position() or nil
        update_coord_labels(pos)
    end
end)

pcall(bsx.hotkey, "Ctrl+Alt+F7", function() save_now(true) end)
pcall(bsx.hotkey, "Ctrl+Alt+F9", function() restore_now(false) end)

local function leave_world()
    world_up, nudge_target, last_saved, last_source = false, nil, nil, "none"
    confirmed_write, slot_pending, resume_deadline = false, false, nil
    clear_curtain()
end

pcall(bsx.on, "load_request", leave_world)
bsx.on("save_load", function(e)
    if e and e.replayed then return end
    leave_world()
    if auto_resume and game.world.teleport and fade_curtain and load_saved() then
        start_loading_curtain("curtain.resuming")
    end
end)

bsx.on("save_loaded", function(e)
    if e and e.replayed then return end
    if auto_resume and game.world.teleport and fade_curtain and curtain_state == "off" and load_saved() then
        start_loading_curtain("curtain.resuming")
    end
    update_coord_labels(game.player_position())
end)

local function resume_on_load()
    local my_gen = load_gen
    resume_deadline = nil
    if not auto_resume then
        fade_out_curtain(0.3)
        return
    end

    local status, use_snap, saved_or_why = restore_now(true)
    if status == "ok" then
        begin_settle(use_snap, saved_or_why)
    elseif status == "retry" then
        if fade_curtain and curtain_state == "off" then
            start_loading_curtain("curtain.resuming")
        end
        bsx.after(300, function()
            if not world_up or load_gen ~= my_gen then return end
            local st2, snap2, arg2 = restore_now(true)
            if st2 == "ok" then
                begin_settle(snap2, arg2)
            else
                fade_out_curtain(0.3)
            end
        end)
    else
        fade_out_curtain(0.3)
    end
end

bsx.on("world_ready", function(e)
    world_up, nudge_target = true, nil
    load_gen = load_gen + 1
    confirmed_write, resume_deadline = false, nil
    last_poll_clock = os.clock()
    local is_save_load = (type(e) == "table" and e.follows_save == true)
    bsx.log(string.format("RESUME_ANYWHERE_WORLD_READY gen=%s follows_save=%s",
        tostring(e and e.generation), tostring(is_save_load)))

    load_saved()
    update_coord_labels(game.player_position())
    if not is_save_load then
        clear_curtain()
        set_status_state("status.fast_travel_skip")
        return
    end

    if slot_pending and auto_resume and game.world.teleport then
        -- Never warp unexpectedly long after play resumes. A later manual
        -- restore still reads the loaded slot.
        resume_deadline = os.clock() + 5.0
        return
    end
    resume_on_load()
end)

bsx.on("title_screen", function()
    leave_world()
    set_status_state("status.title_screen")
end)

bsx.on("frame", function()
    local now = os.clock()
    if nudge_target then
        if now > nudge_until or nudge_count >= 2 then
            nudge_target = nil
        elseif now >= nudge_next_probe then
            nudge_next_probe = now + 0.20
            local pos = game.player_position()
            if pos and is_finite(pos.x) and is_finite(pos.y) and is_finite(pos.z) then
                local dx = pos.x - nudge_target.x
                local dz = pos.z - nudge_target.z
                if (dx * dx + dz * dz) <= 25.0 then
                    local surf_y = probe_surface_y(nudge_target.x, nudge_target.y, nudge_target.z)
                    if surf_y and pos.y < (surf_y - 0.30) then
                        nudge_count = nudge_count + 1
                        local ok_n, moved = pcall(game.world.teleport, nudge_target.x, surf_y + 0.45,
                            nudge_target.z, nudge_target.yaw_deg, false)
                        if ok_n and moved then
                            bsx.log(string.format("RESUME_ANYWHERE_SURFACE_NUDGE count=%d pos_y=%.2f surf_y=%.2f",
                                nudge_count, pos.y, surf_y))
                        end
                    end
                end
            end
        end
    end
    if curtain_state == "loading" then
        draw_curtain(curtain_alpha, curtain_label)
        if now - curtain_started >= 25.0 then
            bsx.log("Resume Anywhere: loading curtain failsafe timeout")
            fade_out_curtain(0.4)
        end
    elseif curtain_state == "settling" then
        local ps = game.player_state and game.player_state() or nil
        if ps and ps.dead then
            clear_curtain()
        else
            draw_curtain(curtain_alpha, curtain_label)
            local elapsed = now - settle_start
            local pos = game.player_position()
            local settled = false
            if pos and settle_target and is_finite(pos.y) then
                local dx = pos.x - settle_target.x
                local dz = pos.z - settle_target.z
                local near_xz = (dx * dx + dz * dz) < (15.0 * 15.0)
                if near_xz and last_y and math.abs(pos.y - last_y) < 0.08 then
                    stable_since = stable_since or now
                    if elapsed >= settle_min and (now - stable_since) >= 0.65 then
                        settled = true
                    end
                else
                    stable_since = nil
                end
                last_y = pos.y
            end
            if settled or elapsed >= settle_max then
                toast(T("toast.resumed"), "ok")
                fade_out_curtain(0.5)
            end
        end
    end

    if not world_up and not slot_pending then return end
    if now - last_ui_clock >= 0.5 then
        last_ui_clock = now
        if resume_deadline and (now > resume_deadline or not auto_resume) then
            resume_deadline = nil
            fade_out_curtain(0.3)
        end
        if slot_pending then
            load_saved()
            if not slot_pending then
                last_poll_clock = now
                if resume_deadline then resume_on_load() end
            end
        end
        update_coord_labels(game.player_position())
    end
    if world_up and auto_save and not slot_pending and (now - last_poll_clock >= interval_sec) then
        last_poll_clock = now
        save_now(false)
    end
end)

load_saved()
update_coord_labels(nil)
bsx.log("RESUME_ANYWHERE_LOADED auto_save=" .. tostring(auto_save) .. " auto_resume=" .. tostring(auto_resume))
