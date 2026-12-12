-- Appearance Studio: Lua API 4 visual gear hiding (keeps stats), equipped gear inspector,
-- JSON visibility presets, and Character Customization observer.

local T = bsx.i18n.load()

local function clamp_text(text, limit)
    local max_b = limit or 127
    local s = tostring(text or ""):gsub("%z", " ")
    if #s <= max_b then return s end
    local cut = max_b - 3
    while cut > 0 do
        local b = string.byte(s, cut + 1)
        if not b or b < 0x80 or b >= 0xC0 then break end
        cut = cut - 1
    end
    return string.sub(s, 1, cut) .. "..."
end

local function toast_msg(msg, level)
    if bsx.ui and bsx.ui.toast then
        bsx.ui.toast(clamp_text(msg, 159), { level = level or "info", duration_ms = 2600 })
    end
end

local function json_encode_flat(tbl)
    local keys = {}
    for k in pairs(tbl) do
        if type(k) == "string" then keys[#keys + 1] = k end
    end
    table.sort(keys)
    local lines = { "{" }
    for i = 1, #keys do
        local k = keys[i]
        local v = tbl[k]
        local vs = tostring(math.floor(tonumber(v) or -1))
        local comma = (i < #keys) and "," or ""
        lines[#lines + 1] = '  "' .. k .. '": ' .. vs .. comma
    end
    lines[#lines + 1] = "}"
    return table.concat(lines, "\n") .. "\n"
end

local function json_decode_flat(text)
    if type(text) ~= "string" then return nil end
    local out = {}
    local pos = 1
    local len = #text
    while pos <= len do
        local nl = string.find(text, "\n", pos, true)
        local line = nl and string.sub(text, pos, nl - 1) or string.sub(text, pos)
        pos = nl and (nl + 1) or (len + 1)
        local q1 = string.find(line, '"', 1, true)
        if q1 then
            local q2 = string.find(line, '"', q1 + 1, true)
            if q2 then
                local col = string.find(line, ":", q2 + 1, true)
                if col then
                    local key = string.sub(line, q1 + 1, q2 - 1)
                    local val_str = string.sub(line, col + 1)
                    while #val_str > 0 and (string.sub(val_str, 1, 1) == " " or string.sub(val_str, 1, 1) == "\t") do
                        val_str = string.sub(val_str, 2)
                    end
                    while #val_str > 0 do
                        local last = string.sub(val_str, -1)
                        if last == " " or last == "\t" or last == "\r" or last == "," then
                            val_str = string.sub(val_str, 1, -2)
                        else
                            break
                        end
                    end
                    local num = tonumber(val_str)
                    if num ~= nil then out[key] = math.floor(num) end
                end
            end
        end
    end
    return out
end

local PART_GROUPS = {
    { id = "helmet", key = "group.helmet", terms = { "helm", "helmet", "hat", "hood", "mask", "crown", "circlet", "headgear", "head_", "earring" } },
    { id = "cape", key = "group.cape", terms = { "cape", "cloak", "mantle", "scarf", "back", "shawl", "poncho" } },
    { id = "lantern", key = "group.lantern", terms = { "lantern", "lamp" } },
    { id = "bow", key = "group.bow", terms = { "bow", "quiver", "arw", "arrow" } },
    { id = "weapons", key = "group.weapons", terms = { "mainweapon", "subweapon", "weapon", "sword", "axe", "dagger", "spear", "shield", "mace", "hammer", "bomb" } },
}

local PRESET_KEYS = { "preset.1", "preset.2", "preset.3" }

local function match_terms(name, terms)
    local lo = tostring(name or ""):lower()
    if #lo == 0 then return false end
    for i = 1, #terms do
        if lo:find(terms[i], 1, true) then return true end
    end
    return false
end

local function categorize_part(e)
    if e.override_mode == 0 then return T("cat.hidden") end
    if e.override_mode == 1 then return T("cat.forced_show") end
    local nm = tostring(e.name or ""):lower()
    if nm:find("weapon", 1, true) or nm:find("sword", 1, true) or nm:find("axe", 1, true) or
       nm:find("dagger", 1, true) or nm:find("bow", 1, true) or nm:find("arw", 1, true) or
       nm:find("quiver", 1, true) or nm:find("shield", 1, true) or nm:find("bomb", 1, true) then
        return T("cat.weapons")
    end
    if nm:find("helm", 1, true) or nm:find("head", 1, true) or nm:find("cape", 1, true) or
       nm:find("cloak", 1, true) or nm:find("armor", 1, true) or nm:find("glove", 1, true) or
       nm:find("boot", 1, true) or nm:find("hood", 1, true) then
        return T("cat.armor_head")
    end
    if nm:find("lantern", 1, true) or nm:find("earring", 1, true) or nm:find("plug", 1, true) or nm:find("gauntlet", 1, true) then
        return T("cat.accessories")
    end
    return T("cat.other")
end

local auto_refresh = config.bool("AppearanceStudio", "AutoRefresh", true)
local world_ready = false
local logged_ready = false
local parts_list = {}
local parts_view = {}
local part_idx = 1
local gear_slots = {}
local gear_idx = 1
local preset_idx = 1
local group_cbs = {}
local status_key = "status.waiting_init"
local status_vars = nil

local panel = bsx.ui.panel(T("ui.title"))
if panel and panel.set_theme then
    pcall(panel.set_theme, panel, {
        accent = "#A855F7",
        header = "#241935",
        child_bg = "#13111A",
        frame_bg = "#1D1A26",
        border = "#483766",
    })
end
local status_id
local quick_info_id, gear_info_id, gear_listbox_id, part_detail_id, part_listbox_id, preset_combo_id, cust_info_id

local function mode_tag(mode)
    if mode == 0 then return T("mode.hidden") end
    if mode == 1 then return T("mode.show") end
    return T("mode.native")
end

local function format_status()
    local vars = status_vars
    if vars and (vars.verb_key or vars.mode_val ~= nil) then
        local resolved = {}
        for k, v in pairs(vars) do resolved[k] = v end
        if vars.verb_key then resolved.verb = T(vars.verb_key) end
        if vars.mode_val ~= nil then resolved.mode = mode_tag(vars.mode_val) end
        vars = resolved
    end
    return clamp_text(T(status_key, vars))
end

local function set_status(key, vars)
    status_key = key
    status_vars = vars
    if status_id then
        panel:set_text(status_id, format_status())
    end
end

local function selected_part_entry()
    return parts_view[part_idx]
end

local function update_selected_part_detail()
    if not part_detail_id then return end
    local e = selected_part_entry()
    if not e then
        panel:set_text(part_detail_id, clamp_text(T("parts.observed_count", { count = #parts_list })))
        return
    end
    local nm = e.name or string.format("0x%X", e.key or 0)
    panel:set_text(part_detail_id, clamp_text(T("parts.detail", {
        idx = part_idx,
        total = #parts_list,
        name = nm,
        hex = string.format("0x%X", e.key or 0),
        key = e.key or 0,
        mode = mode_tag(e.override_mode),
    })))
end

local function update_quick_summary()
    local hidden_cnt = 0
    for i = 1, #parts_list do
        if parts_list[i].override_mode == 0 then hidden_cnt = hidden_cnt + 1 end
    end
    if quick_info_id then
        panel:set_text(quick_info_id, clamp_text(T("quick.summary", {
            hidden = hidden_cnt,
            total = #parts_list,
        })))
    end
    for _, g in ipairs(PART_GROUPS) do
        local cb = group_cbs[g.id]
        if cb then
            local any_hidden = false
            for i = 1, #parts_list do
                local e = parts_list[i]
                if e.override_mode == 0 and match_terms(e.name, g.terms) then
                    any_hidden = true
                    break
                end
            end
            pcall(panel.set_value, panel, cb, any_hidden)
        end
    end
end

local function populate_parts_ui()
    local prev_e = selected_part_entry()
    local prev_key = prev_e and prev_e.key or nil
    parts_view = {}
    local payload = {}
    local target_idx = 1
    if #parts_list == 0 then
        payload[1] = { label = T("list.no_parts_move"), category = T("cat.info") }
    else
        for i = 1, #parts_list do
            local e = parts_list[i]
            local nm = (type(e.name) == "string" and #e.name > 0) and e.name or string.format("Part_0x%X", e.key or 0)
            local lbl = clamp_text(string.format("%s [%d]", nm, e.key or 0))
            parts_view[#parts_view + 1] = e
            payload[#payload + 1] = {
                label = lbl,
                category = categorize_part(e),
            }
            if prev_key and e.key == prev_key then
                target_idx = #parts_view
            end
        end
    end
    if #parts_view == 0 then
        part_idx = 0
    elseif part_idx < 1 or part_idx > #parts_view then
        part_idx = target_idx
    end
    if part_listbox_id then
        panel:set_items(part_listbox_id, payload, part_idx)
    end
    update_selected_part_detail()
    update_quick_summary()
end

local function refresh_parts(silent)
    if not world_ready then
        if not silent then set_status("status.waiting") end
        return
    end
    local list, why = game.appearance.parts()
    if not list then
        if not silent then set_status("status.parts_unavail", { why = tostring(why) }) end
        return
    end
    local prev_e = selected_part_entry()
    local prev_key = prev_e and prev_e.key or nil
    parts_list = list
    parts_view = {}
    local payload = {}
    local target_idx = 1
    if #list == 0 then
        payload[1] = { label = T("list.no_parts_move"), category = T("cat.info") }
    else
        for i = 1, #list do
            local e = list[i]
            local nm = (type(e.name) == "string" and #e.name > 0) and e.name or string.format("Part_0x%X", e.key or 0)
            local lbl = clamp_text(string.format("%s [%d]", nm, e.key or 0))
            parts_view[#parts_view + 1] = e
            payload[#payload + 1] = {
                label = lbl,
                category = categorize_part(e),
            }
            if prev_key and e.key == prev_key then
                target_idx = #parts_view
            end
        end
    end
    part_idx = (#parts_view > 0) and target_idx or 0
    panel:set_items(part_listbox_id, payload, part_idx)
    update_selected_part_detail()
    update_quick_summary()
    if not silent then
        set_status("status.parts_refreshed", { count = #list })
    end
end

local function change_part(fn, ...)
    if not fn then return nil, T("status.read_only") end
    return fn(...)
end

local function apply_group_hide(group, hide_on)
    if not world_ready then
        update_quick_summary()
        return set_status("status.waiting")
    end
    if #parts_list == 0 then refresh_parts(true) end
    local matched, changed = 0, 0
    local mode = hide_on and 0 or -1
    for i = 1, #parts_list do
        local e = parts_list[i]
        if e.key and match_terms(e.name, group.terms) then
            matched = matched + 1
            local ok, why = change_part(game.appearance.set_part_visibility, e.key, mode)
            if not ok then
                refresh_parts(true)
                return set_status("status.override_blocked", { why = tostring(why) })
            end
            changed = changed + 1
        end
    end
    refresh_parts(true)
    if matched == 0 then
        set_status("status.no_matching_parts")
        toast_msg(T("toast.no_matching_parts"), "warn")
    else
        local verb_key = hide_on and "verb.hidden" or "verb.restored"
        set_status("status.group_changed", { verb_key = verb_key, count = changed, group = group.id })
        toast_msg(T("status.group_changed", { verb = T(verb_key), count = changed, group = group.id }), "info")
    end
end

local function apply_selected_part(mode)
    if not world_ready then return set_status("status.waiting") end
    local e = selected_part_entry()
    if not e or not e.key then
        return set_status("status.select_part_first")
    end
    local ok, why = change_part(game.appearance.set_part_visibility, e.key, mode)
    if ok then
        local nm = (type(e.name) == "string" and #e.name > 0) and e.name or ("key " .. tostring(e.key))
        set_status("status.part_mode", { name = nm, mode_val = mode })
        toast_msg(T("status.part_mode", { name = nm, mode = mode_tag(mode) }), "info")
        refresh_parts(true)
    else
        set_status("status.override_blocked", { why = tostring(why) })
        toast_msg(T("status.override_blocked", { why = tostring(why) }), "warn")
    end
end

local function refresh_gear()
    if not world_ready then return set_status("status.waiting") end
    local eq, why = game.equipment_snapshot()
    if not eq then
        gear_slots = {}
        panel:set_items(gear_listbox_id, { { label = T("list.gear_unavail"), category = T("cat.info") } }, 0)
        panel:set_text(gear_info_id, clamp_text(T("gear.unavail", { why = tostring(why) })))
        return
    end
    local slots = {}
    local payload = {}
    for i = 1, #eq do
        local row = eq[i].row
        local cnt = tonumber(eq[i].count) or 0
        if row and row > 0 and cnt > 0 then
            local disp = game.item_display_name(row)
            local internal = game.item_name(row)
            local title = (disp and disp ~= "" and internal and disp ~= internal)
                and string.format("%s (%s)", disp, internal) or (disp or internal or ("row#" .. tostring(row)))
            local st = eq[i].slot_tag or 0
            local lbl = clamp_text(T("gear.slot_entry", { slot = st, title = title, row = row }))
            slots[#slots + 1] = { slot_tag = st, row = row, label = title }
            payload[#payload + 1] = { label = lbl, category = clamp_text(T("cat.slot", { n = st }), 63) }
        end
    end
    gear_slots = slots
    if #payload == 0 then
        gear_idx = 0
        panel:set_items(gear_listbox_id, { { label = T("list.no_gear"), category = T("cat.info") } }, 0)
    else
        if gear_idx < 1 or gear_idx > #gear_slots then gear_idx = 1 end
        panel:set_items(gear_listbox_id, payload, gear_idx)
    end
    panel:set_text(gear_info_id, clamp_text(T("gear.count", { count = #slots })))
end

local function refresh_customization(silent)
    if not cust_info_id or not world_ready then return end
    local rec, why = game.appearance.customization()
    if not rec then
        if not silent then panel:set_text(cust_info_id, clamp_text(T("cust.err", { why = tostring(why) }))) end
        return
    end
    if not rec.valid then
        panel:set_text(cust_info_id, clamp_text(T("cust.open_creator")))
        return
    end
    local mp = rec.mesh_parts or {}
    local dc = rec.decorations or {}
    panel:set_text(cust_info_id, clamp_text(T("cust.counts", { meshes = #mp, decos = #dc })))
end

local function build_panel()
    if not panel then return end
    panel:clear()
    group_cbs = {}

    status_id = panel:text(format_status())

    panel:section(T("sec.quick_hide"), true)
    quick_info_id = panel:text(T("quick.intro"))
    for _, g in ipairs(PART_GROUPS) do
        local grp = g
        group_cbs[grp.id] = panel:checkbox(T(grp.key), false, function(on)
            apply_group_hide(grp, on == true)
        end)
    end
    panel:button(T("btn.refresh_parts"), function() refresh_parts(false) end)
    panel:same_line()
    panel:button(T("btn.clear_overrides"), function()
        if not world_ready then return set_status("status.waiting") end
        local ok, why = change_part(game.appearance.clear_part_overrides)
        if ok then
            set_status("status.cleared_hides")
            toast_msg(T("toast.cleared_hides"), "info")
            refresh_parts(true)
        else
            set_status("status.clear_blocked", { why = tostring(why) })
        end
    end)
    panel:end_section()

    panel:section(T("sec.all_parts"), false)
    part_detail_id = panel:text(T("parts.observed_count", { count = #parts_list }))
    part_listbox_id = panel:listbox(T("list.observed_parts"), { { label = T("list.no_parts"), category = T("cat.info") } }, { height = 220, searchable = true }, function(idx)
        part_idx = idx
        update_selected_part_detail()
    end)
    panel:button(T("btn.hide_0"), function() apply_selected_part(0) end)
    panel:same_line()
    panel:button(T("btn.show_1"), function() apply_selected_part(1) end)
    panel:same_line()
    panel:button(T("btn.native_m1"), function() apply_selected_part(-1) end)
    panel:end_section()

    panel:section(T("sec.equipped_gear"), false)
    gear_info_id = panel:text(T("gear.intro"))
    gear_listbox_id = panel:listbox(T("list.equipped_gear"), { { label = T("list.press_refresh_gear"), category = T("cat.info") } }, { height = 160, searchable = true }, function(idx)
        gear_idx = idx
    end)
    panel:button(T("btn.refresh_gear"), refresh_gear)
    panel:same_line()
    panel:button(T("btn.unequip"), function()
        if not world_ready then return set_status("status.waiting") end
        local entry = gear_slots[gear_idx]
        if not entry then return set_status("status.select_gear_first") end
        if not (game.equipment and game.equipment.unequip) then
            return set_status("status.unequip_unavail")
        end
        local ok, why = game.equipment.unequip(entry.slot_tag)
        if ok then
            set_status("status.unequipped", { slot = entry.slot_tag, label = entry.label })
            toast_msg(T("status.unequipped", { slot = entry.slot_tag, label = entry.label }), "info")
            bsx.after(150, refresh_gear)
        else
            set_status("status.unequip_blocked", { why = tostring(why) })
        end
    end)
    panel:end_section()

    panel:section(T("sec.presets"), false)
    cust_info_id = panel:text(T("cust.waiting"))
    preset_combo_id = panel:combo(T("opt.preset_slot"), T.list(PRESET_KEYS), preset_idx, function(idx) preset_idx = idx end)
    panel:button(T("btn.save_preset"), function()
        if not world_ready then return set_status("status.waiting") end
        local list = game.appearance.parts()
        if not list then return set_status("status.parts_unavail_short") end
        local flat = {}
        local count = 0
        for i = 1, #list do
            local ov = list[i].override_mode
            if ov == 0 or ov == 1 then
                flat["p_" .. tostring(list[i].key)] = ov
                count = count + 1
            end
        end
        local path = "preset_" .. tostring(preset_idx) .. ".json"
        if not (bsx.fs and bsx.fs.write) then return set_status("status.fs_write_unavail") end
        local rok, res, why = pcall(bsx.fs.write, path, json_encode_flat(flat))
        local ok = rok and res == true
        if ok then
            set_status("status.preset_saved", { count = count, path = path })
            toast_msg(T("toast.preset_saved", { idx = preset_idx }), "info")
        else
            set_status("status.save_failed", { why = tostring(why or res) })
        end
    end)
    panel:button(T("btn.load_preset"), function()
        if not world_ready then return set_status("status.waiting") end
        local path = "preset_" .. tostring(preset_idx) .. ".json"
        if not (bsx.fs and bsx.fs.read) then return set_status("status.fs_read_unavail") end
        local rok, raw = pcall(bsx.fs.read, path)
        local flat = (rok and type(raw) == "string") and json_decode_flat(raw) or nil
        if not flat then return set_status("status.preset_not_found", { idx = preset_idx }) end
        if not game.appearance.set_part_visibility then return set_status("status.read_only") end
        local cleared, reason = change_part(game.appearance.clear_part_overrides)
        if not cleared then return set_status("status.clear_blocked", { why = tostring(reason) }) end
        local applied = 0
        for k, v in pairs(flat) do
            if string.sub(k, 1, 2) == "p_" then
                local key = tonumber(string.sub(k, 3))
                if key and key >= 1 and (v == 0 or v == 1) then
                    local ok, why = game.appearance.set_part_visibility(math.floor(key), v)
                    if not ok then
                        refresh_parts(true)
                        return set_status("status.override_blocked", { why = tostring(why) })
                    end
                    applied = applied + 1
                end
            end
        end
        refresh_parts(true)
        set_status("status.preset_loaded", { count = applied, path = path })
        toast_msg(T("toast.preset_loaded", { idx = preset_idx }), "info")
    end)
end

build_panel()

bsx.on("language_changed", function()
    if panel and panel:active() then
        panel:set_title(T("ui.title"))
        build_panel()
        if world_ready then
            refresh_parts(true)
            refresh_gear()
            refresh_customization(true)
        elseif #parts_list > 0 then
            populate_parts_ui()
        end
    end
end)

local function reset_state()
    world_ready = false
    logged_ready = false
    set_status("status.waiting_init")
end

local function on_world_entered()
    if world_ready then return end
    world_ready = true
    refresh_parts(true)
    refresh_gear()
    refresh_customization(true)
    if not logged_ready then
        logged_ready = true
        set_status("status.ready")
        bsx.log("APPEARANCE_STUDIO_READY")
    end
end

bsx.on("world_ready", on_world_entered)
bsx.on("save_load", reset_state)
pcall(bsx.on, "load_request", reset_state)
pcall(bsx.on, "title_screen", reset_state)

local poll_tick = 0
bsx.on("frame", function()
    if not world_ready then
        local ps = game.player_state()
        if ps and ps.world_ready then on_world_entered() end
        return
    end
    if not auto_refresh then return end
    poll_tick = poll_tick + 1
    if poll_tick >= 90 then
        poll_tick = 0
        refresh_parts(true)
        refresh_customization(true)
    end
end)
