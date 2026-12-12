-- 3D bone gizmo rotation math, ray-plane intersection, and visual arc builders.
-- Row-vector convention matches pb4::euler_deg_to_mat3x3 (R = Rz * Ry * Rx).

local M = {}

M.deg2rad = math.pi / 180.0
M.rad2deg = 180.0 / math.pi

function M.clamp(v, lo, hi)
  if type(v) ~= "number" or v ~= v then return lo end
  if v < lo then return lo elseif v > hi then return hi end
  return v
end

function M.round1(v)
  return math.floor(v * 10.0 + 0.5) / 10.0
end

function M.round2(v)
  return math.floor(v * 100.0 + 0.5) / 100.0
end

function M.dot(a, b)
  return a[1] * b[1] + a[2] * b[2] + a[3] * b[3]
end

function M.cross(a, b)
  return {
    a[2] * b[3] - a[3] * b[2],
    a[3] * b[1] - a[1] * b[3],
    a[1] * b[2] - a[2] * b[1],
  }
end

function M.len(v)
  return math.sqrt(v[1] * v[1] + v[2] * v[2] + v[3] * v[3])
end

function M.sub(a, b)
  return { a[1] - b[1], a[2] - b[2], a[3] - b[3] }
end

function M.add_scaled(a, b, s)
  return { a[1] + b[1] * s, a[2] + b[2] * s, a[3] + b[3] * s }
end

function M.norm(v, fallback)
  local l = M.len(v)
  if l < 1e-6 then
    if fallback then return { fallback[1], fallback[2], fallback[3] } end
    return { 1.0, 0.0, 0.0 }
  end
  return { v[1] / l, v[2] / l, v[3] / l }
end

function M.mat3_mul(a, b)
  local out = { { 0, 0, 0 }, { 0, 0, 0 }, { 0, 0, 0 } }
  for i = 1, 3 do
    for j = 1, 3 do
      out[i][j] = a[i][1] * b[1][j] + a[i][2] * b[2][j] + a[i][3] * b[3][j]
    end
  end
  return out
end

function M.axis_angle_mat3(axis_idx, deg)
  local r = deg * M.deg2rad
  local c, s = math.cos(r), math.sin(r)
  if axis_idx == 1 then
    return { { 1.0, 0.0, 0.0 }, { 0.0, c, s }, { 0.0, -s, c } }
  elseif axis_idx == 2 then
    return { { c, 0.0, -s }, { 0.0, 1.0, 0.0 }, { s, 0.0, c } }
  else
    return { { c, s, 0.0 }, { -s, c, 0.0 }, { 0.0, 0.0, 1.0 } }
  end
end

function M.euler_deg_to_mat3(pitch_deg, yaw_deg, roll_deg)
  local rx = M.axis_angle_mat3(1, pitch_deg)
  local ry = M.axis_angle_mat3(2, yaw_deg)
  local rz = M.axis_angle_mat3(3, roll_deg)
  return M.mat3_mul(M.mat3_mul(rz, ry), rx)
end

function M.mat3_to_euler_deg(m)
  local sy = M.clamp(m[3][1], -1.0, 1.0)
  local yaw = math.asin(sy)
  local pitch, roll
  if math.abs(sy) < 0.99998 then
    pitch = math.atan2(-m[3][2], m[3][3])
    roll = math.atan2(-m[2][1], m[1][1])
  else
    pitch = 0.0
    roll = math.atan2(m[1][2], m[2][2])
  end
  return {
    M.clamp(pitch * M.rad2deg, -180.0, 180.0),
    M.clamp(yaw * M.rad2deg, -180.0, 180.0),
    M.clamp(roll * M.rad2deg, -180.0, 180.0),
  }
end

function M.ray_plane_intersect(origin, dir, p0, n)
  local denom = M.dot(dir, n)
  if math.abs(denom) < 1e-6 then return nil, nil, denom end
  local t = M.dot(M.sub(p0, origin), n) / denom
  if t <= 0.0 then return nil, t, denom end
  return M.add_scaled(origin, dir, t), t, denom
end

function M.begin_drag(sel_pos, axes, chosen_axis, cur_pyr, ray, mx, my, radius, w2s_fn)
  local u, v = axes[2], axes[3]
  if chosen_axis == 2 then u, v = axes[3], axes[1]
  elseif chosen_axis == 3 then u, v = axes[1], axes[2] end

  local axis_vec = M.norm(axes[chosen_axis])
  local det_sign = (M.dot(M.cross(axes[1], axes[2]), axes[3]) < 0.0) and -1.0 or 1.0
  local origin = { sel_pos[1], sel_pos[2], sel_pos[3] }

  -- Project ring tangent start vector onto plane orthogonal to axis_vec.
  local u_perp = M.add_scaled(u, axis_vec, -M.dot(u, axis_vec))
  local v0 = M.norm(u_perp, v)
  local got_ray_v0 = false
  if ray then
    local hit = M.ray_plane_intersect({ ray.ox, ray.oy, ray.oz }, { ray.dx, ray.dy, ray.dz }, origin, axis_vec)
    if hit then
      local rel = M.sub(hit, origin)
      local inp = M.add_scaled(rel, axis_vec, -M.dot(rel, axis_vec))
      if M.len(inp) >= radius * 0.12 then
        v0 = M.norm(inp, v0)
        got_ray_v0 = true
      end
    end
  end

  local raw_tan = M.cross(axis_vec, v0)
  local tan3d = M.norm({ raw_tan[1] * det_sign, raw_tan[2] * det_sign, raw_tan[3] * det_sign })

  local tan_2d = { 1.0, 0.0 }
  if w2s_fn then
    local s0 = w2s_fn(origin[1], origin[2], origin[3])
    local p1 = M.add_scaled(origin, tan3d, radius)
    local s1 = w2s_fn(p1[1], p1[2], p1[3])
    if s0 and s1 and s0.visible and s1.visible then
      local tx, ty = s1.x - s0.x, s1.y - s0.y
      local tl = math.sqrt(tx * tx + ty * ty)
      if tl >= 1.0 then tan_2d = { tx / tl, ty / tl } end
    end
  end

  return {
    axis = chosen_axis,
    origin = origin,
    axis_vec = axis_vec,
    det_sign = det_sign,
    v0 = v0,
    tan3d = tan3d,
    tan_2d = tan_2d,
    radius = radius,
    start_mx = mx,
    start_my = my,
    start_mat = M.euler_deg_to_mat3(cur_pyr[1], cur_pyr[2], cur_pyr[3]),
    angle_deg = 0.0,
    prev_raw_deg = 0.0,
    prev_mode = got_ray_v0 and "3d" or nil,
  }
end

function M.update_drag(st, ray, mx, my, sensitivity, fine_scale)
  if not st then return nil end
  local raw_deg, mode = nil, nil
  if ray then
    local dir = { ray.dx, ray.dy, ray.dz }
    if math.abs(M.dot(dir, st.axis_vec)) >= 0.18 then
      local hit = M.ray_plane_intersect({ ray.ox, ray.oy, ray.oz }, dir, st.origin, st.axis_vec)
      if hit then
        local rel = M.sub(hit, st.origin)
        local inp = M.add_scaled(rel, st.axis_vec, -M.dot(rel, st.axis_vec))
        if M.len(inp) >= st.radius * 0.12 then
          local v_cur = M.norm(inp)
          local sin_a = M.dot(M.cross(st.v0, v_cur), st.axis_vec) * st.det_sign
          local cos_a = M.dot(st.v0, v_cur)
          raw_deg = math.atan2(sin_a, cos_a) * M.rad2deg
          mode = "3d"
        end
      end
    end
  end
  if not mode then
    mode = "2d"
    local px_proj = (mx - st.start_mx) * st.tan_2d[1] + (my - st.start_my) * st.tan_2d[2]
    raw_deg = px_proj * 0.45
  end

  if st.prev_mode ~= mode then
    st.prev_mode = mode
    st.prev_raw_deg = raw_deg
    return nil
  end

  local d = raw_deg - st.prev_raw_deg
  if mode == "3d" then
    while d > 180.0 do d = d - 360.0 end
    while d < -180.0 do d = d + 360.0 end
  end
  st.prev_raw_deg = raw_deg
  if math.abs(d) < 1e-4 then return nil end

  local scale = M.clamp(sensitivity or 0.75, 0.10, 2.00) * (fine_scale or 1.0)
  st.angle_deg = M.clamp(st.angle_deg + d * scale, -360.0, 360.0)
  local r_now = M.mat3_mul(M.axis_angle_mat3(st.axis, st.angle_deg), st.start_mat)
  return M.mat3_to_euler_deg(r_now)
end

function M.build_drag_feedback(st, steps)
  if not st then return nil end
  local n = steps or 24
  local r = st.radius
  local o = st.origin
  local start_pt = M.add_scaled(o, st.v0, r)
  local rad_end = st.angle_deg * M.deg2rad
  local end_dir = {
    st.v0[1] * math.cos(rad_end) + st.tan3d[1] * math.sin(rad_end),
    st.v0[2] * math.cos(rad_end) + st.tan3d[2] * math.sin(rad_end),
    st.v0[3] * math.cos(rad_end) + st.tan3d[3] * math.sin(rad_end),
  }
  local end_pt = M.add_scaled(o, end_dir, r)
  local arc = {}
  local sweep = M.clamp(st.angle_deg, -359.0, 359.0) * M.deg2rad
  local segs = math.max(2, math.min(n, math.floor(math.abs(st.angle_deg) / 6.0) + 2))
  for k = 0, segs do
    local a = sweep * (k / segs)
    local ca, sa = math.cos(a), math.sin(a)
    arc[#arc + 1] = {
      o[1] + (st.v0[1] * ca + st.tan3d[1] * sa) * (r * 0.96),
      o[2] + (st.v0[2] * ca + st.tan3d[2] * sa) * (r * 0.96),
      o[3] + (st.v0[3] * ca + st.tan3d[3] * sa) * (r * 0.96),
    }
  end
  return { start_pt = start_pt, end_pt = end_pt, arc = arc }
end

function M.compute_letterbox_rects(vw, vh, ratio, bar_pct)
  local rects = {}
  if not ratio or ratio <= 0.0 then
    local bh = math.floor(vh * (bar_pct * 0.01) + 0.5)
    if bh > 0 then rects = { { 0, 0, vw, bh }, { 0, vh - bh, vw, bh } } end
  else
    local cur = vw / vh
    if cur > ratio + 1e-4 then
      local bw = math.floor((vw - vh * ratio) * 0.5 + 0.5)
      if bw > 0 then rects = { { 0, 0, bw, vh }, { vw - bw, 0, bw, vh } } end
    elseif cur < ratio - 1e-4 then
      local bh = math.floor((vh - vw / ratio) * 0.5 + 0.5)
      if bh > 0 then rects = { { 0, 0, vw, bh }, { 0, vh - bh, vw, bh } } end
    end
  end
  return rects
end

function M.build_ring_segments(sel_pos, axes, cam_pose, w2s_fn)
  local ring_segs, ring_radius = { {}, {}, {} }, 0.15
  if not sel_pos then return ring_segs, ring_radius end
  local dist = 1.5
  if cam_pose then
    local dx, dy, dz = sel_pos[1] - cam_pose.x, sel_pos[2] - cam_pose.y, sel_pos[3] - cam_pose.z
    dist = math.sqrt(dx * dx + dy * dy + dz * dz)
  end
  ring_radius = M.clamp(dist * 0.08, 0.08, 0.30)
  local bp = { { axes[2], axes[3] }, { axes[3], axes[1] }, { axes[1], axes[2] } }
  local step = (2.0 * math.pi) / 24
  for axis = 1, 3 do
    local U, V, pw, ps = bp[axis][1], bp[axis][2], {}, {}
    for k = 0, 24 do
      local ca, sa = math.cos(k * step), math.sin(k * step)
      local wx = sel_pos[1] + (U[1] * ca + V[1] * sa) * ring_radius
      local wy = sel_pos[2] + (U[2] * ca + V[2] * sa) * ring_radius
      local wz = sel_pos[3] + (U[3] * ca + V[3] * sa) * ring_radius
      pw[k + 1] = { wx, wy, wz }
      if w2s_fn then ps[k + 1] = w2s_fn(wx, wy, wz) end
    end
    ring_segs[axis] = { w = pw, s = ps }
  end
  return ring_segs, ring_radius
end

function M.pick_gizmo(ring_segs, proj, mx, my, seg_dist_fn)
  local hover_axis, hover_bone, bd = 0, 0, 18.0
  for axis = 1, 3 do
    local rs = ring_segs[axis]
    if rs and rs.s then
      for k = 1, 24 do
        local s0, s1 = rs.s[k], rs.s[k + 1]
        if s0 and s1 and s0.visible and s1.visible then
          local d = seg_dist_fn(mx, my, s0.x, s0.y, s1.x, s1.y)
          if d < bd then bd = d; hover_axis = axis end
        end
      end
    end
  end
  if hover_axis == 0 then
    local bbd = 18.0
    for i = 1, 19 do
      local sp = proj[i]
      if sp and sp.on_screen then
        local d = math.sqrt((mx - sp.x)^2 + (my - sp.y)^2)
        if d < bbd then bbd = d; hover_bone = i end
      end
    end
  end
  return hover_axis, hover_bone
end

function M.draw_gizmo_overlay(draw_api, bone_world_pos, bone_parents, bone_names, ring_segs, proj, bones, sel_idx, hover_axis, hover_bone, drag_axis, drag_state, axis_lock)
  if draw_api.world_line then
    for i = 1, 19 do
      local pi = bone_parents[i]
      if pi >= 0 then
        local cp, pp = bone_world_pos[i], bone_world_pos[pi + 1]
        if cp and pp then draw_api.world_line(pp[1], pp[2], pp[3], cp[1], cp[2], cp[3], "#FFFFFFAA", 2.0) end
      end
    end
    local rcols = { "#FF4444EE", "#44FF66EE", "#4499FFEE" }
    for axis = 1, 3 do
      local rs = ring_segs[axis]
      if rs and rs.w then
        local act = (drag_axis == axis) or (drag_axis == 0 and hover_axis == axis) or (axis_lock == axis + 1)
        local col, thick = act and "#FFFFFFFF" or rcols[axis], act and 3.5 or 2.0
        for k = 1, 24 do
          local p0, p1 = rs.w[k], rs.w[k + 1]
          draw_api.world_line(p0[1], p0[2], p0[3], p1[1], p1[2], p1[3], col, thick)
        end
      end
    end
    if drag_axis ~= 0 and drag_state then
      local fb = M.build_drag_feedback(drag_state, 24)
      if fb then
        local o = drag_state.origin
        draw_api.world_line(o[1], o[2], o[3], fb.start_pt[1], fb.start_pt[2], fb.start_pt[3], "#FFE600CC", 2.0)
        draw_api.world_line(o[1], o[2], o[3], fb.end_pt[1], fb.end_pt[2], fb.end_pt[3], "#FFFFFFFF", 2.5)
        for k = 1, #fb.arc - 1 do
          local a0, a1 = fb.arc[k], fb.arc[k + 1]
          draw_api.world_line(a0[1], a0[2], a0[3], a1[1], a1[2], a1[3], "#FFE600CC", 2.5)
        end
      end
    end
  end
  if draw_api.circle then
    for i = 1, 19 do
      local sp = proj[i]
      if sp and sp.on_screen then
        local b = bones[i]
        local mod = math.abs(b[1]) > 0.01 or math.abs(b[2]) > 0.01 or math.abs(b[3]) > 0.01
        local col, rad = mod and "#FFB84DFF" or "#FFFFFFCC", mod and 5.5 or 4.5
        if i == sel_idx then col, rad = "#00E5FFFF", 6.5
        elseif i == hover_bone then col, rad = "#FFE600FF", 6.0 end
        draw_api.circle(sp.x, sp.y, rad, col, true)
        if i == sel_idx and draw_api.text then
          draw_api.text(sp.x + 10, sp.y - 8, bone_names[i] or "", "#00E5FFFF", 1.0, "bold", "outline")
          if drag_axis ~= 0 and drag_state then
            local aname = (drag_axis == 1 and "Pitch") or (drag_axis == 2 and "Yaw") or "Roll"
            draw_api.text(sp.x + 10, sp.y + 10, string.format("%s %+.1f°", aname, drag_state.angle_deg), "#FFE600FF", 1.0, "bold", "outline")
          end
        end
      end
    end
  end
end

-- 19-bone anatomical min/max {minP, maxP, minY, maxY, minR, maxR} matching C++ kBoneSlots.
M.bone_limits = {
  { -90,  90,  -180, 180, -90,  90  }, -- 1 Pelvis
  { -45,  45,  -45,  45,  -35,  35  }, -- 2 Spine
  { -45,  45,  -45,  45,  -35,  35  }, -- 3 Chest
  { -45,  45,  -60,  60,  -35,  35  }, -- 4 Neck
  { -60,  60,  -75,  75,  -40,  40  }, -- 5 Head
  { -30,  30,  -35,  35,  -25,  25  }, -- 6 L Clavicle
  { -150, 150, -130, 130, -120, 120 }, -- 7 L UpperArm
  { -135, 135, -45,  45,  -90,  90  }, -- 8 L Forearm
  { -80,  80,  -45,  45,  -55,  55  }, -- 9 L Hand
  { -30,  30,  -35,  35,  -25,  25  }, -- 10 R Clavicle
  { -150, 150, -130, 130, -120, 120 }, -- 11 R UpperArm
  { -135, 135, -45,  45,  -90,  90  }, -- 12 R Forearm
  { -80,  80,  -45,  45,  -55,  55  }, -- 13 R Hand
  { -120, 120, -65,  65,  -55,  55  }, -- 14 L Thigh
  { -135, 135, -20,  20,  -20,  20  }, -- 15 L Calf
  { -55,  55,  -35,  35,  -35,  35  }, -- 16 L Foot
  { -120, 120, -65,  65,  -55,  55  }, -- 17 R Thigh
  { -135, 135, -20,  20,  -20,  20  }, -- 18 R Calf
  { -55,  55,  -35,  35,  -35,  35  }, -- 19 R Foot
}

M.ik_slot_to_chain = { [9] = 0, [13] = 1, [16] = 2, [19] = 3, [5] = 4 }
M.ik_chain_to_slot = { [0] = 9, [1] = 13, [2] = 16, [3] = 19, [4] = 5 }
M.ik_anchor_slot = { [0] = 7, [1] = 11, [2] = 14, [3] = 17, [4] = 4 }
M.ik_handles = { [1] = true, [5] = true, [9] = true, [13] = true, [16] = true, [19] = true }

function M.clamp_pyr_anatomical(slot_1based, pyr)
  local lim = M.bone_limits[slot_1based]
  if not lim then return pyr end
  return {
    M.round1(M.clamp(pyr[1], lim[1], lim[2])),
    M.round1(M.clamp(pyr[2], lim[3], lim[4])),
    M.round1(M.clamp(pyr[3], lim[5], lim[6])),
  }
end

function M.mirror_bones(bones, sel_idx, lr_pairs)
  local mirrored = false
  for i = 1, #lr_pairs do
    local l, r = lr_pairs[i][1], lr_pairs[i][2]
    if sel_idx == l then local s = bones[l]; bones[r] = { s[1], -s[2], -s[3] }; mirrored = true; break
    elseif sel_idx == r then local s = bones[r]; bones[l] = { s[1], -s[2], -s[3] }; mirrored = true; break end
  end
  if not mirrored then
    for i = 1, #lr_pairs do
      local l, r = lr_pairs[i][1], lr_pairs[i][2]
      local s = bones[l]; bones[r] = { s[1], -s[2], -s[3] }
    end
  end
  return mirrored
end

function M.pick_freehand_joint(proj, mx, my)
  local best_h, bd_h = 0, 18.0
  local best_o, bd_o = 0, 12.0
  for i = 1, 19 do
    local sp = proj[i]
    if sp and sp.on_screen then
      local d = math.sqrt((mx - sp.x)^2 + (my - sp.y)^2)
      if M.ik_handles[i] then
        if d < bd_h then bd_h = d; best_h = i end
      else
        if d < bd_o then bd_o = d; best_o = i end
      end
    end
  end
  return (best_h > 0) and best_h or best_o
end

function M.begin_freehand_drag(slot, bone_pos, anchor_pos, cam_pose, ray, mx, my, cur_pyr, cur_root)
  local fwd = cam_pose and M.norm({ cam_pose.fwd_x, cam_pose.fwd_y, cam_pose.fwd_z }) or { 0.0, 0.0, 1.0 }
  local origin = { bone_pos[1], bone_pos[2], bone_pos[3] }
  local prev_hit = origin
  if ray then
    local h = M.ray_plane_intersect({ ray.ox, ray.oy, ray.oz }, { ray.dx, ray.dy, ray.dz }, origin, fwd)
    if h then prev_hit = h end
  end
  return {
    freehand = true,
    slot = slot,
    chain = M.ik_slot_to_chain[slot],
    anchor_pos = anchor_pos and { anchor_pos[1], anchor_pos[2], anchor_pos[3] } or nil,
    plane_origin = { origin[1], origin[2], origin[3] },
    plane_normal = fwd,
    cur_pos = { origin[1], origin[2], origin[3] },
    start_pos = { origin[1], origin[2], origin[3] },
    start_root = cur_root and { cur_root[1], cur_root[2], cur_root[3] } or { 0.0, 0.0, 0.0 },
    cur_mat = M.euler_deg_to_mat3(cur_pyr[1], cur_pyr[2], cur_pyr[3]),
    prev_hit = prev_hit,
    prev_shift = false,
    last_mx = mx,
    last_my = my,
  }
end

function M.update_freehand_drag(st, cam_pose, ray, mx, my, shift_down, alt_down, sens, anat_limits)
  if not st then return nil end
  local dx, dy = mx - st.last_mx, my - st.last_my
  local fine = alt_down and 0.25 or 1.0
  local scale = M.clamp(sens or 0.75, 0.10, 2.00) * fine
  st.last_mx, st.last_my = mx, my

  if st.chain ~= nil or st.slot == 1 then
    local fwd = cam_pose and M.norm({ cam_pose.fwd_x, cam_pose.fwd_y, cam_pose.fwd_z }) or st.plane_normal
    local right = cam_pose and M.norm({ cam_pose.right_x, cam_pose.right_y, cam_pose.right_z }) or { 1.0, 0.0, 0.0 }
    local up = cam_pose and M.norm({ cam_pose.up_x, cam_pose.up_y, cam_pose.up_z }) or { 0.0, 1.0, 0.0 }

    if shift_down then
      if math.abs(dy) < 0.01 then st.prev_shift = true; return nil end
      st.cur_pos = M.add_scaled(st.cur_pos, fwd, -dy * 0.004 * scale)
      st.plane_origin = { st.cur_pos[1], st.cur_pos[2], st.cur_pos[3] }
      st.prev_shift = true
    else
      local moved = false
      if ray then
        local h = M.ray_plane_intersect({ ray.ox, ray.oy, ray.oz }, { ray.dx, ray.dy, ray.dz }, st.plane_origin, st.plane_normal)
        if h then
          if st.prev_shift then st.prev_hit = h end
          local delta = M.sub(h, st.prev_hit)
          st.prev_hit = h
          if M.len(delta) >= 1e-5 then
            st.cur_pos = M.add_scaled(st.cur_pos, delta, fine)
            moved = true
          end
        end
      end
      if not moved and (math.abs(dx) >= 0.1 or math.abs(dy) >= 0.1) then
        local step_v = 0.0025 * scale
        st.cur_pos = M.add_scaled(M.add_scaled(st.cur_pos, right, dx * step_v), up, -dy * step_v)
      end
      st.prev_shift = false
    end

    if st.slot == 1 then
      local off = M.sub(st.cur_pos, st.start_pos)
      return {
        kind = "root",
        root = {
          M.round2(M.clamp(st.start_root[1] + off[1], -1.5, 1.5)),
          M.round2(M.clamp(st.start_root[2] + off[2], -1.0, 1.0)),
          M.round2(M.clamp(st.start_root[3] + off[3], -1.5, 1.5)),
        },
      }
    end

    local tgt = { st.cur_pos[1], st.cur_pos[2], st.cur_pos[3] }
    if st.anchor_pos then
      local max_r = (st.chain == 4) and 1.50 or 1.15
      local rel = M.sub(tgt, st.anchor_pos)
      local d = M.len(rel)
      if d > max_r then
        tgt = M.add_scaled(st.anchor_pos, M.norm(rel), max_r)
        st.cur_pos = { tgt[1], tgt[2], tgt[3] }
      end
    end
    return { kind = "ik", chain = st.chain, pos = tgt }
  end

  if math.abs(dx) < 0.05 and math.abs(dy) < 0.05 then return nil end
  local ang_s = 0.35 * scale
  local r = st.cur_mat
  if shift_down then
    r = M.mat3_mul(M.axis_angle_mat3(3, dx * ang_s), r)
  else
    r = M.mat3_mul(M.axis_angle_mat3(2, dx * ang_s), r)
    r = M.mat3_mul(M.axis_angle_mat3(1, dy * ang_s), r)
  end
  st.cur_mat = r
  local pyr = M.mat3_to_euler_deg(r)
  if anat_limits then pyr = M.clamp_pyr_anatomical(st.slot, pyr) end
  return { kind = "pyr", pyr = { M.round1(pyr[1]), M.round1(pyr[2]), M.round1(pyr[3]) } }
end

function M.draw_freehand_overlay(draw_api, bone_world_pos, parents, names, proj, ik_targets, sel_slot, hover_slot, drag_state, w2s_fn, hint)
  if draw_api.world_line then
    for i = 1, 19 do
      local pi = parents[i]
      if pi >= 0 then
        local cp, pp = bone_world_pos[i], bone_world_pos[pi + 1]
        if cp and pp then draw_api.world_line(pp[1], pp[2], pp[3], cp[1], cp[2], cp[3], "#FFFFFF99", 1.8) end
      end
    end
    if ik_targets then
      for c = 0, 4 do
        local ik = ik_targets[c]
        if ik and ik.active and ik.pos then
          local jp = bone_world_pos[M.ik_chain_to_slot[c]]
          if jp then
            draw_api.world_line(jp[1], jp[2], jp[3], ik.pos[1], ik.pos[2], ik.pos[3], "#22C55ECC", 2.0)
          end
          if w2s_fn and draw_api.circle then
            local tsp = w2s_fn(ik.pos[1], ik.pos[2], ik.pos[3])
            if tsp and tsp.visible and tsp.on_screen then
              draw_api.circle(tsp.x, tsp.y, 7.0, "#22C55EFF", false)
            end
          end
        end
      end
    end
  end
  if draw_api.circle then
    for i = 1, 19 do
      local sp = proj[i]
      if sp and sp.on_screen then
        local is_h = M.ik_handles[i] == true
        local ch = M.ik_slot_to_chain[i]
        local ik_on = (ch ~= nil) and ik_targets and ik_targets[ch] and ik_targets[ch].active
        local rad = is_h and 7.5 or 4.5
        local col = is_h and "#22D3EEFF" or "#FFFFFFAA"
        if ik_on then col = "#22C55EFF" end
        if i == hover_slot or (drag_state and drag_state.slot == i) then col = "#FBBF24FF"
        elseif i == sel_slot and not is_h then col = "#00E5FFFF" end
        draw_api.circle(sp.x, sp.y, rad, col, true)
        if draw_api.text and (i == sel_slot or i == hover_slot or (drag_state and drag_state.slot == i)) then
          draw_api.text(sp.x + 12, sp.y - 10, names[i] or "", col, 1.0, "bold", "outline")
          if (drag_state and drag_state.freehand and drag_state.slot == i) or i == hover_slot then
            draw_api.text(sp.x + 12, sp.y + 8, hint or "", "#FFFFFFDD", 0.9, "default", "outline")
          end
        end
      end
    end
  end
end

function M.step_gizmo_canvas(ctx)
  local w2s, proj = ctx.w2s, {}
  if w2s then
    for i = 1, 19 do
      local p = ctx.bone_world_pos[i]
      if p then local sp = w2s(p[1], p[2], p[3]); if sp and sp.visible then proj[i] = sp end end
    end
  end
  local mouse = ctx.mouse
  local mx, my = mouse and mouse.x or -9999, mouse and mouse.y or -9999
  local mleft = (mouse and mouse.left == true) or false
  local can_pick = ctx.drag_enabled and mouse and mouse.focused and not mouse.ui_hovered
  local sel_idx = ctx.sel_idx
  local sel_pos, sel_sp = ctx.bone_world_pos[sel_idx], proj[sel_idx]
  local cam_pose, unproj = ctx.cam_pose, ctx.unproj
  local drag_axis, drag_state = ctx.drag_axis, ctx.drag_state
  local hover_axis, hover_bone = ctx.hover_axis, ctx.hover_bone
  local status_dirty, res_action = false, nil

  if ctx.mode == 2 then
    if drag_axis == 0 then
      local nhb = can_pick and M.pick_freehand_joint(proj, mx, my) or 0
      if hover_axis ~= 0 or nhb ~= hover_bone then status_dirty = true end
      hover_axis, hover_bone = 0, nhb
    end
    if drag_axis ~= 0 then
      if not mleft or not ctx.drag_enabled then
        res_action = { kind = "release" }
      elseif drag_state then
        local ray = unproj and unproj(mx, my) or nil
        res_action = M.update_freehand_drag(drag_state, cam_pose, ray, mx, my, mouse and mouse.shift == true, mouse and mouse.alt == true, ctx.sens, ctx.anat_limits)
      end
    elseif can_pick and mleft and not ctx.prev_mleft and hover_bone > 0 and ctx.bone_world_pos[hover_bone] then
      sel_idx = hover_bone
      local ch = M.ik_slot_to_chain[hover_bone]
      local anchor = (ch ~= nil) and ctx.bone_world_pos[M.ik_anchor_slot[ch]] or nil
      local ray = unproj and unproj(mx, my) or nil
      drag_axis = 1
      drag_state = M.begin_freehand_drag(hover_bone, ctx.bone_world_pos[hover_bone], anchor, cam_pose, ray, mx, my, ctx.bones[hover_bone], ctx.root_off)
      res_action = { kind = "started", sel_idx = sel_idx }
      status_dirty = true
    end
    if ctx.draw then
      M.draw_freehand_overlay(ctx.draw, ctx.bone_world_pos, ctx.parents, ctx.names, proj, ctx.ik_targets, sel_idx, hover_bone, drag_state, w2s, ctx.drag_hint)
    end
    return {
      drag_axis = drag_axis, drag_state = drag_state, hover_axis = hover_axis, hover_bone = hover_bone,
      prev_mleft = mleft, sel_idx = sel_idx, status_dirty = status_dirty, action = res_action,
    }
  end

  local ring_segs, ring_radius = M.build_ring_segments(ctx.world_ready and sel_pos or nil, ctx.sel_axes, cam_pose, w2s)
  if drag_axis == 0 then
    local nha, nhb = 0, 0
    if can_pick then nha, nhb = M.pick_gizmo(ring_segs, proj, mx, my, ctx.seg_dist_fn) end
    if nha ~= hover_axis or nhb ~= hover_bone then status_dirty = true end
    hover_axis, hover_bone = nha, nhb
  end
  if drag_axis ~= 0 then
    if not mleft or not ctx.drag_enabled then
      res_action = { kind = "release" }
    elseif drag_state then
      local ray = unproj and unproj(mx, my) or nil
      local fine = (mouse and mouse.alt == true) and 0.25 or 1.0
      local pyr = M.update_drag(drag_state, ray, mx, my, ctx.sens, fine)
      if pyr then
        local np = { M.round1(M.clamp(pyr[1], -180.0, 180.0)), M.round1(M.clamp(pyr[2], -180.0, 180.0)), M.round1(M.clamp(pyr[3], -180.0, 180.0)) }
        if ctx.anat_limits then np = M.clamp_pyr_anatomical(sel_idx, np) end
        res_action = { kind = "pyr", pyr = np }
      end
    end
  elseif can_pick and mleft and not ctx.prev_mleft then
    local chosen = (ctx.axis_lock > 1 and (hover_axis > 0 or (sel_sp and sel_sp.visible and math.sqrt((mx - sel_sp.x)^2 + (my - sel_sp.y)^2) <= 48.0)))
      and (ctx.axis_lock - 1) or hover_axis
    if chosen > 0 and sel_pos and sel_sp then
      local ray = unproj and unproj(mx, my) or nil
      drag_axis = chosen
      drag_state = M.begin_drag(sel_pos, ctx.sel_axes, chosen, ctx.bones[sel_idx], ray, mx, my, ring_radius, w2s)
      res_action = { kind = "started", sel_idx = sel_idx }
      status_dirty = true
    elseif hover_bone > 0 and hover_bone ~= sel_idx then
      sel_idx = hover_bone
      res_action = { kind = "select", sel_idx = sel_idx }
    end
  end
  if ctx.draw then
    M.draw_gizmo_overlay(ctx.draw, ctx.bone_world_pos, ctx.parents, ctx.names, ring_segs, proj, ctx.bones, sel_idx, hover_axis, hover_bone, drag_axis, drag_state, ctx.axis_lock)
  end
  return {
    drag_axis = drag_axis, drag_state = drag_state, hover_axis = hover_axis, hover_bone = hover_bone,
    prev_mleft = mleft, sel_idx = sel_idx, status_dirty = status_dirty, action = res_action,
  }
end

function M.create_controller(ctx)
  local bsx, game, config, catalog = ctx.bsx, ctx.game, ctx.config, ctx.catalog
  local T = ctx.T
  local clamp_text = ctx.clamp_text
  local gizmo_panel = nil
  local GW = {}

  local G = {
    visible = false,
    drag_enabled = true,
    selected_idx = 5,
    axis_lock = 1,
    root_off = { 0.0, 0.0, 0.0 },
    bones = {},
    world_resolved = 0,
    world_pos = {},
    world_seq = 0,
    sel_axes = { { 1, 0, 0 }, { 0, 1, 0 }, { 0, 0, 1 } },
    control_mode = 1,
    anatomical_limits = true,
    ik_targets = {
      [0] = { active = false, pos = { 0, 0, 0 } }, [1] = { active = false, pos = { 0, 0, 0 } },
      [2] = { active = false, pos = { 0, 0, 0 } }, [3] = { active = false, pos = { 0, 0, 0 } },
      [4] = { active = false, pos = { 0, 0, 0 } },
    },
    hotkey = config.string("CrimsonFrame", "GizmoHotkey", "f6"),
    sensitivity = M.clamp(config.float("CrimsonFrame", "GizmoSensitivity", 0.75), 0.10, 2.00),
  }
  for i = 1, 19 do G.bones[i] = { 0.0, 0.0, 0.0 } end

  local ui_suppress, prev_mouse_left = false, false
  local drag_axis, hover_axis, hover_bone, drag_state = 0, 0, 0, nil
  local bones_poll_tick, hotkey_handle = 0, nil

  function G.set_translator(new_T) T = new_T end
  function G.is_dragging() return drag_axis ~= 0 end
  function G.cancel_drag() drag_axis, drag_state = 0, nil end
  function G.clear_mouse() prev_mouse_left = false end

  function G.update_status()
    if not (gizmo_panel and GW.status) then return end
    local L = ctx.get_L()
    local dstr = drag_axis > 0 and T("gz.drag") or ((hover_axis > 0 or hover_bone > 0) and T("gz.hov") or T("gz.idle"))
    gizmo_panel:set_text(GW.status, clamp_text(T("st.giz_fmt", {
      n = G.world_resolved, b = L.bones[G.selected_idx] or T("bone.4"), st = dstr,
    })))
  end

  function G.push_single(slot_1based)
    if not (ctx.is_bones_ready() and game.photo and game.photo.set_bone_gizmo) then return end
    local opts = {
      visible = G.visible == true,
      selected_bone = G.selected_idx,
      anatomical_limits = G.anatomical_limits == true,
      root_x = G.root_off[1], root_y = G.root_off[2], root_z = G.root_off[3],
    }
    if type(slot_1based) == "number" and slot_1based >= 1 and slot_1based <= 19 then
      local b = G.bones[slot_1based] or { 0.0, 0.0, 0.0 }
      opts.bone, opts.pitch, opts.yaw, opts.roll = slot_1based, b[1], b[2], b[3]
    end
    ctx.call_photo("set_bone_gizmo", game.photo.set_bone_gizmo, opts)
  end

  function G.push_full()
    if not (ctx.is_bones_ready() and game.photo and game.photo.set_bone_gizmo) then return end
    ctx.call_photo("set_bone_gizmo", game.photo.set_bone_gizmo, {
      visible = G.visible == true,
      selected_bone = G.selected_idx,
      anatomical_limits = G.anatomical_limits == true,
      bones = G.bones,
      root_x = G.root_off[1], root_y = G.root_off[2], root_z = G.root_off[3],
    })
  end

  local function update_ik_status()
    if not (gizmo_panel and GW.ik_status) then return end
    local pinned = 0
    for c = 0, 4 do
      if G.ik_targets[c].active then pinned = pinned + 1 end
    end
    gizmo_panel:set_text(GW.ik_status, pinned > 0 and T("st.ik_pin", { n = pinned }) or T("st.ik_off"))
  end

  function G.emit_ik_set(chain, pos)
    G.ik_targets[chain] = { active = true, pos = { pos[1], pos[2], pos[3] } }
    update_ik_status()
    if ctx.is_bones_ready() and game.photo and game.photo.set_ik_target then
      ctx.call_photo("set_ik_target", game.photo.set_ik_target, chain + 1, pos[1], pos[2], pos[3])
    end
    G.update_status()
  end

  function G.emit_ik_clear(chain)
    if chain == nil then
      for c = 0, 4 do G.ik_targets[c] = { active = false, pos = { 0, 0, 0 } } end
    else
      G.ik_targets[chain] = { active = false, pos = { 0, 0, 0 } }
    end
    update_ik_status()
    if ctx.is_bones_ready() and game.photo and game.photo.clear_ik then
      ctx.call_photo("clear_ik", game.photo.clear_ik, chain ~= nil and (chain + 1) or nil)
    end
    G.update_status()
  end

  function G.sync_sliders()
    if not gizmo_panel then return end
    ui_suppress = true
    local b = G.bones[G.selected_idx] or { 0.0, 0.0, 0.0 }
    gizmo_panel:set_value(GW.bone, G.selected_idx)
    gizmo_panel:set_value(GW.p, b[1])
    gizmo_panel:set_value(GW.y, b[2])
    gizmo_panel:set_value(GW.r, b[3])
    gizmo_panel:set_value(GW.rx, G.root_off[1])
    gizmo_panel:set_value(GW.ry, G.root_off[2])
    gizmo_panel:set_value(GW.rz, G.root_off[3])
    ui_suppress = false
    G.update_status()
  end

  function G.toggle_visibility(on, via_hotkey)
    G.visible = on == true
    if gizmo_panel and GW.show_cb then gizmo_panel:set_value(GW.show_cb, G.visible) end
    if not G.visible then ctx.release_capture() end
    G.push_single(nil)
    G.update_status()
    if via_hotkey then ctx.toast(T("cb.gshow") .. ": " .. T(G.visible and "state.on" or "state.off"), "info") end
  end

  function G.rebind_hotkey(key)
    if key ~= nil then G.hotkey = key end
    if hotkey_handle then bsx.off(hotkey_handle); hotkey_handle = nil end
    if type(G.hotkey) ~= "string" or G.hotkey == "" then return end
    local ok, res = pcall(bsx.hotkey, G.hotkey, function() G.toggle_visibility(not G.visible, true) end)
    if ok and res then hotkey_handle = res end
  end

  function G.poll_bones()
    if not (G.visible and ctx.is_bones_ready() and game.photo and game.photo.bones) then return end
    local ok, bs = pcall(game.photo.bones)
    if not ok or type(bs) ~= "table" then return end
    local ns = math.max(0, math.floor(tonumber(bs.seq) or 0))
    if ns == G.world_seq and G.world_resolved > 0 then return end
    local rc = math.floor(tonumber(bs.resolved_count) or 0)
    if rc < 0 then rc = 0 elseif rc > 19 then rc = 19 end
    if type(bs.positions) == "table" then
      for i = 1, 19 do
        local p = bs.positions[i]
        if type(p) == "table" and type(p.x) == "number" then G.world_pos[i] = { p.x, p.y, p.z } end
      end
    end
    local function assign_axis(dst_idx, v)
      if type(v) == "table" and type(v.x) == "number" then
        G.sel_axes[dst_idx] = M.norm({ v.x, v.y, v.z }, G.sel_axes[dst_idx])
      end
    end
    assign_axis(1, bs.sel_x); assign_axis(2, bs.sel_y); assign_axis(3, bs.sel_z)
    local rc_changed = (rc ~= G.world_resolved)
    G.world_seq, G.world_resolved = ns, rc
    if rc_changed then G.update_status() end
  end

  function G.tick_bones_poll()
    if not G.visible then return end
    bones_poll_tick = bones_poll_tick + 1
    local b_int = (drag_axis == 0) and 4 or 8
    if bones_poll_tick >= b_int then bones_poll_tick = 0; G.poll_bones() end
  end

  function G.reset_all(show_toast)
    G.root_off = { 0.0, 0.0, 0.0 }
    for i = 1, 19 do G.bones[i] = { 0.0, 0.0, 0.0 } end
    G.emit_ik_clear(nil)
    if ctx.is_bones_ready() and game.photo and game.photo.clear_bones then
      ctx.call_photo("clear_bones", game.photo.clear_bones)
    end
    G.push_single(nil)
    G.sync_sliders()
    if show_toast then ctx.toast(T("btn.rst_a"), "info") end
  end

  -- The caller releases input and resets game.photo. Drop local state even if
  -- the world has already gone away, without touching native pose services.
  function G.reset_scene()
    G.cancel_drag()
    hover_axis, hover_bone, prev_mouse_left, bones_poll_tick = 0, 0, false, 0
    G.visible, G.drag_enabled, G.selected_idx = false, true, 5
    G.axis_lock, G.control_mode, G.anatomical_limits = 1, 1, true
    G.world_resolved, G.world_seq, G.world_pos = 0, 0, {}
    G.sel_axes = { { 1, 0, 0 }, { 0, 1, 0 }, { 0, 0, 1 } }
    G.root_off = { 0, 0, 0 }
    for i = 1, 19 do G.bones[i] = { 0, 0, 0 } end
    for c = 0, 4 do G.ik_targets[c] = { active = false, pos = { 0, 0, 0 } } end
    if not gizmo_panel then return end
    gizmo_panel:set_value(GW.show_cb, G.visible)
    gizmo_panel:set_value(GW.drag_cb, G.drag_enabled)
    gizmo_panel:set_value(GW.mode, G.control_mode)
    gizmo_panel:set_value(GW.anat_cb, G.anatomical_limits)
    gizmo_panel:set_value(GW.axis, G.axis_lock)
    G.sync_sliders()
    update_ik_status()
  end

  function G.build_ui(target_panel)
    gizmo_panel = target_panel
    GW = {}
    if not gizmo_panel then return end
    local L = ctx.get_L()
    gizmo_panel:section(T("sec.giz"), false)
    GW.status = gizmo_panel:text(T("st.giz_fmt", { n = G.world_resolved, b = L.bones[G.selected_idx] or T("bone.4"), st = T("gz.idle") }))
    GW.show_cb = gizmo_panel:checkbox(T("cb.gshow"), G.visible, function(on) G.toggle_visibility(on, false) end)
    gizmo_panel:same_line()
    GW.drag_cb = gizmo_panel:checkbox(T("cb.gdrag"), G.drag_enabled, function(on)
      G.drag_enabled = (on == true); if not G.drag_enabled then ctx.release_capture() end
    end)
    gizmo_panel:same_line()
    GW.hk = gizmo_panel:hotkey(T("hk"), G.hotkey, function(nk)
      G.rebind_hotkey(nk); ctx.set_status(T("st.g_hk", { key = tostring(nk) }))
    end)
    GW.mode = gizmo_panel:combo(T("c.cmode"), L.cmodes, G.control_mode, function(idx)
      G.control_mode = idx; ctx.release_capture(); G.update_status()
    end)
    GW.anat_cb = gizmo_panel:checkbox(T("cb.anat"), G.anatomical_limits, function(on)
      G.anatomical_limits = (on == true)
      if G.anatomical_limits then
        for i = 1, 19 do G.bones[i] = M.clamp_pyr_anatomical(i, G.bones[i]) end
        G.sync_sliders()
      end
      G.push_full(); G.update_status()
    end)
    GW.ik_status = gizmo_panel:text(T("st.ik_off"))
    GW.sens_sl = gizmo_panel:slider(T("sl.gsens"), 0.10, 2.00, G.sensitivity, function(v)
      G.sensitivity = M.round2(M.clamp(v, 0.10, 2.00))
    end)
    GW.bone = gizmo_panel:combo(T("c.bone"), L.bones, G.selected_idx, function(idx)
      if ui_suppress then return end
      G.selected_idx = idx; G.sync_sliders(); G.push_single(nil)
    end)
    GW.axis = gizmo_panel:combo(T("c.ax"), L.axes, G.axis_lock, function(idx) G.axis_lock = idx end)
    local function set_bone_axis(axis_idx, v)
      if ui_suppress then return end
      local b = G.bones[G.selected_idx]
      b[axis_idx] = M.round1(M.clamp(v, -180.0, 180.0))
      if G.anatomical_limits then b = M.clamp_pyr_anatomical(G.selected_idx, b); G.bones[G.selected_idx] = b end
      G.push_single(G.selected_idx); G.update_status()
    end
    GW.p = gizmo_panel:slider(T("sl.pit"), -180.0, 180.0, 0.0, function(v) set_bone_axis(1, v) end)
    GW.y = gizmo_panel:slider(T("sl.yaw"), -180.0, 180.0, 0.0, function(v) set_bone_axis(2, v) end)
    GW.r = gizmo_panel:slider(T("sl.rol"), -180.0, 180.0, 0.0, function(v) set_bone_axis(3, v) end)
    GW.rx = gizmo_panel:slider(T("sl.rx"), -1.5, 1.5, G.root_off[1], function(v)
      if ui_suppress then return end; G.root_off[1] = M.round2(M.clamp(v, -1.5, 1.5)); G.push_single(nil)
    end)
    GW.ry = gizmo_panel:slider(T("sl.ry"), -1.0, 1.0, G.root_off[2], function(v)
      if ui_suppress then return end; G.root_off[2] = M.round2(M.clamp(v, -1.0, 1.0)); G.push_single(nil)
    end)
    GW.rz = gizmo_panel:slider(T("sl.rz"), -1.5, 1.5, G.root_off[3], function(v)
      if ui_suppress then return end; G.root_off[3] = M.round2(M.clamp(v, -1.5, 1.5)); G.push_single(nil)
    end)
    gizmo_panel:button(T("btn.rst_b"), function()
      G.bones[G.selected_idx] = { 0.0, 0.0, 0.0 }
      if G.selected_idx == 1 then G.root_off = { 0.0, 0.0, 0.0 } end
      local ch = M.ik_slot_to_chain[G.selected_idx]
      if ch ~= nil then G.emit_ik_clear(ch) end
      G.sync_sliders(); G.push_single(G.selected_idx)
    end)
    gizmo_panel:same_line()
    gizmo_panel:button(T("btn.mir"), function()
      M.mirror_bones(G.bones, G.selected_idx, catalog.lr_pairs)
      G.sync_sliders(); G.push_full()
      ctx.toast(T("btn.mir"), "info")
    end)
    gizmo_panel:same_line()
    gizmo_panel:button(T("btn.rst_a"), function() G.reset_all(true) end)
    gizmo_panel:same_line()
    gizmo_panel:button(T("btn.clr_ik"), function()
      G.emit_ik_clear(nil); ctx.toast(T("btn.clr_ik"), "info")
    end)
    gizmo_panel:end_section()
    G.sync_sliders()
    update_ik_status()
  end

  function G.import_scene(b_src, resolve_ik_targets, pp)
    if type(b_src.anatomical_limits) == "boolean" then
      G.anatomical_limits = b_src.anatomical_limits
      if gizmo_panel and GW.anat_cb then gizmo_panel:set_value(GW.anat_cb, G.anatomical_limits) end
    end
    catalog.apply_custom_bones({ root_off = b_src.root_off, bones = b_src.pyr or b_src.bones }, G.root_off, G.bones, M.clamp, M.round1, M.round2)
    G.ik_targets = resolve_ik_targets(b_src, pp)
    if ctx.is_bones_ready() and game.photo and game.photo.clear_ik then
      ctx.call_photo("clear_ik", game.photo.clear_ik, nil)
    end
    for c = 0, 4 do
      if G.ik_targets[c] and G.ik_targets[c].active then
        if ctx.is_bones_ready() and game.photo and game.photo.set_ik_target then
          local p = G.ik_targets[c].pos
          ctx.call_photo("set_ik_target", game.photo.set_ik_target, c + 1, p[1], p[2], p[3])
        end
      end
    end
    update_ik_status()
    G.sync_sliders()
    G.push_full()
  end

  function G.step_canvas(mouse, w2s, cam_pose, unproj, l_out)
    if not G.visible then
      prev_mouse_left = false
      return false
    end
    local L = ctx.get_L()
    local out = M.step_gizmo_canvas({
      mouse = mouse, w2s = w2s, cam_pose = cam_pose, unproj = unproj, draw = bsx.draw,
      world_ready = ctx.is_world_ready(), mode = G.control_mode,
      drag_enabled = G.drag_enabled and not (l_out.dragging or l_out.consumed_click),
      sel_idx = G.selected_idx, bone_world_pos = G.world_pos, sel_axes = G.sel_axes,
      bones = G.bones, root_off = G.root_off, parents = catalog.bone_parents, names = L.bones, drag_hint = L.drag_hint,
      ik_targets = G.ik_targets, drag_axis = drag_axis, drag_state = drag_state, hover_axis = hover_axis,
      hover_bone = hover_bone, prev_mleft = prev_mouse_left, sens = G.sensitivity,
      anat_limits = G.anatomical_limits, axis_lock = G.axis_lock, seg_dist_fn = catalog.point_to_seg_dist,
    })
    drag_axis, drag_state, hover_axis, hover_bone, prev_mouse_left = out.drag_axis, out.drag_state, out.hover_axis, out.hover_bone, out.prev_mleft
    if out.sel_idx ~= G.selected_idx then G.selected_idx = out.sel_idx; G.sync_sliders() end
    local act = out.action
    if act then
      if act.kind == "release" then ctx.release_capture(); G.push_single(G.selected_idx); G.update_status()
      elseif act.kind == "started" then
        if not ctx.acquire_capture() then G.cancel_drag() end
        G.update_status()
      elseif act.kind == "select" then G.push_single(nil); G.update_status()
      elseif act.kind == "ik" then G.emit_ik_set(act.chain, act.pos)
      elseif act.kind == "root" then G.root_off = act.root; G.sync_sliders(); G.push_single(nil)
      elseif act.kind == "pyr" then G.bones[G.selected_idx] = act.pyr; G.sync_sliders(); G.push_single(G.selected_idx) end
    elseif out.status_dirty then G.update_status() end
    return true
  end

  return G
end

return M
