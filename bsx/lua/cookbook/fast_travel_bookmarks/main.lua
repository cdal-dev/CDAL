-- Custom Teleport Bookmarks & Shareable Waypoints (Changes tier, Lua API 7+)
local T = bsx.i18n.load()

local FILE = "bookmarks.json"
local MAX_ITEMS = 2048 -- panel:listbox limit
local p = bsx.ui.panel(T("panel.title"))
p:set_theme({ accent = "#D7263D", child_bg = "#141318" })

local function shorten(text, max_bytes)
    if #text <= max_bytes then return text end
    local cut = max_bytes - 3
    while cut > 0 do
        local b = string.byte(text, cut + 1)
        if b < 0x80 or b >= 0xC0 then break end
        cut = cut - 1
    end
    return text:sub(1, cut) .. "..."
end

local function valid_number(n, bound)
    return type(n) == "number" and math.abs(n) <= bound
end

local function valid_bookmark(bm)
    return type(bm) == "table" and type(bm.name) == "string" and bm.name ~= ""
        and not bm.name:find("%z") and valid_number(bm.x, 1e7) and valid_number(bm.y, 1e7)
        and valid_number(bm.z, 1e7) and (bm.yaw == nil or valid_number(bm.yaw, 3600))
end

local bookmarks = {}
local function load_bookmarks()
    if not bsx.fs.exists(FILE) then return true end
    local parsed = bsx.json.decode(bsx.fs.read(FILE))
    if type(parsed) ~= "table" then return false end
    local count = 0
    for key in pairs(parsed) do
        if type(key) ~= "number" then return false end
        count = count + 1
    end
    for _, bm in ipairs(parsed) do
        if #bookmarks < MAX_ITEMS and valid_bookmark(bm) then
            bookmarks[#bookmarks + 1] = bm
        end
    end
    return #bookmarks == count
end

local loaded, valid_file = pcall(load_bookmarks)
if not loaded or not valid_file then
    bsx.ui.toast(T("status.storage_error"), { level = "warn" })
end

local default_spot_name = T("default.spot_name")
local new_name, filter_q, sel = default_spot_name, "", 1
local shown_indices, list_id = {}, nil

local function save_all()
    local ok, saved = pcall(function()
        -- Keep a damaged or unreadable file intact for recovery.
        if not loaded or not valid_file then return false end
        local json = bsx.json.encode(bookmarks)
        return json and bsx.fs.write(FILE, json)
    end)
    if ok and saved then return true end
    bsx.ui.toast(T("status.storage_error"), { level = "warn" })
    return false
end

local function refresh_list()
    local items, q = {}, filter_q:lower()
    shown_indices = {}
    for i, bm in ipairs(bookmarks) do
        local coords = string.format(" (%.0f, %.0f, %.0f)", bm.x, bm.y, bm.z)
        if q == "" or (bm.name .. coords):lower():find(q, 1, true) then
            items[#items + 1] = shorten(bm.name, 127 - #coords) .. coords
            shown_indices[#shown_indices + 1] = i
        end
    end
    if #items == 0 then
        items[1] = (#bookmarks == 0) and T("list.empty_saved") or T("list.empty_match")
    end
    sel = math.max(1, math.min(sel, #items))
    if list_id then p:set_items(list_id, items, sel) end
end

local function build_panel()
    p:input_text(T("input.new_name"), new_name, function(v)
        new_name = (v ~= "" and v or T("default.fallback_name"))
    end)
    p:same_line()
    p:button(T("btn.save_here"), function()
        local pos, err = game.player_position()
        if not pos then bsx.ui.toast(tostring(err), { level = "warn" }); return end
        local bm = { name = new_name, x = pos.x, y = pos.y, z = pos.z, yaw = pos.yaw_deg or 0 }
        if #bookmarks >= MAX_ITEMS or not valid_bookmark(bm) then
            bsx.ui.toast(T("status.storage_error"), { level = "warn" })
            return
        end
        bookmarks[#bookmarks + 1] = bm
        if not save_all() then table.remove(bookmarks); return end
        refresh_list()
        bsx.ui.toast(shorten(T("toast.saved", { name = new_name }), 159), { level = "ok" })
    end)

    p:input_text(T("input.search"), filter_q, function(v) filter_q = v or ""; refresh_list() end, { live = true })
    list_id = p:listbox(T("list.saved_spots"), { T("list.empty_saved") }, { height = 200 }, function(idx) sel = idx end)

    p:button(T("btn.teleport"), function()
        local bm = bookmarks[shown_indices[sel] or 0]
        if not bm then return end
        if not game.world.teleport then
            bsx.ui.toast(T("status.read_only"), { level = "warn" })
            return
        end
        local ok, err = game.world.teleport(bm.x, bm.y, bm.z, bm.yaw or 0, true)
        local msg = ok and T("toast.warped", { name = shorten(bm.name, 127) }) or tostring(err)
        bsx.ui.toast(shorten(msg, 159), { level = ok and "ok" or "warn" })
    end)
    p:same_line()
    p:button(T("btn.copy_json"), function()
        local bm = bookmarks[shown_indices[sel] or 0]
        if bm and bsx.system.copy_text(bsx.json.encode(bm)) then
            bsx.ui.toast(T("toast.copied"), { level = "ok" })
        end
    end)
    p:same_line()
    p:button(T("btn.delete"), function()
        local real_idx = shown_indices[sel]
        if not real_idx then return end
        local removed = table.remove(bookmarks, real_idx)
        if not save_all() then table.insert(bookmarks, real_idx, removed); return end
        refresh_list()
    end)
    refresh_list()
end

build_panel()

bsx.on("language_changed", function()
    local next_default = T("default.spot_name")
    if new_name == default_spot_name then
        new_name = next_default
    end
    default_spot_name = next_default
    p:set_title(T("panel.title"))
    p:clear()
    build_panel()
end)
