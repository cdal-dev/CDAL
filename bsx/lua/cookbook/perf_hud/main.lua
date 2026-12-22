-- Performance HUD (Safe-tier, Lua API 7+, zero game addresses)
-- Resolution-aware FPS / 1% low / frame time / RAM corner overlay + clipboard benchmark export.

local T = bsx.i18n.load()

local SECTION = "PerfHud"
local CORNERS = { "TopLeft", "TopRight", "BottomLeft", "BottomRight" }
local CORNER_KEYS = { "corner.tl", "corner.tr", "corner.bl", "corner.br" }

local visible = config.bool(SECTION, "Visible", true)
local corner_name = config.string(SECTION, "Corner", "TopRight")
local show_ram = config.bool(SECTION, "ShowRam", true)
local show_low = config.bool(SECTION, "Show1PctLow", true)
local show_ms = config.bool(SECTION, "ShowFrameTime", true)
local opacity = math.max(0.2, math.min(1.0, config.float(SECTION, "Opacity", 0.82)))

local corner_idx = 2
for i, name in ipairs(CORNERS) do
    if name == corner_name then corner_idx = i; break end
end

local panel = bsx.ui and bsx.ui.panel(T("panel.title")) or nil
local fps_lbl_id, sys_lbl_id, ram_lbl_id
local last_sys, last_mem = nil, nil

local function clamp_utf8(s, max_b)
    s = tostring(s or "")
    if #s <= max_b then return s end
    local i = max_b
    while i > 0 do
        local b = string.byte(s, i)
        if b < 0x80 or b >= 0xC0 then
            local seq = (b >= 0xF0 and 4) or (b >= 0xE0 and 3) or (b >= 0xC0 and 2) or 1
            return string.sub(s, 1, (i + seq - 1 <= max_b) and (i + seq - 1) or (i - 1))
        end
        i = i - 1
    end
    return ""
end

local function persist(key, val)
    config.set(SECTION, key, val)
    pcall(config.save)
end

local function toast(msg, level)
    if bsx.ui and bsx.ui.toast then
        bsx.ui.toast(clamp_utf8(msg, 150), { level = level or "info", duration_ms = 2200 })
    end
end

local function rgba_hex(rgb_hex, alpha01)
    local a = math.max(0, math.min(255, math.floor(alpha01 * 255 + 0.5)))
    return string.format("#%s%02X", rgb_hex, a)
end

local function measure_width(text, scale)
    if bsx.draw and bsx.draw.measure_text then
        local ok, size = pcall(bsx.draw.measure_text, text, scale or 1.0)
        if ok and size and size.w and size.w > 0 then
            return size.w
        end
    end
    return (#text * 8) * (scale or 1.0)
end

local function format_fps_line(sys)
    local parts = { T("hud.fps", { fps = string.format("%.1f", sys.fps or 0) }) }
    if show_low then
        parts[#parts + 1] = T("hud.low_1pct", { low = string.format("%.1f", sys.fps_1pct_low or 0) })
    end
    if show_ms then
        parts[#parts + 1] = T("hud.frame_ms", { ms = string.format("%.1f", sys.frame_ms or 0) })
    end
    return table.concat(parts, "  |  ")
end

local function render_hud(sys, mem_info)
    if not bsx.draw then return end
    if not visible or not sys then
        pcall(bsx.draw.clear)
        return
    end

    local vw = math.max(640, sys.viewport_w or 1920)
    local vh = math.max(480, sys.viewport_h or 1080)
    local line1 = clamp_utf8(format_fps_line(sys), 120)
    local line2 = nil
    if show_ram and mem_info then
        line2 = clamp_utf8(T("hud.ram_line", {
            ws = string.format("%.0f", mem_info.working_set_mb or 0),
            peak = string.format("%.0f", mem_info.peak_working_set_mb or 0),
            sys = string.format("%d", mem_info.system_load_pct or 0),
        }), 120)
    end

    local box_w = math.max(255, math.ceil(measure_width(line1, 1.0)) + 28)
    if line2 then
        box_w = math.max(box_w, math.ceil(measure_width(line2, 0.95)) + 28)
    end
    local box_h = line2 and 54 or 32
    local pad = 18

    local c = CORNERS[corner_idx] or "TopRight"
    local x = (c == "TopRight" or c == "BottomRight") and (vw - box_w - pad) or pad
    local y = (c == "BottomLeft" or c == "BottomRight") and (vh - box_h - pad) or pad

    local fps = sys.fps or 0
    local fps_col = (fps >= 55 or fps <= 0.1) and "#6CC08AFF" or (fps >= 30 and "#D9A92BFF" or "#F07A6AFF")

    pcall(bsx.draw.clear)
    pcall(bsx.draw.rect, x, y, box_w, box_h, rgba_hex("0D1015", opacity), true)
    pcall(bsx.draw.rect, x, y, 3, box_h, "#D7263DFF", true)
    pcall(bsx.draw.rect, x, y, box_w, box_h, "#2F3540AA", false, 1.0)
    pcall(bsx.draw.text, x + 12, y + 7, line1, fps_col, 1.0)
    if line2 then
        pcall(bsx.draw.text, x + 12, y + 29, line2, "#E8EAEDEE", 0.95)
    end
end

local function update_all()
    if not bsx.system then return end
    last_sys = bsx.system.info()
    last_mem = bsx.memory and bsx.memory.info() or nil
    render_hud(last_sys, last_mem)

    if panel and last_sys then
        if fps_lbl_id then
            panel:set_text(fps_lbl_id, clamp_utf8(format_fps_line(last_sys), 120))
        end
        if sys_lbl_id then
            panel:set_text(sys_lbl_id, clamp_utf8(T("panel.viewport_fmt", {
                w = last_sys.viewport_w or 0,
                h = last_sys.viewport_h or 0,
                hz = last_sys.monitor_hz or 0,
                frames = last_sys.frame_count or 0,
            }), 120))
        end
        if ram_lbl_id and last_mem then
            panel:set_text(ram_lbl_id, clamp_utf8(T("panel.ram_fmt", {
                ws = string.format("%.0f", last_mem.working_set_mb or 0),
                peak = string.format("%.0f", last_mem.peak_working_set_mb or 0),
                priv = string.format("%.0f", last_mem.private_mb or 0),
            }), 120))
        end
    end
end

local function copy_benchmark_snapshot()
    local s = last_sys or (bsx.system and bsx.system.info())
    local m = last_mem or (bsx.memory and bsx.memory.info())
    if not s or not bsx.system then return end
    local text = string.format(
        "Crimson Desert Perf Snapshot | %dx%d @ %dHz | FPS %.1f (1%% low %.1f, %.1f ms) | RAM %.0f MB (Peak %.0f MB, Private %.0f MB, Sys %d%%) | Uptime %.0fs",
        s.viewport_w or 0, s.viewport_h or 0, s.monitor_hz or 0,
        s.fps or 0, s.fps_1pct_low or 0, s.frame_ms or 0,
        m and (m.working_set_mb or 0) or 0, m and (m.peak_working_set_mb or 0) or 0,
        m and (m.private_mb or 0) or 0, m and (m.system_load_pct or 0) or 0,
        s.uptime_sec or 0)
    local ok, err = bsx.system.copy_text(text)
    if ok then
        toast(T("toast.copied"), "ok")
    else
        toast(T("toast.copy_failed", { err = tostring(err or T("err.clipboard_busy")) }), "warn")
    end
end

local function build_panel()
    if not panel then return end
    fps_lbl_id = panel:text(T("panel.fps_waiting"))
    sys_lbl_id = panel:text(T("panel.viewport_reading"))
    ram_lbl_id = panel:text(T("panel.ram_reading"))
    panel:button(T("btn.copy_snapshot"), copy_benchmark_snapshot)
    panel:same_line()
    panel:button(T("btn.trim_ram"), function()
        if not bsx.memory then return end
        local res, err = bsx.memory.trim()
        toast(res and T("toast.trim_queued") or tostring(err or T("err.cooldown")), res and "ok" or "warn")
    end)
    panel:separator()

    panel:checkbox(T("check.show_hud"), visible, function(v)
        visible = v
        persist("Visible", v)
        render_hud(last_sys, last_mem)
    end)
    panel:combo(T("combo.corner"), T.list(CORNER_KEYS), corner_idx, function(idx)
        corner_idx = idx
        persist("Corner", CORNERS[idx] or "TopRight")
        render_hud(last_sys, last_mem)
    end)
    panel:checkbox(T("check.show_ram"), show_ram, function(v)
        show_ram = v
        persist("ShowRam", v)
        render_hud(last_sys, last_mem)
    end)
    panel:checkbox(T("check.show_low"), show_low, function(v)
        show_low = v
        persist("Show1PctLow", v)
        render_hud(last_sys, last_mem)
    end)
    panel:checkbox(T("check.show_ms"), show_ms, function(v)
        show_ms = v
        persist("ShowFrameTime", v)
        render_hud(last_sys, last_mem)
    end)
    panel:slider(T("slider.opacity"), 0.2, 1.0, opacity, function(v)
        opacity = v
        persist("Opacity", v)
        render_hud(last_sys, last_mem)
    end)
end

build_panel()

bsx.on("language_changed", function()
    if panel then
        panel:set_title(T("panel.title"))
        panel:clear()
        build_panel()
    end
    update_all()
end)

local ok_hk, hk_err = pcall(bsx.hotkey, "ctrl+alt+f3", function()
    visible = not visible
    persist("Visible", visible)
    render_hud(last_sys, last_mem)
    toast(visible and T("toast.hud_shown") or T("toast.hud_hidden"), "info")
end)
if not ok_hk then
    bsx.log("Performance HUD hotkey Ctrl+Alt+F3 unavailable: " .. tostring(hk_err))
end

bsx.every(500, update_all)
update_all()
bsx.log("Performance HUD loaded (Safe tier, Ctrl+Alt+F3 toggle)")
