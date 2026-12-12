-- Composable Multi-Stage Spellcraft Recipe Engine (Lua API 7+)
-- Host-agnostic library: zero script-specific globals or UI references.
-- Supports 3 stages (Cast -> 9 Motion modes + Trail -> Impact + Ground Zone + SFX + Damage),
-- 3D Havok raycast physics, pure-GPU fail-closed playback, spawn-time tethers, triggers, and combos.

local CatalogResolver = require("lib.catalog_resolver")

local M = {}

M.MOTION_MODES = {
    "straight", "arc", "homing", "bounce", "spiral", "orbit", "ring", "follow", "beam"
}

M.TRIGGER_TYPES = {
    "hotkey", "combat_damage", "weapon_draw", "weapon_swap", "battle_state", "hit", "death", "low_hp"
}

M.DEFAULT_COMBOS = {
    {
        id = "thermal_shatter",
        name = "Thermal Shatter",
        a = "Fire",
        b = "Frost",
        element = "Frost",
        bonus_damage_mult = 1.45,
        impact = { terms = { "frost_nova", "explosion", "ice", "fireball_hit" }, prefer_level = false, scale = 1.6, duration = 2.2 },
        ground_zone = { terms = { "ice", "frost", "shadow_vortex", "aura" }, prefer_level = true, scale = 1.35, duration = 3.5, radius = 4.5, tick_interval = 0.6, damage_mult = 0.25 },
    },
    {
        id = "tempest_vortex",
        name = "Tempest Vortex",
        a = "Storm",
        b = "Wind",
        element = "Storm",
        bonus_damage_mult = 1.5,
        impact = { terms = { "tornado", "lightning", "wind", "storm" }, prefer_level = false, scale = 1.6, duration = 2.2 },
        ground_zone = { terms = { "tornado", "wind", "lightning", "vortex" }, prefer_level = true, scale = 1.4, duration = 3.5, radius = 5.0, tick_interval = 0.5, damage_mult = 0.28 },
    },
    {
        id = "hellfire_singularity",
        name = "Hellfire Singularity",
        a = "Shadow",
        b = "Fire",
        element = "Shadow",
        bonus_damage_mult = 1.6,
        impact = { terms = { "shadow", "vortex", "explosion", "fireball_hit" }, prefer_level = false, scale = 1.7, duration = 2.4 },
        ground_zone = { terms = { "shadow_vortex", "fireball_loop", "shadow", "inferno" }, prefer_level = true, scale = 1.45, duration = 4.0, radius = 4.8, tick_interval = 0.55, damage_mult = 0.30 },
    },
    {
        id = "judgment_arc",
        name = "Judgment Arc",
        a = "Holy",
        b = "Storm",
        element = "Holy",
        bonus_damage_mult = 1.5,
        impact = { terms = { "lightning", "holy", "shield", "radiant" }, prefer_level = false, scale = 1.6, duration = 2.2 },
        ground_zone = { terms = { "holy_shield", "holy", "aura", "shield" }, prefer_level = true, scale = 1.35, duration = 3.5, radius = 4.5, tick_interval = 0.6, damage_mult = 0.22 },
    },
}

local function clamp(v, lo, hi)
    if type(v) ~= "number" or v ~= v then return lo end
    if v < lo then return lo end
    if v > hi then return hi end
    return v
end

local function finite_num(v, fallback)
    local n = tonumber(v)
    if type(n) ~= "number" or n ~= n or n == math.huge or n == -math.huge then
        return fallback
    end
    return n
end

local function has_xyz(t)
    return type(t) == "table" and type(t.x) == "number" and type(t.y) == "number" and type(t.z) == "number"
end

local function normalize_element(el)
    local lo = tostring(el or "Magic"):lower()
    if lo == "fire" then return "Fire" end
    if lo == "frost" or lo == "ice" then return "Frost" end
    if lo == "storm" or lo == "lightning" then return "Storm" end
    if lo == "shadow" or lo == "dark" then return "Shadow" end
    if lo == "holy" or lo == "radiant" then return "Holy" end
    if lo == "wind" or lo == "air" then return "Wind" end
    if lo == "magic" or lo == "arcane" then return "Magic" end
    return "Other"
end

local function clamp_scale(val)
    if type(val) == "table" then
        local sx = clamp(finite_num(val.x, finite_num(val.scale_x, finite_num(val[1], 1.0))), 0.01, 50.0)
        local sy = clamp(finite_num(val.y, finite_num(val.scale_y, finite_num(val[2], sx))), 0.01, 50.0)
        local sz = clamp(finite_num(val.z, finite_num(val.scale_z, finite_num(val[3], sx))), 0.01, 50.0)
        return { x = sx, y = sy, z = sz }
    end
    local s = finite_num(val, nil)
    if s ~= nil then
        return clamp(s, 0.01, 50.0)
    end
    return 1.0
end

local function scale_mult(val, mult)
    local m = finite_num(mult, 1.0)
    if type(val) == "table" then
        local sx = finite_num(val.x, finite_num(val.scale_x, finite_num(val[1], 1.0)))
        local sy = finite_num(val.y, finite_num(val.scale_y, finite_num(val[2], sx)))
        local sz = finite_num(val.z, finite_num(val.scale_z, finite_num(val[3], sx)))
        return {
            x = clamp(sx * m, 0.01, 50.0),
            y = clamp(sy * m, 0.01, 50.0),
            z = clamp(sz * m, 0.01, 50.0),
        }
    end
    return clamp(finite_num(val, 1.0) * m, 0.01, 50.0)
end

local function vec_len(x, y, z)
    x = finite_num(x, 0.0)
    y = finite_num(y, 0.0)
    z = finite_num(z, 0.0)
    local l = math.sqrt(x * x + y * y + z * z)
    if l ~= l or l == math.huge then return 0.0 end
    return l
end

local function vec_norm(x, y, z)
    x = finite_num(x, 0.0)
    y = finite_num(y, 0.0)
    z = finite_num(z, 0.0)
    local l = math.sqrt(x * x + y * y + z * z)
    if l ~= l or l < 1e-6 or l == math.huge then return 0.0, 0.0, 1.0, 0.0 end
    return x / l, y / l, z / l, l
end

local function cross(ax, ay, az, bx, by, bz)
    return ay * bz - az * by, az * bx - ax * bz, ax * by - ay * bx
end

local function stop_handle_safe(h, fade)
    if h and h.stop then
        pcall(function() h:stop(fade or 0.0) end)
    end
end

local function safe_info(h)
    if not h or not h.info then return nil end
    local ok, info = pcall(function() return h:info() end)
    if ok and type(info) == "table" then return info end
    return nil
end

function M.is_pure_gpu_handle(h)
    local info = safe_info(h)
    return info ~= nil and info.gpu_active == true and not info.cpu_active
end

function M.safe_set_speed(h, rate)
    if not h or not h.set_speed then return false, "invalid_handle" end
    if M.is_pure_gpu_handle(h) then return false, "pure_gpu_unsupported" end
    local ok, res, err = pcall(function() return h:set_speed(clamp(rate, 0.0, 100.0)) end)
    if not ok then return false, tostring(res) end
    return res == true, err
end

function M.safe_pause(h)
    if not h or not h.pause then return false, "invalid_handle" end
    if M.is_pure_gpu_handle(h) then return false, "pure_gpu_unsupported" end
    local ok, res, err = pcall(function() return h:pause() end)
    if not ok then return false, tostring(res) end
    return res == true, err
end

function M.safe_resume(h)
    if not h or not h.resume then return false, "invalid_handle" end
    if M.is_pure_gpu_handle(h) then return false, "pure_gpu_unsupported" end
    local ok, res, err = pcall(function() return h:resume() end)
    if not ok then return false, tostring(res) end
    return res == true, err
end

function M.safe_set_looping(h, enabled)
    if not h or not h.set_looping then return false, "invalid_handle" end
    if M.is_pure_gpu_handle(h) then return false, "pure_gpu_unsupported" end
    local ok, res, err = pcall(function() return h:set_looping(enabled == true) end)
    if not ok then return false, tostring(res) end
    return res == true, err
end

function M.safe_restart(h)
    if not h or not h.restart then return false, "invalid_handle" end
    local ok, res, err = pcall(function() return h:restart() end)
    if not ok then return false, tostring(res) end
    return res == true, err
end

function M.validate_recipe(raw)
    if type(raw) ~= "table" then
        return nil, "recipe must be a table"
    end
    local name = tostring(raw.name or raw.id or "")
    if #name == 0 then
        return nil, "recipe missing name"
    end
    local motion = type(raw.motion) == "table" and raw.motion or {}
    local mode = tostring(motion.mode or "straight"):lower()
    local valid_mode = false
    for i = 1, #M.MOTION_MODES do
        if M.MOTION_MODES[i] == mode then valid_mode = true; break end
    end
    if not valid_mode then
        return nil, "unsupported motion mode: " .. mode
    end
    local out = {
        schema_version = tonumber(raw.schema_version) or 1,
        id = tostring(raw.id or name:lower():gsub("[^a-z0-9_]+", "_")),
        name = name,
        element = normalize_element(raw.element),
        cooldown = clamp(tonumber(raw.cooldown) or 0.6, 0.05, 60.0),
        mp_cost = math.max(0, math.floor(tonumber(raw.mp_cost) or 0)),
        damage_mult = clamp(tonumber(raw.damage_mult) or 1.0, 0.0, 20.0),
        heal_mult = clamp(tonumber(raw.heal_mult) or 0.0, 0.0, 20.0),
        cast = type(raw.cast) == "table" and raw.cast or nil,
        motion = motion,
        impact = type(raw.impact) == "table" and raw.impact or nil,
        ground_zone = type(raw.ground_zone) == "table" and raw.ground_zone or nil,
        triggers = type(raw.triggers) == "table" and raw.triggers or {},
        sfx = tostring(raw.sfx or ""),
        jolt = tonumber(raw.jolt) or 0.0,
        hitstop = clamp(tonumber(raw.hitstop) or 0.0, 0.0, 0.5),
    }
    out.motion.mode = mode
    return out, nil
end

function M.validate_combo(raw, idx)
    if type(raw) ~= "table" then
        return nil, "combo must be a table"
    end
    if type(raw.a) ~= "string" or #raw.a == 0 or type(raw.b) ~= "string" or #raw.b == 0 then
        return nil, "combo missing elements a/b"
    end
    local a = normalize_element(raw.a)
    local b = normalize_element(raw.b)
    if a == "Other" or b == "Other" then
        return nil, "combo unsupported elements"
    end
    local raw_id = raw.id
    if type(raw_id) ~= "string" or #raw_id == 0 then
        if type(raw.name) == "string" and #raw.name > 0 then
            raw_id = raw.name:lower():gsub("[^a-z0-9_]+", "_"):gsub("^_+", ""):gsub("_+$", "")
        end
        if type(raw_id) ~= "string" or #raw_id == 0 then
            raw_id = "combo_" .. tostring(idx or 1)
        end
    end
    local out = {
        id = tostring(raw_id),
        name = tostring(raw.name or raw_id),
        a = a,
        b = b,
        element = normalize_element(raw.element or b),
        bonus_damage_mult = clamp(finite_num(raw.bonus_damage_mult, 1.45), 0.1, 20.0),
        impact = type(raw.impact) == "table" and raw.impact or nil,
        ground_zone = type(raw.ground_zone) == "table" and raw.ground_zone or nil,
        sfx = type(raw.sfx) == "string" and raw.sfx or nil,
        jolt = finite_num(raw.jolt, 0.0),
        hitstop = clamp(finite_num(raw.hitstop, 0.0), 0.0, 0.5),
    }
    return out, nil
end

function M.new(ctx)
    ctx = ctx or {}
    local resolver = ctx.resolver or CatalogResolver.new()
    local self = {
        resolver = resolver,
        presets = {},
        presets_by_id = {},
        combos = {},
        projectiles = {},
        zones = {},
        managed_auras = {},
        misc_handles = {},
        primers = {},
        last_cast = {},
        stats = { casts = 0, hits = 0, bounces = 0, pierces = 0, zones_spawned = 0, combos_triggered = 0 },
    }

    local function track_misc_handle(h)
        if h then
            self.misc_handles[#self.misc_handles + 1] = h
        end
        return h
    end

    for i = 1, #M.DEFAULT_COMBOS do
        self.combos[i] = M.DEFAULT_COMBOS[i]
    end

    local function log_msg(msg)
        if ctx.on_log then ctx.on_log(msg) end
    end

    local function get_cfg()
        if ctx.get_config then return ctx.get_config() or {} end
        return {
            deal_damage = true,
            auto_aim_target = true,
            spell_power = 1400,
            proj_speed = 24.0,
            vfx_scale = 1.0,
            use_mp_cost = false,
            combos_enabled = true,
            playback_speed = 1.0,
            force_loop = false,
        }
    end

    function self:get_player_context()
        local actors = (game and game.actors) and game.actors(256) or nil
        local ppos = (game and game.player_position) and game.player_position() or nil
        local ps = (game and game.player_state) and game.player_state() or nil
        local px = ppos and ppos.x or nil
        local py = ppos and ppos.y or nil
        local pz = ppos and ppos.z or nil
        local yaw = ppos and ppos.yaw_deg or nil
        local pk, pfac, p_actor = 0, (ps and ps.faction or -1), 0
        if actors then
            for i = 1, #actors do
                local a = actors[i]
                if a.controlled then
                    p_actor = a.actor or 0
                    pk = a.key or 0
                    pfac = (pfac ~= -1 and pfac) or a.faction or -1
                    if not px and has_xyz(a) then px, py, pz = a.x, a.y, a.z end
                    yaw = yaw or a.yaw_deg
                    break
                end
            end
        end
        if p_actor == 0 and game and game.player then
            local ok, pa = pcall(game.player)
            if ok and type(pa) == "number" and pa > 0 then p_actor = pa end
        end
        return {
            actors = actors,
            ps = ps,
            pk = pk,
            pfac = pfac,
            px = px,
            py = py,
            pz = pz,
            yaw = yaw or 0.0,
            p_actor = p_actor,
        }
    end

    function self:is_hostile(a, pfac, pk)
        if not a or a.controlled or a.dead or not a.key or a.key == 0 or a.key == pk then
            return false
        end
        if a.kind == "child" then
            if pk ~= 0 and game and game.actors and game.actors.has_aggro then
                local ok, ag = pcall(game.actors.has_aggro, a.key, pk)
                return ok and ag == true
            end
            return false
        end
        if pfac and pfac >= 0 and a.faction and game and game.factions and game.factions.agreement then
            local ok, res = pcall(game.factions.agreement, pfac, a.faction)
            if ok and res ~= nil then return res <= 2 end
        end
        if pfac and pfac >= 0 and a.faction == pfac then return false end
        return true
    end

    function self:deal_damage(target_key, dmg)
        local c = get_cfg()
        if c.deal_damage == false or not target_key or target_key <= 0 or dmg <= 0 then
            return false
        end
        if ctx.deal_damage then return ctx.deal_damage(target_key, dmg) end
        if not (game and game.stats and game.stats.add_actor) then return false end
        local d = math.floor(clamp(dmg, 1, 90000) * 1000)
        local ok = pcall(game.stats.add_actor, target_key, 0, -d)
        return ok
    end

    function self:heal_actor(actor_key, stat_id, amt)
        if not actor_key or actor_key <= 0 or amt <= 0 then return false end
        if ctx.heal_actor then return ctx.heal_actor(actor_key, stat_id, amt) end
        if not (game and game.stats and game.stats.add_actor) then return false end
        local d = math.floor(clamp(amt, 1, 50000) * 1000)
        local ok = pcall(game.stats.add_actor, actor_key, stat_id, d)
        return ok
    end

    function self:aoe_damage(pctx, cx, cy, cz, radius, dmg, exclude_keys)
        if not pctx or not pctx.actors then return 0 end
        local r2 = radius * radius
        local hits = 0
        for i = 1, #pctx.actors do
            local a = pctx.actors[i]
            if (not exclude_keys or not exclude_keys[a.key]) and self:is_hostile(a, pctx.pfac, pctx.pk) and has_xyz(a) then
                local dx, dy, dz = a.x - cx, (a.y + 0.8) - cy, a.z - cz
                if (dx * dx + dy * dy + dz * dz) <= r2 then
                    if self:deal_damage(a.key, dmg) then hits = hits + 1 end
                end
            end
        end
        return hits
    end

    function self:find_target(pctx, prefer_actor_key, max_dist)
        local best, best_d = nil, max_dist or 45.0
        if not pctx or not pctx.actors then return nil end
        if prefer_actor_key and prefer_actor_key ~= 0 then
            for i = 1, #pctx.actors do
                local a = pctx.actors[i]
                if a.key == prefer_actor_key and not a.dead then return a end
            end
        end
        if game and game.world and game.world.target then
            local ok, tgt = pcall(game.world.target)
            if ok and tgt and tgt.actor_key and tgt.actor_key ~= 0 and tgt.actor_key ~= pctx.pk then
                for i = 1, #pctx.actors do
                    local a = pctx.actors[i]
                    if a.key == tgt.actor_key and not a.dead then return a end
                end
            end
        end
        if type(pctx.px) == "number" and type(pctx.py) == "number" and type(pctx.pz) == "number" then
            for i = 1, #pctx.actors do
                local a = pctx.actors[i]
                if self:is_hostile(a, pctx.pfac, pctx.pk) and has_xyz(a) then
                    local d = vec_len(a.x - pctx.px, a.y - pctx.py, a.z - pctx.pz)
                    if d < best_d then best_d = d; best = a end
                end
            end
        end
        return best
    end

    function self:compute_aim(pctx)
        local c = get_cfg()
        if c.auto_aim_target ~= false then
            local tgt = self:find_target(pctx, nil, 45.0)
            if has_xyz(tgt) then
                return tgt.x, tgt.y + 1.05, tgt.z, tgt
            end
        end
        if game and game.world and game.world.raycast then
            local ok, hit = pcall(game.world.raycast, 45.0)
            if ok and hit and hit.hit and hit.x then
                return hit.x, hit.y, hit.z, nil
            end
        end
        if game and game.camera and game.camera.pose then
            local ok, cam = pcall(game.camera.pose)
            if ok and cam and cam.valid then
                return cam.x + cam.fwd_x * 22.0, cam.y + cam.fwd_y * 22.0, cam.z + cam.fwd_z * 22.0, nil
            end
        end
        if pctx.px then
            local rad = math.rad(pctx.yaw or 0.0)
            return pctx.px + math.sin(rad) * 14.0, pctx.py + 1.1, pctx.pz + math.cos(rad) * 14.0, nil
        end
        return 0.0, 1.0, 14.0, nil
    end

    function self:spawn_safe(path, opts)
        if type(path) ~= "string" or #path == 0 or not (game and game.vfx and game.vfx.spawn) then
            return nil, "no_vfx_api"
        end
        local params = {}
        if type(opts) == "table" then
            for k, v in pairs(opts) do params[k] = v end
        end
        params.scale = clamp_scale(params.scale or 1.0)
        if params.speed ~= nil then
            params.speed = clamp(tonumber(params.speed) or 1.0, 0.0, 100.0)
        end
        if params.duration ~= nil then
            params.duration = clamp(tonumber(params.duration) or 0.0, 0.0, 3600.0)
        end

        local ok, h, err = pcall(game.vfx.spawn, path, params)
        if ok and h then
            return h, nil
        end

        -- Fail-closed retry for pure-GPU effects when clock/looping overrides were supplied.
        if params.speed ~= nil or params.paused ~= nil or params.looping ~= nil then
            params.speed = nil
            params.paused = nil
            params.looping = nil
            local ok2, h2, err2 = pcall(game.vfx.spawn, path, params)
            if ok2 and h2 then
                return h2, nil
            end
            return nil, tostring(err2 or err or "spawn_failed")
        end
        return nil, tostring(err or h or "spawn_failed")
    end

    function self:play_sfx(kind, pitch)
        if type(kind) ~= "string" or #kind == 0 then return end
        if ctx.on_sfx then
            ctx.on_sfx(kind, pitch or 1.0)
            return
        end
        if bsx and bsx.audio and bsx.audio.play and bsx.fs and bsx.fs.exists then
            local rel = kind:match("%.wav$") and kind or (kind .. ".wav")
            local ok_e, ex = pcall(bsx.fs.exists, rel)
            if ok_e and ex then
                pcall(bsx.audio.play, rel, { volume = 0.75, pitch = pitch or 1.0 })
            end
        end
    end

    function self:surface_clamp(x, y, z, max_drop)
        if not (game and game.world and game.world.raycast_dir) then
            return x, y, z, false
        end
        local drop = clamp(tonumber(max_drop) or 12.0, 0.5, 50.0)
        local ok, hit = pcall(game.world.raycast_dir, x, y + 1.5, z, 0.0, -1.0, 0.0, drop, 0x01)
        if ok and type(hit) == "table" and hit.hit and hit.y then
            return hit.x, hit.y + 0.05, hit.z, true
        end
        return x, y, z, false
    end

    function self:spawn_ground_zone(zone_spec, x, y, z, base_scale, base_dmg, pctx)
        if type(zone_spec) ~= "table" then return nil end
        local c = get_cfg()
        local gx, gy, gz = self:surface_clamp(x, y, z, zone_spec.max_drop or 12.0)
        local zpath = self.resolver:resolve_slot(zone_spec)
        if #zpath == 0 then return nil end
        local dur = clamp(tonumber(zone_spec.duration) or 4.0, 0.2, 60.0)
        local h = self:spawn_safe(zpath, {
            x = gx, y = gy, z = gz,
            scale = scale_mult(zone_spec.scale or base_scale, 1.0),
            duration = dur,
            speed = c.playback_speed or zone_spec.speed,
            looping = (zone_spec.looping ~= nil) and zone_spec.looping or true,
        })
        self.stats.zones_spawned = self.stats.zones_spawned + 1
        local zentry = {
            handle = h,
            x = gx, y = gy, z = gz,
            radius = clamp(tonumber(zone_spec.radius) or 4.5, 0.5, 25.0),
            remaining = dur,
            tick_interval = clamp(tonumber(zone_spec.tick_interval) or 0.55, 0.1, 10.0),
            tick_acc = 0.0,
            dmg = (tonumber(base_dmg) or c.spell_power or 1400) * (tonumber(zone_spec.damage_mult) or 0.25),
            heal_mult = tonumber(zone_spec.heal_mult) or 0.0,
            pk = pctx and pctx.pk or 0,
            pfac = pctx and pctx.pfac or -1,
        }
        self.zones[#self.zones + 1] = zentry
        return zentry
    end

    function self:detonate_impact(spec, hx, hy, hz, pctx, scale, dmg, exclude_keys)
        self.stats.hits = self.stats.hits + 1
        local imp_spec = spec.impact
        if imp_spec then
            local ipath = self.resolver:resolve_slot(imp_spec)
            if #ipath > 0 then
                track_misc_handle(self:spawn_safe(ipath, {
                    x = hx, y = hy, z = hz,
                    scale = scale_mult(imp_spec.scale or scale, 1.15),
                    duration = clamp(tonumber(imp_spec.duration) or 2.0, 0.1, 30.0),
                }))
            end
            if imp_spec.sfx then self:play_sfx(imp_spec.sfx, imp_spec.pitch or 1.0) end
        end
        if spec.sfx and not (imp_spec and imp_spec.sfx) then
            self:play_sfx(spec.sfx, 1.1)
        end
        if spec.jolt and spec.jolt > 0 and ctx.on_jolt then
            ctx.on_jolt(spec.jolt)
        end
        if spec.hitstop and spec.hitstop > 0.01 and ctx.on_hitstop then
            ctx.on_hitstop(spec.hitstop)
        end
        local radius = tonumber(imp_spec and imp_spec.radius) or tonumber(spec.motion and spec.motion.impact_radius) or 4.5
        if dmg > 0 then
            self:aoe_damage(pctx, hx, hy, hz, radius, dmg, exclude_keys)
        end
        if spec.ground_zone then
            self:spawn_ground_zone(spec.ground_zone, hx, hy, hz, scale, dmg, pctx)
        end
    end

    function self:prime_and_check_combo(element, target_key, hx, hy, hz, pctx, now)
        local c = get_cfg()
        if c.combos_enabled == false then return nil end
        local el = normalize_element(element)
        if el == "Other" then return nil end
        local key = tostring(target_key and target_key ~= 0 and target_key or "global")
        local prev = self.primers[key]
        if prev and (now - prev.t) <= 5.0 and prev.element ~= el then
            for i = 1, #self.combos do
                local cb = self.combos[i]
                if type(cb) == "table" then
                    local cb_a = normalize_element(cb.a)
                    local cb_b = normalize_element(cb.b)
                    if (cb_a == prev.element and cb_b == el) or (cb_b == prev.element and cb_a == el) then
                        self.primers[key] = nil
                        self.stats.combos_triggered = self.stats.combos_triggered + 1
                        local combo_dmg = (c.spell_power or 1400) * (finite_num(cb.bonus_damage_mult, 1.45))
                        self:detonate_impact(cb, hx, hy, hz, pctx, c.vfx_scale or 1.0, combo_dmg, nil)
                        log_msg("ELEMENTAL_COMBO:" .. tostring(cb.id or cb.name or "combo") .. " (" .. prev.element .. "+" .. el .. ")")
                        return cb
                    end
                end
            end
        end
        self.primers[key] = { element = el, t = now, pos = { x = hx, y = hy, z = hz } }
        return nil
    end

    function self:run_cast_stage(recipe, pctx)
        local cast = recipe.cast
        if not cast then return {} end
        local c = get_cfg()
        local spawned = {}
        local socks = (pctx.p_actor > 0 and game and game.vfx and game.vfx.sockets)
            and (function()
                local ok, l = pcall(game.vfx.sockets, pctx.p_actor)
                return (ok and type(l) == "table") and l or {}
            end)() or {}
        local layers = type(cast.layers) == "table" and cast.layers or { cast }
        for i = 1, #layers do
            local ly = layers[i]
            local lpath = self.resolver:resolve_slot(ly)
            if #lpath > 0 then
                local bone = ly.socket or ly.bone
                if (not bone or #bone == 0) and #socks > 0 then
                    bone = CatalogResolver.pick_socket(socks, ly.socket_prefs or { "hand_r", "weapon_r", "hand" }, socks[1])
                end
                local opts = {
                    scale = scale_mult(ly.scale or c.vfx_scale or 1.0, 1.0),
                    duration = clamp(tonumber(ly.duration) or 1.4, 0.0, 120.0),
                    speed = ly.speed or c.playback_speed,
                    looping = ly.looping,
                    paused = ly.paused,
                    rot = ly.rot,
                    quat = ly.quat,
                }
                if pctx.p_actor > 0 and ly.attach ~= false then
                    opts.attach_actor = pctx.p_actor
                    if bone and #bone > 0 then opts.socket = bone end
                    opts.offset = ly.offset or { x = 0, y = 0, z = 0 }
                elseif pctx.px then
                    opts.pos = { x = pctx.px, y = pctx.py + 1.2, z = pctx.pz }
                end
                local h = self:spawn_safe(lpath, opts)
                if h then
                    spawned[#spawned + 1] = h
                    track_misc_handle(h)
                end
            end
        end
        if cast.sfx then self:play_sfx(cast.sfx, 1.0) end
        return spawned
    end

    function self:cast_recipe(recipe, opts)
        opts = opts or {}
        local valid, verr = M.validate_recipe(recipe)
        if not valid then return false, verr end
        self.resolver:load(false)

        local now = tonumber(opts.now) or os.clock()
        if not opts.ignore_cooldown and self.last_cast[valid.id] and (now - self.last_cast[valid.id]) < valid.cooldown then
            return false, "cooldown"
        end

        local pctx = opts.pctx or self:get_player_context()
        if not (type(pctx.px) == "number" and type(pctx.py) == "number" and type(pctx.pz) == "number") then
            return false, "no_world_pos"
        end
        if ctx.consume_mp and valid.mp_cost > 0 then
            if not ctx.consume_mp(pctx.pk, valid.mp_cost) then
                return false, "no_mp"
            end
        end

        self.last_cast[valid.id] = now
        self.stats.casts = self.stats.casts + 1
        local c = get_cfg()
        local base_scale = clamp_scale(opts.scale or c.vfx_scale or 1.0)
        local base_dmg = (c.spell_power or 1400) * (valid.damage_mult or 1.0)

        -- Stage 1: Cast / Charge
        self:run_cast_stage(valid, pctx)
        if valid.sfx ~= "" then self:play_sfx(valid.sfx, 1.0) end

        -- Stage 2: Motion + Trail
        local m = valid.motion
        local mode = m.mode
        local mpath = self.resolver:resolve_slot(m)
        local tpath = (type(m.trail) == "table") and self.resolver:resolve_slot(m.trail) or ""
        local ax, ay, az, aim_actor = self:compute_aim(pctx)
        if type(opts.target_pos) == "table" then
            ax = finite_num(opts.target_pos.x, ax)
            ay = finite_num(opts.target_pos.y, ay)
            az = finite_num(opts.target_pos.z, az)
        end
        local tgt_actor = opts.target_actor or aim_actor

        if valid.heal_mult > 0 and pctx.pk ~= 0 then
            local h_amt = math.floor((c.spell_power or 1400) * valid.heal_mult)
            self:heal_actor(pctx.pk, 0, h_amt)
            self:heal_actor(pctx.pk, 25, math.floor(h_amt * 0.4))
            self:heal_actor(pctx.pk, 26, math.floor(h_amt * 0.4))
        end

        if mode == "beam" then
            local target = tgt_actor or self:find_target(pctx, opts.target_actor_key, tonumber(m.range) or 35.0)
            local p_socks = (pctx.p_actor > 0 and game and game.vfx and game.vfx.sockets)
                and (function() local ok, l = pcall(game.vfx.sockets, pctx.p_actor); return ok and l or {} end)() or {}
            local p_sock = CatalogResolver.pick_socket(p_socks, m.source_socket_prefs or { "hand_r", "weapon_r", "hand" }, nil)
            local t_actor_ptr = target and target.actor or 0
            local t_sock = nil
            if t_actor_ptr > 0 and game and game.vfx and game.vfx.sockets then
                local ok_s, ts = pcall(game.vfx.sockets, t_actor_ptr)
                if ok_s and type(ts) == "table" and #ts > 0 then
                    t_sock = CatalogResolver.pick_socket(ts, m.target_socket_prefs or { "spine", "chest", "head" }, ts[1])
                end
            end
            local spawn_opts = {
                scale = scale_mult(m.scale or base_scale, 1.0),
                duration = clamp(tonumber(m.duration) or 1.6, 0.2, 60.0),
                speed = c.playback_speed,
            }
            if pctx.p_actor > 0 then
                spawn_opts.attach_actor = pctx.p_actor
                if p_sock and #p_sock > 0 then spawn_opts.socket = p_sock end
            else
                spawn_opts.pos = { x = pctx.px, y = pctx.py + 1.2, z = pctx.pz }
            end
            if t_actor_ptr > 0 then
                spawn_opts.target_actor = t_actor_ptr
                if t_sock then spawn_opts.target_bone = t_sock end
            end
            local h = track_misc_handle(self:spawn_safe(mpath, spawn_opts))
            local has_target_pos = has_xyz(target)
            local hx = has_target_pos and target.x or ax
            local hy = has_target_pos and (target.y + 1.0) or ay
            local hz = has_target_pos and target.z or az
            if target and target.key and base_dmg > 0 then
                self:deal_damage(target.key, base_dmg)
            end
            self:detonate_impact(valid, hx, hy, hz, pctx, base_scale, 0, nil)
            self:prime_and_check_combo(valid.element, target and target.key or 0, hx, hy, hz, pctx, now)
            return true, h

        elseif mode == "orbit" or mode == "ring" or mode == "follow" then
            local min_c = (mode == "ring") and 4 or 1
            local count = math.floor(clamp(finite_num(m.count, (mode == "ring") and 6 or 2), min_c, 16))
            local dur = clamp(tonumber(m.duration) or (mode == "ring" and 2.4 or 5.0), 0.2, 120.0)
            local rad = clamp(tonumber(m.radius) or (mode == "ring" and 2.8 or 1.6), 0.2, 15.0)
            local spd = clamp(tonumber(m.orbit_speed) or 2.4, -12.0, 12.0)
            local handles = {}
            for i = 1, count do
                local ang = (i - 1) * (math.pi * 2.0 / count)
                local sx, sy, sz = pctx.px + math.cos(ang) * rad, pctx.py + (mode == "ring" and 0.2 or 1.2), pctx.pz + math.sin(ang) * rad
                local h = self:spawn_safe(mpath, {
                    x = sx, y = sy, z = sz,
                    ry = math.deg(ang),
                    scale = scale_mult(m.scale or base_scale, 1.0),
                    duration = dur,
                    looping = (mode ~= "ring") and true or m.looping,
                    speed = c.playback_speed,
                })
                if h then handles[#handles + 1] = h end
            end
            if mode == "ring" then
                for hi = 1, #handles do track_misc_handle(handles[hi]) end
                self:aoe_damage(pctx, pctx.px, pctx.py + 0.8, pctx.pz, rad + 4.5, base_dmg, nil)
                self:prime_and_check_combo(valid.element, 0, pctx.px, pctx.py + 0.5, pctx.pz, pctx, now)
            else
                self.managed_auras[#self.managed_auras + 1] = {
                    mode = mode,
                    handles = handles,
                    radius = rad,
                    orbit_speed = spd,
                    height = tonumber(m.height) or 1.25,
                    follow_dist = tonumber(m.follow_dist) or 1.6,
                    age = 0.0,
                    duration = dur,
                    scale = scale_mult(m.scale or base_scale, 1.0),
                    element = valid.element,
                    pulse_dmg = tonumber(m.pulse_damage_mult) and (base_dmg * m.pulse_damage_mult) or 0,
                    pulse_acc = 0.0,
                }
            end
            return true, handles[1]
        end

        -- Ballistic / raycast projectile modes: straight, arc, homing, bounce, spiral
        local ox, oy, oz
        if type(opts.origin) == "table" then
            ox = finite_num(opts.origin.x, pctx.px)
            oy = finite_num(opts.origin.y, pctx.py + 1.25)
            oz = finite_num(opts.origin.z, pctx.pz)
        else
            local rad = math.rad(pctx.yaw or 0.0)
            local fx, fz = math.sin(rad), math.cos(rad)
            ox, oy, oz = pctx.px + fx * 0.9, pctx.py + 1.25, pctx.pz + fz * 0.9
        end

        local dx, dy, dz
        if type(opts.dir) == "table" then
            dx, dy, dz = vec_norm(opts.dir.x, opts.dir.y, opts.dir.z)
        else
            dx, dy, dz = vec_norm(ax - ox, ay - oy, az - oz)
        end

        local base_speed = tonumber(m.speed) or tonumber(c.proj_speed) or 24.0
        local speed = clamp(base_speed * (tonumber(c.proj_speed_mult) or 1.0), 2.0, 120.0)
        local vx, vy, vz = dx * speed, dy * speed, dz * speed
        if mode == "arc" and not opts.dir then
            vy = vy + (tonumber(m.arc_lift) or 4.5)
        end

        local max_life = clamp(tonumber(m.max_lifetime) or 3.2, 0.2, 30.0)
        local h = self:spawn_safe(mpath, {
            x = ox, y = oy, z = oz,
            ry = math.deg(math.atan2(dx, dz)),
            scale = scale_mult(m.scale or base_scale, 1.0),
            duration = max_life + 0.5,
            speed = c.playback_speed,
        })

        local proj = {
            recipe = valid,
            mode = mode,
            handle = h,
            trail_path = tpath,
            trail_interval = clamp(tonumber(m.trail and m.trail.interval) or 0.07, 0.02, 1.0),
            trail_scale = scale_mult(m.trail and m.trail.scale or base_scale, 0.65),
            trail_acc = 0.0,
            x = ox, y = oy, z = oz,
            vis_x = ox, vis_y = oy, vis_z = oz,
            vx = vx, vy = vy, vz = vz,
            dir_x = dx, dir_y = dy, dir_z = dz,
            speed = speed,
            gravity = clamp(tonumber(m.gravity) or (mode == "arc" and 12.0 or 0.0), 0.0, 60.0),
            turn_rate = clamp(tonumber(m.turn_rate) or 5.5, 0.5, 25.0),
            max_bounces = math.max(0, math.floor(tonumber(m.max_bounces) or (mode == "bounce" and 3 or 0))),
            bounces = 0,
            bounce_damp = clamp(tonumber(m.bounce_damp) or 0.92, 0.2, 1.2),
            pierce_left = math.max(0, math.floor(tonumber(m.pierce_count) or 0)),
            hit_actors = {},
            spiral_radius = clamp(tonumber(m.spiral_radius) or 0.45, 0.05, 4.0),
            spiral_freq = clamp(tonumber(m.spiral_freq) or 10.0, 0.5, 40.0),
            target_actor_key = opts.target_actor_key or (tgt_actor and tgt_actor.key) or 0,
            age = 0.0,
            max_life = max_life,
            scale = scale_mult(m.scale or base_scale, 1.0),
            dmg = base_dmg,
            last_hit = nil,
            on_complete = opts.on_complete,
        }
        self.projectiles[#self.projectiles + 1] = proj
        return true, proj
    end

    function self:step(dt, opts)
        dt = clamp(tonumber(dt) or (1.0 / 60.0), 0.001, 0.1)
        opts = opts or {}
        local pctx = opts.pctx or self:get_player_context()
        local now = tonumber(opts.now) or os.clock()

        -- 1) Update continuous aura / orbit / follow handles
        local keep_auras = {}
        for i = 1, #self.managed_auras do
            local au = self.managed_auras[i]
            au.age = au.age + dt
            if au.age < au.duration and pctx.px then
                local n = #au.handles
                for hi = 1, n do
                    local h = au.handles[hi]
                    if h and h.set_transform then
                        local tx, ty, tz, ry
                        if au.mode == "follow" then
                            local rad = math.rad(pctx.yaw or 0.0)
                            local fx, fz = math.sin(rad), math.cos(rad)
                            local rx, rz = fz, -fx
                            local spread = (n > 1) and ((hi - (n + 1) * 0.5) * 0.65) or 0.0
                            tx = pctx.px - fx * au.follow_dist + rx * spread
                            tz = pctx.pz - fz * au.follow_dist + rz * spread
                            ty = pctx.py + au.height + math.sin(au.age * 3.0 + hi) * 0.10
                            ry = math.deg(math.atan2(fx, fz))
                        else
                            local ang = au.age * au.orbit_speed + ((hi - 1) * (math.pi * 2.0 / math.max(1, n)))
                            tx = pctx.px + math.cos(ang) * au.radius
                            tz = pctx.pz + math.sin(ang) * au.radius
                            ty = pctx.py + au.height + math.sin(au.age * 2.5 + hi) * 0.12
                            ry = math.deg(math.atan2(-math.sin(ang), math.cos(ang)))
                        end
                        pcall(function()
                            h:set_transform({ x = tx, y = ty, z = tz, ry = ry, scale = au.scale })
                        end)
                    end
                end
                keep_auras[#keep_auras + 1] = au
            else
                for hi = 1, #au.handles do stop_handle_safe(au.handles[hi], 0.1) end
            end
        end
        self.managed_auras = keep_auras

        -- 2) Step active 3D raycast projectiles
        local keep_proj = {}
        for i = 1, #self.projectiles do
            local pr = self.projectiles[i]
            pr.age = pr.age + dt
            if pr.age >= pr.max_life then
                stop_handle_safe(pr.handle, 0.05)
                self:detonate_impact(pr.recipe, pr.vis_x, pr.vis_y, pr.vis_z, pctx, pr.scale, pr.dmg, pr.hit_actors)
                if pr.on_complete then pr.on_complete(pr, nil) end
            else
                if pr.mode == "arc" and pr.gravity > 0 then
                    pr.vy = pr.vy - pr.gravity * dt
                elseif pr.mode == "homing" then
                    local tgt = self:find_target(pctx, pr.target_actor_key, 40.0)
                    if has_xyz(tgt) then
                        local tx, ty, tz = vec_norm(tgt.x - pr.x, (tgt.y + 1.0) - pr.y, tgt.z - pr.z)
                        local cx, cy, cz, spd = vec_norm(pr.vx, pr.vy, pr.vz)
                        local blend = clamp(pr.turn_rate * dt, 0.0, 1.0)
                        local nx, ny, nz = vec_norm(cx + (tx - cx) * blend, cy + (ty - cy) * blend, cz + (tz - cz) * blend)
                        pr.vx, pr.vy, pr.vz = nx * spd, ny * spd, nz * spd
                    end
                end

                local nx, ny, nz = pr.x + pr.vx * dt, pr.y + pr.vy * dt, pr.z + pr.vz * dt
                local sx1, sy1, sz1 = pr.vis_x, pr.vis_y, pr.vis_z
                local sx2, sy2, sz2 = nx, ny, nz

                if pr.mode == "spiral" then
                    local fx, fy, fz = vec_norm(pr.vx, pr.vy, pr.vz)
                    local ux, uy, uz = 0.0, 1.0, 0.0
                    if math.abs(fy) > 0.92 then ux, uy, uz = 1.0, 0.0, 0.0 end
                    local rx, ry, rz = cross(fx, fy, fz, ux, uy, uz)
                    rx, ry, rz = vec_norm(rx, ry, rz)
                    local bx, by, bz = cross(rx, ry, rz, fx, fy, fz)
                    local theta = pr.age * pr.spiral_freq
                    local off_r = math.cos(theta) * pr.spiral_radius
                    local off_b = math.sin(theta) * pr.spiral_radius
                    sx2 = nx + rx * off_r + bx * off_b
                    sy2 = ny + ry * off_r + by * off_b
                    sz2 = nz + rz * off_r + bz * off_b
                end

                local hit = nil
                local seg_len = vec_len(sx2 - sx1, sy2 - sy1, sz2 - sz1)
                if seg_len > 1e-4 and game and game.world and game.world.raycast_segment then
                    local layer = 0x55
                    local ok_r, rhit = pcall(game.world.raycast_segment, sx1, sy1, sz1, sx2, sy2, sz2, layer)
                    if ok_r and type(rhit) == "table" and rhit.hit then
                        if rhit.actor_key and rhit.actor_key ~= 0 and pr.hit_actors[rhit.actor_key] then
                            -- Already pierced this actor: re-check against world-only layer 0x01
                            local ok_w, whit = pcall(game.world.raycast_segment, sx1, sy1, sz1, sx2, sy2, sz2, 0x01)
                            if ok_w and type(whit) == "table" and whit.hit then
                                hit = whit
                            end
                        else
                            hit = rhit
                        end
                    end
                end

                local terminated = false
                if hit and hit.hit then
                    pr.last_hit = hit
                    if pr.mode == "bounce" and pr.bounces < pr.max_bounces and (not hit.actor_key or hit.actor_key == 0) then
                        local hnx, hny, hnz = hit.nx or 0.0, hit.ny or 1.0, hit.nz or 0.0
                        local dot = pr.vx * hnx + pr.vy * hny + pr.vz * hnz
                        pr.vx = (pr.vx - 2.0 * dot * hnx) * pr.bounce_damp
                        pr.vy = (pr.vy - 2.0 * dot * hny) * pr.bounce_damp
                        pr.vz = (pr.vz - 2.0 * dot * hnz) * pr.bounce_damp
                        pr.x = hit.x + hnx * 0.08
                        pr.y = hit.y + hny * 0.08
                        pr.z = hit.z + hnz * 0.08
                        pr.vis_x, pr.vis_y, pr.vis_z = pr.x, pr.y, pr.z
                        pr.bounces = pr.bounces + 1
                        self.stats.bounces = self.stats.bounces + 1
                        if pr.recipe.impact then
                            local ip = self.resolver:resolve_slot(pr.recipe.impact)
                            if #ip > 0 then
                                track_misc_handle(self:spawn_safe(ip, { x = hit.x, y = hit.y, z = hit.z, scale = scale_mult(pr.scale, 0.7), duration = 1.1 }))
                            end
                        end
                    elseif hit.actor_key and hit.actor_key ~= 0 and pr.pierce_left > 0 and not pr.hit_actors[hit.actor_key] then
                        pr.hit_actors[hit.actor_key] = true
                        pr.pierce_left = pr.pierce_left - 1
                        self.stats.pierces = self.stats.pierces + 1
                        self:deal_damage(hit.actor_key, pr.dmg)
                        self:prime_and_check_combo(pr.recipe.element, hit.actor_key, hit.x, hit.y, hit.z, pctx, now)
                        if pr.recipe.impact then
                            local ip = self.resolver:resolve_slot(pr.recipe.impact)
                            if #ip > 0 then
                                track_misc_handle(self:spawn_safe(ip, { x = hit.x, y = hit.y, z = hit.z, scale = scale_mult(pr.scale, 0.8), duration = 1.2 }))
                            end
                        end
                        pr.x, pr.y, pr.z = nx, ny, nz
                        pr.vis_x, pr.vis_y, pr.vis_z = sx2, sy2, sz2
                    else
                        terminated = true
                        if hit.actor_key and hit.actor_key ~= 0 then
                            self:deal_damage(hit.actor_key, pr.dmg)
                            pr.hit_actors[hit.actor_key] = true
                        end
                        stop_handle_safe(pr.handle, 0.05)
                        self:detonate_impact(pr.recipe, hit.x, hit.y, hit.z, pctx, pr.scale, pr.dmg * 0.75, pr.hit_actors)
                        self:prime_and_check_combo(pr.recipe.element, hit.actor_key or 0, hit.x, hit.y, hit.z, pctx, now)
                        if pr.on_complete then pr.on_complete(pr, hit) end
                    end
                else
                    pr.x, pr.y, pr.z = nx, ny, nz
                    pr.vis_x, pr.vis_y, pr.vis_z = sx2, sy2, sz2
                end

                if not terminated then
                    if pr.handle and pr.handle.set_transform then
                        local yaw_dir = math.deg(math.atan2(pr.vx, pr.vz))
                        pcall(function()
                            pr.handle:set_transform({ x = pr.vis_x, y = pr.vis_y, z = pr.vis_z, ry = yaw_dir, scale = pr.scale })
                        end)
                    end
                    if #pr.trail_path > 0 then
                        pr.trail_acc = pr.trail_acc + dt
                        if pr.trail_acc >= pr.trail_interval then
                            pr.trail_acc = 0.0
                            track_misc_handle(self:spawn_safe(pr.trail_path, { x = pr.vis_x, y = pr.vis_y, z = pr.vis_z, scale = pr.trail_scale, duration = 0.55 }))
                        end
                    end
                    keep_proj[#keep_proj + 1] = pr
                end
            end
        end
        self.projectiles = keep_proj

        -- 3) Tick surface-clamped ground zones
        local keep_zones = {}
        for i = 1, #self.zones do
            local z = self.zones[i]
            z.remaining = z.remaining - dt
            if z.remaining > 0 then
                z.tick_acc = z.tick_acc + dt
                if z.tick_acc >= z.tick_interval then
                    z.tick_acc = z.tick_acc - z.tick_interval
                    if z.dmg > 0 then
                        self:aoe_damage(pctx, z.x, z.y, z.z, z.radius, z.dmg, nil)
                    end
                end
                keep_zones[#keep_zones + 1] = z
            else
                stop_handle_safe(z.handle, 0.15)
            end
        end
        self.zones = keep_zones

        -- 4) Prune dead transient handles so self.misc_handles stays bounded
        if #self.misc_handles > 0 then
            local keep_misc = {}
            for i = 1, #self.misc_handles do
                local h = self.misc_handles[i]
                if h then
                    local ok_a, alive = pcall(function() return h.alive and h:alive() end)
                    if ok_a and alive then
                        keep_misc[#keep_misc + 1] = h
                    end
                end
            end
            self.misc_handles = keep_misc
        end
    end

    function self:stop_all()
        for i = 1, #self.projectiles do stop_handle_safe(self.projectiles[i].handle, 0.05) end
        for i = 1, #self.zones do stop_handle_safe(self.zones[i].handle, 0.1) end
        for i = 1, #self.managed_auras do
            for j = 1, #self.managed_auras[i].handles do
                stop_handle_safe(self.managed_auras[i].handles[j], 0.1)
            end
        end
        for i = 1, #self.misc_handles do
            stop_handle_safe(self.misc_handles[i], 0.05)
        end
        self.projectiles = {}
        self.zones = {}
        self.managed_auras = {}
        self.misc_handles = {}
    end

    function self:load_presets_dir(subdir)
        subdir = tostring(subdir or "presets")
        self.presets = {}
        self.presets_by_id = {}
        if not (bsx and bsx.fs and bsx.fs.exists and bsx.fs.list and bsx.fs.read and bsx.json and bsx.json.decode) then
            return self.presets
        end
        local ok_ex, exists = pcall(bsx.fs.exists, subdir)
        if not ok_ex or not exists then
            return self.presets
        end
        local ok_ls, files = pcall(bsx.fs.list, subdir)
        if not ok_ls or type(files) ~= "table" then
            return self.presets
        end
        for i = 1, #files do
            local f = files[i]
            if type(f) == "string" and f:lower():sub(-5) == ".json" then
                local ok_r, raw = pcall(bsx.fs.read, subdir .. "/" .. f)
                if ok_r and type(raw) == "string" then
                    local ok_d, dec = pcall(bsx.json.decode, raw)
                    if ok_d and type(dec) == "table" then
                        if f:lower() == "combos.json" and type(dec.combos) == "table" then
                            local parsed_combos = {}
                            for ci = 1, #dec.combos do
                                local cb, cerr = M.validate_combo(dec.combos[ci], ci)
                                if cb then
                                    parsed_combos[#parsed_combos + 1] = cb
                                else
                                    log_msg("Combo skip " .. f .. "[" .. tostring(ci) .. "]: " .. tostring(cerr))
                                end
                            end
                            if #dec.combos == 0 or #parsed_combos > 0 then
                                self.combos = parsed_combos
                            else
                                log_msg("Combo skip " .. f .. ": no valid combos; keeping existing")
                            end
                        else
                            local r, err = M.validate_recipe(dec)
                            if r then
                                r._filename = f
                                self.presets[#self.presets + 1] = r
                                self.presets_by_id[r.id] = r
                            else
                                log_msg("Preset skip " .. f .. ": " .. tostring(err))
                            end
                        end
                    else
                        log_msg("Preset skip " .. f .. ": invalid json")
                    end
                end
            end
        end
        table.sort(self.presets, function(a, b) return a.name < b.name end)
        return self.presets
    end

    function self:dispatch_trigger(trigger_name, payload, opts)
        opts = opts or {}
        local matched = 0
        for i = 1, #self.presets do
            local r = self.presets[i]
            for ti = 1, #r.triggers do
                local tr = r.triggers[ti]
                local tname = (type(tr) == "table") and tr.type or tr
                if tname == trigger_name then
                    local ok_cond = true
                    if type(tr) == "table" and tr.drawn ~= nil and payload and payload.drawn ~= nil then
                        ok_cond = (payload.drawn == tr.drawn)
                    end
                    if ok_cond then
                        self:cast_recipe(r, opts)
                        matched = matched + 1
                        break
                    end
                end
            end
        end
        return matched
    end

    return self
end

return M
