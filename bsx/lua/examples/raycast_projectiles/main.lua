-- Raycast Projectiles Cookbook (Lua API 7+, Changes tier)
-- Demonstrates R2 3D Havok raycast (`game.world.raycast_segment` + `game.world.raycast_dir`)
-- driving native `.effect` projectiles:
--   1. Gravity arc -> terrain hit -> downward raycast_dir surface-clamped ground hazard
--   2. Surface-normal bounce reflection `v' = v - 2(v·n)n` off wall (`z = -4356, nz = -1`)
--   3. Homing + piercing (`layer = 0x01` bypass after hitting actor sphere `Npc_Guard` key 1002)
--   4. Helical spiral trajectory stepped with `raycast_segment`
-- 100% native .effect visuals (no 2D overlay drawing).

local T = bsx.i18n.load()
local PROJECTILE_SECONDS = 3.0

local state = {
    world_ready = false,
    started = false,
    done = false,
    step = 0,
    projs = {},
    handles = {},
    metrics = { arc_hits = 0, bounces = 0, pierces = 0, zones = 0, spiral_steps = 0 },
    status_key = "status.waiting_world",
    status_vars = nil,
}

local panel, status_lbl

local function format_status()
    return T("status.line", { status = T(state.status_key, state.status_vars) })
end

local function set_status(key, vars)
    state.status_key = key
    state.status_vars = vars
    if panel and status_lbl then
        panel:set_text(status_lbl, format_status())
    end
end

local function pick_fx(query, fallback)
    if game.vfx and game.vfx.catalog then
        local ok, res = pcall(game.vfx.catalog, query, 20)
        if ok and type(res) == "table" then
            for i = 1, #res do
                local p = res[i].path
                if type(p) == "string" and not p:lower():find("pure_gpu", 1, true) then
                    return p
                end
            end
        end
    end
    return fallback
end

local function spawn_fx(path, x, y, z, scale, dur)
    local ok, h, err = pcall(game.vfx.spawn, { path = path, pos = { x, y, z }, scale = scale or 1.0, duration = dur or 2.5 })
    if not ok then err, h = h, nil end
    if not h then
        state.spawn_error = tostring(err)
        set_status("status.spawn_failed", { err = state.spawn_error })
        return nil
    end
    state.handles[#state.handles + 1] = h
    return h
end

local function detect_mock_world()
    if game.actors then
        local ok, _, err = pcall(game.actors, 1)
        local msg = (not ok and _) or err
        if type(msg) == "string" and msg:lower():find("mock world", 1, true) then
            return true
        end
    end
    if game.player_position then
        local ok, p, err = pcall(game.player_position)
        local msg = (not ok and p) or err
        if type(msg) == "string" and msg:lower():find("mock world", 1, true) then
            return true
        end
    end
    return false
end

local function clamp_ground_zone(fx_path, hx, hy, hz)
    local gx, gy, gz = hx, hy, hz
    if game.world and game.world.raycast_dir then
        local ok, hit = pcall(game.world.raycast_dir, hx, hy + 1.5, hz, 0.0, -1.0, 0.0, 12.0, 0x01)
        if ok and type(hit) == "table" and hit.hit then
            gx, gy, gz = hit.x, hit.y + 0.05, hit.z
            state.metrics.zones = state.metrics.zones + 1
        end
    end
    spawn_fx(fx_path, gx, gy, gz, 1.25, 3.0)
end

local function find_nearest_live_actor(px, py, pz)
    if game.actors and game.actors.nearby then
        local ok_n, near = pcall(game.actors.nearby, 50.0, 16)
        if ok_n and type(near) == "table" then
            for i = 1, #near do
                local a = near[i]
                if a and a.actor and not a.dead and not a.controlled and a.x and a.y and a.z then
                    return a
                end
            end
        end
    end
    if game.actors then
        local ok_a, list = pcall(game.actors, 64)
        if ok_a and type(list) == "table" then
            local best, best_d = nil, 50.0
            for i = 1, #list do
                local a = list[i]
                if a and not a.controlled and not a.dead and a.x and a.y and a.z then
                    local dx, dy, dz = a.x - px, a.y - py, a.z - pz
                    local d = math.sqrt(dx * dx + dy * dy + dz * dz)
                    if d < best_d then
                        best_d = d
                        best = a
                    end
                end
            end
            return best
        end
    end
    return nil
end

local function stop_handles()
    for i = 1, #state.handles do
        pcall(function() state.handles[i]:stop(0.0) end)
    end
    state.handles = {}
end

local function clear_demos()
    stop_handles()
    state.projs = {}
    state.started, state.world_ready = false, false
    set_status("status.waiting_world")
end

local function launch_demos()
    if not (game.vfx and game.vfx.spawn) then
        state.started = true
        set_status("status.read_only")
        return
    end
    -- The launch button can also run after a mid-world script reload. Only
    -- automatic launches need world_ready, which the host does not replay.
    stop_handles()
    state.projs = {}
    state.spawn_error = nil
    state.step = 0
    state.done = false
    state.metrics = { arc_hits = 0, bounces = 0, pierces = 0, zones = 0, spiral_steps = 0 }

    -- Query live player position, camera pose, and nearby actors first
    local ok_p, ppos = false, nil
    if game.player_position then
        ok_p, ppos = pcall(game.player_position)
    end
    local cam = nil
    if game.camera and game.camera.pose then
        local ok_c, c = pcall(game.camera.pose)
        if ok_c and type(c) == "table" and c.valid then cam = c end
    end
    local live_tgt = nil
    if ok_p and type(ppos) == "table" and ppos.x and ppos.y and ppos.z then
        live_tgt = find_nearest_live_actor(ppos.x, ppos.y, ppos.z)
    end

    state.is_mock = detect_mock_world()

    local fire_fx = pick_fx("fireball_loop", "effect/magic/fireball_loop.level.effect")
    local hit_fx  = pick_fx("fireball_hit", "effect/magic/fireball_hit.action.effect")
    local ice_fx  = pick_fx("frost_nova", "effect/magic/ice_frost_nova.action.effect")
    local shad_fx = pick_fx("shadow_vortex", "effect/magic/shadow_vortex.level.effect")

    if ok_p and type(ppos) == "table" and ppos.x and ppos.y and ppos.z then
        local fx, fy, fz
        if cam and cam.fwd_x and cam.fwd_y and cam.fwd_z then
            local fl = math.sqrt(cam.fwd_x * cam.fwd_x + cam.fwd_y * cam.fwd_y + cam.fwd_z * cam.fwd_z)
            if fl > 1e-4 then
                fx, fy, fz = cam.fwd_x / fl, cam.fwd_y / fl, cam.fwd_z / fl
            end
        end
        if not fx then
            local rad = math.rad(ppos.yaw_deg or 0.0)
            fx, fy, fz = math.sin(rad), 0.0, math.cos(rad)
        end
        local hlen = math.sqrt(fx * fx + fz * fz)
        local hfx, hfz = (hlen > 1e-4) and (fx / hlen) or 0.0, (hlen > 1e-4) and (fz / hlen) or 1.0
        local rx, rz = hfz, -hfx

        local ax, ay, az = ppos.x + hfx * 1.5, ppos.y + 1.5, ppos.z + hfz * 1.5
        local bx, by, bz = ppos.x + hfx * 1.5 + rx * 1.0, ppos.y + 1.3, ppos.z + hfz * 1.5 + rz * 1.0
        local px0, py0, pz0 = ppos.x + hfx * 1.5 - rx * 1.0, ppos.y + 1.2, ppos.z + hfz * 1.5 - rz * 1.0
        local sx0, sy0, sz0 = ppos.x + hfx * 1.5 - rx * 2.0, ppos.y + 1.2, ppos.z + hfz * 1.5 - rz * 2.0

        local p3_vx, p3_vy, p3_vz = fx * 22.0, fy * 22.0, fz * 22.0
        local tx, ty, tz = nil, nil, nil
        if live_tgt then
            tx, ty, tz = live_tgt.x, (live_tgt.y or ppos.y) + 1.0, live_tgt.z
            local dx, dy, dz = tx - px0, ty - py0, tz - pz0
            local dl = math.sqrt(dx * dx + dy * dy + dz * dz)
            if dl > 1e-4 then
                p3_vx, p3_vy, p3_vz = (dx / dl) * 22.0, (dy / dl) * 22.0, (dz / dl) * 22.0
            end
        end

        state.projs[1] = {
            kind = "arc",
            x = ax, y = ay, z = az,
            vx = hfx * 16.0, vy = 2.0, vz = hfz * 16.0,
            gravity = 14.0,
            fx = fire_fx, impact = hit_fx,
            h = spawn_fx(fire_fx, ax, ay, az, 1.1, PROJECTILE_SECONDS),
            alive = true,
        }
        state.projs[2] = {
            kind = "bounce",
            x = bx, y = by, z = bz,
            vx = fx * 24.0, vy = fy * 24.0, vz = fz * 24.0,
            bounces = 0, max_bounces = 2,
            fx = ice_fx, impact = ice_fx,
            h = spawn_fx(ice_fx, bx, by, bz, 1.0, PROJECTILE_SECONDS),
            alive = true,
        }
        state.projs[3] = {
            kind = "pierce",
            x = px0, y = py0, z = pz0,
            vx = p3_vx, vy = p3_vy, vz = p3_vz,
            tx = tx, ty = ty, tz = tz,
            pierced = {},
            fx = shad_fx, impact = hit_fx,
            h = spawn_fx(shad_fx, px0, py0, pz0, 1.0, PROJECTILE_SECONDS),
            alive = true,
        }
        state.projs[4] = {
            kind = "spiral",
            x = sx0, y = sy0, z = sz0,
            vx = hfx * 18.0, vy = 0.0, vz = hfz * 18.0,
            rx = rx, rz = rz,
            vis_x = sx0, vis_y = sy0, vis_z = sz0,
            age = 0.0,
            fx = fire_fx, impact = hit_fx,
            h = spawn_fx(fire_fx, sx0, sy0, sz0, 0.85, PROJECTILE_SECONDS),
            alive = true,
        }
    elseif state.is_mock then
        -- MockWorld offline test geometry: terrain y=612, wall z=-4356 (nz=-1), Npc_Guard (-10490, 613, -4370)
        state.projs[1] = {
            kind = "arc",
            x = -10500.0, y = 613.5, z = -4375.0,
            vx = 0.0, vy = 2.0, vz = 18.0,
            gravity = 14.0,
            fx = fire_fx, impact = hit_fx,
            h = spawn_fx(fire_fx, -10500.0, 613.5, -4375.0, 1.1, PROJECTILE_SECONDS),
            alive = true,
        }
        state.projs[2] = {
            kind = "bounce",
            x = -10500.0, y = 613.5, z = -4360.0,
            vx = 0.0, vy = 0.0, vz = 24.0,
            bounces = 0, max_bounces = 2,
            fx = ice_fx, impact = ice_fx,
            h = spawn_fx(ice_fx, -10500.0, 613.5, -4360.0, 1.0, PROJECTILE_SECONDS),
            alive = true,
        }
        state.projs[3] = {
            kind = "pierce",
            x = -10500.0, y = 613.0, z = -4375.0,
            vx = 20.0, vy = 0.0, vz = 10.0,
            tx = -10490.0, ty = 613.0, tz = -4370.0,
            pierced = {},
            fx = shad_fx, impact = hit_fx,
            h = spawn_fx(shad_fx, -10500.0, 613.0, -4375.0, 1.0, PROJECTILE_SECONDS),
            alive = true,
        }
        state.projs[4] = {
            kind = "spiral",
            x = -10502.0, y = 613.2, z = -4375.0,
            vx = 0.0, vy = 0.0, vz = 18.0,
            rx = 1.0, rz = 0.0,
            vis_x = -10502.0, vis_y = 613.2, vis_z = -4375.0,
            age = 0.0,
            fx = fire_fx, impact = hit_fx,
            h = spawn_fx(fire_fx, -10502.0, 613.2, -4375.0, 0.85, PROJECTILE_SECONDS),
            alive = true,
        }
    else
        set_status("status.waiting_pos")
        return
    end
    state.started = true
    if state.spawn_error then
        -- A partial launch must not leave invisible projectiles querying the world.
        stop_handles()
        state.projs = {}
        bsx.log("RAYCAST_PROJECTILES_WARN spawn failed: " .. state.spawn_error)
        return
    end
    state.last_t = os.clock()
    state.elapsed = 0.0
    set_status(state.is_mock and "status.launched_mock" or "status.launched_live")
end

local function step_projectiles(dt)
    for i = 1, #state.projs do
        local p = state.projs[i]
        if p.alive and not p.h:alive() then p.alive = false end
        if p.alive then
            p.age = (p.age or 0.0) + dt
            if p.kind == "arc" then
                p.vy = p.vy - p.gravity * dt
            elseif p.kind == "pierce" and p.tx then
                local dx, dy, dz = p.tx - p.x, p.ty - p.y, p.tz - p.z
                local len = math.sqrt(dx * dx + dy * dy + dz * dz)
                if len < 1.0 then
                    p.tx = nil
                else
                    local spd = math.sqrt(p.vx * p.vx + p.vy * p.vy + p.vz * p.vz)
                    p.vx, p.vy, p.vz = (dx / len) * spd, (dy / len) * spd, (dz / len) * spd
                end
            end

            local nx, ny, nz = p.x + p.vx * dt, p.y + p.vy * dt, p.z + p.vz * dt
            local sx1, sy1, sz1 = p.vis_x or p.x, p.vis_y or p.y, p.vis_z or p.z
            local sx2, sy2, sz2 = nx, ny, nz

            if p.kind == "spiral" then
                local th = p.age * 12.0
                local c = math.cos(th) * 0.45
                sx2 = nx + c * (p.rx or 1.0)
                sy2 = ny + math.sin(th) * 0.45
                sz2 = nz + c * (p.rz or 0.0)
                state.metrics.spiral_steps = state.metrics.spiral_steps + 1
            end

            local ok_rs, hit = pcall(game.world.raycast_segment, sx1, sy1, sz1, sx2, sy2, sz2, 0x55)
            if not ok_rs then hit = nil end
            if hit and hit.hit and hit.actor_key ~= 0 and p.pierced and p.pierced[hit.actor_key] then
                local ok_rs2, hit2 = pcall(game.world.raycast_segment, sx1, sy1, sz1, sx2, sy2, sz2, 0x01)
                hit = ok_rs2 and hit2 or nil
            end

            if hit and hit.hit then
                if p.kind == "bounce" and p.bounces < p.max_bounces then
                    local dot = p.vx * hit.nx + p.vy * hit.ny + p.vz * hit.nz
                    p.vx = p.vx - 2.0 * dot * hit.nx
                    p.vy = p.vy - 2.0 * dot * hit.ny
                    p.vz = p.vz - 2.0 * dot * hit.nz
                    p.x = hit.x + hit.nx * 0.08
                    p.y = hit.y + hit.ny * 0.08
                    p.z = hit.z + hit.nz * 0.08
                    p.bounces = p.bounces + 1
                    state.metrics.bounces = state.metrics.bounces + 1
                    spawn_fx(p.impact, hit.x, hit.y, hit.z, 0.8, 1.0)
                elseif p.kind == "pierce" and hit.actor_key ~= 0 then
                    p.pierced[hit.actor_key] = true
                    p.tx = nil
                    state.metrics.pierces = state.metrics.pierces + 1
                    spawn_fx(p.impact, hit.x, hit.y, hit.z, 0.9, 1.2)
                    p.x, p.y, p.z = nx, ny, nz
                    p.vis_x, p.vis_y, p.vis_z = sx2, sy2, sz2
                    pcall(function() p.h:set_transform({ x = sx2, y = sy2, z = sz2, scale = 1.0 }) end)
                else
                    if p.kind == "arc" then
                        state.metrics.arc_hits = state.metrics.arc_hits + 1
                        clamp_ground_zone(p.impact, hit.x, hit.y, hit.z)
                    else
                        spawn_fx(p.impact, hit.x, hit.y, hit.z, 1.1, 1.5)
                    end
                    if p.h then pcall(function() p.h:stop(0.05) end) end
                    p.alive = false
                end
            else
                p.x, p.y, p.z = nx, ny, nz
                p.vis_x, p.vis_y, p.vis_z = sx2, sy2, sz2
                pcall(function() p.h:set_transform({ x = sx2, y = sy2, z = sz2, scale = 1.0 }) end)
            end
        end
    end
end

local function build_panel()
    if not panel then return end
    panel:set_title(T("panel.title"))
    panel:clear()
    status_lbl = panel:text(format_status())
    panel:button(T("btn.launch"), function() launch_demos() end)
end

if bsx.ui and bsx.ui.panel then
    panel = bsx.ui.panel(T("panel.title"))
    if panel then build_panel() end
end

bsx.on("language_changed", function()
    build_panel()
end)

bsx.on("save_load", function(e)
    if not (e and e.replayed) then clear_demos() end
end)
pcall(bsx.on, "load_request", clear_demos)
pcall(bsx.on, "title_screen", clear_demos)
bsx.on("world_ready", function()
    clear_demos()
    state.world_ready = true
end)

bsx.on("frame", function()
    if state.world_ready and not state.started then
        launch_demos()
        return
    end
    if #state.projs == 0 then return end
    local now = os.clock()
    local dt = state.is_mock and (1.0 / 60.0) or (now - state.last_t)
    if dt <= 0.0 then return end
    state.last_t = now
    state.elapsed = state.elapsed + dt
    if state.elapsed >= PROJECTILE_SECONDS then
        state.projs = {}
    else
        step_projectiles(dt)
    end
    state.step = state.step + 1

    if not state.done and not state.spawn_error and
            ((state.is_mock and state.step >= 48) or state.elapsed >= PROJECTILE_SECONDS) then
        state.done = true
        if state.is_mock then
            assert(state.metrics.arc_hits >= 1, "expected arc ground hit")
            assert(state.metrics.zones >= 1, "expected surface-clamped zone")
            assert(state.metrics.bounces >= 1, "expected wall bounce")
            assert(state.metrics.pierces >= 1, "expected actor pierce")
            assert(state.metrics.spiral_steps >= 10, "expected spiral steps")
        end
        set_status("status.ok", {
            arc = state.metrics.arc_hits,
            zones = state.metrics.zones,
            bounces = state.metrics.bounces,
            pierces = state.metrics.pierces,
        })
        bsx.log(string.format("RAYCAST_PROJECTILES_OK arc=%d zones=%d bounces=%d pierces=%d spiral=%d",
            state.metrics.arc_hits, state.metrics.zones, state.metrics.bounces,
            state.metrics.pierces, state.metrics.spiral_steps))
    end
end)

function on_unload()
    stop_handles()
end
