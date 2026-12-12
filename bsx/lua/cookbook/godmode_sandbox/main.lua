-- God Mode & Sandbox (BSX Lua API 8 showcase mod)
-- Clean single-panel cheats without overlapping Combat Overhaul Kit or Player Toolkit.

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

local S = "GodModeSandbox"
local INF_ITEMS_KEYS = { "combo.inf_off", "combo.inf_keep1", "combo.inf_never" }

local function clamp(v, lo, hi)
    if v < lo then return lo end
    if v > hi then return hi end
    return v
end

local cfg = {
    god_mode            = config.bool(S, "GodMode", false),
    infinite_stamina    = config.bool(S, "InfiniteStamina", false),
    infinite_mp         = config.bool(S, "InfiniteMP", false),
    no_fall_damage      = config.bool(S, "NoFallDamage", false),
    unbreakable_gear    = config.bool(S, "UnbreakableGear", false),
    infinite_ammo       = config.bool(S, "InfiniteAmmo", false),
    infinite_items      = math.max(0, math.min(2, math.floor(config.int(S, "InfiniteItems", 0)))),
    no_timewrap_cd      = config.bool(S, "NoTimeWrapCooldown", false),
    free_fly            = config.bool(S, "FreeFly", false),
    fly_speed           = clamp(config.float(S, "FlySpeed", 25.0), 5.0, 150.0),
    move_speed          = clamp(config.float(S, "MoveSpeed", 1.0), 0.5, 4.0),
    jump_scale          = clamp(config.float(S, "JumpScale", 1.0), 0.5, 4.0),
    flight_freedom      = config.bool(S, "FlightFreedom", false),
    stealth             = config.bool(S, "Stealth", false),
    no_wanted           = config.bool(S, "NoWanted", false),
    craft_cost_scale    = clamp(config.float(S, "CraftCostScale", 1.0), 0.0, 1.0),
    shop_price_scale    = clamp(config.float(S, "ShopPriceScale", 1.0), 0.0, 2.0),
    skill_xp_mult       = clamp(config.float(S, "SkillXpMultiplier", 1.0), 0.5, 20.0),
    fly_hotkey          = config.string(S, "FlyHotkey", "f7"),
}

local cfg_dirty = false
local world_ready = false
local syncing_ui = false
local hotkey_handle = nil
local lang_handle = nil
local last_status_key = nil

local panel = bsx.ui.panel(T("panel.title"))
local status_lbl = nil
local w = {}

local function flush_settings()
    if not cfg_dirty then return end
    cfg_dirty = false
    if config and config.save then
        pcall(config.save)
    end
end

local function set_cfg(key, val, immediate)
    if not (config and config.set) then return end
    config.set(S, key, val)
    if immediate then
        cfg_dirty = false
        if config.save then pcall(config.save) end
    else
        cfg_dirty = true
    end
end

local function toast_msg(msg, level)
    if bsx.ui and bsx.ui.toast then
        pcall(bsx.ui.toast, trim_utf8(msg, 159, "..."), { level = level or "info", duration_ms = 2400 })
    end
end

-- cfg stores preferences. A declined setter must not make those look active.
local failures = {}
local function safe_call(fn, value)
    if type(fn) ~= "function" then return false, T("status.read_only") end
    local ok, res, reason = pcall(fn, value)
    if not ok then return false, tostring(res) end
    if not res then return false, reason or T("status.read_only") end
    return true
end

local function update_status(override_key)
    if not status_lbl then return end
    local _, failure = next(failures)
    if not world_ready or failure then
        last_status_key = nil
        local msg = world_ready and failure or T("status.waiting_world")
        panel:set_text(status_lbl, clamp_text(msg))
        return
    end
    if override_key and override_key ~= "" then
        last_status_key = override_key
        panel:set_text(status_lbl, clamp_text(T(override_key)))
        return
    end
    last_status_key = nil
    local active = {}
    if cfg.god_mode then active[#active + 1] = T("tag.god_mode") end
    if cfg.infinite_stamina then active[#active + 1] = T("tag.inf_stam") end
    if cfg.infinite_mp then active[#active + 1] = T("tag.inf_mp") end
    if cfg.free_fly then active[#active + 1] = T("tag.free_fly") end
    if cfg.no_fall_damage then active[#active + 1] = T("tag.no_fall") end
    if cfg.unbreakable_gear then active[#active + 1] = T("tag.unbreakable") end
    if cfg.infinite_ammo then active[#active + 1] = T("tag.inf_ammo") end
    if cfg.infinite_items > 0 then active[#active + 1] = T("tag.inf_items") end
    if cfg.stealth then active[#active + 1] = T("tag.stealth") end
    if #active == 0 then
        panel:set_text(status_lbl, clamp_text(world_ready and T("status.vanilla") or T("status.waiting_world")))
    else
        panel:set_text(status_lbl, clamp_text(T("status.active", { list = table.concat(active, ", ") })))
    end
end

local function apply_setting(tbl_name, fn_name, val, skip_if_vanilla, is_vanilla)
    if skip_if_vanilla and is_vanilla then return true end
    if not world_ready then return false, T("status.waiting_world") end
    local tbl = game and game[tbl_name]
    local fn = tbl and tbl[fn_name]
    local ok, reason = safe_call(fn, val)
    failures[fn_name] = reason
    if not skip_if_vanilla then update_status() end
    return ok, reason
end

local function apply_non_default()
    if not world_ready then return end
    failures = {}
    apply_setting("gameplay", "set_damage_taken", 0.0, true, not cfg.god_mode)
    apply_setting("gameplay", "set_stamina_cost_scale", 0.0, true, not cfg.infinite_stamina)
    apply_setting("gameplay", "set_mp_cost_scale", 0.0, true, not cfg.infinite_mp)
    apply_setting("gameplay", "set_no_fall_damage", true, true, not cfg.no_fall_damage)
    apply_setting("gameplay", "set_durability_wear", 0.0, true, not cfg.unbreakable_gear)
    apply_setting("gameplay", "set_ammo_saving", true, true, not cfg.infinite_ammo)
    apply_setting("gameplay", "set_infinite_items", cfg.infinite_items, true, cfg.infinite_items == 0)
    apply_setting("gameplay", "set_no_timewrap_cooldown", true, true, not cfg.no_timewrap_cd)
    apply_setting("gameplay", "set_flight_freedom", true, true, not cfg.flight_freedom)
    apply_setting("gameplay", "set_stealth", true, true, not cfg.stealth)
    apply_setting("gameplay", "set_no_wanted", true, true, not cfg.no_wanted)
    apply_setting("gameplay", "set_craft_cost_scale", cfg.craft_cost_scale, true, math.abs(cfg.craft_cost_scale - 1.0) <= 1e-3)
    apply_setting("gameplay", "set_shop_price_scale", cfg.shop_price_scale, true, math.abs(cfg.shop_price_scale - 1.0) <= 1e-3)
    apply_setting("gameplay", "set_skill_xp_multiplier", cfg.skill_xp_mult, true, math.abs(cfg.skill_xp_mult - 1.0) <= 1e-3)
    apply_setting("movement", "set_free_fly", true, true, not cfg.free_fly)
    apply_setting("movement", "set_fly_speed", cfg.fly_speed, true, math.abs(cfg.fly_speed - 25.0) <= 1e-3)
    apply_setting("movement", "set_speed", cfg.move_speed, true, math.abs(cfg.move_speed - 1.0) <= 1e-3)
    apply_setting("movement", "set_jump_scale", cfg.jump_scale, true, math.abs(cfg.jump_scale - 1.0) <= 1e-3)
    update_status()
end

local function restore_vanilla()
    apply_setting("gameplay", "set_damage_taken", 1.0, true, false)
    apply_setting("gameplay", "set_stamina_cost_scale", 1.0, true, false)
    apply_setting("gameplay", "set_mp_cost_scale", 1.0, true, false)
    apply_setting("gameplay", "set_no_fall_damage", false, true, false)
    apply_setting("gameplay", "set_durability_wear", 1.0, true, false)
    apply_setting("gameplay", "set_ammo_saving", false, true, false)
    apply_setting("gameplay", "set_infinite_items", 0, true, false)
    apply_setting("gameplay", "set_no_timewrap_cooldown", false, true, false)
    apply_setting("gameplay", "set_flight_freedom", false, true, false)
    apply_setting("gameplay", "set_stealth", false, true, false)
    apply_setting("gameplay", "set_no_wanted", false, true, false)
    apply_setting("gameplay", "set_craft_cost_scale", 1.0, true, false)
    apply_setting("gameplay", "set_shop_price_scale", 1.0, true, false)
    apply_setting("gameplay", "set_skill_xp_multiplier", 1.0, true, false)
    apply_setting("movement", "set_free_fly", false, true, false)
    apply_setting("movement", "set_fly_speed", 25.0, true, false)
    apply_setting("movement", "set_speed", 1.0, true, false)
    apply_setting("movement", "set_jump_scale", 1.0, true, false)
end

local function sync_ui()
    syncing_ui = true
    if w.god_mode then panel:set_value(w.god_mode, cfg.god_mode) end
    if w.infinite_stamina then panel:set_value(w.infinite_stamina, cfg.infinite_stamina) end
    if w.infinite_mp then panel:set_value(w.infinite_mp, cfg.infinite_mp) end
    if w.no_fall_damage then panel:set_value(w.no_fall_damage, cfg.no_fall_damage) end
    if w.unbreakable_gear then panel:set_value(w.unbreakable_gear, cfg.unbreakable_gear) end
    if w.infinite_ammo then panel:set_value(w.infinite_ammo, cfg.infinite_ammo) end
    if w.infinite_items then panel:set_items(w.infinite_items, T.list(INF_ITEMS_KEYS), cfg.infinite_items + 1) end
    if w.no_timewrap_cd then panel:set_value(w.no_timewrap_cd, cfg.no_timewrap_cd) end
    if w.free_fly then panel:set_value(w.free_fly, cfg.free_fly) end
    if w.fly_speed then panel:set_value(w.fly_speed, cfg.fly_speed) end
    if w.move_speed then panel:set_value(w.move_speed, cfg.move_speed) end
    if w.jump_scale then panel:set_value(w.jump_scale, cfg.jump_scale) end
    if w.flight_freedom then panel:set_value(w.flight_freedom, cfg.flight_freedom) end
    if w.stealth then panel:set_value(w.stealth, cfg.stealth) end
    if w.no_wanted then panel:set_value(w.no_wanted, cfg.no_wanted) end
    if w.craft_cost_scale then panel:set_value(w.craft_cost_scale, cfg.craft_cost_scale) end
    if w.shop_price_scale then panel:set_value(w.shop_price_scale, cfg.shop_price_scale) end
    if w.skill_xp_mult then panel:set_value(w.skill_xp_mult, cfg.skill_xp_mult) end
    syncing_ui = false
end

local function set_free_fly(enabled)
    local ok, reason = apply_setting("movement", "set_free_fly", enabled, false, false)
    if not ok then
        sync_ui()
        toast_msg(reason, "warn")
        return
    end
    cfg.free_fly = enabled
    if enabled and not cfg.no_fall_damage then
        local protected, why = apply_setting("gameplay", "set_no_fall_damage", true, false, false)
        if protected then
            cfg.no_fall_damage = true
            set_cfg("NoFallDamage", true, false)
        else
            toast_msg(why, "warn")
        end
    end
    set_cfg("FreeFly", enabled, true)
    sync_ui()
    update_status()
    toast_msg(enabled and T("toast.free_fly_on") or T("toast.free_fly_off"), enabled and "ok" or "info")
end

local function toggle_free_fly()
    set_free_fly(not cfg.free_fly)
end

local function rebind_fly_hotkey(new_key, persist)
    local key = tostring(new_key or "")
    local prev = cfg.fly_hotkey
    if hotkey_handle then
        pcall(function() hotkey_handle:off() end)
        hotkey_handle = nil
    end
    if key == "" or key == "none" then
        cfg.fly_hotkey = ""
        if persist then set_cfg("FlyHotkey", "", true) end
        return true
    end
    if bsx.hotkey then
        local ok, h = pcall(bsx.hotkey, key, toggle_free_fly)
        if not ok then
            if prev ~= "" then
                local pok, ph = pcall(bsx.hotkey, prev, toggle_free_fly)
                if pok then hotkey_handle = ph end
            end
            if w.fly_hotkey then panel:set_value(w.fly_hotkey, prev) end
            toast_msg(T("toast.hotkey_busy", { key = key }), "warn")
            return false
        end
        hotkey_handle = h
    end
    cfg.fly_hotkey = key
    if persist then set_cfg("FlyHotkey", key, true) end
    return true
end

local function build_ui()
    w = {}
    status_lbl = panel:text(clamp_text(T("status.init")))
    panel:text(T("text.intro"))

    panel:separator()
    panel:text(T("sec.survival"))
    w.god_mode = panel:checkbox(T("cb.god_mode"), cfg.god_mode, function(v)
        if syncing_ui then return end
        cfg.god_mode = (v == true)
        set_cfg("GodMode", cfg.god_mode, true)
        apply_setting("gameplay", "set_damage_taken", cfg.god_mode and 0.0 or 1.0, false, false)
    end)
    w.infinite_stamina = panel:checkbox(T("cb.inf_stamina"), cfg.infinite_stamina, function(v)
        if syncing_ui then return end
        cfg.infinite_stamina = (v == true)
        set_cfg("InfiniteStamina", cfg.infinite_stamina, true)
        apply_setting("gameplay", "set_stamina_cost_scale", cfg.infinite_stamina and 0.0 or 1.0, false, false)
    end)
    w.infinite_mp = panel:checkbox(T("cb.inf_mp"), cfg.infinite_mp, function(v)
        if syncing_ui then return end
        cfg.infinite_mp = (v == true)
        set_cfg("InfiniteMP", cfg.infinite_mp, true)
        apply_setting("gameplay", "set_mp_cost_scale", cfg.infinite_mp and 0.0 or 1.0, false, false)
    end)
    w.no_fall_damage = panel:checkbox(T("cb.no_fall"), cfg.no_fall_damage, function(v)
        if syncing_ui then return end
        cfg.no_fall_damage = (v == true)
        set_cfg("NoFallDamage", cfg.no_fall_damage, true)
        apply_setting("gameplay", "set_no_fall_damage", cfg.no_fall_damage, false, false)
    end)
    w.unbreakable_gear = panel:checkbox(T("cb.unbreakable"), cfg.unbreakable_gear, function(v)
        if syncing_ui then return end
        cfg.unbreakable_gear = (v == true)
        set_cfg("UnbreakableGear", cfg.unbreakable_gear, true)
        apply_setting("gameplay", "set_durability_wear", cfg.unbreakable_gear and 0.0 or 1.0, false, false)
    end)
    w.infinite_ammo = panel:checkbox(T("cb.inf_ammo"), cfg.infinite_ammo, function(v)
        if syncing_ui then return end
        cfg.infinite_ammo = (v == true)
        set_cfg("InfiniteAmmo", cfg.infinite_ammo, true)
        apply_setting("gameplay", "set_ammo_saving", cfg.infinite_ammo, false, false)
    end)
    w.infinite_items = panel:combo(T("combo.inf_items"), T.list(INF_ITEMS_KEYS), cfg.infinite_items + 1, function(idx)
        if syncing_ui then return end
        cfg.infinite_items = math.max(0, math.min(2, math.floor(idx - 1)))
        set_cfg("InfiniteItems", cfg.infinite_items, true)
        apply_setting("gameplay", "set_infinite_items", cfg.infinite_items, false, false)
    end)
    w.no_timewrap_cd = panel:checkbox(T("cb.no_timewrap_cd"), cfg.no_timewrap_cd, function(v)
        if syncing_ui then return end
        cfg.no_timewrap_cd = (v == true)
        set_cfg("NoTimeWrapCooldown", cfg.no_timewrap_cd, true)
        apply_setting("gameplay", "set_no_timewrap_cooldown", cfg.no_timewrap_cd, false, false)
    end)

    panel:separator()
    panel:text(T("sec.movement"))
    w.free_fly = panel:checkbox(T("cb.free_fly"), cfg.free_fly, function(v)
        if syncing_ui then return end
        set_free_fly(v == true)
    end)
    w.fly_hotkey = panel:hotkey(T("hk.free_fly"), cfg.fly_hotkey, function(new_key)
        rebind_fly_hotkey(new_key, true)
    end)
    w.fly_speed = panel:slider(T("slider.fly_speed"), 5.0, 150.0, cfg.fly_speed, function(v)
        if syncing_ui then return end
        cfg.fly_speed = math.floor(clamp(v, 5.0, 150.0) + 0.5)
        set_cfg("FlySpeed", cfg.fly_speed, false)
        apply_setting("movement", "set_fly_speed", cfg.fly_speed, false, false)
    end)
    w.move_speed = panel:slider(T("slider.move_speed"), 0.5, 4.0, cfg.move_speed, function(v)
        if syncing_ui then return end
        cfg.move_speed = math.floor(clamp(v, 0.5, 4.0) * 10 + 0.5) / 10
        set_cfg("MoveSpeed", cfg.move_speed, false)
        apply_setting("movement", "set_speed", cfg.move_speed, false, false)
    end)
    w.jump_scale = panel:slider(T("slider.jump_scale"), 0.5, 4.0, cfg.jump_scale, function(v)
        if syncing_ui then return end
        cfg.jump_scale = math.floor(clamp(v, 0.5, 4.0) * 10 + 0.5) / 10
        set_cfg("JumpScale", cfg.jump_scale, false)
        apply_setting("movement", "set_jump_scale", cfg.jump_scale, false, false)
    end)
    w.flight_freedom = panel:checkbox(T("cb.flight_freedom"), cfg.flight_freedom, function(v)
        if syncing_ui then return end
        cfg.flight_freedom = (v == true)
        set_cfg("FlightFreedom", cfg.flight_freedom, true)
        apply_setting("gameplay", "set_flight_freedom", cfg.flight_freedom, false, false)
    end)

    panel:separator()
    panel:text(T("sec.sandbox"))
    w.stealth = panel:checkbox(T("cb.stealth"), cfg.stealth, function(v)
        if syncing_ui then return end
        cfg.stealth = (v == true)
        set_cfg("Stealth", cfg.stealth, true)
        apply_setting("gameplay", "set_stealth", cfg.stealth, false, false)
    end)
    w.no_wanted = panel:checkbox(T("cb.no_wanted"), cfg.no_wanted, function(v)
        if syncing_ui then return end
        cfg.no_wanted = (v == true)
        set_cfg("NoWanted", cfg.no_wanted, true)
        apply_setting("gameplay", "set_no_wanted", cfg.no_wanted, false, false)
    end)
    w.craft_cost_scale = panel:slider(T("slider.craft_cost"), 0.0, 1.0, cfg.craft_cost_scale, function(v)
        if syncing_ui then return end
        cfg.craft_cost_scale = math.floor(clamp(v, 0.0, 1.0) * 20 + 0.5) / 20
        set_cfg("CraftCostScale", cfg.craft_cost_scale, false)
        apply_setting("gameplay", "set_craft_cost_scale", cfg.craft_cost_scale, false, false)
    end)
    w.shop_price_scale = panel:slider(T("slider.shop_price"), 0.0, 2.0, cfg.shop_price_scale, function(v)
        if syncing_ui then return end
        cfg.shop_price_scale = math.floor(clamp(v, 0.0, 2.0) * 20 + 0.5) / 20
        set_cfg("ShopPriceScale", cfg.shop_price_scale, false)
        apply_setting("gameplay", "set_shop_price_scale", cfg.shop_price_scale, false, false)
    end)
    w.skill_xp_mult = panel:slider(T("slider.skill_xp"), 0.5, 20.0, cfg.skill_xp_mult, function(v)
        if syncing_ui then return end
        cfg.skill_xp_mult = math.floor(clamp(v, 0.5, 20.0) * 10 + 0.5) / 10
        set_cfg("SkillXpMultiplier", cfg.skill_xp_mult, false)
        apply_setting("gameplay", "set_skill_xp_multiplier", cfg.skill_xp_mult, false, false)
    end)

    panel:separator()
    panel:button(T("btn.reset_all"), function()
        cfg.god_mode = false
        cfg.infinite_stamina = false
        cfg.infinite_mp = false
        cfg.no_fall_damage = false
        cfg.unbreakable_gear = false
        cfg.infinite_ammo = false
        cfg.infinite_items = 0
        cfg.no_timewrap_cd = false
        cfg.free_fly = false
        cfg.fly_speed = 25.0
        cfg.move_speed = 1.0
        cfg.jump_scale = 1.0
        cfg.flight_freedom = false
        cfg.stealth = false
        cfg.no_wanted = false
        cfg.craft_cost_scale = 1.0
        cfg.shop_price_scale = 1.0
        cfg.skill_xp_mult = 1.0

        set_cfg("GodMode", false, false)
        set_cfg("InfiniteStamina", false, false)
        set_cfg("InfiniteMP", false, false)
        set_cfg("NoFallDamage", false, false)
        set_cfg("UnbreakableGear", false, false)
        set_cfg("InfiniteAmmo", false, false)
        set_cfg("InfiniteItems", 0, false)
        set_cfg("NoTimeWrapCooldown", false, false)
        set_cfg("FreeFly", false, false)
        set_cfg("FlySpeed", 25.0, false)
        set_cfg("MoveSpeed", 1.0, false)
        set_cfg("JumpScale", 1.0, false)
        set_cfg("FlightFreedom", false, false)
        set_cfg("Stealth", false, false)
        set_cfg("NoWanted", false, false)
        set_cfg("CraftCostScale", 1.0, false)
        set_cfg("ShopPriceScale", 1.0, false)
        set_cfg("SkillXpMultiplier", 1.0, true)

        sync_ui()
        restore_vanilla()
        local _, failure = next(failures)
        if world_ready and not failure then
            update_status("status.reset")
            toast_msg(T("toast.reset"), "info")
        else
            update_status()
            toast_msg(failure or T("status.waiting_world"), "warn")
        end
    end)
end

build_ui()

lang_handle = bsx.on("language_changed", function()
    panel:set_title(T("panel.title"))
    panel:clear()
    build_ui()
    update_status(last_status_key)
end)

bsx.every(350, flush_settings)

local function leave_world()
    world_ready = false
    update_status()
end
bsx.on("title_screen", leave_world)
bsx.on("load_request", leave_world)
bsx.on("save_load", function(e)
    -- A late subscription replays the save without a matching world_ready.
    if not (e and e.replayed) then leave_world() end
end)

bsx.on("world_ready", function()
    world_ready = true
    apply_non_default()
end)

function on_unload()
    flush_settings()
    if hotkey_handle then
        pcall(function() hotkey_handle:off() end)
        hotkey_handle = nil
    end
    if lang_handle then
        pcall(function() lang_handle:off() end)
        lang_handle = nil
    end
end

rebind_fly_hotkey(cfg.fly_hotkey, false)
local ps = game.player_state and game.player_state() or nil
if ps and ps.world_ready then
    world_ready = true
    apply_non_default()
else
    update_status()
end
bsx.log("GODMODE_SANDBOX_READY")
