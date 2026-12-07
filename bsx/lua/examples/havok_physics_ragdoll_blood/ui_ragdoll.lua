-- Tab 3: Ragdoll Motors & Collisions panel for havok_physics_ragdoll_blood.

local M = {}

function M.build(ctx)
    local cfg = ctx.cfg
    local P = ctx.P
    local w = ctx.w
    local snap = ctx.snap_optional

    local p3 = bsx.ui.panel("Ragdoll Motors & Collisions", {
        title = "Ragdoll Motors & Collisions",
        width = 480,
    })
    ctx.panels.p3 = p3

    w.s3 = p3:text("Ragdoll Motors & Collisions ready")

    p3:section("Ragdoll Presets")
    p3:button("Realistic Heavy", function()
        ctx.apply_preset(P.ragdoll_realistic_heavy, "Realistic Heavy ragdoll preset")
    end)
    p3:tooltip("Grounded, weighty limbs that collapse naturally and pile without balloon launches.")
    p3:same_line()
    p3:button("Cinematic Launch", function()
        ctx.apply_preset(P.ragdoll_cinematic_launch, "Cinematic Launch ragdoll preset")
    end)
    p3:tooltip("High-flying dramatic ragdoll launches with loose limp limbs and localized whip.")
    p3:same_line()
    p3:button("Native Ragdolls", function()
        ctx.reset_ragdoll_to_vanilla_cfg()
        ctx.apply_all()
        ctx.sync_widgets()
        ctx.refresh_status("Native ragdoll tuning restored")
    end)
    p3:tooltip("Resets ragdoll, motor, collision, and realism settings back to vanilla behavior.")

    p3:section("Joints, Gravity & Momentum")
    w.freefall = p3:checkbox("Instant Free-Fall Deaths", cfg.instant_free_fall, function(v)
        cfg.instant_free_fall = v
        ctx.apply_all()
    end)
    p3:tooltip("Skips baked death pose so Havok ragdoll takes over immediately.\nVanilla: OFF")
    p3:same_line()
    w.nf = p3:checkbox("Never-Freeze Ragdolls", cfg.never_freeze, function(v)
        cfg.never_freeze = v
        ctx.apply_all()
    end)
    p3:tooltip("Prevents corpses from freezing in mid-air or half-fallen poses.\nVanilla: OFF")
    w.unc = p3:checkbox("Unclamp Max Speed", cfg.unclamp_speed, function(v)
        cfg.unclamp_speed = v
        ctx.apply_all()
    end)
    p3:tooltip("Removes speed stabilizer caps so big explosions launch bodies fast.\nVanilla: OFF")

    w.rgrav = p3:slider("Ragdoll Gravity Factor", -2.0, 4.0, cfg.ragdoll_gravity, function(v)
        cfg.ragdoll_gravity = v
        ctx.apply_all()
    end)
    p3:tooltip("Gravity per-body on active ragdolls.\nLower/Negative: float upward.\nHigher: drop heavily fast. Vanilla: 1.0")
    w.rlindamp = p3:slider("Linear Damping (-1=Vanilla)", -1.0, 4.0, cfg.ragdoll_lin_damp, function(v)
        local sv = snap(v, 0.0)
        cfg.ragdoll_lin_damp = sv
        if sv ~= v and w.rlindamp then p3:set_value(w.rlindamp, sv) end
        ctx.apply_all()
    end)
    p3:tooltip("Air drag slowing linear flying speed (-1 = Vanilla).\nLower (0): glides endlessly.\nHigher: thick air brake.")
    w.rangdamp = p3:slider("Angular Damping (-1=Vanilla)", -1.0, 4.0, cfg.ragdoll_ang_damp, function(v)
        local sv = snap(v, 0.0)
        cfg.ragdoll_ang_damp = sv
        if sv ~= v and w.rangdamp then p3:set_value(w.rangdamp, sv) end
        ctx.apply_all()
    end)
    p3:tooltip("Air drag slowing joint spin/tumbling (-1 = Vanilla).\nLower (0): limbs whip freely.\nHigher: resists spin.")
    w.dlaunch = p3:slider("Death Hit Launch Scale", 0.0, 5.0, cfg.death_launch, function(v)
        cfg.death_launch = v
        ctx.apply_all()
    end)
    p3:tooltip("Velocity boost from lethal weapon hit.\nLower (0): collapse on the spot.\nHigher: dramatic knockback. Vanilla: 1.0")
    w.rimp = p3:slider("Impulse Scale", 0.0, 5.0, cfg.ragdoll_impulse, function(v)
        cfg.ragdoll_impulse = v
        ctx.apply_all()
    end)
    p3:tooltip("Global multiplier on ragdoll impulse strength.\nLower: soft topple.\nHigher: huge ragdoll throw. Vanilla: 1.0")
    w.rhoriz = p3:slider("Horizontal Knockback", 0.0, 5.0, cfg.ragdoll_horizontal, function(v)
        cfg.ragdoll_horizontal = v
        ctx.apply_all()
    end)
    p3:tooltip("Sideways push multiplier when entering ragdoll.\nLower: drops straight down.\nHigher: slides far. Vanilla: 1.0")
    w.rlift = p3:slider("Upward Lift (m/s)", -5.0, 10.0, cfg.ragdoll_lift, function(v)
        cfg.ragdoll_lift = v
        ctx.apply_all()
    end)
    p3:tooltip("Vertical pop added when ragdoll triggers.\nLower/Negative: slams into floor.\nHigher: pops upward. Vanilla: 0.0")
    w.rvel = p3:slider("Ragdoll Momentum", 0.0, 4.0, cfg.ragdoll_velocity, function(v)
        cfg.ragdoll_velocity = v
        ctx.apply_all()
    end)
    p3:tooltip("How much animation velocity carries into ragdoll.\nLower (0): dead drop.\nHigher: exaggerates motion. Vanilla: 1.0")
    w.rtrans = p3:slider("Limp Blend Time Scale", 0.1, 4.0, cfg.ragdoll_transition, function(v)
        cfg.ragdoll_transition = v
        ctx.apply_all()
    end)
    p3:tooltip("Blend speed from animation into physics (bypassed while Instant Free-Fall is ON).\nLower: faster. Vanilla: 1.0")
    w.clife = p3:slider("Corpse Persistence (s)", 10.0, 600.0, cfg.corpse_lifetime, function(v)
        cfg.corpse_lifetime = v
        ctx.apply_all()
    end)
    p3:tooltip("Minimum seconds before dead bodies despawn.\nLower: clears quickly.\nHigher: battlefields stay piled. Vanilla: 10s")
    w.cmax = p3:slider("Max Dead Bodies", 10.0, 200.0, cfg.max_dead_bodies, function(v)
        cfg.max_dead_bodies = math.floor(v + 0.5)
        ctx.apply_all()
    end)
    p3:tooltip("Maximum corpses allowed in world before culling old ones.\nLower: saves FPS.\nHigher: more corpses. Vanilla: 30")

    p3:section("Active Muscle Motors")
    w.stiff = p3:slider("Motor Stiffness", 0.0, 1.0, cfg.motor_stiffness, function(v)
        cfg.motor_stiffness = v
        ctx.apply_all()
    end)
    p3:tooltip("Overall active-ragdoll drive strength.\nLower (0): completely limp.\nHigher (1): strong pose drive. Vanilla: 1.0")
    w.mtau = p3:slider("Motor Tau Scale", 0.0, 5.0, cfg.motor_tau_scale, function(v)
        cfg.motor_tau_scale = v
        ctx.apply_all()
    end)
    p3:tooltip("Joint spring stiffness (TauUpper/Lower).\nLower (0): floppy wobble.\nHigher (2+): snappy muscle bounce. Vanilla: 1.0")
    w.mdamp = p3:slider("Motor Damping Scale", 0.0, 5.0, cfg.motor_damping_scale, function(v)
        cfg.motor_damping_scale = v
        ctx.apply_all()
    end)
    p3:tooltip("Joint oscillation damping.\nLower (0): springy elastic recoil.\nHigher (2+): heavy damped resistance. Vanilla: 1.0")
    w.mforce = p3:slider("Motor Max Force Scale", 0.0, 5.0, cfg.motor_max_force_scale, function(v)
        cfg.motor_max_force_scale = v
        ctx.apply_all()
    end)
    p3:tooltip("Peak joint torque cap.\nLower (0): easily overpowered.\nHigher (2+): fights impacts strongly. Vanilla: 1.0")
    w.hgain = p3:slider("Hierarchy Gain Scale", 0.0, 5.0, cfg.hierarchy_gain_scale, function(v)
        cfg.hierarchy_gain_scale = v
        ctx.apply_all()
    end)
    p3:tooltip("Pose-tracking pull in hierarchical active ragdolls.\nLower (0): loose flop.\nHigher (2+): snaps to anim. Vanilla: 1.0")

    p3:section("Hit Impulse Mode & Bone Whip")
    w.impmode = p3:combo("Hit Impulse Mode", P.impulse_mode_labels, cfg.impulse_mode + 1, function(idx)
        cfg.impulse_mode = idx - 1
        ctx.apply_all()
    end)
    p3:tooltip("Directional = uniform vanilla push.\nLimb-Whip = localized bone torque.\nSpin-Less = linear push without spin.")
    w.dirfall = p3:slider("Directional Falloff (-1=Vanilla)", -1.0, 1.0, cfg.directional_falloff, function(v)
        local sv = snap(v, 0.0)
        cfg.directional_falloff = sv
        if sv ~= v and w.dirfall then p3:set_value(w.dirfall, sv) end
        ctx.apply_all()
    end)
    p3:tooltip("Root-to-limb decay on directional hits (-1 = Vanilla).\nLower: pelvis leads.\nHigher (1): equal push on all bones.")
    w.ptfall = p3:slider("Point Falloff (-1=Vanilla)", -1.0, 1.0, cfg.point_falloff, function(v)
        local sv = snap(v, 0.0)
        cfg.point_falloff = sv
        if sv ~= v and w.ptfall then p3:set_value(w.ptfall, sv) end
        ctx.apply_all()
    end)
    p3:tooltip("Bone-tree hop decay on localized hits (-1 = Vanilla).\nLower (0.2): tight limb whip.\nHigher (1): whole body moves.")
    p3:button("Head/Limb Whip Test", function()
        ctx.test_head_limb_whip()
    end)
    p3:tooltip("Ragdolls the nearest NPC (or uses the last ragdolled NPC) and applies a localized whip impulse to its head.")

    p3:section("Collisions & Human Bowling")
    w.cpile = p3:checkbox("Corpse Piling", cfg.corpse_piling, function(v)
        cfg.corpse_piling = v
        ctx.apply_all()
    end)
    p3:tooltip("Enables dead-ragdoll on dead-ragdoll Havok collisions so corpses stack into realistic piles.\nVanilla: OFF")
    p3:same_line()
    w.dhrag = p3:checkbox("Debris Hits Ragdolls", cfg.debris_hits_ragdolls, function(v)
        cfg.debris_hits_ragdolls = v
        ctx.apply_all()
    end)
    p3:tooltip("Allows flying shattered debris chunks to collide with and knock around ragdolls and corpses.\nVanilla: OFF")
    w.dhnpc = p3:checkbox("Debris Hits NPCs", cfg.debris_hits_npcs, function(v)
        cfg.debris_hits_npcs = v
        ctx.apply_all()
    end)
    p3:tooltip("Allows dynamic debris chunks to collide solidly with living NPC character controllers.\nVanilla: OFF")
    p3:same_line()
    w.chnpc = p3:checkbox("Corpses Hit NPCs", cfg.corpses_hit_npcs, function(v)
        cfg.corpses_hit_npcs = v
        ctx.apply_all()
    end)
    p3:tooltip("Allows launched dead ragdoll bodies to collide with living NPCs.\nVanilla: OFF")
    w.bowl = p3:slider("Bowling Trip Speed (m/s, 0=Off)", 0.0, 30.0, cfg.bowling_trip_threshold, function(v)
        cfg.bowling_trip_threshold = v
        ctx.apply_all()
    end)
    p3:tooltip("Speed needed for flying debris or corpses to trip living NPCs.\nLower (3-6): frequent bowling.\n0 = OFF. Vanilla: 0")

    p3:section("Direct Ragdoll Test Triggers")
    p3:button("Ragdoll Player", function()
        if not (game.physics and game.physics.trigger_ragdoll) then
            ctx.refresh_status(ctx.mutator_missing_msg("trigger_ragdoll"))
            return
        end
        local ok, err = game.physics.trigger_ragdoll("dynamic")
        if bsx.log then bsx.log("havok_physics_ragdoll_blood: Ragdoll Player -> " .. (ok and "ok" or tostring(err))) end
        ctx.refresh_status(ok and "Player ragdoll triggered" or ("Ragdoll error: " .. tostring(err)))
    end)
    p3:tooltip("Puts Kliff immediately into dynamic ragdoll.")
    p3:same_line()
    p3:button("Stand Up Player", function()
        if not (game.physics and game.physics.trigger_ragdoll) then
            ctx.refresh_status(ctx.mutator_missing_msg("trigger_ragdoll"))
            return
        end
        local ok, err = game.physics.trigger_ragdoll("off")
        if bsx.log then bsx.log("havok_physics_ragdoll_blood: Stand Up Player -> " .. (ok and "ok" or tostring(err))) end
        ctx.refresh_status(ok and "Player stood up" or ("Stand up error: " .. tostring(err)))
    end)
    p3:tooltip("Restores Kliff from manual ragdoll state back to animation control.")

    p3:button("Ragdoll Nearest NPC", function()
        ctx.trigger_nearest_npc_ragdoll("dynamic", nil, "Ragdolled")
    end)
    p3:tooltip("Forces the closest NPC within 25m into dynamic ragdoll.")
    p3:same_line()
    p3:button("Stand Up Nearest NPC", function()
        ctx.stand_up_nearest_npc()
    end)
    p3:tooltip("Recovers the nearest manually ragdolled NPC back to animation control.")

    p3:button("Launch Player Up", function()
        if not (game.physics and game.physics.trigger_ragdoll and game.physics.apply_ragdoll_impulse) then
            ctx.refresh_status(ctx.mutator_missing_msg("apply_ragdoll_impulse"))
            return
        end
        local rag_ok, rag_err = game.physics.trigger_ragdoll("dynamic")
        local ok, err = game.physics.apply_ragdoll_impulse(0.0, 28.0, 0.0)
        if bsx.log then
            bsx.log(string.format("havok_physics_ragdoll_blood: Launch Player Up -> rag=%s imp=%s",
                rag_ok and "ok" or tostring(rag_err), ok and "ok" or tostring(err)))
        end
        ctx.refresh_status(ok and "Launched player up" or ("Impulse err: " .. tostring(err)))
    end)
    p3:tooltip("Ragdolls Kliff and applies a strong upward physics impulse.")
    p3:same_line()
    p3:button("Blast Nearby NPCs", function()
        ctx.blast_nearby_npcs()
    end)
    p3:tooltip("Throws every nearby actor outward from Kliff with radial ragdoll force.")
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
    if w.rlift then p3:set_value(w.rlift, cfg.ragdoll_lift) end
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
