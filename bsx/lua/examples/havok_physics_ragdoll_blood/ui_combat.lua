-- Tab 4: Combat, Deaths & Anim Control panel for havok_physics_ragdoll_blood.

local M = {}

function M.build(ctx)
    local cfg = ctx.cfg
    local P = ctx.P
    local T = ctx.T
    local w = ctx.w

    local p4 = ctx.panels.p4
    if p4 then
        p4:set_title(T("p4"))
        p4:clear()
    else
        p4 = bsx.ui.panel(T("p4"), {
            title = T("p4"),
            width = 480,
        })
        ctx.panels.p4 = p4
    end

    w.s4 = p4:text(T("c.rdy"))
    w.c_limits = p4:text(" ")

    p4:section(T("s.c1"))
    w.f0death = p4:checkbox(T("c.f0"), cfg.frame0_death_ragdoll, function(v)
        cfg.frame0_death_ragdoll = v
        ctx.apply_all()
    end)
    p4:tooltip(T("c.f0.tip"))
    w.no_kill_anims = p4:checkbox(T("c.nka"), cfg.no_kill_animations, function(v)
        cfg.no_kill_animations = v
        ctx.apply_all()
    end)
    p4:tooltip(T("c.nka.tip"))
    w.bypass_fatal = p4:checkbox(T("c.bft"), cfg.bypass_fatal_bleedout, function(v)
        cfg.bypass_fatal_bleedout = v
        ctx.apply_all()
    end)
    p4:tooltip(T("c.bft.tip"))

    w.slowmo = p4:combo(T("c.slm"), T.list(P.fx_suppress_keys), cfg.suppress_kill_slowmo + 1, function(idx)
        cfg.suppress_kill_slowmo = idx - 1
        ctx.apply_all()
    end)
    p4:tooltip(T("c.slm.tip"))
    w.camcut = p4:combo(T("c.cmc"), T.list(P.fx_suppress_keys), cfg.suppress_finisher_camera + 1, function(idx)
        cfg.suppress_finisher_camera = idx - 1
        ctx.apply_all()
    end)
    p4:tooltip(T("c.cmc.tip"))
    w.rhr = p4:combo(T("c.rhr"), T.list(P.hit_react_keys), cfg.reduce_hit_reactions + 1, function(idx)
        cfg.reduce_hit_reactions = idx - 1
        ctx.apply_all()
    end)
    p4:tooltip(T("c.rhr.tip"))
    w.hrdur = p4:slider(T("c.hrd"), 0.0, 1.0, cfg.hit_reaction_duration_scale, function(v)
        cfg.hit_reaction_duration_scale = v
        ctx.apply_all()
    end)
    p4:tooltip(T("c.hrd.tip"))
    w.hpush = p4:slider(T("c.hps"), 0.0, 2.0, cfg.hit_pushback_scale, function(v)
        cfg.hit_pushback_scale = v
        ctx.apply_all()
    end)
    p4:tooltip(T("c.hps.tip"))
    w.dfin = p4:combo(T("c.dfn"), T.list(P.finisher_grab_keys), cfg.disable_finisher_grabs + 1, function(idx)
        cfg.disable_finisher_grabs = idx - 1
        ctx.apply_all()
    end)
    p4:tooltip(T("c.dfn.tip"))
    w.finhp = p4:slider(T("c.fhp"), 0.0, 0.5, cfg.finisher_hp_threshold, function(v)
        cfg.finisher_hp_threshold = v
        ctx.apply_all()
    end)
    p4:tooltip(T("c.fhp.tip"))

    p4:section(T("s.c2"))
    w.phstop = p4:slider(T("c.phs"), 0.0, 2.0, cfg.player_hitstop_scale, function(v)
        cfg.player_hitstop_scale = v
        ctx.apply_all()
    end)
    p4:tooltip(T("c.phs.tip"))
    w.nhstop = p4:slider(T("c.nhs"), 0.0, 2.0, cfg.npc_hitstop_scale, function(v)
        cfg.npc_hitstop_scale = v
        ctx.apply_all()
    end)
    p4:tooltip(T("c.nhs.tip"))
    w.patkspd = p4:slider(T("c.pas"), 0.5, 3.0, cfg.player_attack_anim_speed, function(v)
        cfg.player_attack_anim_speed = v
        ctx.apply_all()
    end)
    p4:tooltip(T("c.pas.tip"))
    w.precspd = p4:slider(T("c.prs"), 1.0, 3.0, cfg.player_recovery_speed, function(v)
        cfg.player_recovery_speed = v
        ctx.apply_all()
    end)
    p4:tooltip(T("c.prs.tip"))
    w.nreactspd = p4:slider(T("c.nrs"), 1.0, 4.0, cfg.npc_hit_reaction_speed, function(v)
        cfg.npc_hit_reaction_speed = v
        ctx.apply_all()
    end)
    p4:tooltip(T("c.nrs.tip"))
    w.acancel = p4:slider(T("c.acw"), 0.0, 1.0, cfg.attack_cancel_window_scale, function(v)
        cfg.attack_cancel_window_scale = v
        ctx.apply_all()
    end)
    p4:tooltip(T("c.acw.tip"))
    w.camlock = p4:checkbox(T("c.clk"), cfg.suppress_combat_camera_lock, function(v)
        cfg.suppress_combat_camera_lock = v
        ctx.apply_all()
    end)
    p4:tooltip(T("c.clk.tip"))
    p4:same_line()
    w.atkrot = p4:checkbox(T("c.aro"), cfg.suppress_forced_attack_rotation, function(v)
        cfg.suppress_forced_attack_rotation = v
        ctx.apply_all()
    end)
    p4:tooltip(T("c.aro.tip"))

    p4:section(T("s.c3"))
    w.flinch = p4:checkbox(T("c.fln"), cfg.hit_flinch_enabled, function(v)
        cfg.hit_flinch_enabled = v
        ctx.apply_all()
    end)
    p4:tooltip(T("c.fln.tip"))
    w.flinch_preset = p4:combo(T("c.fpr"), T.list(P.flinch_preset_keys),
        ctx.flinch_preset_to_index(cfg.hit_flinch_preset), function(idx)
            cfg.hit_flinch_preset = P.flinch_preset_values[idx] or 7
            ctx.apply_all()
        end)
    p4:tooltip(T("c.fpr.tip"))
    w.fdur = p4:slider(T("c.fdu"), 0.05, 1.5, cfg.hit_flinch_duration, function(v)
        cfg.hit_flinch_duration = v
        ctx.apply_all()
    end)
    p4:tooltip(T("c.fdu.tip"))
    w.fstiff = p4:slider(T("c.fst"), 0.0, 1.0, cfg.hit_flinch_stiffness, function(v)
        cfg.hit_flinch_stiffness = v
        ctx.apply_all()
    end)
    p4:tooltip(T("c.fst.tip"))
    w.fimp = p4:slider(T("c.fim"), 0.0, 15.0, cfg.hit_flinch_impulse, function(v)
        cfg.hit_flinch_impulse = v
        ctx.apply_all()
    end)
    p4:tooltip(T("c.fim.tip"))
    w.fcd = p4:slider(T("c.fcd"), 0.05, 5.0, cfg.hit_flinch_cooldown, function(v)
        cfg.hit_flinch_cooldown = v
        ctx.apply_all()
    end)
    p4:tooltip(T("c.fcd.tip"))

    p4:section(T("s.c4"))
    w.htrip = p4:checkbox(T("c.htr"), cfg.heavy_hit_trips, function(v)
        cfg.heavy_hit_trips = v
        ctx.apply_all()
    end)
    p4:tooltip(T("c.htr.tip"))
    w.hdmg = p4:slider(T("c.hdg"), 10.0, 1000.0, cfg.heavy_hit_min_damage, function(v)
        cfg.heavy_hit_min_damage = v
        ctx.apply_all()
    end)
    p4:tooltip(T("c.hdg.tip"))
    w.hchance = p4:slider(T("c.hch"), 0.0, 1.0, cfg.heavy_hit_chance, function(v)
        cfg.heavy_hit_chance = v
        ctx.apply_all()
    end)
    p4:tooltip(T("c.hch.tip"))
    w.himp = p4:slider(T("c.him"), 0.0, 20.0, cfg.heavy_hit_impulse, function(v)
        cfg.heavy_hit_impulse = v
        ctx.apply_all()
    end)
    p4:tooltip(T("c.him.tip"))
    w.hcd = p4:slider(T("c.hcd"), 0.2, 15.0, cfg.heavy_hit_cooldown, function(v)
        cfg.heavy_hit_cooldown = v
        ctx.apply_all()
    end)
    p4:tooltip(T("c.hcd.tip"))

    w.btrip = p4:checkbox(T("c.btr"), cfg.sprint_bump_trips, function(v)
        cfg.sprint_bump_trips = v
        ctx.apply_all()
    end)
    p4:tooltip(T("c.btr.tip"))
    w.btarget = p4:combo(T("c.btg"), T.list(P.bump_target_keys), cfg.sprint_bump_target + 1, function(idx)
        cfg.sprint_bump_target = idx - 1
        ctx.apply_all()
    end)
    p4:tooltip(T("c.btg.tip"))
    w.bspeed = p4:slider(T("c.bsp"), 1.0, 15.0, cfg.sprint_bump_min_speed, function(v)
        cfg.sprint_bump_min_speed = v
        ctx.apply_all()
    end)
    p4:tooltip(T("c.bsp.tip"))
    w.bimp = p4:slider(T("c.bim"), 0.0, 20.0, cfg.sprint_bump_impulse, function(v)
        cfg.sprint_bump_impulse = v
        ctx.apply_all()
    end)
    p4:tooltip(T("c.bim.tip"))
    w.bcd = p4:slider(T("c.bcd"), 0.2, 15.0, cfg.sprint_bump_cooldown, function(v)
        cfg.sprint_bump_cooldown = v
        ctx.apply_all()
    end)
    p4:tooltip(T("c.bcd.tip"))

    p4:section(T("s.c5"))
    p4:button(T("c.upl"), function()
        ctx.trigger_nearest_npc_ragdoll("upper_additive_pulse", 0.65, "Upper Pulse", {
            bone = "head",
            mag = 50.0,
            dy = 0.25,
            followup_bone = "chest",
            followup_mag = 45.0,
        }, "c.act_up")
    end)
    p4:tooltip(T("c.upl.tip"))
    p4:same_line()
    p4:button(T("c.usp"), function()
        ctx.trigger_nearest_npc_ragdoll("upper_body_spring", 0.75, "Upper Spring", {
            bone = "chest",
            mag = 55.0,
            dy = 0.25,
            followup_bone = "head",
            followup_mag = 40.0,
        }, "c.act_us")
    end)
    p4:tooltip(T("c.usp.tip"))
    p4:button(T("c.tnp"), function()
        ctx.trigger_nearest_npc_fall()
    end)
    p4:tooltip(T("c.tnp.tip"))
    p4:same_line()
    p4:button(T("c.tpl"), function()
        if not (game.physics and game.physics.trigger_fall) then
            ctx.refresh_status(ctx.mutator_missing_spec("trigger_fall"))
            return
        end
        local ok, err = game.physics.trigger_fall(nil, { ix = 3.5, iy = 2.2, iz = 0.0, cliff_fall = true })
        if bsx.log then bsx.log("havok_physics_ragdoll_blood: Trip / Fall Player -> " .. (ok and "ok" or tostring(err))) end
        ctx.refresh_status(ok and { key = "c.tpl_ok" } or { key = "m.trip_err", vars = { err = tostring(err) } })
    end)
    p4:tooltip(T("c.tpl.tip"))
end

function M.sync(ctx)
    local p4 = ctx.panels.p4
    local cfg = ctx.cfg
    local w = ctx.w
    if not p4 then return end
    if w.f0death then p4:set_value(w.f0death, cfg.frame0_death_ragdoll) end
    if w.no_kill_anims then p4:set_value(w.no_kill_anims, cfg.no_kill_animations) end
    if w.bypass_fatal then p4:set_value(w.bypass_fatal, cfg.bypass_fatal_bleedout) end
    if w.slowmo then p4:set_value(w.slowmo, cfg.suppress_kill_slowmo + 1) end
    if w.camcut then p4:set_value(w.camcut, cfg.suppress_finisher_camera + 1) end
    if w.rhr then p4:set_value(w.rhr, cfg.reduce_hit_reactions + 1) end
    if w.hrdur then p4:set_value(w.hrdur, cfg.hit_reaction_duration_scale) end
    if w.hpush then p4:set_value(w.hpush, cfg.hit_pushback_scale) end
    if w.dfin then p4:set_value(w.dfin, cfg.disable_finisher_grabs + 1) end
    if w.finhp then p4:set_value(w.finhp, cfg.finisher_hp_threshold) end
    if w.phstop then p4:set_value(w.phstop, cfg.player_hitstop_scale) end
    if w.nhstop then p4:set_value(w.nhstop, cfg.npc_hitstop_scale) end
    if w.patkspd then p4:set_value(w.patkspd, cfg.player_attack_anim_speed) end
    if w.precspd then p4:set_value(w.precspd, cfg.player_recovery_speed) end
    if w.nreactspd then p4:set_value(w.nreactspd, cfg.npc_hit_reaction_speed) end
    if w.acancel then p4:set_value(w.acancel, cfg.attack_cancel_window_scale) end
    if w.camlock then p4:set_value(w.camlock, cfg.suppress_combat_camera_lock) end
    if w.atkrot then p4:set_value(w.atkrot, cfg.suppress_forced_attack_rotation) end
    if w.flinch then p4:set_value(w.flinch, cfg.hit_flinch_enabled) end
    if w.flinch_preset then p4:set_value(w.flinch_preset, ctx.flinch_preset_to_index(cfg.hit_flinch_preset)) end
    if w.fdur then p4:set_value(w.fdur, cfg.hit_flinch_duration) end
    if w.fstiff then p4:set_value(w.fstiff, cfg.hit_flinch_stiffness) end
    if w.fimp then p4:set_value(w.fimp, cfg.hit_flinch_impulse) end
    if w.fcd then p4:set_value(w.fcd, cfg.hit_flinch_cooldown) end
    if w.htrip then p4:set_value(w.htrip, cfg.heavy_hit_trips) end
    if w.hdmg then p4:set_value(w.hdmg, cfg.heavy_hit_min_damage) end
    if w.hchance then p4:set_value(w.hchance, cfg.heavy_hit_chance) end
    if w.himp then p4:set_value(w.himp, cfg.heavy_hit_impulse) end
    if w.hcd then p4:set_value(w.hcd, cfg.heavy_hit_cooldown) end
    if w.btrip then p4:set_value(w.btrip, cfg.sprint_bump_trips) end
    if w.btarget then p4:set_value(w.btarget, cfg.sprint_bump_target + 1) end
    if w.bspeed then p4:set_value(w.bspeed, cfg.sprint_bump_min_speed) end
    if w.bimp then p4:set_value(w.bimp, cfg.sprint_bump_impulse) end
    if w.bcd then p4:set_value(w.bcd, cfg.sprint_bump_cooldown) end
end

return M
