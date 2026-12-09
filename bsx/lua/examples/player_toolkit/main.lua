-- Player Toolkit: Lua API 4 overlay panel using BSX.Lua.UI/5 theming, tabs,
-- searchable categorized item catalog, stats, and currency.

local T = bsx.i18n.load()

local function clamp(value, low, high)
    if type(value) ~= "number" or value ~= value then return low end
    if value < low then return low end
    if value > high then return high end
    return value
end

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

local function pack_combo_items(list, fallback)
    local out = {}
    local bytes = 0
    for i = 1, #list do
        local s = trim_utf8(list[i], 64, "...")
        if #s > 0 and (bytes + #s + 1) <= 1024 then
            out[#out + 1] = s
            bytes = bytes + #s + 1
        end
        if #out >= 8 then break end
    end
    if #out == 0 then
        out[1] = fallback or T("combo.empty")
    end
    return out
end

local PAGE_SIZE = 200
local MAX_LISTBOX_ITEMS = 2000
local MAX_LISTBOX_BYTES = 115000
local COPPER_ROW = 2075
local STAT_IDS = { 0, 25, 26 }
local STAT_DEFAULT_KEYS = { "stat.hp", "stat.stamina", "stat.mp" }

local TOOLKIT_THEME = {
    accent = "#C84B52",
    header = "#3E1B20",
    child_bg = "#141318",
    frame_bg = "#201E27",
    border = "#5A333D",
    text = "#F2EFF6",
}

local refresh_seconds = clamp(config.float("PlayerToolkit", "RefreshSeconds", 0.5), 0.25, 10.0)

local ST = {
    item_row = math.floor(clamp(config.int("PlayerToolkit", "DefaultItemRow", 2075), 0, 65534)),
    item_qty = math.floor(clamp(config.int("PlayerToolkit", "DefaultQty", 1), 1, 100)),
    stat_labels = { T("stat.hp_default"), T("stat.stamina_default"), T("stat.mp_default") },
    stat_idx = 1,
    world_ready = false,
    logged_panel = false,
    logged_ready = false,
    stat_names_loaded = false,
    cat_name_cache = {},
    item_meta_cache = {},
    view_mode = "catalog",
    search_query = "",
    search_tokens = {},
    search_exact_num = nil,
    selected_category = nil,
    active_category_list = {},
    current_page = 1,
    filtered_indices = nil,
    filtered_count = 0,
    other_cat_hits = 0,
    picker_entries = {
        { row = COPPER_ROW, label = "[" .. T("cat.currency") .. "] 2075: Money_Copper" },
    },
    selected_bag_row = nil,
    selected_bag_bucket = nil,
    selected_bag_index = nil,
    last_status_key = "status.waiting_world",
    last_status_vars = nil,
}
ST.last_summary = {
    world_ready = false,
    stat_id = STAT_IDS[ST.stat_idx],
    item_row = ST.item_row,
    item_qty = ST.item_qty,
    copper = nil,
}

local CAT = {
    started = false,
    indexing = false,
    use_fast_search = true,
    cursor = 0,
    count = 0,
    max_row = -1,
    rows = {},
    keys = {},
    labels = {},
    cats = {},
    hay = {},
    seen_rows = {},
    row_to_idx = {},
    cat_counts = {},
    last_ui_count = 0,
}

local BAG = {
    count = 0,
    rows = {},
    keys = {},
    labels = {},
    cats = {},
    hay = {},
    buckets = {},
    indices = {},
    cat_counts = {},
}

local W = {}

local panel = bsx.ui.panel(T("panel.title"))
panel:set_theme(TOOLKIT_THEME)

local F = {}

function F.render_status()
    if W.status_id then
        panel:set_text(W.status_id, clamp_text(T(ST.last_status_key, ST.last_status_vars)))
    end
end

function F.set_status(key, vars)
    ST.last_status_key = key
    ST.last_status_vars = vars
    F.render_status()
end

function F.format_stat(st)
    if not st then return "--/--" end
    return string.format("%d/%d", st.current or 0, st.max or 0)
end

function F.format_currency(copper_str)
    local n = tonumber(copper_str)
    if not n then return tostring(copper_str or "--") end
    local whole = math.floor(n)
    local silver = math.floor(whole / 100)
    local copper = whole % 100
    return T("currency.fmt", {
        silver = tostring(silver),
        copper = string.format("%02d", copper),
        whole = tostring(whole),
    })
end

function F.reset_default_stat_labels()
    for i = 1, #STAT_IDS do
        ST.stat_labels[i] = T("stat.label", { name = T(STAT_DEFAULT_KEYS[i]), id = STAT_IDS[i] })
    end
end

function F.resolve_stat_labels()
    if ST.stat_names_loaded then return end
    local updated = false
    for i = 1, #STAT_IDS do
        local name = game.stat_name(STAT_IDS[i])
        if name and #name > 0 then
            ST.stat_labels[i] = T("stat.label", { name = name, id = STAT_IDS[i] })
            updated = true
        else
            ST.stat_labels[i] = T("stat.label", { name = T(STAT_DEFAULT_KEYS[i]), id = STAT_IDS[i] })
        end
    end
    if updated then
        ST.stat_names_loaded = true
        if W.stat_combo_id then
            panel:set_items(W.stat_combo_id, pack_combo_items(ST.stat_labels, T("stat.hp_default")), ST.stat_idx)
        end
    end
end

function F.tidy_category_name(raw)
    local s = tostring(raw or ""):gsub("[%z\1-\31]", " ")
    s = s:gsub("^[Cc]ategory_", ""):gsub("_", " "):gsub("^%s+", ""):gsub("%s+$", "")
    if s == "" then return nil end
    return trim_utf8(s, 28, "..")
end

function F.resolve_category_label(cat_row, item_name, item_type)
    if cat_row ~= nil then
        local cached = ST.cat_name_cache[cat_row]
        if cached ~= nil then return cached end
        local resolved = nil
        if game.categories and game.categories.info then
            local info = game.categories.info(cat_row)
            if info then
                resolved = F.tidy_category_name(info.display_name) or F.tidy_category_name(info.name)
            end
        end
        resolved = resolved or T("cat.num", { id = cat_row })
        ST.cat_name_cache[cat_row] = resolved
        return resolved
    end
    if type(item_name) == "string" and item_name:sub(1, 6) == "Money_" then
        return T("cat.currency")
    end
    if item_type ~= nil then
        return T("cat.type", { id = item_type })
    end
    return T("cat.items")
end

function F.ensure_item_meta(row)
    local meta = ST.item_meta_cache[row]
    if meta then return meta end
    if game.items and game.items.search then
        local hits = game.items.search(tostring(row), 4, row)
        if hits then
            for i = 1, #hits do
                local h = hits[i]
                ST.item_meta_cache[h.row] = h
                if h.row == row then return h end
            end
        end
    end
    return nil
end

function F.update_item_info()
    if not W.item_info_id then return end
    local row = ST.item_row
    local meta = ST.item_meta_cache[row]
    local info, why = game.item_info(row)
    local cidx = CAT.row_to_idx[row]
    local disp = (info and info.display_name) or (meta and meta.display_name) or game.item_display_name(row)
    local name = (info and info.name) or (meta and meta.name) or game.item_name(row) or (info and tostring(info.key or "?"))
    if disp or name then
        local title = (disp and disp ~= "" and name and disp ~= name)
            and string.format("%s (%s)", tostring(disp), tostring(name))
            or tostring(disp or name or "?")
        local cat_txt = meta and F.resolve_category_label(meta.category_row, meta.name, meta.item_type)
            or (cidx and CAT.cats[cidx])
            or nil
        local stack_val = (info and info.max_stack) or (meta and meta.max_stack)
        local dur_val = (meta and meta.max_durability ~= nil and meta.max_durability ~= 65535) and meta.max_durability or nil
        local parts = { T("item.info_row", { row = row, title = title }) }
        if cat_txt then parts[#parts + 1] = T("item.info_cat", { cat = cat_txt }) end
        if stack_val ~= nil then parts[#parts + 1] = T("item.info_stack", { stack = tostring(stack_val) }) end
        if dur_val ~= nil then parts[#parts + 1] = T("item.info_dur", { dur = tostring(dur_val) }) end
        panel:set_text(W.item_info_id, clamp_text(table.concat(parts, " | ")))
    elseif cidx and CAT.labels[cidx] then
        local cat_txt = CAT.cats[cidx]
        local txt = cat_txt and (CAT.labels[cidx] .. " | " .. T("item.info_cat", { cat = cat_txt })) or CAT.labels[cidx]
        panel:set_text(W.item_info_id, clamp_text(T("item.info_row_fallback", { text = txt })))
    else
        panel:set_text(W.item_info_id, clamp_text(T("item.info_row", {
            row = row,
            title = tostring(why or T("item.info_unavailable")),
        })))
    end
end

function F.parse_search_query(raw)
    local q = tostring(raw or ""):gsub("^%s+", ""):gsub("%s+$", "")
    ST.search_query = q
    ST.search_tokens = {}
    local lower = string.lower(q)
    for tok in lower:gmatch("%S+") do
        ST.search_tokens[#ST.search_tokens + 1] = tok
    end
    if q:match("^%d+$") then
        ST.search_exact_num = tonumber(q)
    else
        ST.search_exact_num = nil
    end
end

function F.format_item_label(entry, extra_suffix)
    local r = entry.row
    local disp = entry.display_name
    local name = entry.name
    local base
    if disp and disp ~= "" and name and disp ~= name then
        base = string.format("%d: %s (%s)", r, disp, name)
    else
        base = string.format("%d: %s", r, tostring(disp or name or "?"))
    end
    if extra_suffix and #extra_suffix > 0 then
        base = base .. extra_suffix
    end
    return trim_utf8(base, 92, "...")
end

function F.build_search_hay(row, key, disp, name, cat)
    return string.lower(table.concat({
        tostring(row or ""),
        tostring(key or ""),
        tostring(disp or ""),
        tostring(name or ""),
        tostring(cat or ""),
    }, " "))
end

function F.matches_tokens(hay, tokens)
    for i = 1, #tokens do
        if string.find(hay, tokens[i], 1, true) == nil then
            return false
        end
    end
    return true
end

function F.get_active_source()
    if ST.view_mode == "bag" then
        return BAG.count, BAG.rows, BAG.keys, BAG.labels, BAG.cats, BAG.hay, BAG.buckets, BAG.indices, BAG.cat_counts
    end
    return CAT.count, CAT.rows, CAT.keys, CAT.labels, CAT.cats, CAT.hay, nil, nil, CAT.cat_counts
end

function F.rebuild_category_picker(source_count, cat_counts)
    local list = {}
    for cat, cnt in pairs(cat_counts) do
        if cnt and cnt > 0 then
            list[#list + 1] = cat
        end
    end
    table.sort(list)
    ST.active_category_list = list

    if ST.selected_category ~= nil and not (cat_counts[ST.selected_category] and cat_counts[ST.selected_category] > 0) then
        ST.selected_category = nil
    end

    local payload = {}
    local bytes = 0
    local sel_idx = 1
    local all_lbl = trim_utf8(T("cat.all_count", { count = source_count }), 120, "...")
    payload[1] = all_lbl
    bytes = bytes + #all_lbl + 1

    for i = 1, #list do
        local cat = list[i]
        local entry_lbl = trim_utf8(string.format("%s (%d)", cat, cat_counts[cat] or 0), 120, "...")
        local cost = #entry_lbl + 1
        if #payload >= MAX_LISTBOX_ITEMS or (bytes + cost) > MAX_LISTBOX_BYTES then
            break
        end
        bytes = bytes + cost
        payload[#payload + 1] = entry_lbl
        if ST.selected_category == cat then
            sel_idx = #payload
        end
    end

    if W.cat_listbox_id then panel:set_items(W.cat_listbox_id, payload, sel_idx) end
    if W.cat_status_id then
        if ST.selected_category == nil then
            panel:set_text(W.cat_status_id, clamp_text(T("cat.status_all", { count = source_count })))
        else
            panel:set_text(W.cat_status_id, clamp_text(T("cat.status_one", {
                cat = ST.selected_category,
                count = cat_counts[ST.selected_category] or 0,
            })))
        end
    end
end

function F.rebuild_filtered_indices()
    local source_count, rows, keys, _, cats, hay = F.get_active_source()
    ST.other_cat_hits = 0
    if #ST.search_tokens == 0 and ST.selected_category == nil then
        ST.filtered_indices = nil
        ST.filtered_count = source_count
        return
    end

    local exact = {}
    local rest = {}
    local want_cat = ST.selected_category
    local has_query = (#ST.search_tokens > 0)
    for i = 1, source_count do
        local cat_ok = (want_cat == nil or cats[i] == want_cat)
        local text_ok = (not has_query) or F.matches_tokens(hay[i], ST.search_tokens)
        if cat_ok then
            if text_ok then
                if ST.search_exact_num ~= nil and (rows[i] == ST.search_exact_num or keys[i] == ST.search_exact_num) then
                    exact[#exact + 1] = i
                else
                    rest[#rest + 1] = i
                end
            end
        elseif has_query and text_ok then
            ST.other_cat_hits = ST.other_cat_hits + 1
        end
    end

    for i = 1, #rest do
        exact[#exact + 1] = rest[i]
    end
    ST.filtered_indices = exact
    ST.filtered_count = #exact
end

function F.render_current_page(preserve_row)
    local _, rows, _, labels, cats, _, buckets, indices = F.get_active_source()
    local total = ST.filtered_count
    local total_pages = math.max(1, math.ceil(total / PAGE_SIZE))
    if ST.current_page < 1 then ST.current_page = 1 end
    if ST.current_page > total_pages then ST.current_page = total_pages end

    ST.picker_entries = {}
    local payload = {}
    local bytes = 0
    local selected_idx = 0
    local start_i = (ST.current_page - 1) * PAGE_SIZE + 1
    local end_i = math.min(total, ST.current_page * PAGE_SIZE)

    if total > 0 then
        for pos = start_i, end_i do
            local src_idx = ST.filtered_indices and ST.filtered_indices[pos] or pos
            local r = rows[src_idx]
            local lbl = labels[src_idx]
            local cat = cats[src_idx] or T("cat.items")
            local display_lbl
            if ST.selected_category == nil then
                display_lbl = trim_utf8("[" .. cat .. "] " .. lbl, 120, "...")
            else
                display_lbl = trim_utf8(lbl, 120, "...")
            end
            local cost = #display_lbl + 1
            if #payload >= MAX_LISTBOX_ITEMS or (bytes + cost) > MAX_LISTBOX_BYTES then
                break
            end
            bytes = bytes + cost
            payload[#payload + 1] = { label = display_lbl }
            ST.picker_entries[#ST.picker_entries + 1] = {
                row = r,
                bucket = buckets and buckets[src_idx] or nil,
                index = indices and indices[src_idx] or nil,
                label = display_lbl,
                category = cat,
            }
            if preserve_row ~= nil and r == preserve_row and selected_idx == 0 then
                selected_idx = #ST.picker_entries
            end
        end
    end

    if #payload == 0 then
        local empty_lbl
        if CAT.indexing and ST.view_mode == "catalog" then
            empty_lbl = T("list.indexing")
        elseif ST.selected_category ~= nil and ST.other_cat_hits > 0 then
            empty_lbl = T("list.empty_other_cats", { cat = ST.selected_category, hits = ST.other_cat_hits })
        elseif ST.search_query ~= "" then
            empty_lbl = T("list.empty_search", { query = ST.search_query })
        elseif ST.view_mode == "bag" then
            empty_lbl = T("list.empty_bag")
        else
            empty_lbl = T("list.empty_catalog")
        end
        if W.catalog_listbox_id then
            panel:set_items(W.catalog_listbox_id, { { label = trim_utf8(empty_lbl, 120, "...") } }, 0)
        end
        if W.page_info_id then
            if ST.selected_category ~= nil and ST.other_cat_hits > 0 then
                panel:set_text(W.page_info_id, clamp_text(T("page.other_cats", {
                    cat = ST.selected_category,
                    hits = ST.other_cat_hits,
                })))
            else
                panel:set_text(W.page_info_id, clamp_text(T("page.empty")))
            end
        end
        return 0
    end

    if selected_idx == 0 then
        selected_idx = 1
    end
    if W.catalog_listbox_id then panel:set_items(W.catalog_listbox_id, payload, selected_idx) end
    if preserve_row == nil and ST.picker_entries[selected_idx] then
        local picked = ST.picker_entries[selected_idx]
        ST.item_row = picked.row
        ST.selected_bag_row = picked.row
        ST.selected_bag_bucket = picked.bucket
        ST.selected_bag_index = picked.index
        if W.row_input_id then panel:set_value(W.row_input_id, tostring(ST.item_row)) end
        F.update_item_info()
    end
    if W.page_info_id then
        panel:set_text(W.page_info_id, clamp_text(T("page.showing", {
            start = start_i,
            ["end"] = start_i + #payload - 1,
            total = total,
            page = ST.current_page,
            pages = total_pages,
        })))
    end
    return #ST.picker_entries
end

function F.refresh_active_view(preserve_row)
    local source_count, _, _, _, _, _, _, _, cat_counts = F.get_active_source()
    F.rebuild_category_picker(source_count, cat_counts)
    F.rebuild_filtered_indices()
    return F.render_current_page(preserve_row)
end

function F.reset_catalog_store()
    CAT.count = 0
    CAT.max_row = -1
    CAT.rows = {}
    CAT.keys = {}
    CAT.labels = {}
    CAT.cats = {}
    CAT.hay = {}
    CAT.seen_rows = {}
    CAT.row_to_idx = {}
    CAT.cat_counts = {}
    CAT.last_ui_count = 0
end

function F.append_catalog_entry(row, key, disp, name, cat)
    if row == nil or CAT.seen_rows[row] then return nil end
    local idx = CAT.count + 1
    local lbl = F.format_item_label({ row = row, display_name = disp, name = name })
    local cat_lbl = cat or T("cat.items")
    CAT.count = idx
    if row > CAT.max_row then CAT.max_row = row end
    CAT.seen_rows[row] = true
    CAT.row_to_idx[row] = idx
    CAT.rows[idx] = row
    CAT.keys[idx] = key or row
    CAT.labels[idx] = lbl
    CAT.cats[idx] = cat_lbl
    CAT.hay[idx] = F.build_search_hay(row, key, disp, name, cat_lbl)
    CAT.cat_counts[cat_lbl] = (CAT.cat_counts[cat_lbl] or 0) + 1
    return idx
end

function F.start_catalog_index(force)
    if CAT.indexing and not force then return end
    if CAT.started and not force and CAT.count > 1 then
        if ST.view_mode == "catalog" then
            F.refresh_active_view(ST.item_row)
        end
        return
    end
    CAT.started = true
    CAT.indexing = true
    CAT.use_fast_search = (game.items and game.items.search ~= nil)
    CAT.cursor = 0
    F.reset_catalog_store()
end

function F.step_catalog_index()
    if not CAT.indexing then return end
    local batches = 0
    local batch_limit = CAT.use_fast_search and 6 or 24
    local page_dirty = false
    while CAT.cursor ~= nil and batches < batch_limit do
        local page, next_c
        if CAT.use_fast_search then
            page, next_c = game.items.search("", 100, CAT.cursor)
            if not page and CAT.cursor == 0 and tostring(next_c):find("adapter unavailable", 1, true) then
                CAT.use_fast_search = false
                page, next_c = game.items.find("", 8, CAT.cursor, true)
            end
        else
            page, next_c = game.items.find("", 8, CAT.cursor, true)
        end
        if not page then
            local msg = tostring(next_c or "")
            if msg:find("not loaded", 1, true) then
                return
            end
            CAT.indexing = false
            if CAT.count == 0 then
                F.append_catalog_entry(COPPER_ROW, COPPER_ROW, "Copper", "Money_Copper", T("cat.currency"))
            end
            if ST.view_mode == "catalog" then
                F.refresh_active_view(ST.item_row)
            end
            F.set_status("status.catalog_stopped", { reason = msg })
            return
        end
        for i = 1, #page do
            local entry = page[i]
            local cat_lbl = F.resolve_category_label(entry.category_row, entry.name, entry.item_type)
            local idx = F.append_catalog_entry(entry.row, entry.key, entry.display_name, entry.name, cat_lbl)
            if idx and ST.view_mode == "catalog" and ST.filtered_indices ~= nil then
                local cat_ok = (ST.selected_category == nil or cat_lbl == ST.selected_category)
                local text_ok = (#ST.search_tokens == 0) or F.matches_tokens(CAT.hay[idx], ST.search_tokens)
                if cat_ok then
                    if text_ok then
                        ST.filtered_indices[#ST.filtered_indices + 1] = idx
                        ST.filtered_count = #ST.filtered_indices
                        if ST.filtered_count <= ST.current_page * PAGE_SIZE then
                            page_dirty = true
                        end
                    end
                elseif #ST.search_tokens > 0 and text_ok then
                    ST.other_cat_hits = ST.other_cat_hits + 1
                    page_dirty = true
                end
            end
        end
        if next_c ~= nil and next_c <= CAT.cursor then
            next_c = nil
        end
        CAT.cursor = next_c
        batches = batches + 1
    end

    local finished = (CAT.cursor == nil)
    if finished then
        CAT.indexing = false
        if ST.view_mode == "catalog" then
            F.refresh_active_view(ST.item_row)
            if ST.search_query ~= "" then
                F.set_status("status.search_count", {
                    query = ST.search_query,
                    filtered = ST.filtered_count,
                    total = CAT.count,
                })
            else
                F.set_status("status.catalog_ready", {
                    count = CAT.count,
                    cats = #ST.active_category_list,
                })
            end
        end
        bsx.log(string.format("player_toolkit: catalog ready items=%d categories=%d max_row=%d",
            CAT.count, #ST.active_category_list, CAT.max_row))
        return
    end

    if ST.view_mode == "catalog" then
        if page_dirty or (CAT.count - CAT.last_ui_count >= 500) or (CAT.last_ui_count == 0 and CAT.count > 0) then
            CAT.last_ui_count = CAT.count
            F.rebuild_category_picker(CAT.count, CAT.cat_counts)
            if ST.filtered_indices == nil then
                ST.filtered_count = CAT.count
            end
            F.render_current_page(ST.item_row)
            F.set_status("status.catalog_indexing", {
                count = CAT.count,
                cursor = CAT.cursor,
            })
        end
    end
end

function F.refresh()
    F.resolve_stat_labels()
    local actor = game.player()
    local hp = actor and game.stats.read(actor, 0) or nil
    local stam = actor and game.stats.read(actor, 25) or nil
    local mp = actor and game.stats.read(actor, 26) or nil

    if W.stats_readout_id then
        panel:set_text(W.stats_readout_id, clamp_text(T("stats.readout", {
            hp = F.format_stat(hp),
            stam = F.format_stat(stam),
            mp = F.format_stat(mp),
        })))
    end

    if W.hp_bar_id then
        if hp and hp.max and hp.max > 0 then
            panel:set_value(W.hp_bar_id, clamp((hp.current or 0) / hp.max, 0.0, 1.0))
            panel:set_text(W.hp_bar_id, clamp_text(T("stats.hp_bar", {
                cur = tostring(hp.current or 0),
                max = tostring(hp.max),
            })))
        else
            panel:set_value(W.hp_bar_id, 0.0)
            panel:set_text(W.hp_bar_id, clamp_text(actor and T("stats.hp_unavail") or T("stats.hp_waiting")))
        end
    end

    local copper, why_c = game.inventory.count(COPPER_ROW)
    if W.copper_id then
        if copper then
            panel:set_text(W.copper_id, clamp_text(T("currency.money_row", { val = F.format_currency(copper) })))
        else
            panel:set_text(W.copper_id, clamp_text(T("currency.money_row", { val = tostring(why_c or "--") })))
        end
    end

    F.update_item_info()

    ST.last_summary = {
        world_ready = ST.world_ready,
        stat_id = STAT_IDS[ST.stat_idx] or 0,
        item_row = ST.item_row,
        item_qty = ST.item_qty,
        copper = copper,
    }

    if ST.world_ready and not ST.logged_ready then
        ST.logged_ready = true
        local ready_msg = string.format("PLAYER_TOOLKIT_READY hp=%s stam=%s mp=%s copper=%s",
            F.format_stat(hp), F.format_stat(stam), F.format_stat(mp), tostring(copper or "--"))
        F.set_status("status.ready", {
            money = copper and F.format_currency(copper) or T("currency.money_none"),
            dev = tostring(bsx.dev_mode),
        })
        bsx.log(ready_msg)
    end
end

function F.apply_stat_delta(delta, action_key, log_action)
    local stat_id = STAT_IDS[ST.stat_idx] or 0
    local ok, why = game.stats.add(stat_id, delta)
    if not ok then
        F.set_status("status.stat_blocked", { reason = tostring(why) })
        return bsx.log("player_toolkit: Stat add blocked: " .. tostring(why))
    end
    local delta_str = string.format("%+d", delta)
    F.set_status("status.stat_applied", {
        action = T(action_key),
        stat = tostring(stat_id),
        delta = delta_str,
    })
    bsx.bus.emit("player_toolkit.applied", { kind = "stat_add", stat_id = stat_id, delta = delta })
    bsx.log(string.format("player_toolkit: %s stat %d by %s", log_action, stat_id, delta_str))
    F.refresh()
end

function F.apply_inventory_add(row, qty, display_label, log_label)
    local ok, why = game.inventory.add(row, qty)
    if not ok then
        F.set_status("status.grant_blocked", { reason = tostring(why) })
        return bsx.log("player_toolkit: Item grant blocked: " .. tostring(why))
    end
    F.set_status("status.granted", { qty = qty, row = row, label = display_label })
    bsx.bus.emit("player_toolkit.applied", { kind = "inventory_add", row = row, count = qty })
    bsx.log(string.format("player_toolkit: Granted %d x row %d (%s)", qty, row, log_label or display_label))
    F.refresh()
end

function F.set_quantity(qty)
    ST.item_qty = math.floor(clamp(qty, 1, 100))
    if W.qty_slider_id then panel:set_value(W.qty_slider_id, ST.item_qty) end
    F.set_status("status.qty_set", { qty = ST.item_qty })
end

function F.find_bag_slot(target_row)
    local inv, why = game.inventory.list(4096)
    if not inv then return nil, why end
    if ST.selected_bag_row == target_row and ST.selected_bag_bucket ~= nil and ST.selected_bag_index ~= nil then
        for i = 1, #inv do
            local it = inv[i]
            if it.bucket == ST.selected_bag_bucket and it.index == ST.selected_bag_index and
               it.row == target_row and (tonumber(it.count) or 0) > 0 then
                return it.bucket, it.index
            end
        end
    end
    for i = 1, #inv do
        local it = inv[i]
        if it.row == target_row and (tonumber(it.count) or 0) > 0 then
            ST.selected_bag_bucket = it.bucket
            ST.selected_bag_index = it.index
            ST.selected_bag_row = it.row
            return it.bucket, it.index
        end
    end
    return nil, T("item.bag_not_found", { row = target_row })
end

function F.select_category(cat_or_nil)
    ST.selected_category = cat_or_nil
    ST.current_page = 1
    F.refresh_active_view(nil)
    if ST.selected_category == nil then
        F.set_status("status.cat_all_match", { count = ST.filtered_count })
    elseif ST.other_cat_hits > 0 then
        F.set_status("status.cat_other_match", {
            cat = ST.selected_category,
            count = ST.filtered_count,
            hits = ST.other_cat_hits,
        })
    else
        F.set_status("status.cat_items", { cat = ST.selected_category, count = ST.filtered_count })
    end
end

function F.build_ui()
    W = {}
    W.status_id = panel:text(clamp_text(T("status.waiting_world")))

    panel:begin_tab_bar("pt_tabs")

    panel:tab(T("tab.items"))
    W.copper_id = panel:text(clamp_text(T("currency.money_row", { val = "--" })))
    panel:button(T("btn.silver_100"), function() F.apply_inventory_add(COPPER_ROW, 10000, T("label.silver_100"), "100 Silver") end)
    panel:same_line()
    panel:button(T("btn.silver_10k"), function() F.apply_inventory_add(COPPER_ROW, 1000000, T("label.silver_10k"), "10000 Silver") end)

    panel:button(T("btn.catalog"), function()
        ST.view_mode = "catalog"
        ST.selected_category = nil
        ST.current_page = 1
        if not CAT.started or CAT.count == 0 then
            F.start_catalog_index(true)
            F.step_catalog_index()
        else
            F.refresh_active_view(ST.item_row)
            F.set_status("status.catalog_view", { filtered = ST.filtered_count, total = CAT.count })
        end
    end)
    panel:same_line()
    panel:button(T("btn.my_bag"), function()
        local inv, why = game.inventory.list(4096)
        if not inv then
            F.set_status("status.bag_failed", { reason = tostring(why) })
            return bsx.log("player_toolkit: Bag read failed: " .. tostring(why))
        end
        ST.view_mode = "bag"
        ST.selected_category = nil
        ST.current_page = 1
        BAG.count = 0
        BAG.rows = {}
        BAG.keys = {}
        BAG.labels = {}
        BAG.cats = {}
        BAG.hay = {}
        BAG.buckets = {}
        BAG.indices = {}
        BAG.cat_counts = {}

        local totals = {}
        local first_slot = {}
        local order = {}
        for i = 1, #inv do
            local it = inv[i]
            local cnt = tonumber(it.count) or 0
            if it.row and cnt > 0 then
                if not totals[it.row] then
                    totals[it.row] = 0
                    first_slot[it.row] = { bucket = it.bucket, index = it.index }
                    order[#order + 1] = it.row
                end
                totals[it.row] = totals[it.row] + cnt
            end
        end
        for i = 1, #order do
            local r = order[i]
            local meta = F.ensure_item_meta(r)
            local disp = (meta and meta.display_name) or game.item_display_name(r)
            local name = (meta and meta.name) or game.item_name(r) or "item"
            local cat_lbl = F.resolve_category_label(meta and meta.category_row or nil, name, meta and meta.item_type or nil)
            local sl = first_slot[r]
            local idx = BAG.count + 1
            BAG.count = idx
            BAG.rows[idx] = r
            BAG.keys[idx] = (meta and meta.key) or r
            BAG.labels[idx] = F.format_item_label({ row = r, display_name = disp, name = name }, " x" .. tostring(totals[r]))
            BAG.cats[idx] = cat_lbl
            BAG.hay[idx] = F.build_search_hay(r, BAG.keys[idx], disp, name, cat_lbl)
            BAG.buckets[idx] = sl and sl.bucket or nil
            BAG.indices[idx] = sl and sl.index or nil
            BAG.cat_counts[cat_lbl] = (BAG.cat_counts[cat_lbl] or 0) + 1
        end
        F.refresh_active_view(nil)
        F.set_status("status.bag_loaded", { count = BAG.count })
    end)
    panel:same_line()
    panel:button(T("btn.refresh_catalog"), function()
        ST.view_mode = "catalog"
        ST.selected_category = nil
        ST.current_page = 1
        ST.cat_name_cache = {}
        ST.item_meta_cache = {}
        F.start_catalog_index(true)
        F.step_catalog_index()
    end)

    panel:set_next_width(240)
    W.search_input_id = panel:input_text(T("input.search_item"), ST.search_query, function(text)
        F.parse_search_query(text)
        ST.current_page = 1
        if not CAT.started then
            F.start_catalog_index(true)
            F.step_catalog_index()
        end
        local source_count = F.get_active_source()
        F.rebuild_filtered_indices()
        F.render_current_page(nil)
        if ST.search_query == "" then
            F.set_status("status.showing_count", { filtered = ST.filtered_count })
        elseif ST.selected_category ~= nil and ST.other_cat_hits > 0 then
            F.set_status("status.search_other_cats", {
                query = ST.search_query,
                filtered = ST.filtered_count,
                cat = ST.selected_category,
                hits = ST.other_cat_hits,
            })
        else
            F.set_status("status.search_count", {
                query = ST.search_query,
                filtered = ST.filtered_count,
                total = source_count,
            })
        end
    end, { live = true })
    panel:same_line()
    panel:button(T("btn.clear"), function()
        F.parse_search_query("")
        panel:set_value(W.search_input_id, "")
        ST.current_page = 1
        local source_count = F.get_active_source()
        F.rebuild_filtered_indices()
        F.render_current_page(ST.item_row)
        F.set_status("status.showing_of", { filtered = ST.filtered_count, total = source_count })
    end)

    W.cat_status_id = panel:text(clamp_text(T("cat.status_init")))
    panel:button(T("btn.cat_prev"), function()
        local total_cats = #ST.active_category_list
        if total_cats == 0 then
            F.select_category(nil)
            return
        end
        if ST.selected_category == nil then
            F.select_category(ST.active_category_list[total_cats])
            return
        end
        for i = 1, total_cats do
            if ST.active_category_list[i] == ST.selected_category then
                F.select_category(i > 1 and ST.active_category_list[i - 1] or nil)
                return
            end
        end
        F.select_category(nil)
    end)
    panel:same_line()
    panel:button(T("btn.cat_next"), function()
        local total_cats = #ST.active_category_list
        if total_cats == 0 then
            F.select_category(nil)
            return
        end
        if ST.selected_category == nil then
            F.select_category(ST.active_category_list[1])
            return
        end
        for i = 1, total_cats do
            if ST.active_category_list[i] == ST.selected_category then
                F.select_category(i < total_cats and ST.active_category_list[i + 1] or nil)
                return
            end
        end
        F.select_category(nil)
    end)
    panel:same_line()
    panel:button(T("btn.all_cats"), function()
        F.select_category(nil)
    end)

    panel:section(T("sec.browse_cats"), false)
    W.cat_listbox_id = panel:listbox(T("list.categories"), { T("cat.all") }, {
        height = 140,
        searchable = true,
        selected = 1,
    }, function(idx)
        if idx <= 1 then
            F.select_category(nil)
        else
            local cat = ST.active_category_list[idx - 1]
            if cat then
                F.select_category(cat)
            end
        end
    end)
    panel:end_section()

    panel:button(T("btn.prev_page"), function()
        if ST.current_page > 1 then
            ST.current_page = ST.current_page - 1
            F.render_current_page(nil)
            F.set_status("status.page_nav", {
                page = ST.current_page,
                pages = math.max(1, math.ceil(ST.filtered_count / PAGE_SIZE)),
                count = ST.filtered_count,
            })
        end
    end)
    panel:same_line()
    panel:button(T("btn.next_page"), function()
        local total_pages = math.max(1, math.ceil(ST.filtered_count / PAGE_SIZE))
        if ST.current_page < total_pages then
            ST.current_page = ST.current_page + 1
            F.render_current_page(nil)
            F.set_status("status.page_nav", {
                page = ST.current_page,
                pages = total_pages,
                count = ST.filtered_count,
            })
        end
    end)
    panel:same_line()
    W.page_info_id = panel:text(clamp_text(T("page.empty")))

    W.catalog_listbox_id = panel:listbox(T("list.item_catalog"), ST.picker_entries, {
        height = 240,
        searchable = false,
        selected = 1,
    }, function(idx, label)
        local picked = ST.picker_entries[idx]
        if picked and picked.row then
            ST.item_row = picked.row
            ST.selected_bag_row = picked.row
            ST.selected_bag_bucket = picked.bucket
            ST.selected_bag_index = picked.index
            panel:set_value(W.row_input_id, tostring(ST.item_row))
            F.update_item_info()
            F.set_status("status.selected_item", { label = tostring(label or picked.label) })
        end
    end)

    panel:set_next_width(120)
    W.row_input_id = panel:input_text(T("input.item_row"), tostring(ST.item_row), function(text)
        local trimmed = tostring(text or ""):match("^%s*(%d+)%s*$")
        local n = trimmed and tonumber(trimmed) or nil
        if not n or n < 0 or n > 65534 then
            F.set_status("status.row_range_err")
            return bsx.log("player_toolkit: Item Row must be 0..65534")
        end
        ST.item_row = math.floor(n)
        if ST.selected_bag_row ~= ST.item_row then
            ST.selected_bag_bucket = nil
            ST.selected_bag_index = nil
        end
        F.ensure_item_meta(ST.item_row)
        F.update_item_info()
        F.set_status("status.selected_row", { row = ST.item_row })
    end)

    W.item_info_id = panel:text(clamp_text(T("item.info_init")))

    panel:set_next_width(160)
    W.qty_slider_id = panel:slider(T("slider.quantity"), 1.0, 100.0, ST.item_qty, function(val)
        ST.item_qty = math.floor(clamp(val + 0.5, 1, 100))
    end)
    panel:same_line()
    panel:button(T("btn.qty_1"), function() F.set_quantity(1) end)
    panel:same_line()
    panel:button(T("btn.qty_10"), function() F.set_quantity(10) end)
    panel:same_line()
    panel:button(T("btn.qty_50"), function() F.set_quantity(50) end)

    panel:push_color("button", "#B8333D")
    panel:push_color("button_hovered", "#D14650")
    panel:button(T("btn.grant_item"), function()
        local row = ST.item_row
        local meta = ST.item_meta_cache[row]
        local name = (meta and meta.display_name) or game.item_display_name(row)
            or (meta and meta.name) or game.item_name(row) or T("item.row_fallback", { row = row })
        F.apply_inventory_add(row, ST.item_qty, name, name)
    end)
    panel:pop_color(2)
    panel:button(T("btn.remove_1"), function()
        if not (game.inventory and game.inventory.remove) then
            F.set_status("status.remove_need_approval")
            return
        end
        local row = ST.item_row
        local b, idx_or_why = F.find_bag_slot(row)
        if not b then
            F.set_status("status.remove_blocked", { reason = tostring(idx_or_why) })
            return
        end
        local ok, why = game.inventory.remove(b, idx_or_why, 1)
        if ok then
            F.set_status("status.removed_one", { row = row, bucket = b, index = idx_or_why })
            bsx.after(150, function()
                F.refresh()
                if ST.view_mode == "bag" then
                    local inv = game.inventory.list(4096)
                    if inv then
                        F.set_status("status.removed_one_bag", { row = row, bag = #inv })
                    end
                end
            end)
        else
            F.set_status("status.remove_blocked", { reason = tostring(why) })
        end
    end)
    panel:same_line()
    panel:button(T("btn.remove_stack"), function()
        if not (game.inventory and game.inventory.remove) then
            F.set_status("status.remove_need_approval")
            return
        end
        local row = ST.item_row
        local b, idx_or_why = F.find_bag_slot(row)
        if not b then
            F.set_status("status.remove_blocked", { reason = tostring(idx_or_why) })
            return
        end
        local qty = 1
        local inv = game.inventory.list(4096)
        if inv then
            for i = 1, #inv do
                if inv[i].bucket == b and inv[i].index == idx_or_why then
                    qty = math.min(10000000, math.max(1, math.floor(tonumber(inv[i].count) or 1)))
                    break
                end
            end
        end
        local ok, why = game.inventory.remove(b, idx_or_why, qty)
        if ok then
            F.set_status("status.removed_stack", { qty = qty, row = row, bucket = b, index = idx_or_why })
            bsx.after(150, F.refresh)
        else
            F.set_status("status.remove_blocked", { reason = tostring(why) })
        end
    end)
    panel:end_tab()

    panel:tab(T("tab.stats"))
    W.stats_readout_id = panel:text(clamp_text(T("stats.readout", { hp = "--", stam = "--", mp = "--" })))
    W.hp_bar_id = panel:progress(0.0, clamp_text(T("stats.hp_bar", { cur = "--", max = "--" })))
    W.stat_combo_id = panel:combo(T("combo.stat"), pack_combo_items(ST.stat_labels, T("stat.hp_default")), ST.stat_idx, function(idx)
        ST.stat_idx = idx
        F.set_status("status.stat_selected", { label = tostring(ST.stat_labels[ST.stat_idx] or ST.stat_idx) })
    end)
    panel:button(T("btn.add_1000"), function() F.apply_stat_delta(1000, "status.stat_action_added", "Added") end)
    panel:same_line()
    panel:button(T("btn.add_10000"), function() F.apply_stat_delta(10000, "status.stat_action_added", "Added") end)
    panel:same_line()
    panel:button(T("btn.full_heal"), function()
        local stat_id = STAT_IDS[ST.stat_idx] or 0
        local actor, why_a = game.player()
        if not actor then
            F.set_status("status.stat_read_blocked", { reason = tostring(why_a) })
            return bsx.log("player_toolkit: Stat read blocked: " .. tostring(why_a))
        end
        local st, why_s = game.stats.read(actor, stat_id)
        if not st then
            F.set_status("status.stat_read_blocked", { reason = tostring(why_s) })
            return bsx.log("player_toolkit: Stat read blocked: " .. tostring(why_s))
        end
        local delta = math.floor((st.max or 0) - (st.current or 0))
        if delta <= 0 then
            local lbl = tostring(ST.stat_labels[ST.stat_idx] or stat_id)
            F.set_status("status.stat_already_max", { label = lbl })
            return bsx.log("player_toolkit: " .. lbl .. " already at max")
        end
        F.apply_stat_delta(math.min(1000000, delta), "status.stat_action_heal", "Full Heal")
    end)
    panel:end_tab()
    panel:end_tab_bar()

    F.render_status()
end

F.build_ui()

bsx.on("language_changed", function()
    ST.stat_names_loaded = false
    F.reset_default_stat_labels()
    panel:set_title(T("panel.title"))
    panel:set_theme(TOOLKIT_THEME)
    panel:clear()
    F.build_ui()
    if CAT.started or BAG.count > 0 then
        F.refresh_active_view(ST.item_row)
    end
    if ST.world_ready then
        F.refresh()
    end
end)

bsx.bus.provide("player_toolkit.state", function()
    return ST.last_summary
end)

local function on_world_entered()
    if ST.world_ready then return end
    ST.world_ready = true
    F.refresh()
    if not CAT.started then
        F.start_catalog_index(false)
        F.step_catalog_index()
    end
end

local function sync_world_ready()
    if ST.world_ready then return end
    local ps = game.player_state()
    if ps and ps.world_ready then
        on_world_entered()
    end
end

local function on_world_left()
    ST.world_ready = false
    ST.logged_ready = false
    CAT.started = false
    CAT.indexing = false
    F.reset_catalog_store()
    BAG.count = 0
    BAG.rows = {}
    BAG.keys = {}
    BAG.labels = {}
    BAG.cats = {}
    BAG.hay = {}
    BAG.buckets = {}
    BAG.indices = {}
    BAG.cat_counts = {}
    ST.item_meta_cache = {}
    ST.cat_name_cache = {}
    ST.filtered_indices = nil
    ST.filtered_count = 0
    ST.other_cat_hits = 0
    ST.current_page = 1
end

bsx.on("world_ready", on_world_entered)
bsx.on("save_load", on_world_left)
pcall(bsx.on, "load_request", on_world_left)
pcall(bsx.on, "title_screen", on_world_left)

local last_poll = 0
bsx.on("frame", function()
    if not ST.logged_panel then
        ST.logged_panel = true
        bsx.log("player_toolkit: panel active dev=" .. tostring(bsx.dev_mode))
    end
    sync_world_ready()
    if CAT.indexing then
        F.step_catalog_index()
    end
    if ST.world_ready and not ST.logged_ready then
        F.refresh()
    end
    if not ST.world_ready then return end
    local now = os.clock()
    if now - last_poll >= refresh_seconds then
        last_poll = now
        F.refresh()
    end
end)
