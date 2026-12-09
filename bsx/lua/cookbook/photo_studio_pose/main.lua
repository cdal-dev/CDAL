-- Photo Studio Pose (Lua API 9)
-- Four consolidated panels: General & Camera, Character & Pose, Lights & World,
-- and Presets (full-scene export/import and Quick Slots).

local catalog = require("pose_catalog")
local gmath = require("gizmo_math")
local lights = require("studio_lights")
local presets = require("studio_presets")
local T = bsx.i18n.load()
presets.set_translator(T)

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
local gizmo_hotkey = config.string("PhotoStudio", "GizmoHotkey", "f6")
local freecam_speed = clamp(config.float("PhotoStudio", "FreeCamSpeed", 20.0), 1.0, 200.0)
local fov_deg = clamp(config.float("PhotoStudio", "FovDeg", 65.0), 30.0, 140.0)
local roll_deg = clamp(config.float("PhotoStudio", "RollDeg", 0.0), -180.0, 180.0)
local world_speed = clamp(config.float("PhotoStudio", "WorldSpeed", 1.0), 0.0, 3.0)
local world_frozen = (world_speed < 0.005)
local world_speed_active = world_frozen or (math.abs(world_speed - 1.0) >= 0.01)
local lua_world_speed_pushed = false
local gizmo_sensitivity = clamp(config.float("PhotoStudio", "GizmoSensitivity", 0.75), 0.10, 2.00)
local dof_mod, wind_mod
local letterbox_enabled = config.bool("PhotoStudio", "LetterboxEnabled", false)
local letterbox_aspect_idx = math.floor(clamp(config.int("PhotoStudio", "LetterboxAspect", 1), 1, 6))
local letterbox_bar_pct = clamp(config.float("PhotoStudio", "LetterboxBarPct", 12.0), 0.0, 30.0)

-- Live Photo Studio state (backed directly by native game.photo.* API)
local sync_cat_idx, sync_pose_idx, sync_expr_idx, sync_look_idx = 0, 0, 0, 0
local sync_look_strength, sync_yaw_deg, sync_offset_x, sync_offset_z = 1.0, 0.0, 0.0, 0.0
local photo_api_avail = {}
local photo_api_ready, sync_pose_active, sync_pose_paused = false, false, false
local world_speed_ready, cloth_ready = false, false
local sync_pose_stop_seq, sync_pose_cmd_seq, sync_pose_speed, sync_scrub_norm, sync_scrub_seq = 0, 0, 1.0, 0.0, 0
local sync_hide_idle_props = false
local sync_pose_time_sec, sync_pose_duration_sec = 0.0, 0.0
local last_clip_status, prev_clip_status, last_clip_error = "idle", "idle", ""

-- 19-bone Gizmo state
local gizmo_visible, gizmo_drag_enabled, gizmo_selected_idx, gizmo_axis_lock = false, true, 5, 1
local gizmo_root_off = { 0.0, 0.0, 0.0 }
local gizmo_bones = {}
for i = 1, 19 do gizmo_bones[i] = { 0.0, 0.0, 0.0 } end
local bone_world_resolved, bone_world_pos, bone_world_seq = 0, {}, 0
local bone_sel_axes = { { 1, 0, 0 }, { 0, 1, 0 }, { 0, 0, 1 } }
local gizmo_control_mode, anatomical_limits, ik_cmd_seq = 1, true, 0
local ik_targets = {
  [0] = { active = false, pos = { 0, 0, 0 } }, [1] = { active = false, pos = { 0, 0, 0 } },
  [2] = { active = false, pos = { 0, 0, 0 } }, [3] = { active = false, pos = { 0, 0, 0 } },
  [4] = { active = false, pos = { 0, 0, 0 } },
}
local pack_list = catalog.load_pack_manifest(bsx.fs)
local pack_labels = {}
for i = 1, #pack_list do pack_labels[i] = pack_list[i].name end
local active_pack_idx = 1
local active_entries = catalog.load_pack_entries(bsx.fs, pack_list[1].id)
local active_entry_idx = 0
local active_clip_path = ""

local freecam_active, fov_active, world_ready, logged_ready, title_reset_done = false, false, false, false, true
local bus_rx_suppress, gizmo_ui_suppress = false, false
local pending_yaw_tp, yaw_tp_cooldown, yaw_tp_warned, status_poll_tick, bones_poll_tick, scrub_hold_ticks, draw_was_active = false, 0, false, 0, 0, 0, false
local pose_ui_last_uptime, pose_ui_tick = nil, 0
local prev_mouse_left, drag_axis, hover_axis, hover_bone = false, 0, 0, 0
local drag_state, input_captured = nil, false

local bm_idx = 1
local bookmarks = { {}, {}, {} }

local panel = bsx.ui.panel(T("t.cam"))
local pose_panel = bsx.ui.panel(T("t.cp"))
local gizmo_panel = pose_panel
local world_panel = bsx.ui.panel(T("t.lw"))

local W = {}
local last_pose_cmd_wire = "P:0:IDLE"
local L = catalog.build_locale_caches(T)
local freecam_hotkey_handle, gizmo_hotkey_handle = nil, nil

local function release_capture()
  if input_captured then
    input_captured = false
    if game.input and game.input.set_capture then pcall(game.input.set_capture, nil) end
  end
  drag_axis, drag_state = 0, nil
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

local function format_pose_state_badge()
  if sync_pose_paused then return T("po.pau") end
  if last_clip_status == "failed" or last_clip_status == "loading" or last_clip_status == "playing" or last_clip_status == "stopped" then
    return string.upper(last_clip_status)
  end
  return sync_pose_active and T("po.act") or T("po.off")
end

local function update_sync_labels()
  if not W.sync_status then return end
  local entry = current_pose_entry()
  local pk = pack_list[active_pack_idx]
  local cat_name = (not entry) and T("po.off") or ((pk and pk.id ~= "curated") and (entry.category or pk.name) or (L.cats[sync_cat_idx + 1] or "?"))
  local emo_name = catalog.emotions[sync_expr_idx + 1] or "normal"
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
  }) .. string.format(" [s%d]", sync_scrub_seq)))
  if wind_mod then wind_mod.update_status() end
end

local function update_gizmo_status()
  if not W.gizmo_status then return end
  local dstr = drag_axis > 0 and T("gz.drag") or ((hover_axis > 0 or hover_bone > 0) and T("gz.hov") or T("gz.idle"))
  gizmo_panel:set_text(W.gizmo_status, clamp_text(T("st.giz_fmt", {
    n = bone_world_resolved, b = L.bones[gizmo_selected_idx] or T("bone.4"), st = dstr,
  })))
end

local function sync_tbl()
  local entry = current_pose_entry()
  return {
    cat_idx = sync_cat_idx, pose_idx = sync_pose_idx, clip_path = entry and entry.male_clip or "",
    expr_idx = sync_expr_idx, look_idx = sync_look_idx, look_strength = round2(sync_look_strength),
    yaw_deg = round1(sync_yaw_deg), offset_x = round2(sync_offset_x), offset_z = round2(sync_offset_z),
    pose_active = sync_pose_active, pose_paused = sync_pose_paused, pose_stop_seq = sync_pose_stop_seq,
    pose_cmd_seq = sync_pose_cmd_seq,
    pose_speed = round2(sync_pose_speed), scrub_norm = clamp(sync_scrub_norm, 0.0, 1.0), scrub_seq = sync_scrub_seq,
    hide_idle_props = sync_hide_idle_props,
  }
end

local function apply_tbl(st)
  sync_cat_idx, sync_pose_idx, sync_expr_idx, sync_look_idx = st.cat_idx, st.pose_idx, st.expr_idx, st.look_idx
  sync_look_strength, sync_yaw_deg, sync_offset_x, sync_offset_z = st.look_strength, st.yaw_deg, st.offset_x, st.offset_z
  sync_pose_active, sync_pose_paused, sync_pose_stop_seq = st.pose_active, st.pose_paused, st.pose_stop_seq
  sync_scrub_norm, sync_scrub_seq = st.scrub_norm, st.scrub_seq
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
  if not (world_ready and photo_api_avail.poses and game.photo and game.photo.play_pose) then return end
  if type(clip_path) ~= "string" or clip_path == "" then return end
  local ok, why = call_photo("play_pose", game.photo.play_pose, clip_path, { speed = sync_pose_speed, paused = sync_pose_paused })
  if not ok then
    last_clip_status, last_clip_error = "failed", tostring(why or "failed")
    update_sync_labels()
  end
end

local function push_pose_stop()
  if not (world_ready and photo_api_avail.poses and game.photo and game.photo.stop_pose) then return end
  call_photo("stop_pose", game.photo.stop_pose)
end

local function push_pose_control(send_scrub)
  if not (world_ready and photo_api_avail.poses and game.photo and game.photo.set_pose_control) then return end
  call_photo("set_pose_control", game.photo.set_pose_control, {
    paused = sync_pose_paused,
    speed = sync_pose_speed,
    scrub = send_scrub and sync_scrub_norm or nil,
  })
end

local function push_expr()
  if not (world_ready and photo_api_avail.expressions and game.photo and game.photo.set_expression) then return end
  call_photo("set_expression", game.photo.set_expression, sync_expr_idx)
end

local function push_look()
  if not (world_ready and photo_api_avail.look_at and game.photo and game.photo.set_look_at) then return end
  call_photo("set_look_at", game.photo.set_look_at, sync_look_idx, sync_look_strength)
end

local function push_idle_props(clear_now)
  if not (world_ready and photo_api_avail.idle_props and game.photo and game.photo.set_idle_props) then return end
  call_photo("set_idle_props", game.photo.set_idle_props, { hide = sync_hide_idle_props == true, clear_now = clear_now == true })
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
  call_photo("set_character_transform", game.photo.set_character_transform, opts)
end

local function push_gizmo_single(slot_1based)
  if not (world_ready and photo_api_avail.bones and game.photo and game.photo.set_bone_gizmo) then return end
  local opts = {
    visible = gizmo_visible == true,
    selected_bone = gizmo_selected_idx,
    anatomical_limits = anatomical_limits == true,
    root_x = gizmo_root_off[1],
    root_y = gizmo_root_off[2],
    root_z = gizmo_root_off[3],
  }
  if type(slot_1based) == "number" and slot_1based >= 1 and slot_1based <= 19 then
    local b = gizmo_bones[slot_1based] or { 0.0, 0.0, 0.0 }
    opts.bone = slot_1based
    opts.pitch = b[1]
    opts.yaw = b[2]
    opts.roll = b[3]
  end
  call_photo("set_bone_gizmo", game.photo.set_bone_gizmo, opts)
end

local function push_gizmo_full()
  if not (world_ready and photo_api_avail.bones and game.photo and game.photo.set_bone_gizmo) then return end
  call_photo("set_bone_gizmo", game.photo.set_bone_gizmo, {
    visible = gizmo_visible == true,
    selected_bone = gizmo_selected_idx,
    anatomical_limits = anatomical_limits == true,
    bones = gizmo_bones,
    root_x = gizmo_root_off[1],
    root_y = gizmo_root_off[2],
    root_z = gizmo_root_off[3],
  })
end

local function emit_pose_cmd(clip_path_or_nil)
  sync_pose_cmd_seq = sync_pose_cmd_seq + 1
  local wire
  if type(clip_path_or_nil) == "string" and clip_path_or_nil ~= "" then
    local prefix = "character/motion/1_pc/1_phm/"
    local rel = (string.sub(clip_path_or_nil, 1, #prefix) == prefix)
      and string.sub(clip_path_or_nil, #prefix + 1) or clip_path_or_nil
    wire = "P:" .. tostring(sync_pose_cmd_seq) .. ":" .. rel
    push_pose_play(clip_path_or_nil)
  else
    wire = "P:" .. tostring(sync_pose_cmd_seq) .. ":STOP"
    push_pose_stop()
  end
  if #wire <= 127 then
    last_pose_cmd_wire = wire
    if W.pose_cmd then pose_panel:set_text(W.pose_cmd, wire) end
  end
end

local function emit_ik_set(chain, pos)
  ik_targets[chain] = { active = true, pos = { pos[1], pos[2], pos[3] } }
  ik_cmd_seq = ik_cmd_seq + 1
  local wire = string.format("IK:SET:%d:%.3f,%.3f,%.3f [i%d]", chain, pos[1], pos[2], pos[3], ik_cmd_seq)
  if W.ik_status then gizmo_panel:set_text(W.ik_status, clamp_text(wire)) end
  if world_ready and photo_api_avail.bones and game.photo and game.photo.set_ik_target then
    call_photo("set_ik_target", game.photo.set_ik_target, chain + 1, pos[1], pos[2], pos[3])
  end
  update_gizmo_status()
end

local function emit_ik_clear(chain)
  local wire
  if chain == nil then
    for c = 0, 4 do ik_targets[c] = { active = false, pos = { 0, 0, 0 } } end
    ik_cmd_seq = ik_cmd_seq + 1
    wire = string.format("IK:CLR:ALL [i%d]", ik_cmd_seq)
  else
    ik_targets[chain] = { active = false, pos = { 0, 0, 0 } }
    ik_cmd_seq = ik_cmd_seq + 1
    wire = string.format("IK:CLR:%d [i%d]", chain, ik_cmd_seq)
  end
  if W.ik_status then gizmo_panel:set_text(W.ik_status, wire) end
  if world_ready and photo_api_avail.bones and game.photo and game.photo.clear_ik then
    call_photo("clear_ik", game.photo.clear_ik, chain ~= nil and (chain + 1) or nil)
  end
  update_gizmo_status()
end

local function sync_gizmo_sliders_from_bone()
  gizmo_ui_suppress = true
  local b = gizmo_bones[gizmo_selected_idx] or { 0.0, 0.0, 0.0 }
  gizmo_panel:set_value(W.gizmo_bone, gizmo_selected_idx)
  gizmo_panel:set_value(W.gizmo_p, b[1])
  gizmo_panel:set_value(W.gizmo_y, b[2])
  gizmo_panel:set_value(W.gizmo_r, b[3])
  gizmo_panel:set_value(W.gizmo_rx, gizmo_root_off[1])
  gizmo_panel:set_value(W.gizmo_ry, gizmo_root_off[2])
  gizmo_panel:set_value(W.gizmo_rz, gizmo_root_off[3])
  gizmo_ui_suppress = false
  update_gizmo_status()
end

local function sync_pose_widgets_from_state()
  bus_rx_suppress = true
  local pk = pack_list[active_pack_idx]
  if not sync_pose_active and active_entry_idx == 0 then
    pose_panel:set_value(W.pose_lb, 0)
  elseif active_entry_idx > 0 then
    pose_panel:set_value(W.pose_lb, active_entry_idx)
  elseif pk and pk.id == "curated" then
    local built = catalog.build_listbox_items(active_entries, sync_cat_idx, sync_pose_idx)
    pose_panel:set_value(W.pose_lb, built.selected_idx)
  end
  pose_panel:set_value(W.expr_combo, sync_expr_idx + 1)
  pose_panel:set_value(W.look_combo, sync_look_idx + 1)
  pose_panel:set_value(W.look_str_sl, math.floor(clamp(sync_look_strength, 0.0, 1.0) * 100.0 + 0.5))
  pose_panel:set_value(W.yaw_sl, sync_yaw_deg)
  pose_panel:set_value(W.freeze_pose_cb, sync_pose_paused)
  pose_panel:set_value(W.pose_spd_sl, sync_pose_speed)
  pose_panel:set_value(W.pose_scrub_sl, sync_scrub_norm)
  pose_panel:set_value(W.hide_props_cb, sync_hide_idle_props)
  bus_rx_suppress = false
end

local function poll_photo_status()
  if not (world_ready and photo_api_ready and game.photo and game.photo.status) then return end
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
  if last_clip_status == "failed" and prev_clip_status ~= "failed" then
    toast_msg(T("st.clip_f", { err = last_clip_error ~= "" and last_clip_error or ".paa" }), "warn")
  end
  prev_clip_status = last_clip_status
  if changed then update_sync_labels() end
end

local function poll_photo_bones()
  if not (gizmo_visible and world_ready and photo_api_avail.bones and game.photo and game.photo.bones) then return end
  local ok, bs = pcall(game.photo.bones)
  if not ok or type(bs) ~= "table" then return end
  local ns = math.max(0, math.floor(tonumber(bs.seq) or 0))
  if ns == bone_world_seq and bone_world_resolved > 0 then return end
  local rc = math.floor(tonumber(bs.resolved_count) or 0)
  if rc < 0 then rc = 0 elseif rc > 19 then rc = 19 end
  if type(bs.positions) == "table" then
    for i = 1, 19 do
      local p = bs.positions[i]
      if type(p) == "table" and type(p.x) == "number" then
        bone_world_pos[i] = { p.x, p.y, p.z }
      end
    end
  end
  local function assign_axis(dst_idx, v)
    if type(v) == "table" and type(v.x) == "number" then
      bone_sel_axes[dst_idx] = gmath.norm({ v.x, v.y, v.z }, bone_sel_axes[dst_idx])
    end
  end
  assign_axis(1, bs.sel_x)
  assign_axis(2, bs.sel_y)
  assign_axis(3, bs.sel_z)
  local rc_changed = (rc ~= bone_world_resolved)
  bone_world_seq = ns
  bone_world_resolved = rc
  if rc_changed then update_gizmo_status() end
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
  freecam_active = on == true
  if W.freecam_cb then panel:set_value(W.freecam_cb, freecam_active) end
  if not world_ready then
    set_status(T(freecam_active and "st.fc_stg" or "st.fc_off"))
    return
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
end

local function rebind_freecam_hotkey(key)
  if freecam_hotkey_handle then bsx.off(freecam_hotkey_handle); freecam_hotkey_handle = nil end
  if type(key) ~= "string" or key == "" then return end
  local ok, res = pcall(bsx.hotkey, key, function() apply_freecam(not freecam_active, true) end)
  if ok and res then freecam_hotkey_handle = res end
end

local function toggle_gizmo_visibility(on, via_hotkey)
  gizmo_visible = on == true
  if W.gizmo_show_cb then gizmo_panel:set_value(W.gizmo_show_cb, gizmo_visible) end
  if not gizmo_visible then release_capture() end
  push_gizmo_single(nil)
  update_gizmo_status()
  if via_hotkey then toast_msg(T("cb.gshow") .. ": " .. T(gizmo_visible and "state.on" or "state.off"), "info") end
end

local function rebind_gizmo_hotkey(key)
  if gizmo_hotkey_handle then bsx.off(gizmo_hotkey_handle); gizmo_hotkey_handle = nil end
  if type(key) ~= "string" or key == "" then return end
  local ok, res = pcall(bsx.hotkey, key, function() toggle_gizmo_visibility(not gizmo_visible, true) end)
  if ok and res then gizmo_hotkey_handle = res end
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
  world_speed = (spd == nil) and 1.0 or round2(clamp(spd, 0.0, 3.0))
  world_frozen = (frozen == true) or (world_speed < 0.005)
  world_speed_active = world_frozen or (math.abs(world_speed - 1.0) >= 0.01)
  bus_rx_suppress = true
  if W.ws_sl then panel:set_value(W.ws_sl, world_speed) end
  if W.wf_cb then panel:set_value(W.wf_cb, world_frozen) end
  bus_rx_suppress = false
  if not world_ready then
    set_status(T("st.wait"))
    return
  end
  if world_speed_ready and game.photo and game.photo.set_world_speed then
    if lua_world_speed_pushed then
      pcall(game.world.set_game_speed, nil)
      lua_world_speed_pushed = false
    end
    local ok, why = call_photo("set_world_speed", game.photo.set_world_speed, { active = world_speed_active, speed = world_speed, frozen = world_frozen })
    set_status(ok and T("st.ws_br", { val = label or (world_frozen and T("st.ws_froz") or string.format("%.2fx", world_speed)) })
      or T("st.spd_f", { why = tostring(why) }))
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
  end
end

local function apply_yaw_to_world()
  if not world_ready then pending_yaw_tp = false; return end
  if photo_api_avail.transform then
    pending_yaw_tp = false
    push_transform("yaw")
    return
  end
  local pos = game.player_position()
  if pos then
    local ok, why = game.world.teleport(pos.x, pos.y, pos.z, sync_yaw_deg)
    if ok then yaw_tp_warned = false
    elseif not yaw_tp_warned then yaw_tp_warned = true; set_status(T("st.yaw_f", { why = tostring(why) })) end
  end
end

local function nudge_player_transform(dx, dz, apply_tp)
  sync_offset_x = round2(clamp(sync_offset_x + dx, -4.0, 4.0))
  sync_offset_z = round2(clamp(sync_offset_z + dz, -4.0, 4.0))
  if world_ready and photo_api_avail.transform then
    push_transform("xz")
    set_status(T("st.pl_tf", { y = string.format("%.1f", sync_yaw_deg), x = string.format("%.2f", sync_offset_x), z = string.format("%.2f", sync_offset_z) }))
  elseif apply_tp and world_ready then
    local pos, pwhy = game.player_position()
    if pos then
      local ok, why = game.world.teleport(pos.x + dx, pos.y, pos.z + dz, sync_yaw_deg)
      set_status(ok and T("st.pl_tf", { y = string.format("%.1f", sync_yaw_deg), x = string.format("%.2f", dx), z = string.format("%.2f", dz) }) or T("st.tp_fail", { why = tostring(why) }))
    else
      set_status(T("st.pl_un", { why = tostring(pwhy) }))
    end
  end
  update_sync_labels()
end

dof_mod = presets.create_dof_env({
  game = game, catalog = catalog, config = config, toast = toast_msg,
  is_world_ready = function() return world_ready end,
})

local function build_cam_tab(is_rebuild)
  W.status = panel:text(world_ready and T("st.ready", { key = tostring(freecam_hotkey) }) or T("st.wait_full"))
  W.pose = panel:text(T("st.cam_init"))
  W.ui_state = panel:text(T("st.ui_init"))

  -- Tab 1: General & Camera
  panel:section(T("sec.cam_ws"), true)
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
    if not freecam_active then apply_freecam(true, false) end
    local ok, why = game.camera.set_free_cam_pos(b.x, b.y, b.z)
    if not ok then return set_status(T("st.shot_lf", { why = tostring(why) })) end
    fov_active, fov_deg, roll_deg = true, clamp(b.fov or 65.0, 30.0, 140.0), clamp(b.roll or 0.0, -180.0, 180.0)
    panel:set_value(W.fov_sl, fov_deg); panel:set_value(W.roll_sl, roll_deg)
    game.camera.set_fov(fov_deg); game.camera.set_roll(roll_deg)
    dof_mod.set_dof({ override = b.dof_ov == true, enabled = b.dof_en == true, focus = b.dof_focus, focal = b.dof_focal, aperture = b.dof_aperture, bokeh = b.dof_bokeh })
    set_status(T("st.shot_ld", { slot = bm_idx })); toast_msg(T("toast.shot_ld", { slot = bm_idx }), "info")
  end)
  panel:same_line()
  panel:button(T("btn.save_ini"), function()
    if not (config.set and config.save) then return set_status(T("st.cfg_un")) end
    local cfg = {
      FreeCamHotkey = freecam_hotkey, GizmoHotkey = gizmo_hotkey, FreeCamSpeed = freecam_speed,
      FovDeg = fov_deg, RollDeg = roll_deg, WorldSpeed = world_speed, GizmoSensitivity = gizmo_sensitivity,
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
  W.sync_status = pose_panel:text(T("st.br_init"))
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
    sync_scrub_norm = clamp(val, 0.0, 1.0); sync_scrub_seq = sync_scrub_seq + 1
    scrub_hold_ticks = 18; pose_ui_tick = 0
    if sync_pose_duration_sec > 0.01 then sync_pose_time_sec = sync_scrub_norm * sync_pose_duration_sec end
    push_pose_control(true); update_sync_labels()
  end)
  local function step_frame(dir)
    local step = (sync_pose_duration_sec > 0.05) and (1.0 / (60.0 * sync_pose_duration_sec)) or (1.0 / 60.0)
    sync_scrub_norm = clamp(sync_scrub_norm + dir * step, 0.0, 1.0); sync_pose_paused = true; sync_scrub_seq = sync_scrub_seq + 1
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
    sync_pose_stop_seq = sync_pose_stop_seq + 1
    bus_rx_suppress = true
    pose_panel:set_value(W.pose_lb, 0)
    pose_panel:set_value(W.freeze_pose_cb, false)
    pose_panel:set_value(W.pose_scrub_sl, 0.0)
    bus_rx_suppress = false
    emit_pose_cmd(nil); update_sync_labels(); set_status(T("st.p_stop"))
  end)
  W.hide_props_cb = pose_panel:checkbox(T("cb.hide_pr"), sync_hide_idle_props, function(on)
    if bus_rx_suppress then return end
    sync_hide_idle_props = (on == true); push_idle_props(false); update_sync_labels()
  end)
  pose_panel:same_line()
  pose_panel:button(T("btn.clr_pr"), function()
    push_idle_props(true); set_status(T("st.pr_clr"))
  end)
  pose_panel:same_line()
  pose_panel:button(T("btn.rst_p"), function()
    sync_cat_idx, sync_pose_idx, sync_expr_idx, sync_look_idx, sync_look_strength = 0, 0, 0, 0, 1.0
    sync_yaw_deg, sync_offset_x, sync_offset_z, sync_pose_active, sync_pose_paused = 0.0, 0.0, 0.0, false, false
    sync_pose_speed, sync_scrub_norm, sync_pose_stop_seq = 1.0, 0.0, sync_pose_stop_seq + 1
    active_entry_idx, active_clip_path = 0, ""
    sync_pose_time_sec, sync_pose_duration_sec, pose_ui_tick = 0.0, 0.0, 0
    gizmo_root_off = { 0.0, 0.0, 0.0 }
    for i = 1, 19 do gizmo_bones[i] = { 0.0, 0.0, 0.0 } end
    sync_pose_widgets_from_state(); sync_gizmo_sliders_from_bone(); pending_yaw_tp = false
    emit_pose_cmd(nil); push_pose_control(false); push_expr(); push_look(); emit_ik_clear(nil)
    if world_ready and photo_api_avail.bones and game.photo and game.photo.clear_bones then
      call_photo("clear_bones", game.photo.clear_bones)
    end
    push_gizmo_single(nil)
    if photo_api_avail.transform then push_transform("reset") else apply_yaw_to_world() end
    update_sync_labels(); set_status(T("st.p_rst"))
  end)
  W.offset_info = pose_panel:text(T("st.off_fmt", { t = "0.00", d = "0.00", y = "0.0", x = "0.00", z = "0.00" }))
  W.pose_cmd = pose_panel:text(last_pose_cmd_wire)
  pose_panel:end_section()

  pose_panel:section(T("sec.expr_pos"), false)
  W.expr_combo = pose_panel:combo(T("c.expr"), catalog.emotions, sync_expr_idx + 1, function(idx)
    if bus_rx_suppress then return end
    sync_expr_idx = idx - 1; push_expr(); update_sync_labels()
  end)
  W.look_combo = pose_panel:combo(T("c.look"), L.looks, sync_look_idx + 1, function(idx)
    if bus_rx_suppress then return end
    sync_look_idx = idx - 1; push_look(); update_sync_labels()
  end)
  W.look_str_sl = pose_panel:slider(T("sl.lstr"), 0.0, 100.0, math.floor(sync_look_strength * 100.0 + 0.5), function(val)
    if bus_rx_suppress then return end
    sync_look_strength = round2(clamp(val / 100.0, 0.0, 1.0)); push_look(); update_sync_labels()
  end)
  W.yaw_sl = pose_panel:slider(T("sl.cyaw"), -180.0, 180.0, sync_yaw_deg, function(val)
    if bus_rx_suppress then return end
    sync_yaw_deg = round1(clamp(val, -180.0, 180.0))
    if photo_api_avail.transform then push_transform("yaw") else pending_yaw_tp = true end
    update_sync_labels()
  end)
  pose_panel:button("-X", function() nudge_player_transform(-0.25, 0.0, true) end)
  pose_panel:same_line()
  pose_panel:button("+X", function() nudge_player_transform(0.25, 0.0, true) end)
  pose_panel:same_line()
  pose_panel:button("-Z", function() nudge_player_transform(0.0, -0.25, true) end)
  pose_panel:same_line()
  pose_panel:button("+Z", function() nudge_player_transform(0.0, 0.25, true) end)
  pose_panel:end_section()
end

local function build_gizmo_section()
  gizmo_panel:section(T("sec.giz"), false)
  W.gizmo_status = gizmo_panel:text(T("st.giz_fmt", { n = bone_world_resolved, b = L.bones[gizmo_selected_idx] or T("bone.4"), st = T("gz.idle") }))
  W.gizmo_show_cb = gizmo_panel:checkbox(T("cb.gshow"), gizmo_visible, function(on) toggle_gizmo_visibility(on, false) end)
  gizmo_panel:same_line()
  W.gizmo_drag_cb = gizmo_panel:checkbox(T("cb.gdrag"), gizmo_drag_enabled, function(on)
    gizmo_drag_enabled = (on == true); if not gizmo_drag_enabled then release_capture() end
  end)
  gizmo_panel:same_line()
  W.gizmo_hk = gizmo_panel:hotkey(T("hk"), gizmo_hotkey, function(nk)
    gizmo_hotkey = nk; rebind_gizmo_hotkey(nk); set_status(T("st.g_hk", { key = tostring(nk) }))
  end)
  W.gizmo_mode = gizmo_panel:combo(T("c.cmode"), L.cmodes, gizmo_control_mode, function(idx)
    gizmo_control_mode = idx; release_capture(); update_gizmo_status()
  end)
  W.anat_limits_cb = gizmo_panel:checkbox(T("cb.anat"), anatomical_limits, function(on)
    anatomical_limits = (on == true)
    if anatomical_limits then
      for i = 1, 19 do gizmo_bones[i] = gmath.clamp_pyr_anatomical(i, gizmo_bones[i]) end
      sync_gizmo_sliders_from_bone()
    end
    push_gizmo_full(); update_gizmo_status()
  end)
  W.ik_status = gizmo_panel:text(T("st.ik_off"))
  W.gizmo_sens_sl = gizmo_panel:slider(T("sl.gsens"), 0.10, 2.00, gizmo_sensitivity, function(v)
    gizmo_sensitivity = round2(clamp(v, 0.10, 2.00))
  end)
  W.gizmo_bone = gizmo_panel:combo(T("c.bone"), L.bones, gizmo_selected_idx, function(idx)
    if gizmo_ui_suppress then return end
    gizmo_selected_idx = idx; sync_gizmo_sliders_from_bone(); push_gizmo_single(nil)
  end)
  W.gizmo_axis = gizmo_panel:combo(T("c.ax"), L.axes, gizmo_axis_lock, function(idx) gizmo_axis_lock = idx end)
  local function set_bone_axis(axis_idx, v)
    if gizmo_ui_suppress then return end
    local b = gizmo_bones[gizmo_selected_idx]
    b[axis_idx] = round1(clamp(v, -180.0, 180.0))
    if anatomical_limits then b = gmath.clamp_pyr_anatomical(gizmo_selected_idx, b); gizmo_bones[gizmo_selected_idx] = b end
    push_gizmo_single(gizmo_selected_idx); update_gizmo_status()
  end
  W.gizmo_p = gizmo_panel:slider(T("sl.pit"), -180.0, 180.0, 0.0, function(v) set_bone_axis(1, v) end)
  W.gizmo_y = gizmo_panel:slider(T("sl.yaw"), -180.0, 180.0, 0.0, function(v) set_bone_axis(2, v) end)
  W.gizmo_r = gizmo_panel:slider(T("sl.rol"), -180.0, 180.0, 0.0, function(v) set_bone_axis(3, v) end)
  W.gizmo_rx = gizmo_panel:slider(T("sl.rx"), -1.5, 1.5, gizmo_root_off[1], function(v)
    if gizmo_ui_suppress then return end; gizmo_root_off[1] = round2(clamp(v, -1.5, 1.5)); push_gizmo_single(nil)
  end)
  W.gizmo_ry = gizmo_panel:slider(T("sl.ry"), -1.0, 1.0, gizmo_root_off[2], function(v)
    if gizmo_ui_suppress then return end; gizmo_root_off[2] = round2(clamp(v, -1.0, 1.0)); push_gizmo_single(nil)
  end)
  W.gizmo_rz = gizmo_panel:slider(T("sl.rz"), -1.5, 1.5, gizmo_root_off[3], function(v)
    if gizmo_ui_suppress then return end; gizmo_root_off[3] = round2(clamp(v, -1.5, 1.5)); push_gizmo_single(nil)
  end)
  gizmo_panel:button(T("btn.rst_b"), function()
    gizmo_bones[gizmo_selected_idx] = { 0.0, 0.0, 0.0 }
    if gizmo_selected_idx == 1 then gizmo_root_off = { 0.0, 0.0, 0.0 } end
    local ch = gmath.ik_slot_to_chain[gizmo_selected_idx]
    if ch ~= nil then emit_ik_clear(ch) end
    sync_gizmo_sliders_from_bone(); push_gizmo_single(gizmo_selected_idx)
  end)
  gizmo_panel:same_line()
  gizmo_panel:button(T("btn.mir"), function()
    gmath.mirror_bones(gizmo_bones, gizmo_selected_idx, catalog.lr_pairs)
    sync_gizmo_sliders_from_bone(); push_gizmo_full()
    toast_msg(T("btn.mir"), "info")
  end)
  gizmo_panel:same_line()
  gizmo_panel:button(T("btn.rst_a"), function()
    gizmo_root_off = { 0.0, 0.0, 0.0 }
    for i = 1, 19 do gizmo_bones[i] = { 0.0, 0.0, 0.0 } end
    emit_ik_clear(nil)
    if world_ready and photo_api_avail.bones and game.photo and game.photo.clear_bones then
      call_photo("clear_bones", game.photo.clear_bones)
    end
    push_gizmo_single(nil)
    sync_gizmo_sliders_from_bone(); toast_msg(T("btn.rst_a"), "info")
  end)
  gizmo_panel:same_line()
  gizmo_panel:button(T("btn.clr_ik"), function()
    emit_ik_clear(nil); toast_msg(T("btn.clr_ik"), "info")
  end)
  gizmo_panel:end_section()
end

local function build_world_tab(is_rebuild)
  -- Tab 3: Lights & World
  if is_rebuild then
    lights.set_translator(T); lights.build_ui(world_panel)
    dof_mod.attach_env_section(world_panel)
    wind_mod.build_ui(world_panel)
    sync_gizmo_sliders_from_bone(); update_bookmark_info(); refresh_ui_state_line(); update_sync_labels()
  else
    lights.setup(bsx, game, gmath, { panel = world_panel, T = T, is_world_ready = function() return world_ready end, toast = toast_msg })
    dof_mod.attach_env_section(world_panel)
    wind_mod = presets.setup_wind_panel(world_panel, {
      game = game, catalog = catalog, toast = toast_msg, log = bsx.log,
      is_world_ready = function() return world_ready end, is_suppressed = function() return bus_rx_suppress end,
      get_cloth_ready = function() return cloth_ready end,
    })
  end
end

local function build_ui(is_rebuild)
  W = {}
  build_cam_tab(is_rebuild)
  build_pose_tab()
  build_gizmo_section()
  build_world_tab(is_rebuild)
end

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
    anatomical_limits = anatomical_limits, root_off = gizmo_root_off, bones = gizmo_bones, ik_targets = ik_targets,
    cloth = wind_mod.CL, lights = lights.export_state(),
  }, cam_pose, pp)
end

local function apply_all_scene(tbl, sc)
  if sc.cam_dof and type(tbl.camera) == "table" then
    local c = tbl.camera
    if type(c.freecam_speed) == "number" then freecam_speed = round1(clamp(c.freecam_speed, 1, 200)); panel:set_value(W.speed_sl, freecam_speed) end
    if type(c.fov_deg) == "number" then fov_deg = math.floor(clamp(c.fov_deg, 30, 140) + 0.5); panel:set_value(W.fov_sl, fov_deg) end
    if type(c.fov_active) == "boolean" then fov_active = c.fov_active end
    if type(c.roll_deg) == "number" then roll_deg = round1(clamp(c.roll_deg, -180, 180)); panel:set_value(W.roll_sl, roll_deg) end
    if world_ready then
      game.camera.set_free_cam_speed(freecam_speed); game.camera.set_roll(roll_deg)
      if fov_active then game.camera.set_fov(fov_deg) else game.camera.set_fov(nil) end
    end
    if type(c.world_speed) == "number" or type(c.world_frozen) == "boolean" then
      apply_world_speed_state(c.world_speed ~= nil and c.world_speed or world_speed, c.world_frozen == true, true)
    end
    if sc.cam_pos_env and world_ready and type(c.freecam_active) == "boolean" then
      apply_freecam(c.freecam_active, false)
      if c.freecam_active and type(c.cam_pos) == "table" and type(c.cam_pos.x) == "number" then
        game.camera.set_free_cam_pos(c.cam_pos.x, c.cam_pos.y, c.cam_pos.z)
      end
    end
  end
  if sc.cam_dof and type(tbl.dof) == "table" then dof_mod.set_dof(tbl.dof) end
  if sc.cam_pos_env and type(tbl.env) == "table" then dof_mod.apply_env(tbl.env) end
  if sc.grid_bars and type(tbl.camera) == "table" then
    local c = tbl.camera
    if type(c.letterbox_enabled) == "boolean" then letterbox_enabled = c.letterbox_enabled; panel:set_value(W.lb_cb, letterbox_enabled) end
    if type(c.letterbox_aspect_idx) == "number" then letterbox_aspect_idx = math.floor(clamp(c.letterbox_aspect_idx, 1, 6)); panel:set_value(W.lb_combo, letterbox_aspect_idx) end
    if type(c.letterbox_bar_pct) == "number" then letterbox_bar_pct = round1(clamp(c.letterbox_bar_pct, 0, 30)); panel:set_value(W.lb_size, letterbox_bar_pct) end
    refresh_ui_state_line()
  end
  if sc.pose_bones then
    local p_src = type(tbl.pose) == "table" and tbl.pose or ((tbl.cat_idx ~= nil or tbl.clip_path ~= nil) and tbl or nil)
    if p_src then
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
      emit_pose_cmd((sync_pose_active and active_clip_path ~= "") and active_clip_path or nil)
      if sync_pose_active and (sync_scrub_norm > 0.001 or sync_pose_paused) then
        push_pose_control(sync_scrub_norm > 0.001)
      end
      push_expr(); push_look(); push_idle_props(false)
      if photo_api_avail.transform then push_transform("all") else apply_yaw_to_world() end
    end
    local b_src = type(tbl.bones) == "table" and tbl.bones or (type(tbl.root_off) == "table" and tbl or nil)
    if b_src then
      if type(b_src.anatomical_limits) == "boolean" then
        anatomical_limits = b_src.anatomical_limits; gizmo_panel:set_value(W.anat_limits_cb, anatomical_limits)
      end
      catalog.apply_custom_bones({ root_off = b_src.root_off, bones = b_src.pyr or b_src.bones }, gizmo_root_off, gizmo_bones, clamp, round1, round2)
      local pp = (world_ready and game.player_position) and game.player_position() or nil
      ik_targets = presets.resolve_ik_targets(b_src, pp)
      local n_ik = 0
      if world_ready and photo_api_avail.bones and game.photo and game.photo.clear_ik then
        call_photo("clear_ik", game.photo.clear_ik, nil)
      end
      for c = 0, 4 do
        if ik_targets[c] and ik_targets[c].active then
          n_ik = n_ik + 1
          if world_ready and photo_api_avail.bones and game.photo and game.photo.set_ik_target then
            local p = ik_targets[c].pos
            call_photo("set_ik_target", game.photo.set_ik_target, c + 1, p[1], p[2], p[3])
          end
        end
      end
      if W.ik_status then
        gizmo_panel:set_text(W.ik_status, n_ik > 0 and T("st.ik_pin", { n = n_ik }) or T("st.ik_off"))
      end
      sync_gizmo_sliders_from_bone()
      push_gizmo_full()
    end
    update_sync_labels()
  end
  if sc.wind_lights then
    if type(tbl.cloth) == "table" then wind_mod.import_tbl(tbl.cloth) end
    if type(tbl.lights) == "table" then lights.import_state(tbl.lights) end
  end
end

presets.setup(bsx, config, {
  catalog = catalog, T = T, toast = toast_msg,
  capture_all = capture_all_scene, apply_all = apply_all_scene,
})

-- Unified bsx.draw canvas + grid/letterbox + 3D light handles + 3D ray-plane RGB ring gizmo interaction
local function update_and_draw_canvas()
  local grid_on = presets.is_grid_enabled()
  local active_now = letterbox_enabled or grid_on or gizmo_visible or lights.is_visible()
  if not active_now then
    if draw_was_active then draw_was_active = false; if bsx.draw and bsx.draw.clear then pcall(bsx.draw.clear) end end
    release_capture(); prev_mouse_left = false; return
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
  local l_out = lights.step_canvas(mouse, w2s, cam_pose, unproj, bsx.draw, world_ready, gizmo_sensitivity)
  if l_out.started then
    if game.input and game.input.set_capture and pcall(game.input.set_capture, { mouse = true, camera = true }) then input_captured = true end
  elseif l_out.released and drag_axis == 0 then
    release_capture()
  end

  if not gizmo_visible then
    if not l_out.dragging then release_capture() end
    prev_mouse_left = false; return
  end

  local out = gmath.step_gizmo_canvas({
    mouse = mouse, w2s = w2s, cam_pose = cam_pose, unproj = unproj, draw = bsx.draw,
    world_ready = world_ready, mode = gizmo_control_mode,
    drag_enabled = gizmo_drag_enabled and not (l_out.dragging or l_out.consumed_click),
    sel_idx = gizmo_selected_idx, bone_world_pos = bone_world_pos, sel_axes = bone_sel_axes,
    bones = gizmo_bones, root_off = gizmo_root_off, parents = catalog.bone_parents, names = L.bones,
    ik_targets = ik_targets, drag_axis = drag_axis, drag_state = drag_state, hover_axis = hover_axis,
    hover_bone = hover_bone, prev_mleft = prev_mouse_left, sens = gizmo_sensitivity,
    anat_limits = anatomical_limits, axis_lock = gizmo_axis_lock, seg_dist_fn = catalog.point_to_seg_dist,
  })
  drag_axis, drag_state, hover_axis, hover_bone, prev_mouse_left = out.drag_axis, out.drag_state, out.hover_axis, out.hover_bone, out.prev_mleft
  if out.sel_idx ~= gizmo_selected_idx then gizmo_selected_idx = out.sel_idx; sync_gizmo_sliders_from_bone() end
  local act = out.action
  if act then
    if act.kind == "release" then release_capture(); push_gizmo_single(gizmo_selected_idx); update_gizmo_status()
    elseif act.kind == "started" then
      if game.input and game.input.set_capture and pcall(game.input.set_capture, { mouse = true, camera = true }) then input_captured = true end
      update_gizmo_status()
    elseif act.kind == "select" then push_gizmo_single(nil); update_gizmo_status()
    elseif act.kind == "ik" then emit_ik_set(act.chain, act.pos)
    elseif act.kind == "root" then gizmo_root_off = act.root; sync_gizmo_sliders_from_bone(); push_gizmo_single(nil)
    elseif act.kind == "pyr" then gizmo_bones[gizmo_selected_idx] = act.pyr; sync_gizmo_sliders_from_bone(); push_gizmo_single(gizmo_selected_idx) end
  elseif out.status_dirty then update_gizmo_status() end
end

refresh_photo_availability()
update_sync_labels(); update_gizmo_status(); refresh_ui_state_line()

pcall(bsx.on, "language_changed", function()
  presets.set_translator(T)
  lights.set_translator(T)
  L = catalog.build_locale_caches(T)
  panel:set_title(T("t.cam"))
  pose_panel:set_title(T("t.cp"))
  world_panel:set_title(T("t.lw"))
  panel:clear(); pose_panel:clear(); world_panel:clear()
  build_ui(true)
  presets.rebuild_ui()
end)

local function reset_state()
  local was_ready = world_ready
  local was_pose_active = sync_pose_active
  local had_wind_ov = wind_mod.has_override()
  world_ready, logged_ready, freecam_active, fov_active, roll_deg = false, false, false, false, 0.0
  world_speed, world_frozen, world_speed_active, lua_world_speed_pushed = 1.0, false, false, false
  pending_yaw_tp, yaw_tp_warned = false, false
  wr_poll_tick, pose_ui_last_uptime = 0, nil
  sync_pose_active, sync_pose_paused, sync_pose_time_sec, sync_pose_duration_sec = false, false, 0.0, 0.0
  active_entry_idx, active_clip_path, sync_scrub_norm = 0, "", 0.0
  if was_pose_active then emit_pose_cmd(nil) end
  release_capture()
  emit_ik_clear(nil)
  if was_ready or had_wind_ov then wind_mod.reset(false) end
  lights.reset_on_world_leave()
  if game.photo and game.photo.reset then pcall(game.photo.reset) end
  bus_rx_suppress = true
  if W.freecam_cb then panel:set_value(W.freecam_cb, false) end
  if W.roll_sl then panel:set_value(W.roll_sl, 0.0) end
  if W.ws_sl then panel:set_value(W.ws_sl, 1.0) end
  if W.wf_cb then panel:set_value(W.wf_cb, false) end
  if W.pose_lb then pose_panel:set_value(W.pose_lb, 0) end
  if W.freeze_pose_cb then pose_panel:set_value(W.freeze_pose_cb, false) end
  if W.pose_scrub_sl then pose_panel:set_value(W.pose_scrub_sl, 0.0) end
  bus_rx_suppress = false
  set_status(T("st.wait_full"))
  dof_mod.on_world_leave()
  refresh_ui_state_line()
end

local function on_world_entered()
  if world_ready then return end
  world_ready = true
  title_reset_done = false
  wr_poll_tick, pose_ui_last_uptime = 0, nil
  photo_err_logged = {}
  refresh_photo_availability()
  rebind_freecam_hotkey(freecam_hotkey); rebind_gizmo_hotkey(gizmo_hotkey); load_bookmarks_disk()
  if freecam_speed ~= 20.0 then game.camera.set_free_cam_speed(freecam_speed) end
  if roll_deg ~= 0.0 then game.camera.set_roll(roll_deg) end
  if world_speed_active then apply_world_speed_state(world_speed, world_frozen, false, nil) end
  if sync_hide_idle_props then push_idle_props(false) end
  lights.on_world_ready()
  refresh_ui_state_line(); poll_photo_status(); update_sync_labels()
  if not logged_ready then
    logged_ready = true
    set_status(T("st.ready", { key = tostring(freecam_hotkey) }))
    dof_mod.on_world_ready(); bsx.log("PHOTO_STUDIO_POSE_READY")
  end
end

bsx.on("world_ready", on_world_entered)
bsx.on("save_load", function()
  title_reset_done = true
  if world_ready or sync_pose_active then reset_state() end
end)
pcall(bsx.on, "title_screen", function()
  if title_reset_done and not world_ready then return end
  title_reset_done = true
  reset_state()
end)
do
  local ok_ps, ps = pcall(game.player_state)
  if ok_ps and ps and ps.world_ready then on_world_entered() end
end

local poll_tick, wr_poll_tick = 0, 0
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
  if drag_axis == 0 then
    status_poll_tick = status_poll_tick + 1
    if status_poll_tick >= 12 then status_poll_tick = 0; poll_photo_status() end
  end
  if gizmo_visible then
    bones_poll_tick = bones_poll_tick + 1
    local b_int = (drag_axis == 0) and 4 or 8
    if bones_poll_tick >= b_int then bones_poll_tick = 0; poll_photo_bones() end
  end
  if yaw_tp_cooldown > 0 then yaw_tp_cooldown = yaw_tp_cooldown - 1 end
  if pending_yaw_tp and world_ready and not photo_api_avail.transform and yaw_tp_cooldown == 0 then
    pending_yaw_tp = false; yaw_tp_cooldown = 20; apply_yaw_to_world()
  end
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
  release_capture()
  emit_ik_clear(nil)
  world_speed, world_frozen, world_speed_active = 1.0, false, false
  if lua_world_speed_pushed and world_ready and game.world and game.world.set_game_speed then
    pcall(game.world.set_game_speed, nil); lua_world_speed_pushed = false
  end
  wind_mod.reset(true)
  lights.reset_on_world_leave()
  if game.photo and game.photo.reset then pcall(game.photo.reset) end
  if bsx.draw and bsx.draw.clear then pcall(bsx.draw.clear) end
end
