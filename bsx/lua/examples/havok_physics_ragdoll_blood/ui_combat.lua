-- Tab 4: Combat, Deaths & Anim Control panel for havok_physics_ragdoll_blood.

local M = {}

function M.build(ctx)
    local cfg = ctx.cfg
    local P = ctx.P
    local w = ctx.w

    local p4 = bsx.ui.panel("Combat, Deaths & Anim Control", {
        title = "Combat, Deaths & Anim Control",
        width = 480,
    })
    ctx.panels.p4 = p4

    w.s4 = p4:text("Combat, Deaths & Anim Control ready")

    p4:section("Stage 1: Realistic Deaths & Finishers")
    w.f0death = p4:checkbox("Frame-0 Death Ragdolls", cfg.frame0_death_ragdoll, function(v)
        cfg.frame0_death_ragdoll = v
        ctx.apply_all()
    end)
    p4:tooltip("Skips canned stagger death animations: lethal hits drop into ragdoll on frame 0.\nVanilla: OFF")
    w.no_kill_anims = p4:checkbox("Remove Kill Animations (Pure Physics)", cfg.no_kill_animations, function(v)
        cfg.no_kill_animations = v
        ctx.apply_all()
    end)
    p4:tooltip("Locks dead NPCs into pure Havok dynamic ragdoll and strips canned death spin/knockback anims.\nVanilla: OFF")
    w.bypass_fatal = p4:checkbox("Bypass Downed Fatal Bleed-Out", cfg.bypass_fatal_bleedout, function(v)
        cfg.bypass_fatal_bleedout = v
        ctx.apply_all()
    end)
    p4:tooltip("Stops enemies kneeling into Fatal finisher bleed-out on low HP; drops cleanly instead.\nVanilla: OFF")

    w.slowmo = p4:combo("Suppress Hitstop Slow-Mo", P.fx_suppress_labels, cfg.suppress_kill_slowmo + 1, function(idx)
        cfg.suppress_kill_slowmo = idx - 1
        ctx.apply_all()
    end)
    p4:tooltip("Suppresses scripted slow-motion freeze on final blows.\nOff = Vanilla. Kills Only = deaths. All = every hit.")
    w.camcut = p4:combo("Suppress Camera Cuts", P.fx_suppress_labels, cfg.suppress_finisher_camera + 1, function(idx)
        cfg.suppress_finisher_camera = idx - 1
        ctx.apply_all()
    end)
    p4:tooltip("Suppresses scripted finisher/kill camera zooms.\nOff=Vanilla. Kills=deaths. All=every hit + combat camera locks.")
    w.rhr = p4:combo("Reduce Hit Reactions", P.hit_react_labels, cfg.reduce_hit_reactions + 1, function(idx)
        cfg.reduce_hit_reactions = idx - 1
        ctx.apply_all()
    end)
    p4:tooltip("1: less pushback. 2: strip hit anims. 3: full server + anim strip so Havok physics leads every hit.")
    w.hrdur = p4:slider("Hit Reaction Duration Scale", 0.0, 1.0, cfg.hit_reaction_duration_scale, function(v)
        cfg.hit_reaction_duration_scale = v
        ctx.apply_all()
    end)
    p4:tooltip("Scales NPC hit-stun reaction duration.\nLower (0): instant recovery.\nHigher (1): full vanilla stagger.")
    w.hpush = p4:slider("Hit Pushback Scale", 0.0, 2.0, cfg.hit_pushback_scale, function(v)
        cfg.hit_pushback_scale = v
        ctx.apply_all()
    end)
    p4:tooltip("Scales scripted hit pushback slides.\nLower (0): zero canned slide.\nHigher (2): exaggerated knockback. Vanilla: 1.0")
    w.dfin = p4:combo("Disable Finisher Grabs", P.finisher_grab_labels, cfg.disable_finisher_grabs + 1, function(idx)
        cfg.disable_finisher_grabs = idx - 1
        ctx.apply_all()
    end)
    p4:tooltip("Blocks forced grab-execution locks.\n1: Fatal/Groggy only.\n2: also blocks low-HP and stealth assassinations.")
    w.finhp = p4:slider("Finisher HP Threshold", 0.0, 0.5, cfg.finisher_hp_threshold, function(v)
        cfg.finisher_hp_threshold = v
        ctx.apply_all()
    end)
    p4:tooltip("HP ratio below which Mode 2 blocks grab finishers.\nLower (0.1): critical HP only.\nHigher (0.5): half HP. Def: 0.25")

    p4:section("Attack Feel & Hitstop")
    w.phstop = p4:slider("Player Hitstop Scale", 0.0, 2.0, cfg.player_hitstop_scale, function(v)
        cfg.player_hitstop_scale = v
        ctx.apply_all()
    end)
    p4:tooltip("Kliff's weapon impact freeze duration.\nLower (0): zero hitstop.\nHigher (2): crunchy heavy freeze. Vanilla: 1.0")
    w.nhstop = p4:slider("NPC Hitstop Scale", 0.0, 2.0, cfg.npc_hitstop_scale, function(v)
        cfg.npc_hitstop_scale = v
        ctx.apply_all()
    end)
    p4:tooltip("Target enemy impact freeze duration.\nLower (0): instant physical recoil.\nHigher (2): longer freeze. Vanilla: 1.0")
    w.patkspd = p4:slider("Player Attack Anim Speed", 0.5, 3.0, cfg.player_attack_anim_speed, function(v)
        cfg.player_attack_anim_speed = v
        ctx.apply_all()
    end)
    p4:tooltip("Playback speed of Kliff's active attack swings.\nLower: heavy slow swings.\nHigher: fast snappy strikes. Vanilla: 1.0")
    w.precspd = p4:slider("Player Recovery Speed", 1.0, 3.0, cfg.player_recovery_speed, function(v)
        cfg.player_recovery_speed = v
        ctx.apply_all()
    end)
    p4:tooltip("Speed of Kliff's post-swing recovery frames.\nLower (1.0): vanilla.\nHigher: snappier recovery between combos.")
    w.nreactspd = p4:slider("NPC Hit Reaction Speed", 1.0, 4.0, cfg.npc_hit_reaction_speed, function(v)
        cfg.npc_hit_reaction_speed = v
        ctx.apply_all()
    end)
    p4:tooltip("Speed of NPC hit-stagger animations.\nLower (1.0): vanilla.\nHigher (3+): brisk flinch recovery.")
    w.acancel = p4:slider("Attack Cancel Window Scale", 0.0, 1.0, cfg.attack_cancel_window_scale, function(v)
        cfg.attack_cancel_window_scale = v
        ctx.apply_all()
    end)
    p4:tooltip("How early Kliff can cancel swings into dodge/block.\nLower (0): earliest cancel.\nHigher (1): vanilla timing.")
    w.camlock = p4:checkbox("Suppress Combat Camera Lock", cfg.suppress_combat_camera_lock, function(v)
        cfg.suppress_combat_camera_lock = v
        ctx.apply_all()
    end)
    p4:tooltip("Stops combat skills from yanking or locking camera yaw/pitch (cutscenes stay untouched).\nVanilla: OFF")
    p4:same_line()
    w.atkrot = p4:checkbox("Suppress Forced Attack Rotation", cfg.suppress_forced_attack_rotation, function(v)
        cfg.suppress_forced_attack_rotation = v
        ctx.apply_all()
    end)
    p4:tooltip("Blocks only instant-snap and forced-direction attack rotations while preserving normal turning and strafing.\nVanilla: OFF")

    p4:section("Stage 2: Active-Ragdoll Hit Flinches")
    w.flinch = p4:checkbox("Enable Living Hit Flinches", cfg.hit_flinch_enabled, function(v)
        cfg.hit_flinch_enabled = v
        ctx.apply_all()
    end)
    p4:tooltip("Non-lethal hits physically whip the target's limbs/upper body via partial Havok ragdoll.\nVanilla: OFF")
    w.flinch_preset = p4:combo("Flinch Body Preset", P.flinch_preset_labels,
        ctx.flinch_preset_to_index(cfg.hit_flinch_preset), function(idx)
            cfg.hit_flinch_preset = P.flinch_preset_values[idx] or 7
            ctx.apply_all()
        end)
    p4:tooltip("Which Havok active-ragdoll preset fires on hit.\nUpper Pulse/Spring moves torso+arms while legs keep fighting.")
    w.fdur = p4:slider("Flinch Duration (s)", 0.05, 1.5, cfg.hit_flinch_duration, function(v)
        cfg.hit_flinch_duration = v
        ctx.apply_all()
    end)
    p4:tooltip("How long active ragdoll stays engaged per hit.\nLower: crisp snappy twitch.\nHigher: longer wobble. Def: 0.28s")
    w.fstiff = p4:slider("Flinch Motor Stiffness", 0.0, 1.0, cfg.hit_flinch_stiffness, function(v)
        cfg.hit_flinch_stiffness = v
        ctx.apply_all()
    end)
    p4:tooltip("Motor stiffness during hit flinch.\nLower: looser dramatic limb whip.\nHigher: tighter pose hold. Def: 0.45")
    w.fimp = p4:slider("Flinch Impulse", 0.0, 15.0, cfg.hit_flinch_impulse, function(v)
        cfg.hit_flinch_impulse = v
        ctx.apply_all()
    end)
    p4:tooltip("Directional physical push applied on each non-lethal hit.\nLower: subtle jar.\nHigher: violent jerk. Def: 2.5")
    w.fcd = p4:slider("Flinch Cooldown (s)", 0.05, 5.0, cfg.hit_flinch_cooldown, function(v)
        cfg.hit_flinch_cooldown = v
        ctx.apply_all()
    end)
    p4:tooltip("Minimum seconds before same NPC flinches again.\nLower: every rapid hit whips.\nHigher: brief delay. Def: 0.35s")

    p4:section("Stage 3: Living Trips & Falls (ProcessFall)")
    w.htrip = p4:checkbox("Heavy-Hit Trips (Tumble + Stand Up)", cfg.heavy_hit_trips, function(v)
        cfg.heavy_hit_trips = v
        ctx.apply_all()
    end)
    p4:tooltip("Heavy non-lethal hits trigger native ProcessFall so enemies tumble and stand back up.\nVanilla: OFF")
    w.hdmg = p4:slider("Heavy-Hit Min Damage", 10.0, 1000.0, cfg.heavy_hit_min_damage, function(v)
        cfg.heavy_hit_min_damage = v
        ctx.apply_all()
    end)
    p4:tooltip("Damage threshold required to roll a trip.\nLower: light strikes can trip.\nHigher: heavy slams only. Def: 40")
    w.hchance = p4:slider("Heavy-Hit Trip Chance", 0.0, 1.0, cfg.heavy_hit_chance, function(v)
        cfg.heavy_hit_chance = v
        ctx.apply_all()
    end)
    p4:tooltip("Probability (0 to 1) of tripping above Min Damage.\nLower: rare.\nHigher (1.0): every qualifying hit. Def: 0.35")
    w.himp = p4:slider("Heavy-Hit Trip Impulse", 0.0, 20.0, cfg.heavy_hit_impulse, function(v)
        cfg.heavy_hit_impulse = v
        ctx.apply_all()
    end)
    p4:tooltip("Knockdown tumble push when a heavy hit trips.\nLower: collapses in place.\nHigher: rolls across floor. Def: 4.5")
    w.hcd = p4:slider("Heavy-Hit Cooldown (s)", 0.2, 15.0, cfg.heavy_hit_cooldown, function(v)
        cfg.heavy_hit_cooldown = v
        ctx.apply_all()
    end)
    p4:tooltip("Cooldown between heavy-hit trips on same NPC.\nLower: frequent falls.\nHigher: lets NPCs fight longer. Def: 3.0s")

    w.btrip = p4:checkbox("Sprint-Bump Trips (Body-Check NPCs)", cfg.sprint_bump_trips, function(v)
        cfg.sprint_bump_trips = v
        ctx.apply_all()
    end)
    p4:tooltip("Sprinting into NPCs knocks them off their feet into ProcessFall.\nVanilla: OFF")
    w.btarget = p4:combo("Sprint-Bump Targets", P.bump_target_labels, cfg.sprint_bump_target + 1, function(idx)
        cfg.sprint_bump_target = idx - 1
        ctx.apply_all()
    end)
    p4:tooltip("Who can be tripped by sprinting into them.\nEnemies Only = hostile fighters. All NPCs = includes townsfolk.")
    w.bspeed = p4:slider("Sprint-Bump Min Speed (m/s)", 1.0, 15.0, cfg.sprint_bump_min_speed, function(v)
        cfg.sprint_bump_min_speed = v
        ctx.apply_all()
    end)
    p4:tooltip("Kliff's ground speed needed to shoulder-check NPCs.\nLower: jogging bumps.\nHigher: full sprint only. Def: 5.2")
    w.bimp = p4:slider("Sprint-Bump Impulse", 0.0, 20.0, cfg.sprint_bump_impulse, function(v)
        cfg.sprint_bump_impulse = v
        ctx.apply_all()
    end)
    p4:tooltip("Forward tumble push on bumped NPCs.\nLower: gentle trip forward.\nHigher: bowls them over. Def: 5.0")
    w.bcd = p4:slider("Sprint-Bump Cooldown (s)", 0.2, 15.0, cfg.sprint_bump_cooldown, function(v)
        cfg.sprint_bump_cooldown = v
        ctx.apply_all()
    end)
    p4:tooltip("Cooldown per NPC before sprint-bump can trip them again.\nLower: rapid bowling.\nHigher: once per fight. Def: 3.0s")

    p4:section("Quick Partial & Fall Tests")
    p4:button("Upper Pulse NPC", function()
        ctx.trigger_nearest_npc_ragdoll("upper_additive_pulse", 0.65, "Upper Pulse", {
            bone = "head",
            mag = 50.0,
            dy = 0.25,
            followup_bone = "chest",
            followup_mag = 45.0,
        })
    end)
    p4:tooltip("Fires a 0.65s upper-body physics pulse on the closest NPC with a head and chest whip impulse away from Kliff.")
    p4:same_line()
    p4:button("Upper Spring NPC", function()
        ctx.trigger_nearest_npc_ragdoll("upper_body_spring", 0.75, "Upper Spring", {
            bone = "chest",
            mag = 55.0,
            dy = 0.25,
            followup_bone = "head",
            followup_mag = 40.0,
        })
    end)
    p4:tooltip("Fires a 0.75s upper-body spring ragdoll on the closest NPC with a chest and head push impulse away from Kliff.")
    p4:button("Trip / Fall Nearest NPC", function()
        ctx.trigger_nearest_npc_fall()
    end)
    p4:tooltip("Trips the nearest living NPC away from Kliff into native CommonCliffFall so they tumble and stand up.")
    p4:same_line()
    p4:button("Trip / Fall Player", function()
        if not (game.physics and game.physics.trigger_fall) then
            ctx.refresh_status(ctx.mutator_missing_msg("trigger_fall"))
            return
        end
        local ok, err = game.physics.trigger_fall(nil, { ix = 3.5, iy = 2.2, iz = 0.0, cliff_fall = true })
        if bsx.log then bsx.log("havok_physics_ragdoll_blood: Trip / Fall Player -> " .. (ok and "ok" or tostring(err))) end
        ctx.refresh_status(ok and "Player tripped / fell" or ("Trip err: " .. tostring(err)))
    end)
    p4:tooltip("Triggers native CommonCliffFall on Kliff (fails safely if mounted).")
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
