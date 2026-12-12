-- Consolidated sections: Presets tab (with Load Scope & Quick Slots), Composition Grid,
-- Depth of Field, Time & Weather, and Wind & Cloth sections.

local M = {}
local studio_scenes = require("studio_scenes")

local GRID_STYLES = {
  "Uniform Grid",
  "Rule of Thirds",
  "Golden Ratio (Phi)",
  "Diagonals + Center",
  "Golden Triangles",
  "Safe Frame + Cross",
}

local RESERVED_WIN = {
  CON = true, PRN = true, AUX = true, NUL = true,
}
for i = 0, 9 do
  RESERVED_WIN["COM" .. tostring(i)] = true
  RESERVED_WIN["LPT" .. tostring(i)] = true
end

local function clamp(v, lo, hi)
  if type(v) ~= "number" or v ~= v then return lo end
  if v < lo then return lo elseif v > hi then return hi end
  return v
end
local function round1(v) return math.floor(v * 10.0 + 0.5) / 10.0 end
local function round2(v) return math.floor(v * 100.0 + 0.5) / 100.0 end
local function clamp_text(text)
  local s = tostring(text or ""):gsub("%z", " ")
  if #s <= 127 then return s end
  local cut = 124
  while cut > 0 do
    local b = string.byte(s, cut + 1)
    if not b or b < 128 or b >= 192 then break end
    cut = cut - 1
  end
  return string.sub(s, 1, cut) .. "..."
end

local function norm_rgb_hex(raw)
  if type(raw) ~= "string" then return "#FFFFFF" end
  local h = raw:match("^%s*#?(%x%x%x%x%x%x)")
  if not h then return "#FFFFFF" end
  return "#" .. string.upper(h)
end

local function make_rgba_hex(rgb_hex, opacity_pct)
  local h = norm_rgb_hex(rgb_hex)
  local a = math.floor(clamp(opacity_pct, 5.0, 100.0) * 2.55 + 0.5)
  return string.format("%s%02X", h, math.floor(clamp(a, 1, 255)))
end

local function utf8_prefix(s, limit)
  if #s <= limit then return s end
  while limit > 0 do
    local b = string.byte(s, limit + 1)
    if b < 128 or b >= 192 then break end
    limit = limit - 1
  end
  return string.sub(s, 1, limit)
end

function M.sanitize_name(raw)
  local s = utf8_prefix(tostring(raw or ""), 128):gsub("^%s+", ""):gsub("%s+$", "")
  s = s:gsub("%.json$", ""):gsub("%.JSON$", "")
  s = s:gsub("[^%w_%-\128-\255]", "_")
  s = s:gsub("_+", "_"):gsub("^[%_%-]+", ""):gsub("[%_%-]+$", "")
  s = utf8_prefix(s, s:find("[\128-\255]") and 36 or 40):gsub("[%_%-]+$", "")
  if s == "" or RESERVED_WIN[string.upper(s)] then
    return "studio_preset"
  end
  return s
end

-- BSX accepts only ASCII path components up to 80 bytes. A reversible stem
-- keeps international labels searchable without reading every JSON at load.
local function file_stem(name)
  if not name:find("[\128-\255]") then return name end
  return "_u_" .. name:gsub(".", function(c) return string.format("%02x", string.byte(c)) end)
end

local function display_name(stem)
  local hex = stem:match("^_u_(%x+)$")
  if hex and #hex % 2 == 0 then
    local name = hex:gsub("%x%x", function(pair) return string.char(tonumber(pair, 16)) end)
    if file_stem(M.sanitize_name(name)) == stem then return name end
  end
  return stem
end

local S = {
  bsx = nil, config = nil, ctx = nil, T = nil,
  panel = nil, grid_panel = nil, W = {}, suppress = false,
  name_text = "studio_preset",
  rows = {}, saved_count = 0,
  selected_idx = 0,
  custom_idx = 1,
  custom_slots = {},
  scope = {
    cam_dof = true,
    pose_bones = true,
    wind_lights = true,
    grid_bars = true,
    cam_pos_env = false,
  },
  grid = {
    enabled = false,
    fit_letterbox = true,
    style_idx = 1,
    size = 3,
    square = false,
    opacity = 45,
    thickness = 1.5,
    color_hex = "#FFFFFF",
  },
}

local function tr(k, vars)
  if S.T then return S.T(k, vars) end
  return tostring(k)
end

local function tr_list(keys, fallback)
  if S.T and S.T.list then return S.T.list(keys) end
  return fallback
end

function M.set_translator(t)
  S.T = t
end

local function toast(msg, lvl)
  if S.ctx and S.ctx.toast then S.ctx.toast(msg, lvl) end
end

local function set_status(msg)
  if S.panel and S.W.status then
    S.panel:set_text(S.W.status, clamp_text(msg))
  end
end

function M.is_grid_enabled()
  return S.grid.enabled == true
end

function M.get_grid_state()
  return {
    enabled = S.grid.enabled == true,
    fit_letterbox = S.grid.fit_letterbox == true,
    style_idx = math.floor(clamp(S.grid.style_idx, 1, #GRID_STYLES)),
    size = math.floor(clamp(S.grid.size, 2, 16) + 0.5),
    square = S.grid.square == true,
    opacity = math.floor(clamp(S.grid.opacity, 5, 100) + 0.5),
    thickness = round1(clamp(S.grid.thickness, 1.0, 5.0)),
    color_hex = norm_rgb_hex(S.grid.color_hex),
  }
end

local function sync_grid_widgets()
  if not S.grid_panel or not S.W.grid_en then return end
  local p, W, g = S.grid_panel, S.W, S.grid
  S.suppress = true
  p:set_value(W.grid_en, g.enabled)
  p:set_value(W.grid_fit, g.fit_letterbox)
  p:set_value(W.grid_style, math.floor(clamp(g.style_idx, 1, #GRID_STYLES)))
  p:set_value(W.grid_size, math.floor(clamp(g.size, 2, 16)))
  p:set_value(W.grid_square, g.square)
  p:set_value(W.grid_opacity, math.floor(clamp(g.opacity, 5, 100)))
  p:set_value(W.grid_thick, clamp(g.thickness, 1.0, 5.0))
  p:set_value(W.grid_color, make_rgba_hex(g.color_hex, 100))
  S.suppress = false
end

function M.set_grid_state(tbl)
  if type(tbl) ~= "table" then return false end
  local g = S.grid
  if type(tbl.enabled) == "boolean" then g.enabled = tbl.enabled end
  if type(tbl.fit_letterbox) == "boolean" then g.fit_letterbox = tbl.fit_letterbox end
  if type(tbl.style_idx) == "number" then g.style_idx = math.floor(clamp(tbl.style_idx, 1, #GRID_STYLES)) end
  if type(tbl.size) == "number" then g.size = math.floor(clamp(tbl.size, 2, 16) + 0.5) end
  if type(tbl.square) == "boolean" then g.square = tbl.square end
  if type(tbl.opacity) == "number" then g.opacity = math.floor(clamp(tbl.opacity, 5, 100) + 0.5) end
  if type(tbl.thickness) == "number" then g.thickness = round1(clamp(tbl.thickness, 1.0, 5.0)) end
  if type(tbl.color_hex) == "string" then g.color_hex = norm_rgb_hex(tbl.color_hex) end
  sync_grid_widgets()
  return true
end

function M.load_config_keys(config)
  if not (config and config.bool and config.int and config.float and config.string) then return end
  local g = S.grid
  g.enabled = config.bool("PhotoStudio", "GridEnabled", false)
  g.fit_letterbox = config.bool("PhotoStudio", "GridFitLetterbox", true)
  g.style_idx = math.floor(clamp(config.int("PhotoStudio", "GridStyle", 1), 1, #GRID_STYLES))
  g.size = math.floor(clamp(config.int("PhotoStudio", "GridSize", 3), 2, 16) + 0.5)
  g.square = config.bool("PhotoStudio", "GridSquare", false)
  g.opacity = math.floor(clamp(config.int("PhotoStudio", "GridOpacity", 45), 5, 100) + 0.5)
  g.thickness = round1(clamp(config.float("PhotoStudio", "GridThickness", 1.5), 1.0, 5.0))
  g.color_hex = norm_rgb_hex(config.string("PhotoStudio", "GridColor", "#FFFFFF"))
end

function M.save_config_keys(config)
  if not (config and config.set) then return end
  local g = S.grid
  config.set("PhotoStudio", "GridEnabled", g.enabled)
  config.set("PhotoStudio", "GridFitLetterbox", g.fit_letterbox)
  config.set("PhotoStudio", "GridStyle", g.style_idx)
  config.set("PhotoStudio", "GridSize", g.size)
  config.set("PhotoStudio", "GridSquare", g.square)
  config.set("PhotoStudio", "GridOpacity", g.opacity)
  config.set("PhotoStudio", "GridThickness", g.thickness)
  config.set("PhotoStudio", "GridColor", g.color_hex)
end

function M.compute_frame_bounds(vw, vh, letterbox_rects, fit_lb)
  local x0, y0, x1, y1 = 0.0, 0.0, vw, vh
  if fit_lb and type(letterbox_rects) == "table" then
    for i = 1, #letterbox_rects do
      local r = letterbox_rects[i]
      if type(r) == "table" then
        local rx, ry, rw, rh = r[1] or 0, r[2] or 0, r[3] or 0, r[4] or 0
        if rw >= vw * 0.9 and rh > 0 and rh < vh * 0.49 then
          if ry <= 1.0 then y0 = math.max(y0, ry + rh)
          elseif ry + rh >= vh - 1.0 then y1 = math.min(y1, ry) end
        elseif rh >= vh * 0.9 and rw > 0 and rw < vw * 0.49 then
          if rx <= 1.0 then x0 = math.max(x0, rx + rw)
          elseif rx + rw >= vw - 1.0 then x1 = math.min(x1, rx) end
        end
      end
    end
  end
  if x1 - x0 < 16.0 or y1 - y0 < 16.0 then return 0.0, 0.0, vw, vh end
  return x0, y0, x1, y1
end

function M.draw_grid(draw_api, vw, vh, letterbox_rects)
  if not S.grid.enabled or not draw_api or not draw_api.line then return end
  if not (type(vw) == "number" and type(vh) == "number" and vw > 16 and vh > 16) then return end

  local x0, y0, x1, y1 = M.compute_frame_bounds(vw, vh, letterbox_rects, S.grid.fit_letterbox)
  local gw, gh = x1 - x0, y1 - y0
  local g = S.grid
  local col = make_rgba_hex(g.color_hex, g.opacity)
  local th = clamp(g.thickness, 1.0, 5.0)
  local st = math.floor(clamp(g.style_idx, 1, #GRID_STYLES))

  if st == 1 then
    local divs = math.floor(clamp(g.size, 2, 16) + 0.5)
    local step_x = gw / divs
    for i = 1, divs - 1 do
      local x = x0 + step_x * i
      draw_api.line(x, y0, x, y1, col, th)
    end
    if g.square and step_x > 4.0 then
      local cy = 0.5 * (y0 + y1)
      draw_api.line(x0, cy, x1, cy, col, th)
      local k = 1
      while k <= 16 do
        local yu, yd = cy - step_x * k, cy + step_x * k
        if yu <= y0 + 1.0 and yd >= y1 - 1.0 then break end
        if yu > y0 + 1.0 then draw_api.line(x0, yu, x1, yu, col, th) end
        if yd < y1 - 1.0 then draw_api.line(x0, yd, x1, yd, col, th) end
        k = k + 1
      end
    else
      local step_y = gh / divs
      for i = 1, divs - 1 do
        local y = y0 + step_y * i
        draw_api.line(x0, y, x1, y, col, th)
      end
    end
  elseif st == 2 or st == 3 then
    local f1 = (st == 2) and (1.0 / 3.0) or 0.381966
    local f2 = 1.0 - f1
    local xs = { x0 + gw * f1, x0 + gw * f2 }
    local ys = { y0 + gh * f1, y0 + gh * f2 }
    for _, x in ipairs(xs) do draw_api.line(x, y0, x, y1, col, th) end
    for _, y in ipairs(ys) do draw_api.line(x0, y, x1, y, col, th) end
    local tick = 8.0
    local th_tick = math.min(5.0, th + 0.8)
    for _, x in ipairs(xs) do
      for _, y in ipairs(ys) do
        draw_api.line(x - tick, y, x + tick, y, col, th_tick)
        draw_api.line(x, y - tick, x, y + tick, col, th_tick)
      end
    end
  elseif st == 4 then
    draw_api.line(x0, y0, x1, y1, col, th)
    draw_api.line(x0, y1, x1, y0, col, th)
    local cx, cy = 0.5 * (x0 + x1), 0.5 * (y0 + y1)
    draw_api.line(cx, y0, cx, y1, col, th)
    draw_api.line(x0, cy, x1, cy, col, th)
  elseif st == 5 then
    draw_api.line(x0, y1, x1, y0, col, th)
    local dx, dy = gw, -gh
    local d2 = dx * dx + dy * dy
    if d2 > 1.0 then
      local function proj_to_diag(px, py)
        local t = ((px - x0) * dx + (py - y1) * dy) / d2
        return x0 + t * dx, y1 + t * dy
      end
      local fx1, fy1 = proj_to_diag(x0, y0)
      local fx2, fy2 = proj_to_diag(x1, y1)
      draw_api.line(x0, y0, fx1, fy1, col, th)
      draw_api.line(x1, y1, fx2, fy2, col, th)
    end
  elseif st == 6 then
    if draw_api.rect then
      local m90x, m90y = gw * 0.05, gh * 0.05
      local m80x, m80y = gw * 0.10, gh * 0.10
      draw_api.rect(x0 + m90x, y0 + m90y, gw * 0.90, gh * 0.90, col, false, th)
      draw_api.rect(x0 + m80x, y0 + m80y, gw * 0.80, gh * 0.80, col, false, th)
    end
    local cx, cy = 0.5 * (x0 + x1), 0.5 * (y0 + y1)
    local arm = math.min(gw, gh) * 0.03
    draw_api.line(cx - arm, cy, cx + arm, cy, col, th)
    draw_api.line(cx, cy - arm, cx, cy + arm, col, th)
  end
end

function M.refresh_list(preferred_name)
  local bsx = S.bsx
  local rows, names = {}, {}
  local prev = S.rows[S.selected_idx]
  local sel = 0
  for i, built in ipairs(studio_scenes) do
    names[i] = "[Studio] " .. tr(built.label_key)
    rows[i] = { label = names[i], built = built }
    if not preferred_name and prev and prev.built == built then sel = i end
  end
  local saved_count = 0
  if bsx and bsx.fs and bsx.fs.list then
    pcall(bsx.fs.mkdir, "presets")
    local ok, items = pcall(bsx.fs.list, "presets")
    if ok and type(items) == "table" then
      for i = 1, #items do
        local fn = tostring(items[i] or "")
        local base = fn:match("^(.+)%.[jJ][sS][oO][nN]$")
        if base and base ~= "" then
          local label = display_name(base)
          saved_count = saved_count + 1
          names[#names + 1] = label
          rows[#rows + 1] = { label = label, file = fn }
          if preferred_name == label or (not preferred_name and prev and prev.file == fn) then sel = #rows end
        end
      end
    end
  end
  if sel == 0 and #studio_scenes > 0 then sel = 1 end
  S.rows, S.selected_idx, S.saved_count = rows, sel, saved_count

  if S.panel and S.W.list then
    local lb_items = (#names > 0) and names or { tr("pr.none") }
    local lb_sel = (#names > 0) and sel or 1
    S.suppress = true
    S.panel:set_items(S.W.list, lb_items, lb_sel)
    S.suppress = false
  end
  set_status(tr("st.pr_cnt", { n = saved_count }))
end

function M.is_valid_preset_table(tbl)
  if type(tbl) ~= "table" then return false end
  if tbl.schema ~= nil and tbl.schema ~= "photo_studio_pose_preset" then return false end
  -- Check the native byte limit before any other part of an import changes the scene.
  local pose = type(tbl.pose) == "table" and tbl.pose or tbl
  if pose.clip_path ~= nil and (type(pose.clip_path) ~= "string" or #pose.clip_path >= 240) then return false end
  if type(tbl.pose) == "table" or type(tbl.camera) == "table" or type(tbl.dof) == "table" or
     type(tbl.lights) == "table" or type(tbl.bones) == "table" or type(tbl.cloth) == "table" or
     type(tbl.grid) == "table" or type(tbl.env) == "table" then
    return true
  end
  if tbl.cat_idx ~= nil or type(tbl.clip_path) == "string" then
    return true
  end
  return false
end

function M.build_scene_data(src, cam_pose, pp)
  local bc = {}
  for i = 1, 19 do
    local bi = src.bones[i] or { 0, 0, 0 }
    bc[i] = { round1(clamp(bi[1] or 0, -180, 180)), round1(clamp(bi[2] or 0, -180, 180)), round1(clamp(bi[3] or 0, -180, 180)) }
  end
  local ik_rel = {}
  local has_pp = (pp and type(pp.x) == "number" and type(pp.y) == "number" and type(pp.z) == "number")
  for c = 0, 4 do
    local ik = src.ik_targets and src.ik_targets[c]
    if ik and ik.active and type(ik.pos) == "table" and has_pp then
      ik_rel[c + 1] = {
        active = true,
        rel_kliff = { round2((ik.pos[1] or 0) - pp.x), round2((ik.pos[2] or 0) - pp.y), round2((ik.pos[3] or 0) - pp.z) },
      }
    else
      ik_rel[c + 1] = { active = false }
    end
  end
  local cp_tbl = nil
  if src.freecam_active and cam_pose and type(cam_pose.x) == "number" then
    cp_tbl = { x = round2(cam_pose.x), y = round2(cam_pose.y), z = round2(cam_pose.z) }
    if type(cam_pose.fwd_x) == "number" and type(cam_pose.fwd_y) == "number" and type(cam_pose.fwd_z) == "number" then
      cp_tbl.forward = { x = cam_pose.fwd_x, y = cam_pose.fwd_y, z = cam_pose.fwd_z }
    end
  end
  return {
    camera = {
      fov_active = src.fov_active == true,
      fov_deg = math.floor(clamp(src.fov_deg, 30, 140) + 0.5),
      roll_deg = round1(clamp(src.roll_deg, -180, 180)),
      freecam_speed = round1(clamp(src.freecam_speed, 1, 200)),
      freecam_active = src.freecam_active == true,
      cam_pos = cp_tbl,
      world_speed = round2(clamp(src.world_speed, 0, 3)),
      world_frozen = src.world_frozen == true,
      world_speed_active = src.world_speed_active == true,
      letterbox_enabled = src.letterbox_enabled == true,
      letterbox_aspect_idx = math.floor(clamp(src.letterbox_aspect_idx, 1, 6)),
      letterbox_bar_pct = round1(clamp(src.letterbox_bar_pct, 0, 30)),
    },
    pose = {
      pack_id = tostring(src.pack_id or "curated"),
      cat_idx = math.floor(clamp(src.cat_idx, 0, 10)),
      pose_idx = math.max(0, math.floor(src.pose_idx or 0)),
      clip_path = tostring(src.clip_path or ""),
      pose_active = src.pose_active == true,
      pose_paused = src.pose_paused == true,
      pose_speed = round2(clamp(src.pose_speed, 0, 2)),
      scrub_norm = clamp(src.scrub_norm, 0, 1),
      expr_idx = math.floor(clamp(src.expr_idx, 0, 22)),
      look_idx = math.floor(clamp(src.look_idx, 0, 3)),
      look_strength = round2(clamp(src.look_strength, 0, 1)),
      hide_idle_props = src.hide_idle_props == true,
      yaw_deg = round1(clamp(src.yaw_deg, -180, 180)),
      offset_x = round2(clamp(src.offset_x, -4, 4)),
      offset_z = round2(clamp(src.offset_z, -4, 4)),
    },
    dof = {
      override = src.dof_override == true,
      enabled = src.dof_enabled == true,
      focus = round1(clamp(src.dof_focus, 0.5, 250)),
      focal = math.floor(clamp(src.dof_focal, 10, 200) + 0.5),
      aperture = round1(clamp(src.dof_aperture, 1, 22)),
      bokeh = round1(clamp(src.dof_bokeh, 0, 16)),
    },
    env = {
      time_idx = math.floor(clamp(src.time_idx, 1, 5)),
      weather_idx = math.floor(clamp(src.weather_idx, 1, 7)),
      applied = src.env_applied == true,
    },
    bones = {
      anatomical_limits = src.anatomical_limits ~= false,
      root_off = { round2(clamp(src.root_off[1] or 0, -1.5, 1.5)), round2(clamp(src.root_off[2] or 0, -1.0, 1.0)), round2(clamp(src.root_off[3] or 0, -1.5, 1.5)) },
      pyr = bc,
      ik_rel = ik_rel,
    },
    cloth = {
      freeze = src.cloth.freeze == true,
      wind_ov = src.cloth.wind_ov == true,
      dir = round1(clamp(src.cloth.dir, 0, 360)),
      speed = round1(clamp(src.cloth.speed, 0, 50)),
      lift = round1(clamp(src.cloth.lift, -20, 20)),
      world_scale = round2(clamp(src.cloth.world_scale, 0, 5)),
      grav_ov = src.cloth.grav_ov == true,
      grav_scale = round2(clamp(src.cloth.grav_scale, -5, 5)),
    },
    lights = src.lights,
  }
end

function M.resolve_ik_targets(bones_tbl, pp)
  local out = {}
  local has_pp = (pp and type(pp.x) == "number" and type(pp.y) == "number" and type(pp.z) == "number")
  local ikr = type(bones_tbl) == "table" and bones_tbl.ik_rel or nil
  for c = 0, 4 do
    local entry = type(ikr) == "table" and ikr[c + 1] or nil
    if type(entry) == "table" and entry.active == true and has_pp and type(entry.rel_kliff) == "table" then
      local r = entry.rel_kliff
      if type(r[1]) == "number" and type(r[2]) == "number" and type(r[3]) == "number" then
        out[c] = { active = true, pos = { pp.x + r[1], pp.y + r[2], pp.z + r[3] } }
      end
    end
    if not out[c] then out[c] = { active = false, pos = { 0, 0, 0 } } end
  end
  return out
end

function M.capture_scene(preset_name)
  local data = (S.ctx and S.ctx.capture_all) and S.ctx.capture_all() or {}
  data.schema = "photo_studio_pose_preset"
  data.v = 2
  data.name = M.sanitize_name(preset_name or S.name_text)
  data.grid = M.get_grid_state()
  return data
end

function M.apply_scene(tbl, scope_override)
  if not M.is_valid_preset_table(tbl) then return false, "unrecognized preset data" end
  if S.ctx and S.ctx.is_world_ready and not S.ctx.is_world_ready() then return false, tr("st.wait") end
  local sc = scope_override or S.scope
  if S.ctx and S.ctx.apply_all then
    local ok, result, why = pcall(S.ctx.apply_all, tbl, sc)
    if not ok then return false, tostring(result) end
    if result == false or (not result and why) then return false, tostring(why or tr("st.wait")) end
  end
  if sc.grid_bars and type(tbl.grid) == "table" then M.set_grid_state(tbl.grid) end
  return true
end

local function unused_preset_name(fs, name)
  local base = M.sanitize_name(name)
  local limit = base:find("[\128-\255]") and 36 or 40
  local taken = {}
  for _, row in ipairs(S.rows) do
    if row.file then taken[row.file:lower()] = true end
  end
  -- bsx.fs.list returns at most 256 entries. Check the actual path too, so
  -- a stale list or different casing never silently replaces a saved scene.
  for n = 1, 256 do
    local suffix = n == 1 and "" or "_" .. tostring(n)
    local label = utf8_prefix(base, limit - #suffix):gsub("[_%-]+$", "") .. suffix
    local filename = file_stem(label) .. ".json"
    if not taken[filename:lower()] then
      local path = "presets/" .. filename
      local ok, exists, why = pcall(fs.exists, path)
      if not ok or exists == nil then return nil, tostring(why or exists or tr("toast.fs_un")) end
      if not exists then return label, path end
    end
  end
  return nil, tr("toast.pr_fix")
end

local function write_preset_file(name, tbl)
  local bsx = S.bsx
  if not (bsx and bsx.fs and bsx.fs.write and bsx.fs.exists and bsx.json and bsx.json.encode) then
    return false, "filesystem/json unavailable"
  end
  pcall(bsx.fs.mkdir, "presets")
  local safe, path = unused_preset_name(bsx.fs, name)
  if not safe then return false, path end
  tbl.name = safe
  local eok, raw = pcall(bsx.json.encode, tbl)
  if not eok or type(raw) ~= "string" then
    return false, tostring(raw or "json encode failed")
  end
  local wok, written, werr = pcall(bsx.fs.write, path, raw)
  if not wok or not written then return false, tostring(werr or written or "write failed") end
  return true, safe, #raw
end

local function save_current_preset()
  local safe = M.sanitize_name(S.name_text)
  local tbl = M.capture_scene(safe)
  local ok, res, bytes = write_preset_file(safe, tbl)
  if not ok then
    set_status(tr("st.pr_sf", { why = tostring(res) }))
    toast(tr("toast.pr_sf", { why = tostring(res) }), "warn")
    return
  end
  S.name_text = res
  if S.panel and S.W.name_in then
    S.suppress = true; S.panel:set_value(S.W.name_in, res); S.suppress = false
  end
  M.refresh_list(res)
  set_status(tr("st.pr_ok", { n = file_stem(res), b = bytes or 0 }))
  toast(tr("toast.pr_ok", { n = res }), "info")
end

local function load_selected_preset()
  local row = S.rows[S.selected_idx]
  if not row then return toast(tr("toast.pr_nf", { n = S.name_text }), "warn") end
  if row.built then
    local ok, why = M.apply_scene(row.built.scene)
    if not ok then return toast(tr("toast.pr_af", { why = tostring(why) }), "warn") end
    local msg = tr("toast.pr_ld", { n = row.label })
    set_status(msg)
    return toast(msg, "info")
  end
  local bsx = S.bsx
  if not (bsx and bsx.fs and bsx.fs.read and bsx.json and bsx.json.decode) then
    return toast(tr("toast.fs_un"), "warn")
  end
  local safe, path = row.label, "presets/" .. row.file
  local eok, exists = pcall(bsx.fs.exists, path)
  if not eok or not exists then
    set_status(tr("st.pr_nf", { n = row.file:sub(1, -6) }))
    return toast(tr("toast.pr_nf", { n = safe }), "warn")
  end
  local rok, raw = pcall(bsx.fs.read, path)
  if not rok or type(raw) ~= "string" then
    return toast(tr("toast.pr_rf", { why = tostring(raw) }), "warn")
  end
  local dok, tbl = pcall(bsx.json.decode, raw)
  if not dok or type(tbl) ~= "table" then
    return toast(tr("toast.pr_ij", { n = safe }), "warn")
  end
  local ok, err = M.apply_scene(tbl)
  if not ok then
    return toast(tr("toast.pr_af", { why = tostring(err) }), "warn")
  end
  set_status(tr("st.pr_ld", { n = row.file:sub(1, -6) }))
  toast(tr("toast.pr_ld", { n = safe }), "info")
end

local function delete_selected_preset()
  local row = S.rows[S.selected_idx]
  if not row then return toast(tr("toast.pr_nd", { n = S.name_text }), "warn") end
  if row.built then return toast(tr("toast.pr_ro"), "warn") end
  local bsx = S.bsx
  if not (bsx and bsx.fs and bsx.fs.delete) then return toast(tr("toast.fs_un"), "warn") end
  local target, path = row.label, "presets/" .. row.file
  local eok, exists = pcall(bsx.fs.exists, path)
  if not eok or not exists then
    return toast(tr("toast.pr_nd", { n = target }), "warn")
  end
  local ok, res = pcall(bsx.fs.delete, path)
  if not ok or not res then
    return toast(tr("toast.pr_df", { why = tostring(res) }), "warn")
  end
  M.refresh_list(nil)
  set_status(tr("st.pr_dl", { n = row.file:sub(1, -6) }))
  toast(tr("toast.pr_dl", { n = target }), "info")
end

local function export_to_clipboard()
  local bsx = S.bsx
  if not (bsx and bsx.json and bsx.json.encode and bsx.system and bsx.system.copy_text) then
    return toast(tr("toast.cb_un"), "warn")
  end
  local safe = M.sanitize_name(S.name_text)
  local tbl = M.capture_scene(safe)
  local eok, raw = pcall(bsx.json.encode, tbl)
  if not eok or type(raw) ~= "string" then
    return toast(tr("toast.pr_je", { why = tostring(raw) }), "warn")
  end
  local cok, cerr = bsx.system.copy_text(raw)
  if not cok then
    set_status(tr("st.cb_cf", { why = tostring(cerr) }))
    return toast(tr("st.cb_cf", { why = tostring(cerr) }), "warn")
  end
  set_status(tr("st.cb_ex", { n = safe, b = #raw }))
  toast(tr("toast.cb_ex"), "info")
end

local function import_from_clipboard()
  local bsx = S.bsx
  if not (bsx and bsx.json and bsx.json.decode and bsx.system and bsx.system.paste_text) then
    return toast(tr("toast.cb_iu"), "warn")
  end
  local raw, reason = bsx.system.paste_text()
  if type(raw) ~= "string" or raw == "" then
    return toast(tr("toast.cb_er", { why = tostring(reason or "empty") }), "warn")
  end
  local dok, tbl = pcall(bsx.json.decode, raw)
  if not dok or not M.is_valid_preset_table(tbl) then
    return toast(tr("toast.cb_in"), "warn")
  end
  local want_name = (type(tbl.name) == "string" and tbl.name ~= "") and tbl.name or S.name_text
  local safe = M.sanitize_name(want_name)
  local aok, aerr = M.apply_scene(tbl)
  if not aok then
    return toast(tr("toast.pr_af", { why = tostring(aerr) }), "warn")
  end
  local to_save
  if tbl.schema == "photo_studio_pose_preset" then
    tbl.name = safe
    tbl.v = tbl.v or 2
    to_save = tbl
  else
    to_save = M.capture_scene(safe)
  end
  local wok, res = write_preset_file(safe, to_save)
  if not wok then
    local msg = tr("toast.pr_mem", { why = tostring(res) })
    set_status(msg)
    return toast(msg, "warn")
  end
  S.name_text = res
  if S.panel and S.W.name_in then
    S.suppress = true; S.panel:set_value(S.W.name_in, res); S.suppress = false
  end
  M.refresh_list(res)
  set_status(tr("st.cb_im", { n = file_stem(res) }))
  toast(tr("toast.cb_im", { n = res }), "info")
end

local function load_custom_slots(bsx)
  if not (bsx and bsx.fs and bsx.fs.exists and bsx.fs.read and bsx.json and bsx.json.decode) then return {} end
  local ok_ex, exists = pcall(bsx.fs.exists, "custom_poses.json")
  if not ok_ex or not exists then return {} end
  local ok_rd, raw = pcall(bsx.fs.read, "custom_poses.json")
  if not ok_rd or type(raw) ~= "string" then return {} end
  local ok_dec, tbl = pcall(bsx.json.decode, raw)
  return (ok_dec and type(tbl) == "table") and tbl or {}
end

local function save_custom_slots(bsx, tbl)
  if not (bsx and bsx.fs and bsx.fs.write and bsx.json and bsx.json.encode) then
    return false, "filesystem/json unavailable"
  end
  local ok_enc, raw = pcall(bsx.json.encode, tbl)
  if not ok_enc or type(raw) ~= "string" then
    return false, tostring(raw or "json encode failed")
  end
  local ok_wr, written, err = pcall(bsx.fs.write, "custom_poses.json", raw)
  if not ok_wr or not written then return false, tostring(err or written or "write failed") end
  return true
end

function M.setup_grid_widgets(gp, config, is_rebuild)
  if config and not is_rebuild then M.load_config_keys(config) end
  S.grid_panel = gp
  local W = S.W
  local grid_styles = tr_list({ "gst.1", "gst.2", "gst.3", "gst.4", "gst.5", "gst.6" }, GRID_STYLES)

  W.grid_en = gp:checkbox(tr("cb.grid_en"), S.grid.enabled, function(on)
    if S.suppress then return end
    S.grid.enabled = (on == true)
  end)
  gp:same_line()
  W.grid_fit = gp:checkbox(tr("cb.grid_fit"), S.grid.fit_letterbox, function(on)
    if S.suppress then return end
    S.grid.fit_letterbox = (on == true)
  end)
  W.grid_style = gp:combo(tr("c.grid_st"), grid_styles, S.grid.style_idx, function(idx)
    if S.suppress then return end
    S.grid.style_idx = math.floor(clamp(idx, 1, #GRID_STYLES))
  end)
  W.grid_size = gp:slider(tr("sl.grid_sz"), 2, 16, S.grid.size, function(v)
    if S.suppress then return end
    S.grid.size = math.floor(clamp(v, 2, 16) + 0.5)
  end)
  W.grid_square = gp:checkbox(tr("cb.grid_sq"), S.grid.square, function(on)
    if S.suppress then return end
    S.grid.square = (on == true)
  end)
  W.grid_opacity = gp:slider(tr("sl.grid_op"), 5, 100, S.grid.opacity, function(v)
    if S.suppress then return end
    S.grid.opacity = math.floor(clamp(v, 5, 100) + 0.5)
  end)
  W.grid_thick = gp:slider(tr("sl.grid_th"), 1.0, 5.0, S.grid.thickness, function(v)
    if S.suppress then return end
    S.grid.thickness = round1(clamp(v, 1.0, 5.0))
  end)
  W.grid_color = gp:color(tr("col.grid"), make_rgba_hex(S.grid.color_hex, 100), function(col)
    if S.suppress or type(col) ~= "table" then return end
    local r = math.floor(clamp((col.r or 1.0) * 255.0, 0.0, 255.0) + 0.5)
    local g = math.floor(clamp((col.g or 1.0) * 255.0, 0.0, 255.0) + 0.5)
    local b = math.floor(clamp((col.b or 1.0) * 255.0, 0.0, 255.0) + 0.5)
    S.grid.color_hex = string.format("#%02X%02X%02X", r, g, b)
  end)

  sync_grid_widgets()
end

local function build_presets_widgets(pp)
  local bsx, ctx = S.bsx, S.ctx
  local W = S.W

  W.status = pp:text(tr("st.pr_cnt", { n = S.saved_count }))
  W.name_in = pp:input_text(tr("in.pr_nm"), S.name_text, function(txt)
    if S.suppress then return end
    S.name_text = tostring(txt or "")
    -- Editing the draft must not leave the previous saved file armed for Delete.
    if S.selected_idx ~= 0 and W.list then
      S.selected_idx = 0
      S.suppress = true; pp:set_value(W.list, 0); S.suppress = false
    end
  end, { live = true })
  W.list = pp:listbox(tr("lb.pr_ls"), { tr("pr.none") }, { selected = 1, height = 110, searchable = true }, function(idx)
    if S.suppress then return end
    local row = S.rows[idx]
    if row then
      S.selected_idx = idx
      S.name_text = row.built and row.built.id or row.label
      if W.name_in then
        S.suppress = true; pp:set_value(W.name_in, S.name_text); S.suppress = false
      end
    end
  end)

  pp:button(tr("btn.pr_sv"), save_current_preset)
  pp:same_line()
  pp:button(tr("btn.pr_ld"), load_selected_preset)
  pp:same_line()
  pp:button(tr("btn.pr_dl"), delete_selected_preset)
  pp:same_line()
  pp:button(tr("btn.pr_rf"), function() M.refresh_list(nil); toast(tr("toast.pr_rf2"), "info") end)

  pp:button(tr("btn.pr_ex"), export_to_clipboard)
  pp:same_line()
  pp:button(tr("btn.pr_im"), import_from_clipboard)

  pp:section(tr("sec.scope"), true)
  pp:checkbox(tr("cb.sc_cd"), S.scope.cam_dof, function(on) S.scope.cam_dof = (on == true) end)
  pp:same_line()
  pp:checkbox(tr("cb.sc_pb"), S.scope.pose_bones, function(on) S.scope.pose_bones = (on == true) end)
  pp:checkbox(tr("cb.sc_wl"), S.scope.wind_lights, function(on) S.scope.wind_lights = (on == true) end)
  pp:same_line()
  pp:checkbox(tr("cb.sc_gb"), S.scope.grid_bars, function(on) S.scope.grid_bars = (on == true) end)
  if not ctx or not ctx.is_server_enabled or ctx.is_server_enabled() then
    pp:checkbox(tr("cb.sc_ce"), S.scope.cam_pos_env, function(on) S.scope.cam_pos_env = (on == true) end)
  else
    S.scope.cam_pos_env = false
    pp:text(clamp_text(tr("st.need_server")))
  end
  pp:end_section()

  local slot_labels = tr_list({ "qs.1", "qs.2", "qs.3", "qs.4", "qs.5" },
    (ctx and ctx.catalog and ctx.catalog.custom_presets) or { "Custom 1", "Custom 2", "Custom 3", "Custom 4", "Custom 5" })
  pp:section(tr("sec.qslot"), false)
  W.custom_combo = pp:combo(tr("c.qslot"), slot_labels, S.custom_idx, function(idx) S.custom_idx = idx end)
  pp:button(tr("btn.qs_sv"), function()
    S.custom_slots["slot_" .. tostring(S.custom_idx)] = M.capture_scene("Custom " .. tostring(S.custom_idx))
    local ok, err = save_custom_slots(bsx, S.custom_slots)
    toast(ok and tr("toast.qs_sv", { n = S.custom_idx }) or tr("toast.pr_sf", { why = tostring(err) }), ok and "info" or "warn")
  end)
  pp:same_line()
  pp:button(tr("btn.qs_ld"), function()
    local p = S.custom_slots["slot_" .. tostring(S.custom_idx)]
    if type(p) ~= "table" then return toast(tr("toast.qs_em", { n = S.custom_idx }), "warn") end
    local ok, err = M.apply_scene(p)
    toast(ok and tr("toast.qs_ld", { n = S.custom_idx }) or tr("toast.qs_lf", { why = tostring(err) }), ok and "info" or "warn")
  end)
  pp:end_section()

  M.refresh_list(nil)
end

-- Panel 4: Presets (<= 32 widgets)
function M.setup(bsx, config, ctx)
  S.bsx, S.config, S.ctx = bsx, config, ctx
  if type(ctx) == "table" and ctx.T then S.T = ctx.T end
  if S.grid_panel == nil then M.load_config_keys(config) end
  S.custom_slots = load_custom_slots(bsx)

  local pp = bsx.ui.panel(tr("t.pr"))
  S.panel = pp
  build_presets_widgets(pp)
end

function M.rebuild_ui()
  if not S.panel then return end
  S.panel:set_title(tr("t.pr"))
  S.panel:clear()
  S.W.status, S.W.name_in, S.W.list, S.W.custom_combo = nil, nil, nil, nil
  build_presets_widgets(S.panel)
end

-- Shared Depth of Field (General & Camera) + Time & Weather (Lights & World) sections
function M.create_dof_env(deps)
  local game, catalog, config = deps.game, deps.catalog, deps.config
  local d = {
    override = false,
    enabled = config.bool("PhotoStudio", "DofEnabled", false),
    focus = clamp(config.float("PhotoStudio", "DofFocus", 5.0), 0.5, 250.0),
    focal = clamp(config.float("PhotoStudio", "DofFocal", 35.0), 10.0, 200.0),
    aperture = clamp(config.float("PhotoStudio", "DofAperture", 2.8), 1.0, 22.0),
    bokeh = clamp(config.float("PhotoStudio", "DofBokeh", 4.0), 0.0, 16.0),
    time_idx = 2, weather_idx = 1, env_applied = false,
  }
  local w = {}
  local dof_p, env_p = nil, nil
  local is_server_enabled = deps.is_server_enabled or function() return true end
  -- Keep ownership until the host accepts cleanup. During a save transition
  -- world setters are refused; on_world_ready finishes these releases.
  local dof_pushed, weather_pushed = false, false
  local wind_dir, wind_speed
  local original_clock

  local function set_dof_status(msg)
    if dof_p and w.dof_status then dof_p:set_text(w.dof_status, clamp_text(msg)) end
  end

  local function set_env_status(msg)
    if env_p and w.env_status then env_p:set_text(w.env_status, clamp_text(msg)) end
  end

  local function get_times()
    return tr_list({ "time.dawn", "time.noon", "time.golden", "time.dusk", "time.midnight" }, catalog.time_labels)
  end
  local function get_weathers()
    return tr_list({ "weather.clear", "weather.partly_cloudy", "weather.overcast", "weather.dense_fog", "weather.light_rain", "weather.storm", "weather.snow" }, catalog.weather_labels)
  end

  local function dof_description()
    return tr("st.dof_act", {
      state = d.enabled and tr("state.on") or tr("state.off"),
      ap = string.format("%.1f", d.aperture),
      focus = string.format("%.1f", d.focus),
      focal = string.format("%.0f", d.focal),
    })
  end

  local function apply_dof()
    if not is_server_enabled() then return false, tr("st.need_server") end
    if not deps.is_world_ready() then
      set_dof_status(d.override and tr("st.dof_stg") or tr("st.dof_nat"))
      return
    end
    if not d.override then
      if not dof_pushed then set_dof_status(tr("st.dof_nat")); return true end
      local ok, why = game.camera.set_dof(nil)
      if ok then dof_pushed = false end
      set_dof_status(ok and tr("st.dof_rst") or tr("st.dof_rf", { reason = tostring(why) }))
      return ok, why
    end
    local ok, why = game.camera.set_dof({
      enabled = d.enabled, focus_distance = d.focus, focal_length = d.focal, aperture = d.aperture, bokeh_size = d.bokeh,
    })
    if ok then dof_pushed = true end
    set_dof_status(ok and dof_description() or tr("st.dof_f", { reason = tostring(why) }))
    return ok, why
  end

  local function sync_widgets()
    if not (dof_p and w.ov) then return end
    dof_p:set_value(w.ov, d.override); dof_p:set_value(w.en, d.enabled)
    dof_p:set_value(w.focus, d.focus); dof_p:set_value(w.focal, d.focal)
    dof_p:set_value(w.ap, d.aperture); dof_p:set_value(w.bokeh, d.bokeh)
  end

  local function set_preset(f, fl, ap, bk)
    d.override, d.enabled, d.focus, d.focal, d.aperture, d.bokeh = true, true, f, fl, ap, bk
    sync_widgets(); apply_dof()
  end

  local function attach_dof_section(cam_panel)
    dof_p = cam_panel
    cam_panel:section(tr("sec.dof"), false)
    if not is_server_enabled() then
      w.dof_status, w.ov = nil, nil
      cam_panel:text(clamp_text(tr("st.need_server")))
      cam_panel:end_section()
      return
    end
    w.dof_status = cam_panel:text(deps.is_world_ready() and tr("st.dof_rdy") or tr("st.dof_wait"))
    w.ov = cam_panel:checkbox(tr("cb.dof_ov"), d.override, function(on) d.override = (on == true); apply_dof() end)
    cam_panel:same_line()
    w.en = cam_panel:checkbox(tr("cb.dof_en"), d.enabled, function(on)
      d.enabled = (on == true); d.override = true; cam_panel:set_value(w.ov, true); apply_dof()
    end)
    w.focus = cam_panel:slider(tr("sl.dof_f"), 0.5, 250.0, d.focus, function(v) d.focus = round1(clamp(v, 0.5, 250.0)); if d.override then apply_dof() end end)
    w.focal = cam_panel:slider(tr("sl.dof_fl"), 10.0, 200.0, d.focal, function(v) d.focal = math.floor(clamp(v, 10.0, 200.0) + 0.5); if d.override then apply_dof() end end)
    w.ap = cam_panel:slider(tr("sl.dof_ap"), 1.0, 22.0, d.aperture, function(v) d.aperture = round1(clamp(v, 1.0, 22.0)); if d.override then apply_dof() end end)
    w.bokeh = cam_panel:slider(tr("sl.dof_bk"), 0.0, 16.0, d.bokeh, function(v) d.bokeh = round1(clamp(v, 0.0, 16.0)); if d.override then apply_dof() end end)
    cam_panel:button(tr("btn.p_port"), function() set_preset(3.0, 85.0, 1.8, 8.0) end)
    cam_panel:same_line()
    cam_panel:button(tr("btn.p_land"), function() set_preset(60.0, 24.0, 11.0, 1.5) end)
    cam_panel:same_line()
    cam_panel:button(tr("btn.p_nat"), function() d.override = false; cam_panel:set_value(w.ov, false); apply_dof() end)
    cam_panel:end_section()
    if d.override and dof_pushed then set_dof_status(dof_description()) end
  end

  -- set_weather replaces this script's whole weather override. Never send a
  -- partial wind table or mutate the shared weather preset in the catalog.
  local function push_weather(idx)
    local options = {}
    for k, v in pairs(catalog.weather_presets[idx]) do options[k] = v end
    if wind_dir then options.wind_direction, options.wind_speed = wind_dir, wind_speed end
    local ok, why = game.world.set_weather(options)
    if ok then weather_pushed = idx end
    return ok, why
  end

  local function set_wind(dir, speed)
    if dir == wind_dir and speed == wind_speed then return true end
    local prev_dir, prev_speed = wind_dir, wind_speed
    wind_dir, wind_speed = dir, speed
    if not (weather_pushed and d.env_applied and deps.is_world_ready() and is_server_enabled()) then return true end
    local ok, why = push_weather(weather_pushed)
    if not ok then
      wind_dir, wind_speed = prev_dir, prev_speed
      set_env_status(tr("st.env_pa", { reason = tostring(why) }))
    end
    return ok, why
  end

  local function clear_weather()
    if not weather_pushed then return true end
    if not (deps.is_world_ready() and is_server_enabled()) then return false, tr("st.wait") end
    local ok, why = game.world.reset_weather()
    if ok then weather_pushed, d.env_applied = false, false end
    if not ok then set_env_status(tr("st.env_rf", { reason = tostring(why) })) end
    return ok, why
  end

  local function clock_part(v, limit)
    return type(v) == "number" and v >= 0 and v < limit and v == math.floor(v)
  end

  local function set_scene_time()
    -- This is a queued same-day clock change, not a removable override.
    -- Keep the first restorable reading across consecutive preset changes.
    local backup = original_clock
    if not backup then
      local clock = game.time and game.time()
      if type(clock) ~= "table" or not clock_part(clock.hour, 24) or
          not clock_part(clock.minute, 60) or not clock_part(clock.second, 60) then
        return false, tr("st.clock_un")
      end
      backup = { clock.hour, clock.minute, clock.second }
    end
    local hm = catalog.time_hm[d.time_idx]
    local ok, why = game.world.set_time(hm[1], hm[2], 0, true)
    if ok then original_clock = backup end
    return ok, why
  end

  local function reset_environment()
    if not (original_clock or weather_pushed) then set_env_status(tr("st.env_nat")); return true end
    if not deps.is_world_ready() then set_env_status(tr("st.wait")); return false, tr("st.wait") end
    if not is_server_enabled() then return false, tr("st.need_server") end
    local time_ok, time_err = true, nil
    if original_clock then
      time_ok, time_err = game.world.set_time(original_clock[1], original_clock[2], original_clock[3], true)
      if time_ok then original_clock = nil end
    end
    local weather_ok, weather_err = clear_weather()
    if not time_ok or not weather_ok then
      local why = time_err or weather_err
      set_env_status(tr("st.env_rf", { reason = tostring(why) }))
      return false, why
    end
    set_env_status(tr("st.env_clr"))
    return true
  end

  local function apply_environment(notify)
    if not is_server_enabled() then return false, tr("st.need_server") end
    if not deps.is_world_ready() then set_env_status(tr("st.wait")); return false, tr("st.wait") end
    local ok_t, why_t = set_scene_time()
    local ok_w, why_w = push_weather(d.weather_idx)
    d.env_applied = weather_pushed ~= false
    if not (ok_t and ok_w) then
      set_env_status(tr("st.env_pa", { reason = tostring(why_t or why_w) }))
      return false, why_t or why_w
    end
    local msg = tr("st.env_ap", { time = get_times()[d.time_idx], weather = get_weathers()[d.weather_idx] })
    set_env_status(msg)
    if notify then deps.toast(msg, "info") end
    return true
  end

  local function attach_env_section(world_panel)
    env_p = world_panel
    world_panel:section(tr("sec.env"), false)
    if not is_server_enabled() then
      w.env_status, w.time, w.weather = nil, nil, nil
      world_panel:text(clamp_text(tr("st.need_server")))
      world_panel:end_section()
      return
    end
    w.env_status = world_panel:text(tr("st.env_nat"))
    w.time = world_panel:combo(tr("c.time"), get_times(), d.time_idx, function(idx) d.time_idx = idx end)
    w.weather = world_panel:combo(tr("c.weath"), get_weathers(), d.weather_idx, function(idx) d.weather_idx = idx end)
    world_panel:button(tr("btn.ap_env"), function() apply_environment(true) end)
    world_panel:same_line()
    world_panel:button(tr("btn.rs_env"), reset_environment)
    world_panel:end_section()
  end

  return {
    state = d,
    attach_dof_section = attach_dof_section,
    attach_env_section = attach_env_section,
    apply_dof = apply_dof,
    set_wind = set_wind,
    reset = function()
      d.override, d.enabled = false, false
      d.time_idx, d.weather_idx = 2, 1
      sync_widgets()
      if env_p and w.time then env_p:set_value(w.time, d.time_idx); env_p:set_value(w.weather, d.weather_idx) end
      local ok, why = reset_environment()
      local dof_ok, dof_why = true, nil
      if dof_pushed then dof_ok, dof_why = apply_dof() else set_dof_status(tr("st.dof_nat")) end
      return ok and dof_ok, why or dof_why
    end,
    set_dof = function(src)
      if type(src) ~= "table" or not is_server_enabled() then return end
      if type(src.override) == "boolean" then d.override = src.override elseif type(src.dof_ov) == "boolean" then d.override = src.dof_ov end
      if type(src.enabled) == "boolean" then d.enabled = src.enabled elseif type(src.dof_en) == "boolean" then d.enabled = src.dof_en end
      local foc = src.focus or src.dof_focus
      local fl = src.focal or src.dof_focal
      local ap = src.aperture or src.dof_aperture
      local bk = src.bokeh or src.dof_bokeh
      if type(foc) == "number" then d.focus = round1(clamp(foc, 0.5, 250.0)) end
      if type(fl) == "number" then d.focal = math.floor(clamp(fl, 10.0, 200.0) + 0.5) end
      if type(ap) == "number" then d.aperture = round1(clamp(ap, 1.0, 22.0)) end
      if type(bk) == "number" then d.bokeh = round1(clamp(bk, 0.0, 16.0)) end
      sync_widgets(); return apply_dof()
    end,
    apply_env = function(e)
      if type(e) ~= "table" or not is_server_enabled() then return end
      if type(e.time_idx) == "number" then d.time_idx = math.floor(clamp(e.time_idx, 1, #catalog.time_labels)) end
      if type(e.weather_idx) == "number" then d.weather_idx = math.floor(clamp(e.weather_idx, 1, #catalog.weather_labels)) end
      if env_p and w.time then env_p:set_value(w.time, d.time_idx) end
      if env_p and w.weather then env_p:set_value(w.weather, d.weather_idx) end
      if e.applied == true then return apply_environment(false) end
      if e.applied == false then return reset_environment() end
    end,
    save_config = function(cfg)
      cfg.set("PhotoStudio", "DofEnabled", d.enabled); cfg.set("PhotoStudio", "DofFocus", d.focus)
      cfg.set("PhotoStudio", "DofFocal", d.focal); cfg.set("PhotoStudio", "DofAperture", d.aperture); cfg.set("PhotoStudio", "DofBokeh", d.bokeh)
    end,
    on_world_leave = function()
      d.override = false; d.env_applied = false
      original_clock = nil
      wind_dir, wind_speed = nil, nil
      if dof_p and w.ov then dof_p:set_value(w.ov, false) end
      set_dof_status(tr("st.dof_wait"))
      set_env_status(tr("st.env_nat"))
    end,
    on_world_ready = function()
      set_dof_status(tr("st.dof_rdy"))
      set_env_status(tr("st.env_nat"))
      if is_server_enabled() then
        if weather_pushed and not d.env_applied then clear_weather() end
        if dof_pushed or d.override then apply_dof() end
      end
    end,
  }
end

-- Wind & Cloth section (Lights & World panel)
function M.setup_wind_panel(wp, deps)
  local game, catalog = deps.game, deps.catalog
  local is_server_enabled = deps.is_server_enabled or function() return true end
  local CL = {
    freeze = false, wind_ov = false, dir = 90.0, speed = 8.0, lift = 0.0,
    world_scale = 1.0, grav_ov = false, grav_scale = 1.0,
    reset_seq = 0, scale_pushed = false,
  }
  local original_scale = 1.0
  local w = {}
  local suppress = false
  local cloth_err_logged = {}

  local function log_cloth_err(tag, why)
    local msg = (why ~= nil and tostring(why) ~= "") and tostring(why) or "unknown error"
    local key = tostring(tag) .. ":" .. msg
    if not cloth_err_logged[key] then
      cloth_err_logged[key] = true
      if deps.log then deps.log("photo_studio_pose [" .. tostring(tag) .. "] failed: " .. msg) end
    end
    if w.status then wp:set_text(w.status, clamp_text("[" .. tostring(tag) .. "] " .. msg)) end
  end

  local function push_cloth(do_pulse)
    if not (deps.get_cloth_ready() and deps.is_world_ready() and game.photo and game.photo.set_cloth) then return false end
    local ok, res, why = pcall(game.photo.set_cloth, {
      freeze = CL.freeze == true,
      wind_override = CL.wind_ov == true,
      wind_dir_deg = CL.dir,
      wind_speed = CL.speed,
      wind_lift = CL.lift,
      gravity_override = CL.grav_ov == true,
      gravity_scale = CL.grav_scale,
      reset_cloth = (do_pulse == true),
    })
    if not ok then log_cloth_err("set_cloth", res); return false, res end
    if not res then log_cloth_err("set_cloth", why) end
    return res, why
  end

  local function update_status()
    if not w.status then return end
    local cr = deps.get_cloth_ready()
    local br_str = cr and tr("br.rdy") or tr("br.std")
    local w_str = CL.freeze and tr("cb.c_frz") or (CL.wind_ov and string.format("%.0f deg @ %.1f", CL.dir, CL.speed) or tr("wi.nat"))
    wp:set_text(w.status, clamp_text(tr("st.wind_fmt", { br = br_str, wi = w_str })))
  end

  local function apply_world(force_scale)
    if not deps.is_world_ready() or not is_server_enabled() then return true end
    local weather_ok, weather_err = true, nil
    if deps.dof_env then
      weather_ok, weather_err = deps.dof_env.set_wind(CL.wind_ov and CL.dir or nil, CL.wind_ov and CL.speed or nil)
    end
    local active = math.abs(CL.world_scale - 1.0) >= 0.005
    if force_scale and (active or CL.scale_pushed) and game.world and game.world.set_wind_scale then
      if not CL.scale_pushed and game.world.wind_scale then
        original_scale = game.world.wind_scale() or 1.0
      end
      local ok, why = game.world.set_wind_scale(active and CL.world_scale or original_scale)
      if not ok then
        wp:set_text(w.status, clamp_text(tr("st.wscale_f", { why = tostring(why) })))
        return false, why
      end
      CL.scale_pushed = active
    end
    return weather_ok, weather_err
  end

  local function sync_widgets()
    suppress = true
    if w.wscale then wp:set_value(w.wscale, CL.world_scale) end
    if w.freeze then
      wp:set_value(w.freeze, CL.freeze); wp:set_value(w.wind_ov, CL.wind_ov)
      wp:set_value(w.dir, CL.dir); wp:set_value(w.spd, CL.speed)
      wp:set_value(w.lift, CL.lift)
      wp:set_value(w.grav_ov, CL.grav_ov); wp:set_value(w.grav_scale, CL.grav_scale)
    end
    suppress = false
    update_status()
  end

  local function apply_preset(key, lbl_key)
    local p = catalog.wind_presets[key]; if not p then return end
    CL.freeze, CL.wind_ov = p.freeze, p.wind_ov
    CL.dir, CL.speed, CL.lift = p.dir, p.speed, p.lift
    CL.world_scale, CL.grav_ov, CL.grav_scale = p.world_scale, p.grav_ov, p.grav_scale
    if not is_server_enabled() then CL.world_scale = 1.0 end
    sync_widgets()
    local ok = apply_world(true)
    if push_cloth(false) and ok then deps.toast(tr("toast.w_pre", { lbl = tr(lbl_key) }), "info") end
  end

  local function reset(do_pulse)
    CL.freeze, CL.wind_ov = false, false
    CL.dir, CL.speed, CL.lift = 90.0, 8.0, 0.0
    CL.world_scale, CL.grav_ov, CL.grav_scale = 1.0, false, 1.0
    if do_pulse then CL.reset_seq = CL.reset_seq + 1 end
    sync_widgets()
    -- Preserve scale_pushed across world leave until the host can restore it.
    local world_ok, world_err = apply_world(true)
    if deps.is_world_ready() and deps.get_cloth_ready() and game.photo and game.photo.reset_cloth then
      local ok, res, why = pcall(game.photo.reset_cloth)
      if not ok or not res then
        local err = ok and why or res
        log_cloth_err("reset_cloth", err)
        return false, err
      end
    end
    return world_ok, world_err
  end

  local function build_ui(target_wp)
    if target_wp then wp = target_wp end
    w = {}
    wp:section(tr("sec.wind"), false)
    w.status = wp:text(tr("st.wind_init"))
    -- World wind scale is a separate BSX capability from native cloth.
    if is_server_enabled() then
      w.wscale = wp:slider(tr("sl.w_scl"), 0.0, 5.0, CL.world_scale, function(v)
        if suppress or deps.is_suppressed() then return end; CL.world_scale = round2(clamp(v, 0.0, 5.0))
        apply_world(true)
      end)
    else
      wp:text(clamp_text(tr("st.need_server")))
    end
    if not deps.get_cloth_ready() then
      update_status()
      wp:end_section()
      return
    end
    w.freeze = wp:checkbox(tr("cb.c_frz"), CL.freeze, function(on)
      if suppress or deps.is_suppressed() then return end; CL.freeze = (on == true); push_cloth(false); update_status()
    end)
    wp:same_line()
    w.wind_ov = wp:checkbox(tr("cb.w_ov"), CL.wind_ov, function(on)
      if suppress or deps.is_suppressed() then return end; CL.wind_ov = (on == true)
      apply_world(false); push_cloth(false); update_status()
    end)
    w.dir = wp:slider(tr("sl.w_dir"), 0.0, 360.0, CL.dir, function(v)
      if suppress or deps.is_suppressed() then return end; CL.dir = round1(clamp(v, 0.0, 360.0))
      apply_world(false); push_cloth(false); update_status()
    end)
    w.spd = wp:slider(tr("sl.w_spd"), 0.0, 50.0, CL.speed, function(v)
      if suppress or deps.is_suppressed() then return end; CL.speed = round1(clamp(v, 0.0, 50.0))
      apply_world(false); push_cloth(false); update_status()
    end)
    w.lift = wp:slider(tr("sl.w_lft"), -20.0, 20.0, CL.lift, function(v)
      if suppress or deps.is_suppressed() then return end; CL.lift = round1(clamp(v, -20.0, 20.0)); push_cloth(false)
    end)
    w.grav_ov = wp:checkbox(tr("cb.c_grv"), CL.grav_ov, function(on)
      if suppress or deps.is_suppressed() then return end; CL.grav_ov = (on == true); push_cloth(false)
    end)
    w.grav_scale = wp:slider(tr("sl.c_grv"), -5.0, 5.0, CL.grav_scale, function(v)
      if suppress or deps.is_suppressed() then return end; CL.grav_scale = round2(clamp(v, -5.0, 5.0)); push_cloth(false)
    end)
    wp:separator()
    wp:button(tr("btn.w_calm"), function() apply_preset("calm", "btn.w_calm") end)
    wp:same_line()
    wp:button(tr("btn.w_hero"), function() apply_preset("heroic", "btn.w_hero") end)
    wp:same_line()
    wp:button(tr("btn.w_zero"), function() apply_preset("zerog", "btn.w_zero") end)
    wp:same_line()
    wp:button(tr("btn.w_frz"), function() apply_preset("freeze", "btn.w_frz") end)
    wp:button(tr("btn.c_rst"), function()
      CL.reset_seq = CL.reset_seq + 1
      if push_cloth(true) then deps.toast(tr("toast.c_rst"), "info") end
    end)
    wp:same_line()
    wp:button(tr("btn.wc_rst"), function()
      if reset(true) then deps.toast(tr("toast.wc_rst"), "info") end
    end)
    wp:end_section()
    sync_widgets()
  end

  build_ui(wp)

  return {
    CL = CL,
    build_ui = build_ui,
    push_cloth = push_cloth,
    update_status = update_status,
    reset = reset,
    on_world_ready = function()
      if CL.scale_pushed then return apply_world(true) end
      return true
    end,
    has_override = function()
      return CL.freeze or CL.wind_ov or CL.grav_ov or math.abs(CL.world_scale - 1.0) >= 0.005 or CL.scale_pushed
    end,
    import_tbl = function(cl)
      if type(cl) ~= "table" then return end
      if is_server_enabled() and type(cl.world_scale) == "number" then CL.world_scale = round2(clamp(cl.world_scale, 0.0, 5.0)) end
      if not deps.get_cloth_ready() then
        sync_widgets()
        return apply_world(true)
      end
      if type(cl.freeze) == "boolean" then CL.freeze = cl.freeze end
      if type(cl.wind_ov) == "boolean" then CL.wind_ov = cl.wind_ov end
      if type(cl.dir) == "number" then CL.dir = round1(clamp(cl.dir, 0.0, 360.0)) end
      if type(cl.speed) == "number" then CL.speed = round1(clamp(cl.speed, 0.0, 50.0)) end
      if type(cl.lift) == "number" then CL.lift = round1(clamp(cl.lift, -20.0, 20.0)) end
      if type(cl.grav_ov) == "boolean" then CL.grav_ov = cl.grav_ov end
      if type(cl.grav_scale) == "number" then CL.grav_scale = round2(clamp(cl.grav_scale, -5.0, 5.0)) end
      sync_widgets()
      local ok, why = apply_world(true)
      local cloth_ok, cloth_err = push_cloth(false)
      return ok and cloth_ok, why or cloth_err
    end,
  }
end

return M
