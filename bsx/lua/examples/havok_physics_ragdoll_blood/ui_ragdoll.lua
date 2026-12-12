-- Tab 3: Ragdoll Motors & Collisions panel for havok_physics_ragdoll_blood.

local M = {}

function M.build(ctx)
    local cfg = ctx.cfg
    local P = ctx.P
    local T = ctx.T
    local w = ctx.w
    local snap = ctx.snap_optional

    local p3 = ctx.panels.p3
    if p3 then
        p3:set_title(T("p3"))
        p3:clear()
    else
        p3 = bsx.ui.panel(T("p3"), {
            title = T("p3"),
            width = 480,
        })
        ctx.panels.p3 = p3
    end

    w.s3 = p3:text(T("r.rdy"))

    p3:section(T("s.r1"))
    p3:button(T("r.p1"), function()
        ctx.apply_preset(P.ragdoll_realistic_heavy, { key = "r.p1_ok" })
    end)
    p3:tooltip(T("r.p1.tip"))
    p3:same_line()
    p3:button(T("r.p2"), function()
        ctx.apply_preset(P.ragdoll_cinematic_launch, { key = "r.p2_ok" })
    end)
    p3:tooltip(T("r.p2.tip"))
    p3:same_line()
    p3:button(T("r.p3"), function()
        ctx.reset_ragdoll_to_vanilla_cfg()
        local ok = ctx.apply_all()
        ctx.sync_widgets()
        if ok then ctx.refresh_status({ key = "r.p3_ok" }) end
    end)
    p3:tooltip(T("r.p3.tip"))

    p3:section(T("s.r2"))
    w.freefall = p3:checkbox(T("r.ff"), cfg.instant_free_fall, function(v)
        cfg.instant_free_fall = v
        ctx.apply_all()
    end)
    p3:tooltip(T("r.ff.tip"))
    p3:same_line()
    w.nf = p3:checkbox(T("r.nf"), cfg.never_freeze, function(v)
        cfg.never_freeze = v
        ctx.apply_all()
    end)
    p3:tooltip(T("r.nf.tip"))
    w.unc = p3:checkbox(T("r.unc"), cfg.unclamp_speed, function(v)
        cfg.unclamp_speed = v
        ctx.apply_all()
    end)
    p3:tooltip(T("r.unc.tip"))

    w.rgrav = p3:slider(T("r.grv"), -2.0, 4.0, cfg.ragdoll_gravity, function(v)
        cfg.ragdoll_gravity = v
        ctx.apply_all()
    end)
    p3:tooltip(T("r.grv.tip"))
    w.rlindamp = p3:slider(T("r.ldp"), -1.0, 10.0, cfg.ragdoll_lin_damp, function(v)
        local sv = snap(v, 0.0)
        cfg.ragdoll_lin_damp = sv
        if sv ~= v and w.rlindamp then p3:set_value(w.rlindamp, sv) end
        ctx.apply_all()
    end)
    p3:tooltip(T("r.ldp.tip"))
    w.rangdamp = p3:slider(T("r.adp"), -1.0, 10.0, cfg.ragdoll_ang_damp, function(v)
        local sv = snap(v, 0.0)
        cfg.ragdoll_ang_damp = sv
        if sv ~= v and w.rangdamp then p3:set_value(w.rangdamp, sv) end
        ctx.apply_all()
    end)
    p3:tooltip(T("r.adp.tip"))
    w.dlaunch = p3:slider(T("r.dln"), 0.0, 10.0, cfg.death_launch, function(v)
        cfg.death_launch = v
        ctx.apply_all()
    end)
    p3:tooltip(T("r.dln.tip"))
    w.rimp = p3:slider(T("r.imp"), 0.0, 5.0, cfg.ragdoll_impulse, function(v)
        cfg.ragdoll_impulse = v
        ctx.apply_all()
    end)
    p3:tooltip(T("r.imp.tip"))
    w.rhoriz = p3:slider(T("r.hrz"), 0.0, 5.0, cfg.ragdoll_horizontal, function(v)
        cfg.ragdoll_horizontal = v
        ctx.apply_all()
    end)
    p3:tooltip(T("r.hrz.tip"))
    -- Profiles and API 9 use quarter-m/s units. Show the actual added velocity
    -- and cover the full range accepted by existing profiles.
    w.rlift = p3:slider(T("r.lft"), -2.5, 3.75, cfg.ragdoll_lift / 4, function(v)
        cfg.ragdoll_lift = v * 4
        ctx.apply_all()
    end)
    p3:tooltip(T("r.lft.tip"))
    w.rvel = p3:slider(T("r.vel"), 0.0, 4.0, cfg.ragdoll_velocity, function(v)
        cfg.ragdoll_velocity = v
        ctx.apply_all()
    end)
    p3:tooltip(T("r.vel.tip"))
    w.rtrans = p3:slider(T("r.trn"), 0.1, 4.0, cfg.ragdoll_transition, function(v)
        cfg.ragdoll_transition = v
        ctx.apply_all()
    end)
    p3:tooltip(T("r.trn.tip"))
    w.clife = p3:slider(T("r.clf"), 10.0, 600.0, cfg.corpse_lifetime, function(v)
        cfg.corpse_lifetime = v
        ctx.apply_all()
    end)
    p3:tooltip(T("r.clf.tip"))
    w.cmax = p3:slider(T("r.cmx"), 10.0, 200.0, cfg.max_dead_bodies, function(v)
        cfg.max_dead_bodies = math.floor(v + 0.5)
        ctx.apply_all()
    end)
    p3:tooltip(T("r.cmx.tip"))

    p3:section(T("s.r3"))
    w.stiff = p3:slider(T("r.stf"), 0.0, 1.0, cfg.motor_stiffness, function(v)
        cfg.motor_stiffness = v
        ctx.apply_all()
    end)
    p3:tooltip(T("r.stf.tip"))
    w.mtau = p3:slider(T("r.tau"), 0.0, 5.0, cfg.motor_tau_scale, function(v)
        cfg.motor_tau_scale = v
        ctx.apply_all()
    end)
    p3:tooltip(T("r.tau.tip"))
    w.mdamp = p3:slider(T("r.dmp"), 0.0, 5.0, cfg.motor_damping_scale, function(v)
        cfg.motor_damping_scale = v
        ctx.apply_all()
    end)
    p3:tooltip(T("r.dmp.tip"))
    w.mforce = p3:slider(T("r.frc"), 0.0, 5.0, cfg.motor_max_force_scale, function(v)
        cfg.motor_max_force_scale = v
        ctx.apply_all()
    end)
    p3:tooltip(T("r.frc.tip"))
    w.hgain = p3:slider(T("r.hgn"), 0.0, 5.0, cfg.hierarchy_gain_scale, function(v)
        cfg.hierarchy_gain_scale = v
        ctx.apply_all()
    end)
    p3:tooltip(T("r.hgn.tip"))

    p3:section(T("s.r4"))
    w.impmode = p3:combo(T("r.imd"), T.list(P.impulse_mode_keys), cfg.impulse_mode + 1, function(idx)
        cfg.impulse_mode = idx - 1
        ctx.apply_all()
    end)
    p3:tooltip(T("r.imd.tip"))
    w.dirfall = p3:slider(T("r.dfl"), -1.0, 1.0, cfg.directional_falloff, function(v)
        local sv = snap(v, 0.0)
        cfg.directional_falloff = sv
        if sv ~= v and w.dirfall then p3:set_value(w.dirfall, sv) end
        ctx.apply_all()
    end)
    p3:tooltip(T("r.dfl.tip"))
    w.ptfall = p3:slider(T("r.pfl"), -1.0, 1.0, cfg.point_falloff, function(v)
        local sv = snap(v, 0.0)
        cfg.point_falloff = sv
        if sv ~= v and w.ptfall then p3:set_value(w.ptfall, sv) end
        ctx.apply_all()
    end)
    p3:tooltip(T("r.pfl.tip"))
    p3:button(T("r.whp"), function()
        ctx.test_head_limb_whip()
    end)
    p3:tooltip(T("r.whp.tip"))

    p3:section(T("s.r5"))
    w.cpile = p3:checkbox(T("r.cpl"), cfg.corpse_piling, function(v)
        cfg.corpse_piling = v
        ctx.apply_all()
    end)
    p3:tooltip(T("r.cpl.tip"))
    p3:same_line()
    w.dhrag = p3:checkbox(T("r.dhr"), cfg.debris_hits_ragdolls, function(v)
        cfg.debris_hits_ragdolls = v
        ctx.apply_all()
    end)
    p3:tooltip(T("r.dhr.tip"))
    w.dhnpc = p3:checkbox(T("r.dhn"), cfg.debris_hits_npcs, function(v)
        cfg.debris_hits_npcs = v
        ctx.apply_all()
    end)
    p3:tooltip(T("r.dhn.tip"))
    p3:same_line()
    w.chnpc = p3:checkbox(T("r.chn"), cfg.corpses_hit_npcs, function(v)
        cfg.corpses_hit_npcs = v
        ctx.apply_all()
    end)
    p3:tooltip(T("r.chn.tip"))
    w.bowl = p3:slider(T("r.bwl"), 0.0, 30.0, cfg.bowling_trip_threshold, function(v)
        cfg.bowling_trip_threshold = v
        ctx.apply_all()
    end)
    p3:tooltip(T("r.bwl.tip"))

    p3:section(T("s.r6"))
    p3:button(T("r.rpl"), function()
        if not (game.physics and game.physics.trigger_ragdoll) then
            ctx.refresh_status(ctx.mutator_missing_spec("trigger_ragdoll"))
            return
        end
        local ok, err = game.physics.trigger_ragdoll("dynamic")
        if bsx.log then bsx.log("havok_physics_ragdoll_blood: Ragdoll Player -> " .. (ok and "ok" or tostring(err))) end
        ctx.refresh_status(ok and { key = "r.rpl_ok" } or { key = "r.rpl_err", vars = { err = tostring(err) } })
    end)
    p3:tooltip(T("r.rpl.tip"))
    p3:same_line()
    p3:button(T("r.spl"), function()
        if not (game.physics and game.physics.trigger_ragdoll) then
            ctx.refresh_status(ctx.mutator_missing_spec("trigger_ragdoll"))
            return
        end
        local ok, err = game.physics.trigger_ragdoll("off")
        if bsx.log then bsx.log("havok_physics_ragdoll_blood: Stand Up Player -> " .. (ok and "ok" or tostring(err))) end
        ctx.refresh_status(ok and { key = "r.spl_ok" } or { key = "r.spl_err", vars = { err = tostring(err) } })
    end)
    p3:tooltip(T("r.spl.tip"))

    p3:button(T("r.rnp"), function()
        ctx.trigger_nearest_npc_ragdoll("dynamic", nil, "Ragdolled", nil, "r.act_rag")
    end)
    p3:tooltip(T("r.rnp.tip"))
    p3:same_line()
    p3:button(T("r.snp"), function()
        ctx.stand_up_nearest_npc()
    end)
    p3:tooltip(T("r.snp.tip"))

    p3:button(T("r.lpl"), function()
        if not (game.physics and game.physics.trigger_ragdoll and game.physics.apply_ragdoll_impulse) then
            ctx.refresh_status(ctx.mutator_missing_spec("apply_ragdoll_impulse"))
            return
        end
        local rag_ok, rag_err = game.physics.trigger_ragdoll("dynamic")
        local ok, err = game.physics.apply_ragdoll_impulse(0.0, 28.0, 0.0)
        if bsx.log then
            bsx.log(string.format("havok_physics_ragdoll_blood: Launch Player Up -> rag=%s imp=%s",
                rag_ok and "ok" or tostring(rag_err), ok and "ok" or tostring(err)))
        end
        ctx.refresh_status(ok and { key = "r.lpl_ok" } or { key = "r.lpl_err", vars = { err = tostring(err) } })
    end)
    p3:tooltip(T("r.lpl.tip"))
    p3:same_line()
    p3:button(T("r.bnp"), function()
        ctx.blast_nearby_npcs()
    end)
    p3:tooltip(T("r.bnp.tip"))
end

function M.sync(ctx)
    local p3 = ctx.panels.p3
    local cfg = ctx.cfg
    local w = ctx.w
    if not p3 then return end
    if w.freefall then p3:set_value(w.freefall, cfg.instant_free_fall) end
    if w.nf then p3:set_value(w.nf, cfg.never_freeze) end
    if w.unc then p3:set_value(w.unc, cfg.unclamp_speed) end
    if w.rgrav then p3:set_value(w.rgrav, cfg.ragdoll_gravity) end
    if w.rlindamp then p3:set_value(w.rlindamp, cfg.ragdoll_lin_damp) end
    if w.rangdamp then p3:set_value(w.rangdamp, cfg.ragdoll_ang_damp) end
    if w.dlaunch then p3:set_value(w.dlaunch, cfg.death_launch) end
    if w.rimp then p3:set_value(w.rimp, cfg.ragdoll_impulse) end
    if w.rhoriz then p3:set_value(w.rhoriz, cfg.ragdoll_horizontal) end
    if w.rlift then p3:set_value(w.rlift, cfg.ragdoll_lift / 4) end
    if w.rvel then p3:set_value(w.rvel, cfg.ragdoll_velocity) end
    if w.rtrans then p3:set_value(w.rtrans, cfg.ragdoll_transition) end
    if w.clife then p3:set_value(w.clife, cfg.corpse_lifetime) end
    if w.cmax then p3:set_value(w.cmax, cfg.max_dead_bodies) end
    if w.stiff then p3:set_value(w.stiff, cfg.motor_stiffness) end
    if w.mtau then p3:set_value(w.mtau, cfg.motor_tau_scale) end
    if w.mdamp then p3:set_value(w.mdamp, cfg.motor_damping_scale) end
    if w.mforce then p3:set_value(w.mforce, cfg.motor_max_force_scale) end
    if w.hgain then p3:set_value(w.hgain, cfg.hierarchy_gain_scale) end
    if w.impmode then p3:set_value(w.impmode, cfg.impulse_mode + 1) end
    if w.dirfall then p3:set_value(w.dirfall, cfg.directional_falloff) end
    if w.ptfall then p3:set_value(w.ptfall, cfg.point_falloff) end
    if w.cpile then p3:set_value(w.cpile, cfg.corpse_piling) end
    if w.dhrag then p3:set_value(w.dhrag, cfg.debris_hits_ragdolls) end
    if w.dhnpc then p3:set_value(w.dhnpc, cfg.debris_hits_npcs) end
    if w.chnpc then p3:set_value(w.chnpc, cfg.corpses_hit_npcs) end
    if w.bowl then p3:set_value(w.bowl, cfg.bowling_trip_threshold) end
end

return M
