-- Interactive 3D Transform Gizmo (Move / Rotate / Scale) rendered over bsx.draw + bsx.ui.mouse().
local M = {}

function M.create(ctx, P)
    local G = {}
    local clamp = P.clamp

    local drag = {
        active = false,
        op = 1,
        axis = 0, -- 1=X, 2=Y, 3=Z, 4=Center
        prev_left = false,
        start_mx = 0.0,
        start_my = 0.0,
        start_ox = 0.0,
        start_oy = 0.0,
        start_oz = 0.0,
        start_qx = 0.0,
        start_qy = 0.0,
        start_qz = 0.0,
        start_qw = 1.0,
        start_rx = 0.0,
        start_ry = 0.0,
        start_rz = 0.0,
        start_scale = 1.0,
        basis = nil,
        cam = nil,
        proj_x = 1.0,
        proj_y = 1.732,
        origin_x = 0.0,
        origin_y = 0.0,
        origin_z = 0.0,
        world_ax = 1.0,
        world_ay = 0.0,
        world_az = 0.0,
        tan_x = 1.0,
        tan_y = 0.0,
        tan_n2 = 1.0,
        per_px_x = 0.004,
        per_px_y = 0.004,
        center_sx = 0.0,
        center_sy = 0.0,
        start_angle = 0.0,
        start_ray_vx = 0.0,
        start_ray_vy = 0.0,
        start_ray_vz = 0.0,
        has_start_ray = false,
        last_dirty = false,
    }
    local draw_active = false

    local AXIS_COLS = { "#FF5252EE", "#4CD964EE", "#4DA3FFEE", "#E8EAEDEE" }
    local HOVER_COL = "#FFE066FF"
    local LOCAL_AXES = { { 1, 0, 0 }, { 0, 1, 0 }, { 0, 0, 1 } }

    local function quat_norm(x, y, z, w)
        local n2 = x * x + y * y + z * z + w * w
        if n2 > 1e-12 then
            local inv = 1.0 / math.sqrt(n2)
            return x * inv, y * inv, z * inv, w * inv
        end
        return 0.0, 0.0, 0.0, 1.0
    end

    local function quat_conj(x, y, z, w)
        return -x, -y, -z, w
    end

    local function quat_mul(ax, ay, az, aw, bx, by, bz, bw)
        return aw * bx + ax * bw + ay * bz - az * by,
               aw * by - ax * bz + ay * bw + az * bx,
               aw * bz + ax * by - ay * bx + az * bw,
               aw * bw - ax * bx - ay * by - az * bz
    end

    local function quat_rotate(qx, qy, qz, qw, vx, vy, vz)
        local tx = 2.0 * (qy * vz - qz * vy)
        local ty = 2.0 * (qz * vx - qx * vz)
        local tz = 2.0 * (qx * vy - qy * vx)
        return vx + qw * tx + (qy * tz - qz * ty),
               vy + qw * ty + (qz * tx - qx * tz),
               vz + qw * tz + (qx * ty - qy * tx)
    end

    local function quat_from_axis_angle(ax, ay, az, rad)
        local h = rad * 0.5
        local s = math.sin(h)
        return ax * s, ay * s, az * s, math.cos(h)
    end

    -- Matches bsx/lua/modules.cpp vfx_euler_deg_to_quat(rx, ry, rz) = q_y(ry) * q_x(rx) * q_z(rz)
    local function euler_yxz_to_quat(rx_deg, ry_deg, rz_deg)
        local half = math.pi / 360.0
        local hx, hy, hz = (rx_deg or 0.0) * half, (ry_deg or 0.0) * half, (rz_deg or 0.0) * half
        local cx, sx = math.cos(hx), math.sin(hx)
        local cy, sy = math.cos(hy), math.sin(hy)
        local cz, sz = math.cos(hz), math.sin(hz)
        return quat_norm(
            cy * sx * cz + sy * cx * sz,
            sy * cx * cz - cy * sx * sz,
            cy * cx * sz - sy * sx * cz,
            cy * cx * cz + sy * sx * sz
        )
    end

    local function wrap_deg(d)
        local a = (d + 180.0) % 360.0 - 180.0
        if a <= -180.0 then a = a + 360.0 end
        return a
    end

    local function quat_to_euler_yxz_deg(qx, qy, qz, qw)
        qx, qy, qz, qw = quat_norm(qx, qy, qz, qw)
        local s = clamp(2.0 * (qw * qx - qy * qz), -1.0, 1.0)
        local rx = math.asin(s)
        local ry, rz
        if math.abs(math.cos(rx)) > 1e-5 then
            ry = math.atan2(2.0 * (qx * qz + qw * qy), 1.0 - 2.0 * (qx * qx + qy * qy))
            rz = math.atan2(2.0 * (qx * qy + qw * qz), 1.0 - 2.0 * (qx * qx + qz * qz))
        else
            ry = math.atan2(-(2.0 * (qx * qz - qw * qy)), 1.0 - 2.0 * (qy * qy + qz * qz))
            rz = 0.0
        end
        return wrap_deg(math.deg(rx)), wrap_deg(math.deg(ry)), wrap_deg(math.deg(rz))
    end

    local function get_proj_xy(cam, vw, vh)
        if cam.proj_x and cam.proj_y and cam.proj_x > 0.05 and cam.proj_y > 0.05 then
            return cam.proj_x, cam.proj_y
        end
        local fov = clamp(cam.fov or 65.0, 15.0, 160.0)
        local ty = math.tan(math.rad(fov) * 0.5)
        local proj_y = 1.0 / math.max(1e-4, ty)
        local proj_x = proj_y / math.max(0.2, vw / math.max(1.0, vh))
        return proj_x, proj_y
    end

    local function project_pt(wx, wy, wz, cam, proj_x, proj_y, vw, vh)
        local dx, dy, dz = wx - cam.x, wy - cam.y, wz - cam.z
        local depth = dx * cam.fwd_x + dy * cam.fwd_y + dz * cam.fwd_z
        if depth <= 0.05 then return nil end
        if game.camera and game.camera.world_to_screen then
            local ok, res = pcall(game.camera.world_to_screen, wx, wy, wz)
            if ok and type(res) == "table" and res.visible then
                return res.x, res.y, res.depth or depth
            end
            return nil
        end
        local xc = dx * cam.right_x + dy * cam.right_y + dz * cam.right_z
        local yc = dx * cam.up_x + dy * cam.up_y + dz * cam.up_z
        local sx = ((xc * proj_x / depth) * 0.5 + 0.5) * vw
        local sy = (0.5 - (yc * proj_y / depth) * 0.5) * vh
        return sx, sy, depth
    end

    -- Analytical d(screen)/dt for moving origin + t * axis (matches Crimson Live Edit editor_math)
    local function move_tangent(ox, oy, oz, ax, ay, az, cam, proj_x, proj_y, vw, vh)
        local dx, dy, dz = ox - cam.x, oy - cam.y, oz - cam.z
        local xc = dx * cam.right_x + dy * cam.right_y + dz * cam.right_z
        local yc = dx * cam.up_x + dy * cam.up_y + dz * cam.up_z
        local zc = dx * cam.fwd_x + dy * cam.fwd_y + dz * cam.fwd_z
        if zc <= 0.05 then return 0.0, 0.0, 0.0 end
        local axc = ax * cam.right_x + ay * cam.right_y + az * cam.right_z
        local ayc = ax * cam.up_x + ay * cam.up_y + az * cam.up_z
        local azc = ax * cam.fwd_x + ay * cam.fwd_y + az * cam.fwd_z
        local inv_z2 = 1.0 / (zc * zc)
        local tx = 0.5 * vw * proj_x * (axc * zc - xc * azc) * inv_z2
        local ty = -0.5 * vh * proj_y * (ayc * zc - yc * azc) * inv_z2
        return tx, ty, tx * tx + ty * ty
    end

    local function unproject_ray_fallback(mx, my, cam, proj_x, proj_y, vw, vh)
        if game.camera and game.camera.unproject_ray then
            local ok, r = pcall(game.camera.unproject_ray, mx, my)
            if ok and type(r) == "table" and r.dx then
                return r.ox or cam.x, r.oy or cam.y, r.oz or cam.z, r.dx, r.dy, r.dz
            end
        end
        local ndc_x = (mx / math.max(1.0, vw)) * 2.0 - 1.0
        local ndc_y = 1.0 - (my / math.max(1.0, vh)) * 2.0
        local vx = cam.fwd_x + (ndc_x / proj_x) * cam.right_x + (ndc_y / proj_y) * cam.up_x
        local vy = cam.fwd_y + (ndc_x / proj_x) * cam.right_y + (ndc_y / proj_y) * cam.up_y
        local vz = cam.fwd_z + (ndc_x / proj_x) * cam.right_z + (ndc_y / proj_y) * cam.up_z
        local inv = 1.0 / math.max(1e-6, math.sqrt(vx * vx + vy * vy + vz * vz))
        return cam.x, cam.y, cam.z, vx * inv, vy * inv, vz * inv
    end

    local function ray_plane_dir(mx, my, ox, oy, oz, nx, ny, nz, cam, proj_x, proj_y, vw, vh)
        local rx, ry, rz, dx, dy, dz = unproject_ray_fallback(mx, my, cam, proj_x, proj_y, vw, vh)
        local denom = dx * nx + dy * ny + dz * nz
        if math.abs(denom) <= 0.08 then return nil end
        local t = ((ox - rx) * nx + (oy - ry) * ny + (oz - rz) * nz) / denom
        if t <= 0.05 then return nil end
        local hx = rx + t * dx - ox
        local hy = ry + t * dy - oy
        local hz = rz + t * dz - oz
        local dn = hx * nx + hy * ny + hz * nz
        hx, hy, hz = hx - dn * nx, hy - dn * ny, hz - dn * nz
        local len = math.sqrt(hx * hx + hy * hy + hz * hz)
        if len < 1e-4 then return nil end
        return hx / len, hy / len, hz / len
    end

    local function seg_dist(px, py, ax, ay, bx, by)
        local dx, dy = bx - ax, by - ay
        local n2 = dx * dx + dy * dy
        if n2 < 1e-4 then return math.sqrt((px - ax)^2 + (py - ay)^2) end
        local t = clamp(((px - ax) * dx + (py - ay) * dy) / n2, 0.0, 1.0)
        local cx, cy = ax + t * dx, ay + t * dy
        return math.sqrt((px - cx)^2 + (py - cy)^2)
    end

    local function snap_v(v, step)
        if not ctx.gizmo_snap or not step or step <= 0 then return v end
        return math.floor(v / step + 0.5) * step
    end

    local function resolve_basis(e, pose, bone, px, py, pz, p_actor)
        local rt = ctx.enchant_runtime[e.id]
        local same_live = rt and rt.active and (rt.bound_pose == nil or rt.bound_pose == pose) and
                          (rt.bound_sock == nil or rt.bound_sock == "" or rt.bound_sock == bone)
        if same_live and rt.handle and rt.handle.info then
            local ok, inf = pcall(function() return rt.handle:info() end)
            if ok and type(inf) == "table" and inf.alive and inf.attached and inf.parent_valid then
                local qx, qy, qz, qw = quat_norm(inf.parent_qx or 0, inf.parent_qy or 0, inf.parent_qz or 0, inf.parent_qw or 1)
                return {
                    px = inf.parent_x, py = inf.parent_y, pz = inf.parent_z,
                    qx = qx, qy = qy, qz = qz, qw = qw,
                    sx = inf.parent_sx or 1.0, sy = inf.parent_sy or 1.0, sz = inf.parent_sz or 1.0,
                    source = "Live",
                    source_key = "gizmo.src_live",
                    bone = (type(inf.bone) == "string" and #inf.bone > 0) and inf.bone or bone,
                }
            end
        end
        if game.vfx and game.vfx.socket_transform then
            local ok, st = pcall(game.vfx.socket_transform, bone, p_actor or 0)
            if ok and type(st) == "table" and st.valid then
                local qx, qy, qz, qw = quat_norm(st.qx or 0, st.qy or 0, st.qz or 0, st.qw or 1)
                return {
                    px = st.x, py = st.y, pz = st.z,
                    qx = qx, qy = qy, qz = qz, qw = qw,
                    sx = st.sx or 1.0, sy = st.sy or 1.0, sz = st.sz or 1.0,
                    source = st.matched and "Socket" or "Root",
                    source_key = st.matched and "gizmo.src_socket" or "gizmo.src_root",
                    bone = bone,
                }
            end
        end
        return {
            px = px, py = py + 1.15, pz = pz,
            qx = 0.0, qy = 0.0, qz = 0.0, qw = 1.0,
            sx = 1.0, sy = 1.0, sz = 1.0,
            source = "Approx",
            source_key = "gizmo.src_approx",
            bone = bone,
        }
    end

    local function compose_origin(b, ox, oy, oz)
        local rx, ry, rz = quat_rotate(b.qx, b.qy, b.qz, b.qw, (b.sx or 1.0) * ox, (b.sy or 1.0) * oy, (b.sz or 1.0) * oz)
        return b.px + rx, b.py + ry, b.pz + rz
    end

    local function push_live_transform(e, pose)
        local rt = ctx.enchant_runtime[e.id]
        if rt and rt.handle and rt.handle.set_transform and (rt.bound_pose == nil or rt.bound_pose == pose) then
            local pdata = P.get_pose(e, pose)
            pcall(function()
                rt.handle:set_transform({
                    x = pdata.offset_x or 0.0,
                    y = pdata.offset_y or 0.0,
                    z = pdata.offset_z or 0.0,
                    rx = pdata.rx or 0.0,
                    ry = pdata.ry or 0.0,
                    rz = pdata.rz or 0.0,
                    scale = pdata.scale or 1.0,
                })
            end)
            if ctx.make_enchant_xf_key then
                rt.last_xf_key = ctx.make_enchant_xf_key(e, pose)
            end
        end
    end

    local function finish_drag(sync_ui_fn, save_dirty)
        if not drag.active then return end
        local was_dirty = drag.last_dirty
        drag.active = false
        drag.last_dirty = false
        drag.axis = 0
        if save_dirty and was_dirty then
            if ctx.save_stores then ctx.save_stores() end
            if sync_ui_fn then sync_ui_fn() end
        end
    end

    function G.clear()
        if draw_active and bsx.draw and bsx.draw.clear then
            pcall(bsx.draw.clear)
        end
        draw_active = false
        drag.active = false
        drag.last_dirty = false
        drag.axis = 0
        drag.prev_left = false
    end

    function G.update(px, py, pz, p_actor, sync_ui_fn)
        if type(p_actor) == "function" and sync_ui_fn == nil then
            sync_ui_fn = p_actor
            p_actor = 0
        end
        if not ctx.gizmo_enabled or not px then
            finish_drag(sync_ui_fn, true)
            if draw_active or drag.active then G.clear() end
            return
        end
        if not (bsx.draw and bsx.draw.line and bsx.draw.clear) then return end

        local m = bsx.ui and bsx.ui.mouse and bsx.ui.mouse() or {
            x = -1, y = -1, left = false, shift = false,
            viewport_w = 1920, viewport_h = 1080, overlay_open = false, ui_hovered = false, focused = false
        }
        if not m.overlay_open then
            finish_drag(sync_ui_fn, true)
            G.clear()
            return
        end

        local cam = game.camera and game.camera.pose and game.camera.pose() or nil
        if not cam or not cam.valid then
            finish_drag(sync_ui_fn, true)
            if draw_active then G.clear() end
            return
        end

        local vw = math.max(320.0, m.viewport_w or 1920.0)
        local vh = math.max(240.0, m.viewport_h or 1080.0)
        local proj_x, proj_y = get_proj_xy(cam, vw, vh)
        local e = ctx.selected_enchant()
        local pose = (ctx.active_edit_pose and ctx.active_edit_pose(e)) or "drawn"
        local pdata = P.get_pose(e, pose)
        local bone = (ctx.resolve_enchant_socket and ctx.resolve_enchant_socket(e, pose)) or pdata.socket or ""
        local op = clamp(math.floor(ctx.gizmo_mode or 1), 1, 3)

        local basis = resolve_basis(e, pose, bone, px, py, pz, p_actor)
        local ox, oy, oz = compose_origin(basis, pdata.offset_x or 0.0, pdata.offset_y or 0.0, pdata.offset_z or 0.0)
        local csx, csy, cdepth = project_pt(ox, oy, oz, cam, proj_x, proj_y, vw, vh)
        if not csx or not cdepth or cdepth < 0.05 then
            finish_drag(sync_ui_fn, true)
            if draw_active then G.clear() end
            return
        end

        local basis_axes = {
            { quat_rotate(basis.qx, basis.qy, basis.qz, basis.qw, 1, 0, 0) },
            { quat_rotate(basis.qx, basis.qy, basis.qz, basis.qw, 0, 1, 0) },
            { quat_rotate(basis.qx, basis.qy, basis.qz, basis.qw, 0, 0, 1) },
        }
        local ring_u = { basis_axes[2], basis_axes[1], basis_axes[1] }
        local ring_v = { basis_axes[3], basis_axes[3], basis_axes[2] }
        local reach = clamp((cdepth / proj_y) * (112.0 / (0.5 * vh)), 0.12, 1.8)

        local tips = {}
        for ax = 1, 3 do
            local a = basis_axes[ax]
            tips[ax] = { project_pt(ox + a[1] * reach, oy + a[2] * reach, oz + a[3] * reach, cam, proj_x, proj_y, vw, vh) }
        end

        local can_interact = m.focused and m.overlay_open and not m.ui_hovered
        local hover_axis = 0

        if not drag.active then
            local best_d = 16.0
            local dc = math.sqrt((m.x - csx)^2 + (m.y - csy)^2)
            if dc <= 15.0 then
                hover_axis = 4
                best_d = dc
            end
            if op == 2 then
                local rr = reach * 0.85
                for ax = 1, 3 do
                    local u, v = ring_u[ax], ring_v[ax]
                    local prev_x, prev_y = nil, nil
                    for seg = 0, 28 do
                        local ang = (seg / 28.0) * math.pi * 2.0
                        local ca, sa = math.cos(ang) * rr, math.sin(ang) * rr
                        local sx, sy = project_pt(
                            ox + u[1] * ca + v[1] * sa,
                            oy + u[2] * ca + v[2] * sa,
                            oz + u[3] * ca + v[3] * sa,
                            cam, proj_x, proj_y, vw, vh)
                        if sx and prev_x then
                            local d = seg_dist(m.x, m.y, prev_x, prev_y, sx, sy)
                            if d < best_d then
                                best_d = d
                                hover_axis = ax
                            end
                        end
                        prev_x, prev_y = sx, sy
                    end
                end
            else
                for ax = 1, 3 do
                    local tx, ty = tips[ax][1], tips[ax][2]
                    if tx then
                        local d = seg_dist(m.x, m.y, csx, csy, tx, ty)
                        if d < best_d then
                            best_d = d
                            hover_axis = ax
                        end
                    end
                end
            end

            if can_interact and m.left and not drag.prev_left and hover_axis > 0 then
                drag.active = true
                drag.op = op
                drag.axis = hover_axis
                drag.start_mx, drag.start_my = m.x, m.y
                drag.start_ox = pdata.offset_x or 0.0
                drag.start_oy = pdata.offset_y or 0.0
                drag.start_oz = pdata.offset_z or 0.0
                drag.start_rx = pdata.rx or 0.0
                drag.start_ry = pdata.ry or 0.0
                drag.start_rz = pdata.rz or 0.0
                drag.start_qx, drag.start_qy, drag.start_qz, drag.start_qw =
                    euler_yxz_to_quat(drag.start_rx, drag.start_ry, drag.start_rz)
                drag.start_scale = pdata.scale or 1.0
                drag.basis = basis
                drag.cam = cam
                drag.proj_x, drag.proj_y = proj_x, proj_y
                drag.origin_x, drag.origin_y, drag.origin_z = ox, oy, oz
                drag.center_sx, drag.center_sy = csx, csy
                drag.start_angle = math.atan2(m.y - csy, m.x - csx)
                drag.last_dirty = false
                drag.has_start_ray = false

                local d_depth = (ox - cam.x) * cam.fwd_x + (oy - cam.y) * cam.fwd_y + (oz - cam.z) * cam.fwd_z
                drag.per_px_x = (2.0 * math.max(0.1, d_depth)) / (vw * proj_x)
                drag.per_px_y = (2.0 * math.max(0.1, d_depth)) / (vh * proj_y)

                if hover_axis >= 1 and hover_axis <= 3 then
                    local wa = basis_axes[hover_axis]
                    drag.world_ax, drag.world_ay, drag.world_az = wa[1], wa[2], wa[3]
                    local tx, ty, n2 = move_tangent(ox, oy, oz, wa[1], wa[2], wa[3], cam, proj_x, proj_y, vw, vh)
                    if n2 >= 16.0 then
                        drag.tan_x, drag.tan_y, drag.tan_n2 = tx, ty, n2
                    elseif tips[hover_axis][1] then
                        local sdx = (tips[hover_axis][1] - csx) / math.max(0.05, reach)
                        local sdy = (tips[hover_axis][2] - csy) / math.max(0.05, reach)
                        local sn2 = sdx * sdx + sdy * sdy
                        if sn2 >= 16.0 then
                            drag.tan_x, drag.tan_y, drag.tan_n2 = sdx, sdy, sn2
                        else
                            drag.tan_x, drag.tan_y, drag.tan_n2 = 100.0, 0.0, 10000.0
                        end
                    else
                        drag.tan_x, drag.tan_y, drag.tan_n2 = 100.0, 0.0, 10000.0
                    end
                    if op == 2 then
                        local rvx, rvy, rvz = ray_plane_dir(
                            m.x, m.y, ox, oy, oz, wa[1], wa[2], wa[3], cam, proj_x, proj_y, vw, vh)
                        if rvx then
                            drag.has_start_ray = true
                            drag.start_ray_vx, drag.start_ray_vy, drag.start_ray_vz = rvx, rvy, rvz
                        end
                    end
                end
            end
        else
            if not m.left or not m.focused then
                finish_drag(sync_ui_fn, true)
            else
                local fine = m.shift and 0.15 or 1.0
                local dx = m.x - drag.start_mx
                local dy = m.y - drag.start_my
                local db = drag.basis or basis
                local dcam = drag.cam or cam
                if drag.op == 1 then -- Move
                    if drag.axis == 4 then
                        local dwx = dcam.right_x * (dx * drag.per_px_x * fine) - dcam.up_x * (dy * drag.per_px_y * fine)
                        local dwy = dcam.right_y * (dx * drag.per_px_x * fine) - dcam.up_y * (dy * drag.per_px_y * fine)
                        local dwz = dcam.right_z * (dx * drag.per_px_x * fine) - dcam.up_z * (dy * drag.per_px_y * fine)
                        local cqx, cqy, cqz, cqw = quat_conj(db.qx, db.qy, db.qz, db.qw)
                        local dlx, dly, dlz = quat_rotate(cqx, cqy, cqz, cqw, dwx, dwy, dwz)
                        local inv_sx = 1.0 / math.max(0.01, math.abs(db.sx or 1.0))
                        local inv_sy = 1.0 / math.max(0.01, math.abs(db.sy or 1.0))
                        local inv_sz = 1.0 / math.max(0.01, math.abs(db.sz or 1.0))
                        P.set_pose_field(e, pose, "offset_x", clamp(snap_v(drag.start_ox + dlx * inv_sx, 0.05), -2.0, 2.0))
                        P.set_pose_field(e, pose, "offset_y", clamp(snap_v(drag.start_oy + dly * inv_sy, 0.05), -2.0, 2.0))
                        P.set_pose_field(e, pose, "offset_z", clamp(snap_v(drag.start_oz + dlz * inv_sz, 0.05), -2.0, 2.0))
                    else
                        local dt_world = ((dx * drag.tan_x + dy * drag.tan_y) / drag.tan_n2) * fine
                        local scale_ax = (drag.axis == 1 and db.sx) or (drag.axis == 2 and db.sy) or db.sz or 1.0
                        local delta_local = dt_world / math.max(0.01, math.abs(scale_ax))
                        if drag.axis == 1 then P.set_pose_field(e, pose, "offset_x", clamp(snap_v(drag.start_ox + delta_local, 0.05), -2.0, 2.0))
                        elseif drag.axis == 2 then P.set_pose_field(e, pose, "offset_y", clamp(snap_v(drag.start_oy + delta_local, 0.05), -2.0, 2.0))
                        elseif drag.axis == 3 then P.set_pose_field(e, pose, "offset_z", clamp(snap_v(drag.start_oz + delta_local, 0.05), -2.0, 2.0)) end
                    end
                elseif drag.op == 2 then -- Rotate
                    local ang_rad = nil
                    if drag.axis >= 1 and drag.axis <= 3 then
                        if drag.has_start_ray then
                            local cvx, cvy, cvz = ray_plane_dir(
                                m.x, m.y, drag.origin_x, drag.origin_y, drag.origin_z,
                                drag.world_ax, drag.world_ay, drag.world_az,
                                dcam, drag.proj_x, drag.proj_y, vw, vh)
                            if cvx then
                                local cx = drag.start_ray_vy * cvz - drag.start_ray_vz * cvy
                                local cy = drag.start_ray_vz * cvx - drag.start_ray_vx * cvz
                                local cz = drag.start_ray_vx * cvy - drag.start_ray_vy * cvx
                                local sin_a = drag.world_ax * cx + drag.world_ay * cy + drag.world_az * cz
                                local cos_a = drag.start_ray_vx * cvx + drag.start_ray_vy * cvy + drag.start_ray_vz * cvz
                                ang_rad = math.atan2(sin_a, cos_a)
                            end
                        end
                        if not ang_rad then
                            local cur_ang = math.atan2(m.y - drag.center_sy, m.x - drag.center_sx)
                            local da = cur_ang - drag.start_angle
                            if da > math.pi then da = da - math.pi * 2.0 elseif da < -math.pi then da = da + math.pi * 2.0 end
                            local fdot = drag.world_ax * dcam.fwd_x + drag.world_ay * dcam.fwd_y + drag.world_az * dcam.fwd_z
                            ang_rad = (fdot >= 0.0) and da or -da
                        end
                        local da_deg = math.deg(ang_rad) * fine
                        if ctx.gizmo_snap then da_deg = snap_v(da_deg, 5.0) end
                        local lax = LOCAL_AXES[drag.axis]
                        local dqx, dqy, dqz, dqw = quat_from_axis_angle(lax[1], lax[2], lax[3], math.rad(da_deg))
                        local nqx, nqy, nqz, nqw = quat_mul(dqx, dqy, dqz, dqw, drag.start_qx, drag.start_qy, drag.start_qz, drag.start_qw)
                        local nr_x, nr_y, nr_z = quat_to_euler_yxz_deg(nqx, nqy, nqz, nqw)
                        P.set_pose_field(e, pose, "rx", nr_x)
                        P.set_pose_field(e, pose, "ry", nr_y)
                        P.set_pose_field(e, pose, "rz", nr_z)
                    else
                        local da = (dx * 0.35) * fine
                        if ctx.gizmo_snap then da = snap_v(da, 5.0) end
                        P.set_pose_field(e, pose, "ry", wrap_deg(drag.start_ry + da))
                    end
                else -- Scale
                    local delta_m
                    if drag.axis == 4 then
                        delta_m = (dx - dy) * 0.005 * fine
                    else
                        delta_m = ((dx * drag.tan_x + dy * drag.tan_y) / drag.tan_n2) * fine
                    end
                    local next_s = drag.start_scale * math.exp(delta_m * 1.4)
                    P.set_pose_field(e, pose, "scale", clamp(snap_v(next_s, 0.05), 0.05, 5.0))
                end
                drag.last_dirty = true
                pdata = P.get_pose(e, pose)
                push_live_transform(e, pose)
            end
        end
        drag.prev_left = (m.left == true)

        -- Re-compose origin & tips after drag edits for zero 1-frame visual lag
        ox, oy, oz = compose_origin(basis, pdata.offset_x or 0.0, pdata.offset_y or 0.0, pdata.offset_z or 0.0)
        csx, csy, cdepth = project_pt(ox, oy, oz, cam, proj_x, proj_y, vw, vh)
        if not csx or not cdepth or cdepth < 0.05 then
            if draw_active then
                pcall(bsx.draw.clear)
                draw_active = false
            end
            return
        end
        reach = clamp((cdepth / proj_y) * (112.0 / (0.5 * vh)), 0.12, 1.8)
        for ax = 1, 3 do
            local a = basis_axes[ax]
            tips[ax] = { project_pt(ox + a[1] * reach, oy + a[2] * reach, oz + a[3] * reach, cam, proj_x, proj_y, vw, vh) }
        end

        pcall(bsx.draw.clear)
        draw_active = true
        local active_ax = drag.active and drag.axis or hover_axis

        if op == 2 then
            local rr = reach * 0.85
            for ax = 1, 3 do
                local col = (active_ax == ax) and HOVER_COL or AXIS_COLS[ax]
                local th = (active_ax == ax) and 3.4 or 2.2
                local u, v = ring_u[ax], ring_v[ax]
                local prev_x, prev_y = nil, nil
                for seg = 0, 28 do
                    local ang = (seg / 28.0) * math.pi * 2.0
                    local ca, sa = math.cos(ang) * rr, math.sin(ang) * rr
                    local sx, sy = project_pt(
                        ox + u[1] * ca + v[1] * sa,
                        oy + u[2] * ca + v[2] * sa,
                        oz + u[3] * ca + v[3] * sa,
                        cam, proj_x, proj_y, vw, vh)
                    if sx and prev_x then
                        pcall(bsx.draw.line, prev_x, prev_y, sx, sy, col, th)
                    end
                    prev_x, prev_y = sx, sy
                end
            end
            -- Draw current local rotation preview tripod
            local eqx, eqy, eqz, eqw = euler_yxz_to_quat(pdata.rx or 0.0, pdata.ry or 0.0, pdata.rz or 0.0)
            local wqx, wqy, wqz, wqw = quat_mul(basis.qx, basis.qy, basis.qz, basis.qw, eqx, eqy, eqz, eqw)
            local p_len = reach * 0.48
            for ax = 1, 3 do
                local la = LOCAL_AXES[ax]
                local pxw, pyw, pzw = quat_rotate(wqx, wqy, wqz, wqw, la[1], la[2], la[3])
                local psx, psy = project_pt(ox + pxw * p_len, oy + pyw * p_len, oz + pzw * p_len, cam, proj_x, proj_y, vw, vh)
                if psx then
                    pcall(bsx.draw.line, csx, csy, psx, psy, AXIS_COLS[ax], 1.8)
                end
            end
        else
            local labels = { "X", "Y", "Z" }
            for ax = 1, 3 do
                local tx, ty = tips[ax][1], tips[ax][2]
                if tx then
                    local col = (active_ax == ax) and HOVER_COL or AXIS_COLS[ax]
                    local th = (active_ax == ax) and 3.8 or 2.5
                    pcall(bsx.draw.line, csx, csy, tx, ty, col, th)
                    if op == 1 then
                        local adx, ady = tx - csx, ty - csy
                        local alen = math.sqrt(adx * adx + ady * ady)
                        if alen >= 12.0 then
                            local ux, uy = adx / alen, ady / alen
                            local pxn, pyn = -uy, ux
                            pcall(bsx.draw.line, tx, ty, tx - ux * 11.0 + pxn * 5.0, ty - uy * 11.0 + pyn * 5.0, col, th)
                            pcall(bsx.draw.line, tx, ty, tx - ux * 11.0 - pxn * 5.0, ty - uy * 11.0 - pyn * 5.0, col, th)
                        else
                            pcall(bsx.draw.circle, tx, ty, 5.5, col, true)
                        end
                    else
                        pcall(bsx.draw.rect, tx - 5.5, ty - 5.5, 11.0, 11.0, col, true)
                    end
                    if bsx.draw.text then
                        pcall(bsx.draw.text, tx + 9, ty - 8, labels[ax], col, 1.0)
                    end
                end
            end
        end

        local ccol = (active_ax == 4) and HOVER_COL or AXIS_COLS[4]
        pcall(bsx.draw.circle, csx, csy, 11.0, ccol, false)
        pcall(bsx.draw.circle, csx, csy, 4.0, ccol, true)

        -- Draw 3D blade reference guide (after axes so X-axis line stays draw_calls[1])
        if ctx.resolve_blade_segment then
            local seg = ctx.resolve_blade_segment(e, pose, p_actor)
            if seg and (seg.length or 0.0) >= 0.05 then
                local mx = (seg.bx + seg.tx) * 0.5
                local my = (seg.by + seg.ty) * 0.5
                local mz = (seg.bz + seg.tz) * 0.5
                local bwx, bwy, bwz = compose_origin(basis, seg.bx, seg.by, seg.bz)
                local mwx, mwy, mwz = compose_origin(basis, mx, my, mz)
                local twx, twy, twz = compose_origin(basis, seg.tx, seg.ty, seg.tz)
                local bsx_p, bsy_p = project_pt(bwx, bwy, bwz, cam, proj_x, proj_y, vw, vh)
                local msx_p, msy_p = project_pt(mwx, mwy, mwz, cam, proj_x, proj_y, vw, vh)
                local tsx_p, tsy_p = project_pt(twx, twy, twz, cam, proj_x, proj_y, vw, vh)
                if bsx_p and tsx_p then
                    pcall(bsx.draw.line, bsx_p, bsy_p, tsx_p, tsy_p, "#FFD166BB", 2.0)
                end
                if bsx_p then
                    pcall(bsx.draw.circle, bsx_p, bsy_p, 4.0, "#FFD166DD", true)
                    if bsx.draw.text then pcall(bsx.draw.text, bsx_p + 6, bsy_p - 6, P.tr(ctx, "gizmo.base", "Base"), "#FFD166EE", 0.9) end
                end
                if msx_p then
                    pcall(bsx.draw.circle, msx_p, msy_p, 3.5, "#FFD166CC", true)
                    if bsx.draw.text then pcall(bsx.draw.text, msx_p + 6, msy_p - 6, P.tr(ctx, "gizmo.mid", "Mid"), "#FFD166DD", 0.9) end
                end
                if tsx_p then
                    pcall(bsx.draw.circle, tsx_p, tsy_p, 4.0, "#FFD166EE", true)
                    if bsx.draw.text then pcall(bsx.draw.text, tsx_p + 6, tsy_p - 6, P.tr(ctx, "gizmo.tip", "Tip"), "#FFD166FF", 0.9) end
                end
            end
        end

        if bsx.draw.text then
            local mkey = P.GIZMO_MODE_KEYS and P.GIZMO_MODE_KEYS[op] or "gizmo.mode_move"
            local mname = P.tr(ctx, mkey, P.GIZMO_MODES[op] or "Move")
            local bname = (basis.bone and #basis.bone > 0) and basis.bone or P.tr(ctx, "gizmo.src_root", "Root")
            local pose_tag = (pose == "sheathed") and P.tr(ctx, "pose.sheathed", "Sheathed") or P.tr(ctx, "pose.drawn", "Drawn")
            local src_txt = P.tr(ctx, basis.source_key or "gizmo.src_socket", basis.source or "Socket")
            local info_txt = P.trim_text(P.tr(ctx, "text.gizmo_hud", {
                mode = mname,
                snap = ctx.gizmo_snap and P.tr(ctx, "gizmo.snap_suffix", "+Snap") or "",
                pose = pose_tag,
                src = src_txt,
                bone = bname,
                layer = e.name or P.tr(ctx, "gizmo.default_layer", "Layer"),
                ox = string.format("%.2f", pdata.offset_x or 0),
                oy = string.format("%.2f", pdata.offset_y or 0),
                oz = string.format("%.2f", pdata.offset_z or 0),
                rx = string.format("%.0f", pdata.rx or 0),
                ry = string.format("%.0f", pdata.ry or 0),
                rz = string.format("%.0f", pdata.rz or 0),
                scale = string.format("%.2f", pdata.scale or 1),
            }, "3D Gizmo [{mode}{snap} | {pose} | {src}:{bone}] {layer} | Pos=({ox}, {oy}, {oz}) Rot=({rx}, {ry}, {rz}) Scale={scale} | Drag axis/ring (Shift=Fine)"), 250)
            pcall(bsx.draw.rect, 20, 18, math.min(vw - 40, #info_txt * 7.6 + 24), 28, "#0F141CCC", true)
            pcall(bsx.draw.text, 30, 25, info_txt, "#E8EAEDFF", 1.0)
        end
    end

    return G
end

return M
