-- Custom Teleport Bookmarks & Shareable Waypoints (Changes tier, Lua API 7+)
local T = bsx.i18n.load()

local FILE = "bookmarks.json"
local p = bsx.ui.panel(T("panel.title"))
p:set_theme({ accent = "#D7263D", child_bg = "#141318" })

local bookmarks = {}
if bsx.fs.exists(FILE) then
    local ok, parsed = pcall(bsx.json.decode, bsx.fs.read(FILE))
    if ok and type(parsed) == "table" then bookmarks = parsed end
end

local default_spot_name = T("default.spot_name")
local new_name, filter_q, sel = default_spot_name, "", 1
local shown_indices, list_id = {}, nil

local function save_all() bsx.fs.write(FILE, bsx.json.encode(bookmarks)) end

local function refresh_list()
    local items, q = {}, filter_q:lower()
    shown_indices = {}
    for i, bm in ipairs(bookmarks) do
        local lbl = string.format("%s (%.0f, %.0f, %.0f)", bm.name, bm.x, bm.y, bm.z)
        if q == "" or lbl:lower():find(q, 1, true) then
            items[#items + 1] = lbl
            shown_indices[#shown_indices + 1] = i
        end
    end
    if #items == 0 then
        items[1] = (#bookmarks == 0) and T("list.empty_saved") or T("list.empty_match")
    end
    if list_id then p:set_items(list_id, items, math.min(sel, #items)) end
end

local function build_panel()
    p:input_text(T("input.new_name"), new_name, function(v)
        new_name = (v ~= "" and v or T("default.fallback_name"))
    end)
    p:same_line()
    p:button(T("btn.save_here"), function()
        local pos, err = game.player_position()
        if not pos then bsx.ui.toast(tostring(err), { level = "warn" }); return end
        bookmarks[#bookmarks + 1] = { name = new_name, x = pos.x, y = pos.y, z = pos.z, yaw = pos.yaw_deg or 0 }
        save_all()
        refresh_list()
        bsx.ui.toast(T("toast.saved", { name = new_name }), { level = "ok" })
    end)

    p:input_text(T("input.search"), filter_q, function(v) filter_q = v or ""; refresh_list() end, { live = true })
    list_id = p:listbox(T("list.saved_spots"), { T("list.empty_saved") }, { height = 200 }, function(idx) sel = idx end)

    p:button(T("btn.teleport"), function()
        local bm = bookmarks[shown_indices[sel] or 0]
        if not bm then return end
        local ok, err = game.world.teleport(bm.x, bm.y, bm.z, bm.yaw or 0, true)
        bsx.ui.toast(ok and T("toast.warped", { name = bm.name }) or tostring(err), { level = ok and "ok" or "warn" })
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
        table.remove(bookmarks, real_idx)
        save_all()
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
