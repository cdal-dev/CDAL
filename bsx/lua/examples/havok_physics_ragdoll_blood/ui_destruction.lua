-- Tab 2: Destruction & Havok Powers panel for havok_physics_ragdoll_blood.

local M = {}

function M.build(ctx)
    local cfg = ctx.cfg
    local P = ctx.P
    local T = ctx.T
    local w = ctx.w
    local snap = ctx.snap_optional

    local p2 = ctx.panels.p2
    if p2 then
        p2:set_title(T("p2"))
        p2:clear()
    else
        p2 = bsx.ui.panel(T("p2"), {
            title = T("p2"),
            width = 480,
        })
        ctx.panels.p2 = p2
    end

    w.s2 = p2:text(T("d.rdy"))
    w.d_limits = p2:text(" ")
    w.dest_lbl = p2:text(T("st.dest", {
        brk = 0, cnt = 0, atk = 0, chk = 0, rad = 0, unl = 0, t = 0,
        cap = math.floor(cfg.destruction_max_pieces + 0.5),
    }))

    p2:section(T("s.d1"))
    w.pers = p2:checkbox(T("d.pers"), cfg.persistent_destruction, function(v)
        cfg.persistent_destruction = v
        ctx.apply_all()
    end)
    p2:tooltip(T("d.pers.tip"))
    p2:same_line()
    w.fullphys = p2:checkbox(T("d.fph"), cfg.full_physics_debris, function(v)
        cfg.full_physics_debris = v
        ctx.apply_all()
    end)
    p2:tooltip(T("d.fph.tip"))

    w.onehit = p2:checkbox(T("d.one"), cfg.one_hit_destroy, function(v)
        cfg.one_hit_destroy = v
        ctx.apply_all()
    end)
    p2:tooltip(T("d.one.tip"))
    p2:same_line()
    w.dshatter = p2:checkbox(T("d.sht"), cfg.easy_shatter, function(v)
        cfg.easy_shatter = v
        ctx.apply_all()
    end)
    p2:tooltip(T("d.sht.tip"))

    w.dnocull = p2:checkbox(T("d.ncl"), cfg.debris_no_cull, function(v)
        cfg.debris_no_cull = v
        ctx.apply_all()
    end)
    p2:tooltip(T("d.ncl.tip"))

    w.dunlock = p2:combo(T("d.unl"), T.list(P.unlock_disabled_keys), cfg.unlock_disabled_destructibles + 1, function(idx)
        cfg.unlock_disabled_destructibles = idx - 1
        ctx.apply_all()
    end)
    p2:tooltip(T("d.unl.tip"))

    w.ddmg = p2:slider(T("d.dmg"), 0.1, 25.0, cfg.destruction_damage_scale, function(v)
        cfg.destruction_damage_scale = v
        ctx.apply_all()
    end)
    p2:tooltip(T("d.dmg.tip"))
    w.dfrag = p2:slider(T("d.frg"), 0.0, 10.0, cfg.destruction_fragility, function(v)
        cfg.destruction_fragility = math.floor(v + 0.5)
        ctx.apply_all()
    end)
    p2:tooltip(T("d.frg.tip"))
    w.dchain = p2:slider(T("d.chn"), 0.1, 10.0, cfg.chain_reaction_scale, function(v)
        cfg.chain_reaction_scale = v
        ctx.apply_all()
    end)
    p2:tooltip(T("d.chn.tip"))
    w.dcontact = p2:slider(T("d.cnt"), 0.05, 20.0, cfg.contact_break_scale, function(v)
        cfg.contact_break_scale = v
        ctx.apply_all()
    end)
    p2:tooltip(T("d.cnt.tip"))
    w.dlife = p2:slider(T("d.lif"), 0.25, 50.0, cfg.destruction_lifetime, function(v)
        cfg.destruction_lifetime = v
        ctx.apply_all()
    end)
    p2:tooltip(T("d.lif.tip"))
    w.dfade = p2:slider(T("d.fad"), 0.25, 10.0, cfg.debris_fade, function(v)
        cfg.debris_fade = v
        ctx.apply_all()
    end)
    p2:tooltip(T("d.fad.tip"))
    w.ddist = p2:slider(T("d.dst"), 0.25, 10.0, cfg.destruction_distance, function(v)
        cfg.destruction_distance = v
        ctx.apply_all()
    end)
    p2:tooltip(T("d.dst.tip"))
    w.dmax = p2:slider(T("d.max"), 100.0, 500000.0, cfg.destruction_max_pieces, function(v)
        cfg.destruction_max_pieces = math.floor(v + 0.5)
        ctx.apply_all()
    end)
    p2:tooltip(T("d.max.tip"))

    p2:section(T("s.d2"))
    w.dscatter = p2:slider(T("d.sct"), 0.0, 10.0, cfg.debris_scatter_scale, function(v)
        cfg.debris_scatter_scale = v
        ctx.apply_all()
    end)
    p2:tooltip(T("d.sct.tip"))
    w.dmass = p2:slider(T("d.mas"), -1.0, 250.0, cfg.debris_mass, function(v)
        local sv = snap(v, 0.5)
        cfg.debris_mass = sv
        if sv ~= v and w.dmass then p2:set_value(w.dmass, sv) end
        ctx.apply_all()
    end)
    p2:tooltip(T("d.mas.tip"))
    w.ddens = p2:slider(T("d.den"), -1.0, 100.0, cfg.debris_density, function(v)
        -- The overlay returns a float. Its 0.01 is just below Lua's double.
        if math.abs(v - 0.01) < 1e-8 then v = 0.01 end
        local sv = snap(v, 0.01)
        cfg.debris_density = sv
        if sv ~= v and w.ddens then p2:set_value(w.ddens, sv) end
        ctx.apply_all()
    end)
    p2:tooltip(T("d.den.tip"))
    local function material_change(key, v)
        if v < 0 then
            cfg.debris_restitution, cfg.debris_friction = -1, -1
        else
            cfg[key] = v
            ctx.profiles.normalize_material(cfg)
        end
        p2:set_value(w.drest, cfg.debris_restitution)
        p2:set_value(w.dfric, cfg.debris_friction)
        ctx.apply_all()
    end
    w.drest = p2:slider(T("d.rst"), -1.0, 0.98, cfg.debris_restitution, function(v)
        -- float(0.98) exceeds the API's double limit and rejects the whole batch.
        material_change("debris_restitution", math.min(v, 0.98))
    end)
    p2:tooltip(T("d.rst.tip") .. "\n" .. T("d.pair"))
    w.dfric = p2:slider(T("d.frc"), -1.0, 4.0, cfg.debris_friction, function(v)
        material_change("debris_friction", v)
    end)
    p2:tooltip(T("d.frc.tip") .. "\n" .. T("d.pair"))
    w.dgrav = p2:slider(T("d.grv"), -2.0, 6.0, cfg.debris_gravity, function(v)
        cfg.debris_gravity = v
        ctx.apply_all()
    end)
    p2:tooltip(T("d.grv.tip"))
    w.dlindamp = p2:slider(T("d.ldp"), -1.0, 10.0, cfg.debris_lin_damp, function(v)
        local sv = snap(v, 0.0)
        cfg.debris_lin_damp = sv
        if sv ~= v and w.dlindamp then p2:set_value(w.dlindamp, sv) end
        ctx.apply_all()
    end)
    p2:tooltip(T("d.ldp.tip"))
    w.dangdamp = p2:slider(T("d.adp"), -1.0, 10.0, cfg.debris_ang_damp, function(v)
        local sv = snap(v, 0.0)
        cfg.debris_ang_damp = sv
        if sv ~= v and w.dangdamp then p2:set_value(w.dangdamp, sv) end
        ctx.apply_all()
    end)
    p2:tooltip(T("d.adp.tip"))
    w.dmaxlin = p2:slider(T("d.mls"), -1.0, 500.0, cfg.debris_max_linear_speed, function(v)
        local sv = snap(v, 1.0)
        cfg.debris_max_linear_speed = sv
        if sv ~= v and w.dmaxlin then p2:set_value(w.dmaxlin, sv) end
        ctx.apply_all()
    end)
    p2:tooltip(T("d.mls.tip"))
    w.dmaxang = p2:slider(T("d.masp"), -1.0, 500.0, cfg.debris_max_angular_speed, function(v)
        local sv = snap(v, 1.0)
        cfg.debris_max_angular_speed = sv
        if sv ~= v and w.dmaxang then p2:set_value(w.dmaxang, sv) end
        ctx.apply_all()
    end)
    p2:tooltip(T("d.masp.tip"))

    p2:section(T("s.d3"))
    w.wgrav = p2:slider(T("d.wgr"), 0.0, 3.0, cfg.world_gravity, function(v)
        cfg.world_gravity = v
        ctx.apply_all()
    end)
    p2:tooltip(T("d.wgr.tip"))
    w.npccol = p2:checkbox(T("d.npc"), cfg.npc_collision, function(v)
        cfg.npc_collision = v
        ctx.apply_all()
    end)
    p2:tooltip(T("d.npc.tip"))
    p2:same_line()
    w.vortex = p2:checkbox(T("d.vrt"), ctx.rt_obs.vortex_active, function(v)
        if v and not (game.physics and game.physics.vortex_step) then
            ctx.rt_obs.vortex_active = false
            ctx.rt_obs.vortex_last_n = 0
            ctx.rt_obs.vortex_err_logged = false
            ctx.sync_widgets()
            ctx.refresh_status(ctx.mutator_missing_spec("vortex_step"))
            return
        end
        if v and not cfg.mod_enabled then
            cfg.mod_enabled = true
            ctx.apply_all()
        end
        ctx.rt_obs.vortex_active = v
        ctx.rt_obs.vortex_last_n = 0
        ctx.rt_obs.vortex_err_logged = false
        ctx.sync_widgets()
        ctx.refresh_status(v and { key = "d.vrt_on" } or { key = "d.vrt_off" })
    end)
    p2:tooltip(T("d.vrt.tip"))

    p2:button(T("d.brk"), function()
        if not (game.physics and game.physics.break_radius) then
            ctx.refresh_status(ctx.mutator_missing_spec("break_radius"))
            return
        end
        local ok, err = game.physics.break_radius(12.0, 10)
        if bsx.log then
            bsx.log(string.format("havok_physics_ragdoll_blood: Break Radius (12m) -> ok=%s err=%s", tostring(ok), tostring(err)))
        end
        ctx.refresh_status(ok and { key = "d.brk_ok" } or { key = "d.brk_err", vars = { err = tostring(err) } })
    end)
    p2:tooltip(T("d.brk.tip"))
    p2:same_line()
    p2:button(T("d.bls"), function()
        if not (game.physics and game.physics.blast_bodies) then
            ctx.refresh_status(ctx.mutator_missing_spec("blast_bodies"))
            return
        end
        local n, err = game.physics.blast_bodies(16.0, 28.0, {
            upward = 10.0,
            max_vel = 60.0,
            affect_debris = true,
            affect_ragdolls = true,
        })
        if bsx.log then
            bsx.log(string.format("havok_physics_ragdoll_blood: Blast ALL Bodies (16m) -> n=%s err=%s", tostring(n), tostring(err)))
        end
        ctx.refresh_status(n and { key = "d.bls_ok", vars = { n = n } } or { key = "m.blast_err", vars = { err = tostring(err) } })
    end)
    p2:tooltip(T("d.bls.tip"))

    p2:button(T("d.agv"), function()
        if not (game.physics and game.physics.antigrav_pulse) then
            ctx.refresh_status(ctx.mutator_missing_spec("antigrav_pulse"))
            return
        end
        local n, err = game.physics.antigrav_pulse(16.0, 6.5, 4.5, 2.0)
        if bsx.log then
            bsx.log(string.format("havok_physics_ragdoll_blood: Anti-Grav Pulse (16m) -> n=%s err=%s", tostring(n), tostring(err)))
        end
        ctx.refresh_status(n and { key = "d.agv_ok", vars = { n = n } } or { key = "d.agv_err", vars = { err = tostring(err) } })
    end)
    p2:tooltip(T("d.agv.tip"))
    p2:same_line()
    p2:button(T("d.wak"), function()
        if not (game.physics and game.physics.wake_area) then
            ctx.refresh_status(ctx.mutator_missing_spec("wake_area"))
            return
        end
        local ok, err = game.physics.wake_area(16.0)
        if bsx.log then
            bsx.log(string.format("havok_physics_ragdoll_blood: Wake Nearby Physics (16m) -> ok=%s err=%s", tostring(ok), tostring(err)))
        end
        ctx.refresh_status(ok and { key = "d.wak_ok" } or { key = "d.wak_err", vars = { err = tostring(err) } })
    end)
    p2:tooltip(T("d.wak.tip"))
end

function M.sync(ctx)
    local p2 = ctx.panels.p2
    local cfg = ctx.cfg
    local w = ctx.w
    if not p2 then return end
    if w.pers then p2:set_value(w.pers, cfg.persistent_destruction) end
    if w.fullphys then p2:set_value(w.fullphys, cfg.full_physics_debris) end
    if w.onehit then p2:set_value(w.onehit, cfg.one_hit_destroy) end
    if w.dshatter then p2:set_value(w.dshatter, cfg.easy_shatter) end
    if w.dnocull then p2:set_value(w.dnocull, cfg.debris_no_cull) end
    if w.dunlock then p2:set_value(w.dunlock, (cfg.unlock_disabled_destructibles or 0) + 1) end
    if w.ddmg then p2:set_value(w.ddmg, cfg.destruction_damage_scale) end
    if w.dfrag then p2:set_value(w.dfrag, cfg.destruction_fragility) end
    if w.dchain then p2:set_value(w.dchain, cfg.chain_reaction_scale) end
    if w.dcontact then p2:set_value(w.dcontact, cfg.contact_break_scale) end
    if w.dlife then p2:set_value(w.dlife, cfg.destruction_lifetime) end
    if w.dfade then p2:set_value(w.dfade, cfg.debris_fade) end
    if w.ddist then p2:set_value(w.ddist, cfg.destruction_distance) end
    if w.dmax then p2:set_value(w.dmax, cfg.destruction_max_pieces) end
    if w.dscatter then p2:set_value(w.dscatter, cfg.debris_scatter_scale) end
    if w.dmass then p2:set_value(w.dmass, cfg.debris_mass) end
    if w.ddens then p2:set_value(w.ddens, cfg.debris_density) end
    if w.drest then p2:set_value(w.drest, cfg.debris_restitution) end
    if w.dfric then p2:set_value(w.dfric, cfg.debris_friction) end
    if w.dgrav then p2:set_value(w.dgrav, cfg.debris_gravity) end
    if w.dlindamp then p2:set_value(w.dlindamp, cfg.debris_lin_damp) end
    if w.dangdamp then p2:set_value(w.dangdamp, cfg.debris_ang_damp) end
    if w.dmaxlin then p2:set_value(w.dmaxlin, cfg.debris_max_linear_speed) end
    if w.dmaxang then p2:set_value(w.dmaxang, cfg.debris_max_angular_speed) end
    if w.wgrav then p2:set_value(w.wgrav, cfg.world_gravity) end
    if w.npccol then p2:set_value(w.npccol, cfg.npc_collision) end
    if w.vortex then p2:set_value(w.vortex, ctx.rt_obs.vortex_active) end
end

return M
