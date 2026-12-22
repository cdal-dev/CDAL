-- Gameplay Tweaks (Lua API 4):
-- Safe host-owned gameplay modifiers (instant interact, unbreakable gear, gather
-- multiplier, auto breath) and paginated Bag Manager / Diff snapshots.

local T = bsx.i18n.load()
local profiles = require("helpers.profiles")
local clamp = profiles.clamp
local clamp_text = profiles.clamp_text
local resolve_vars = profiles.resolve_vars
local json_encode_flat = profiles.json_encode_flat
local json_decode_flat = profiles.json_decode_flat
local PROFILE_PRESETS = profiles.PROFILE_PRESETS

local panel = bsx.ui.panel(T("ui.title1"))
local panel2 = bsx.ui.panel(T("ui.title2"))
local panel3 = bsx.ui.panel(T("ui.title3"))

local SNAPSHOT_KEY = "bag_snapshot"
local BREATH_KEYWORDS = { "breath", "oxygen", "o2", "lung" }
local INF_ITEMS_KEYS = { "inf_items.off", "inf_items.keep_one", "inf_items.never" }
local PROFILE_KEYS = { "profile.default", "profile.combat", "profile.exploration", "profile.custom_1", "profile.custom_2" }

local world_ready, logged_panel, logged_ready, initial_applied = false, false, false, false

local instant_interact = config.bool("GameplayTweaks", "InstantInteract", false)
local unbreakable_gear = config.bool("GameplayTweaks", "UnbreakableGear", false)
local gather_mult = math.max(1, math.min(10, math.floor(config.int("GameplayTweaks", "GatherMultiplier", 1))))
local damage_dealt = math.max(0.1, math.min(20.0, config.float("GameplayTweaks", "DamageDealt", 1.0)))
local damage_taken = math.max(0.0, math.min(5.0, config.float("GameplayTweaks", "DamageTaken", 1.0)))
local god_mode = config.bool("GameplayTweaks", "GodMode", false) or (damage_taken == 0.0)
local keep_breath = config.bool("GameplayTweaks", "AutoBreath", false)
local mini_hud = config.bool("GameplayTweaks", "MiniHud", false)
local skill_xp_mult = math.max(0.0, math.min(100.0, config.float("GameplayTweaks", "SkillXpMultiplier", 1.0)))
local inf_stamina = config.bool("GameplayTweaks", "InfiniteStamina", false)
local inf_mp = config.bool("GameplayTweaks", "InfiniteMp", false)
local ammo_saving = config.bool("GameplayTweaks", "AmmoSaving", false)
local inf_items_mode = math.max(0, math.min(2, math.floor(config.int("GameplayTweaks", "InfiniteItemsMode", 0))))
local parry_scale = math.max(0.5, math.min(5.0, config.float("GameplayTweaks", "ParryWindowScale", 1.0)))
local flight_freedom = config.bool("GameplayTweaks", "FlightFreedom", false)
local no_timewrap_cd = config.bool("GameplayTweaks", "NoTimeWrapCooldown", false)
local menu_pause = config.bool("GameplayTweaks", "MenuPause", false)
local fov_override = config.bool("GameplayTweaks", "CameraFovOverride", false)
local fov_deg = math.max(30.0, math.min(140.0, config.float("GameplayTweaks", "CameraFovDeg", 70.0)))
local craft_cost_scale = math.max(0.0, math.min(1.0, config.float("GameplayTweaks", "CraftCostScale", 1.0)))
local map_zoom_scale = math.max(0.2, math.min(4.0, config.float("GameplayTweaks", "MapZoomScale", 1.0)))
local mw = {
  free_fly = config.bool("GameplayTweaks", "FreeFly", false),
  free_fly_hotkey = config.string("GameplayTweaks", "FreeFlyHotkey", "ctrl+alt+f"),
  free_fly_handle = nil,
  fly_speed = math.max(5.0, math.min(200.0, config.float("GameplayTweaks", "FlySpeed", 25.0))),
  move_speed = math.max(0.1, math.min(10.0, config.float("GameplayTweaks", "MoveSpeed", 1.0))),
  jump_scale = math.max(0.1, math.min(5.0, config.float("GameplayTweaks", "JumpScale", 1.0))),
  game_speed_override = config.bool("GameplayTweaks", "GameSpeedOverride", false),
  game_speed_val = math.max(0.05, math.min(5.0, config.float("GameplayTweaks", "GameSpeed", 1.0))),
  stealth_mode = config.bool("GameplayTweaks", "Stealth", false),
  no_wanted_mode = config.bool("GameplayTweaks", "NoWanted", false),
  shop_price_mult = math.max(0.0, math.min(5.0, config.float("GameplayTweaks", "ShopPriceScale", 1.0))),
  profile_slugs = { "default", "combat", "exploration", "custom_1", "custom_2" },
  profile_idx = 1,
}

local ui = {
  s1_key = "status.waiting", s1_vars = nil,
  s2_key = "status.waiting_p2", s2_vars = nil,
  s3_key = "status.waiting_p3", s3_vars = nil,
  bag_loaded = false, bag_truncated = false, bag_err = nil,
}

local hud_panel, hud_line1_id, hud_line2_id
local breath_scan_cursor, breath_scan_done = 0, false
local breath_stat_id, breath_stat_name, breath_fallback_id, breath_fallback_name
local breath_warned = false
local bag_all, bag_idx = {}, 1

local status_id, readout_id, status2_id
local skill_xp_slider_id, inf_stam_cb_id, inf_mp_cb_id, ammo_cb_id, inf_items_combo_id
local parry_slider_id, flight_cb_id, timewrap_cb_id, menu_pause_cb_id, fov_slider_id
local craft_cost_slider_id, map_zoom_slider_id
local instant_cb_id, unbreakable_cb_id, breath_cb_id, hud_cb_id, god_cb_id
local gather_slider_id, dealt_slider_id, taken_slider_id
local bag_summary_id, bag_listbox_id, selected_info_id, snapshot_status_id

local function set_status1(key, vars)
  ui.s1_key, ui.s1_vars = key, vars
  if status_id then panel:set_text(status_id, clamp_text(T(key, resolve_vars(T, vars)))) end
end
local function set_status2(key, vars)
  ui.s2_key, ui.s2_vars = key, vars
  if status2_id then panel2:set_text(status2_id, clamp_text(T(key, resolve_vars(T, vars)))) end
end
local function set_status3(key, vars)
  ui.s3_key, ui.s3_vars = key, vars
  if mw.status_id then panel3:set_text(mw.status_id, clamp_text(T(key, resolve_vars(T, vars)))) end
end

local function item_label(row)
  local disp = game.item_display_name(row)
  if disp and disp ~= "" then return disp end
  return game.item_name(row) or T("bag.row_fallback", { row = row })
end

local function update_readout()
  local gp = game.gameplay
  local hold = gp and gp.interact_hold and gp.interact_hold() or nil
  local wear = gp and gp.durability_wear and gp.durability_wear() or 1.0
  local gather = gp and gp.gather_multiplier and gp.gather_multiplier() or 1
  local dealt = gp and gp.damage_dealt and gp.damage_dealt() or 1.0
  local taken = gp and gp.damage_taken and gp.damage_taken() or 1.0
  local hold_str = hold ~= nil and string.format("%.2fs", hold) or T("val.native")
  local wear_pct = math.floor(wear * 100 + 0.5)
  local taken_str = taken == 0.0 and T("val.god") or string.format("%.1fx", taken)
  local breath_str = ""
  if breath_stat_id ~= nil then
    local actor = world_ready and game.player() or nil
    local st = actor and game.stats.read(actor, breath_stat_id) or nil
    if st and st.current and st.max then
      breath_str = string.format(" | O2=%d/%d", st.current, st.max)
    else
      breath_str = string.format(" | O2=%s[%d]", tostring(breath_stat_name or "id"), breath_stat_id)
    end
  end
  if readout_id then
    panel:set_text(readout_id, clamp_text(T("readout.live", {
      dealt = string.format("%.1f", dealt), taken = taken_str,
      gather = gather, wear = wear_pct, hold = hold_str, breath = breath_str,
    })))
  end
  if hud_panel and hud_panel:active() then
    local fov_val = game.camera and game.camera.fov and game.camera.fov() or nil
    local fov_tag = fov_val and T("hud.fov_val", { fov = string.format("%.0f", fov_val) }) or T("hud.fov_native")
    hud_panel:set_text(hud_line1_id, clamp_text(T("hud.line1", {
      dealt = string.format("%.1f", dealt),
      taken = god_mode and T("val.god") or string.format("%.1fx", taken),
      parry = string.format("%.1f", parry_scale), fov = fov_tag,
    })))
    hud_panel:set_text(hud_line2_id, clamp_text(T("hud.line2", {
      gather = gather, wear = wear_pct,
      fly = mw.free_fly and (" | " .. T("hud.tag_fly")) or "",
      stealth = mw.stealth_mode and (" | " .. T("hud.tag_stealth")) or "",
      nocrime = mw.no_wanted_mode and (" | " .. T("hud.tag_nocrime")) or "",
      o2 = keep_breath and (" | " .. T("hud.tag_o2")) or "",
    })))
  end
end

local function apply_mini_hud(enabled)
  mini_hud = enabled == true
  if mini_hud then
    if (not hud_panel or not hud_panel:active()) and bsx.ui and bsx.ui.hud then
      hud_panel = bsx.ui.hud(T("ui.hud_title"), { alpha = 0.65, x = 24, y = 24 })
      hud_line1_id = hud_panel:text(T("hud.init1"))
      hud_line2_id = hud_panel:text(T("hud.init2"))
    end
    update_readout()
    set_status1("status.hud_on")
  else
    if hud_panel then
      pcall(function() hud_panel:remove() end)
      hud_panel, hud_line1_id, hud_line2_id = nil, nil, nil
    end
    set_status1("status.hud_off")
  end
end

local function apply_interact(enabled)
  instant_interact = enabled == true
  if not world_ready then set_status1("status.wait_interact"); return false end
  if not (game.gameplay and game.gameplay.set_interact_hold) then
    set_status1("status.blocked_req", { label_key = "opt.instant_interact" })
    bsx.log("gameplay_tweaks: Instant Interact blocked: set_interact_hold unavailable")
    return false
  end
  local ok, why = game.gameplay.set_interact_hold(instant_interact and 0.0 or nil)
  if ok then
    set_status1(instant_interact and "status.interact_on" or "status.interact_off")
    bsx.log("gameplay_tweaks: Instant Interact=" .. tostring(instant_interact))
    update_readout()
    return true
  end
  set_status1("status.blocked_why", { label_key = "opt.instant_interact", why = tostring(why) })
  bsx.log("gameplay_tweaks: Instant Interact blocked: " .. tostring(why))
  return false
end

local function apply_durability(enabled)
  unbreakable_gear = enabled == true
  if not world_ready then set_status1("status.wait_durability"); return false end
  if not (game.gameplay and game.gameplay.set_durability_wear) then
    set_status1("status.blocked_req", { label_key = "opt.unbreakable" })
    bsx.log("gameplay_tweaks: Unbreakable Gear blocked: set_durability_wear unavailable")
    return false
  end
  local ok, why = game.gameplay.set_durability_wear(unbreakable_gear and 0.0 or 1.0)
  if ok then
    set_status1(unbreakable_gear and "status.unbreakable_on" or "status.unbreakable_off")
    bsx.log("gameplay_tweaks: Unbreakable Gear=" .. tostring(unbreakable_gear))
    update_readout()
    return true
  end
  set_status1("status.blocked_why", { label_key = "opt.unbreakable", why = tostring(why) })
  bsx.log("gameplay_tweaks: Unbreakable Gear blocked: " .. tostring(why))
  return false
end

local function apply_gather(mult)
  gather_mult = math.floor(clamp(mult + 0.5, 1, 10))
  if not world_ready then set_status1("status.gather_staged", { val = gather_mult }); return false end
  if not (game.gameplay and game.gameplay.set_gather_multiplier) then
    set_status1("status.blocked_req", { label_key = "opt.gather_mult" })
    bsx.log("gameplay_tweaks: Gather Multiplier blocked: set_gather_multiplier unavailable")
    return false
  end
  local ok, why = game.gameplay.set_gather_multiplier(gather_mult)
  if ok then
    set_status1("status.gather_val", { val = gather_mult })
    bsx.log("gameplay_tweaks: Gather Multiplier=" .. tostring(gather_mult))
    update_readout()
    return true
  end
  set_status1("status.blocked_why", { label_key = "opt.gather_mult", why = tostring(why) })
  bsx.log("gameplay_tweaks: Gather Multiplier blocked: " .. tostring(why))
  return false
end

local function apply_damage_dealt(scale)
  damage_dealt = clamp(math.floor(scale * 10 + 0.5) / 10, 0.1, 20.0)
  if not world_ready then set_status1("status.dealt_staged", { val = string.format("%.1f", damage_dealt) }); return false end
  if not (game.gameplay and game.gameplay.set_damage_dealt) then
    set_status1("status.blocked_req", { label_key = "opt.damage_dealt" })
    bsx.log("gameplay_tweaks: Damage Dealt blocked: set_damage_dealt unavailable")
    return false
  end
  local ok, why = game.gameplay.set_damage_dealt(damage_dealt)
  if ok then
    set_status1("status.dealt_val", { val = string.format("%.1f", damage_dealt) })
    bsx.log(string.format("gameplay_tweaks: Damage Dealt=%.1fx", damage_dealt))
    update_readout()
    return true
  end
  set_status1("status.blocked_why", { label_key = "opt.damage_dealt", why = tostring(why) })
  bsx.log("gameplay_tweaks: Damage Dealt blocked: " .. tostring(why))
  return false
end

local function apply_damage_taken(scale, from_god_toggle)
  damage_taken = clamp(math.floor(scale * 10 + 0.5) / 10, 0.0, 5.0)
  if not from_god_toggle then
    god_mode = (damage_taken == 0.0)
    if god_cb_id then panel:set_value(god_cb_id, god_mode) end
  end
  if not world_ready then
    if god_mode then set_status1("status.god_staged")
    else set_status1("status.taken_staged", { val = string.format("%.1f", damage_taken) }) end
    return false
  end
  if not (game.gameplay and game.gameplay.set_damage_taken) then
    set_status1("status.blocked_req", { label_key = "opt.damage_taken" })
    bsx.log("gameplay_tweaks: Damage Taken blocked: set_damage_taken unavailable")
    return false
  end
  local ok, why = game.gameplay.set_damage_taken(damage_taken)
  if ok then
    local log_label = damage_taken == 0.0 and "God Mode: ON (0.0x damage taken)" or string.format("Damage Taken: %.1fx", damage_taken)
    if damage_taken == 0.0 then set_status1("status.god_on")
    else set_status1("status.taken_val", { val = string.format("%.1f", damage_taken) }) end
    bsx.log("gameplay_tweaks: " .. log_label)
    update_readout()
    return true
  end
  set_status1("status.blocked_why", { label_key = "opt.damage_taken", why = tostring(why) })
  bsx.log("gameplay_tweaks: Damage Taken blocked: " .. tostring(why))
  return false
end

local function apply_combat_setting(label_key, log_label, fn_name, val)
  if not world_ready then set_status2("status.staged_world", { label_key = label_key }); return false end
  local fn = game.gameplay and game.gameplay[fn_name]
  if not fn then
    set_status2("status.blocked_req", { label_key = label_key })
    bsx.log("gameplay_tweaks: " .. log_label .. " blocked: approval or ServerCommands required")
    return false
  end
  local ok, why = fn(val)
  if ok then
    set_status2("status.setting_val", { label_key = label_key, val = tostring(val) })
    bsx.log("gameplay_tweaks: " .. log_label .. ": " .. tostring(val))
    update_readout()
    return true
  end
  set_status2("status.blocked_why", { label_key = label_key, why = tostring(why) })
  bsx.log("gameplay_tweaks: " .. log_label .. " blocked: " .. tostring(why))
  return false
end

local function apply_camera_fov(deg_or_nil)
  if not world_ready then set_status2("status.staged_world", { label_key = "lbl.camera_fov" }); return false end
  if not (game.camera and game.camera.set_fov) then set_status2("status.blocked_req", { label_key = "lbl.camera_fov" }); return false end
  local ok, why = game.camera.set_fov(deg_or_nil)
  if ok then
    local log_msg = deg_or_nil and string.format("Camera FOV: %.0f deg", deg_or_nil) or "Camera FOV: native"
    if deg_or_nil then set_status2("status.fov_val", { deg = string.format("%.0f", deg_or_nil) })
    else set_status2("status.fov_native") end
    bsx.log("gameplay_tweaks: " .. log_msg)
    update_readout()
    return true
  end
  set_status2("status.blocked_why", { label_key = "lbl.camera_fov", why = tostring(why) })
  bsx.log("gameplay_tweaks: Camera FOV blocked: " .. tostring(why))
  return false
end

local function apply_map_zoom_scale(scale)
  if not world_ready then set_status2("status.staged_world", { label_key = "opt.map_zoom" }); return false end
  if not (game.world and game.world.set_map_zoom_scale) then set_status2("status.blocked_req", { label_key = "opt.map_zoom" }); return false end
  local ok, why = game.world.set_map_zoom_scale(scale)
  if ok then
    set_status2("status.map_zoom_val", { val = string.format("%.2f", scale) })
    bsx.log(string.format("gameplay_tweaks: Map Zoom Scale: %.2fx", scale))
    update_readout()
    return true
  end
  set_status2("status.blocked_why", { label_key = "opt.map_zoom", why = tostring(why) })
  bsx.log("gameplay_tweaks: Map Zoom Scale blocked: " .. tostring(why))
  return false
end

local function matches_breath_name(name)
  local lower = string.lower(tostring(name or ""))
  for i = 1, #BREATH_KEYWORDS do
    if string.find(lower, BREATH_KEYWORDS[i], 1, true) then return true end
  end
  return false
end

local function step_breath_discovery()
  if breath_stat_id ~= nil or breath_scan_done or not world_ready then return end
  local n27 = game.stat_name(27)
  if string.lower(tostring(n27 or "")) == "breath" then
    breath_stat_id, breath_stat_name, breath_scan_done = 27, n27, true
    bsx.log(string.format("gameplay_tweaks: discovered breath stat %s [id:%d]", tostring(breath_stat_name), breath_stat_id))
    update_readout()
    return
  end
  local batches = 0
  while breath_scan_cursor ~= nil and batches < 16 do
    local page, next_c = game.stats.list(8, breath_scan_cursor)
    if not page then breath_scan_done = true; break end
    for i = 1, #page do
      local entry = page[i]
      if string.lower(tostring(entry.name or "")) == "breath" then
        breath_stat_id, breath_stat_name, breath_scan_done = entry.row, entry.name, true
        bsx.log(string.format("gameplay_tweaks: discovered breath stat %s [id:%d]", tostring(breath_stat_name), breath_stat_id))
        update_readout()
        return
      elseif breath_fallback_id == nil and matches_breath_name(entry.name) then
        breath_fallback_id, breath_fallback_name = entry.row, entry.name
      end
    end
    breath_scan_cursor = next_c
    batches = batches + 1
  end
  if breath_scan_cursor == nil or breath_scan_done then
    breath_scan_done = true
    if breath_fallback_id ~= nil then
      breath_stat_id, breath_stat_name = breath_fallback_id, breath_fallback_name
      bsx.log(string.format("gameplay_tweaks: discovered breath stat %s [id:%d]", tostring(breath_stat_name), breath_stat_id))
      update_readout()
    elseif not breath_warned then
      breath_warned = true
      bsx.log("gameplay_tweaks: no Breath/Oxygen stat name matched StatusInfo")
    end
  end
end

local function stop_breath(why)
  keep_breath = false
  if breath_cb_id then panel:set_value(breath_cb_id, false) end
  set_status1(why and "status.blocked_why" or "status.blocked_req",
    { label_key = "opt.keep_breath", why = why and tostring(why) })
  bsx.log("gameplay_tweaks: Keep Breath blocked: " .. tostring(why or "approval or ServerCommands required"))
end

local function apply_keep_breath()
  if not keep_breath or not world_ready then return end
  if not game.stats.add then return stop_breath() end
  step_breath_discovery()
  if breath_stat_id == nil then return end
  local actor = game.player()
  if not actor then return end
  local st = game.stats.read(actor, breath_stat_id)
  if st and st.max and st.current and st.current < (st.max - 1) then
    local delta = math.min(1000000, math.ceil(st.max - st.current))
    if delta > 0 then
      local ok, why = game.stats.add(breath_stat_id, delta)
      if not ok then stop_breath(why) end
    end
  end
end

local function current_bag_entry() return bag_all[bag_idx] end

local function update_selected_bag_info()
  if not selected_info_id then return end
  local e = current_bag_entry()
  if not e then panel:set_text(selected_info_id, clamp_text(T("bag.selected_empty"))); return end
  local disp = game.item_display_name(e.row)
  local internal = game.item_name(e.row)
  local title = (disp and disp ~= "" and internal and disp ~= internal)
    and string.format("%s (%s)", disp, internal) or (disp or internal or T("bag.row_fallback", { row = e.row }))
  panel:set_text(selected_info_id, clamp_text(T("bag.selected_detail", {
    bucket = e.bucket, index = e.index, row = e.row, title = title, count = e.count_str,
  })))
end

local function format_bag_summary()
  if ui.bag_err then return clamp_text(T("bag.read_failed", { why = tostring(ui.bag_err) }))
  elseif ui.bag_loaded then return clamp_text(T("bag.occupied", { count = #bag_all, plus = ui.bag_truncated and "+" or "" })) end
  return clamp_text(T("bag.press_load"))
end

local function populate_bag_listbox()
  local list_items = {}
  if not ui.bag_loaded then
    list_items[1] = { label = T("bag.list_press_load"), category = T("cat.info") }
    if bag_listbox_id then panel:set_items(bag_listbox_id, list_items, 0) end
  elseif #bag_all == 0 then
    list_items[1] = { label = T("bag.list_empty"), category = T("cat.info") }
    bag_idx = 0
    if bag_listbox_id then panel:set_items(bag_listbox_id, list_items, 0) end
  else
    for i = 1, #bag_all do
      local it = bag_all[i]
      list_items[#list_items + 1] = { label = it.label, category = clamp_text(T("cat.bucket", { n = it.bucket }), 63) }
    end
    if bag_idx > #bag_all then bag_idx = 0 end
    if bag_listbox_id then panel:set_items(bag_listbox_id, list_items, bag_idx) end
  end
  if bag_summary_id then panel:set_text(bag_summary_id, format_bag_summary()) end
  update_selected_bag_info()
  return #bag_all
end

-- Slot numbers are reusable. Preserve the decimal instance ID without rounding it.
local function same_stack(e, inv, it)
  return e.actor_key ~= nil and e.actor_key == inv.actor_key
    and e.generation ~= nil and e.generation == inv.generation
    and e.instance_id ~= nil and e.instance_id == it.instance_id
    and e.bucket == it.bucket and e.index == it.index and e.row == it.row
end

local function reload_bag()
  local inv, why = game.inventory.list(512)
  if not inv then
    ui.bag_err, ui.bag_loaded = why, false
    bag_all, bag_idx = {}, 0
    populate_bag_listbox()
    return false, why
  end
  ui.bag_err, ui.bag_loaded, ui.bag_truncated = nil, true, inv.truncated == true
  local prev_e = current_bag_entry()
  local items = {}
  for i = 1, #inv do
    local it = inv[i]
    local cnt = tonumber(it.count) or 0
    if it.row and cnt > 0 then
      local disp, internal = game.item_display_name(it.row), game.item_name(it.row)
      local title = (disp and disp ~= "" and internal and disp ~= internal)
        and string.format("%s (%s)", disp, internal) or (disp or internal or T("bag.row_fallback", { row = it.row }))
      title = clamp_text(title, 52)
      items[#items + 1] = {
        bucket = it.bucket, index = it.index, row = it.row,
        actor_key = inv.actor_key, generation = inv.generation, instance_id = it.instance_id,
        count_str = tostring(it.count or cnt),
        label = clamp_text(string.format("%s x%s [b%d#%d r%d]", title, tostring(it.count or cnt), it.bucket, it.index, it.row)),
      }
    end
  end
  table.sort(items, function(a, b)
    if a.bucket ~= b.bucket then return a.bucket < b.bucket end
    return a.index < b.index
  end)
  -- Preserve the initial selection only on the first scan. A lost
  -- selection must stay empty across automatic refreshes.
  if prev_e then bag_idx = 0 end
  bag_all = items
  if prev_e then
    for i = 1, #items do
      if same_stack(prev_e, inv, items[i]) then bag_idx = i; break end
    end
  end
  return true, populate_bag_listbox()
end

local function modify_selected_qty(add_amt)
  local e = current_bag_entry()
  if not e then set_status1("status.select_bag_first"); return end
  if not (game.inventory and game.inventory.add) then
    set_status1("status.blocked_req", { label_key = "act.add" })
    return bsx.log("gameplay_tweaks: Add blocked: approval or ServerCommands required")
  end
  local ok, why = game.inventory.add(e.row, add_amt)
  if ok then
    local lbl = item_label(e.row)
    set_status1("status.added_item", { amt = add_amt, row = e.row, label = lbl })
    bsx.log(string.format("gameplay_tweaks: Added +%d x r%d (%s)", add_amt, e.row, lbl))
    bsx.after(150, reload_bag)
  else
    set_status1("status.blocked_why", { label_key = "act.add", why = tostring(why) })
    bsx.log("gameplay_tweaks: Add blocked: " .. tostring(why))
  end
end

local function decode_snapshot(raw)
  if type(raw) == "table" then return raw end
  if type(raw) == "string" and raw ~= "" and bsx.json and bsx.json.decode then
    local ok, parsed = pcall(bsx.json.decode, raw)
    if ok and type(parsed) == "table" then return parsed end
  end
  return nil
end

local function resolve_live_bag_slot(e)
  local inv, why = game.inventory.list(512)
  if not inv then return nil, T("bag.read_failed", { why = tostring(why) }) end
  for i = 1, #inv do
    local it = inv[i]
    if same_stack(e, inv, it) and (tonumber(it.count) or 0) > 0 then return it end
  end
  return nil, T("bag.gone", { label = item_label(e.row) }), string.format("%s is no longer in bag (reloaded)", item_label(e.row))
end

local function equip_selected_bag_item()
  local e = current_bag_entry()
  if not e then set_status1("status.select_bag_first"); return end
  if not (game.equipment and game.equipment.equip) then
    set_status1("status.blocked_req", { label_key = "act.equip" })
    return bsx.log("gameplay_tweaks: Equip blocked: approval or ServerCommands required")
  end
  local live_e, slot_err, log_err = resolve_live_bag_slot(e)
  if not live_e then
    set_status1("status.blocked_why", { label_key = "act.equip", why = tostring(slot_err) })
    bsx.log("gameplay_tweaks: Equip blocked: " .. tostring(log_err or slot_err))
    pcall(reload_bag)
    return
  end
  local ok, why = game.equipment.equip(live_e.bucket, live_e.index)
  if ok then
    local lbl = item_label(live_e.row)
    set_status1("status.equipped", { label = lbl, bucket = live_e.bucket, index = live_e.index })
    bsx.log(string.format("gameplay_tweaks: Equipped %s from b%d#%d", lbl, live_e.bucket, live_e.index))
    bsx.after(180, reload_bag)
  else
    set_status1("status.blocked_why", { label_key = "act.equip", why = tostring(why) })
    bsx.log("gameplay_tweaks: Equip blocked: " .. tostring(why))
  end
end

local function remove_selected(all_in_stack)
  local e = current_bag_entry()
  if not e then set_status1("status.select_slot_first"); return end
  if not (game.inventory and game.inventory.remove) then
    set_status1("status.blocked_req", { label_key = "act.remove" })
    return bsx.log("gameplay_tweaks: Remove blocked: approval or ServerCommands required")
  end
  local live_e, slot_err, log_err = resolve_live_bag_slot(e)
  if not live_e then
    set_status1("status.blocked_why", { label_key = "act.remove", why = tostring(slot_err) })
    bsx.log("gameplay_tweaks: Remove blocked: " .. tostring(log_err or slot_err))
    pcall(reload_bag)
    return
  end
  local amount = all_in_stack and tonumber(live_e.count) or 1
  local ok, why = game.inventory.remove(live_e.bucket, live_e.index, amount)
  if ok then
    local lbl = item_label(live_e.row)
    set_status1("status.removed", { amt = amount, bucket = live_e.bucket, index = live_e.index, label = lbl })
    bsx.log(string.format("gameplay_tweaks: Queued remove x%d from b%d#%d (%s)", amount, live_e.bucket, live_e.index, lbl))
    bsx.after(150, reload_bag)
  else
    set_status1("status.blocked_why", { label_key = "act.remove", why = tostring(why) })
    bsx.log("gameplay_tweaks: Remove blocked: " .. tostring(why))
  end
end

local function refresh_snapshot_label()
  if not snapshot_status_id then return end
  local raw, why = bsx.save.get(SNAPSHOT_KEY)
  local saved = decode_snapshot(raw)
  if saved and saved.rows then
    panel:set_text(snapshot_status_id, clamp_text(T("snap.saved_count", { count = tonumber(saved.distinct) or 0 })))
  elseif why and string.find(tostring(why), "CoSave", 1, true) then
    panel:set_text(snapshot_status_id, clamp_text(T("snap.need_cosave")))
  else
    panel:set_text(snapshot_status_id, clamp_text(T("snap.none")))
  end
end

local function reset_all_extended()
  skill_xp_mult, inf_stamina, inf_mp, ammo_saving, inf_items_mode = 1.0, false, false, false, 0
  parry_scale, flight_freedom, no_timewrap_cd, menu_pause = 1.0, false, false, false
  fov_override, fov_deg, craft_cost_scale, map_zoom_scale = false, 70.0, 1.0, 1.0
  panel2:set_value(skill_xp_slider_id, 1.0); panel2:set_value(inf_stam_cb_id, false)
  panel2:set_value(inf_mp_cb_id, false); panel2:set_value(ammo_cb_id, false)
  panel2:set_items(inf_items_combo_id, T.list(INF_ITEMS_KEYS), 1)
  panel2:set_value(parry_slider_id, 1.0); panel2:set_value(flight_cb_id, false)
  panel2:set_value(timewrap_cb_id, false); panel2:set_value(menu_pause_cb_id, false)
  panel2:set_value(fov_slider_id, 70.0); panel2:set_value(craft_cost_slider_id, 1.0)
  panel2:set_value(map_zoom_slider_id, 1.0)
  if world_ready then
    local gp = game.gameplay
    if gp then
      if gp.set_skill_xp_multiplier then gp.set_skill_xp_multiplier(1.0) end
      if gp.set_stamina_cost_scale then gp.set_stamina_cost_scale(1.0) end
      if gp.set_mp_cost_scale then gp.set_mp_cost_scale(1.0) end
      if gp.set_ammo_saving then gp.set_ammo_saving(false) end
      if gp.set_infinite_items then gp.set_infinite_items(0) end
      if gp.set_parry_window_scale then gp.set_parry_window_scale(1.0) end
      if gp.set_flight_freedom then gp.set_flight_freedom(false) end
      if gp.set_no_timewrap_cooldown then gp.set_no_timewrap_cooldown(false) end
      if gp.set_menu_time_scale then gp.set_menu_time_scale(nil) end
      if gp.set_craft_cost_scale then gp.set_craft_cost_scale(1.0) end
    end
    if game.camera and game.camera.set_fov then game.camera.set_fov(nil) end
    if game.world and game.world.set_map_zoom_scale then game.world.set_map_zoom_scale(1.0) end
  end
  update_readout()
  set_status2("status.reset_p2")
end

local function apply_panel3_setting(tbl_name, label_key, log_label, fn_name, val)
  if not world_ready then set_status3("status.staged_world", { label_key = label_key }); return false end
  local tbl = game and game[tbl_name]
  local fn = tbl and tbl[fn_name]
  if not fn then set_status3("status.blocked_req", { label_key = label_key }); return false end
  local ok, why = fn(val)
  if ok then
    local log_val = val == nil and "native" or tostring(val)
    if val == nil then set_status3("status.setting_val", { label_key = label_key, val_key = "val.native" })
    else set_status3("status.setting_val", { label_key = label_key, val = tostring(val) }) end
    bsx.log(string.format("gameplay_tweaks: %s: %s", log_label, log_val))
    update_readout()
    return true
  end
  set_status3("status.blocked_why", { label_key = label_key, why = tostring(why) })
  bsx.log("gameplay_tweaks: " .. log_label .. " blocked: " .. tostring(why))
  return false
end

local function set_game_speed_preset(val)
  mw.game_speed_override = math.abs(val - 1.0) > 0.01
  mw.game_speed_val = val
  panel3:set_value(mw.game_speed_slider_id, val)
  apply_panel3_setting("world", "opt.game_speed", "Game Speed", "set_game_speed", mw.game_speed_override and val or nil)
end

local function reset_all_movement_world()
  mw.free_fly, mw.fly_speed, mw.move_speed, mw.jump_scale = false, 25.0, 1.0, 1.0
  mw.game_speed_override, mw.game_speed_val = false, 1.0
  mw.stealth_mode, mw.no_wanted_mode, mw.shop_price_mult = false, false, 1.0
  panel3:set_value(mw.free_fly_cb_id, false); panel3:set_value(mw.fly_speed_slider_id, 25.0)
  panel3:set_value(mw.move_speed_slider_id, 1.0); panel3:set_value(mw.jump_scale_slider_id, 1.0)
  panel3:set_value(mw.game_speed_slider_id, 1.0); panel3:set_value(mw.stealth_cb_id, false)
  panel3:set_value(mw.no_wanted_cb_id, false); panel3:set_value(mw.shop_price_slider_id, 1.0)
  if world_ready then
    if game.movement then
      if game.movement.set_free_fly then game.movement.set_free_fly(false) end
      if game.movement.set_fly_speed then game.movement.set_fly_speed(25.0) end
      if game.movement.set_speed then game.movement.set_speed(1.0) end
      if game.movement.set_jump_scale then game.movement.set_jump_scale(1.0) end
    end
    if game.world and game.world.set_game_speed then game.world.set_game_speed(nil) end
    if game.gameplay then
      if game.gameplay.set_stealth then game.gameplay.set_stealth(false) end
      if game.gameplay.set_no_wanted then game.gameplay.set_no_wanted(false) end
      if game.gameplay.set_shop_price_scale then game.gameplay.set_shop_price_scale(1.0) end
    end
  end
  update_readout()
  set_status3("status.reset_p3")
end

local function notify_toast(msg, level)
  if bsx.ui and bsx.ui.toast then
    pcall(bsx.ui.toast, clamp_text(msg, 159), { level = level or "info", duration_ms = 2600 })
  end
end

local function build_profile_p12(t)
  t.instant_interact, t.unbreakable_gear, t.gather_mult = instant_interact, unbreakable_gear, gather_mult
  t.damage_dealt, t.damage_taken, t.god_mode, t.keep_breath = damage_dealt, damage_taken, god_mode, keep_breath
  t.skill_xp_mult, t.inf_stamina, t.inf_mp, t.ammo_saving, t.inf_items_mode = skill_xp_mult, inf_stamina, inf_mp, ammo_saving, inf_items_mode
  t.parry_scale, t.flight_freedom, t.no_timewrap_cd, t.menu_pause = parry_scale, flight_freedom, no_timewrap_cd, menu_pause
  t.fov_override, t.fov_deg, t.craft_cost_scale, t.map_zoom_scale = fov_override, fov_deg, craft_cost_scale, map_zoom_scale
end

local function build_profile_p3(t)
  t.free_fly, t.fly_speed, t.move_speed, t.jump_scale = mw.free_fly, mw.fly_speed, mw.move_speed, mw.jump_scale
  t.game_speed_override, t.game_speed_val = mw.game_speed_override, mw.game_speed_val
  t.stealth_mode, t.no_wanted_mode, t.shop_price_mult = mw.stealth_mode, mw.no_wanted_mode, mw.shop_price_mult
end

local function apply_b(v, tgt, wid, fn) local b = v == true; tgt:set_value(wid, b); fn(b); return b end
local function apply_n(v, lo, hi, def, tgt, wid, fn) local n = clamp(tonumber(v) or def, lo, hi); tgt:set_value(wid, n); fn(n); return n end

local function apply_profile_p1(p)
  if p.instant_interact ~= nil then instant_interact = apply_b(p.instant_interact, panel, instant_cb_id, apply_interact) end
  if p.unbreakable_gear ~= nil then unbreakable_gear = apply_b(p.unbreakable_gear, panel, unbreakable_cb_id, apply_durability) end
  if p.gather_mult ~= nil then gather_mult = math.floor(apply_n(p.gather_mult, 1, 10, 1, panel, gather_slider_id, apply_gather)) end
  if p.damage_dealt ~= nil then damage_dealt = apply_n(p.damage_dealt, 0.1, 20.0, 1.0, panel, dealt_slider_id, apply_damage_dealt) end
  if p.god_mode ~= nil or p.damage_taken ~= nil then
    god_mode = p.god_mode == true
    damage_taken = god_mode and 0.0 or clamp(tonumber(p.damage_taken) or 1.0, 0.0, 5.0)
    panel:set_value(god_cb_id, god_mode); panel:set_value(taken_slider_id, damage_taken); apply_damage_taken(damage_taken, god_mode)
  end
  if p.keep_breath ~= nil then keep_breath = p.keep_breath == true; panel:set_value(breath_cb_id, keep_breath) end
end

local function ap_c(k, l, fn, v) apply_combat_setting(k, l, fn, v) end
local function ap_p3(t, k, l, fn, v) apply_panel3_setting(t, k, l, fn, v) end
local function apply_profile_p2(p)
  local b, n = apply_b, apply_n
  if p.skill_xp_mult ~= nil then skill_xp_mult = n(p.skill_xp_mult, 0.5, 20.0, 1.0, panel2, skill_xp_slider_id, function(v) ap_c("lbl.skill_xp", "Skill XP", "set_skill_xp_multiplier", v) end) end
  if p.inf_stamina ~= nil then inf_stamina = b(p.inf_stamina, panel2, inf_stam_cb_id, function(v) ap_c("lbl.stamina_cost", "Stamina Cost", "set_stamina_cost_scale", v and 0.0 or 1.0) end) end
  if p.inf_mp ~= nil then inf_mp = b(p.inf_mp, panel2, inf_mp_cb_id, function(v) ap_c("lbl.mp_cost", "MP Cost", "set_mp_cost_scale", v and 0.0 or 1.0) end) end
  if p.ammo_saving ~= nil then ammo_saving = b(p.ammo_saving, panel2, ammo_cb_id, function(v) ap_c("opt.ammo_saving", "Ammo Saving", "set_ammo_saving", v) end) end
  if p.inf_items_mode ~= nil then
    inf_items_mode = math.max(0, math.min(2, math.floor(tonumber(p.inf_items_mode) or 0)))
    panel2:set_items(inf_items_combo_id, T.list(INF_ITEMS_KEYS), inf_items_mode + 1)
    ap_c("opt.inf_items", "Infinite Items", "set_infinite_items", inf_items_mode)
  end
  if p.parry_scale ~= nil then parry_scale = n(p.parry_scale, 0.5, 5.0, 1.0, panel2, parry_slider_id, function(v) ap_c("opt.parry_window", "Parry Window", "set_parry_window_scale", v) end) end
  if p.flight_freedom ~= nil then flight_freedom = b(p.flight_freedom, panel2, flight_cb_id, function(v) ap_c("lbl.flight_freedom", "Mount Flight Freedom", "set_flight_freedom", v) end) end
  if p.no_timewrap_cd ~= nil then no_timewrap_cd = b(p.no_timewrap_cd, panel2, timewrap_cb_id, function(v) ap_c("opt.no_rest_cd", "No Rest Cooldown", "set_no_timewrap_cooldown", v) end) end
  if p.menu_pause ~= nil then menu_pause = b(p.menu_pause, panel2, menu_pause_cb_id, function(v) ap_c("lbl.menu_time_scale", "Menu Time Scale", "set_menu_time_scale", v and 0.0 or nil) end) end
  if p.fov_override ~= nil or p.fov_deg ~= nil then
    fov_override = p.fov_override == true
    fov_deg = clamp(tonumber(p.fov_deg) or 70.0, 50.0, 120.0)
    panel2:set_value(fov_slider_id, fov_deg); apply_camera_fov(fov_override and fov_deg or nil)
  end
  if p.craft_cost_scale ~= nil then craft_cost_scale = n(p.craft_cost_scale, 0.0, 1.0, 1.0, panel2, craft_cost_slider_id, function(v) ap_c("lbl.craft_cost", "Craft Cost Scale", "set_craft_cost_scale", v) end) end
  if p.map_zoom_scale ~= nil then map_zoom_scale = n(p.map_zoom_scale, 0.2, 4.0, 1.0, panel2, map_zoom_slider_id, apply_map_zoom_scale) end
end

local function apply_profile_p3(p)
  local b, n = apply_b, apply_n
  if p.free_fly ~= nil then mw.free_fly = b(p.free_fly, panel3, mw.free_fly_cb_id, function(v) ap_p3("movement", "lbl.free_fly", "Free Fly", "set_free_fly", v) end) end
  if p.fly_speed ~= nil then mw.fly_speed = n(p.fly_speed, 5.0, 150.0, 25.0, panel3, mw.fly_speed_slider_id, function(v) ap_p3("movement", "opt.fly_speed", "Fly Speed", "set_fly_speed", v) end) end
  if p.move_speed ~= nil then mw.move_speed = n(p.move_speed, 0.5, 4.0, 1.0, panel3, mw.move_speed_slider_id, function(v) ap_p3("movement", "opt.move_speed", "Move Speed", "set_speed", v) end) end
  if p.jump_scale ~= nil then mw.jump_scale = n(p.jump_scale, 0.5, 4.0, 1.0, panel3, mw.jump_scale_slider_id, function(v) ap_p3("movement", "opt.jump_boost", "Jump Boost", "set_jump_scale", v) end) end
  if p.game_speed_override ~= nil or p.game_speed_val ~= nil then
    mw.game_speed_override = p.game_speed_override == true
    mw.game_speed_val = clamp(tonumber(p.game_speed_val) or 1.0, 0.1, 3.0)
    panel3:set_value(mw.game_speed_slider_id, mw.game_speed_val); ap_p3("world", "opt.game_speed", "Game Speed", "set_game_speed", mw.game_speed_override and mw.game_speed_val or nil)
  end
  if p.stealth_mode ~= nil then mw.stealth_mode = b(p.stealth_mode, panel3, mw.stealth_cb_id, function(v) ap_p3("gameplay", "lbl.stealth", "Stealth", "set_stealth", v) end) end
  if p.no_wanted_mode ~= nil then mw.no_wanted_mode = b(p.no_wanted_mode, panel3, mw.no_wanted_cb_id, function(v) ap_p3("gameplay", "lbl.no_bounty", "No Bounty", "set_no_wanted", v) end) end
  if p.shop_price_mult ~= nil then mw.shop_price_mult = n(p.shop_price_mult, 0.0, 2.0, 1.0, panel3, mw.shop_price_slider_id, function(v) ap_p3("gameplay", "lbl.shop_price", "Shop Price", "set_shop_price_scale", v) end) end
end

local function load_selected_profile()
  local idx = math.max(1, math.min(#mw.profile_slugs, mw.profile_idx))
  local slug, prof_key = mw.profile_slugs[idx], PROFILE_KEYS[idx]
  local p = nil
  if bsx.fs and bsx.fs.read then
    local ok, raw = pcall(bsx.fs.read, "profiles/" .. slug .. ".json")
    if ok and type(raw) == "string" and raw ~= "" then p = json_decode_flat(raw) end
  end
  if not p then p = PROFILE_PRESETS[slug] end
  if not p then
    set_status3("status.profile_missing", { profile_key = prof_key })
    notify_toast(T("status.profile_missing", { profile = T(prof_key) }), "warn")
    return false
  end
  apply_profile_p1(p); apply_profile_p2(p); apply_profile_p3(p); update_readout()
  set_status3("status.profile_loaded", { profile_key = prof_key })
  bsx.log("gameplay_tweaks: Loaded profile: " .. slug)
  notify_toast(T("status.profile_loaded", { profile = T(prof_key) }), "ok")
  return true
end

local function save_selected_profile()
  if not (bsx.fs and bsx.fs.write) then set_status3("status.profile_fs_unavail"); return false end
  local idx = math.max(1, math.min(#mw.profile_slugs, mw.profile_idx))
  local slug, prof_key = mw.profile_slugs[idx], PROFILE_KEYS[idx]
  local snap = {}
  build_profile_p12(snap); build_profile_p3(snap)
  local ok, why = pcall(bsx.fs.write, "profiles/" .. slug .. ".json", json_encode_flat(snap))
  if ok then
    set_status3("status.profile_saved", { profile_key = prof_key })
    bsx.log("gameplay_tweaks: Saved profile: " .. slug)
    notify_toast(T("status.profile_saved", { profile = T(prof_key) }), "ok")
    return true
  end
  set_status3("status.profile_save_failed", { why = tostring(why) })
  notify_toast(T("status.profile_save_failed", { why = tostring(why) }), "warn")
  return false
end

local function save_all_ini()
  local kv = {
    { "InstantInteract", instant_interact }, { "UnbreakableGear", unbreakable_gear },
    { "GatherMultiplier", gather_mult }, { "DamageDealt", damage_dealt },
    { "DamageTaken", damage_taken }, { "GodMode", god_mode },
    { "AutoBreath", keep_breath }, { "MiniHud", mini_hud },
    { "SkillXpMultiplier", skill_xp_mult }, { "InfiniteStamina", inf_stamina },
    { "InfiniteMp", inf_mp }, { "AmmoSaving", ammo_saving },
    { "InfiniteItemsMode", inf_items_mode }, { "ParryWindowScale", parry_scale },
    { "FlightFreedom", flight_freedom }, { "NoTimeWrapCooldown", no_timewrap_cd },
    { "MenuPause", menu_pause }, { "CameraFovOverride", fov_override },
    { "CameraFovDeg", fov_deg }, { "CraftCostScale", craft_cost_scale },
    { "MapZoomScale", map_zoom_scale }, { "FreeFly", mw.free_fly },
    { "FreeFlyHotkey", mw.free_fly_hotkey }, { "FlySpeed", mw.fly_speed },
    { "MoveSpeed", mw.move_speed }, { "JumpScale", mw.jump_scale },
    { "GameSpeedOverride", mw.game_speed_override }, { "GameSpeed", mw.game_speed_val },
    { "Stealth", mw.stealth_mode }, { "NoWanted", mw.no_wanted_mode },
    { "ShopPriceScale", mw.shop_price_mult },
  }
  for i = 1, #kv do config.set("GameplayTweaks", kv[i][1], kv[i][2]) end
end

local function save_all_defaults_ini()
  if not (config.set and config.save) then set_status3("status.ini_unavail"); return false end
  save_all_ini()
  local ok, why = config.save()
  if ok then
    set_status3("status.ini_saved")
    bsx.log("gameplay_tweaks: Saved Gameplay Tweaks defaults to settings.ini")
    notify_toast(T("status.ini_saved"), "ok")
    return true
  end
  set_status3("status.ini_failed", { why = tostring(why) })
  notify_toast(T("status.ini_failed", { why = tostring(why) }), "warn")
  return false
end

local function toggle_free_fly()
  mw.free_fly = not mw.free_fly
  panel3:set_value(mw.free_fly_cb_id, mw.free_fly)
  if apply_panel3_setting("movement", "lbl.free_fly", "Free Fly", "set_free_fly", mw.free_fly) then
    notify_toast(T(mw.free_fly and "toast.fly_on" or "toast.fly_off"), mw.free_fly and "ok" or "info")
  end
end

local function rebind_free_fly_hotkey(new_key, persist)
  local key, prev = tostring(new_key or ""), mw.free_fly_hotkey
  if mw.free_fly_handle then pcall(function() mw.free_fly_handle:off() end); mw.free_fly_handle = nil end
  if key == "" then
    mw.free_fly_hotkey = ""
    if persist and config.set and config.save then config.set("GameplayTweaks", "FreeFlyHotkey", ""); config.save() end
    set_status3("status.hk_cleared"); notify_toast(T("status.hk_cleared"), "info")
    return true
  end
  if bsx.hotkey then
    local ok, h = pcall(bsx.hotkey, key, toggle_free_fly)
    if not ok then
      if prev ~= "" then local pok, ph = pcall(bsx.hotkey, prev, toggle_free_fly); if pok then mw.free_fly_handle = ph end end
      if mw.free_fly_hotkey_id then panel3:set_value(mw.free_fly_hotkey_id, prev) end
      set_status3("status.hk_invalid", { key = key }); notify_toast(T("status.hk_invalid", { key = key }), "warn")
      return false
    end
    mw.free_fly_handle = h
  end
  mw.free_fly_hotkey = key
  if persist and config.set and config.save then
    config.set("GameplayTweaks", "FreeFlyHotkey", key); config.save()
    notify_toast(T("status.hk_set", { key = key }), "ok")
  end
  set_status3("status.hk_set", { key = key })
  return true
end

local function build_panel1()
  if not panel then return end
  panel:clear()
  status_id = panel:text(clamp_text(T(ui.s1_key, resolve_vars(T, ui.s1_vars))))
  readout_id = panel:text(T("readout.init"))

  panel:section(T("sec.modifiers"), true)
  instant_cb_id = panel:checkbox(T("opt.instant_interact"), instant_interact, function(c) apply_interact(c) end)
  panel:same_line()
  unbreakable_cb_id = panel:checkbox(T("opt.unbreakable"), unbreakable_gear, function(c) apply_durability(c) end)
  breath_cb_id = panel:checkbox(T("opt.keep_breath"), keep_breath, function(c)
    keep_breath = c == true
    if keep_breath and not game.stats.add then return stop_breath() end
    if keep_breath then step_breath_discovery() end
    if keep_breath then
      if breath_stat_id then set_status1("status.breath_on_id", { id = breath_stat_id })
      else set_status1("status.breath_on_scan") end
    else set_status1("status.breath_off") end
    bsx.log("gameplay_tweaks: " .. (keep_breath and ("Keep Breath (O2): ON (" .. (breath_stat_id and ("id=" .. breath_stat_id) or "scanning") .. ")") or "Keep Breath (O2): OFF"))
    update_readout()
  end)
  panel:same_line()
  hud_cb_id = panel:checkbox(T("opt.mini_hud"), mini_hud, function(c) apply_mini_hud(c) end)
  gather_slider_id = panel:slider(T("opt.gather_mult"), 1.0, 10.0, gather_mult, function(v) apply_gather(v) end)
  dealt_slider_id = panel:slider(T("opt.damage_dealt"), 0.5, 10.0, clamp(damage_dealt, 0.5, 10.0), function(v) apply_damage_dealt(v) end)
  taken_slider_id = panel:slider(T("opt.damage_taken"), 0.0, 5.0, clamp(god_mode and 0.0 or damage_taken, 0.0, 5.0), function(v) apply_damage_taken(v, false) end)
  god_cb_id = panel:checkbox(T("opt.god_mode"), god_mode, function(c)
    god_mode = c == true
    local target = god_mode and 0.0 or 1.0
    panel:set_value(taken_slider_id, target)
    apply_damage_taken(target, true)
  end)
  panel:same_line()
  panel:button(T("btn.reset_gameplay"), function()
    instant_interact, unbreakable_gear, keep_breath, god_mode = false, false, false, false
    gather_mult, damage_dealt, damage_taken = 1, 1.0, 1.0
    panel:set_value(instant_cb_id, false); panel:set_value(unbreakable_cb_id, false)
    panel:set_value(breath_cb_id, false); panel:set_value(god_cb_id, false)
    panel:set_value(gather_slider_id, 1.0); panel:set_value(dealt_slider_id, 1.0); panel:set_value(taken_slider_id, 1.0)
    if world_ready and game.gameplay then
      if game.gameplay.set_interact_hold then game.gameplay.set_interact_hold(nil) end
      if game.gameplay.set_durability_wear then game.gameplay.set_durability_wear(1.0) end
      if game.gameplay.set_gather_multiplier then game.gameplay.set_gather_multiplier(1) end
      if game.gameplay.set_damage_dealt then game.gameplay.set_damage_dealt(1.0) end
      if game.gameplay.set_damage_taken then game.gameplay.set_damage_taken(1.0) end
    end
    update_readout(); set_status1("status.reset_p1")
    bsx.log("gameplay_tweaks: reset gameplay modifiers")
  end)
  panel:end_section()

  panel:section(T("sec.bag"), true)
  bag_summary_id = panel:text(format_bag_summary())
  panel:button(T("btn.load_bag"), function()
    local ok, res = reload_bag()
    if ok then set_status1("status.bag_loaded", { count = res })
    else set_status1("bag.read_failed", { why = tostring(res) }) end
  end)
  bag_listbox_id = panel:listbox(T("list.bag_items"), { { label = T("bag.list_press_load"), category = T("cat.info") } }, { height = 240, searchable = true }, function(idx)
    bag_idx = idx; update_selected_bag_info()
  end)
  selected_info_id = panel:text(T("bag.selected_empty"))
  panel:button("+1", function() modify_selected_qty(1) end)
  panel:same_line()
  panel:button("+10", function() modify_selected_qty(10) end)
  panel:same_line()
  panel:button(T("btn.equip_selected"), equip_selected_bag_item)
  panel:button(T("btn.remove_1"), function() remove_selected(false) end)
  panel:same_line()
  panel:button(T("btn.remove_stack"), function() remove_selected(true) end)
  snapshot_status_id = panel:text(T("snap.none"))
  panel:button(T("btn.save_snapshot"), function()
    local inv, why = game.inventory.list(512)
    if not inv then set_status1("status.snap_failed", { why = tostring(why) }); return bsx.log("gameplay_tweaks: Snapshot failed: " .. tostring(why)) end
    local rows, labels, distinct = {}, {}, 0
    for i = 1, #inv do
      local it, cnt = inv[i], tonumber(inv[i].count) or 0
      if it.row and cnt > 0 then
        local k = tostring(it.row)
        if not rows[k] then rows[k], labels[k], distinct = 0, item_label(it.row), distinct + 1 end
        rows[k] = rows[k] + cnt
      end
    end
    local payload = (bsx.json and bsx.json.encode) and bsx.json.encode({ distinct = distinct, rows = rows, labels = labels, saved_at = os.time() }) or ""
    local ok, save_why = bsx.save.set(SNAPSHOT_KEY, payload)
    if ok then
      panel:set_text(snapshot_status_id, clamp_text(T("snap.saved_count", { count = distinct })))
      set_status1("status.snap_saved")
      bsx.log(string.format("gameplay_tweaks: saved bag snapshot (%d distinct item rows)", distinct))
    else
      panel:set_text(snapshot_status_id, clamp_text(T("status.snap_blocked", { why = tostring(save_why) })))
      set_status1("status.snap_blocked", { why = tostring(save_why) })
      bsx.log("gameplay_tweaks: Snapshot blocked: " .. tostring(save_why))
    end
  end)
  panel:same_line()
  panel:button(T("btn.log_diff"), function()
    local raw, why = bsx.save.get(SNAPSHOT_KEY)
    local saved = decode_snapshot(raw)
    if not saved or type(saved.rows) ~= "table" then
      if why then
        panel:set_text(snapshot_status_id, clamp_text(T("status.diff_unavail", { why = tostring(why) })))
        set_status1("status.diff_unavail", { why = tostring(why) })
        return bsx.log("gameplay_tweaks: Diff unavailable: " .. tostring(why))
      end
      panel:set_text(snapshot_status_id, clamp_text(T("status.diff_none")))
      set_status1("status.diff_none")
      return bsx.log("gameplay_tweaks: No saved bag snapshot yet")
    end
    local inv, inv_why = game.inventory.list(512)
    if not inv then set_status1("status.diff_failed", { why = tostring(inv_why) }); return bsx.log("gameplay_tweaks: Diff failed: " .. tostring(inv_why)) end
    local now_rows, seen = {}, {}
    for i = 1, #inv do
      local it, cnt = inv[i], tonumber(inv[i].count) or 0
      if it.row and cnt > 0 then local k = tostring(it.row); now_rows[k], seen[k] = (now_rows[k] or 0) + cnt, true end
    end
    for k, _ in pairs(saved.rows) do seen[k] = true end
    local changes = 0
    for k, _ in pairs(seen) do
      local prev_c, curr_c = tonumber(saved.rows[k]) or 0, tonumber(now_rows[k]) or 0
      if curr_c ~= prev_c then
        changes = changes + 1
        local r = tonumber(k)
        local lbl = (r and item_label(r)) or (saved.labels and saved.labels[k]) or ("Row " .. k)
        bsx.log(string.format("gameplay_tweaks: diff [%s] %s: %d -> %d (%+d)", k, lbl, prev_c, curr_c, curr_c - prev_c))
      end
    end
    panel:set_text(snapshot_status_id, clamp_text(T("status.diff_summary", { count = changes })))
    set_status1("status.diff_summary", { count = changes })
    if changes == 0 then bsx.log("gameplay_tweaks: bag matches saved snapshot (0 changes)") end
  end)
  panel:end_section()
  populate_bag_listbox()
  if world_ready then refresh_snapshot_label(); update_readout() end
end

local function build_panel2()
  if not panel2 then return end
  panel2:clear()
  status2_id = panel2:text(clamp_text(T(ui.s2_key, resolve_vars(T, ui.s2_vars))))

  panel2:section(T("sec.resources"), true)
  skill_xp_slider_id = panel2:slider(T("opt.skill_xp"), 0.5, 20.0, clamp(skill_xp_mult, 0.5, 20.0), function(val)
    skill_xp_mult = math.floor(clamp(val, 0.5, 20.0) * 10 + 0.5) / 10
    apply_combat_setting("lbl.skill_xp", "Skill XP", "set_skill_xp_multiplier", skill_xp_mult)
  end)
  inf_stam_cb_id = panel2:checkbox(T("opt.inf_stamina"), inf_stamina, function(on)
    inf_stamina = on == true
    apply_combat_setting("lbl.stamina_cost", "Stamina Cost", "set_stamina_cost_scale", inf_stamina and 0.0 or 1.0)
  end)
  panel2:same_line()
  inf_mp_cb_id = panel2:checkbox(T("opt.inf_mp"), inf_mp, function(on)
    inf_mp = on == true
    apply_combat_setting("lbl.mp_cost", "MP Cost", "set_mp_cost_scale", inf_mp and 0.0 or 1.0)
  end)
  ammo_cb_id = panel2:checkbox(T("opt.ammo_saving"), ammo_saving, function(on)
    ammo_saving = on == true
    apply_combat_setting("opt.ammo_saving", "Ammo Saving", "set_ammo_saving", ammo_saving)
  end)
  inf_items_combo_id = panel2:combo(T("opt.inf_items"), T.list(INF_ITEMS_KEYS), inf_items_mode + 1, function(idx)
    inf_items_mode = math.max(0, math.min(2, math.floor(idx - 1)))
    apply_combat_setting("opt.inf_items", "Infinite Items", "set_infinite_items", inf_items_mode)
  end)
  craft_cost_slider_id = panel2:slider(T("opt.craft_cost"), 0.0, 1.0, craft_cost_scale, function(val)
    craft_cost_scale = math.floor(clamp(val, 0.0, 1.0) * 20 + 0.5) / 20
    apply_combat_setting("lbl.craft_cost", "Craft Cost Scale", "set_craft_cost_scale", craft_cost_scale)
  end)
  panel2:end_section()

  panel2:section(T("sec.combat_freedom"), true)
  parry_slider_id = panel2:slider(T("opt.parry_window"), 0.5, 5.0, parry_scale, function(val)
    parry_scale = math.floor(clamp(val, 0.5, 5.0) * 10 + 0.5) / 10
    apply_combat_setting("opt.parry_window", "Parry Window", "set_parry_window_scale", parry_scale)
  end)
  flight_cb_id = panel2:checkbox(T("opt.flight_freedom"), flight_freedom, function(on)
    flight_freedom = on == true
    apply_combat_setting("lbl.flight_freedom", "Mount Flight Freedom", "set_flight_freedom", flight_freedom)
  end)
  panel2:same_line()
  timewrap_cb_id = panel2:checkbox(T("opt.no_rest_cd"), no_timewrap_cd, function(on)
    no_timewrap_cd = on == true
    apply_combat_setting("opt.no_rest_cd", "No Rest Cooldown", "set_no_timewrap_cooldown", no_timewrap_cd)
  end)
  menu_pause_cb_id = panel2:checkbox(T("opt.menu_pause"), menu_pause, function(on)
    menu_pause = on == true
    apply_combat_setting("lbl.menu_time_scale", "Menu Time Scale", "set_menu_time_scale", menu_pause and 0.0 or nil)
  end)
  panel2:end_section()

  panel2:section(T("sec.camera_map"), true)
  fov_slider_id = panel2:slider(T("opt.camera_fov"), 50.0, 120.0, clamp(fov_deg, 50.0, 120.0), function(val)
    fov_override, fov_deg = true, math.floor(clamp(val, 50.0, 120.0) + 0.5)
    apply_camera_fov(fov_deg)
  end)
  map_zoom_slider_id = panel2:slider(T("opt.map_zoom"), 0.2, 4.0, clamp(map_zoom_scale, 0.2, 4.0), function(val)
    map_zoom_scale = math.floor(clamp(val, 0.2, 4.0) * 20 + 0.5) / 20
    apply_map_zoom_scale(map_zoom_scale)
  end)
  panel2:button(T("btn.reset_fov"), function()
    fov_override, fov_deg = false, 70.0
    panel2:set_value(fov_slider_id, 70.0)
    apply_camera_fov(nil)
  end)
  panel2:same_line()
  panel2:button(T("btn.reset_extended"), reset_all_extended)
  panel2:end_section()
end

local function build_panel3()
  if not panel3 then return end
  panel3:clear()
  mw.status_id = panel3:text(clamp_text(T(ui.s3_key, resolve_vars(T, ui.s3_vars))))

  panel3:section(T("sec.movement"), true)
  mw.free_fly_cb_id = panel3:checkbox(T("opt.free_fly"), mw.free_fly, function(on)
    mw.free_fly = on == true
    apply_panel3_setting("movement", "lbl.free_fly", "Free Fly", "set_free_fly", mw.free_fly)
  end)
  mw.free_fly_hotkey_id = panel3:hotkey(T("opt.free_fly_hk"), mw.free_fly_hotkey, function(k) rebind_free_fly_hotkey(k, true) end)
  mw.fly_speed_slider_id = panel3:slider(T("opt.fly_speed"), 5.0, 150.0, clamp(mw.fly_speed, 5.0, 150.0), function(val)
    mw.fly_speed = math.floor(clamp(val, 5.0, 150.0) + 0.5)
    apply_panel3_setting("movement", "opt.fly_speed", "Fly Speed", "set_fly_speed", mw.fly_speed)
  end)
  mw.move_speed_slider_id = panel3:slider(T("opt.move_speed"), 0.5, 4.0, clamp(mw.move_speed, 0.5, 4.0), function(val)
    mw.move_speed = math.floor(clamp(val, 0.5, 4.0) * 10 + 0.5) / 10
    apply_panel3_setting("movement", "opt.move_speed", "Move Speed", "set_speed", mw.move_speed)
  end)
  mw.jump_scale_slider_id = panel3:slider(T("opt.jump_boost"), 0.5, 4.0, clamp(mw.jump_scale, 0.5, 4.0), function(val)
    mw.jump_scale = math.floor(clamp(val, 0.5, 4.0) * 10 + 0.5) / 10
    apply_panel3_setting("movement", "opt.jump_boost", "Jump Boost", "set_jump_scale", mw.jump_scale)
  end)
  panel3:end_section()

  panel3:section(T("sec.time_stealth_shops"), true)
  mw.game_speed_slider_id = panel3:slider(T("opt.game_speed"), 0.1, 3.0, clamp(mw.game_speed_val, 0.1, 3.0), function(val)
    local snapped = math.floor(clamp(val, 0.1, 3.0) * 20 + 0.5) / 20
    mw.game_speed_override, mw.game_speed_val = math.abs(snapped - 1.0) > 0.01, snapped
    apply_panel3_setting("world", "opt.game_speed", "Game Speed", "set_game_speed", mw.game_speed_override and snapped or nil)
  end)
  panel3:button("0.25x", function() set_game_speed_preset(0.25) end)
  panel3:same_line()
  panel3:button("0.5x", function() set_game_speed_preset(0.5) end)
  panel3:same_line()
  panel3:button("1x", function() set_game_speed_preset(1.0) end)
  panel3:same_line()
  panel3:button("2x", function() set_game_speed_preset(2.0) end)
  mw.stealth_cb_id = panel3:checkbox(T("opt.stealth"), mw.stealth_mode, function(on)
    mw.stealth_mode = on == true
    apply_panel3_setting("gameplay", "lbl.stealth", "Stealth", "set_stealth", mw.stealth_mode)
  end)
  panel3:same_line()
  mw.no_wanted_cb_id = panel3:checkbox(T("opt.no_bounty"), mw.no_wanted_mode, function(on)
    mw.no_wanted_mode = on == true
    apply_panel3_setting("gameplay", "lbl.no_bounty", "No Bounty", "set_no_wanted", mw.no_wanted_mode)
  end)
  mw.shop_price_slider_id = panel3:slider(T("opt.shop_price"), 0.0, 2.0, clamp(mw.shop_price_mult, 0.0, 2.0), function(val)
    mw.shop_price_mult = math.floor(clamp(val, 0.0, 2.0) * 10 + 0.5) / 10
    apply_panel3_setting("gameplay", "lbl.shop_price", "Shop Price", "set_shop_price_scale", mw.shop_price_mult)
  end)
  panel3:button(T("btn.reset_mw"), reset_all_movement_world)
  panel3:end_section()

  panel3:section(T("sec.profiles"), true)
  mw.profile_combo_id = panel3:combo(T("opt.profile"), T.list(PROFILE_KEYS), mw.profile_idx, function(idx)
    mw.profile_idx = math.max(1, math.min(#mw.profile_slugs, math.floor(idx)))
  end)
  panel3:button(T("btn.load_profile"), load_selected_profile)
  panel3:same_line()
  panel3:button(T("btn.save_profile"), save_selected_profile)
  panel3:button(T("btn.save_ini"), save_all_defaults_ini)
  panel3:end_section()
end

build_panel1(); build_panel2(); build_panel3()

bsx.on("language_changed", function()
  if panel and panel:active() then panel:set_title(T("ui.title1")); build_panel1() end
  if panel2 and panel2:active() then panel2:set_title(T("ui.title2")); build_panel2() end
  if panel3 and panel3:active() then panel3:set_title(T("ui.title3")); build_panel3() end
  if hud_panel and hud_panel:active() then hud_panel:set_title(T("ui.hud_title")); update_readout() end
end)

if mw.free_fly_hotkey ~= "" and bsx.hotkey then
  local ok, h = pcall(bsx.hotkey, mw.free_fly_hotkey, toggle_free_fly)
  if ok then mw.free_fly_handle = h end
end

local function apply_initial_settings()
  if initial_applied then return end
  initial_applied = true
  if mini_hud then apply_mini_hud(true) end
  if instant_interact then apply_interact(true) end
  if unbreakable_gear then apply_durability(true) end
  if gather_mult > 1 then apply_gather(gather_mult) end
  if damage_dealt ~= 1.0 then apply_damage_dealt(damage_dealt) end
  if god_mode or damage_taken ~= 1.0 then apply_damage_taken(god_mode and 0.0 or damage_taken, god_mode) end
  if skill_xp_mult ~= 1.0 then apply_combat_setting("lbl.skill_xp", "Skill XP", "set_skill_xp_multiplier", skill_xp_mult) end
  if inf_stamina then apply_combat_setting("lbl.stamina_cost", "Stamina Cost", "set_stamina_cost_scale", 0.0) end
  if inf_mp then apply_combat_setting("lbl.mp_cost", "MP Cost", "set_mp_cost_scale", 0.0) end
  if ammo_saving then apply_combat_setting("opt.ammo_saving", "Ammo Saving", "set_ammo_saving", true) end
  if inf_items_mode > 0 then apply_combat_setting("opt.inf_items", "Infinite Items", "set_infinite_items", inf_items_mode) end
  if parry_scale ~= 1.0 then apply_combat_setting("opt.parry_window", "Parry Window", "set_parry_window_scale", parry_scale) end
  if flight_freedom then apply_combat_setting("lbl.flight_freedom", "Mount Flight Freedom", "set_flight_freedom", true) end
  if no_timewrap_cd then apply_combat_setting("opt.no_rest_cd", "No Rest Cooldown", "set_no_timewrap_cooldown", true) end
  if menu_pause then apply_combat_setting("lbl.menu_time_scale", "Menu Time Scale", "set_menu_time_scale", 0.0) end
  if fov_override then apply_camera_fov(fov_deg) end
  if craft_cost_scale ~= 1.0 then apply_combat_setting("lbl.craft_cost", "Craft Cost Scale", "set_craft_cost_scale", craft_cost_scale) end
  if map_zoom_scale ~= 1.0 then apply_map_zoom_scale(map_zoom_scale) end
  if mw.fly_speed ~= 25.0 then apply_panel3_setting("movement", "opt.fly_speed", "Fly Speed", "set_fly_speed", mw.fly_speed) end
  if mw.free_fly then apply_panel3_setting("movement", "lbl.free_fly", "Free Fly", "set_free_fly", true) end
  if mw.move_speed ~= 1.0 then apply_panel3_setting("movement", "opt.move_speed", "Move Speed", "set_speed", mw.move_speed) end
  if mw.jump_scale ~= 1.0 then apply_panel3_setting("movement", "opt.jump_boost", "Jump Boost", "set_jump_scale", mw.jump_scale) end
  if mw.game_speed_override then apply_panel3_setting("world", "opt.game_speed", "Game Speed", "set_game_speed", mw.game_speed_val) end
  if mw.stealth_mode then apply_panel3_setting("gameplay", "lbl.stealth", "Stealth", "set_stealth", true) end
  if mw.no_wanted_mode then apply_panel3_setting("gameplay", "lbl.no_bounty", "No Bounty", "set_no_wanted", true) end
  if mw.shop_price_mult ~= 1.0 then apply_panel3_setting("gameplay", "lbl.shop_price", "Shop Price", "set_shop_price_scale", mw.shop_price_mult) end
  refresh_snapshot_label(); update_readout()
end

local function on_world_entered()
  if world_ready then return end
  world_ready = true
  apply_initial_settings()
  pcall(reload_bag)
  if not logged_ready then
    logged_ready = true
    set_status1("status.ready"); set_status2("status.ready"); set_status3("status.ready")
    bsx.log("GAMEPLAY_TWEAKS_READY")
  end
end

local function sync_world_ready()
  if world_ready then return end
  local ps = game.player_state()
  if ps and ps.world_ready then on_world_entered() end
end

local function on_world_left()
  world_ready, logged_ready, initial_applied = false, false, false
  bag_all, bag_idx, ui.bag_loaded, ui.bag_err = {}, 0, false, nil
  populate_bag_listbox()
  set_status1("status.waiting"); set_status2("status.waiting_p2"); set_status3("status.waiting_p3")
end

bsx.on("world_ready", on_world_entered)
bsx.on("save_loaded", function() refresh_snapshot_label() end)
bsx.on("save_load", on_world_left)
pcall(bsx.on, "load_request", on_world_left)
pcall(bsx.on, "title_screen", on_world_left)

local last_keep_poll, last_ui_poll = 0, 0
bsx.on("frame", function()
  if not logged_panel then
    logged_panel = true
    bsx.log("gameplay_tweaks: panel active dev=" .. tostring(bsx.dev_mode))
  end
  sync_world_ready()
  if not world_ready then return end
  if not breath_scan_done and breath_stat_id == nil then step_breath_discovery() end
  local now = os.clock()
  if keep_breath and (now - last_keep_poll >= 0.08) then
    last_keep_poll = now; apply_keep_breath()
  end
  if now - last_ui_poll >= 1.0 then
    last_ui_poll = now; update_readout()
  end
end)
