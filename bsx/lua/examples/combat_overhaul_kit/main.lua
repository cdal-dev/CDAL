-- Combat Overhaul Kit (BSX Lua API 8 flagship example)
-- Demonstrates combat scalars, hitstop, reactive combat events, stat lookup,
-- regen tuning, buff/groggy observation, and overlay panel controls.

local T = bsx.i18n.load()

local function trim_utf8(text, max_bytes, ellipsis)
    local s = tostring(text or ""):gsub("[%z\1-\31]", " ")
    if #s <= max_bytes then return s end
    local suf = ellipsis or "..."
    local cap = math.max(1, max_bytes - #suf)
    while cap > 1 do
        local b = string.byte(s, cap + 1)
        if not b or b < 0x80 or b >= 0xC0 then break end
        cap = cap - 1
    end
    return string.sub(s, 1, cap) .. suf
end

local function clamp_text(text)
    return trim_utf8(text, 127, "...")
end

local S = "CombatOverhaulKit"
local cfg = {
    enabled          = bsx.config.bool(S, "Enabled", true),
    attack_speed     = bsx.config.float(S, "AttackSpeed", 1.15),
    action_speed     = bsx.config.float(S, "ActionSpeed", 1.10),
    move_speed_stat  = bsx.config.float(S, "MoveSpeedStat", 1.05),
    damage_dealt     = bsx.config.float(S, "DamageDealt", 1.15),
    damage_taken     = bsx.config.float(S, "DamageTaken", 0.90),
    knockback_scale  = bsx.config.float(S, "KnockbackScale", 1.25),
    life_steal       = bsx.config.float(S, "LifeSteal", 0.05),
    groggy_scale     = bsx.config.float(S, "GroggyScale", 1.25),
    hp_regen         = bsx.config.float(S, "HpRegenScale", 1.25),
    stam_regen       = bsx.config.float(S, "StaminaRegenScale", 1.35),
    mp_regen         = bsx.config.float(S, "MpRegenScale", 1.25),
    hitstop_on_hit   = bsx.config.bool(S, "HitstopOnHit", false),
    hitstop_ms       = math.floor(bsx.config.float(S, "HitstopMs", 35)),
    hitstop_scale    = bsx.config.float(S, "HitstopScale", 0.15),
    kill_audio_event = bsx.config.string(S, "KillAudioEvent", ""),
}

local VANILLA = {
    attack_speed    = 1.0,
    action_speed    = 1.0,
    move_speed_stat = 1.0,
    damage_dealt    = 1.0,
    damage_taken    = 1.0,
    knockback_scale = 1.0,
    life_steal      = 0.0,
    groggy_scale    = 1.0,
    hp_regen        = 1.0,
    stam_regen      = 1.0,
    mp_regen        = 1.0,
}

local stats = {
    hits = 0,
    kills = 0,
    just_guards = 0,
    just_dodges = 0,
    groggy_triggers = 0,
    buffs_applied = 0,
    buffs_removed = 0,
    last_hitstop = 0,
    applied_changes = false,
}

local cfg_dirty = false
local labels_dirty = false
local has_refreshed = false

local function flush_settings()
    if not cfg_dirty then return end
    cfg_dirty = false
    if bsx.config and bsx.config.save then
        pcall(bsx.config.save)
    end
end

local function save_setting(key, val, immediate)
    if not (bsx.config and bsx.config.set) then return end
    bsx.config.set(S, key, val)
    if immediate then
        cfg_dirty = false
        if bsx.config.save then pcall(bsx.config.save) end
    else
        cfg_dirty = true
    end
end

local function save_all_settings()
    if not (bsx.config and bsx.config.set and bsx.config.save) then return end
    bsx.config.set(S, "Enabled", cfg.enabled)
    bsx.config.set(S, "AttackSpeed", cfg.attack_speed)
    bsx.config.set(S, "ActionSpeed", cfg.action_speed)
    bsx.config.set(S, "MoveSpeedStat", cfg.move_speed_stat)
    bsx.config.set(S, "DamageDealt", cfg.damage_dealt)
    bsx.config.set(S, "DamageTaken", cfg.damage_taken)
    bsx.config.set(S, "KnockbackScale", cfg.knockback_scale)
    bsx.config.set(S, "LifeSteal", cfg.life_steal)
    bsx.config.set(S, "GroggyScale", cfg.groggy_scale)
    bsx.config.set(S, "HpRegenScale", cfg.hp_regen)
    bsx.config.set(S, "StaminaRegenScale", cfg.stam_regen)
    bsx.config.set(S, "MpRegenScale", cfg.mp_regen)
    bsx.config.set(S, "HitstopOnHit", cfg.hitstop_on_hit)
    bsx.config.set(S, "HitstopMs", cfg.hitstop_ms)
    bsx.config.set(S, "HitstopScale", cfg.hitstop_scale)
    cfg_dirty = false
    pcall(bsx.config.save)
end

local function is_godmode_zero_damage()
    if game and game.gameplay and game.gameplay.damage_taken then
        local ok, cur = pcall(game.gameplay.damage_taken)
        if ok and type(cur) == "number" and cur <= 1e-4 then
            return true
        end
    end
    return false
end

local function apply_values(vals, skip_damage_taken_zero)
    if not game or not game.combat or not game.combat.set_attack_speed_scale then
        return false
    end
    local ops = {
        { game.combat.set_attack_speed_scale, vals.attack_speed },
        { game.combat.set_action_speed_scale, vals.action_speed },
        { game.combat.set_move_speed_scale, vals.move_speed_stat },
        { game.combat.set_damage_dealt_scale, vals.damage_dealt },
        { game.combat.set_knockback_scale, vals.knockback_scale },
        { game.combat.set_life_steal, vals.life_steal },
        { game.combat.set_groggy_scale, vals.groggy_scale },
        { game.gameplay and game.gameplay.set_hp_regen_scale, vals.hp_regen },
        { game.gameplay and game.gameplay.set_stamina_regen_scale, vals.stam_regen },
        { game.gameplay and game.gameplay.set_mp_regen_scale, vals.mp_regen },
    }
    if not (skip_damage_taken_zero and is_godmode_zero_damage()) then
        ops[#ops + 1] = { game.combat.set_damage_taken_scale, vals.damage_taken }
    end
    local ok_any = false
    for _, item in ipairs(ops) do
        local fn, val = item[1], item[2]
        if fn then
            local ok, res = pcall(fn, val)
            if ok and res == true then
                ok_any = true
            end
        end
    end
    return ok_any
end

local function apply_all()
    if not cfg.enabled then return false end
    local ok_any = apply_values(cfg, true)
    if ok_any then
        stats.applied_changes = true
    end
    return ok_any
end

local function restore_vanilla()
    apply_values(VANILLA, true)
    stats.applied_changes = false
end

local panel = bsx.ui and bsx.ui.panel and bsx.ui.panel(T("panel.title")) or nil
local status_lbl = nil
local live_speed_lbl = nil
local telemetry_lbl = nil
local w_sliders = {}
local handles = {}

local function sync_sliders()
    if not panel or not panel.set_value then return end
    if w_sliders.attack_speed then panel:set_value(w_sliders.attack_speed, cfg.attack_speed) end
    if w_sliders.action_speed then panel:set_value(w_sliders.action_speed, cfg.action_speed) end
    if w_sliders.move_speed_stat then panel:set_value(w_sliders.move_speed_stat, cfg.move_speed_stat) end
    if w_sliders.hitstop_on_hit then panel:set_value(w_sliders.hitstop_on_hit, cfg.hitstop_on_hit) end
    if w_sliders.hitstop_ms then panel:set_value(w_sliders.hitstop_ms, cfg.hitstop_ms) end
    if w_sliders.damage_dealt then panel:set_value(w_sliders.damage_dealt, cfg.damage_dealt) end
    if w_sliders.damage_taken then panel:set_value(w_sliders.damage_taken, cfg.damage_taken) end
    if w_sliders.knockback_scale then panel:set_value(w_sliders.knockback_scale, cfg.knockback_scale) end
    if w_sliders.life_steal then panel:set_value(w_sliders.life_steal, cfg.life_steal) end
    if w_sliders.groggy_scale then panel:set_value(w_sliders.groggy_scale, cfg.groggy_scale) end
    if w_sliders.hp_regen then panel:set_value(w_sliders.hp_regen, cfg.hp_regen) end
    if w_sliders.stam_regen then panel:set_value(w_sliders.stam_regen, cfg.stam_regen) end
    if w_sliders.mp_regen then panel:set_value(w_sliders.mp_regen, cfg.mp_regen) end
end

local function reset_defaults()
    cfg.attack_speed = VANILLA.attack_speed
    cfg.action_speed = VANILLA.action_speed
    cfg.move_speed_stat = VANILLA.move_speed_stat
    cfg.damage_dealt = VANILLA.damage_dealt
    cfg.damage_taken = VANILLA.damage_taken
    cfg.knockback_scale = VANILLA.knockback_scale
    cfg.life_steal = VANILLA.life_steal
    cfg.groggy_scale = VANILLA.groggy_scale
    cfg.hp_regen = VANILLA.hp_regen
    cfg.stam_regen = VANILLA.stam_regen
    cfg.mp_regen = VANILLA.mp_regen
    sync_sliders()
    save_all_settings()
    if cfg.enabled then
        apply_all()
    else
        restore_vanilla()
    end
end

local function refresh_labels()
    labels_dirty = false
    has_refreshed = true
    if not panel then return end
    if status_lbl then
        local mode = cfg.enabled
            and (stats.applied_changes and T("status.mode_active") or T("status.mode_ready_fallback"))
            or T("status.mode_paused")
        panel:set_text(status_lbl, clamp_text(T("status.summary", {
            mode = mode,
            hitstop = cfg.hitstop_on_hit and T("state.on") or T("state.off"),
            ms = tostring(cfg.hitstop_ms),
            scale = string.format("%.2f", cfg.hitstop_scale),
        })))
    end
    if live_speed_lbl then
        local atk_cur, mov_cur = nil, nil
        if game and game.actors and game.actors.stat then
            local ok1, st1 = pcall(game.actors.stat, "AttackSpeedRate")
            if ok1 and type(st1) == "table" and type(st1.current) == "number" then
                atk_cur = st1.current / 1000000000.0
            end
            local ok2, st2 = pcall(game.actors.stat, "MoveSpeedRate")
            if ok2 and type(st2) == "table" and type(st2.current) == "number" then
                mov_cur = st2.current / 1000000000.0
            end
        end
        local act_cur = (game and game.combat and game.combat.action_speed_scale) and game.combat.action_speed_scale() or cfg.action_speed
        panel:set_text(live_speed_lbl, clamp_text(T("status.live_speeds", {
            atk = atk_cur and string.format("%.2fx", atk_cur) or "--",
            mov = mov_cur and string.format("%.2fx", mov_cur) or "--",
            anim = string.format("%.2f", tonumber(act_cur) or cfg.action_speed),
        })))
    end
    if telemetry_lbl then
        panel:set_text(telemetry_lbl, clamp_text(T("status.telemetry", {
            hits = stats.hits,
            kills = stats.kills,
            guards = stats.just_guards,
            dodges = stats.just_dodges,
            groggy = stats.groggy_triggers,
            applied = stats.buffs_applied,
            removed = stats.buffs_removed,
        })))
    end
end

local function build_ui()
    if not panel then return end
    w_sliders = {}
    status_lbl = panel:text(clamp_text(T("status.waiting_world")))
    live_speed_lbl = panel:text(clamp_text(T("status.live_speeds", {
        atk = "--",
        mov = "--",
        anim = "1.00",
    })))
    telemetry_lbl = panel:text(clamp_text(T("status.telemetry", {
        hits = stats.hits,
        kills = stats.kills,
        guards = stats.just_guards,
        dodges = stats.just_dodges,
        groggy = stats.groggy_triggers,
        applied = stats.buffs_applied,
        removed = stats.buffs_removed,
    })))
    panel:separator()

    panel:checkbox(T("cb.enable"), cfg.enabled, function(v)
        cfg.enabled = (v == true)
        save_setting("Enabled", cfg.enabled, true)
        if cfg.enabled then apply_all() else restore_vanilla() end
        refresh_labels()
    end)

    if panel:section(T("sec.tempo"), true) then
        panel:text(T("text.tempo_desc"))
        w_sliders.attack_speed = panel:slider(T("slider.attack_speed"), 0.25, 5.0, cfg.attack_speed, function(v)
            cfg.attack_speed = v
            save_setting("AttackSpeed", v)
            if cfg.enabled and game.combat.set_attack_speed_scale then
                local ok, res = pcall(game.combat.set_attack_speed_scale, v)
                if ok and res == true then stats.applied_changes = true end
            end
            refresh_labels()
        end)
        w_sliders.action_speed = panel:slider(T("slider.action_speed"), 0.25, 5.0, cfg.action_speed, function(v)
            cfg.action_speed = v
            save_setting("ActionSpeed", v)
            if cfg.enabled and game.combat.set_action_speed_scale then
                local ok, res = pcall(game.combat.set_action_speed_scale, v)
                if ok and res == true then stats.applied_changes = true end
            end
            refresh_labels()
        end)
        w_sliders.move_speed_stat = panel:slider(T("slider.move_speed"), 0.25, 5.0, cfg.move_speed_stat, function(v)
            cfg.move_speed_stat = v
            save_setting("MoveSpeedStat", v)
            if cfg.enabled and game.combat.set_move_speed_scale then
                local ok, res = pcall(game.combat.set_move_speed_scale, v)
                if ok and res == true then stats.applied_changes = true end
            end
            refresh_labels()
        end)
        w_sliders.hitstop_on_hit = panel:checkbox(T("cb.hitstop"), cfg.hitstop_on_hit, function(v)
            cfg.hitstop_on_hit = (v == true)
            save_setting("HitstopOnHit", cfg.hitstop_on_hit)
            refresh_labels()
        end)
        w_sliders.hitstop_ms = panel:slider(T("slider.hitstop_ms"), 10, 200, cfg.hitstop_ms, function(v)
            cfg.hitstop_ms = math.floor(v)
            save_setting("HitstopMs", cfg.hitstop_ms)
            refresh_labels()
        end)
        panel:end_section()
    end

    if panel:section(T("sec.damage"), false) then
        w_sliders.damage_dealt = panel:slider(T("slider.damage_dealt"), 0.1, 5.0, cfg.damage_dealt, function(v)
            cfg.damage_dealt = v
            save_setting("DamageDealt", v)
            if cfg.enabled and game.combat.set_damage_dealt_scale then
                local ok, res = pcall(game.combat.set_damage_dealt_scale, v)
                if ok and res == true then stats.applied_changes = true end
            end
        end)
        w_sliders.damage_taken = panel:slider(T("slider.damage_taken"), 0.1, 3.0, cfg.damage_taken, function(v)
            cfg.damage_taken = v
            save_setting("DamageTaken", v)
            if cfg.enabled and game.combat.set_damage_taken_scale and not is_godmode_zero_damage() then
                local ok, res = pcall(game.combat.set_damage_taken_scale, v)
                if ok and res == true then stats.applied_changes = true end
            end
        end)
        w_sliders.knockback_scale = panel:slider(T("slider.knockback"), 0.0, 4.0, cfg.knockback_scale, function(v)
            cfg.knockback_scale = v
            save_setting("KnockbackScale", v)
            if cfg.enabled and game.combat.set_knockback_scale then
                local ok, res = pcall(game.combat.set_knockback_scale, v)
                if ok and res == true then stats.applied_changes = true end
            end
        end)
        w_sliders.life_steal = panel:slider(T("slider.life_steal"), 0.0, 0.5, cfg.life_steal, function(v)
            cfg.life_steal = v
            save_setting("LifeSteal", v)
            if cfg.enabled and game.combat.set_life_steal then
                local ok, res = pcall(game.combat.set_life_steal, v)
                if ok and res == true then stats.applied_changes = true end
            end
        end)
        w_sliders.groggy_scale = panel:slider(T("slider.groggy"), 0.1, 5.0, cfg.groggy_scale, function(v)
            cfg.groggy_scale = v
            save_setting("GroggyScale", v)
            if cfg.enabled and game.combat.set_groggy_scale then
                local ok, res = pcall(game.combat.set_groggy_scale, v)
                if ok and res == true then stats.applied_changes = true end
            end
        end)
        panel:end_section()
    end

    if panel:section(T("sec.regen"), false) then
        w_sliders.hp_regen = panel:slider(T("slider.hp_regen"), 0.0, 5.0, cfg.hp_regen, function(v)
            cfg.hp_regen = v
            save_setting("HpRegenScale", v)
            if cfg.enabled and game.gameplay.set_hp_regen_scale then
                local ok, res = pcall(game.gameplay.set_hp_regen_scale, v)
                if ok and res == true then stats.applied_changes = true end
            end
        end)
        w_sliders.stam_regen = panel:slider(T("slider.stam_regen"), 0.0, 5.0, cfg.stam_regen, function(v)
            cfg.stam_regen = v
            save_setting("StaminaRegenScale", v)
            if cfg.enabled and game.gameplay.set_stamina_regen_scale then
                local ok, res = pcall(game.gameplay.set_stamina_regen_scale, v)
                if ok and res == true then stats.applied_changes = true end
            end
        end)
        w_sliders.mp_regen = panel:slider(T("slider.mp_regen"), 0.0, 5.0, cfg.mp_regen, function(v)
            cfg.mp_regen = v
            save_setting("MpRegenScale", v)
            if cfg.enabled and game.gameplay.set_mp_regen_scale then
                local ok, res = pcall(game.gameplay.set_mp_regen_scale, v)
                if ok and res == true then stats.applied_changes = true end
            end
        end)
        panel:end_section()
    end

    panel:separator()
    panel:button(T("btn.defaults"), function()
        reset_defaults()
        refresh_labels()
    end)
    panel:same_line()
    panel:button(T("btn.clear_bonuses"), function()
        if game and game.combat and game.combat.clear_stat_bonuses then
            pcall(game.combat.clear_stat_bonuses)
        end
    end)
end

build_ui()

handles[#handles + 1] = bsx.on("language_changed", function()
    if not panel then return end
    panel:set_title(T("panel.title"))
    panel:clear()
    build_ui()
    if has_refreshed then
        refresh_labels()
    end
end)

handles[#handles + 1] = bsx.on("attack_hit", function(e)
    stats.hits = stats.hits + 1
    if cfg.enabled and cfg.hitstop_on_hit and e and e.is_player_attacker and game.combat and game.combat.hitstop then
        local now = os.clock()
        if (now - stats.last_hitstop) >= 0.15 then
            stats.last_hitstop = now
            pcall(game.combat.hitstop, cfg.hitstop_ms, cfg.hitstop_scale)
        end
    end
    labels_dirty = true
end)

handles[#handles + 1] = bsx.on("kill", function(e)
    stats.kills = stats.kills + 1
    if cfg.kill_audio_event ~= "" and e and e.is_player_killer and game.audio and game.audio.post then
        local av = game.audio.available and game.audio.available()
        if av and av.available and av.has_post then
            pcall(game.audio.post, cfg.kill_audio_event)
        end
    end
    labels_dirty = true
end)

handles[#handles + 1] = bsx.on("just_action", function(e)
    if e and e.is_guard then
        stats.just_guards = stats.just_guards + 1
    else
        stats.just_dodges = stats.just_dodges + 1
    end
    labels_dirty = true
end)

handles[#handles + 1] = bsx.on("groggy_changed", function()
    stats.groggy_triggers = stats.groggy_triggers + 1
    labels_dirty = true
end)

handles[#handles + 1] = bsx.on("buff_applied", function()
    stats.buffs_applied = stats.buffs_applied + 1
    labels_dirty = true
end)

handles[#handles + 1] = bsx.on("buff_removed", function()
    stats.buffs_removed = stats.buffs_removed + 1
    labels_dirty = true
end)

local function on_world_ready()
    local ok_apply = apply_all()
    local atk_id = nil
    if game and game.stats and game.stats.find_by_name then
        local ok_sid, val = pcall(game.stats.find_by_name, "AttackSpeedRate")
        if ok_sid then
            atk_id = val
        end
    end
    local wwise_ready = false
    if game and game.audio and game.audio.available then
        local av = game.audio.available()
        wwise_ready = (type(av) == "table" and av.available == true)
    end
    refresh_labels()
    bsx.log(string.format("COMBAT_OVERHAUL_KIT_READY applied=%s atk_stat_id=%s wwise=%s",
        tostring(ok_apply), tostring(atk_id), tostring(wwise_ready)))
end

handles[#handles + 1] = bsx.on("world_ready", on_world_ready)

local function periodic_flush()
    flush_settings()
    if labels_dirty then
        refresh_labels()
    end
end

bsx.every(350, periodic_flush)

if game and game.player_state then
    local ok_ps, ps_init = pcall(game.player_state)
    if ok_ps and type(ps_init) == "table" and ps_init.world_ready == true then
        on_world_ready()
    end
end

function on_unload()
    flush_settings()
    for _, h in ipairs(handles) do
        if h and h.off then h:off() end
    end
    if cfg.enabled or stats.applied_changes then
        restore_vanilla()
    end
end
