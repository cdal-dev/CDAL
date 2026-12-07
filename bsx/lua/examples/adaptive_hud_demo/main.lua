-- Adaptive HUD Studio (Lua API 9)
-- Interactive BSX Overlay panel to hide/show named HUD elements, toggle cutscene letterbox,
-- and inspect discovered UI views.

local state = {
    letterbox_enabled = true,
    letterbox_scale = 1.0,
    hide_minimap = false,
    hide_gauges = false,
    hide_quickslot = false,
    hide_crosshair = false,
    hide_hud = false,
}

local panel
local s_lb_scale
local c_lb, c_mm_hide, c_gauges_hide, c_qs_hide, c_ch_hide, c_hud_hide
local l_status

local function is_world_ready()
    local ps = game.player_state and game.player_state()
    return ps and ps.world_ready == true
end

local function refresh_status(extra)
    local elems = game.ui.hud_elements() or {}
    local found_cnt = 0
    for i = 1, #elems do
        if elems[i].found then found_cnt = found_cnt + 1 end
    end
    local msg = string.format(
        "Letterbox: %s (%.2fx) | Live Views: %d%s",
        state.letterbox_enabled and "ON" or "OFF",
        state.letterbox_scale,
        found_cnt,
        extra and (" | " .. extra) or ""
    )
    if l_status then panel:set_text(l_status, msg) end
end

local function apply_all()
    if not is_world_ready() then
        refresh_status("Wait for world_ready")
        return
    end
    local err_msg = nil
    local ok, err = game.ui.set_letterbox(state.letterbox_enabled, state.letterbox_scale)
    if not ok then err_msg = err end
    game.ui.set_hud_element("MinimapView", not state.hide_minimap)
    game.ui.set_hud_element("StatusGaugeView", not state.hide_gauges)
    game.ui.set_hud_element("ItemQuickSlotView2", not state.hide_quickslot)
    game.ui.set_hud_element("CrossHairAutoTargetingView", not state.hide_crosshair)
    game.ui.set_hud_element("HudView", not state.hide_hud)
    refresh_status(err_msg)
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
    state.letterbox_enabled = true
    state.letterbox_scale = 1.0
    state.hide_minimap = false
    state.hide_gauges = false
    state.hide_quickslot = false
    state.hide_crosshair = false
    state.hide_hud = false
    if is_world_ready() then
        game.ui.clear_hud_overrides()
        game.ui.set_letterbox(true, 1.0)
    end
    sync_widgets()
    refresh_status("Reset to native HUD")
end

panel = bsx.ui.panel("Adaptive HUD Studio", {
    title = "Adaptive HUD Studio",
    width = 390,
    toggle_key = "ctrl+alt+shift+f2",
})

l_status = panel:text("Adaptive HUD ready (Ctrl+Alt+Shift+F2)")

panel:section("Presets")
panel:button("Minimal HUD", function()
    state.letterbox_enabled = false
    state.letterbox_scale = 0.0
    state.hide_minimap = false
    state.hide_gauges = true
    state.hide_quickslot = true
    state.hide_crosshair = true
    state.hide_hud = false
    apply_all()
    sync_widgets()
    refresh_status("Minimal HUD preset applied")
end)
panel:same_line()
panel:button("Hide All HUD", function()
    state.hide_minimap = true
    state.hide_gauges = true
    state.hide_quickslot = true
    state.hide_crosshair = true
    state.hide_hud = true
    apply_all()
    sync_widgets()
    refresh_status("All HUD elements hidden")
end)
panel:same_line()
panel:button("Reset Native HUD", reset_defaults)

panel:section("HUD Element Visibility")
c_mm_hide = panel:checkbox("Hide Minimap (MinimapView)", state.hide_minimap, function(v) state.hide_minimap = v; apply_all() end)
c_gauges_hide = panel:checkbox("Hide Status Gauges (StatusGaugeView)", state.hide_gauges, function(v) state.hide_gauges = v; apply_all() end)
c_qs_hide = panel:checkbox("Hide Quick Slots (ItemQuickSlotView2)", state.hide_quickslot, function(v) state.hide_quickslot = v; apply_all() end)
c_ch_hide = panel:checkbox("Hide Crosshair (CrossHairAutoTargetingView)", state.hide_crosshair, function(v) state.hide_crosshair = v; apply_all() end)
c_hud_hide = panel:checkbox("Hide Main HUD (HudView)", state.hide_hud, function(v) state.hide_hud = v; apply_all() end)

panel:section("Cutscene Letterbox")
c_lb = panel:checkbox("Cutscene Letterbox Bars", state.letterbox_enabled, function(v) state.letterbox_enabled = v; apply_all() end)
s_lb_scale = panel:slider("Letterbox Height Scale", 0.0, 2.0, state.letterbox_scale, function(v) state.letterbox_scale = v; apply_all() end)

panel:section("Inspector")
panel:button("Log Discovered HUD Views", function()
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
        refresh_status("No HUD views discovered yet")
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
    refresh_status(string.format("Logged %d/%d views to bsx.log", logged, total))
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
        refresh_status(nil)
    end
end)

if is_world_ready() then
    refresh_status(nil)
end

bsx.every(1000, function()
    refresh_status(nil)
end)

function on_unload()
    game.ui.clear_hud_overrides()
end
