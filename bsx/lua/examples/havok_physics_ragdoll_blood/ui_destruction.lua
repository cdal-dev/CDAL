-- Tab 2: Destruction & Havok Powers panel for havok_physics_ragdoll_blood.

local M = {}

function M.build(ctx)
    local cfg = ctx.cfg
    local P = ctx.P
    local w = ctx.w
    local snap = ctx.snap_optional

    local p2 = bsx.ui.panel("Destruction & Havok Powers", {
        title = "Destruction & Havok Powers",
        width = 480,
    })
    ctx.panels.p2 = p2

    w.s2 = p2:text("Destruction & Havok Powers ready")
    w.dest_lbl = p2:text("Dest: brk=0 | cnt=0 | atk=0 | chk=0 | rad=0 | unl=0 | tuned=0 | cap=100000")

    p2:section("Breakability & Persistence")
    w.pers = p2:checkbox("Persistent Destruction", cfg.persistent_destruction, function(v)
        cfg.persistent_destruction = v
        ctx.apply_all()
    end)
    p2:tooltip("Keep shattered ruins permanently instead of despawning.\nOverrides Lifetime/Fade/Distance/Max Pieces. Vanilla: OFF")
    p2:same_line()
    w.fullphys = p2:checkbox("Full Physics Debris", cfg.full_physics_debris, function(v)
        cfg.full_physics_debris = v
        ctx.apply_all()
    end)
    p2:tooltip("Keep all broken chunks as solid Havok bodies (disables stand-in culling).\nVanilla: OFF")

    w.onehit = p2:checkbox("One-Hit Destroy", cfg.one_hit_destroy, function(v)
        cfg.one_hit_destroy = v
        ctx.apply_all()
    end)
    p2:tooltip("Instant-break destructibles on hit and lowers physics-break thresholds (solid walls untouched).\nVanilla: OFF")
    p2:same_line()
    w.dshatter = p2:checkbox("Easy Shatter Breakables", cfg.easy_shatter, function(v)
        cfg.easy_shatter = v
        ctx.apply_all()
    end)
    p2:tooltip("Lowers breakable thresholds so light attacks smash props without affecting solid walls.\nVanilla: OFF")

    w.dnocull = p2:checkbox("No Small-Debris Culling", cfg.debris_no_cull, function(v)
        cfg.debris_no_cull = v
        ctx.apply_all()
    end)
    p2:tooltip("Disables early distance/piece culling when Persistent Destruction is OFF.\nRedundant while Persistent is ON. Vanilla: OFF")

    w.dunlock = p2:combo("Unlock Disabled Destructibles", P.unlock_disabled_labels, cfg.unlock_disabled_destructibles + 1, function(idx)
        cfg.unlock_disabled_destructibles = idx - 1
        ctx.apply_all()
    end)
    p2:tooltip("Unlock props with loaded fracture geometry.\nSafe skips doors and quest/boss props.\nSandbox unlocks all fractured.")

    w.ddmg = p2:slider("Destruction Damage Scale", 0.1, 25.0, cfg.destruction_damage_scale, function(v)
        cfg.destruction_damage_scale = v
        ctx.apply_all()
    end)
    p2:tooltip("Multiplier on prop HP and multi-hit structure hits.\nLower: tougher.\nHigher: breaks towers fast. Vanilla: 1.0")
    w.dfrag = p2:slider("Fragility (0-10)", 0.0, 10.0, cfg.destruction_fragility, function(v)
        cfg.destruction_fragility = math.floor(v + 0.5)
        ctx.apply_all()
    end)
    p2:tooltip("Shatters breakables and towers in fewer hits.\nLower (0): vanilla or multi-hit.\nHigher (10): crumbles fast.")
    w.dchain = p2:slider("Chain-Reaction Scale", 0.1, 10.0, cfg.chain_reaction_scale, function(v)
        cfg.chain_reaction_scale = v
        ctx.apply_all()
    end)
    p2:tooltip("Boosts flying-debris and cascading physics breaks.\nLower: isolated breaks.\nHigher: chain collapses. Vanilla: 1.0")
    w.dcontact = p2:slider("Contact Break Sensitivity", 0.05, 20.0, cfg.contact_break_scale, function(v)
        cfg.contact_break_scale = v
        ctx.apply_all()
    end)
    p2:tooltip("Collision breaking sensitivity for props and debris.\nLower: tougher.\nHigher: shatters on contact. Vanilla: 1.0")
    w.dlife = p2:slider("Debris Lifetime Scale", 0.25, 50.0, cfg.destruction_lifetime, function(v)
        cfg.destruction_lifetime = v
        ctx.apply_all()
    end)
    p2:tooltip("How long debris lasts before dissolving (active when Persistent Destruction is OFF).\nHigher: lingers longer. Vanilla: 1.0")
    w.dfade = p2:slider("Debris Fade Scale", 0.25, 10.0, cfg.debris_fade, function(v)
        cfg.debris_fade = v
        ctx.apply_all()
    end)
    p2:tooltip("Duration of debris fade-out (active when Persistent Destruction is OFF).\nLower: fast pop. Higher: slow fade. Vanilla: 1.0")
    w.ddist = p2:slider("Debris Draw Distance", 0.25, 10.0, cfg.destruction_distance, function(v)
        cfg.destruction_distance = v
        ctx.apply_all()
    end)
    p2:tooltip("Distance before debris culls (active when Persistent and No-Cull are OFF).\nHigher: stays visible farther. Vanilla: 1.0")
    w.dmax = p2:slider("Max Debris Pieces", 100.0, 500000.0, cfg.destruction_max_pieces, function(v)
        cfg.destruction_max_pieces = math.floor(v + 0.5)
        ctx.apply_all()
    end)
    p2:tooltip("Global cap on active debris pieces (applied even with Persistent Destruction ON; up to 500k).\nVanilla: 100000")

    p2:section("Debris Physics & Materials")
    w.dscatter = p2:slider("Debris Scatter Force", 0.0, 10.0, cfg.debris_scatter_scale, function(v)
        cfg.debris_scatter_scale = v
        ctx.apply_all()
    end)
    p2:tooltip("Launch speed multiplier for broken chunks.\nLower (0): crumbles in place.\nHigher (3+): flies outward. Vanilla: 1.0")
    w.dmass = p2:slider("Debris Mass (kg, -1=Vanilla)", -1.0, 250.0, cfg.debris_mass, function(v)
        local sv = snap(v, 0.5)
        cfg.debris_mass = sv
        if sv ~= v and w.dmass then p2:set_value(w.dmass, sv) end
        ctx.apply_all()
    end)
    p2:tooltip("Explicit mass in kg on new debris (-1 = Vanilla).\nOverrides Debris Density when set. Higher: heavy impacts.")
    w.ddens = p2:slider("Debris Density (-1=Vanilla)", -1.0, 100.0, cfg.debris_density, function(v)
        local sv = snap(v, 0.01)
        cfg.debris_density = sv
        if sv ~= v and w.ddens then p2:set_value(w.ddens, sv) end
        ctx.apply_all()
    end)
    p2:tooltip("Density on new debris (-1 = Vanilla; used when Debris Mass is -1).\nLower: light. Higher: dense metal/rock.")
    w.drest = p2:slider("Debris Restitution (-1=Vanilla)", -1.0, 0.98, cfg.debris_restitution, function(v)
        local sv = snap(v, 0.0)
        cfg.debris_restitution = sv
        if sv ~= v and w.drest then p2:set_value(w.drest, sv) end
        ctx.apply_all()
    end)
    p2:tooltip("Bounciness of broken debris (-1 = Vanilla).\nLower (0): dead thud.\nHigher (0.9+): bouncy superball rubble.")
    w.dfric = p2:slider("Debris Friction (-1=Vanilla)", -1.0, 4.0, cfg.debris_friction, function(v)
        local sv = snap(v, 0.0)
        cfg.debris_friction = sv
        if sv ~= v and w.dfric then p2:set_value(w.dfric, sv) end
        ctx.apply_all()
    end)
    p2:tooltip("Surface grip on broken debris (-1 = Vanilla).\nLower (0): slides like ice.\nHigher (2+): grips and piles solidly.")
    w.dgrav = p2:slider("Debris Gravity Factor", -2.0, 6.0, cfg.debris_gravity, function(v)
        cfg.debris_gravity = v
        ctx.apply_all()
    end)
    p2:tooltip("Downward pull on each broken chunk.\nLower: floaty debris.\nHigher (2+): heavy weighty stone rubble. Vanilla: 1.0")
    w.dlindamp = p2:slider("Debris Lin Damping (-1=Vanilla)", -1.0, 10.0, cfg.debris_lin_damp, function(v)
        local sv = snap(v, 0.0)
        cfg.debris_lin_damp = sv
        if sv ~= v and w.dlindamp then p2:set_value(w.dlindamp, sv) end
        ctx.apply_all()
    end)
    p2:tooltip("Air drag slowing flying debris (-1 = Vanilla).\nLower (0): flies far.\nHigher: heavy grounded chunks.")
    w.dangdamp = p2:slider("Debris Ang Damping (-1=Vanilla)", -1.0, 10.0, cfg.debris_ang_damp, function(v)
        local sv = snap(v, 0.0)
        cfg.debris_ang_damp = sv
        if sv ~= v and w.dangdamp then p2:set_value(w.dangdamp, sv) end
        ctx.apply_all()
    end)
    p2:tooltip("Rotational drag on broken chunks (-1 = Vanilla).\nLower (0): spins wildly.\nHigher: heavy solid tumbles.")
    w.dmaxlin = p2:slider("Debris Max Lin Speed (-1=Van)", -1.0, 500.0, cfg.debris_max_linear_speed, function(v)
        local sv = snap(v, 1.0)
        cfg.debris_max_linear_speed = sv
        if sv ~= v and w.dmaxlin then p2:set_value(w.dmaxlin, sv) end
        ctx.apply_all()
    end)
    p2:tooltip("Top linear speed cap for debris (-1 = Vanilla).\nLower: slow chunks.\nHigher (200+): supersonic shrapnel.")
    w.dmaxang = p2:slider("Debris Max Ang Speed (-1=Van)", -1.0, 500.0, cfg.debris_max_angular_speed, function(v)
        local sv = snap(v, 1.0)
        cfg.debris_max_angular_speed = sv
        if sv ~= v and w.dmaxang then p2:set_value(w.dmaxang, sv) end
        ctx.apply_all()
    end)
    p2:tooltip("Top spin speed cap for debris (-1 = Vanilla).\nLower: gentle tumble.\nHigher (100+): rapid spinning shards.")

    p2:section("World Havok & Powers")
    w.wgrav = p2:slider("World Gravity Scale", 0.0, 3.0, cfg.world_gravity, function(v)
        cfg.world_gravity = v
        ctx.apply_all()
    end)
    p2:tooltip("Global Havok physics world gravity.\nLower (0): zero-G floating debris/ragdolls.\nHigher: heavy slam. Vanilla: 1.0")
    w.npccol = p2:checkbox("NPC Collision Enabled", cfg.npc_collision, function(v)
        cfg.npc_collision = v
        ctx.apply_all()
    end)
    p2:tooltip("Toggle solid capsule collision between living NPCs and actors.\nOFF: walk right through crowds. Vanilla: ON")
    p2:same_line()
    w.vortex = p2:checkbox("Physics Vortex (Active)", ctx.rt_obs.vortex_active, function(v)
        if v and not (game.physics and game.physics.vortex_step) then
            ctx.rt_obs.vortex_active = false
            ctx.rt_obs.vortex_last_n = 0
            ctx.rt_obs.vortex_err_logged = false
            ctx.sync_widgets()
            ctx.refresh_status(ctx.mutator_missing_msg("vortex_step"))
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
        ctx.refresh_status(v and "Vortex: ON (16m)" or "Vortex: OFF")
    end)
    p2:tooltip("Continuously pulls, swirls, and lifts nearby dynamic debris and ragdolls into a tornado around Kliff.")

    p2:button("Break Radius (12m)", function()
        if not (game.physics and game.physics.break_radius) then
            ctx.refresh_status(ctx.mutator_missing_msg("break_radius"))
            return
        end
        local ok, err = game.physics.break_radius(12.0, 10)
        if bsx.log then
            bsx.log(string.format("havok_physics_ragdoll_blood: Break Radius (12m) -> ok=%s err=%s", tostring(ok), tostring(err)))
        end
        ctx.refresh_status(ok and "Queued radial break (12m)" or ("Break err: " .. tostring(err)))
    end)
    p2:tooltip("Triggers a radial destruction shockwave shattering all breakable props within 12m of Kliff.")
    p2:same_line()
    p2:button("Blast ALL Bodies (16m)", function()
        if not (game.physics and game.physics.blast_bodies) then
            ctx.refresh_status(ctx.mutator_missing_msg("blast_bodies"))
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
        ctx.refresh_status(n and string.format("Blasted %d bodies", n) or ("Blast err: " .. tostring(err)))
    end)
    p2:tooltip("Blasts every dynamic Havok body (debris, props, and ragdolls) outward within 16m of Kliff.")

    p2:button("Anti-Grav Pulse (16m)", function()
        if not (game.physics and game.physics.antigrav_pulse) then
            ctx.refresh_status(ctx.mutator_missing_msg("antigrav_pulse"))
            return
        end
        local n, err = game.physics.antigrav_pulse(16.0, 6.5, 4.5, 2.0)
        if bsx.log then
            bsx.log(string.format("havok_physics_ragdoll_blood: Anti-Grav Pulse (16m) -> n=%s err=%s", tostring(n), tostring(err)))
        end
        ctx.refresh_status(n and string.format("Anti-Grav: %d bodies", n) or ("Anti-grav err: " .. tostring(err)))
    end)
    p2:tooltip("Suspends gravity for 4.5s on all dynamic bodies within 16m and lifts them into slow tumble.")
    p2:same_line()
    p2:button("Wake Nearby Physics (16m)", function()
        if not (game.physics and game.physics.wake_area) then
            ctx.refresh_status(ctx.mutator_missing_msg("wake_area"))
            return
        end
        local ok, err = game.physics.wake_area(16.0)
        if bsx.log then
            bsx.log(string.format("havok_physics_ragdoll_blood: Wake Nearby Physics (16m) -> ok=%s err=%s", tostring(ok), tostring(err)))
        end
        ctx.refresh_status(ok and "Woke Havok bodies (16m)" or ("Wake err: " .. tostring(err)))
    end)
    p2:tooltip("Wakes sleeping Havok bodies within 16m of Kliff so debris and ragdolls react immediately.")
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
