-- Studio Lights section (3 independent movable lights, Point + Softbox).
-- Pushes light state directly via native game.photo.set_light / set_lantern_suppressed.

local M = {}

local LIGHT_NAMES = { "Light 1 (Key)", "Light 2 (Fill)", "Light 3 (Rim)" }
local KIND_NAMES = { "Point Light", "Softbox Rect", "Softbox Disk", "Tube Light", "Sphere Light" }
local MOOD_NAMES = {
  "Custom", "Warm Candle (2400K)", "Golden Hour (3500K)", "Neutral Studio (5600K)",
  "Cool Moonlight (8000K)", "Crimson Rim", "Cyan Neon", "Emerald Glow",
}
local MOOD_VALS = {
  [2] = { k = 2400 },
  [3] = { k = 3500 },
  [4] = { k = 5600 },
  [5] = { k = 8000 },
  [6] = { r = 255, g = 48,  b = 72 },
  [7] = { r = 40,  g = 225, b = 255 },
  [8] = { r = 64,  g = 245, b = 150 },
}

local deg2rad = math.pi / 180.0
local rad2deg = 180.0 / math.pi

local function clamp(v, lo, hi)
  if type(v) ~= "number" or v ~= v then return lo end
  if v < lo then return lo elseif v > hi then return hi end
  return v
end
local function round1(v) return math.floor(v * 10.0 + 0.5) / 10.0 end
local function round2(v) return math.floor(v * 100.0 + 0.5) / 100.0 end

function M.kelvin_to_rgb(kelvin)
  local t = clamp(kelvin, 1000.0, 40000.0) / 100.0
  local r, g, b
  if t <= 66.0 then
    r = 255.0
    g = 99.4708025861 * math.log(t) - 161.1195681661
    if t <= 19.0 then b = 0.0 else b = 138.5177312231 * math.log(t - 10.0) - 305.0447927307 end
  else
    r = 329.698727446 * ((t - 60.0) ^ -0.1332047592)
    g = 288.1221695283 * ((t - 60.0) ^ -0.0755148492)
    b = 255.0
  end
  return math.floor(clamp(r, 0, 255) + 0.5), math.floor(clamp(g, 0, 255) + 0.5), math.floor(clamp(b, 0, 255) + 0.5)
end

local function make_default_light(idx)
  local r, g, b = M.kelvin_to_rgb(5600)
  local def_yaws = { 25.0, -35.0, 150.0 }
  return {
    enabled = false, kind = 0, mood = 4,
    pos = { 0.0, 0.0, 0.0 }, anchor = { 0.0, 0.0, 0.0 }, off = { 0.0, 0.0, 0.0 }, has_pos = false,
    r = r, g = g, b = b, kelvin = 5600,
    intensity = 15.0, range = 12.0, soft_width = 1.2, height = 0.8,
    yaw = def_yaws[idx] or 0.0, pitch = -20.0, two_side = true,
  }
end

local S = {
  bsx = nil, game = nil, gmath = nil, ctx = nil,
  panel = nil, use_sec = false, T = nil, W = {}, suppress = false,
  show_handles = false, disable_lantern = false, active_idx = 1,
  lights = { make_default_light(1), make_default_light(2), make_default_light(3) },
  hover_idx = 0, hover_axis = 0, drag = nil, prev_mleft = false,
  native_lights_pushed = { false, false, false }, native_lantern_pushed = false,
  err_logged = {},
}

local function tr(k, vars)
  if S.T then return S.T(k, vars) end
  return tostring(k)
end

local function tr_list(keys, fallback)
  if S.T and S.T.list then return S.T.list(keys) end
  return fallback
end

local function world_ready()
  return S.ctx and S.ctx.is_world_ready and S.ctx.is_world_ready() or false
end

local function toast(msg, lvl)
  if S.ctx and S.ctx.toast then S.ctx.toast(msg, lvl) end
end

local function log_photo_err(tag, why)
  local msg = (why ~= nil and tostring(why) ~= "") and tostring(why) or "unknown error"
  local key = tostring(tag) .. ":" .. msg
  if not S.err_logged[key] then
    S.err_logged[key] = true
    if S.bsx and S.bsx.log then
      S.bsx.log("photo_studio_pose [" .. tostring(tag) .. "] failed: " .. msg)
    end
  end
  toast(tostring(tag) .. ": " .. msg, "warn")
end

local function push_light_native(idx)
  if not (world_ready() and S.game and S.game.photo and S.game.photo.set_light) then return end
  local l = S.lights[idx]
  if not l then return end
  if not l.enabled and not S.native_lights_pushed[idx] then return end
  local ok, res, why = pcall(S.game.photo.set_light, idx, {
    enabled = l.enabled == true,
    kind = math.floor(clamp(l.kind, 0, 4)),
    pos = { l.pos[1], l.pos[2], l.pos[3] },
    r = math.floor(clamp(l.r, 0, 255) + 0.5),
    g = math.floor(clamp(l.g, 0, 255) + 0.5),
    b = math.floor(clamp(l.b, 0, 255) + 0.5),
    intensity = clamp(l.intensity, 0.0, 150.0),
    range = clamp(l.range, 0.5, 50.0),
    softness = clamp(l.soft_width, 0.01, 3.0),
    width = clamp(l.soft_width, 0.05, 6.0),
    height = clamp(l.height, 0.10, 6.0),
    yaw = clamp(l.yaw, -180.0, 180.0),
    pitch = clamp(l.pitch, -89.0, 89.0),
    two_side = l.two_side == true,
  })
  if not ok then
    log_photo_err("set_light", res)
  elseif not res then
    log_photo_err("set_light", why)
  else
    S.native_lights_pushed[idx] = l.enabled == true
  end
end

local function push_lantern_native()
  if not (world_ready() and S.game and S.game.photo and S.game.photo.set_lantern_suppressed) then return end
  if not S.disable_lantern and not S.native_lantern_pushed then return end
  local ok, res, why = pcall(S.game.photo.set_lantern_suppressed, S.disable_lantern == true)
  if not ok then
    log_photo_err("set_lantern_suppressed", res)
  elseif not res then
    log_photo_err("set_lantern_suppressed", why)
  else
    S.native_lantern_pushed = S.disable_lantern
  end
end

local function rgb_hex(r, g, b)
  return string.format("#%02X%02X%02XFF", math.floor(clamp(r, 0, 255) + 0.5), math.floor(clamp(g, 0, 255) + 0.5), math.floor(clamp(b, 0, 255) + 0.5))
end

function M.format_wire(idx, l)
  local name = S.T and tr("lslot." .. idx) or LIGHT_NAMES[idx]
  if not l or not l.enabled then return name .. " · " .. (S.T and tr("state.off") or "OFF") end
  local kind = math.floor(clamp(l.kind, 0, 4))
  local kind_label = S.T and tr("lkind." .. kind) or KIND_NAMES[kind + 1]
  return string.format("%s · %s · %.1f / %.1f m", name, kind_label, clamp(l.intensity, 0.0, 150.0), clamp(l.range, 0.5, 50.0))
end

local function update_wire(idx)
  push_light_native(idx)
  local wire = M.format_wire(idx, S.lights[idx])
  if not S.panel then return end
  local wid = S.W["l" .. tostring(idx)]
  if wid then S.panel:set_text(wid, wire) end
end

local function update_all_wires()
  for i = 1, 3 do update_wire(i) end
end

function M.on_world_ready()
  update_all_wires()
  push_lantern_native()
end

function M.set_translator(t)
  S.T = t
end

local function sync_widgets()
  if not S.panel then return end
  local l = S.lights[S.active_idx]
  local W, p = S.W, S.panel
  S.suppress = true
  p:set_value(W.show_handles, S.show_handles)
  p:set_value(W.disable_lantern, S.disable_lantern)
  p:set_value(W.active_combo, S.active_idx)
  p:set_value(W.enabled, l.enabled)
  p:set_value(W.kind, math.floor(clamp(l.kind, 0, 4)) + 1)
  p:set_value(W.mood, l.mood)
  p:set_value(W.intensity, l.intensity)
  p:set_value(W.range, l.range)
  p:set_value(W.soft_width, l.soft_width)
  p:set_value(W.height, l.height)
  p:set_value(W.color, rgb_hex(l.r, l.g, l.b))
  p:set_value(W.kelvin, l.kelvin)
  p:set_value(W.yaw, l.yaw)
  p:set_value(W.pitch, l.pitch)
  p:set_value(W.two_side, l.two_side)
  p:set_value(W.off_x, clamp(l.off[1], -10.0, 10.0))
  p:set_value(W.off_y, clamp(l.off[2], -5.0, 10.0))
  p:set_value(W.off_z, clamp(l.off[3], -10.0, 10.0))
  S.suppress = false
end

local function cam_basis_horiz()
  local cp = (world_ready() and S.game.camera and S.game.camera.pose) and S.game.camera.pose() or nil
  local pp = (world_ready() and S.game.player_position) and S.game.player_position() or nil
  local fwd, right = { 0.0, 0.0, -1.0 }, { 1.0, 0.0, 0.0 }
  if cp then
    fwd = S.gmath.norm({ cp.fwd_x or 0.0, 0.0, cp.fwd_z or -1.0 }, fwd)
    right = S.gmath.norm({ cp.right_x or 1.0, 0.0, cp.right_z or 0.0 }, right)
  end
  return pp, cp, fwd, right
end

function M.aim_from_to(src, dst)
  local d = S.gmath.sub(dst, src)
  local l = S.gmath.len(d)
  if l < 1e-4 then return 0.0, 0.0 end
  local u = { d[1] / l, d[2] / l, d[3] / l }
  local pitch = clamp(math.asin(clamp(u[2], -1.0, 1.0)) * rad2deg, -89.0, 89.0)
  local yaw = clamp(math.atan2(u[1], u[3]) * rad2deg, -180.0, 180.0)
  return round1(yaw), round1(pitch)
end

local function aim_light_at_kliff(l)
  local pp, cp = cam_basis_horiz()
  local tgt
  if pp then
    tgt = { pp.x, pp.y + 1.35, pp.z }
  elseif cp then
    tgt = { cp.x + (cp.fwd_x or 0) * 3.0, cp.y + (cp.fwd_y or 0) * 3.0, cp.z + (cp.fwd_z or -1) * 3.0 }
  else
    tgt = { 0.0, 1.35, 0.0 }
  end
  l.yaw, l.pitch = M.aim_from_to(l.pos, tgt)
end

local function set_light_anchor(l, x, y, z)
  l.pos = { x, y, z }
  l.anchor = { x, y, z }
  l.off = { 0.0, 0.0, 0.0 }
  l.has_pos = true
end

local function place_at_kliff(idx)
  local l = S.lights[idx]
  local pp, cp, fwd, right = cam_basis_horiz()
  if pp then
    local side = (idx == 2) and -1.5 or 1.4
    local back = (idx == 3) and 1.6 or -1.6
    local lift = (idx == 2) and 1.3 or 1.8
    set_light_anchor(l, pp.x + fwd[1] * back + right[1] * side, pp.y + lift, pp.z + fwd[3] * back + right[3] * side)
  elseif cp then
    set_light_anchor(l, cp.x + (cp.fwd_x or 0) * 1.8, cp.y + (cp.fwd_y or 0) * 1.8, cp.z + (cp.fwd_z or -1) * 1.8)
  else
    set_light_anchor(l, 1.2, 1.8, 1.5)
  end
  l.enabled = true
  aim_light_at_kliff(l)
end

local function place_at_camera(idx)
  local l = S.lights[idx]
  local _, cp = cam_basis_horiz()
  if cp then
    set_light_anchor(l, cp.x + (cp.fwd_x or 0) * 1.2, cp.y + (cp.fwd_y or 0) * 1.2, cp.z + (cp.fwd_z or -1) * 1.2)
  else
    place_at_kliff(idx); return
  end
  l.enabled = true
  aim_light_at_kliff(l)
end

local function apply_three_point_rig()
  local pp, cp, fwd, right = cam_basis_horiz()
  local bx, by, bz = 0.0, 0.0, 0.0
  if pp then bx, by, bz = pp.x, pp.y, pp.z
  elseif cp then bx, by, bz = cp.x + (cp.fwd_x or 0) * 2.5, (cp.y + (cp.fwd_y or 0) * 2.5) - 1.2, cp.z + (cp.fwd_z or -1) * 2.5 end

  local specs = {
    { kind = 1, k = 3600, inten = 28.0, rng = 14.0, sw = 1.4, h = 1.0, back = -1.8, side =  1.6, lift = 2.0 },
    { kind = 0, k = 7200, inten = 9.0,  rng = 12.0, sw = 0.25, h = 0.8, back = -1.8, side = -1.7, lift = 1.3 },
    { kind = 0, k = 5600, inten = 24.0, rng = 12.0, sw = 0.20, h = 0.8, back =  1.6, side = -1.1, lift = 2.1 },
  }
  for i = 1, 3 do
    local sp, l = specs[i], S.lights[i]
    l.enabled, l.kind, l.mood = true, sp.kind, 1
    l.kelvin = sp.k
    l.r, l.g, l.b = M.kelvin_to_rgb(sp.k)
    l.intensity, l.range, l.soft_width, l.height, l.two_side = sp.inten, sp.rng, sp.sw, sp.h, true
    set_light_anchor(l, bx + fwd[1] * sp.back + right[1] * sp.side, by + sp.lift, bz + fwd[3] * sp.back + right[3] * sp.side)
    aim_light_at_kliff(l)
  end
  S.show_handles = true
  sync_widgets(); update_all_wires()
  toast(tr("toast.l_rig"), "info")
end

function M.is_visible()
  if not S.show_handles then return false end
  for i = 1, 3 do if S.lights[i].enabled then return true end end
  return false
end

local function reset_controls()
  S.drag, S.hover_idx, S.hover_axis, S.prev_mleft = nil, 0, 0, false
  S.show_handles, S.disable_lantern, S.active_idx = false, false, 1
  for i = 1, 3 do S.lights[i] = make_default_light(i) end
  sync_widgets()
end

function M.reset_all()
  reset_controls()
  update_all_wires()
  push_lantern_native()
end

function M.reset_on_world_leave()
  -- The host has already released its overrides. Do not reacquire its hooks.
  reset_controls()
  S.native_lights_pushed = { false, false, false }
  S.native_lantern_pushed = false
  S.err_logged = {}
  if S.panel then
    for i = 1, 3 do S.panel:set_text(S.W["l" .. i], M.format_wire(i, S.lights[i])) end
  end
end

local GIZMO_AXES = {
  { dir = { 1.0, 0.0, 0.0 }, col = "#EF4444FF", label = "X" },
  { dir = { 0.0, 1.0, 0.0 }, col = "#22C55EFF", label = "Y" },
  { dir = { 0.0, 0.0, 1.0 }, col = "#3B82F6FF", label = "Z" },
}

local function point_seg_dist2d(px, py, ax, ay, bx, by)
  local vx, vy = bx - ax, by - ay
  local len2 = vx * vx + vy * vy
  if len2 < 1e-6 then return math.sqrt((px - ax)^2 + (py - ay)^2) end
  local t = clamp(((px - ax) * vx + (py - ay) * vy) / len2, 0.0, 1.0)
  local cx, cy = ax + vx * t, ay + vy * t
  return math.sqrt((px - cx)^2 + (py - cy)^2)
end

local function ray_axis_param(ro, rd, origin, axis_dir)
  local w0 = S.gmath.sub(origin, ro)
  local a = S.gmath.dot(rd, rd)
  local b = S.gmath.dot(rd, axis_dir)
  local c = S.gmath.dot(axis_dir, axis_dir)
  local d = S.gmath.dot(rd, w0)
  local e = S.gmath.dot(axis_dir, w0)
  local denom = a * c - b * b
  if denom < 1e-4 then return nil end
  return (b * d - a * e) / denom
end

function M.step_canvas(mouse, w2s, cam_pose, unproj, draw_api, is_world_ready, sens)
  if not M.is_visible() then
    local rel = (S.drag ~= nil)
    S.drag, S.hover_idx, S.hover_axis, S.prev_mleft = nil, 0, 0, false
    return { dragging = false, consumed_click = false, started = false, released = rel }
  end

  local proj = {}
  local axis_tips = {}
  local arm_len = 0.75
  if is_world_ready and w2s then
    for i = 1, 3 do
      local l = S.lights[i]
      if l.enabled then
        local sp = w2s(l.pos[1], l.pos[2], l.pos[3])
        if sp and sp.visible then proj[i] = sp end
      end
    end
    local al = S.lights[S.active_idx]
    if al and al.enabled then
      if cam_pose and cam_pose.x then
        local cd = S.gmath.len({ al.pos[1] - cam_pose.x, al.pos[2] - cam_pose.y, al.pos[3] - cam_pose.z })
        arm_len = clamp(cd * 0.16, 0.35, 1.80)
      end
      for a = 1, 3 do
        local ax = GIZMO_AXES[a].dir
        local tip = S.gmath.add_scaled(al.pos, ax, arm_len)
        local tsp = w2s(tip[1], tip[2], tip[3])
        if tsp and tsp.visible then axis_tips[a] = tsp end
      end
    end
  end

  local mx, my = mouse and mouse.x or -9999, mouse and mouse.y or -9999
  local mleft = (mouse and mouse.left == true) or false
  local can_pick = mouse and mouse.focused and not mouse.ui_hovered
  local started, released = false, false

  if S.drag == nil then
    local best, best_axis, bd = 0, 0, 18.0
    if can_pick then
      for i = 1, 3 do
        local sp = proj[i]
        if sp and sp.on_screen then
          local d = math.sqrt((mx - sp.x)^2 + (my - sp.y)^2)
          if d < bd then bd = d; best = i; best_axis = 0 end
        end
      end
      if best == 0 and proj[S.active_idx] and proj[S.active_idx].on_screen then
        local sp0 = proj[S.active_idx]
        local abd = 14.0
        for a = 1, 3 do
          local tsp = axis_tips[a]
          if tsp and tsp.on_screen then
            local ds = point_seg_dist2d(mx, my, sp0.x, sp0.y, tsp.x, tsp.y)
            local dt = math.sqrt((mx - tsp.x)^2 + (my - tsp.y)^2)
            local dist = (dt <= 18.0) and math.min(ds, dt * 0.75) or ds
            if dist < abd then
              abd = dist; best = S.active_idx; best_axis = a
            end
          end
        end
      end
    end
    S.hover_idx = best
    S.hover_axis = best_axis
  end

  if S.drag ~= nil then
    if not mleft then
      S.drag = nil; released = true
    else
      local d = S.drag
      local l = S.lights[d.idx]
      local dx, dy = mx - d.last_mx, my - d.last_my
      d.last_mx, d.last_my = mx, my
      local shift_down = (mouse and mouse.shift == true)
      local alt_down = (mouse and mouse.alt == true)
      local fine = alt_down and 0.25 or 1.0
      local scale = clamp(sens or 0.75, 0.10, 2.00) * fine
      local fwd = cam_pose and S.gmath.norm({ cam_pose.fwd_x, cam_pose.fwd_y, cam_pose.fwd_z }) or d.plane_n
      local right = cam_pose and S.gmath.norm({ cam_pose.right_x, cam_pose.right_y, cam_pose.right_z }) or { 1, 0, 0 }
      local up = cam_pose and S.gmath.norm({ cam_pose.up_x, cam_pose.up_y, cam_pose.up_z }) or { 0, 1, 0 }
      local ray = unproj and unproj(mx, my) or nil

      if d.axis and d.axis > 0 then
        local moved = false
        if ray and d.axis_t0 ~= nil then
          local t = ray_axis_param({ ray.ox, ray.oy, ray.oz }, { ray.dx, ray.dy, ray.dz }, d.start_pos, d.axis_dir)
          if t ~= nil then
            local dt = clamp((t - d.axis_t0) * fine, -25.0, 25.0)
            l.pos = S.gmath.add_scaled(d.start_pos, d.axis_dir, dt)
            moved = true
          end
        end
        if not moved and d.sdir_len and d.sdir_len > 1.0 then
          local px_delta = dx * d.sdir_x + dy * d.sdir_y
          local m_delta = (px_delta / d.px_per_m) * fine
          l.pos = S.gmath.add_scaled(l.pos, d.axis_dir, m_delta)
        end
      elseif shift_down then
        if math.abs(dy) >= 0.01 then
          l.pos = S.gmath.add_scaled(l.pos, fwd, -dy * 0.008 * scale)
          d.plane_o = { l.pos[1], l.pos[2], l.pos[3] }
        end
        d.prev_shift = true
      else
        local moved = false
        if ray then
          local h = S.gmath.ray_plane_intersect({ ray.ox, ray.oy, ray.oz }, { ray.dx, ray.dy, ray.dz }, d.plane_o, d.plane_n)
          if h then
            if d.prev_shift then d.prev_hit = h end
            local delta = S.gmath.sub(h, d.prev_hit)
            d.prev_hit = h
            if S.gmath.len(delta) >= 1e-5 then
              l.pos = S.gmath.add_scaled(l.pos, delta, fine)
              moved = true
            end
          end
        end
        if not moved and (math.abs(dx) >= 0.1 or math.abs(dy) >= 0.1) then
          local sv = 0.006 * scale
          l.pos = S.gmath.add_scaled(S.gmath.add_scaled(l.pos, right, dx * sv), up, -dy * sv)
        end
        d.prev_shift = false
      end

      local ox, oy, oz = l.pos[1] - l.anchor[1], l.pos[2] - l.anchor[2], l.pos[3] - l.anchor[3]
      if math.abs(ox) > 10.0 or oy < -5.0 or oy > 10.0 or math.abs(oz) > 10.0 then
        l.anchor = { l.pos[1], l.pos[2], l.pos[3] }
        l.off = { 0.0, 0.0, 0.0 }
      else
        l.off = { round2(ox), round2(oy), round2(oz) }
      end
      if S.active_idx == d.idx then sync_widgets() end
      update_wire(d.idx)
    end
  elseif can_pick and mleft and not S.prev_mleft and S.hover_idx > 0 then
    local idx = S.hover_idx
    local axis = S.hover_axis or 0
    local l = S.lights[idx]
    S.active_idx = idx
    sync_widgets()
    local fwd = cam_pose and S.gmath.norm({ cam_pose.fwd_x, cam_pose.fwd_y, cam_pose.fwd_z }) or { 0, 0, -1 }
    local origin = { l.pos[1], l.pos[2], l.pos[3] }
    local ray = unproj and unproj(mx, my) or nil
    if axis > 0 then
      local axis_dir = GIZMO_AXES[axis].dir
      local axis_t0 = ray and ray_axis_param({ ray.ox, ray.oy, ray.oz }, { ray.dx, ray.dy, ray.dz }, origin, axis_dir) or nil
      local sp0, tsp = proj[idx], axis_tips[axis]
      local sdx, sdy, slen = 0.0, 0.0, 0.0
      if sp0 and tsp then
        sdx, sdy = tsp.x - sp0.x, tsp.y - sp0.y
        slen = math.sqrt(sdx * sdx + sdy * sdy)
        if slen > 1.0 then sdx, sdy = sdx / slen, sdy / slen end
      end
      local px_per_m = (arm_len > 1e-4 and slen > 1.0) and (slen / arm_len) or 60.0
      S.drag = {
        idx = idx, axis = axis, axis_dir = axis_dir, start_pos = origin, axis_t0 = axis_t0,
        sdir_x = sdx, sdir_y = sdy, sdir_len = slen, px_per_m = px_per_m,
        plane_o = origin, plane_n = fwd, prev_hit = origin, prev_shift = false, last_mx = mx, last_my = my,
      }
    else
      local prev_hit = origin
      if ray then
        local h = S.gmath.ray_plane_intersect({ ray.ox, ray.oy, ray.oz }, { ray.dx, ray.dy, ray.dz }, origin, fwd)
        if h then prev_hit = h end
      end
      S.drag = {
        idx = idx, axis = 0, plane_o = origin, plane_n = fwd, prev_hit = prev_hit,
        prev_shift = false, last_mx = mx, last_my = my,
      }
    end
    if S.ctx.acquire_capture and not S.ctx.acquire_capture() then
      S.drag = nil
    else
      started = true
    end
  end
  S.prev_mleft = mleft

  if draw_api then
    for i = 1, 3 do
      local l, sp = S.lights[i], proj[i]
      if l.enabled then
        local is_active_light = (i == S.active_idx)
        local active_axis = (S.drag and S.drag.idx == i and S.drag.axis) or ((S.hover_idx == i) and S.hover_axis or 0)
        local center_hi = (S.hover_idx == i and active_axis == 0) or (S.drag and S.drag.idx == i and (S.drag.axis or 0) == 0)
        local axis_hi = (active_axis and active_axis > 0)
        local col = center_hi and "#FBBF24FF" or rgb_hex(l.r, l.g, l.b)
        if l.kind >= 1 and draw_api.world_line then
          local yr = clamp(l.yaw, -180.0, 180.0) * deg2rad
          local pr = clamp(l.pitch, -89.0, 89.0) * deg2rad
          local cp = math.cos(pr)
          local dir = S.gmath.norm({ math.sin(yr) * cp, math.sin(pr), math.cos(yr) * cp }, { 0.0, 0.0, 1.0 })
          local wup = (math.abs(dir[2]) > 0.99) and { 0.0, 0.0, 1.0 } or { 0.0, 1.0, 0.0 }
          local right = S.gmath.norm(S.gmath.cross(wup, dir), { 1.0, 0.0, 0.0 })
          local up = S.gmath.norm(S.gmath.cross(dir, right), { 0.0, 1.0, 0.0 })
          local w = clamp(l.soft_width, 0.10, 6.0)
          local h = clamp(l.height, 0.10, 6.0)
          local tip = S.gmath.add_scaled(l.pos, dir, 0.6)
          draw_api.world_line(l.pos[1], l.pos[2], l.pos[3], tip[1], tip[2], tip[3], col, 2.5)

          if l.kind == 1 then
            local hw, hh = 0.5 * w, 0.5 * h
            local function pt_off(u, v)
              local p = S.gmath.add_scaled(l.pos, right, u)
              return S.gmath.add_scaled(p, up, v)
            end
            local c1, c2, c3, c4 = pt_off(-hw, -hh), pt_off(hw, -hh), pt_off(hw, hh), pt_off(-hw, hh)
            draw_api.world_line(c1[1], c1[2], c1[3], c2[1], c2[2], c2[3], col, 1.6)
            draw_api.world_line(c2[1], c2[2], c2[3], c3[1], c3[2], c3[3], col, 1.6)
            draw_api.world_line(c3[1], c3[2], c3[3], c4[1], c4[2], c4[3], col, 1.6)
            draw_api.world_line(c4[1], c4[2], c4[3], c1[1], c1[2], c1[3], col, 1.6)
          elseif l.kind == 2 then
            local rx, ry, segs = 0.5 * w, 0.5 * h, 8
            local prev = S.gmath.add_scaled(l.pos, right, rx)
            for s = 1, segs do
              local a = (s / segs) * (2.0 * math.pi)
              local p = S.gmath.add_scaled(l.pos, right, rx * math.cos(a))
              p = S.gmath.add_scaled(p, up, ry * math.sin(a))
              draw_api.world_line(prev[1], prev[2], prev[3], p[1], p[2], p[3], col, 1.6)
              prev = p
            end
          elseif l.kind == 3 then
            local axis = (w >= h) and right or up
            local ortho = (w >= h) and up or right
            local hl = 0.5 * math.max(w, h)
            local p0 = S.gmath.add_scaled(l.pos, axis, -hl)
            local p1 = S.gmath.add_scaled(l.pos, axis, hl)
            draw_api.world_line(p0[1], p0[2], p0[3], p1[1], p1[2], p1[3], col, 2.2)
            local tick = 0.08
            local t0a, t0b = S.gmath.add_scaled(p0, ortho, -tick), S.gmath.add_scaled(p0, ortho, tick)
            local t1a, t1b = S.gmath.add_scaled(p1, ortho, -tick), S.gmath.add_scaled(p1, ortho, tick)
            draw_api.world_line(t0a[1], t0a[2], t0a[3], t0b[1], t0b[2], t0b[3], col, 1.6)
            draw_api.world_line(t1a[1], t1a[2], t1a[3], t1b[1], t1b[2], t1b[3], col, 1.6)
          elseif l.kind == 4 then
            local rad = 0.35 * w
            local axes = { right, up, dir }
            for ai = 1, 3 do
              local ax = axes[ai]
              local p0 = S.gmath.add_scaled(l.pos, ax, -rad)
              local p1 = S.gmath.add_scaled(l.pos, ax, rad)
              draw_api.world_line(p0[1], p0[2], p0[3], p1[1], p1[2], p1[3], col, 1.6)
            end
          end
        end
        if is_active_light and draw_api.world_line then
          for a = 1, 3 do
            local ax = GIZMO_AXES[a]
            local ahi = (active_axis == a)
            local acol = ahi and "#FBBF24FF" or ax.col
            local tip = S.gmath.add_scaled(l.pos, ax.dir, arm_len)
            draw_api.world_line(l.pos[1], l.pos[2], l.pos[3], tip[1], tip[2], tip[3], acol, ahi and 3.6 or 2.4)
            local tsp = axis_tips[a]
            if tsp and tsp.on_screen then
              if draw_api.circle then
                draw_api.circle(tsp.x, tsp.y, ahi and 7.0 or 5.5, acol, true)
              end
              if draw_api.text then
                draw_api.text(tsp.x + 8, tsp.y - 7, ax.label, acol, 0.95, "bold", "outline")
              end
            end
          end
        end
        if sp and sp.on_screen then
          if draw_api.circle then
            draw_api.circle(sp.x, sp.y, center_hi and 13.0 or 11.0, col, false)
            draw_api.circle(sp.x, sp.y, 5.5, col, true)
          end
          if draw_api.text then
            draw_api.text(sp.x + 14, sp.y - 10, tr("lslot." .. i), col, 1.0, "bold", "outline")
            if axis_hi then
              draw_api.text(sp.x + 14, sp.y + 8, tr("drag.axis", { axis = GIZMO_AXES[active_axis].label }), "#FFFFFFDD", 0.9, "default", "outline")
            elseif center_hi then
              draw_api.text(sp.x + 14, sp.y + 8, tr("drag.free"), "#FFFFFFDD", 0.9, "default", "outline")
            end
          end
        end
      end
    end
  end

  local dragging = (S.drag ~= nil)
  return { dragging = dragging, consumed_click = dragging or (S.hover_idx > 0), started = started, released = released }
end

function M.build_ui(target_panel)
  if target_panel == false then S.panel, S.W = nil, {}; return end
  if target_panel then S.panel = target_panel end
  local lp = S.panel
  if not lp then return end
  local use_sec = S.use_sec
  S.W = {}
  local W = S.W

  local light_names = tr_list({ "lslot.1", "lslot.2", "lslot.3" }, LIGHT_NAMES)
  local kind_names = tr_list({ "lkind.0", "lkind.1", "lkind.2", "lkind.3", "lkind.4" }, KIND_NAMES)
  local mood_names = tr_list({ "mood.1", "mood.2", "mood.3", "mood.4", "mood.5", "mood.6", "mood.7", "mood.8" }, MOOD_NAMES)

  if use_sec then lp:section(tr("sec.lights"), true) end
  for i = 1, 3 do W["l" .. i] = lp:text(M.format_wire(i, S.lights[i])) end
  W.show_handles = lp:checkbox(tr("cb.l_giz"), S.show_handles, function(on)
    if S.suppress then return end
    S.show_handles = (on == true)
  end)
  lp:same_line()
  W.disable_lantern = lp:checkbox(tr("cb.l_lan"), S.disable_lantern, function(on)
    if S.suppress then return end
    S.disable_lantern = (on == true)
    push_lantern_native()
  end)
  W.active_combo = lp:combo(tr("c.l_act"), light_names, S.active_idx, function(idx)
    if S.suppress then return end
    S.active_idx = idx; sync_widgets()
  end)
  W.enabled = lp:checkbox(tr("cb.l_en"), false, function(on)
    if S.suppress then return end
    local l = S.lights[S.active_idx]
    l.enabled = (on == true)
    if l.enabled then
      if not l.has_pos then place_at_kliff(S.active_idx) end
      if not S.show_handles then S.show_handles = true; S.suppress = true; lp:set_value(W.show_handles, true); S.suppress = false end
    end
    update_wire(S.active_idx)
  end)
  W.kind = lp:combo(tr("c.l_knd"), kind_names, 1, function(idx)
    if S.suppress then return end
    S.lights[S.active_idx].kind = idx - 1; update_wire(S.active_idx)
  end)
  W.mood = lp:combo(tr("c.l_mood"), mood_names, 4, function(idx)
    if S.suppress then return end
    local l = S.lights[S.active_idx]
    l.mood = idx
    local mv = MOOD_VALS[idx]
    if mv then
      if mv.k then l.kelvin = mv.k; l.r, l.g, l.b = M.kelvin_to_rgb(mv.k)
      else l.r, l.g, l.b = mv.r, mv.g, mv.b end
      sync_widgets(); update_wire(S.active_idx)
    end
  end)
  W.intensity = lp:slider(tr("sl.l_int"), 0.0, 150.0, 15.0, function(v)
    if S.suppress then return end
    S.lights[S.active_idx].intensity = round2(clamp(v, 0.0, 150.0)); update_wire(S.active_idx)
  end)
  W.range = lp:slider(tr("sl.l_rng"), 0.5, 50.0, 12.0, function(v)
    if S.suppress then return end
    S.lights[S.active_idx].range = round2(clamp(v, 0.5, 50.0)); update_wire(S.active_idx)
  end)
  W.soft_width = lp:slider(tr("sl.l_sw"), 0.05, 6.0, 1.2, function(v)
    if S.suppress then return end
    S.lights[S.active_idx].soft_width = round2(clamp(v, 0.05, 6.0)); update_wire(S.active_idx)
  end)
  W.height = lp:slider(tr("sl.l_h"), 0.10, 6.0, 0.8, function(v)
    if S.suppress then return end
    S.lights[S.active_idx].height = round2(clamp(v, 0.10, 6.0)); update_wire(S.active_idx)
  end)
  W.color = lp:color(tr("col.l"), rgb_hex(255, 239, 225), function(col)
    if S.suppress or type(col) ~= "table" then return end
    local l = S.lights[S.active_idx]
    l.r = math.floor(clamp((col.r or 1.0) * 255.0, 0.0, 255.0) + 0.5)
    l.g = math.floor(clamp((col.g or 1.0) * 255.0, 0.0, 255.0) + 0.5)
    l.b = math.floor(clamp((col.b or 1.0) * 255.0, 0.0, 255.0) + 0.5)
    l.mood = 1
    S.suppress = true; lp:set_value(W.mood, 1); S.suppress = false
    update_wire(S.active_idx)
  end)
  W.kelvin = lp:slider(tr("sl.l_k"), 1800.0, 12000.0, 5600.0, function(v)
    if S.suppress then return end
    local l = S.lights[S.active_idx]
    l.kelvin = math.floor(clamp(v, 1800.0, 12000.0) + 0.5)
    l.r, l.g, l.b = M.kelvin_to_rgb(l.kelvin)
    l.mood = 1
    sync_widgets(); update_wire(S.active_idx)
  end)
  W.yaw = lp:slider(tr("sl.l_yaw"), -180.0, 180.0, 25.0, function(v)
    if S.suppress then return end
    S.lights[S.active_idx].yaw = round1(clamp(v, -180.0, 180.0)); update_wire(S.active_idx)
  end)
  W.pitch = lp:slider(tr("sl.l_pit"), -89.0, 89.0, -20.0, function(v)
    if S.suppress then return end
    S.lights[S.active_idx].pitch = round1(clamp(v, -89.0, 89.0)); update_wire(S.active_idx)
  end)
  W.two_side = lp:checkbox(tr("cb.l_2s"), true, function(on)
    if S.suppress then return end
    S.lights[S.active_idx].two_side = (on == true); update_wire(S.active_idx)
  end)
  local function set_off(axis, v)
    if S.suppress then return end
    local l = S.lights[S.active_idx]
    if not l.has_pos then place_at_kliff(S.active_idx) end
    l.off[axis] = round2(v)
    l.pos[axis] = l.anchor[axis] + l.off[axis]
    update_wire(S.active_idx)
  end
  W.off_x = lp:slider(tr("sl.l_ox"), -10.0, 10.0, 0.0, function(v) set_off(1, clamp(v, -10.0, 10.0)) end)
  W.off_y = lp:slider(tr("sl.l_oy"), -5.0, 10.0, 0.0, function(v) set_off(2, clamp(v, -5.0, 10.0)) end)
  W.off_z = lp:slider(tr("sl.l_oz"), -10.0, 10.0, 0.0, function(v) set_off(3, clamp(v, -10.0, 10.0)) end)
  lp:button(tr("btn.l_cam"), function()
    place_at_camera(S.active_idx)
    if not S.show_handles then S.show_handles = true end
    sync_widgets(); update_wire(S.active_idx)
  end)
  lp:same_line()
  lp:button(tr("btn.l_klf"), function()
    place_at_kliff(S.active_idx)
    if not S.show_handles then S.show_handles = true end
    sync_widgets(); update_wire(S.active_idx)
  end)
  lp:same_line()
  lp:button(tr("btn.l_aim"), function()
    local l = S.lights[S.active_idx]
    if not l.has_pos then place_at_kliff(S.active_idx) else aim_light_at_kliff(l) end
    sync_widgets(); update_wire(S.active_idx)
  end)
  lp:button(tr("btn.l_rig"), function() apply_three_point_rig() end)
  lp:same_line()
  lp:button(tr("btn.l_off"), function()
    for i = 1, 3 do S.lights[i].enabled = false end
    sync_widgets(); update_all_wires(); toast(tr("toast.l_off"), "info")
  end)
  lp:same_line()
  lp:button(tr("btn.l_rst"), function()
    S.lights[S.active_idx] = make_default_light(S.active_idx)
    sync_widgets(); update_wire(S.active_idx)
  end)
  if use_sec then lp:end_section() end

  sync_widgets(); update_all_wires()
end

function M.setup(bsx, game, gmath, ctx)
  S.bsx, S.game, S.gmath, S.ctx = bsx, game, gmath, ctx
  if type(ctx) == "table" and ctx.T then S.T = ctx.T end
  S.use_sec = (type(ctx) == "table" and ctx.panel ~= nil)
  if S.use_sec and ctx.panel == false then M.build_ui(false); return end
  S.panel = S.use_sec and ctx.panel or bsx.ui.panel(tr("t.lw"))
  M.build_ui(S.panel)
  push_lantern_native()
end

function M.export_state()
  local pp = (world_ready() and S.game and S.game.player_position) and S.game.player_position() or nil
  local out_lights = {}
  for i = 1, 3 do
    local l = S.lights[i]
    local rel = nil
    if pp and l.has_pos and type(pp.x) == "number" and type(pp.y) == "number" and type(pp.z) == "number" then
      rel = { round2(l.pos[1] - pp.x), round2(l.pos[2] - pp.y), round2(l.pos[3] - pp.z) }
    end
    out_lights[i] = {
      enabled = l.enabled == true,
      kind = math.floor(clamp(l.kind, 0, 4)),
      mood = math.floor(clamp(l.mood, 1, #MOOD_NAMES)),
      r = math.floor(clamp(l.r, 0, 255) + 0.5),
      g = math.floor(clamp(l.g, 0, 255) + 0.5),
      b = math.floor(clamp(l.b, 0, 255) + 0.5),
      kelvin = math.floor(clamp(l.kelvin, 1800, 12000) + 0.5),
      intensity = round2(clamp(l.intensity, 0.0, 150.0)),
      range = round2(clamp(l.range, 0.5, 50.0)),
      soft_width = round2(clamp(l.soft_width, 0.05, 6.0)),
      height = round2(clamp(l.height, 0.10, 6.0)),
      yaw = round1(clamp(l.yaw, -180.0, 180.0)),
      pitch = round1(clamp(l.pitch, -89.0, 89.0)),
      two_side = l.two_side == true,
      has_pos = l.has_pos == true,
      pos = { round2(l.pos[1]), round2(l.pos[2]), round2(l.pos[3]) },
      rel_kliff = rel,
    }
  end
  return {
    show_handles = S.show_handles == true,
    disable_lantern = S.disable_lantern == true,
    active_idx = math.floor(clamp(S.active_idx, 1, 3)),
    lights = out_lights,
  }
end

function M.import_state(tbl)
  if type(tbl) ~= "table" then return false end
  if type(tbl.show_handles) == "boolean" then S.show_handles = tbl.show_handles end
  if type(tbl.disable_lantern) == "boolean" then S.disable_lantern = tbl.disable_lantern end
  if type(tbl.active_idx) == "number" then S.active_idx = math.floor(clamp(tbl.active_idx, 1, 3)) end

  local pp = (world_ready() and S.game and S.game.player_position) and S.game.player_position() or nil
  if type(tbl.lights) == "table" then
    for i = 1, 3 do
      local src = tbl.lights[i]
      if type(src) == "table" then
        local l = make_default_light(i)
        if type(src.enabled) == "boolean" then l.enabled = src.enabled end
        if type(src.kind) == "number" then l.kind = math.floor(clamp(src.kind, 0, 4)) end
        if type(src.mood) == "number" then l.mood = math.floor(clamp(src.mood, 1, #MOOD_NAMES)) end
        if type(src.r) == "number" then l.r = math.floor(clamp(src.r, 0, 255) + 0.5) end
        if type(src.g) == "number" then l.g = math.floor(clamp(src.g, 0, 255) + 0.5) end
        if type(src.b) == "number" then l.b = math.floor(clamp(src.b, 0, 255) + 0.5) end
        if type(src.kelvin) == "number" then l.kelvin = math.floor(clamp(src.kelvin, 1800, 12000) + 0.5) end
        if type(src.intensity) == "number" then l.intensity = round2(clamp(src.intensity, 0.0, 150.0)) end
        if type(src.range) == "number" then l.range = round2(clamp(src.range, 0.5, 50.0)) end
        if type(src.soft_width) == "number" then l.soft_width = round2(clamp(src.soft_width, 0.05, 6.0)) end
        if type(src.height) == "number" then l.height = round2(clamp(src.height, 0.10, 6.0)) end
        if type(src.yaw) == "number" then l.yaw = round1(clamp(src.yaw, -180.0, 180.0)) end
        if type(src.pitch) == "number" then l.pitch = round1(clamp(src.pitch, -89.0, 89.0)) end
        if type(src.two_side) == "boolean" then l.two_side = src.two_side end
        S.lights[i] = l

        local rk = src.rel_kliff
        local abs_p = src.pos
        if pp and type(rk) == "table" and type(rk[1]) == "number" and type(rk[2]) == "number" and type(rk[3]) == "number" then
          set_light_anchor(l, pp.x + rk[1], pp.y + rk[2], pp.z + rk[3])
        elseif src.has_pos == true and type(abs_p) == "table" and type(abs_p[1]) == "number" and type(abs_p[2]) == "number" and type(abs_p[3]) == "number" then
          set_light_anchor(l, abs_p[1], abs_p[2], abs_p[3])
        elseif l.enabled then
          place_at_kliff(i)
        else
          l.has_pos = false
          l.off = { 0.0, 0.0, 0.0 }
        end
      end
    end
  end

  sync_widgets(); update_all_wires()
  push_lantern_native()
  return true
end

return M
