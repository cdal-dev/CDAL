-- Havok Physics, Ragdoll & Blood Control (Lua API 9)
-- Modular 6-tab BSX Overlay workbench for blood, destruction, Havok world powers,
-- active ragdoll motors/collisions, combat/death/anim control, test arena, and profiles.

local P = require("presets")
local profiles = require("profiles")
local ui_blood = require("ui_blood")
local ui_destruction = require("ui_destruction")
local ui_ragdoll = require("ui_ragdoll")
local ui_combat = require("ui_combat")
local ui_arena = require("ui_arena")
local ui_profiles = require("ui_profiles")

local T = bsx.i18n.load()
profiles.set_translator(T)

local cfg = {
    mod_enabled = true,

    -- Tab 1: Body, Ground & Weapon Blood
    decal_lifetime = 4.0,
    decal_fade = 0.75,
    max_body_decals = 24,
    multi_hit_blood_count = 4,
    wetness_duration = 1.0,
    player_attacker_spatter = true,
    player_spatter_intensity = 1.0,
    player_blood_duration_sec = 90.0,
    unlimited_blood_pools = true,
    spawn_hit_blood_pools = true,
    spawned_blood_scale = 0.75,
    corpse_bleed_pools = true,
    arterial_spray_bursts = true,
    bloody_footprints = true,
    max_spawned_blood_pools = 128,
    weapon_blood_lifetime_scale = 3.0,
    weapon_blood_opacity_scale = 1.3,
    pool_scale = 1.0,
    pool_lifetime = 6.0,
    splatter_scale = 1.0,
    splatter_lifetime = 1.5,
    droplet_count = 1.5,
    spray_velocity = 1.15,
    blood_gravity = 1.0,
    blood_sim_speed = 1.0,
    blood_opacity = 1.1,
    decal_all_surfaces = false,
    player_only = false,
    npc_only = false,
    crisp_blood_decals = false,
    body_blood_scale = 1.0,
    body_wet_gloss = -1.0,
    body_stain_opacity = -1.0,
    body_slope_sharpness = -1.0,
    blood_tint_r = -1.0,
    blood_tint_g = -1.0,
    blood_tint_b = -1.0,

    -- Tab 2: Destruction & World Havok
    persistent_destruction = true,
    full_physics_debris = true,
    one_hit_destroy = false,
    unlock_disabled_destructibles = 0,
    destruction_damage_scale = 1.0,
    destruction_lifetime = 8.0,
    debris_fade = 1.0,
    destruction_distance = 2.0,
    destruction_max_pieces = 100000,
    destruction_fragility = 0,
    easy_shatter = false,
    chain_reaction_scale = 1.0,
    contact_break_scale = 1.0,
    debris_no_cull = false,
    debris_scatter_scale = 1.0,
    debris_gravity = 1.0,
    debris_lin_damp = -1.0,
    debris_ang_damp = -1.0,
    debris_mass = -1.0,
    debris_density = -1.0,
    debris_restitution = -1.0,
    debris_friction = -1.0,
    debris_max_linear_speed = -1.0,
    debris_max_angular_speed = -1.0,
    world_gravity = 1.0,
    npc_collision = true,

    -- Tab 3: Ragdoll Physics, Motors & Collisions
    ragdoll_impulse = 1.0,
    ragdoll_horizontal = 1.0,
    ragdoll_lift = 0.0,
    ragdoll_velocity = 1.0,
    ragdoll_transition = 1.0,
    instant_free_fall = false,
    motor_stiffness = 0.65,
    motor_tau_scale = 1.0,
    motor_damping_scale = 1.0,
    motor_max_force_scale = 1.0,
    hierarchy_gain_scale = 1.0,
    impulse_mode = 0,
    directional_falloff = -1.0,
    point_falloff = -1.0,
    never_freeze = true,
    unclamp_speed = false,
    death_launch = 1.0,
    ragdoll_gravity = 1.0,
    ragdoll_lin_damp = -1.0,
    ragdoll_ang_damp = -1.0,
    corpse_lifetime = 120.0,
    max_dead_bodies = 80,
    corpse_piling = false,
    debris_hits_ragdolls = false,
    debris_hits_npcs = false,
    corpses_hit_npcs = false,
    bowling_trip_threshold = 0.0,

    -- Tab 4: Combat, Deaths & Anim Control
    frame0_death_ragdoll = false,
    no_kill_animations = false,
    bypass_fatal_bleedout = false,
    suppress_kill_slowmo = 0,
    suppress_finisher_camera = 0,
    reduce_hit_reactions = 0,
    hit_reaction_duration_scale = 1.0,
    hit_pushback_scale = 1.0,
    disable_finisher_grabs = 0,
    finisher_hp_threshold = 0.25,
    player_hitstop_scale = 1.0,
    npc_hitstop_scale = 1.0,
    player_attack_anim_speed = 1.0,
    player_recovery_speed = 1.0,
    npc_hit_reaction_speed = 1.0,
    attack_cancel_window_scale = 1.0,
    suppress_combat_camera_lock = false,
    suppress_forced_attack_rotation = false,
    hit_flinch_enabled = false,
    hit_flinch_preset = 7,
    hit_flinch_duration = 0.28,
    hit_flinch_stiffness = 0.45,
    hit_flinch_impulse = 2.5,
    hit_flinch_cooldown = 0.35,
    heavy_hit_trips = false,
    heavy_hit_min_damage = 40.0,
    heavy_hit_chance = 0.35,
    heavy_hit_cooldown = 3.0,
    heavy_hit_impulse = 4.5,
    sprint_bump_trips = false,
    sprint_bump_target = 0,
    sprint_bump_min_speed = 5.2,
    sprint_bump_cooldown = 3.0,
    sprint_bump_impulse = 5.0,

    -- Tab 5: Test Arena & Spawner
    spawn_preset_idx = 1,
    spawn_mode_idx = 1,
    spawn_count = 1,
    spawn_distance = 4.5,
    prop_cat_idx = 1,
    prop_item_idx = 1,
    prop_count = 1,
    prop_scale = 1.0,
    prop_distance = 6.0,
    pacify_all_enemies = false,
}

local arena = {
    FIELD_ARRIVAL = { x = -10297.0, y = 1303.0, z = -4246.0 },
    FIELD_FLOOR_MIN_Y = 1295.0,
    return_point = nil,
    route_busy = false,
    route_gen = 0,
    route_spec = { key = "a.r_rdy" },
    spawner_spec = { key = "a.s_rdy" },
    prop_spec = { key = "a.p_rdy" },
    route_msg = T("a.r_rdy"),
    spawner_msg = T("a.s_rdy"),
    prop_msg = T("a.p_rdy"),
}

local rt_obs = {
    logged_body = false,
    logged_fx = false,
    logged_ground = false,
    logged_spawned_pool = false,
    logged_footprint = false,
    logged_spatter = false,
    logged_ragdoll = false,
    logged_dest = false,
    frame_counter = 0,
    last_ragdolled_npc_key = nil,
    vortex_active = false,
    vortex_last_n = 0,
    vortex_err_logged = false,
    last_action_msg = nil,
    last_action_spec = nil,
    last_action_frames = 0,
    last_applied_mod_enabled = true,
    world_ready = false,
    last_texts = {},
}

local panels = {}
local w = {}

local prof_ui = {
    selected_id = nil,
    list_ids = {},
    name_buf = "",
    notes_buf = "",
    inputs_initialized = false,
    user_edited_inputs = false,
    last_dirty = false,
    auto_load_on_click = true,
    feedback_spec = { key = "p.fb_init" },
    feedback = T("p.fb_init"),
}

local function profile_display_name(p)
    if not p then return "" end
    if p.builtin_id and not p.user_modified then
        local bi = P.builtin_i18n and P.builtin_i18n[p.builtin_id]
        if bi and bi.name_key then
            return T(bi.name_key, p.name)
        end
    end
    return p.name or ""
end

local function profile_display_notes(p)
    if not p then return "" end
    if p.builtin_id and not p.user_modified then
        local bi = P.builtin_i18n and P.builtin_i18n[p.builtin_id]
        if bi and bi.notes_key then
            return T(bi.notes_key, p.notes or "")
        end
    end
    return p.notes or ""
end

local function resolve_i18n_vars(vars)
    if type(vars) ~= "table" then return nil end
    local out = {}
    for k, v in pairs(vars) do
        if type(v) == "table" and v._key then
            out[k] = T(v._key, resolve_i18n_vars(v._vars), v._fb)
        elseif type(v) == "table" and v._pid then
            local p = profiles.get(v._pid)
            out[k] = p and profile_display_name(p) or (v._fb or "")
        else
            out[k] = v
        end
    end
    return out
end

local function render_spec(spec, fallback)
    if type(spec) == "table" and spec.key then
        return T(spec.key, resolve_i18n_vars(spec.vars), fallback)
    end
    return fallback or ""
end

local function set_arena_msg(slot, msg_or_spec)
    if type(msg_or_spec) == "table" and msg_or_spec.key then
        arena[slot .. "_spec"] = msg_or_spec
        arena[slot .. "_msg"] = render_spec(msg_or_spec)
    else
        arena[slot .. "_spec"] = nil
        arena[slot .. "_msg"] = tostring(msg_or_spec or "")
    end
end

local function render_arena_msgs()
    if arena.route_spec then arena.route_msg = render_spec(arena.route_spec) end
    if arena.spawner_spec then arena.spawner_msg = render_spec(arena.spawner_spec) end
    if arena.prop_spec then arena.prop_msg = render_spec(arena.prop_spec) end
end

local function snap_optional(v, min_active)
    if v == nil or v < min_active then
        return -1.0
    end
    return v
end

local function flinch_preset_to_index(val)
    for i = 1, #P.flinch_preset_values do
        if P.flinch_preset_values[i] == val then return i end
    end
    return 1
end

local function clip_str(s, max_len)
    s = tostring(s or "")
    if #s <= max_len then return s end
    if max_len <= 3 then return string.sub("...", 1, max_len) end
    local cut = max_len - 3
    local i = cut
    while i > 0 do
        local b = string.byte(s, i)
        if b < 0x80 then
            break
        elseif b >= 0xC0 then
            local seq_len = (b >= 0xF0 and 4) or (b >= 0xE0 and 3) or 2
            if i + seq_len - 1 <= cut then
                i = i + seq_len - 1
            else
                i = i - 1
            end
            break
        end
        i = i - 1
    end
    if i < 0 then i = 0 end
    return string.sub(s, 1, i) .. "..."
end

local function set_text_cached(panel, widget_id, text)
    if not panel or not widget_id then return end
    if rt_obs.last_texts[widget_id] == text then return end
    rt_obs.last_texts[widget_id] = text
    panel:set_text(widget_id, text)
end

local function is_read_only()
    return not (game.blood and game.blood.set_settings and game.physics and game.physics.set_destruction)
end

local function mutator_missing_spec(label)
    if is_read_only() then
        return { key = "m.ro" }
    end
    local lbl_var = (type(label) == "table" and label._key) and label or tostring(label or T("m.feat"))
    return { key = "m.need_dll", vars = { label = lbl_var } }
end

local function mutator_missing_msg(label)
    return render_spec(mutator_missing_spec(label))
end

local function get_player_pos_safe()
    if not game.player_position then return nil end
    for _ = 1, 4 do
        local pos, err = game.player_position()
        if pos and pos.x then return pos end
        if err ~= "player position changed while reading" then
            break
        end
    end
    return nil
end

local function check_first_hit_logs(st, d, rt)
    if not bsx.log then return end
    local body_n = st.body_decals_created or 0
    local fx_n = st.blood_effects_matched or 0
    local grd_n = st.ground_decals_matched or 0
    local ext_n = st.decal_emitters_extended or 0
    local pool_tot = st.spawned_blood_total or 0
    local foot_n = st.footprints_spawned or 0
    local spat_n = st.player_spatters_applied or 0
    local rag_n = rt.observed_ragdolls or 0
    local brk_n = d.breaks_triggered or 0
    local atk_n = d.attack_impulses_boosted or 0
    if not rt_obs.logged_body and body_n > 0 then
        rt_obs.logged_body = true
        bsx.log(string.format("havok_physics_ragdoll_blood: first body decal hook hit (created=%d)", body_n))
    end
    if not rt_obs.logged_fx and fx_n > 0 then
        rt_obs.logged_fx = true
        bsx.log(string.format("havok_physics_ragdoll_blood: first blood effect hook hit (matched=%d)", fx_n))
    end
    if not rt_obs.logged_ground and grd_n > 0 then
        rt_obs.logged_ground = true
        bsx.log(string.format("havok_physics_ragdoll_blood: first ground blood decal hit (matched=%d extended=%d)", grd_n, ext_n))
    end
    if not rt_obs.logged_spawned_pool and pool_tot > 0 then
        rt_obs.logged_spawned_pool = true
        bsx.log(string.format("havok_physics_ragdoll_blood: first spawned blood pool (active=%d total=%d)",
            st.spawned_blood_active or 0, pool_tot))
    end
    if not rt_obs.logged_footprint and foot_n > 0 then
        rt_obs.logged_footprint = true
        bsx.log(string.format("havok_physics_ragdoll_blood: first bloody footprint (spawned=%d)", foot_n))
    end
    if not rt_obs.logged_spatter and spat_n > 0 then
        rt_obs.logged_spatter = true
        bsx.log(string.format("havok_physics_ragdoll_blood: first player attacker blood spatter (applied=%d)", spat_n))
    end
    if not rt_obs.logged_ragdoll and rag_n > 0 then
        rt_obs.logged_ragdoll = true
        bsx.log(string.format("havok_physics_ragdoll_blood: first ragdoll hook hit (observed=%d)", rag_n))
    end
    if not rt_obs.logged_dest and (brk_n > 0 or atk_n > 0) then
        rt_obs.logged_dest = true
        bsx.log(string.format("havok_physics_ragdoll_blood: first destruction hit (breaks=%d atkBoost=%d)", brk_n, atk_n))
    end
end

-- Also used by the periodic frame callback, before the controller is built.
local ctx

-- Show overrides separately from the editable values saved in profiles.
local function show_overrides()
    local destruction, combat = {}, {}
    if cfg.mod_enabled then
        if cfg.persistent_destruction then
            destruction[#destruction+1] = T("d.pers.tip")
        end
        if cfg.debris_mass >= 0 then
            destruction[#destruction+1] = T("d.mas") .. " → " .. T("d.den") .. " " .. T("st.off")
        end
        if cfg.reduce_hit_reactions == 3 then
            combat[#combat+1] = T("c.rhr") .. " 3 → " .. T("c.hrd") .. " / " .. T("c.hps") .. " = 0"
        end
        if cfg.suppress_kill_slowmo == 2 then
            combat[#combat+1] = T("cb.fx2") .. " → " .. T("c.phs") .. " / " .. T("c.nhs") .. " = 0"
        end
        if not cfg.npc_collision then
            combat[#combat+1] = T("d.npc") .. " " .. T("st.off") .. " → " .. T("c.btr") .. " " .. T("st.off")
        end
    end
    set_text_cached(panels.p2, w.d_limits, #destruction == 0 and " " or clip_str(table.concat(destruction, "\n"), 510))
    set_text_cached(panels.p4, w.c_limits, #combat == 0 and " " or clip_str(table.concat(combat, "\n"), 510))
end

local function refresh_status(extra, periodic)
    local st = (game.blood and game.blood.status and game.blood.status())
        or (game.blood and game.blood.settings and game.blood.settings())
        or {}
    local d = (game.physics and game.physics.destruction and game.physics.destruction()) or {}
    local rt = (game.physics and game.physics.ragdoll_tuning and game.physics.ragdoll_tuning()) or {}
    check_first_hit_logs(st, d, rt)

    if type(extra) == "table" and extra.key then
        rt_obs.last_action_spec = extra
        rt_obs.last_action_msg = render_spec(extra)
        rt_obs.last_action_frames = 180
    elseif type(extra) == "string" and #extra > 0 then
        rt_obs.last_action_spec = nil
        rt_obs.last_action_msg = extra
        rt_obs.last_action_frames = 180
    end
    local shown_extra = nil
    if type(extra) == "table" and extra.key then
        shown_extra = rt_obs.last_action_msg
    elseif type(extra) == "string" and #extra > 0 then
        shown_extra = extra
    elseif rt_obs.last_action_frames > 0 then
        if rt_obs.last_action_spec then
            shown_extra = render_spec(rt_obs.last_action_spec)
        else
            shown_extra = rt_obs.last_action_msg
        end
    end
    local prefix = is_read_only() and T("st.ro") or (cfg.mod_enabled and T("st.on") or T("st.off_v"))
    local extra_sfx = (shown_extra and #shown_extra > 0) and (" | " .. shown_extra) or ""

    local msg1 = clip_str(T("st.p1", {
        st = prefix,
        w = st.body_decals_created or 0,
        g = st.ground_decals_matched or 0,
        p = st.spawned_blood_active or 0,
        f = st.footprints_spawned or 0,
        sp = st.player_spatters_applied or 0,
        d = d.persistent and T("st.pers") or T("st.timed"),
        r = rt.observed_ragdolls or 0,
        f0 = rt.frame0_deaths_triggered or 0,
        x = extra_sfx,
    }), 240)

    local vortex_str = rt_obs.vortex_active and T("st.vort_on", { n = rt_obs.vortex_last_n or 0 }) or T("st.off")
    local msg2 = clip_str(T("st.p2", {
        st = prefix,
        mode = d.one_hit_destroy and T("st.onehit") or (d.persistent and T("st.pers") or T("st.timed")),
        v = vortex_str,
        rb = d.radial_breaks_triggered or 0,
        x = extra_sfx,
    }), 240)

    local d_msg = clip_str(T("st.dest", {
        brk = d.breaks_triggered or 0,
        cnt = d.contact_breaks_triggered or 0,
        atk = d.attack_impulses_boosted or 0,
        chk = d.breakable_checks_boosted or 0,
        rad = d.radial_breaks_triggered or 0,
        unl = d.disabled_destructibles_unlocked or 0,
        t = d.debris_bodies_tuned or 0,
        cap = d.max_pieces or math.floor(cfg.destruction_max_pieces + 0.5),
    }), 240)

    local msg3 = clip_str(T("st.p3", {
        st = prefix,
        o = rt.observed_ragdolls or 0,
        b = rt.corpses_protected or 0,
        m = rt.max_dead_bodies or math.floor(cfg.max_dead_bodies + 0.5),
        bl = rt.bodies_blasted or 0,
        bw = rt.bowling_trips_triggered or 0,
        bn = rt.bone_impulses_applied or 0,
        x = extra_sfx,
    }), 240)

    local msg4 = clip_str(T("st.p4", {
        st = prefix,
        f0 = rt.frame0_deaths_triggered or 0,
        bk = rt.kill_anims_blocked or 0,
        rd = rt.hit_reactions_reduced or 0,
        sv = rt.server_reactions_stripped or 0,
        fn = rt.finisher_grabs_blocked or 0,
        hs = rt.hitstops_scaled or 0,
        fl = rt.hit_flinches_triggered or 0,
        fa = rt.living_falls_triggered or 0,
        x = extra_sfx,
    }), 240)

    set_text_cached(panels.p1, w.s1, msg1)
    set_text_cached(panels.p2, w.s2, msg2)
    set_text_cached(panels.p2, w.dest_lbl, d_msg)
    set_text_cached(panels.p3, w.s3, msg3)
    set_text_cached(panels.p4, w.s4, msg4)
    -- These labels depend on settings and language, never on frame counters.
    if not periodic then
        show_overrides()
        ctx.update_profile_status_labels()
    end

    local spawned = (game.world and game.world.spawned_actors and game.world.spawned_actors()) or {}
    local spawned_p = (game.world and game.world.spawned_props and game.world.spawned_props()) or {}
    local pos = rt_obs.world_ready and get_player_pos_safe() or nil
    local pos_str = (pos and pos.x) and string.format("%.0f, %.0f, %.0f", pos.x, pos.y, pos.z) or T("st.unread")
    local a_msg = T("st.p5", {
        pos = pos_str,
        ac = #spawned,
        pr = #spawned_p,
        pac = cfg.mod_enabled and cfg.pacify_all_enemies and T("st.on") or T("st.off"),
    })
    set_text_cached(panels.p5, w.s5, clip_str(a_msg, 240))
    set_text_cached(panels.p5, w.route_lbl, clip_str(arena.route_msg, 240))
    set_text_cached(panels.p5, w.spawn_lbl, clip_str(arena.spawner_msg, 240))
    set_text_cached(panels.p5, w.prop_lbl, clip_str(arena.prop_msg, 240))
end

local function stop_vortex(unloading)
    rt_obs.vortex_active = false
    rt_obs.vortex_last_n = 0
    rt_obs.vortex_err_logged = false
    if not unloading and w.vortex and panels.p2 then
        panels.p2:set_value(w.vortex, false)
    end
end

local function log_lua_msg(msg)
    if bsx and bsx.log then
        pcall(bsx.log, "havok_physics_ragdoll_blood: " .. tostring(msg))
    end
end

local function log_apply_err(section_name, err)
    if not err then return end
    log_lua_msg(string.format("%s error -> %s", tostring(section_name), tostring(err)))
end

local function revert_all_to_vanilla(unloading)
    stop_vortex(unloading)
    if game.blood and game.blood.clear_spawned_blood then
        pcall(game.blood.clear_spawned_blood)
    end
    if game.blood and game.blood.clean_player_blood then
        pcall(game.blood.clean_player_blood)
    end
    if game.blood and game.blood.reset then
        local ok_b, res_b, err_b = pcall(game.blood.reset)
        if not ok_b then
            log_apply_err("blood.reset", res_b)
        elseif res_b == false then
            log_apply_err("blood.reset", err_b)
        end
    end
    if game.physics and game.physics.reset then
        local ok_p, res_p, err_p = pcall(game.physics.reset)
        if not ok_p then
            log_apply_err("physics.reset", res_p)
        elseif res_p == false then
            log_apply_err("physics.reset", err_p)
        end
    end
    if game.world and game.world.set_pacify_enemies then
        local ok_w, res_w, err_w = pcall(game.world.set_pacify_enemies, false)
        if not ok_w then
            log_apply_err("world.set_pacify_enemies(false)", res_w)
        elseif res_w == false then
            log_apply_err("world.set_pacify_enemies(false)", err_w)
        end
    end
end

local function apply_all()
    if rt_obs.last_applied_mod_enabled ~= cfg.mod_enabled then
        rt_obs.last_applied_mod_enabled = cfg.mod_enabled
        log_lua_msg("mod_enabled -> " .. (cfg.mod_enabled and "ON (reapplying settings)" or "OFF (reverted to vanilla)"))
    end
    if not cfg.mod_enabled then
        prof_ui.apply_error = nil
        revert_all_to_vanilla()
        refresh_status({ key = "m.mod_off" })
        return false, T("m.mod_off")
    end
    if is_read_only() then
        prof_ui.apply_error = T("m.ro")
        refresh_status({ key = "m.ro" })
        return false, T("m.ro")
    end
    local err_msg = nil
    local ok, err = game.blood.set_settings({
        decal_lifetime_scale = cfg.decal_lifetime,
        decal_fade_scale = cfg.decal_fade,
        max_body_decals = math.floor(cfg.max_body_decals + 0.5),
        multi_hit_blood_count = math.floor(cfg.multi_hit_blood_count + 0.5),
        wetness_duration_scale = cfg.wetness_duration,
        player_attacker_spatter = cfg.player_attacker_spatter,
        player_spatter_intensity = cfg.player_spatter_intensity,
        player_blood_duration_sec = cfg.player_blood_duration_sec,
        unlimited_blood_pools = cfg.unlimited_blood_pools,
        spawn_hit_blood_pools = cfg.spawn_hit_blood_pools,
        spawned_blood_scale = cfg.spawned_blood_scale,
        corpse_bleed_pools = cfg.corpse_bleed_pools,
        arterial_spray_bursts = cfg.arterial_spray_bursts,
        bloody_footprints = cfg.bloody_footprints,
        max_spawned_blood_pools = math.floor(cfg.max_spawned_blood_pools + 0.5),
        weapon_blood_lifetime_scale = cfg.weapon_blood_lifetime_scale,
        weapon_blood_opacity_scale = cfg.weapon_blood_opacity_scale,
        pool_scale = cfg.pool_scale,
        pool_lifetime_scale = cfg.pool_lifetime,
        splatter_scale = cfg.splatter_scale,
        splatter_lifetime_scale = cfg.splatter_lifetime,
        droplet_count_scale = cfg.droplet_count,
        spray_velocity_scale = cfg.spray_velocity,
        gravity_scale = cfg.blood_gravity,
        sim_speed_scale = cfg.blood_sim_speed,
        opacity_scale = cfg.blood_opacity,
        decal_all_surfaces = cfg.decal_all_surfaces,
        player_only = cfg.player_only,
        npc_only = cfg.npc_only,
        crisp_blood_decals = cfg.crisp_blood_decals,
        body_blood_scale = cfg.body_blood_scale,
        body_wet_gloss = snap_optional(cfg.body_wet_gloss, 0.0),
        body_stain_opacity = snap_optional(cfg.body_stain_opacity, 0.2),
        body_slope_sharpness = snap_optional(cfg.body_slope_sharpness, 0.0),
        blood_tint_r = snap_optional(cfg.blood_tint_r, 0.05),
        blood_tint_g = snap_optional(cfg.blood_tint_g, 0.05),
        blood_tint_b = snap_optional(cfg.blood_tint_b, 0.05),
    })
    if not ok then
        log_apply_err("blood.set_settings", err)
        err_msg = err
    end

    ok, err = game.physics.set_destruction({
        persistent = cfg.persistent_destruction,
        full_physics_debris = cfg.full_physics_debris,
        one_hit_destroy = cfg.one_hit_destroy,
        unlock_disabled_destructibles = math.floor(cfg.unlock_disabled_destructibles + 0.5),
        destruction_damage_scale = cfg.destruction_damage_scale,
        lifetime_scale = cfg.destruction_lifetime,
        max_pieces = math.floor(cfg.destruction_max_pieces + 0.5),
        debris_fade_scale = cfg.debris_fade,
        distance_scale = cfg.destruction_distance,
        fragility = math.floor(cfg.destruction_fragility + 0.5),
        easy_shatter = cfg.easy_shatter,
        chain_reaction_scale = cfg.chain_reaction_scale,
        contact_break_scale = cfg.contact_break_scale,
        debris_no_cull = cfg.debris_no_cull,
        debris_scatter_scale = cfg.debris_scatter_scale,
        debris_gravity_factor = cfg.debris_gravity,
        debris_linear_damping = snap_optional(cfg.debris_lin_damp, 0.0),
        debris_angular_damping = snap_optional(cfg.debris_ang_damp, 0.0),
        debris_mass = snap_optional(cfg.debris_mass, 0.5),
        debris_density = snap_optional(cfg.debris_density, 0.01),
        debris_restitution = snap_optional(cfg.debris_restitution, 0.0),
        debris_friction = snap_optional(cfg.debris_friction, 0.0),
        debris_max_linear_speed = snap_optional(cfg.debris_max_linear_speed, 1.0),
        debris_max_angular_speed = snap_optional(cfg.debris_max_angular_speed, 1.0),
        world_gravity_scale = cfg.world_gravity,
    })
    if not ok then
        log_apply_err("physics.set_destruction", err)
        if not err_msg then err_msg = err end
    end

    if game.physics.set_npc_collision then
        ok, err = game.physics.set_npc_collision(cfg.npc_collision)
        if not ok then
            log_apply_err("physics.set_npc_collision", err)
            if not err_msg then err_msg = err end
        end
    elseif not err_msg then
        err_msg = mutator_missing_msg("physics.set_npc_collision")
    end

    if game.physics.set_ragdoll_tuning then
        ok, err = game.physics.set_ragdoll_tuning({
            impulse_scale = cfg.ragdoll_impulse,
            horizontal_scale = cfg.ragdoll_horizontal,
            upward_lift = cfg.ragdoll_lift,
            velocity_scale = cfg.ragdoll_velocity,
            transition_scale = cfg.ragdoll_transition,
            instant_free_fall = cfg.instant_free_fall,
            motor_stiffness = cfg.motor_stiffness,
            motor_tau_scale = cfg.motor_tau_scale,
            motor_damping_scale = cfg.motor_damping_scale,
            motor_max_force_scale = cfg.motor_max_force_scale,
            hierarchy_gain_scale = cfg.hierarchy_gain_scale,
            impulse_mode = cfg.impulse_mode,
            directional_falloff = snap_optional(cfg.directional_falloff, 0.0),
            point_falloff = snap_optional(cfg.point_falloff, 0.0),
            never_freeze = cfg.never_freeze,
            unclamp_speed = cfg.unclamp_speed,
            death_launch_scale = cfg.death_launch,
            gravity_factor = cfg.ragdoll_gravity,
            linear_damping = snap_optional(cfg.ragdoll_lin_damp, 0.0),
            angular_damping = snap_optional(cfg.ragdoll_ang_damp, 0.0),
            corpse_lifetime_sec = cfg.corpse_lifetime,
            max_dead_bodies = math.floor(cfg.max_dead_bodies + 0.5),
            corpse_piling = cfg.corpse_piling,
            debris_hits_ragdolls = cfg.debris_hits_ragdolls,
            debris_hits_npcs = cfg.debris_hits_npcs,
            corpses_hit_npcs = cfg.corpses_hit_npcs,
            bowling_trip_threshold = cfg.bowling_trip_threshold,
            frame0_death_ragdoll = cfg.frame0_death_ragdoll,
            no_kill_animations = cfg.no_kill_animations,
            bypass_fatal_bleedout = cfg.bypass_fatal_bleedout,
            suppress_kill_slowmo = cfg.suppress_kill_slowmo,
            suppress_finisher_camera = cfg.suppress_finisher_camera,
            reduce_hit_reactions = cfg.reduce_hit_reactions,
            hit_reaction_duration_scale = cfg.hit_reaction_duration_scale,
            hit_pushback_scale = cfg.hit_pushback_scale,
            disable_finisher_grabs = cfg.disable_finisher_grabs,
            finisher_hp_threshold = cfg.finisher_hp_threshold,
            player_hitstop_scale = cfg.player_hitstop_scale,
            npc_hitstop_scale = cfg.npc_hitstop_scale,
            player_attack_anim_speed = cfg.player_attack_anim_speed,
            player_recovery_speed = cfg.player_recovery_speed,
            npc_hit_reaction_speed = cfg.npc_hit_reaction_speed,
            attack_cancel_window_scale = cfg.attack_cancel_window_scale,
            suppress_combat_camera_lock = cfg.suppress_combat_camera_lock,
            suppress_forced_attack_rotation = cfg.suppress_forced_attack_rotation,
            hit_flinch_enabled = cfg.hit_flinch_enabled,
            hit_flinch_preset = cfg.hit_flinch_preset,
            hit_flinch_duration = cfg.hit_flinch_duration,
            hit_flinch_stiffness = cfg.hit_flinch_stiffness,
            hit_flinch_impulse = cfg.hit_flinch_impulse,
            hit_flinch_cooldown = cfg.hit_flinch_cooldown,
            heavy_hit_trips = cfg.heavy_hit_trips,
            heavy_hit_min_damage = cfg.heavy_hit_min_damage,
            heavy_hit_chance = cfg.heavy_hit_chance,
            heavy_hit_cooldown = cfg.heavy_hit_cooldown,
            heavy_hit_impulse = cfg.heavy_hit_impulse,
            sprint_bump_trips = cfg.sprint_bump_trips,
            sprint_bump_target = cfg.sprint_bump_target,
            sprint_bump_min_speed = cfg.sprint_bump_min_speed,
            sprint_bump_cooldown = cfg.sprint_bump_cooldown,
            sprint_bump_impulse = cfg.sprint_bump_impulse,
        })
        if not ok then
            log_apply_err("physics.set_ragdoll_tuning", err)
            if not err_msg then err_msg = err end
        end
    elseif not err_msg then
        err_msg = mutator_missing_msg("physics.set_ragdoll_tuning")
    end

    if game.world.set_pacify_enemies then
        ok, err = game.world.set_pacify_enemies(cfg.pacify_all_enemies)
        if not ok then
            log_apply_err("world.set_pacify_enemies", err)
            if not err_msg then err_msg = err end
        end
    end
    prof_ui.apply_error = err_msg
    refresh_status(err_msg)
    return err_msg == nil, err_msg
end

local function reset_combat_cfg_to(t)
    t.frame0_death_ragdoll = false
    t.no_kill_animations = false
    t.bypass_fatal_bleedout = false
    t.suppress_kill_slowmo = 0
    t.suppress_finisher_camera = 0
    t.reduce_hit_reactions = 0
    t.hit_reaction_duration_scale = 1.0
    t.hit_pushback_scale = 1.0
    t.disable_finisher_grabs = 0
    t.finisher_hp_threshold = 0.25
    t.player_hitstop_scale = 1.0
    t.npc_hitstop_scale = 1.0
    t.player_attack_anim_speed = 1.0
    t.player_recovery_speed = 1.0
    t.npc_hit_reaction_speed = 1.0
    t.attack_cancel_window_scale = 1.0
    t.suppress_combat_camera_lock = false
    t.suppress_forced_attack_rotation = false
    t.hit_flinch_enabled = false
    t.hit_flinch_preset = 7
    t.hit_flinch_duration = 0.28
    t.hit_flinch_stiffness = 0.45
    t.hit_flinch_impulse = 2.5
    t.hit_flinch_cooldown = 0.35
    t.heavy_hit_trips = false
    t.heavy_hit_min_damage = 40.0
    t.heavy_hit_chance = 0.35
    t.heavy_hit_cooldown = 3.0
    t.heavy_hit_impulse = 4.5
    t.sprint_bump_trips = false
    t.sprint_bump_target = 0
    t.sprint_bump_min_speed = 5.2
    t.sprint_bump_cooldown = 3.0
    t.sprint_bump_impulse = 5.0
end

local function reset_ragdoll_to_vanilla_to(t)
    t.instant_free_fall = false
    t.motor_stiffness = 1.0
    t.motor_tau_scale = 1.0
    t.motor_damping_scale = 1.0
    t.motor_max_force_scale = 1.0
    t.hierarchy_gain_scale = 1.0
    t.impulse_mode = 0
    t.directional_falloff = -1.0
    t.point_falloff = -1.0
    t.never_freeze = false
    t.unclamp_speed = false
    t.death_launch = 1.0
    t.ragdoll_gravity = 1.0
    t.ragdoll_lin_damp = -1.0
    t.ragdoll_ang_damp = -1.0
    t.ragdoll_impulse = 1.0
    t.ragdoll_horizontal = 1.0
    t.ragdoll_lift = 0.0
    t.ragdoll_velocity = 1.0
    t.ragdoll_transition = 1.0
    t.corpse_lifetime = 10.0
    t.max_dead_bodies = 30
    t.corpse_piling = false
    t.debris_hits_ragdolls = false
    t.debris_hits_npcs = false
    t.corpses_hit_npcs = false
    t.bowling_trip_threshold = 0.0
end

local function apply_vanilla_defaults_to(t)
    t.decal_lifetime = 1.0
    t.decal_fade = 1.0
    t.max_body_decals = 6
    t.multi_hit_blood_count = 3
    t.wetness_duration = 1.0
    t.player_attacker_spatter = false
    t.player_spatter_intensity = 1.0
    t.player_blood_duration_sec = 90.0
    t.unlimited_blood_pools = false
    t.spawn_hit_blood_pools = false
    t.spawned_blood_scale = 1.0
    t.corpse_bleed_pools = false
    t.arterial_spray_bursts = false
    t.bloody_footprints = false
    t.max_spawned_blood_pools = 128
    t.weapon_blood_lifetime_scale = 1.0
    t.weapon_blood_opacity_scale = 1.0
    t.pool_scale = 1.0
    t.pool_lifetime = 1.0
    t.splatter_scale = 1.0
    t.splatter_lifetime = 1.0
    t.droplet_count = 1.0
    t.spray_velocity = 1.0
    t.blood_gravity = 1.0
    t.blood_sim_speed = 1.0
    t.blood_opacity = 1.0
    t.decal_all_surfaces = false
    t.player_only = false
    t.npc_only = false
    t.crisp_blood_decals = false
    t.body_blood_scale = 1.0
    t.body_wet_gloss = -1.0
    t.body_stain_opacity = -1.0
    t.body_slope_sharpness = -1.0
    t.blood_tint_r = -1.0
    t.blood_tint_g = -1.0
    t.blood_tint_b = -1.0
    t.persistent_destruction = false
    t.full_physics_debris = false
    t.one_hit_destroy = false
    t.unlock_disabled_destructibles = 0
    t.destruction_damage_scale = 1.0
    t.destruction_lifetime = 1.0
    t.debris_fade = 1.0
    t.destruction_distance = 1.0
    t.destruction_max_pieces = 100000
    t.destruction_fragility = 0
    t.easy_shatter = false
    t.chain_reaction_scale = 1.0
    t.contact_break_scale = 1.0
    t.debris_no_cull = false
    t.debris_scatter_scale = 1.0
    t.debris_gravity = 1.0
    t.debris_lin_damp = -1.0
    t.debris_ang_damp = -1.0
    t.debris_mass = -1.0
    t.debris_density = -1.0
    t.debris_restitution = -1.0
    t.debris_friction = -1.0
    t.debris_max_linear_speed = -1.0
    t.debris_max_angular_speed = -1.0
    t.world_gravity = 1.0
    t.npc_collision = true
    t.pacify_all_enemies = false
    reset_ragdoll_to_vanilla_to(t)
    reset_combat_cfg_to(t)
end

local function reset_ragdoll_to_vanilla_cfg()
    reset_ragdoll_to_vanilla_to(cfg)
end

local function reset_all_to_vanilla_cfg()
    apply_vanilla_defaults_to(cfg)
end

local function sync_widgets()
    ui_blood.sync(ctx)
    ui_destruction.sync(ctx)
    ui_ragdoll.sync(ctx)
    ui_combat.sync(ctx)
    ui_arena.sync(ctx)
    ui_profiles.sync(ctx)
end

local function apply_preset(fields, msg)
    cfg.mod_enabled = true
    for k, v in pairs(fields) do cfg[k] = v end
    local ok = apply_all()
    sync_widgets()
    if ok then refresh_status(msg) end
end

local function reset_all_vanilla()
    reset_all_to_vanilla_cfg()
    revert_all_to_vanilla()
    profiles.set_active_id(nil)
    prof_ui.apply_error = nil
    prof_ui.feedback_spec = { key = "m.rst_all_fb" }
    prof_ui.feedback = T("m.rst_all_fb")
    sync_widgets()
    if ctx and ctx.sync_profile_views then
        ctx.sync_profile_views(false)
    end
    refresh_status({ key = "m.rst_all" })
end

-- NPC Ragdoll, Bone Whip & Living Fall Test Helpers
local function collect_nearby_npcs(radius)
    local out = {}
    local ok_list, nearby = pcall(game.actors.nearby, radius or 25.0, 32)
    if ok_list and type(nearby) == "table" then
        for i = 1, #nearby do
            local a = nearby[i]
            if a and not a.controlled and not a.dead and a.key and a.kind ~= "child" then
                out[#out + 1] = a
            end
        end
    end
    return out
end

local function direction_away_from_player(actor)
    local dx, dz = 1.0, 0.0
    local ppos = get_player_pos_safe()
    if ppos and ppos.x and ppos.z and actor and actor.x and actor.z then
        local vx = actor.x - ppos.x
        local vz = actor.z - ppos.z
        local len = math.sqrt(vx * vx + vz * vz)
        if len > 1e-4 then
            dx = vx / len
            dz = vz / len
        end
    end
    return dx, dz
end

local function trigger_nearest_npc_ragdoll(preset_arg, dur_sec, label, whip_opts, label_key)
    if not (game.physics and game.physics.trigger_ragdoll) then
        refresh_status(mutator_missing_spec("trigger_ragdoll"))
        return
    end
    local npcs = collect_nearby_npcs(25.0)
    if #npcs == 0 then
        refresh_status({ key = "m.no_npc" })
        return
    end
    local ok, err = false, T("m.no_rag")
    local hit_key = nil
    local hit_actor = nil
    for i = 1, #npcs do
        local a = npcs[i]
        local k = a.key
        local try_ok, try_err = game.physics.trigger_ragdoll(preset_arg, k, dur_sec)
        if try_ok then
            ok = true
            err = nil
            hit_key = k
            hit_actor = a
            rt_obs.last_ragdolled_npc_key = k
            break
        elseif try_err and not string.find(tostring(try_err), "unavailable", 1, true) then
            ok = false
            err = try_err
            hit_key = k
            hit_actor = a
            break
        end
    end
    local imp_note = ""
    local imp_var = ""
    if ok and whip_opts and game.physics.apply_bone_impulse then
        local dx, dz = direction_away_from_player(hit_actor)
        local bone = whip_opts.bone or "head"
        local mag = whip_opts.mag or 45.0
        local dy = whip_opts.dy or 0.25
        local spinless = (cfg.impulse_mode == 2)
        local imp_ok, imp_err = game.physics.apply_bone_impulse(
            hit_key, bone, dx, dy, dz, mag, { spinless = spinless })
        imp_note = string.format(" (impulse %s=%.0f: %s)", bone, mag, imp_ok and "ok" or tostring(imp_err))
        imp_var = imp_ok and { _key = "m.whip_ok" } or { _key = "m.whip_err", _vars = { err = tostring(imp_err) } }
        if bsx.after and whip_opts.followup_bone and whip_opts.followup_mag then
            local fkey = hit_key
            local fbone = whip_opts.followup_bone
            local fmag = whip_opts.followup_mag
            bsx.after(45, function()
                if game.physics.apply_bone_impulse then
                    local fok, ferr = pcall(game.physics.apply_bone_impulse, fkey, fbone, dx, dy, dz, fmag, { spinless = spinless })
                    if bsx.log and (not fok) then
                        bsx.log("havok_physics_ragdoll_blood: followup impulse err -> " .. tostring(ferr))
                    end
                end
            end)
        end
    end
    if bsx.log then
        bsx.log(string.format("havok_physics_ragdoll_blood: %s %s -> %s%s",
            label, tostring(hit_key or npcs[1].key), ok and "ok" or tostring(err), imp_note))
    end
    local lbl_var = label_key and { _key = label_key, _fb = label } or label
    if ok then
        refresh_status({ key = "m.npc_ok", vars = { label = lbl_var, key = hit_key, whip = imp_var } })
    else
        refresh_status({ key = "m.act_err", vars = { label = lbl_var, err = tostring(err) } })
    end
end

local function stand_up_nearest_npc()
    if not (game.physics and game.physics.trigger_ragdoll) then
        refresh_status(mutator_missing_spec("trigger_ragdoll"))
        return
    end
    local ok, err = false, nil
    local hit_key = nil
    if rt_obs.last_ragdolled_npc_key then
        local try_ok, try_err = game.physics.trigger_ragdoll("off", rt_obs.last_ragdolled_npc_key)
        if try_ok then
            ok = true
            hit_key = rt_obs.last_ragdolled_npc_key
            rt_obs.last_ragdolled_npc_key = nil
        else
            err = try_err
        end
    end
    if not ok then
        local npcs = collect_nearby_npcs(25.0)
        if #npcs == 0 then
            refresh_status({ key = "m.no_npc" })
            return
        end
        err = err or T("m.no_rag")
        for i = 1, #npcs do
            local k = npcs[i].key
            local try_ok, try_err = game.physics.trigger_ragdoll("off", k)
            if try_ok then
                ok = true
                err = nil
                hit_key = k
                if rt_obs.last_ragdolled_npc_key == k then rt_obs.last_ragdolled_npc_key = nil end
                break
            elseif try_err and not string.find(tostring(try_err), "unavailable", 1, true) then
                err = try_err
                hit_key = k
                break
            end
        end
    end
    if bsx.log then
        bsx.log(string.format("havok_physics_ragdoll_blood: Stand Up NPC %s -> %s",
            tostring(hit_key), ok and "ok" or tostring(err)))
    end
    if ok then
        refresh_status({ key = "m.stood_npc", vars = { key = hit_key } })
    else
        refresh_status({ key = "m.stand_err", vars = { err = tostring(err) } })
    end
end

local function blast_nearby_npcs()
    if not (game.physics and game.physics.blast_ragdolls) then
        refresh_status(mutator_missing_spec("blast_ragdolls"))
        return
    end
    local pos = get_player_pos_safe()
    if not pos or not pos.x then
        refresh_status({ key = "m.no_pos" })
        return
    end
    local npcs = collect_nearby_npcs(18.0)
    if game.physics.trigger_ragdoll then
        for i = 1, #npcs do
            pcall(game.physics.trigger_ragdoll, "dynamic", npcs[i].key)
        end
    end
    local n, err = game.physics.blast_ragdolls(pos.x, pos.y, pos.z, 18.0, 35.0, 18.0)
    if bsx.log then
        bsx.log(string.format("havok_physics_ragdoll_blood: Blast Nearby NPCs -> n=%s err=%s", tostring(n), tostring(err)))
    end
    if n then
        refresh_status({ key = "m.blasted", vars = { n = n } })
    else
        refresh_status({ key = "m.blast_err", vars = { err = tostring(err) } })
    end
end

local function test_head_limb_whip()
    if not (game.physics and game.physics.apply_bone_impulse) then
        refresh_status(mutator_missing_spec("apply_bone_impulse"))
        return
    end
    local target_key = rt_obs.last_ragdolled_npc_key
    if not target_key then
        local npcs = collect_nearby_npcs(25.0)
        if #npcs > 0 then
            target_key = npcs[1].key
            if game.physics.trigger_ragdoll then
                pcall(game.physics.trigger_ragdoll, "upper_additive_pulse", target_key, 0.65)
            end
            rt_obs.last_ragdolled_npc_key = target_key
        end
    end
    local ok, err = game.physics.apply_bone_impulse(target_key, "head", 1.0, 0.35, 0.0, 45.0, {
        spinless = (cfg.impulse_mode == 2),
    })
    if ok then
        local tgt = target_key and tostring(target_key) or { _key = "m.player" }
        refresh_status({ key = "m.whip_app", vars = { target = tgt } })
    else
        refresh_status({ key = "m.whip_fail", vars = { err = tostring(err) } })
    end
end

local function is_fall_actor_rejection(err)
    if not err then return false end
    local s = tostring(err)
    return string.find(s, "rejected", 1, true) ~= nil
        or string.find(s, "unavailable", 1, true) ~= nil
        or string.find(s, "already falling", 1, true) ~= nil
        or string.find(s, "mounted", 1, true) ~= nil
        or string.find(s, "dead or fatal", 1, true) ~= nil
        or string.find(s, "grab/catch", 1, true) ~= nil
end

local function trigger_nearest_npc_fall()
    if not (game.physics and game.physics.trigger_fall) then
        refresh_status(mutator_missing_spec("trigger_fall"))
        return
    end
    local npcs = collect_nearby_npcs(25.0)
    if #npcs == 0 then
        refresh_status({ key = "m.no_npc" })
        return
    end
    local ok, err = false, T("m.no_fall")
    local hit_key = nil
    for i = 1, #npcs do
        local a = npcs[i]
        local k = a.key
        local dx, dz = direction_away_from_player(a)
        local try_ok, try_err = game.physics.trigger_fall(k, {
            ix = dx * 4.5,
            iy = 2.2,
            iz = dz * 4.5,
            cliff_fall = true,
        })
        if try_ok then
            ok = true
            err = nil
            hit_key = k
            break
        elseif not is_fall_actor_rejection(try_err) then
            ok = false
            err = try_err
            hit_key = k
            break
        else
            err = try_err
        end
    end
    local display_key = hit_key or npcs[1].key
    if bsx.log then
        bsx.log(string.format("havok_physics_ragdoll_blood: Trip / Fall NPC %s -> %s",
            tostring(display_key), ok and "ok" or tostring(err)))
    end
    if ok then
        refresh_status({ key = "m.tripped", vars = { key = display_key } })
    else
        refresh_status({ key = "m.trip_err", vars = { err = tostring(err) } })
    end
end

ctx = {
    cfg = cfg,
    P = P,
    T = T,
    profiles = profiles,
    prof_ui = prof_ui,
    w = w,
    arena = arena,
    rt_obs = rt_obs,
    panels = panels,
    clip_str = clip_str,
    set_text_cached = set_text_cached,
    is_read_only = is_read_only,
    mutator_missing_spec = mutator_missing_spec,
    mutator_missing_msg = mutator_missing_msg,
    render_spec = render_spec,
    set_arena_msg = set_arena_msg,
    profile_display_name = profile_display_name,
    profile_display_notes = profile_display_notes,
    snap_optional = snap_optional,
    flinch_preset_to_index = flinch_preset_to_index,
    get_player_pos_safe = get_player_pos_safe,
    refresh_status = refresh_status,
    stop_vortex = stop_vortex,
    apply_all = apply_all,
    sync_widgets = sync_widgets,
    apply_preset = apply_preset,
    reset_all_vanilla = reset_all_vanilla,
    reset_ragdoll_to_vanilla_cfg = reset_ragdoll_to_vanilla_cfg,
    trigger_nearest_npc_ragdoll = trigger_nearest_npc_ragdoll,
    stand_up_nearest_npc = stand_up_nearest_npc,
    blast_nearby_npcs = blast_nearby_npcs,
    test_head_limb_whip = test_head_limb_whip,
    trigger_nearest_npc_fall = trigger_nearest_npc_fall,
}

-- Initialize profile store and apply startup auto-load profile before building panels.
local vanilla_cfg = {}
apply_vanilla_defaults_to(vanilla_cfg)
profiles.init(vanilla_cfg, P.builtin_profiles, P.BUILTIN_REVISION)

local startup_id = profiles.get_startup_id()
if startup_id then
    local sp = profiles.load_profile(startup_id, cfg)
    if sp then
        cfg.mod_enabled = true
        prof_ui.selected_id = sp.id
        local pname_var = { _pid = sp.id, _fb = sp.name }
        prof_ui.feedback_spec = { key = "p.fb_start", vars = { name = pname_var } }
        prof_ui.feedback = render_spec(prof_ui.feedback_spec)
        rt_obs.last_action_spec = { key = "m.start_act", vars = { name = pname_var } }
        rt_obs.last_action_msg = render_spec(rt_obs.last_action_spec)
        rt_obs.last_action_frames = 180
        if bsx.log then
            bsx.log("havok_physics_ragdoll_blood: auto-loaded startup profile '" .. sp.name .. "' (" .. sp.id .. ")")
        end
    end
end
if not prof_ui.selected_id then
    local init_list = profiles.list()
    if #init_list > 0 then
        prof_ui.selected_id = init_list[1].id
    end
end

ui_profiles.attach_controller(ctx)

local function rebuild_ui(is_lang_change)
    rt_obs.last_texts = {}
    for k in pairs(w) do
        w[k] = nil
    end
    render_arena_msgs()
    if ctx.render_profile_feedback then
        ctx.render_profile_feedback()
    end
    ui_blood.build(ctx)
    ui_destruction.build(ctx)
    ui_ragdoll.build(ctx)
    ui_combat.build(ctx)
    ui_arena.build(ctx)
    ui_profiles.build(ctx)
    ctx.update_profile_status_labels()
    if is_lang_change and rt_obs.world_ready then
        refresh_status()
    end
end

rebuild_ui(false)

bsx.on("language_changed", function()
    rebuild_ui(true)
end)

local function on_world_ready()
    rt_obs.world_ready = true
    local ok, err = apply_all()
    if not ok and cfg.mod_enabled and profiles.get_active_id() then
        ctx.set_profile_feedback({ key = "p.ld_e", vars = { err = err } }, false)
    end
end
bsx.on("world_ready", on_world_ready)

local function leave_world()
    rt_obs.world_ready = false
    rt_obs.frame_counter = 0
    if rt_obs.vortex_active then stop_vortex() end
    rt_obs.last_ragdolled_npc_key = nil
    arena.route_gen = arena.route_gen + 1
    arena.route_busy = false
    arena.return_point = nil
    set_arena_msg("route", { key = "a.r_rdy" })
end

bsx.on("title_screen", leave_world)
bsx.on("load_request", leave_world)
bsx.on("save_load", leave_world)

bsx.on("frame", function()
    if rt_obs.world_ready and cfg.mod_enabled and rt_obs.vortex_active and game.physics.vortex_step then
        local ok, n_or_err, err2 = pcall(game.physics.vortex_step, 16.0, 18.0, 22.0, 5.0, { max_vel = 42.0 })
        if ok and type(n_or_err) == "number" then
            rt_obs.vortex_last_n = n_or_err
            rt_obs.vortex_err_logged = false
        else
            rt_obs.vortex_last_n = 0
            local verr = ok and tostring(err2 or n_or_err) or tostring(n_or_err)
            if not rt_obs.vortex_err_logged then
                rt_obs.vortex_err_logged = true
                if bsx.log then
                    bsx.log("havok_physics_ragdoll_blood: vortex_step error -> " .. verr)
                end
                refresh_status({ key = "m.vort_err", vars = { err = verr } })
            end
        end
    end
    if rt_obs.last_action_frames > 0 then
        rt_obs.last_action_frames = rt_obs.last_action_frames - 1
        if rt_obs.last_action_frames == 0 then
            rt_obs.last_action_msg = nil
            rt_obs.last_action_spec = nil
        end
    end
    if rt_obs.world_ready then
        rt_obs.frame_counter = rt_obs.frame_counter + 1
        if rt_obs.frame_counter >= 30 then
            rt_obs.frame_counter = 0
            refresh_status(nil, true)
        end
    end
end)

local ps = game.player_state and game.player_state()
if ps and ps.world_ready then
    on_world_ready()
end

function on_unload()
    arena.route_gen = arena.route_gen + 1
    arena.route_busy = false
    if game.world and game.world.clear_spawned_props then
        pcall(game.world.clear_spawned_props)
    end
    -- Panel writes are refused once the host starts stopping this script.
    revert_all_to_vanilla(true)
end
