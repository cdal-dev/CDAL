-- Tab 1: Blood & Gore panel for havok_physics_ragdoll_blood.

local M = {}

local function match_blood_look(cfg, presets)
    for i = 2, #presets do
        local pr = presets[i]
        if (cfg.crisp_blood_decals == true) == (pr.crisp_blood_decals == true)
            and math.abs((cfg.body_blood_scale or 1.0) - pr.body_blood_scale) < 1e-3
            and math.abs((cfg.body_stain_opacity or -1.0) - pr.body_stain_opacity) < 1e-3
            and math.abs((cfg.body_slope_sharpness or -1.0) - pr.body_slope_sharpness) < 1e-3
            and math.abs((cfg.blood_tint_r or -1.0) - pr.blood_tint_r) < 1e-3
            and math.abs((cfg.blood_tint_g or -1.0) - pr.blood_tint_g) < 1e-3
            and math.abs((cfg.blood_tint_b or -1.0) - pr.blood_tint_b) < 1e-3 then
            return i
        end
    end
    return 1
end

function M.build(ctx)
    local cfg = ctx.cfg
    local P = ctx.P
    local T = ctx.T
    local w = ctx.w
    local snap = ctx.snap_optional

    local p1 = ctx.panels.p1
    if p1 then
        p1:set_title(T("p1"))
        p1:clear()
    else
        p1 = bsx.ui.panel(T("p1"), {
            title = T("p1"),
            width = 480,
            toggle_key = "ctrl+alt+shift+f3",
        })
        ctx.panels.p1 = p1
    end

    w.s1 = p1:text(T("b.rdy"))

    w.master = p1:checkbox(T("b.en"), cfg.mod_enabled, function(v)
        cfg.mod_enabled = v
        if not v then ctx.stop_vortex() end
        ctx.apply_all()
        ctx.sync_widgets()
    end)
    p1:tooltip(T("b.en.tip"))

    p1:section(T("s.b1"))
    w.dl = p1:slider(T("b.dl"), 0.1, 20.0, cfg.decal_lifetime, function(v)
        cfg.decal_lifetime = v
        ctx.apply_all()
    end)
    p1:tooltip(T("b.dl.tip"))
    w.df = p1:slider(T("b.df"), 0.1, 5.0, cfg.decal_fade, function(v)
        cfg.decal_fade = v
        ctx.apply_all()
    end)
    p1:tooltip(T("b.df.tip"))
    w.mbd = p1:slider(T("b.mbd"), 6.0, 32.0, cfg.max_body_decals, function(v)
        cfg.max_body_decals = math.floor(v + 0.5)
        ctx.apply_all()
    end)
    p1:tooltip(T("b.mbd.tip"))
    w.mhb = p1:slider(T("b.mhb"), 1.0, 5.0, cfg.multi_hit_blood_count, function(v)
        cfg.multi_hit_blood_count = math.floor(v + 0.5)
        ctx.apply_all()
    end)
    p1:tooltip(T("b.mhb.tip"))
    w.pspat = p1:checkbox(T("b.psp"), cfg.player_attacker_spatter, function(v)
        cfg.player_attacker_spatter = v
        ctx.apply_all()
    end)
    p1:tooltip(T("b.psp.tip"))
    w.pspati = p1:slider(T("b.pspi"), 0.2, 3.0, cfg.player_spatter_intensity, function(v)
        cfg.player_spatter_intensity = v
        ctx.apply_all()
    end)
    p1:tooltip(T("b.pspi.tip"))
    w.pspatd = p1:slider(T("b.pspd"), 15.0, 300.0, cfg.player_blood_duration_sec, function(v)
        cfg.player_blood_duration_sec = v
        ctx.apply_all()
    end)
    p1:tooltip(T("b.pspd.tip"))
    w.bcleanp = p1:button(T("b.clnp"), function()
        if not (game.blood and game.blood.clean_player_blood) then
            ctx.refresh_status(ctx.mutator_missing_spec("clean_player_blood"))
            return
        end
        local ok, err = game.blood.clean_player_blood()
        ctx.refresh_status(ok and { key = "b.clnp_ok" } or { key = "b.clnp_err", vars = { err = tostring(err) } })
    end)
    p1:tooltip(T("b.clnp.tip"))
    w.po = p1:checkbox(T("b.po"), cfg.player_only, function(v)
        cfg.player_only = v
        if v then cfg.npc_only = false end
        ctx.apply_all()
        ctx.sync_widgets()
    end)
    p1:tooltip(T("b.po.tip") .. "\n" .. T("b.scope"))
    p1:same_line()
    w.no = p1:checkbox(T("b.no"), cfg.npc_only, function(v)
        cfg.npc_only = v
        if v then cfg.player_only = false end
        ctx.apply_all()
        ctx.sync_widgets()
    end)
    p1:tooltip(T("b.no.tip") .. "\n" .. T("b.scope"))

    p1:section(T("s.b2"))
    w.unlim = p1:checkbox(T("b.unl"), cfg.unlimited_blood_pools, function(v)
        cfg.unlimited_blood_pools = v
        ctx.apply_all()
    end)
    p1:tooltip(T("b.unl.tip"))
    w.shpools = p1:checkbox(T("b.shp"), cfg.spawn_hit_blood_pools, function(v)
        cfg.spawn_hit_blood_pools = v
        ctx.apply_all()
    end)
    p1:tooltip(T("b.shp.tip"))
    w.sbscale = p1:slider(T("b.sbs"), 0.15, 2.5, cfg.spawned_blood_scale, function(v)
        cfg.spawned_blood_scale = v
        ctx.apply_all()
    end)
    p1:tooltip(T("b.sbs.tip"))
    w.cbleed = p1:checkbox(T("b.cbl"), cfg.corpse_bleed_pools, function(v)
        cfg.corpse_bleed_pools = v
        ctx.apply_all()
    end)
    p1:tooltip(T("b.cbl.tip"))
    w.aspray = p1:checkbox(T("b.asp"), cfg.arterial_spray_bursts, function(v)
        cfg.arterial_spray_bursts = v
        ctx.apply_all()
    end)
    p1:tooltip(T("b.asp.tip"))
    w.bfoot = p1:checkbox(T("b.bft"), cfg.bloody_footprints, function(v)
        cfg.bloody_footprints = v
        ctx.apply_all()
    end)
    p1:tooltip(T("b.bft.tip"))
    w.mspools = p1:slider(T("b.msp"), 32.0, 256.0, cfg.max_spawned_blood_pools, function(v)
        cfg.max_spawned_blood_pools = math.floor(v + 0.5)
        ctx.apply_all()
    end)
    p1:tooltip(T("b.msp.tip"))
    w.bclearp = p1:button(T("b.clrp"), function()
        if not (game.blood and game.blood.clear_spawned_blood) then
            ctx.refresh_status(ctx.mutator_missing_spec("clear_spawned_blood"))
            return
        end
        local ok, err = game.blood.clear_spawned_blood()
        ctx.refresh_status(ok and { key = "b.clrp_ok" } or { key = "b.clrp_err", vars = { err = tostring(err) } })
    end)
    p1:tooltip(T("b.clrp.tip"))
    w.ps = p1:slider(T("b.ps"), 0.25, 4.0, cfg.pool_scale, function(v)
        cfg.pool_scale = v
        ctx.apply_all()
    end)
    p1:tooltip(T("b.ps.tip"))
    w.pl = p1:slider(T("b.pl"), 0.1, 30.0, cfg.pool_lifetime, function(v)
        cfg.pool_lifetime = v
        ctx.apply_all()
    end)
    p1:tooltip(T("b.pl.tip"))
    w.ss = p1:slider(T("b.ss"), 0.25, 3.0, cfg.splatter_scale, function(v)
        cfg.splatter_scale = v
        ctx.apply_all()
    end)
    p1:tooltip(T("b.ss.tip"))
    w.sl = p1:slider(T("b.sl"), 0.1, 5.0, cfg.splatter_lifetime, function(v)
        cfg.splatter_lifetime = v
        ctx.apply_all()
    end)
    p1:tooltip(T("b.sl.tip"))
    w.bdrop = p1:slider(T("b.drp"), 0.25, 6.0, cfg.droplet_count, function(v)
        cfg.droplet_count = v
        ctx.apply_all()
    end)
    p1:tooltip(T("b.drp.tip"))
    w.bvel = p1:slider(T("b.vel"), 0.1, 5.0, cfg.spray_velocity, function(v)
        cfg.spray_velocity = v
        ctx.apply_all()
    end)
    p1:tooltip(T("b.vel.tip"))
    w.bgrav = p1:slider(T("b.grv"), -2.0, 4.0, cfg.blood_gravity, function(v)
        cfg.blood_gravity = v
        ctx.apply_all()
    end)
    p1:tooltip(T("b.grv.tip"))
    w.bsim = p1:slider(T("b.sim"), 0.2, 4.0, cfg.blood_sim_speed, function(v)
        cfg.blood_sim_speed = v
        ctx.apply_all()
    end)
    p1:tooltip(T("b.sim.tip"))
    w.bop = p1:slider(T("b.op"), 0.1, 3.0, cfg.blood_opacity, function(v)
        cfg.blood_opacity = v
        ctx.apply_all()
    end)
    p1:tooltip(T("b.op.tip"))
    w.ballsurf = p1:checkbox(T("b.asf"), cfg.decal_all_surfaces, function(v)
        cfg.decal_all_surfaces = v
        ctx.apply_all()
    end)
    p1:tooltip(T("b.asf.tip"))

    p1:section(T("s.b3"))
    w.wblife = p1:slider(T("b.wbl"), 0.5, 10.0, cfg.weapon_blood_lifetime_scale, function(v)
        cfg.weapon_blood_lifetime_scale = v
        ctx.apply_all()
    end)
    p1:tooltip(T("b.wbl.tip"))
    w.wbop = p1:slider(T("b.wbo"), 0.5, 3.0, cfg.weapon_blood_opacity_scale, function(v)
        cfg.weapon_blood_opacity_scale = v
        ctx.apply_all()
    end)
    p1:tooltip(T("b.wbo.tip"))

    local function sync_look_combo()
        if w.blook then
            p1:set_value(w.blook, match_blood_look(cfg, P.blood_look_presets))
        end
    end

    p1:section(T("s.b4"))
    w.blook = p1:combo(T("b.lk"), T.list(P.blood_look_keys), match_blood_look(cfg, P.blood_look_presets), function(idx)
        local pr = P.blood_look_presets[idx]
        if not pr then return end
        for k, val in pairs(pr) do
            cfg[k] = val
        end
        local ok = ctx.apply_all()
        ctx.sync_widgets()
        if ok then
            local lk_key = P.blood_look_keys[idx]
            ctx.refresh_status({ key = "b.lk_set", vars = { name = lk_key and { _key = lk_key } or "" } })
        end
    end)
    p1:tooltip(T("b.lk.tip"))
    w.bcrisp = p1:checkbox(T("b.crp"), cfg.crisp_blood_decals, function(v)
        cfg.crisp_blood_decals = v
        ctx.apply_all()
        sync_look_combo()
    end)
    p1:tooltip(T("b.crp.tip"))
    w.bwscale = p1:slider(T("b.bws"), 0.25, 3.0, cfg.body_blood_scale, function(v)
        cfg.body_blood_scale = v
        ctx.apply_all()
        sync_look_combo()
    end)
    p1:tooltip(T("b.bws.tip"))
    w.bstain = p1:slider(T("b.bst"), -1.0, 2.5, cfg.body_stain_opacity, function(v)
        local sv = snap(v, 0.2)
        cfg.body_stain_opacity = sv
        if sv ~= v and w.bstain then p1:set_value(w.bstain, sv) end
        ctx.apply_all()
        sync_look_combo()
    end)
    p1:tooltip(T("b.bst.tip"))
    w.bslope = p1:slider(T("b.bsl"), -1.0, 1.0, cfg.body_slope_sharpness, function(v)
        local sv = snap(v, 0.0)
        cfg.body_slope_sharpness = sv
        if sv ~= v and w.bslope then p1:set_value(w.bslope, sv) end
        ctx.apply_all()
        sync_look_combo()
    end)
    p1:tooltip(T("b.bsl.tip"))
    w.btintr = p1:slider(T("b.tr"), -1.0, 2.0, cfg.blood_tint_r, function(v)
        local sv = snap(v, 0.05)
        cfg.blood_tint_r = sv
        if sv ~= v and w.btintr then p1:set_value(w.btintr, sv) end
        ctx.apply_all()
        sync_look_combo()
    end)
    p1:tooltip(T("b.tr.tip"))
    w.btintg = p1:slider(T("b.tg"), -1.0, 2.0, cfg.blood_tint_g, function(v)
        local sv = snap(v, 0.05)
        cfg.blood_tint_g = sv
        if sv ~= v and w.btintg then p1:set_value(w.btintg, sv) end
        ctx.apply_all()
        sync_look_combo()
    end)
    p1:tooltip(T("b.tg.tip"))
    w.btintb = p1:slider(T("b.tb"), -1.0, 2.0, cfg.blood_tint_b, function(v)
        local sv = snap(v, 0.05)
        cfg.blood_tint_b = sv
        if sv ~= v and w.btintb then p1:set_value(w.btintb, sv) end
        ctx.apply_all()
        sync_look_combo()
    end)
    p1:tooltip(T("b.tb.tip"))
end

function M.sync(ctx)
    local p1 = ctx.panels.p1
    local cfg = ctx.cfg
    local P = ctx.P
    local w = ctx.w
    if not p1 then return end
    if w.master then p1:set_value(w.master, cfg.mod_enabled) end
    if w.dl then p1:set_value(w.dl, cfg.decal_lifetime) end
    if w.df then p1:set_value(w.df, cfg.decal_fade) end
    if w.mbd then p1:set_value(w.mbd, cfg.max_body_decals) end
    if w.mhb then p1:set_value(w.mhb, cfg.multi_hit_blood_count) end
    if w.pspat then p1:set_value(w.pspat, cfg.player_attacker_spatter) end
    if w.pspati then p1:set_value(w.pspati, cfg.player_spatter_intensity) end
    if w.pspatd then p1:set_value(w.pspatd, cfg.player_blood_duration_sec) end
    if w.po then p1:set_value(w.po, cfg.player_only) end
    if w.no then p1:set_value(w.no, cfg.npc_only) end
    if w.unlim then p1:set_value(w.unlim, cfg.unlimited_blood_pools) end
    if w.shpools then p1:set_value(w.shpools, cfg.spawn_hit_blood_pools) end
    if w.sbscale then p1:set_value(w.sbscale, cfg.spawned_blood_scale) end
    if w.cbleed then p1:set_value(w.cbleed, cfg.corpse_bleed_pools) end
    if w.aspray then p1:set_value(w.aspray, cfg.arterial_spray_bursts) end
    if w.bfoot then p1:set_value(w.bfoot, cfg.bloody_footprints) end
    if w.mspools then p1:set_value(w.mspools, cfg.max_spawned_blood_pools) end
    if w.ps then p1:set_value(w.ps, cfg.pool_scale) end
    if w.pl then p1:set_value(w.pl, cfg.pool_lifetime) end
    if w.ss then p1:set_value(w.ss, cfg.splatter_scale) end
    if w.sl then p1:set_value(w.sl, cfg.splatter_lifetime) end
    if w.bdrop then p1:set_value(w.bdrop, cfg.droplet_count) end
    if w.bvel then p1:set_value(w.bvel, cfg.spray_velocity) end
    if w.bgrav then p1:set_value(w.bgrav, cfg.blood_gravity) end
    if w.bsim then p1:set_value(w.bsim, cfg.blood_sim_speed) end
    if w.bop then p1:set_value(w.bop, cfg.blood_opacity) end
    if w.ballsurf then p1:set_value(w.ballsurf, cfg.decal_all_surfaces) end
    if w.wblife then p1:set_value(w.wblife, cfg.weapon_blood_lifetime_scale) end
    if w.wbop then p1:set_value(w.wbop, cfg.weapon_blood_opacity_scale) end
    if w.blook then p1:set_value(w.blook, match_blood_look(cfg, P.blood_look_presets)) end
    if w.bcrisp then p1:set_value(w.bcrisp, cfg.crisp_blood_decals) end
    if w.bwscale then p1:set_value(w.bwscale, cfg.body_blood_scale) end
    if w.bstain then p1:set_value(w.bstain, cfg.body_stain_opacity) end
    if w.bslope then p1:set_value(w.bslope, cfg.body_slope_sharpness) end
    if w.btintr then p1:set_value(w.btintr, cfg.blood_tint_r) end
    if w.btintg then p1:set_value(w.btintg, cfg.blood_tint_g) end
    if w.btintb then p1:set_value(w.btintb, cfg.blood_tint_b) end
end

return M
