-- Auto-Eat Food & Consumable Lifesaver (Changes tier, Lua API 7+)
local T = bsx.i18n.load()

local SEC = "AutoEat"
local enabled = config.bool(SEC, "Enabled", true)
local selected_row = config.int(SEC, "FoodRow", 0)
local fallback_next = config.bool(SEC, "FallbackNext", true)
local show_border = config.bool(SEC, "LowHpBorder", true)
local food_only = config.bool(SEC, "FoodOnly", true)
local hp_pct_trigger = math.max(10, math.min(95, config.int(SEC, "TriggerPct", 45)))
local cooldown_sec = math.max(1.0, math.min(30.0, config.float(SEC, "CooldownSec", 5.0)))

local last_use, world_up, requests = -999.0, false, 0
local bag_items, bag_idx = {}, 1
local failed_rows = {}
local pending_sample
local FAIL_BACKOFF_SEC = 30.0
local FOOD_TERMS = {
    "food", "meal", "bread", "meat", "steak", "stew", "soup", "pie", "cheese", "fish",
    "fruit", "apple", "berry", "jerky", "roast", "cook", "eat", "ration", "drink", "wine",
    "ale", "tea", "potion", "elixir", "tonic", "herb", "bandage", "salve", "heal", "hp", "recover"
}
local IS_FOOD_TERM = {}
for i = 1, #FOOD_TERMS do IS_FOOD_TERM[FOOD_TERMS[i]] = true end

local p = bsx.ui.panel(T("panel.title"))
local status_lbl
local sel_lbl
local bag_listbox
local lang_handle = nil
local last_status_state = { kind = "waiting_world" }

local cfg_dirty = false
local function flush_settings()
    if not cfg_dirty then return end
    cfg_dirty = false
    if config and config.save then pcall(config.save) end
end
local function save_settings()
    config.set(SEC, "Enabled", enabled)
    config.set(SEC, "FoodRow", selected_row)
    config.set(SEC, "FallbackNext", fallback_next)
    config.set(SEC, "LowHpBorder", show_border)
    config.set(SEC, "FoodOnly", food_only)
    config.set(SEC, "TriggerPct", hp_pct_trigger)
    config.set(SEC, "CooldownSec", cooldown_sec)
    cfg_dirty = true
end
if bsx.every then bsx.every(350, flush_settings) end
function on_unload()
    flush_settings()
    if lang_handle and lang_handle.off then
        pcall(function() lang_handle:off() end)
        lang_handle = nil
    end
end

local function trim_text(s, n)
    s = tostring(s or ""):gsub("[%z\1-\31]", " ")
    if #s <= n then return s end
    local cap = math.max(1, n - 2)
    while cap > 1 do
        local b = string.byte(s, cap + 1)
        if not b or b < 0x80 or b >= 0xC0 then break end
        cap = cap - 1
    end
    return string.sub(s, 1, cap) .. ".."
end

local function render_status()
    if not status_lbl then return end
    local st = last_status_state
    if st.kind == "enter_world" then
        p:set_text(status_lbl, trim_text(T("status.enter_world"), 127))
    elseif st.kind == "bag_scan" then
        p:set_text(status_lbl, trim_text(T("status.bag_scan", { count = #bag_items, requests = requests }), 127))
    elseif st.kind == "requested" then
        p:set_text(status_lbl, trim_text(T("status.requested", { item = st.item or "", requests = requests }), 127))
    elseif st.kind == "use_failed" then
        local reason = st.reason_key and T(st.reason_key) or tostring(st.reason or T("err.cooldown_unusable"))
        p:set_text(status_lbl, trim_text(T("status.use_failed", { reason = reason }), 127))
    else
        p:set_text(status_lbl, trim_text(T("status.waiting_world"), 127))
    end
end

local function set_status_state(st)
    last_status_state = st
    render_status()
end

-- Runs three times for every item in the bag: look each word up once instead of
-- searching the text for every term, or a full bag takes longer than the time limit.
local function matches_food_terms(txt)
    for word in tostring(txt or ""):lower():gmatch("%w+") do
        if IS_FOOD_TERM[word] then return true end
    end
    return false
end

local function get_learned_heal(row)
    if not row or row <= 0 then return 0 end
    return config.int("FoodHeals", "r_" .. tostring(row), 0) or 0
end

local function classify_item(disp, internal, cat_name, item_type, cd_ms)
    if matches_food_terms(cat_name) or matches_food_terms(disp) or matches_food_terms(internal) then
        local lo = (tostring(disp or "") .. " " .. tostring(internal or "") .. " " .. tostring(cat_name or "")):lower()
        if lo:find("potion", 1, true) or lo:find("elixir", 1, true) or lo:find("tonic", 1, true) then
            return T("cat.potions"), true
        end
        return T("cat.food"), true
    end
    if (cd_ms and cd_ms > 0) or item_type == 1 or item_type == 2 or item_type == 3 then
        return T("cat.consumables"), true
    end
    return (cat_name and #cat_name > 0) and cat_name or T("cat.other"), false
end

local function update_selected_label()
    if not sel_lbl then return end
    local cur = bag_items[bag_idx]
    if not cur and selected_row > 0 then
        for i = 1, #bag_items do
            if bag_items[i].row == selected_row then cur = bag_items[i]; bag_idx = i; break end
        end
    end
    if cur then
        local heal = get_learned_heal(cur.row)
        local htxt = (heal > 0) and T("meta.heal_est", { heal = heal }) or T("meta.untested_heal")
        local cd_txt = (cur.cd_ms > 0) and T("meta.cd_sec", { sec = string.format("%.1f", cur.cd_ms / 1000.0) }) or T("meta.instant")
        p:set_text(sel_lbl, trim_text(T("sel.active", {
            title = cur.title,
            count = cur.count,
            heal = htxt,
            cd = cd_txt,
            row = cur.row,
        }), 127))
    elseif selected_row > 0 then
        local nm = game.item_display_name(selected_row) or game.item_name(selected_row) or T("meta.row_fallback", { row = selected_row })
        p:set_text(sel_lbl, trim_text(T("sel.not_in_bag", { name = nm, row = selected_row }), 127))
    elseif #bag_items > 0 or world_up then
        p:set_text(sel_lbl, trim_text(T("sel.pick_below"), 127))
    else
        p:set_text(sel_lbl, trim_text(T("sel.none"), 127))
    end
end

local function refresh_bag(silent)
    if not world_up then
        if not silent then set_status_state({ kind = "enter_world" }) end
        return
    end
    local bag = game.inventory and game.inventory.list and game.inventory.list(512) or nil
    if not bag then
        bag_items, bag_idx = {}, 0
        update_selected_label()
        p:set_items(bag_listbox, { { label = T("list.bag_unavailable"), category = T("cat.info") } }, 0)
        return
    end
    local items, payload, pick = {}, {}, 1
    local found_saved = false
    for i = 1, #bag do
        local it = bag[i]
        local row = tonumber(it.row) or 0
        local cnt = tonumber(it.count) or 0
        if row > 0 and cnt > 0 then
            local disp = game.item_display_name and game.item_display_name(row) or ""
            local internal = game.item_name and game.item_name(row) or ""
            local info = game.item_info and game.item_info(row) or nil
            local cat_row = info and info.category_row or 0
            local item_type = info and info.item_type or 0
            local cd_ms = info and info.cooldown_ms or 0
            local cat_info = (cat_row > 0 and game.categories and game.categories.info) and game.categories.info(cat_row) or nil
            local cat_name = (cat_info and type(cat_info.name) == "string") and cat_info.name or ""
            local cat_label, is_food_like = classify_item(disp, internal, cat_name, item_type, cd_ms)
            if (not food_only) or is_food_like then
                local title = (disp ~= "" and internal ~= "" and disp ~= internal)
                    and string.format("%s (%s)", disp, internal) or (disp ~= "" and disp or (internal ~= "" and internal or T("meta.row_fallback", { row = row })))
                local heal = get_learned_heal(row)
                local htxt = (heal > 0) and (" | " .. T("meta.heal_est", { heal = heal })) or ""
                local ctxt = (cd_ms > 0) and (" | " .. T("meta.sec_short", { sec = string.format("%.1f", cd_ms / 1000.0) })) or ""
                local entry = {
                    row = row, bucket = it.bucket, index = it.index, count = cnt,
                    title = title, category = cat_label, cd_ms = cd_ms, is_food = is_food_like,
                }
                items[#items + 1] = entry
                payload[#payload + 1] = {
                    label = trim_text(string.format("%s x%d%s%s", title, cnt, htxt, ctxt), 120),
                    category = cat_label,
                }
                if selected_row > 0 and row == selected_row then
                    pick = #items
                    found_saved = true
                end
            end
        end
    end
    bag_items = items
    if #payload == 0 then
        bag_idx = 0
        p:set_items(bag_listbox, { { label = food_only and T("list.no_food_found") or T("list.bag_empty"), category = T("cat.info") } }, 0)
    else
        bag_idx = found_saved and pick or 0
        if not found_saved and selected_row == 0 then
            selected_row = bag_items[1].row
            bag_idx = 1
        end
        p:set_items(bag_listbox, payload, bag_idx)
    end
    update_selected_label()
    if not silent then
        set_status_state({ kind = "bag_scan" })
    end
end

local function is_row_in_backoff(row)
    local t = failed_rows[row]
    return t ~= nil and (os.clock() - t) < FAIL_BACKOFF_SEC
end

local function make_live_entry(bag, it, disp, internal)
    local d = (disp and disp ~= "") and disp or (game.item_display_name and game.item_display_name(it.row) or "")
    local n = (internal and internal ~= "") and internal or (game.item_name and game.item_name(it.row) or "")
    local title = (d ~= "" and n ~= "" and d ~= n)
        and string.format("%s (%s)", d, n) or (d ~= "" and d or (n ~= "" and n or T("meta.row_fallback", { row = it.row })))
    return {
        actor_key = bag.actor_key, generation = bag.generation, instance_id = it.instance_id,
        row = it.row, bucket = it.bucket, index = it.index, title = title, count = tonumber(it.count),
    }
end

local function find_live_slot_for_row(bag, target_row)
    if not bag or not target_row or target_row <= 0 then return nil end
    for i = 1, #bag do
        local it = bag[i]
        if it.row == target_row and (tonumber(it.count) or 0) > 0 then
            return make_live_entry(bag, it)
        end
    end
    return nil
end

-- An accepted use request alone cannot tell us whether the player ate anything.
local function saw_one_used(live)
    local bag = game.inventory.list(512)
    if not bag or live.actor_key ~= bag.actor_key or live.generation ~= bag.generation then return false end
    for i = 1, #bag do
        local it = bag[i]
        if it.row == live.row and it.instance_id == live.instance_id then
            return tonumber(it.count) == live.count - 1
        end
    end
    return false -- A vanished stack might have moved or been discarded.
end

local function try_use_entry(entry, reason_tag)
    if not entry or not (game.request and game.request.use_item) then
        return false, nil, "err.use_unavailable"
    end
    local bag = game.inventory and game.inventory.list and game.inventory.list(512) or nil
    if not bag or not entry.actor_key or not entry.generation
       or entry.actor_key ~= bag.actor_key or entry.generation ~= bag.generation then
        return false, nil, "err.not_in_bag"
    end
    local live = find_live_slot_for_row(bag, entry.row)
    if not live or (tonumber(live.bucket) == nil) or (tonumber(live.index) == nil) then
        return false, nil, "err.not_in_bag"
    end
    local actor = game.player and game.player() or nil
    local hp_before = (actor and game.stats and game.stats.read) and game.stats.read(actor, 0) or nil
    local ok, err = game.request.use_item(live.bucket, live.index)
    if ok then
        failed_rows[live.row] = nil
        last_use = os.clock()
        requests = requests + 1
        local row_used = live.row
        local title_used = live.title
        bsx.ui.toast(trim_text(T("toast.requested", { reason = reason_tag, item = title_used }), 159), { level = "info" })
        set_status_state({ kind = "requested", item = title_used })
        local overlapping = pending_sample ~= nil
        pending_sample = live
        if live.instance_id and hp_before and type(hp_before.current) == "number" then
            local bcur = hp_before.current
            bsx.after(1500, function()
                if pending_sample ~= live then return end
                pending_sample = nil
                if overlapping or not saw_one_used(live) then return refresh_bag(true) end
                local act2 = game.player and game.player() or nil
                local hp_after = (act2 and game.stats and game.stats.read) and game.stats.read(act2, 0) or nil
                if hp_after and type(hp_after.current) == "number" then
                    local gained = math.floor((hp_after.current - bcur) / 1000.0 + 0.5)
                    if gained > 0 then
                        config.set("FoodHeals", "r_" .. tostring(row_used), gained)
                        cfg_dirty = true
                    end
                end
                refresh_bag(true)
            end)
        else
            pending_sample = nil
            bsx.after(400, function() refresh_bag(true) end)
        end
        return true, nil, nil
    end
    failed_rows[live.row] = os.clock()
    local log_msg = tostring(err or "cooldown or unusable item")
    bsx.log(string.format("auto_potion_lifesaver: use_item failed row=%s b=%s i=%s: %s",
        tostring(live.row), tostring(live.bucket), tostring(live.index), log_msg))
    if err and tostring(err) ~= "" then
        return false, tostring(err), nil
    end
    return false, nil, "err.cooldown_unusable"
end

local function find_eat_candidate()
    local bag = game.inventory and game.inventory.list and game.inventory.list(512) or nil
    if not bag then return nil end
    if selected_row > 0 and not is_row_in_backoff(selected_row) then
        local chosen = find_live_slot_for_row(bag, selected_row)
        if chosen then return chosen end
    end
    if fallback_next then
        for i = 1, #bag do
            local it = bag[i]
            local row = tonumber(it.row) or 0
            local cnt = tonumber(it.count) or 0
            if row > 0 and cnt > 0 and not is_row_in_backoff(row) then
                local disp = game.item_display_name and game.item_display_name(row) or ""
                local internal = game.item_name and game.item_name(row) or ""
                local info = game.item_info and game.item_info(row) or nil
                local cat_row = info and info.category_row or 0
                local item_type = info and info.item_type or 0
                local cd_ms = info and info.cooldown_ms or 0
                local cat_info = (cat_row > 0 and game.categories and game.categories.info) and game.categories.info(cat_row) or nil
                local cat_name = (cat_info and type(cat_info.name) == "string") and cat_info.name or ""
                local _, is_food_like = classify_item(disp, internal, cat_name, item_type, cd_ms)
                if is_food_like then
                    return make_live_entry(bag, it, disp, internal)
                end
            end
        end
    end
    return nil
end

local function draw_low_hp_border(on)
    bsx.draw.clear()
    if not (on and show_border) then return end
    local sys = bsx.system.info()
    bsx.draw.rect(2, 2, sys.viewport_w - 4, sys.viewport_h - 4, "#D7263DAA", false, 8)
end

local function build_ui()
    status_lbl = p:text(trim_text(T("status.waiting_world"), 127))
    sel_lbl = p:text(trim_text(T("sel.none"), 127))

    p:checkbox(T("cb.enable"), enabled, function(v) enabled = (v == true); save_settings() end)
    p:same_line()
    p:checkbox(T("cb.fallback"), fallback_next, function(v) fallback_next = (v == true); save_settings() end)
    p:checkbox(T("cb.food_only"), food_only, function(v) food_only = (v == true); save_settings(); refresh_bag(false) end)
    p:same_line()
    p:checkbox(T("cb.low_hp_border"), show_border, function(v) show_border = (v == true); save_settings(); if not show_border then draw_low_hp_border(false) end end)
    p:slider(T("slider.trigger_pct"), 10, 95, hp_pct_trigger, function(v) hp_pct_trigger = math.floor(v + 0.5); save_settings() end)
    p:slider(T("slider.cooldown"), 1.0, 30.0, cooldown_sec, function(v) cooldown_sec = math.floor(v * 10 + 0.5) / 10; save_settings() end)

    bag_listbox = p:listbox(T("list.bag_label"), { { label = T("list.press_refresh"), category = T("cat.info") } }, { height = 220, searchable = true }, function(idx)
        if idx and bag_items[idx] then
            bag_idx = idx
            selected_row = bag_items[idx].row
            save_settings()
            update_selected_label()
        end
    end)

    p:button(T("btn.refresh_bag"), function() refresh_bag(false) end)
    p:same_line()
    p:button(T("btn.eat_now"), function()
        if not world_up then
            local ps = game.player_state and game.player_state() or nil
            if ps and ps.world_ready then
                world_up = true
            else
                return bsx.ui.toast(trim_text(T("toast.enter_world"), 159), { level = "warn" })
            end
        end
        local bag = game.inventory and game.inventory.list and game.inventory.list(512) or nil
        local want_row = (bag_items[bag_idx] and bag_items[bag_idx].row) or selected_row
        local entry = find_live_slot_for_row(bag, want_row)
        if not entry then return bsx.ui.toast(trim_text(T("toast.not_found"), 159), { level = "warn" }) end
        local ok, err, err_key = try_use_entry(entry, T("reason.eating"))
        if not ok then
            local reason = err_key and T(err_key) or tostring(err or T("err.cooldown_unusable"))
            set_status_state({ kind = "use_failed", reason = err, reason_key = err_key })
            bsx.ui.toast(trim_text(T("toast.use_failed", { reason = reason }), 159), { level = "warn" })
        end
    end)
    p:same_line()
    p:button(T("btn.reset_stats"), function()
        requests = 0
        last_use = -999.0
        failed_rows = {}
        set_status_state({ kind = "bag_scan" })
    end)
end

build_ui()

lang_handle = bsx.on("language_changed", function()
    p:set_title(T("panel.title"))
    p:clear()
    build_ui()
    render_status()
    if world_up then
        refresh_bag(true)
    else
        update_selected_label()
    end
end)

local function on_world_entered()
    world_up = true
    failed_rows = {}
    refresh_bag(false)
end

local function on_world_left()
    world_up = false
    pending_sample = nil
    bag_items, bag_idx = {}, 0
    failed_rows = {}
    draw_low_hp_border(false)
end

bsx.on("world_ready", on_world_entered)
bsx.on("save_load", on_world_left)
pcall(bsx.on, "load_request", on_world_left)
bsx.on("title_screen", on_world_left)

bsx.every(250, function()
    if not world_up then
        local ps = game.player_state and game.player_state() or nil
        if ps and ps.world_ready then
            on_world_entered()
        else
            return
        end
    end
    local actor = game.player and game.player() or nil
    if not actor then return end
    local hp = game.stats and game.stats.read and game.stats.read(actor, 0) or nil
    if not hp or (hp.max or 0) <= 0 then draw_low_hp_border(false); return end
    local pct = (hp.current / hp.max) * 100.0
    local low = pct > 0 and pct <= hp_pct_trigger
    draw_low_hp_border(low)
    if enabled and low and (os.clock() - last_use) >= cooldown_sec then
        local cand = find_eat_candidate()
        if cand then
            local ok, err, err_key = try_use_entry(cand, T("reason.auto_eat", { pct = string.format("%.0f", pct) }))
            if not ok then set_status_state({ kind = "use_failed", reason = err, reason_key = err_key }) end
        end
    end
end)
