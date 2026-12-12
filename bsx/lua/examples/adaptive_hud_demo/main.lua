-- Adaptive HUD Studio (Lua API 9)
-- Interactive BSX Overlay panel to hide/show named HUD elements, toggle cutscene letterbox,
-- and inspect discovered UI views.

local T = bsx.i18n.load()

local state = {
    letterbox_enabled = true,
    letterbox_scale = 1.0,
    hide_minimap = false,
    hide_gauges = false,
    hide_quickslot = false,
    hide_crosshair = false,
    hide_hud = false,
    has_status = false,
    extra_key = nil,
    extra_vars = nil,
    extra_raw = nil,
}

local panel
local s_lb_scale
local c_lb, c_mm_hide, c_gauges_hide, c_qs_hide, c_ch_hide, c_hud_hide
local l_status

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

local function is_world_ready()
    local ps = game.player_state and game.player_state()
    return ps and ps.world_ready == true
end

local function format_status_text()
    if not state.has_status then
        return clamp_text(T("status.ready_hint"))
    end
    local elems = game.ui.hud_elements() or {}
    local found_cnt = 0
    for i = 1, #elems do
        if elems[i].found then found_cnt = found_cnt + 1 end
    end
    local extra_str = ""
    if state.extra_key then
        extra_str = " | " .. T(state.extra_key, state.extra_vars)
    elseif state.extra_raw and state.extra_raw ~= "" then
        extra_str = " | " .. tostring(state.extra_raw)
    end
    return clamp_text(T("status.line", {
        state = state.letterbox_enabled and T("val.on") or T("val.off"),
        scale = string.format("%.2f", state.letterbox_scale),
        count = found_cnt,
        extra = extra_str,
    }))
end

local function refresh_status(extra_key, extra_vars, extra_raw)
    state.has_status = true
    if extra_key ~= false then
        state.extra_key = extra_key
        state.extra_vars = extra_vars
        state.extra_raw = extra_raw
    end
    if l_status then panel:set_text(l_status, format_status_text()) end
end

local function apply_all()
    if not is_world_ready() then
        refresh_status("extra.wait_world", nil, nil)
        return
    end
    if not game.ui.set_letterbox or not game.ui.set_hud_element then
        return refresh_status("status.read_only")
    end
    local ok, err = game.ui.set_letterbox(state.letterbox_enabled, state.letterbox_scale)
    if not ok then return refresh_status(nil, nil, err) end
    for _, view in ipairs({
        {"MinimapView", state.hide_minimap}, {"StatusGaugeView", state.hide_gauges},
        {"ItemQuickSlotView2", state.hide_quickslot}, {"CrossHairAutoTargetingView", state.hide_crosshair},
        {"HudView", state.hide_hud},
    }) do
        ok, err = game.ui.set_hud_element(view[1], not view[2])
        if not ok then return refresh_status(nil, nil, err) end
    end
    refresh_status(nil)
    return true
end

local function sync_widgets()
    if c_lb then panel:set_value(c_lb, state.letterbox_enabled) end
    if s_lb_scale then panel:set_value(s_lb_scale, state.letterbox_scale) end
    if c_mm_hide then panel:set_value(c_mm_hide, state.hide_minimap) end
    if c_gauges_hide then panel:set_value(c_gauges_hide, state.hide_gauges) end
    if c_qs_hide then panel:set_value(c_qs_hide, state.hide_quickslot) end
    if c_ch_hide then panel:set_value(c_ch_hide, state.hide_crosshair) end
    if c_hud_hide then panel:set_value(c_hud_hide, state.hide_hud) end
end

local function reset_defaults()
    if not is_world_ready() then return refresh_status("extra.wait_world") end
    if not game.ui.clear_hud_overrides or not game.ui.set_letterbox then
        return refresh_status("status.read_only")
    end
    local ok, err = game.ui.clear_hud_overrides()
    if ok then ok, err = game.ui.set_letterbox(true, 1.0) end
    if not ok then return refresh_status(nil, nil, err) end
    state.letterbox_enabled = true
    state.letterbox_scale = 1.0
    state.hide_minimap = false
    state.hide_gauges = false
    state.hide_quickslot = false
    state.hide_crosshair = false
    state.hide_hud = false
    sync_widgets()
    refresh_status("extra.reset_native", nil, nil)
end

panel = bsx.ui.panel(T("ui.title"))

local function build_panel()
    if not panel then return end
    panel:clear()
    l_status = panel:text(format_status_text())

    panel:section(T("sec.presets"))
    panel:button(T("btn.minimal_hud"), function()
        state.letterbox_enabled = false
        state.letterbox_scale = 0.0
        state.hide_minimap = false
        state.hide_gauges = true
        state.hide_quickslot = true
        state.hide_crosshair = true
        state.hide_hud = false
        local ok = apply_all()
        sync_widgets()
        if ok then refresh_status("extra.minimal_applied") end
    end)
    panel:same_line()
    panel:button(T("btn.hide_all"), function()
        state.hide_minimap = true
        state.hide_gauges = true
        state.hide_quickslot = true
        state.hide_crosshair = true
        state.hide_hud = true
        local ok = apply_all()
        sync_widgets()
        if ok then refresh_status("extra.all_hidden") end
    end)
    panel:same_line()
    panel:button(T("btn.reset_native"), reset_defaults)

    panel:section(T("sec.visibility"))
    c_mm_hide = panel:checkbox(T("opt.hide_minimap", { view = "MinimapView" }), state.hide_minimap, function(v) state.hide_minimap = v; apply_all() end)
    c_gauges_hide = panel:checkbox(T("opt.hide_gauges", { view = "StatusGaugeView" }), state.hide_gauges, function(v) state.hide_gauges = v; apply_all() end)
    c_qs_hide = panel:checkbox(T("opt.hide_quickslot", { view = "ItemQuickSlotView2" }), state.hide_quickslot, function(v) state.hide_quickslot = v; apply_all() end)
    c_ch_hide = panel:checkbox(T("opt.hide_crosshair", { view = "CrossHairAutoTargetingView" }), state.hide_crosshair, function(v) state.hide_crosshair = v; apply_all() end)
    c_hud_hide = panel:checkbox(T("opt.hide_hud", { view = "HudView" }), state.hide_hud, function(v) state.hide_hud = v; apply_all() end)

    panel:section(T("sec.letterbox"))
    c_lb = panel:checkbox(T("opt.letterbox"), state.letterbox_enabled, function(v) state.letterbox_enabled = v; apply_all() end)
    s_lb_scale = panel:slider(T("opt.letterbox_scale"), 0.0, 2.0, state.letterbox_scale, function(v) state.letterbox_scale = v; apply_all() end)

    panel:section(T("sec.inspector"))
    panel:button(T("btn.log_views"), function()
        local elems = game.ui.hud_elements() or {}
        local names = {}
        for i = 1, #elems do
            if elems[i].found then
                names[#names + 1] = elems[i].name
            end
        end
        table.sort(names)
        local total = #names
        if total == 0 then
            bsx.log("Discovered HUD views: none yet (wait for HUD activity)")
            refresh_status("extra.no_views", nil, nil)
            return
        end
        local max_lines = 6
        local idx = 1
        local lines = 0
        local logged = 0
        while idx <= total and lines < max_lines do
            local first = idx
            local buf = {}
            local chars = 0
            while idx <= total and #buf < 8 do
                local n = names[idx]
                local add = (#buf > 0 and 2 or 0) + #n
                if #buf > 0 and (chars + add > 320) then break end
                buf[#buf + 1] = n
                chars = chars + add
                idx = idx + 1
            end
            local last = idx - 1
            lines = lines + 1
            logged = last
            bsx.log(string.format("HUD views [%d-%d/%d]: %s", first, last, total, table.concat(buf, ", ")))
        end
        if logged < total then
            bsx.log(string.format("HUD views: %d more omitted (%d total)", total - logged, total))
        end
        refresh_status("extra.logged_views", { logged = logged, total = total }, nil)
    end)
end

build_panel()

bsx.on("language_changed", function()
    if panel and panel:active() then
        panel:set_title(T("ui.title"))
        build_panel()
    end
end)

local function has_any_override()
    return not state.letterbox_enabled
        or math.abs(state.letterbox_scale - 1.0) > 1e-4
        or state.hide_minimap
        or state.hide_gauges
        or state.hide_quickslot
        or state.hide_crosshair
        or state.hide_hud
end

bsx.on("world_ready", function()
    if has_any_override() then
        apply_all()
    else
        refresh_status(nil, nil, nil)
    end
end)

if is_world_ready() then
    refresh_status(nil, nil, nil)
end

bsx.every(1000, function()
    refresh_status(false)
end)

function on_unload()
    if game.ui.clear_hud_overrides then game.ui.clear_hud_overrides() end
end
