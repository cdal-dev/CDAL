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
    local w = ctx.w
    local snap = ctx.snap_optional

    local p1 = bsx.ui.panel("Blood & Gore", {
        title = "Blood & Gore",
        width = 480,
        toggle_key = "ctrl+alt+shift+f3",
    })
    ctx.panels.p1 = p1

    w.s1 = p1:text("Havok Physics, Ragdoll & Blood Control ready (Ctrl+Alt+Shift+F3)")

    w.master = p1:checkbox("Enable Havok Physics, Ragdoll & Blood Control", cfg.mod_enabled, function(v)
        cfg.mod_enabled = v
        if not v then ctx.stop_vortex() end
        ctx.apply_all()
        ctx.sync_widgets()
    end)
    p1:tooltip("Master switch.\nOFF: stops vortex and reverts blood, physics, ragdolls, and pacify to vanilla.\nON: reapplies sliders.")

    p1:section("Body Blood & Wounds")
    w.dl = p1:slider("Body Decal Lifetime", 0.1, 20.0, cfg.decal_lifetime, function(v)
        cfg.decal_lifetime = v
        ctx.apply_all()
    end)
    p1:tooltip("How long blood wounds stay on skin and armor.\nLower: vanishes faster.\nHigher: stays longer. Vanilla: 1.0")
    w.df = p1:slider("Body Fade Speed", 0.1, 5.0, cfg.decal_fade, function(v)
        cfg.decal_fade = v
        ctx.apply_all()
    end)
    p1:tooltip("Fade-out speed for body wounds.\nLower: slower smooth fade.\nHigher: disappears abruptly. Vanilla: 1.0")
    w.mbd = p1:slider("Max Body Decals", 6.0, 32.0, cfg.max_body_decals, function(v)
        cfg.max_body_decals = math.floor(v + 0.5)
        ctx.apply_all()
    end)
    p1:tooltip("Maximum blood decals kept per character (24 GPU slots).\nLower: cleans early.\nHigher: full soak. Vanilla: 6")
    w.mhb = p1:slider("Wounds Per Hit", 1.0, 5.0, cfg.multi_hit_blood_count, function(v)
        cfg.multi_hit_blood_count = math.floor(v + 0.5)
        ctx.apply_all()
    end)
    p1:tooltip("Body wounds applied per melee hit (primary + secondary bones).\nLower: 1 cut.\nHigher: 5 wounds. Vanilla: 3")
    w.pspat = p1:checkbox("Player Attacker Spatter", cfg.player_attacker_spatter, function(v)
        cfg.player_attacker_spatter = v
        ctx.apply_all()
    end)
    p1:tooltip("Spatter dark enemy blood onto Kliff's front armor and sleeves during close melee combat.\nVanilla: OFF")
    w.pspati = p1:slider("Player Spatter Intensity", 0.2, 3.0, cfg.player_spatter_intensity, function(v)
        cfg.player_spatter_intensity = v
        ctx.apply_all()
    end)
    p1:tooltip("Size and density of close-range blood spatter on Kliff.\nLower: light mist.\nHigher: heavy drench. Vanilla: 1.0")
    w.pspatd = p1:slider("Player Blood Duration (s)", 15.0, 300.0, cfg.player_blood_duration_sec, function(v)
        cfg.player_blood_duration_sec = v
        ctx.apply_all()
    end)
    p1:tooltip("Seconds before spattered blood fades off Kliff.\nLower: fades fast.\nHigher: lingers across fights. Vanilla: 90")
    w.bcleanp = p1:button("Clean Player Blood", function()
        if not (game.blood and game.blood.clean_player_blood) then
            ctx.refresh_status(ctx.mutator_missing_msg("clean_player_blood"))
            return
        end
        local ok, err = game.blood.clean_player_blood()
        ctx.refresh_status(ok and "Cleaned player blood" or ("Clean err: " .. tostring(err)))
    end)
    p1:tooltip("Immediately wash off spattered blood decals from Kliff.")
    w.po = p1:checkbox("Player-Only Body Blood", cfg.player_only, function(v)
        cfg.player_only = v
        if v then cfg.npc_only = false end
        ctx.apply_all()
        ctx.sync_widgets()
    end)
    p1:tooltip("Only apply scaled body blood decals to Kliff (NPCs stay vanilla).\nVanilla: OFF")
    p1:same_line()
    w.no = p1:checkbox("NPC-Only Body Blood", cfg.npc_only, function(v)
        cfg.npc_only = v
        if v then cfg.player_only = false end
        ctx.apply_all()
        ctx.sync_widgets()
    end)
    p1:tooltip("Only apply scaled body blood decals to NPCs/enemies (Kliff stays vanilla).\nVanilla: OFF")

    p1:section("Ground Pools, Wall Splatters & Corpse Bleeding")
    w.unlim = p1:checkbox("Unlimited Blood Pools", cfg.unlimited_blood_pools, function(v)
        cfg.unlimited_blood_pools = v
        ctx.apply_all()
    end)
    p1:tooltip("Bypass vanilla 5-pool eviction cap so combat blood accumulates across fights.\nVanilla: OFF")
    w.shpools = p1:checkbox("Spawn Blood on Hits & Kills", cfg.spawn_hit_blood_pools, function(v)
        cfg.spawn_hit_blood_pools = v
        ctx.apply_all()
    end)
    p1:tooltip("Spawn raycast-snapped floor pools and directional wall splatters on hits and kills.\nVanilla: OFF")
    w.sbscale = p1:slider("Spawned Blood Size", 0.15, 2.5, cfg.spawned_blood_scale, function(v)
        cfg.spawned_blood_scale = v
        ctx.apply_all()
    end)
    p1:tooltip("Size for spawned hit splatters, wall splashes, and corpse pools.\nLower: fine spots.\nHigher: large pools. Default: 0.75")
    w.cbleed = p1:checkbox("Corpse Bleed-Out Pools", cfg.corpse_bleed_pools, function(v)
        cfg.corpse_bleed_pools = v
        ctx.apply_all()
    end)
    p1:tooltip("Spawn a floor blood pool under each settled dead enemy.\nWorks with instant death ragdolls. Vanilla: OFF")
    w.aspray = p1:checkbox("Arterial Spray Bursts", cfg.arterial_spray_bursts, function(v)
        cfg.arterial_spray_bursts = v
        ctx.apply_all()
    end)
    p1:tooltip("Add clean smoke-free arterial spray bursts on heavy melee hits and kills.\nVanilla: OFF")
    w.bfoot = p1:checkbox("Bloody Footprints", cfg.bloody_footprints, function(v)
        cfg.bloody_footprints = v
        ctx.apply_all()
    end)
    p1:tooltip("Leave alternating bloody bootprints after Kliff steps through a fresh blood pool.\nVanilla: OFF")
    w.mspools = p1:slider("Max Spawned Pools", 32.0, 256.0, cfg.max_spawned_blood_pools, function(v)
        cfg.max_spawned_blood_pools = math.floor(v + 0.5)
        ctx.apply_all()
    end)
    p1:tooltip("Ring-buffer cap for spawned floor pools, wall splatters, and footprints.\nOldest fade cleanly first. Vanilla: 128")
    w.bclearp = p1:button("Clear Spawned Blood", function()
        if not (game.blood and game.blood.clear_spawned_blood) then
            ctx.refresh_status(ctx.mutator_missing_msg("clear_spawned_blood"))
            return
        end
        local ok, err = game.blood.clear_spawned_blood()
        ctx.refresh_status(ok and "Cleared spawned blood pools" or ("Clear err: " .. tostring(err)))
    end)
    p1:tooltip("Immediately remove all mod-spawned blood pools, splatters, and footprints.")
    w.ps = p1:slider("Ground Pool Size", 0.25, 4.0, cfg.pool_scale, function(v)
        cfg.pool_scale = v
        ctx.apply_all()
    end)
    p1:tooltip("Width of floor, hit, and corpse blood pools.\nLower: compact drops.\nHigher: large puddles. Vanilla: 1.0")
    w.pl = p1:slider("Ground Pool Lifetime", 0.1, 30.0, cfg.pool_lifetime, function(v)
        cfg.pool_lifetime = v
        ctx.apply_all()
    end)
    p1:tooltip("How long ground blood pools last before fading.\nLower: clears fast.\nHigher: stains remain. Vanilla: 1.0")
    w.ss = p1:slider("Splatter Size", 0.25, 3.0, cfg.splatter_scale, function(v)
        cfg.splatter_scale = v
        ctx.apply_all()
    end)
    p1:tooltip("Size of wall splatters, directional streaks, and sprays.\nLower: crisp fine spots.\nHigher: large splatters. Vanilla: 1.0")
    w.sl = p1:slider("Splatter Lifetime", 0.1, 5.0, cfg.splatter_lifetime, function(v)
        cfg.splatter_lifetime = v
        ctx.apply_all()
    end)
    p1:tooltip("How long air/surface splatter emitters remain active.\nLower: brisk burst.\nHigher: lingering mist. Vanilla: 1.0")
    w.bdrop = p1:slider("Droplet Count Scale", 0.25, 6.0, cfg.droplet_count, function(v)
        cfg.droplet_count = v
        ctx.apply_all()
    end)
    p1:tooltip("Multiplier on blood droplet particle counts.\nLower: sparse drops.\nHigher: dense gore shower. Vanilla: 1.0")
    w.bvel = p1:slider("Spray Velocity Scale", 0.1, 5.0, cfg.spray_velocity, function(v)
        cfg.spray_velocity = v
        ctx.apply_all()
    end)
    p1:tooltip("Initial speed of blood droplets flying off hits.\nLower: tight close drips.\nHigher: fast far arcs. Vanilla: 1.0")
    w.bgrav = p1:slider("Blood Gravity Scale", -2.0, 4.0, cfg.blood_gravity, function(v)
        cfg.blood_gravity = v
        ctx.apply_all()
    end)
    p1:tooltip("Gravity pulling blood droplets in flight.\nLower/Negative: float or rise.\nHigher: slams down fast. Vanilla: 1.0")
    w.bsim = p1:slider("Blood Sim Speed", 0.2, 4.0, cfg.blood_sim_speed, function(v)
        cfg.blood_sim_speed = v
        ctx.apply_all()
    end)
    p1:tooltip("Playback speed of blood spray simulation.\nLower: slow-motion droplets.\nHigher: snappy burst. Vanilla: 1.0")
    w.bop = p1:slider("Blood Opacity Scale", 0.1, 3.0, cfg.blood_opacity, function(v)
        cfg.blood_opacity = v
        ctx.apply_all()
    end)
    p1:tooltip("Opacity/thickness of blood particles and pools.\nLower: faint mist.\nHigher: dark thick crimson. Vanilla: 1.0")
    w.ballsurf = p1:checkbox("Decals On All Surfaces", cfg.decal_all_surfaces, function(v)
        cfg.decal_all_surfaces = v
        ctx.apply_all()
    end)
    p1:tooltip("Allow ground blood decals on walls, props, and steep surfaces.\nVanilla: OFF")

    p1:section("Weapon Blood & Dripping")
    w.wblife = p1:slider("Weapon Blood Duration", 0.5, 10.0, cfg.weapon_blood_lifetime_scale, function(v)
        cfg.weapon_blood_lifetime_scale = v
        ctx.apply_all()
    end)
    p1:tooltip("How long blood coats blades and drips after melee hits.\nLower: cleans quickly.\nHigher: stays bloody. Vanilla: 1.0")
    w.wbop = p1:slider("Weapon Blood Opacity", 0.5, 3.0, cfg.weapon_blood_opacity_scale, function(v)
        cfg.weapon_blood_opacity_scale = v
        ctx.apply_all()
    end)
    p1:tooltip("Opacity of blood decals and drips on weapons.\nLower: subtle streak.\nHigher: heavy blood coat. Vanilla: 1.0")

    local function sync_look_combo()
        if w.blook then
            p1:set_value(w.blook, match_blood_look(cfg, P.blood_look_presets))
        end
    end

    p1:section("Blood Visuals & Crispness (Runtime, No Archive Patch)")
    w.blook = p1:combo("Blood Look Preset", P.blood_look_labels, match_blood_look(cfg, P.blood_look_presets), function(idx)
        local pr = P.blood_look_presets[idx]
        if not pr then return end
        for k, val in pairs(pr) do
            cfg[k] = val
        end
        ctx.apply_all()
        ctx.sync_widgets()
        if cfg.mod_enabled then
            ctx.refresh_status("Blood look: " .. tostring(P.blood_look_labels[idx]))
        end
    end)
    p1:tooltip("Apply a curated runtime blood color, contrast, and sharpness look.\nSelect Custom / Vanilla to reset visuals.")
    w.bcrisp = p1:checkbox("Crisp Blood Decals (No Coarse VRS)", cfg.crisp_blood_decals, function(v)
        cfg.crisp_blood_decals = v
        ctx.apply_all()
        sync_look_combo()
    end)
    p1:tooltip("Disable coarse VRS shading on ground blood decals so native 1K/2K PBR normal and specular maps stay sharp.\nVanilla: OFF")
    w.bwscale = p1:slider("Body Wound Scale", 0.25, 3.0, cfg.body_blood_scale, function(v)
        cfg.body_blood_scale = v
        ctx.apply_all()
        sync_look_combo()
    end)
    p1:tooltip("Size multiplier for skeletal blood wounds on characters.\nLower: small cuts.\nHigher: huge soaking wounds. Vanilla: 1.0")
    w.bstain = p1:slider("Body Stain Contrast (-1=Van)", -1.0, 2.5, cfg.body_stain_opacity, function(v)
        local sv = snap(v, 0.2)
        cfg.body_stain_opacity = sv
        if sv ~= v and w.bstain then p1:set_value(w.bstain, sv) end
        ctx.apply_all()
        sync_look_combo()
    end)
    p1:tooltip("Opacity contrast multiplier for body blood stains (-1 = Vanilla).\nLower: faint tint.\nHigher (1.5+): deep bold stains.")
    w.bslope = p1:slider("Body Edge Sharpness (-1=Van)", -1.0, 1.0, cfg.body_slope_sharpness, function(v)
        local sv = snap(v, 0.0)
        cfg.body_slope_sharpness = sv
        if sv ~= v and w.bslope then p1:set_value(w.bslope, sv) end
        ctx.apply_all()
        sync_look_combo()
    end)
    p1:tooltip("Slope sharpness on curved armor and limbs (-1 = Vanilla).\nLower: soft falloff.\nHigher (0.7+): crisp decal borders.")
    w.btintr = p1:slider("Blood Color Tint R (-1=Van)", -1.0, 2.0, cfg.blood_tint_r, function(v)
        local sv = snap(v, 0.05)
        cfg.blood_tint_r = sv
        if sv ~= v and w.btintr then p1:set_value(w.btintr, sv) end
        ctx.apply_all()
        sync_look_combo()
    end)
    p1:tooltip("Multiplies native blood red (-1/1.0 = Vanilla).\n< 1.0 darkens red; > 1.0 boosts brighter arterial red.")
    w.btintg = p1:slider("Blood Color Tint G (-1=Van)", -1.0, 2.0, cfg.blood_tint_g, function(v)
        local sv = snap(v, 0.05)
        cfg.blood_tint_g = sv
        if sv ~= v and w.btintg then p1:set_value(w.btintg, sv) end
        ctx.apply_all()
        sync_look_combo()
    end)
    p1:tooltip("Multiplies native blood green (-1/1.0 = Vanilla).\n< 1.0 deepens pure crimson; > 1.0 shifts warmer.")
    w.btintb = p1:slider("Blood Color Tint B (-1=Van)", -1.0, 2.0, cfg.blood_tint_b, function(v)
        local sv = snap(v, 0.05)
        cfg.blood_tint_b = sv
        if sv ~= v and w.btintb then p1:set_value(w.btintb, sv) end
        ctx.apply_all()
        sync_look_combo()
    end)
    p1:tooltip("Multiplies native blood blue (-1/1.0 = Vanilla).\n< 1.0 deepens rich red; > 1.0 shifts brighter magenta/violet.")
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
