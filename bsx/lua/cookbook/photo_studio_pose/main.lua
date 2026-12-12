-- Photo Studio Pose (Lua API 9)
-- Four consolidated panels: General & Camera, Character & Pose, Lights & World,
-- and Presets (full-scene export/import and Quick Slots).

local catalog = require("pose_catalog")
local gmath = require("gizmo_math")
local lights = require("studio_lights")
local presets = require("studio_presets")
local T = bsx.i18n.load()
presets.set_translator(T)
catalog.set_translator(T)

-- Pending Changes approval loads a read-only VM. BSX reloads it on approval.
if not (game.camera and game.camera.set_free_cam and game.photo and game.photo.play_pose) then
  local prompt = bsx.ui.panel(T("t.cam"))
  local message = prompt:text(catalog.trim_utf8(T("st.need_approval"), 127))
  bsx.on("language_changed", function()
    prompt:set_title(T("t.cam"))
    prompt:set_text(message, catalog.trim_utf8(T("st.need_approval"), 127))
  end)
  return
end

local clamp, round1, round2 = gmath.clamp, gmath.round1, gmath.round2
local function clamp_text(text)
  return catalog.trim_utf8(text, 127)
end
local function toast_msg(msg, level)
  if bsx.ui and bsx.ui.toast then
    bsx.ui.toast(clamp_text(msg), { level = level or "info", duration_ms = 2600 })
  end
end

-- Camera & Environment persisted defaults ([PhotoStudio] only)
local freecam_hotkey = config.string("PhotoStudio", "FreeCamHotkey", "f9")
local freecam_speed = clamp(config.float("PhotoStudio", "FreeCamSpeed", 20.0), 1.0, 200.0)
local fov_deg = clamp(config.float("PhotoStudio", "FovDeg", 65.0), 30.0, 140.0)
local roll_deg = clamp(config.float("PhotoStudio", "RollDeg", 0.0), -180.0, 180.0)
local world_speed = clamp(config.float("PhotoStudio", "WorldSpeed", 1.0), 0.0, 3.0)
-- Freeze is transient, including when upgrading an INI saved while frozen.
if world_speed < 0.005 then world_speed = 1.0 end
local world_frozen = false
local world_speed_active = world_frozen or (math.abs(world_speed - 1.0) >= 0.01)
local lua_world_speed_pushed, release_fov = false, false

-- These two host-owned tweaks survive a save transition. Release them when
-- commands are available again, retaining failed requests for the next reset.
local function release_camera_and_speed()
  local problem
  if release_fov then
    local ok, why = game.camera.set_fov(nil)
    if ok then release_fov = false else problem = why end
  end
  if lua_world_speed_pushed then
    local ok, why = game.world.set_game_speed(nil)
    if ok then lua_world_speed_pushed = false else problem = problem or why end
  end
  return not (release_fov or lua_world_speed_pushed), problem
end
local dof_mod, wind_mod
local letterbox_enabled = config.bool("PhotoStudio", "LetterboxEnabled", false)
local letterbox_aspect_idx = math.floor(clamp(config.int("PhotoStudio", "LetterboxAspect", 1), 1, 6))
local letterbox_bar_pct = clamp(config.float("PhotoStudio", "LetterboxBarPct", 12.0), 0.0, 30.0)

-- Live Photo Studio state (backed directly by native game.photo.* API)
local sync_cat_idx, sync_pose_idx, sync_expr_idx, sync_look_idx = 0, 0, 0, 0
local sync_look_strength, sync_yaw_deg, sync_offset_x, sync_offset_z = 1.0, 0.0, 0.0, 0.0
local photo_api_avail = {}
local function server_enabled()
  return photo_api_avail.server_commands == true
end

local function server_setting(av)
  if av.server_commands ~= nil then return av.server_commands end
  -- BSX 0.7.1 checks ServerCommands before validating coordinates. The
  -- position setter cannot change the camera without all three coordinates.
  local ok, _, reason = pcall(game.camera.set_free_cam_pos)
  return ok and type(reason) == "string" and not reason:find("ServerCommands=1", 1, true)
end
local photo_api_ready, sync_pose_active, sync_pose_paused = false, false, false
local world_speed_ready, cloth_ready = false, false
local sync_pose_speed, sync_scrub_norm = 1.0, 0.0
local sync_hide_idle_props = false
local sync_pose_time_sec, sync_pose_duration_sec = 0.0, 0.0
local last_clip_status, prev_clip_status, last_clip_error = "idle", "idle", ""

local pack_list = catalog.load_pack_manifest(bsx.fs)
local pack_labels = {}
for i = 1, #pack_list do pack_labels[i] = pack_list[i].name end
local active_pack_idx = 1
local active_entries = catalog.load_pack_entries(bsx.fs, pack_list[1].id)
local active_entry_idx = 0
local active_clip_path = ""

local freecam_active, fov_active, world_ready, logged_ready, title_reset_done = false, false, false, false, true
local bus_rx_suppress = false
local status_poll_tick, scrub_hold_ticks, draw_was_active = 0, 0, false
local pose_ui_last_uptime, pose_ui_tick = nil, 0
local input_captured = false

local bm_idx = 1
local bookmarks = { {}, {}, {} }

local panel = bsx.ui.panel(T("t.cam"))
local pose_panel = bsx.ui.panel(T("t.cp"))
local world_panel = bsx.ui.panel(T("t.lw"))

local W = {}
local poll_tick, wr_poll_tick = 0, 0
local L = catalog.build_locale_caches(T)
local freecam_hotkey_handle = nil
local gizmo

local function acquire_capture()
  if input_captured then return true end
  if world_ready and server_enabled() and game.input and game.input.set_capture then
    local ok, captured = pcall(game.input.set_capture, { mouse = true, camera = true })
    input_captured = ok and captured == true
  end
  if not input_captured then toast_msg(T("st.no_capture"), "warn") end
  return input_captured
end

local function release_capture()
  if input_captured then
    -- The host also releases capture when a world goes away.
    local ok, released = pcall(game.input.set_capture, nil)
    if not world_ready or (ok and released) then input_captured = false end
  end
  if gizmo then gizmo.cancel_drag() end
end

local function current_pose_entry()
  if not sync_pose_active and active_entry_idx == 0 and active_clip_path == "" then return nil end
  local cur = active_entries[active_entry_idx]
  if cur and (active_clip_path == "" or cur.male_clip == active_clip_path) then return cur end
  if active_clip_path ~= "" then
    for i = 1, #active_entries do
      if active_entries[i].male_clip == active_clip_path then active_entry_idx = i; return active_entries[i] end
    end
    local pk = pack_list[active_pack_idx]
    return { cat_idx = sync_cat_idx, pose_idx = sync_pose_idx, category = pk and pk.name or "Archive", label = active_clip_path, male_clip = active_clip_path }
  end
  local entry = catalog.find_pose(sync_cat_idx, sync_pose_idx)
  if entry then return entry end
  local cat_list = catalog.poses_in_category(sync_cat_idx)
  if #cat_list > 0 then sync_pose_idx = cat_list[1].pose_idx; return cat_list[1] end
  return catalog.poses[1]
end

local function set_status(msg)
  if W.status then panel:set_text(W.status, clamp_text(msg)) end
end

local photo_err_logged = {}
local function report_photo_error(tag, reason)
  local why = (reason ~= nil and tostring(reason) ~= "") and tostring(reason) or "unknown error"
  local key = tostring(tag) .. ":" .. why
  if not photo_err_logged[key] then
    photo_err_logged[key] = true
    bsx.log("photo_studio_pose [" .. tostring(tag) .. "] failed: " .. why)
  end
  set_status("[" .. tostring(tag) .. "] " .. why)
end

local function call_photo(tag, fn, ...)
  local ok, res, why = pcall(fn, ...)
  if not ok then
    report_photo_error(tag, res)
    return false, res
  end
  if not res then
    report_photo_error(tag, why)
    return false, why
  end
  return true
end

gizmo = gmath.create_controller({
  bsx = bsx, game = game, config = config, catalog = catalog, T = T,
  clamp_text = clamp_text, toast = toast_msg, set_status = set_status,
  call_photo = call_photo, acquire_capture = acquire_capture, release_capture = release_capture,
  get_L = function() return L end,
  is_world_ready = function() return world_ready end,
  is_bones_ready = function() return world_ready and photo_api_avail.bones == true end,
})

local function format_pose_state_badge()
  if sync_pose_paused then return T("po.pau") end
  if last_clip_status == "failed" or last_clip_status == "loading" or last_clip_status == "playing" or last_clip_status == "stopped" then
    return T("clip." .. last_clip_status)
  end
  return sync_pose_active and T("po.act") or T("po.off")
end

local function update_sync_labels()
  if not W.sync_status or not W.pose_clip then return end
  local entry = current_pose_entry()
  local pk = pack_list[active_pack_idx]
  local cat_name = (not entry) and T("po.off") or ((pk and pk.id ~= "curated") and (entry.category or pk.name) or (L.cats[sync_cat_idx + 1] or "?"))
  local emo_name = L.emotions[sync_expr_idx + 1] or "normal"
  local look_name = L.looks[sync_look_idx + 1] or T("look.0")
  pose_panel:set_text(W.sync_status, clamp_text(T("st.br_fmt", {
    br = photo_api_ready and T("br.rdy") or T("br.std"),
    ph = photo_api_avail.poses and T("ph.opn") or T("ph.cls"),
    po = sync_pose_paused and T("po.pau") or (sync_pose_active and T("po.act") or T("po.off")),
    cs = format_pose_state_badge(),
  })))
  if last_clip_status == "failed" and last_clip_error ~= "" then
    pose_panel:set_text(W.pose_clip, clamp_text(T("st.clip_f", { err = last_clip_error })))
  elseif entry then
    pose_panel:set_text(W.pose_clip, clamp_text(T("st.clip_sel", { cat = cat_name, lbl = entry.label, emo = emo_name, look = look_name })))
  else
    pose_panel:set_text(W.pose_clip, clamp_text(T("st.clip_nol", { cat = cat_name, emo = emo_name, look = look_name })))
  end
  pose_panel:set_text(W.offset_info, clamp_text(T("st.off_fmt", {
    t = string.format("%.2f", sync_pose_time_sec), d = string.format("%.2f", sync_pose_duration_sec),
    y = string.format("%.1f", sync_yaw_deg), x = string.format("%.2f", sync_offset_x), z = string.format("%.2f", sync_offset_z),
  })))
  if wind_mod then wind_mod.update_status() end
end

local function sync_tbl()
  local entry = current_pose_entry()
  return {
    cat_idx = sync_cat_idx, pose_idx = sync_pose_idx, clip_path = entry and entry.male_clip or "",
    expr_idx = sync_expr_idx, look_idx = sync_look_idx, look_strength = round2(sync_look_strength),
    yaw_deg = round1(sync_yaw_deg), offset_x = round2(sync_offset_x), offset_z = round2(sync_offset_z),
    pose_active = sync_pose_active, pose_paused = sync_pose_paused,
    pose_speed = round2(sync_pose_speed), scrub_norm = clamp(sync_scrub_norm, 0.0, 1.0),
    hide_idle_props = sync_hide_idle_props,
  }
end

local function apply_tbl(st)
  sync_cat_idx, sync_pose_idx, sync_expr_idx, sync_look_idx = st.cat_idx, st.pose_idx, st.expr_idx, st.look_idx
  sync_look_strength, sync_yaw_deg, sync_offset_x, sync_offset_z = st.look_strength, st.yaw_deg, st.offset_x, st.offset_z
  sync_pose_active, sync_pose_paused = st.pose_active, st.pose_paused
  sync_scrub_norm = st.scrub_norm
  if st.clip_path ~= nil then active_clip_path = st.clip_path end
end

local function refresh_photo_availability()
  if not (game.photo and game.photo.availability) then
    photo_api_avail = {}
    photo_api_ready, world_speed_ready, cloth_ready = false, false, false
    return
  end
  local ok, av = pcall(game.photo.availability)
  if ok and type(av) == "table" then
    av.server_commands = server_setting(av)
    photo_api_avail = av
    photo_api_ready = (av.poses == true or av.bones == true or av.lights == true or av.transform == true)
    world_speed_ready = (av.world_speed == true)
    cloth_ready = (av.cloth == true)
  else
    photo_api_avail = {}
    photo_api_ready, world_speed_ready, cloth_ready = false, false, false
  end
end

local function push_pose_play(clip_path)
  if not world_ready or not photo_api_avail.poses then
    sync_pose_active, sync_pose_paused = false, false
    active_entry_idx, active_clip_path = 0, ""
    if W.pose_lb then pose_panel:set_value(W.pose_lb, 0) end
    local why = T(world_ready and "st.no_pose" or "st.wait")
    toast_msg(why, "warn")
    return false, why
  end
  if type(clip_path) ~= "string" or clip_path == "" then return false, T("st.no_pose") end
  local ok, why = call_photo("play_pose", game.photo.play_pose, clip_path, { speed = sync_pose_speed, paused = sync_pose_paused })
  if not ok then
    sync_pose_active, sync_pose_paused = false, false
    last_clip_status, last_clip_error = "failed", tostring(why or "failed")
    update_sync_labels()
  end
  return ok, why
end

local function push_pose_stop()
  if not (world_ready and photo_api_avail.poses and game.photo and game.photo.stop_pose) then return end
  return call_photo("stop_pose", game.photo.stop_pose)
end

local function push_pose_control(send_scrub)
  if not (world_ready and photo_api_avail.poses and game.photo and game.photo.set_pose_control) then return end
  return call_photo("set_pose_control", game.photo.set_pose_control, {
    paused = sync_pose_paused,
    speed = sync_pose_speed,
    scrub = send_scrub and sync_scrub_norm or nil,
  })
end

local function push_expr()
  if not (world_ready and photo_api_avail.expressions and game.photo and game.photo.set_expression) then return end
  return call_photo("set_expression", game.photo.set_expression, sync_expr_idx)
end

local function push_look()
  if not (world_ready and photo_api_avail.look_at and game.photo and game.photo.set_look_at) then return end
  return call_photo("set_look_at", game.photo.set_look_at, sync_look_idx, sync_look_strength)
end

local function push_idle_props(clear_now)
  if not (world_ready and photo_api_avail.idle_props and game.photo and game.photo.set_idle_props) then return end
  return call_photo("set_idle_props", game.photo.set_idle_props, { hide = sync_hide_idle_props == true, clear_now = clear_now == true })
end

local function push_transform(mode)
  if not (world_ready and photo_api_avail.transform and game.photo and game.photo.set_character_transform) then return end
  if mode == "reset" or mode == true then
    call_photo("set_character_transform", game.photo.set_character_transform, { reset = true })
    return
  end
  local opts = {}
  if mode == "yaw" then
    opts.yaw = sync_yaw_deg
  elseif mode == "xz" then
    opts.offset_x = sync_offset_x
    opts.offset_z = sync_offset_z
  else
    opts.yaw = sync_yaw_deg
    opts.offset_x = sync_offset_x
    opts.offset_z = sync_offset_z
  end
  return call_photo("set_character_transform", game.photo.set_character_transform, opts)
end

local function emit_pose_cmd(clip_path_or_nil)
  if type(clip_path_or_nil) == "string" and clip_path_or_nil ~= "" then
    return push_pose_play(clip_path_or_nil)
  else
    return push_pose_stop()
  end
end

local function sync_pose_widgets_from_state()
  bus_rx_suppress = true
  local pk = pack_list[active_pack_idx]
  if W.pose_lb then
    if not sync_pose_active and active_entry_idx == 0 then
      pose_panel:set_value(W.pose_lb, 0)
    elseif active_entry_idx > 0 then
      pose_panel:set_value(W.pose_lb, active_entry_idx)
    elseif pk and pk.id == "curated" then
      local built = catalog.build_listbox_items(active_entries, sync_cat_idx, sync_pose_idx)
      pose_panel:set_value(W.pose_lb, built.selected_idx)
    end
  end
  if W.expr_combo then pose_panel:set_value(W.expr_combo, sync_expr_idx + 1) end
  if W.look_combo then pose_panel:set_value(W.look_combo, sync_look_idx + 1) end
  if W.look_str_sl then pose_panel:set_value(W.look_str_sl, math.floor(clamp(sync_look_strength, 0.0, 1.0) * 100.0 + 0.5)) end
  if W.yaw_sl then pose_panel:set_value(W.yaw_sl, sync_yaw_deg) end
  if W.freeze_pose_cb then pose_panel:set_value(W.freeze_pose_cb, sync_pose_paused) end
  if W.pose_spd_sl then pose_panel:set_value(W.pose_spd_sl, sync_pose_speed) end
  if W.pose_scrub_sl then pose_panel:set_value(W.pose_scrub_sl, sync_scrub_norm) end
  if W.hide_props_cb then pose_panel:set_value(W.hide_props_cb, sync_hide_idle_props) end
  bus_rx_suppress = false
end

local function poll_photo_status()
  if not (world_ready and photo_api_ready and W.pose_lb and game.photo and game.photo.status) then return end
  local ok, st = pcall(game.photo.status)
  if not ok or type(st) ~= "table" then return end

  local changed = false
  local ncs = tostring(st.clip_status or last_clip_status)
  local nce = tostring(st.clip_error or "")
  if ncs ~= last_clip_status or nce ~= last_clip_error then
    last_clip_status, last_clip_error, changed = ncs, nce, true
  end
  if scrub_hold_ticks == 0 then
    local nt = tonumber(st.pose_time_sec) or sync_pose_time_sec
    local nd = tonumber(st.pose_duration_sec) or sync_pose_duration_sec
    local dur_changed = math.abs(nd - sync_pose_duration_sec) > 0.005
    local time_changed = false
    if sync_pose_paused or not sync_pose_active or sync_pose_speed <= 0.001 then
      time_changed = math.abs(nt - sync_pose_time_sec) > 0.005
    else
      local d = math.abs(nt - sync_pose_time_sec)
      if nd > 0.05 then
        local circ = math.min(d, math.abs(nd - d))
        time_changed = (circ > 0.12)
      else
        time_changed = (d > 0.12)
      end
    end
    if dur_changed or time_changed then
      sync_pose_time_sec, sync_pose_duration_sec, changed = math.max(0.0, nt), math.max(0.0, nd), true
      if sync_pose_duration_sec > 0.01 then
        local norm = clamp((sync_pose_time_sec % sync_pose_duration_sec) / sync_pose_duration_sec, 0.0, 1.0)
        if math.abs(norm - sync_scrub_norm) > 0.01 then
          sync_scrub_norm = norm; bus_rx_suppress = true; pose_panel:set_value(W.pose_scrub_sl, sync_scrub_norm); bus_rx_suppress = false
        end
      end
    end
  end
  if last_clip_status == "failed" then
    sync_pose_active, sync_pose_paused = false, false
    if W.freeze_pose_cb then pose_panel:set_value(W.freeze_pose_cb, false) end
  end
  if last_clip_status == "failed" and prev_clip_status ~= "failed" then
    toast_msg(T("st.clip_f", { err = last_clip_error ~= "" and last_clip_error or ".paa" }), "warn")
  end
  prev_clip_status = last_clip_status
  if changed then update_sync_labels() end
end

local function update_bookmark_info()
  if not W.bm_info then return end
  local b = bookmarks[bm_idx]
  panel:set_text(W.bm_info, (b and b.set) and clamp_text(T("bm.set", {
    slot = bm_idx, x = string.format("%.1f", b.x or 0), y = string.format("%.1f", b.y or 0),
    z = string.format("%.1f", b.z or 0), fov = string.format("%.0f", b.fov or 65), roll = string.format("%.0f", b.roll or 0),
  })) or T("bm.empty", { slot = bm_idx }))
end

local function load_bookmarks_disk()
  local data = catalog.load_json(bsx.fs, bsx.json, "bookmarks.json")
  if type(data) == "table" then
    for i = 1, 3 do
      local b = data["s" .. tostring(i)]
      if type(b) == "table" and b.set then bookmarks[i] = b end
    end
  end
  update_bookmark_info()
end

local function apply_freecam(on, via_hotkey)
  freecam_active = on == true and world_ready and server_enabled()
  if W.freecam_cb then panel:set_value(W.freecam_cb, freecam_active) end
  if not world_ready or not server_enabled() then
    set_status(T(world_ready and "st.need_server" or "st.wait"))
    return false
  end
  local ok, why = game.camera.set_free_cam(freecam_active)
  if ok then
    local msg = T(freecam_active and "st.fc_on" or "st.fc_off")
    set_status(msg)
    if via_hotkey then toast_msg(msg, "info") end
    bsx.log("photo_studio_pose: " .. msg)
  else
    freecam_active = false
    if W.freecam_cb then panel:set_value(W.freecam_cb, false) end
    local msg = T("st.fc_blk", { why = tostring(why) })
    set_status(msg)
    toast_msg(msg, "warn")
  end
  return ok, why
end

local function restore_position(b)
  local f = b.forward
  if type(f) == "table" and type(f.x) == "number" and type(f.y) == "number" and type(f.z) == "number" then
    return game.camera.set_free_cam_pos(b.x, b.y, b.z, f.x, f.y, f.z)
  end
  return game.camera.set_free_cam_pos(b.x, b.y, b.z)
end

local function rebind_freecam_hotkey(key)
  if freecam_hotkey_handle then bsx.off(freecam_hotkey_handle); freecam_hotkey_handle = nil end
  if not server_enabled() or type(key) ~= "string" or key == "" then return end
  local ok, res = pcall(bsx.hotkey, key, function() apply_freecam(not freecam_active, true) end)
  if ok and res then freecam_hotkey_handle = res end
end

local function refresh_ui_state_line()
  if not W.ui_state then return end
  local lb_str = letterbox_enabled and (T("state.on") .. " (" .. (L.aspects[letterbox_aspect_idx] or T("asp.cust")) .. ")") or T("state.off")
  if not (game.ui and game.ui.state) then
    panel:set_text(W.ui_state, clamp_text(T("st.ui_unavail", { lb = lb_str })))
    return
  end
  local st, why = game.ui.state()
  if not st then
    panel:set_text(W.ui_state, clamp_text(T("st.ui_pend", { why = tostring(why or "pending"), lb = lb_str })))
    return
  end
  panel:set_text(W.ui_state, clamp_text(T("st.ui", {
    m = st.menu_open and "Y" or "N", mp = st.world_map_open and "Y" or "N",
    ts = string.format("%.2f", tonumber(st.menu_time_scale) or 1.0), lb = lb_str,
  })))
end

local function apply_world_speed_state(spd, frozen, immediate, label)
  local previous_speed, previous_frozen, previous_active = world_speed, world_frozen, world_speed_active
  local function finish(ok, why)
    if not ok then
      world_speed, world_frozen, world_speed_active = previous_speed, previous_frozen, previous_active
    end
    bus_rx_suppress = true
    if W.ws_sl then panel:set_value(W.ws_sl, world_speed) end
    if W.wf_cb then panel:set_value(W.wf_cb, world_frozen) end
    bus_rx_suppress = false
    return ok, why
  end
  world_speed = (spd == nil) and 1.0 or round2(clamp(spd, 0.0, 3.0))
  world_frozen = (frozen == true) or (world_speed < 0.005)
  world_speed_active = world_frozen or (math.abs(world_speed - 1.0) >= 0.01)
  if not world_ready then
    set_status(T("st.wait"))
    return finish(false, T("st.wait"))
  end
  if not world_speed_ready and not server_enabled() then
    if not world_speed_active then return finish(true) end
    return finish(false, T("st.partial"))
  end
  if world_speed_ready and game.photo and game.photo.set_world_speed then
    if lua_world_speed_pushed then
      local released, why = game.world.set_game_speed(nil)
      if not released then
        set_status(T("st.spd_f", { why = tostring(why) }))
        return finish(false, why)
      end
      lua_world_speed_pushed = false
    end
    local ok, why = call_photo("set_world_speed", game.photo.set_world_speed, { active = world_speed_active, speed = world_speed, frozen = world_frozen })
    set_status(ok and T("st.ws_br", { val = label or (world_frozen and T("st.ws_froz") or string.format("%.2fx", world_speed)) })
      or T("st.spd_f", { why = tostring(why) }))
    return finish(ok, why)
  else
    local ok, why
    if not world_speed_active then
      ok, why = game.world.set_game_speed(nil)
      if ok then lua_world_speed_pushed = false end
    else
      local eff = world_frozen and 0.05 or clamp(world_speed, 0.05, 3.0)
      ok, why = game.world.set_game_speed(eff)
      if ok then lua_world_speed_pushed = true end
    end
    set_status(ok and T("st.ws", { val = label or (world_frozen and T("st.ws_flr") or string.format("%.2fx", world_speed)) })
      or T("st.spd_f", { why = tostring(why) }))
    return finish(ok, why)
  end
end

local function nudge_player_transform(dx, dz)
  sync_offset_x = round2(clamp(sync_offset_x + dx, -4.0, 4.0))
  sync_offset_z = round2(clamp(sync_offset_z + dz, -4.0, 4.0))
  if world_ready and photo_api_avail.transform then
    push_transform("xz")
    set_status(T("st.pl_tf", { y = string.format("%.1f", sync_yaw_deg), x = string.format("%.2f", sync_offset_x), z = string.format("%.2f", sync_offset_z) }))
  end
  update_sync_labels()
end

dof_mod = presets.create_dof_env({
  game = game, catalog = catalog, config = config, toast = toast_msg,
  is_world_ready = function() return world_ready end, is_server_enabled = server_enabled,
})

local reset_studio
local function ready_message()
  if not photo_api_avail.poses then return T("st.no_pose") end
  if not server_enabled() then return T("st.need_server") end
  return T("st.ready", { key = tostring(freecam_hotkey) })
end

local function build_cam_tab(is_rebuild)
  W.status = panel:text(clamp_text(world_ready and ready_message() or T("st.wait_full")))
  panel:button(T("btn.reset_all_studio"), function() reset_studio() end)
  W.pose = panel:text(T("st.cam_init"))
  W.ui_state = panel:text(T("st.ui_init"))

  -- Tab 1: General & Camera
  panel:section(T("sec.cam_ws"), true)
  if server_enabled() then
    W.freecam_cb = panel:checkbox(T("cb.fc"), freecam_active, function(on) apply_freecam(on, false) end)
    panel:same_line()
    W.freecam_hk = panel:hotkey(T("hk"), freecam_hotkey, function(nk)
      freecam_hotkey = nk; rebind_freecam_hotkey(nk); set_status(T("st.fc_hk", { key = tostring(nk) }))
    end)
    W.speed_sl = panel:slider(T("sl.cam_spd"), 1.0, 200.0, freecam_speed, function(val)
      freecam_speed = round1(clamp(val, 1.0, 200.0))
      if world_ready then
        local ok, why = game.camera.set_free_cam_speed(freecam_speed)
        if not ok then set_status(T("st.cam_spd_f", { why = tostring(why) })) end
      end
    end)
    W.fov_sl = panel:slider(T("sl.fov"), 30.0, 140.0, fov_deg, function(val)
      fov_active = true; fov_deg = math.floor(clamp(val, 30.0, 140.0) + 0.5)
      if world_ready then
        local ok, why = game.camera.set_fov(fov_deg)
        if not ok then set_status(T("st.fov_f", { why = tostring(why) })) end
      end
    end)
    W.roll_sl = panel:slider(T("sl.roll"), -180.0, 180.0, roll_deg, function(val)
      roll_deg = round1(clamp(val, -180.0, 180.0))
      if world_ready then
        local ok, why = game.camera.set_roll(roll_deg)
        if not ok then set_status(T("st.roll_f", { why = tostring(why) })) end
      end
    end)
  else
    panel:text(clamp_text(T("st.need_server")))
  end
  if world_speed_ready or server_enabled() then
    W.ws_sl = panel:slider(T("sl.ws"), 0.0, 3.0, world_speed, function(val)
      if bus_rx_suppress then return end
      apply_world_speed_state(val, val < 0.005, false)
    end)
    W.wf_cb = panel:checkbox(T("cb.fw"), world_frozen, function(on)
      if bus_rx_suppress then return end
      local fz = (on == true)
      apply_world_speed_state(fz and 0.0 or (world_speed < 0.01 and 1.0 or world_speed), fz, true)
    end)
    panel:same_line()
    panel:button("0.25x", function() apply_world_speed_state(0.25, false, true, "0.25x") end)
    panel:same_line()
    panel:button("1.0x", function() apply_world_speed_state(1.0, false, true, "1.0x") end)
  else
    panel:text(clamp_text(T("st.partial")))
  end
  if server_enabled() then
    panel:button(T("btn.tp_cam"), function()
      if not world_ready then return set_status(T("st.wait")) end
      local pose, pwhy = game.camera.pose()
      if not pose then return set_status(T("st.pose_un", { why = tostring(pwhy) })) end
      local ok, why = game.world.teleport(pose.x, pose.y, pose.z)
      if ok then
        local msg = T("st.tp_ok", { x = string.format("%.1f", pose.x), y = string.format("%.1f", pose.y), z = string.format("%.1f", pose.z) })
        set_status(msg); toast_msg(msg, "info")
      else set_status(T("st.tp_f", { why = tostring(why) })) end
    end)
    panel:same_line()
    panel:button(T("btn.tp_xh"), function()
      if not world_ready then return set_status(T("st.wait")) end
      local hit, rwhy = game.world.raycast(400.0)
      if not hit then return set_status(T("st.ray_f", { why = tostring(rwhy) })) end
      if not hit.hit then return set_status(T("st.ray_no")) end
      local ok, why = game.world.teleport(hit.x, hit.y, hit.z, nil, true)
      if ok then
        local msg = T("st.xh_ok", { d = string.format("%.1f", hit.distance or 0), x = string.format("%.1f", hit.x), y = string.format("%.1f", hit.y), z = string.format("%.1f", hit.z) })
        set_status(msg); toast_msg(msg, "info")
      else set_status(T("st.tp_f", { why = tostring(why) })) end
    end)
    panel:same_line()
    panel:button(T("btn.rst_view"), function()
      freecam_active, fov_active, roll_deg, fov_deg = false, false, 0.0, 65.0
      panel:set_value(W.freecam_cb, false); panel:set_value(W.roll_sl, 0.0); panel:set_value(W.fov_sl, 65.0)
      apply_world_speed_state(1.0, false, true, "1.0x")
      if world_ready then game.camera.set_free_cam(false); game.camera.set_roll(0.0); game.camera.set_fov(nil) end
      set_status(T("st.view_rst")); toast_msg(T("toast.view_rst"), "info")
    end)
  end
  panel:end_section()

  dof_mod.attach_dof_section(panel)

  panel:section(T("sec.framing"), false)
  W.lb_cb = panel:checkbox(T("cb.lb"), letterbox_enabled, function(on)
    letterbox_enabled = (on == true); refresh_ui_state_line()
  end)
  panel:same_line()
  W.lb_combo = panel:combo(T("lb.asp"), L.aspects, letterbox_aspect_idx, function(idx)
    letterbox_aspect_idx = idx; refresh_ui_state_line()
  end)
  W.lb_size = panel:slider(T("sl.lb_sz"), 0.0, 30.0, letterbox_bar_pct, function(val)
    letterbox_bar_pct = round1(clamp(val, 0.0, 30.0))
    if letterbox_aspect_idx ~= 6 then letterbox_aspect_idx = 6; panel:set_value(W.lb_combo, 6) end
    refresh_ui_state_line()
  end)
  panel:separator()
  presets.setup_grid_widgets(panel, config, is_rebuild)
  panel:end_section()

  panel:section(T("sec.shots"), false)
  if server_enabled() then
    W.bm_info = panel:text(T("bm.empty", { slot = bm_idx }))
    W.bm_combo = panel:combo(T("c.bm"), L.slots, bm_idx, function(idx) bm_idx = idx; update_bookmark_info() end)
    panel:button(T("btn.save_shot"), function()
      if not world_ready then return set_status(T("st.wait")) end
      local pose, why = game.camera.pose()
      if not pose then return set_status(T("st.pose_un", { why = tostring(why) })) end
      local ds = dof_mod.state
      bookmarks[bm_idx] = catalog.make_bookmark(pose, fov_active, fov_deg, roll_deg, ds.override, ds.enabled, ds.focus, ds.focal, ds.aperture, ds.bokeh)
      update_bookmark_info()
      local ok, sw = catalog.save_json(bsx.fs, bsx.json, "bookmarks.json", { s1 = bookmarks[1], s2 = bookmarks[2], s3 = bookmarks[3] })
      set_status(ok and T("st.shot_ok", { slot = bm_idx }) or T("st.shot_mem", { why = tostring(sw) }))
      if ok then toast_msg(T("st.shot_ok", { slot = bm_idx }), "info") end
    end)
    panel:same_line()
    panel:button(T("btn.load_shot"), function()
      if not world_ready then return set_status(T("st.wait")) end
      local b = bookmarks[bm_idx]; if not (b and b.set) then return set_status(T("st.slot_emp", { slot = bm_idx })) end
      if not freecam_active and not apply_freecam(true, false) then return end
      local ok, why = restore_position(b)
      if not ok then return set_status(T("st.shot_lf", { why = tostring(why) })) end
      fov_active, fov_deg, roll_deg = true, clamp(b.fov or 65.0, 30.0, 140.0), clamp(b.roll or 0.0, -180.0, 180.0)
      panel:set_value(W.fov_sl, fov_deg); panel:set_value(W.roll_sl, roll_deg)
      game.camera.set_fov(fov_deg); game.camera.set_roll(roll_deg)
      dof_mod.set_dof({ override = b.dof_ov == true, enabled = b.dof_en == true, focus = b.dof_focus, focal = b.dof_focal, aperture = b.dof_aperture, bokeh = b.dof_bokeh })
      set_status(T("st.shot_ld", { slot = bm_idx })); toast_msg(T("toast.shot_ld", { slot = bm_idx }), "info")
    end)
    panel:same_line()
  end
  panel:button(T("btn.save_ini"), function()
    if not (config.set and config.save) then return set_status(T("st.cfg_un")) end
    local cfg = {
      FreeCamHotkey = freecam_hotkey, GizmoHotkey = gizmo.hotkey, FreeCamSpeed = freecam_speed,
      FovDeg = fov_deg, RollDeg = roll_deg, WorldSpeed = world_frozen and 1.0 or world_speed, GizmoSensitivity = gizmo.sensitivity,
      LetterboxEnabled = letterbox_enabled, LetterboxAspect = letterbox_aspect_idx, LetterboxBarPct = letterbox_bar_pct,
    }
    for k, v in pairs(cfg) do config.set("PhotoStudio", k, v) end
    dof_mod.save_config(config)
    presets.save_config_keys(config)
    local ok, why = config.save()
    if ok then set_status(T("st.ini_ok")); toast_msg(T("toast.ini_ok"), "info")
    else set_status(T("st.ini_f", { why = tostring(why) })) end
  end)
  panel:end_section()
end

local function build_pose_tab()
  -- Tab 2: Character & Pose
  if not (photo_api_avail.expressions and photo_api_avail.look_at and photo_api_avail.transform and photo_api_avail.bones and photo_api_avail.idle_props) then
    pose_panel:text(clamp_text(T("st.partial")))
  end
  W.sync_status = pose_panel:text(clamp_text(T(photo_api_avail.poses and "st.br_init" or "st.no_pose")))
  if photo_api_avail.poses then
    pose_panel:section(T("sec.pose_tl"), true)
    W.pose_pack_combo = pose_panel:listbox(T("lb.ppack"), pack_labels, { selected = active_pack_idx, height = 84, searchable = false }, function(idx)
      if bus_rx_suppress then return end
      active_pack_idx = idx
      local pk = pack_list[idx]
      active_entries = catalog.load_pack_entries(bsx.fs, pk and pk.id or "curated")
      active_entry_idx = 0
      local built = catalog.build_listbox_items(active_entries, nil, nil)
      bus_rx_suppress = true
      pose_panel:set_items(W.pose_lb, built.items, 0)
      bus_rx_suppress = false
      update_sync_labels()
    end)
    local init_built = catalog.build_listbox_items(active_entries, sync_cat_idx, sync_pose_idx)
    W.pose_lb = pose_panel:listbox(T("lb.pcat"), init_built.items, { selected = active_entry_idx, height = 170, searchable = true }, function(idx)
      if bus_rx_suppress then return end
      local p = active_entries[idx]
      if p then
        active_entry_idx = idx
        active_clip_path = p.male_clip or ""
        local pk = pack_list[active_pack_idx]
        if pk and pk.id == "curated" then sync_cat_idx = p.cat_idx; sync_pose_idx = p.pose_idx end
        sync_pose_active = true
        sync_scrub_norm = 0.0; sync_pose_time_sec = 0.0; scrub_hold_ticks = 12; pose_ui_tick = 0
        bus_rx_suppress = true; pose_panel:set_value(W.pose_scrub_sl, 0.0); bus_rx_suppress = false
        emit_pose_cmd(active_clip_path)
        update_sync_labels()
      end
    end)
    W.pose_clip = pose_panel:text(T("st.clip_init"))
    W.pose_spd_sl = pose_panel:slider(T("sl.p_spd"), 0.0, 2.0, sync_pose_speed, function(val)
      if bus_rx_suppress then return end
      sync_pose_speed = round2(clamp(val, 0.0, 2.0)); push_pose_control(false); update_sync_labels()
    end)
    pose_panel:button("0.0x", function() sync_pose_speed = 0.0; pose_panel:set_value(W.pose_spd_sl, 0.0); push_pose_control(false); update_sync_labels() end)
    pose_panel:same_line()
    pose_panel:button("0.5x", function() sync_pose_speed = 0.5; pose_panel:set_value(W.pose_spd_sl, 0.5); push_pose_control(false); update_sync_labels() end)
    pose_panel:same_line()
    pose_panel:button("1.0x", function() sync_pose_speed = 1.0; pose_panel:set_value(W.pose_spd_sl, 1.0); push_pose_control(false); update_sync_labels() end)
    W.pose_scrub_sl = pose_panel:slider(T("sl.tl"), 0.0, 1.0, sync_scrub_norm, function(val)
      if bus_rx_suppress then return end
      sync_scrub_norm = clamp(val, 0.0, 1.0)
      scrub_hold_ticks = 18; pose_ui_tick = 0
      if sync_pose_duration_sec > 0.01 then sync_pose_time_sec = sync_scrub_norm * sync_pose_duration_sec end
      push_pose_control(true); update_sync_labels()
    end)
    local function step_frame(dir)
      local step = (sync_pose_duration_sec > 0.05) and (1.0 / (60.0 * sync_pose_duration_sec)) or (1.0 / 60.0)
      sync_scrub_norm = clamp(sync_scrub_norm + dir * step, 0.0, 1.0); sync_pose_paused = true
      scrub_hold_ticks = 18
      if sync_pose_duration_sec > 0.01 then sync_pose_time_sec = sync_scrub_norm * sync_pose_duration_sec end
      bus_rx_suppress = true; pose_panel:set_value(W.pose_scrub_sl, sync_scrub_norm); pose_panel:set_value(W.freeze_pose_cb, true); bus_rx_suppress = false
      push_pose_control(true); update_sync_labels()
    end
    pose_panel:button("-1f", function() step_frame(-1) end)
    pose_panel:same_line()
    pose_panel:button("+1f", function() step_frame(1) end)
    pose_panel:same_line()
    W.freeze_pose_cb = pose_panel:checkbox(T("cb.frz_p"), sync_pose_paused, function(on)
      if bus_rx_suppress then return end
      sync_pose_paused = (on == true); push_pose_control(false); update_sync_labels()
      set_status(T(sync_pose_paused and "st.p_frz" or "st.p_unfrz"))
    end)
    pose_panel:same_line()
    pose_panel:button(T("btn.stp_p"), function()
      sync_pose_active, sync_pose_paused = false, false
      active_entry_idx, active_clip_path = 0, ""
      sync_pose_time_sec, sync_pose_duration_sec, sync_scrub_norm, pose_ui_tick = 0.0, 0.0, 0.0, 0
      bus_rx_suppress = true
      pose_panel:set_value(W.pose_lb, 0)
      pose_panel:set_value(W.freeze_pose_cb, false)
      pose_panel:set_value(W.pose_scrub_sl, 0.0)
      bus_rx_suppress = false
      emit_pose_cmd(nil); update_sync_labels(); set_status(T("st.p_stop"))
    end)
    if photo_api_avail.idle_props then
      W.hide_props_cb = pose_panel:checkbox(T("cb.hide_pr"), sync_hide_idle_props, function(on)
        if bus_rx_suppress then return end
        sync_hide_idle_props = (on == true); push_idle_props(false); update_sync_labels()
      end)
      pose_panel:same_line()
      pose_panel:button(T("btn.clr_pr"), function()
        push_idle_props(true); set_status(T("st.pr_clr"))
      end)
      pose_panel:same_line()
    end
    pose_panel:button(T("btn.rst_p"), function()
      sync_cat_idx, sync_pose_idx, sync_expr_idx, sync_look_idx, sync_look_strength = 0, 0, 0, 0, 1.0
      sync_yaw_deg, sync_offset_x, sync_offset_z, sync_pose_active, sync_pose_paused = 0.0, 0.0, 0.0, false, false
      sync_pose_speed, sync_scrub_norm = 1.0, 0.0
      active_entry_idx, active_clip_path = 0, ""
      sync_pose_time_sec, sync_pose_duration_sec, pose_ui_tick = 0.0, 0.0, 0
      sync_pose_widgets_from_state()
      emit_pose_cmd(nil); push_pose_control(false); push_expr(); push_look()
      gizmo.reset_all(false)
      if photo_api_avail.transform then push_transform("reset") end
      update_sync_labels(); set_status(T("st.p_rst"))
    end)
    W.offset_info = pose_panel:text(T("st.off_fmt", { t = "0.00", d = "0.00", y = "0.0", x = "0.00", z = "0.00" }))
    pose_panel:end_section()
  end
  pose_panel:section(T("sec.expr_pos"), false)
  if photo_api_avail.expressions then
    W.expr_combo = pose_panel:combo(T("c.expr"), L.emotions, sync_expr_idx + 1, function(idx)
      if bus_rx_suppress then return end
      sync_expr_idx = idx - 1; push_expr(); update_sync_labels()
    end)
  end
  if photo_api_avail.look_at then
    W.look_combo = pose_panel:combo(T("c.look"), L.looks, sync_look_idx + 1, function(idx)
      if bus_rx_suppress then return end
      sync_look_idx = idx - 1; push_look(); update_sync_labels()
    end)
    W.look_str_sl = pose_panel:slider(T("sl.lstr"), 0.0, 100.0, math.floor(sync_look_strength * 100.0 + 0.5), function(val)
      if bus_rx_suppress then return end
      sync_look_strength = round2(clamp(val / 100.0, 0.0, 1.0)); push_look(); update_sync_labels()
    end)
  end
  if photo_api_avail.transform then
    W.yaw_sl = pose_panel:slider(T("sl.cyaw"), -180.0, 180.0, sync_yaw_deg, function(val)
      if bus_rx_suppress then return end
      sync_yaw_deg = round1(clamp(val, -180.0, 180.0))
      push_transform("yaw")
      update_sync_labels()
    end)
    pose_panel:button("-X", function() nudge_player_transform(-0.25, 0.0) end)
    pose_panel:same_line()
    pose_panel:button("+X", function() nudge_player_transform(0.25, 0.0) end)
    pose_panel:same_line()
    pose_panel:button("-Z", function() nudge_player_transform(0.0, -0.25) end)
    pose_panel:same_line()
    pose_panel:button("+Z", function() nudge_player_transform(0.0, 0.25) end)
  end
  pose_panel:end_section()
end

local function build_world_tab(is_rebuild)
  -- Tab 3: Lights & World
  if not photo_api_avail.lights or not cloth_ready then world_panel:text(clamp_text(T("st.partial"))) end
  if is_rebuild then
    lights.set_translator(T); lights.build_ui(photo_api_avail.lights and world_panel or false)
    dof_mod.attach_env_section(world_panel)
    wind_mod.build_ui(world_panel)
    gizmo.sync_sliders(); update_bookmark_info(); refresh_ui_state_line(); update_sync_labels()
  else
    lights.setup(bsx, game, gmath, {
      panel = photo_api_avail.lights and world_panel or false, T = T,
      is_world_ready = function() return world_ready end, toast = toast_msg, acquire_capture = acquire_capture,
    })
    dof_mod.attach_env_section(world_panel)
    wind_mod = presets.setup_wind_panel(world_panel, {
      game = game, catalog = catalog, toast = toast_msg, log = bsx.log,
      dof_env = dof_mod, is_server_enabled = server_enabled,
      is_world_ready = function() return world_ready end, is_suppressed = function() return bus_rx_suppress end,
      get_cloth_ready = function() return cloth_ready end,
    })
  end
end

local function build_ui(is_rebuild)
  W = {}
  build_cam_tab(is_rebuild)
  build_pose_tab()
  gizmo.build_ui(photo_api_avail.bones and pose_panel or nil)
  build_world_tab(is_rebuild)
end

refresh_photo_availability()
build_ui(false)

local function select_pack_by_id(pid, fall_c, fall_p, fall_clip)
  local target = 1
  for i = 1, #pack_list do if pack_list[i].id == pid then target = i; break end end
  if target ~= active_pack_idx then
    active_pack_idx = target
    active_entries = catalog.load_pack_entries(bsx.fs, pack_list[target].id)
    local built = catalog.build_listbox_items(active_entries, fall_c, fall_p)
    bus_rx_suppress = true
    pose_panel:set_value(W.pose_pack_combo, active_pack_idx)
    pose_panel:set_items(W.pose_lb, built.items, built.selected_idx)
    bus_rx_suppress = false
  end
  active_entry_idx = 0
  if type(fall_clip) == "string" and fall_clip ~= "" then
    for i = 1, #active_entries do if active_entries[i].male_clip == fall_clip then active_entry_idx = i; break end end
  end
  if active_entry_idx > 0 then bus_rx_suppress = true; pose_panel:set_value(W.pose_lb, active_entry_idx); bus_rx_suppress = false end
end

local function capture_all_scene()
  local cam_pose = (world_ready and game.camera and game.camera.pose) and game.camera.pose() or nil
  local pp = (world_ready and game.player_position) and game.player_position() or nil
  local pk, ds = pack_list[active_pack_idx], dof_mod.state
  return presets.build_scene_data({
    fov_active = fov_active, fov_deg = fov_deg, roll_deg = roll_deg, freecam_speed = freecam_speed, freecam_active = freecam_active,
    world_speed = world_speed, world_frozen = world_frozen, world_speed_active = world_speed_active,
    letterbox_enabled = letterbox_enabled, letterbox_aspect_idx = letterbox_aspect_idx, letterbox_bar_pct = letterbox_bar_pct,
    pack_id = pk and pk.id or "curated", cat_idx = sync_cat_idx, pose_idx = sync_pose_idx, clip_path = active_clip_path,
    pose_active = sync_pose_active, pose_paused = sync_pose_paused, pose_speed = sync_pose_speed, scrub_norm = sync_scrub_norm,
    expr_idx = sync_expr_idx, look_idx = sync_look_idx, look_strength = sync_look_strength, hide_idle_props = sync_hide_idle_props,
    yaw_deg = sync_yaw_deg, offset_x = sync_offset_x, offset_z = sync_offset_z,
    dof_override = ds.override, dof_enabled = ds.enabled, dof_focus = ds.focus, dof_focal = ds.focal, dof_aperture = ds.aperture, dof_bokeh = ds.bokeh,
    time_idx = ds.time_idx, weather_idx = ds.weather_idx, env_applied = ds.env_applied,
    anatomical_limits = gizmo.anatomical_limits, root_off = gizmo.root_off, bones = gizmo.bones, ik_targets = gizmo.ik_targets,
    cloth = wind_mod.CL, lights = lights.export_state(),
  }, cam_pose, pp)
end

local function apply_all_scene(tbl, sc)
  if not world_ready then return false, T("st.wait") end
  if sc.pose_bones and not photo_api_avail.poses and
    (tbl.clip_path or (type(tbl.pose) == "table" and tbl.pose.pose_active)) then
    return false, T("st.no_pose")
  end
  if sc.cam_dof and type(tbl.camera) == "table" then
    local c = tbl.camera
    if server_enabled() then
      if type(c.freecam_speed) == "number" then freecam_speed = round1(clamp(c.freecam_speed, 1, 200)); panel:set_value(W.speed_sl, freecam_speed) end
      if type(c.fov_deg) == "number" then fov_deg = math.floor(clamp(c.fov_deg, 30, 140) + 0.5); panel:set_value(W.fov_sl, fov_deg) end
      if type(c.fov_active) == "boolean" then fov_active = c.fov_active end
      if type(c.roll_deg) == "number" then roll_deg = round1(clamp(c.roll_deg, -180, 180)); panel:set_value(W.roll_sl, roll_deg) end
      local ok, why = game.camera.set_free_cam_speed(freecam_speed)
      if not ok then return false, why end
      ok, why = game.camera.set_roll(roll_deg)
      if not ok then return false, why end
      ok, why = game.camera.set_fov(fov_active and fov_deg or nil)
      if not ok then return false, why end
    end
    if type(c.world_speed) == "number" or type(c.world_frozen) == "boolean" then
      local ok, why = apply_world_speed_state(c.world_speed ~= nil and c.world_speed or world_speed, c.world_frozen == true, true)
      if not ok then return false, why end
    end
  end
  if sc.cam_pos_env and server_enabled() and type(tbl.camera) == "table" then
    local c = tbl.camera
    if type(c.freecam_active) == "boolean" then
      local active, why = apply_freecam(c.freecam_active, false)
      if not active then return false, why or T("st.need_server") end
      if c.freecam_active and type(c.cam_pos) == "table" and type(c.cam_pos.x) == "number" then
        local ok, err = restore_position(c.cam_pos)
        if not ok then return false, err or T("st.need_server") end
      end
    end
  end
  if server_enabled() and sc.cam_dof and type(tbl.dof) == "table" then
    local ok, why = dof_mod.set_dof(tbl.dof)
    if not ok and why then return false, why end
  end
  if server_enabled() and sc.cam_pos_env and type(tbl.env) == "table" then
    local ok, why = dof_mod.apply_env(tbl.env)
    if not ok and why then return false, why end
  end
  if sc.grid_bars and type(tbl.camera) == "table" then
    local c = tbl.camera
    if type(c.letterbox_enabled) == "boolean" then letterbox_enabled = c.letterbox_enabled; panel:set_value(W.lb_cb, letterbox_enabled) end
    if type(c.letterbox_aspect_idx) == "number" then letterbox_aspect_idx = math.floor(clamp(c.letterbox_aspect_idx, 1, 6)); panel:set_value(W.lb_combo, letterbox_aspect_idx) end
    if type(c.letterbox_bar_pct) == "number" then letterbox_bar_pct = round1(clamp(c.letterbox_bar_pct, 0, 30)); panel:set_value(W.lb_size, letterbox_bar_pct) end
    refresh_ui_state_line()
  end
  if sc.pose_bones then
    local p_src = type(tbl.pose) == "table" and tbl.pose or ((tbl.cat_idx ~= nil or tbl.clip_path ~= nil) and tbl or nil)
    if p_src and photo_api_avail.poses then
      if type(p_src.pack_id) == "string" then select_pack_by_id(p_src.pack_id, p_src.cat_idx, p_src.pose_idx, p_src.clip_path) end
      local st = sync_tbl()
      if catalog.apply_scene_pose_fields(p_src, st, tbl.cat_idx ~= nil, clamp, round1, round2) then scrub_hold_ticks = 18 end
      apply_tbl(st)
      if type(p_src.pose_speed) == "number" then sync_pose_speed = round2(clamp(p_src.pose_speed, 0, 2)) end
      if type(p_src.hide_idle_props) == "boolean" then sync_hide_idle_props = p_src.hide_idle_props end
      sync_pose_widgets_from_state()
      if sync_pose_active and active_clip_path == "" then
        local e = current_pose_entry()
        if e and e.male_clip then active_clip_path = e.male_clip end
      end
      if sync_pose_active and active_clip_path == "" then return false, T("st.no_pose") end
      local ok, why = emit_pose_cmd(sync_pose_active and active_clip_path or nil)
      if not ok then return false, why end
      if sync_pose_active and (sync_scrub_norm > 0.001 or sync_pose_paused) then
        ok, why = push_pose_control(sync_scrub_norm > 0.001)
        if not ok then return false, why end
      end
      for _, apply in ipairs({push_expr, push_look, push_idle_props}) do
        ok, why = apply()
        if ok == false then return false, why end
      end
      if photo_api_avail.transform then
        ok, why = push_transform("all")
        if not ok then return false, why end
      end
    end
    local b_src = type(tbl.bones) == "table" and tbl.bones or (type(tbl.root_off) == "table" and tbl or nil)
    if b_src and photo_api_avail.bones then
      local pp = (world_ready and game.player_position) and game.player_position() or nil
      gizmo.import_scene(b_src, presets.resolve_ik_targets, pp)
    end
    update_sync_labels()
  end
  if sc.wind_lights then
    if type(tbl.cloth) == "table" and cloth_ready then
      local ok, why = wind_mod.import_tbl(tbl.cloth)
      if not ok and why then return false, why end
    end
    if photo_api_avail.lights and type(tbl.lights) == "table" then lights.import_state(tbl.lights) end
  end
  return true
end

presets.setup(bsx, config, {
  catalog = catalog, T = T, toast = toast_msg,
  capture_all = capture_all_scene, apply_all = apply_all_scene,
  is_world_ready = function() return world_ready end, is_server_enabled = server_enabled,
})

-- Unified bsx.draw canvas + grid/letterbox + 3D light handles + 3D ray-plane RGB ring gizmo interaction
local function update_and_draw_canvas()
  local grid_on = presets.is_grid_enabled()
  local active_now = letterbox_enabled or grid_on or gizmo.visible or lights.is_visible()
  if not active_now then
    if draw_was_active then draw_was_active = false; if bsx.draw and bsx.draw.clear then pcall(bsx.draw.clear) end end
    release_capture(); gizmo.clear_mouse(); return
  end
  draw_was_active = true
  if bsx.draw and bsx.draw.clear then bsx.draw.clear() end

  local mouse = (bsx.ui and bsx.ui.mouse) and bsx.ui.mouse() or nil
  local vw = (mouse and mouse.viewport_w and mouse.viewport_w > 0) and mouse.viewport_w or 0
  local vh = (mouse and mouse.viewport_h and mouse.viewport_h > 0) and mouse.viewport_h or 0
  if vw <= 0 or vh <= 0 then
    local sys = (bsx.system and bsx.system.info) and bsx.system.info() or nil
    vw = (sys and sys.viewport_w and sys.viewport_w > 0) and sys.viewport_w or 1920
    vh = (sys and sys.viewport_h and sys.viewport_h > 0) and sys.viewport_h or 1080
  end

  local lb_rects = letterbox_enabled and gmath.compute_letterbox_rects(vw, vh, catalog.aspect_ratios[letterbox_aspect_idx] or 0.0, letterbox_bar_pct) or nil
  if grid_on and bsx.draw then presets.draw_grid(bsx.draw, vw, vh, lb_rects) end
  if lb_rects and bsx.draw and bsx.draw.rect then
    for i = 1, #lb_rects do
      local r = lb_rects[i]
      bsx.draw.rect(r[1], r[2], r[3], r[4], "#000000FF", true)
    end
  end

  local w2s = (world_ready and game.camera and game.camera.world_to_screen) and game.camera.world_to_screen or nil
  local cam_pose = (world_ready and game.camera and game.camera.pose) and game.camera.pose() or nil
  local unproj = (world_ready and game.camera and game.camera.unproject_ray) and game.camera.unproject_ray or nil
  local l_out = lights.step_canvas(mouse, w2s, cam_pose, unproj, bsx.draw, world_ready, gizmo.sensitivity)
  if l_out.released and not gizmo.is_dragging() then
    release_capture()
  end

  if not gizmo.step_canvas(mouse, w2s, cam_pose, unproj, l_out) then
    if not l_out.dragging then release_capture() end
  end
end

update_sync_labels(); gizmo.update_status(); refresh_ui_state_line()

pcall(bsx.on, "language_changed", function()
  catalog.set_translator(T)
  pack_list = catalog.load_pack_manifest(bsx.fs)
  for i, pk in ipairs(pack_list) do pack_labels[i] = pk.name end
  active_entries = catalog.load_pack_entries(bsx.fs, pack_list[active_pack_idx].id)
  presets.set_translator(T)
  lights.set_translator(T)
  gizmo.set_translator(T)
  L = catalog.build_locale_caches(T)
  panel:set_title(T("t.cam"))
  pose_panel:set_title(T("t.cp"))
  world_panel:set_title(T("t.lw"))
  panel:clear(); pose_panel:clear(); world_panel:clear()
  build_ui(true)
  presets.rebuild_ui()
end)

local function clear_pose_state()
  sync_pose_active, sync_pose_paused, sync_pose_speed, sync_scrub_norm = false, false, 1.0, 0.0
  sync_pose_time_sec, sync_pose_duration_sec, pose_ui_tick = 0.0, 0.0, 0
  pose_ui_last_uptime, scrub_hold_ticks, status_poll_tick = nil, 0, 0
  active_entry_idx, active_clip_path, sync_cat_idx, sync_pose_idx = 0, "", 0, 0
  sync_expr_idx, sync_look_idx, sync_look_strength, sync_hide_idle_props = 0, 0, 1.0, false
  sync_yaw_deg, sync_offset_x, sync_offset_z = 0.0, 0.0, 0.0
  last_clip_status, prev_clip_status, last_clip_error = "idle", "idle", ""
  gizmo.reset_scene()
  sync_pose_widgets_from_state()
  update_sync_labels()
end

-- Keep local controls and the next exported scene in sync with native cleanup.
local function clear_session(leaving, local_only)
  local failure
  local function check(ok, why)
    if not ok and not failure then failure = why or T("st.partial") end
  end
  release_capture()
  release_fov = release_fov or fov_active
  if leaving then
    dof_mod.on_world_leave()
    wind_mod.reset(false)
    lights.reset_on_world_leave()
  else
    check(dof_mod.reset())
    check(wind_mod.reset(true))
    lights.reset_all()
    check(release_camera_and_speed())
    if server_enabled() then
      if freecam_active then check(game.camera.set_free_cam(false)) end
      if roll_deg ~= 0.0 then check(game.camera.set_roll(0.0)) end
    end
  end
  if not local_only then check(call_photo("reset", game.photo.reset)) end
  freecam_active, fov_active, roll_deg = false, false, 0.0
  world_speed, world_frozen, world_speed_active = 1.0, false, false
  clear_pose_state()
  bus_rx_suppress = true
  if W.freecam_cb then panel:set_value(W.freecam_cb, false) end
  if W.roll_sl then panel:set_value(W.roll_sl, 0.0) end
  if W.ws_sl then panel:set_value(W.ws_sl, 1.0) end
  if W.wf_cb then panel:set_value(W.wf_cb, false) end
  bus_rx_suppress = false
  if bsx.draw and bsx.draw.clear then bsx.draw.clear() end
  draw_was_active = false
  return not failure, failure
end

reset_studio = function()
  if not world_ready then return set_status(T("st.wait")) end
  local ok, why = clear_session(false)
  letterbox_enabled, fov_deg = false, 65.0
  panel:set_value(W.lb_cb, false)
  if W.fov_sl then panel:set_value(W.fov_sl, fov_deg) end
  presets.set_grid_state({enabled = false})
  refresh_ui_state_line()
  local msg = ok and T("st.reset_all_studio") or tostring(why)
  set_status(msg)
  toast_msg(msg, ok and "info" or "warn")
end

local function reset_state(local_only)
  if title_reset_done and not world_ready then return end
  title_reset_done, world_ready, logged_ready = true, false, false
  wr_poll_tick, poll_tick = 0, 0
  clear_session(true, local_only == true)
  set_status(T("st.wait_full"))
  refresh_ui_state_line()
end

local ready_generation
local function on_world_entered(event)
  local generation = event and event.generation
  if world_ready then
    if not generation or generation == ready_generation then return end
    -- A paused script may receive only the new WORLD_READY. Drop the old
    -- clock and local controls without resetting other owners in this world.
    reset_state(true)
  end
  ready_generation = generation
  world_ready = true
  title_reset_done = false
  wr_poll_tick, pose_ui_last_uptime = 0, nil
  photo_err_logged = {}
  refresh_photo_availability()
  rebind_freecam_hotkey(freecam_hotkey)
  if photo_api_avail.bones then gizmo.rebind_hotkey() end
  load_bookmarks_disk()
  local released, release_error = release_camera_and_speed()
  if server_enabled() then
    if freecam_speed ~= 20.0 then game.camera.set_free_cam_speed(freecam_speed) end
    if roll_deg ~= 0.0 then game.camera.set_roll(roll_deg) end
  end
  if world_speed_active then apply_world_speed_state(world_speed, world_frozen, false, nil) end
  if sync_hide_idle_props then push_idle_props(false) end
  lights.on_world_ready()
  refresh_ui_state_line(); poll_photo_status(); update_sync_labels()
  if not logged_ready then
    logged_ready = true
    set_status(released and ready_message() or tostring(release_error))
    dof_mod.on_world_ready()
    wind_mod.on_world_ready()
    bsx.log(photo_api_avail.poses and "PHOTO_STUDIO_POSE_READY" or "PHOTO_STUDIO_POSE_UNAVAILABLE")
  end
end

bsx.on("world_ready", on_world_entered)
bsx.on("load_request", reset_state)
bsx.on("save_load", reset_state)
bsx.on("title_screen", reset_state)
do
  local ok_ps, ps = pcall(game.player_state)
  if ok_ps and ps and ps.world_ready then on_world_entered() end
end

bsx.on("frame", function()
  if not world_ready then
    pose_ui_last_uptime = nil
    wr_poll_tick = wr_poll_tick + 1
    if wr_poll_tick >= 15 then
      wr_poll_tick = 0
      local ok_ps, ps = pcall(game.player_state)
      if ok_ps and ps and ps.world_ready then on_world_entered() end
    end
    return
  end
  if scrub_hold_ticks > 0 then scrub_hold_ticks = scrub_hold_ticks - 1 end
  if sync_pose_active and not sync_pose_paused and sync_pose_speed > 0.001 and sync_pose_duration_sec > 0.05 and scrub_hold_ticks == 0 then
    local now_u = (os and os.clock and os.clock()) or ((pose_ui_last_uptime or 0.0) + (1.0 / 60.0))
    local u_dt = pose_ui_last_uptime and clamp(now_u - pose_ui_last_uptime, 0.0, 0.05) or (1.0 / 60.0)
    pose_ui_last_uptime = now_u
    sync_pose_time_sec = (sync_pose_time_sec + u_dt * sync_pose_speed) % sync_pose_duration_sec
    pose_ui_tick = pose_ui_tick + 1
    if pose_ui_tick >= 3 then
      pose_ui_tick = 0
      local norm = clamp(sync_pose_time_sec / sync_pose_duration_sec, 0.0, 1.0)
      if math.abs(norm - sync_scrub_norm) > 0.002 then
        sync_scrub_norm = norm
        bus_rx_suppress = true
        pose_panel:set_value(W.pose_scrub_sl, sync_scrub_norm)
        bus_rx_suppress = false
      end
      update_sync_labels()
    end
  else
    pose_ui_last_uptime = nil
  end
  if not gizmo.is_dragging() then
    status_poll_tick = status_poll_tick + 1
    if status_poll_tick >= 12 then status_poll_tick = 0; poll_photo_status() end
  end
  gizmo.tick_bones_poll()
  update_and_draw_canvas()
  poll_tick = poll_tick + 1
  if poll_tick >= 15 then
    poll_tick = 0
    local pose = game.camera.pose()
    local pos = game.player_position()
    if pose and W.pose then
      panel:set_text(W.pose, clamp_text(T("st.cam", {
        x = string.format("%.1f", pose.x), y = string.format("%.1f", pose.y),
        z = string.format("%.1f", pose.z), fov = string.format("%.0f", pose.fov),
        pl = pos and string.format("(%.1f,%.1f,%.1f)", pos.x, pos.y, pos.z) or "--",
      })))
    end
    refresh_ui_state_line()
  end
end)

function on_unload()
  -- BSX owns native cleanup. Mutators are unavailable once shutdown starts.
  release_capture()
  if bsx.draw and bsx.draw.clear then pcall(bsx.draw.clear) end
end
