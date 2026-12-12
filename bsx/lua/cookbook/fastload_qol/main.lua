-- FastLoad Companion: Custom Loading Music, Instant Hold, Menu Slow-Mo & Quick-Freeze Trim (Changes tier, Lua API 7+)
local T = bsx.i18n.load()

local AUDIO_FILE = "loading.wav"

local cfg = {
    fast_hold = config.bool("Companion", "FastHold", true),
    hold_sec = math.max(0.0, math.min(0.5, config.float("Companion", "HoldSeconds", 0.05))),
    menu_scale_on = config.bool("Companion", "CustomMenuScale", false),
    menu_scale = math.max(0.0, math.min(1.0, config.float("Companion", "MenuTimeScale", 0.25))),
    load_music = config.bool("Audio", "LoadingMusic", false),
    music_vol = math.max(0.0, math.min(1.0, config.float("Audio", "Volume", 0.45))),
    freeze_banner = config.bool("QuickFreeze", "ShowBanner", true),
    trim_on_freeze = config.bool("QuickFreeze", "AutoTrim", true)
}

local function save_cfg()
    config.set("Companion", "FastHold", cfg.fast_hold)
    config.set("Companion", "HoldSeconds", cfg.hold_sec)
    config.set("Companion", "CustomMenuScale", cfg.menu_scale_on)
    config.set("Companion", "MenuTimeScale", cfg.menu_scale)
    config.set("Audio", "LoadingMusic", cfg.load_music)
    config.set("Audio", "Volume", cfg.music_vol)
    config.set("QuickFreeze", "ShowBanner", cfg.freeze_banner)
    config.set("QuickFreeze", "AutoTrim", cfg.trim_on_freeze)
    config.save()
end

local frozen = false
local at_title, retry_reset_at = false, nil
local freeze_toggled = false
local had_banner = false
local loading_voice = nil

local function current_status_text()
    if frozen then
        return T("status.frozen")
    end
    return freeze_toggled and T("status.normal") or T("status.normal_initial")
end

-- Generate a soft mono 16-bit PCM chord chime into data/loading.wav when requested
local function write_sample_chime_wav()
    if not (bsx.fs and bsx.fs.write) then return false, T("err.fs_unavailable") end
    local sr = 22050
    local secs = 1.35 -- keep total RIFF <= 65536 bytes for sandbox table.concat limit
    local n = math.floor(sr * secs)
    local function u32(v)
        return string.char(v % 256, math.floor(v / 256) % 256, math.floor(v / 65536) % 256, math.floor(v / 16777216) % 256)
    end
    local function u16(v)
        return string.char(v % 256, math.floor(v / 256) % 256)
    end
    local data_sz = n * 2
    local parts = {
        "RIFF", u32(36 + data_sz), "WAVE",
        "fmt ", u32(16), u16(1), u16(1), u32(sr), u32(sr * 2), u16(2), u16(16),
        "data", u32(data_sz)
    }
    local f1, f2, f3 = 261.63, 329.63, 392.00 -- C major soft pad
    local pi2 = math.pi * 2.0
    local unpack_fn = unpack or (table and table.unpack)
    local chunk = {}
    local c = 0
    for i = 0, n - 1 do
        local t = i / sr
        local env = math.min(1.0, t / 0.12) * math.max(0.0, 1.0 - (t / secs))
        local sig = (math.sin(pi2 * f1 * t) + 0.7 * math.sin(pi2 * f2 * t) + 0.5 * math.sin(pi2 * f3 * t)) / 2.2
        local s = math.floor(math.max(-1.0, math.min(1.0, sig * env * 0.40)) * 32767)
        if s < 0 then s = s + 65536 end
        chunk[c + 1] = s % 256
        chunk[c + 2] = math.floor(s / 256) % 256
        c = c + 2
        if c >= 512 then
            parts[#parts + 1] = string.char(unpack_fn(chunk, 1, c))
            c = 0
        end
    end
    if c > 0 then
        parts[#parts + 1] = string.char(unpack_fn(chunk, 1, c))
    end
    return pcall(bsx.fs.write, AUDIO_FILE, table.concat(parts))
end

local function apply_gameplay_tweaks()
    if game.gameplay and game.gameplay.set_interact_hold then
        pcall(game.gameplay.set_interact_hold, cfg.fast_hold and cfg.hold_sec or nil)
    end
    if game.gameplay and game.gameplay.set_menu_time_scale then
        pcall(game.gameplay.set_menu_time_scale, cfg.menu_scale_on and cfg.menu_scale or nil)
    end
end

local function stop_music()
    if loading_voice then
        pcall(function() loading_voice:stop() end)
        loading_voice = nil
    end
    if bsx.audio and bsx.audio.stop_all then
        pcall(bsx.audio.stop_all)
    end
end

local ok_p, panel = pcall(bsx.ui.panel, T("panel.title"))
if not ok_p then panel = nil end
if panel and panel.set_theme then
    pcall(panel.set_theme, panel, {
        accent = "#F59E0B",
        header = "#291D0D",
        child_bg = "#141210",
        border = "#785312"
    })
end

local w_status = nil

local function refresh_status_label()
    if panel and w_status then
        panel:set_text(w_status, current_status_text())
    end
end

local function toggle_quick_freeze()
    if not (game.world and game.world.set_game_speed) then
        bsx.ui.toast(T("toast.freeze_requires"), { level = "warn" })
        return
    end
    local ok, res, reason = pcall(game.world.set_game_speed, not frozen and 0.05 or nil)
    if not ok or not res then
        bsx.ui.toast(T("toast.freeze_blocked", { reason = tostring(reason or res) }), { level = "warn" })
        return
    end
    frozen = not frozen
    retry_reset_at = nil
    freeze_toggled = true
    if frozen and cfg.trim_on_freeze and bsx.memory and bsx.memory.trim then
        local ok_t, tr = pcall(bsx.memory.trim)
        if ok_t and tr then
            bsx.ui.toast(T("toast.freeze_on_trim", { mb = string.format("%.0f", tr.before_mb or 0) }), { level = "ok" })
        else
            bsx.ui.toast(T("toast.freeze_on"), { level = "ok" })
        end
    else
        bsx.ui.toast(frozen and T("toast.freeze_on") or T("toast.freeze_off"), { level = "info" })
    end
    refresh_status_label()
end

local function build_panel()
    if not panel then return end
    w_status = panel:text(current_status_text())
    panel:separator()
    panel:section(T("sec.hold_menu"), true)
    panel:checkbox(T("check.fast_hold"), cfg.fast_hold, function(v)
        cfg.fast_hold = v; save_cfg(); apply_gameplay_tweaks()
    end)
    panel:slider(T("slider.hold_sec"), 0.0, 0.5, cfg.hold_sec, function(v)
        cfg.hold_sec = v; save_cfg(); apply_gameplay_tweaks()
    end)
    panel:checkbox(T("check.menu_scale"), cfg.menu_scale_on, function(v)
        cfg.menu_scale_on = v; save_cfg(); apply_gameplay_tweaks()
    end)
    panel:slider(T("slider.menu_scale"), 0.0, 1.0, cfg.menu_scale, function(v)
        cfg.menu_scale = v; save_cfg(); apply_gameplay_tweaks()
    end)
    panel:end_section()

    panel:section(T("sec.freeze_music"), true)
    panel:checkbox(T("check.freeze_banner"), cfg.freeze_banner, function(v) cfg.freeze_banner = v; save_cfg() end)
    panel:same_line()
    panel:checkbox(T("check.trim_on_freeze"), cfg.trim_on_freeze, function(v) cfg.trim_on_freeze = v; save_cfg() end)
    panel:button(T("btn.toggle_freeze"), toggle_quick_freeze)
    panel:separator()
    panel:checkbox(T("check.load_music"), cfg.load_music, function(v)
        cfg.load_music = v; save_cfg()
        if not v then stop_music() end
    end)
    panel:slider(T("slider.music_vol"), 0.0, 1.0, cfg.music_vol, function(v) cfg.music_vol = v; save_cfg() end)
    panel:button(T("btn.create_wav"), function()
        local ok, err = write_sample_chime_wav()
        bsx.ui.toast(ok and T("toast.wav_created") or T("toast.wav_failed", { err = tostring(err) }), { level = ok and "ok" or "warn" })
    end)
    panel:same_line()
    panel:button(T("btn.test_audio"), function()
        if loading_voice then
            stop_music()
        elseif bsx.fs and bsx.fs.exists(AUDIO_FILE) and bsx.audio and bsx.audio.play then
            local v, err = bsx.audio.play(AUDIO_FILE, { volume = cfg.music_vol, loop = false })
            loading_voice = v
            if not v then bsx.ui.toast(T("toast.audio_error", { err = tostring(err) }), { level = "warn" }) end
        else
            bsx.ui.toast(T("toast.audio_missing"), { level = "info" })
        end
    end)
    panel:end_section()
end

build_panel()

bsx.on("language_changed", function()
    if panel then
        panel:set_title(T("panel.title"))
        panel:clear()
        build_panel()
    end
end)

bsx.hotkey("ctrl+shift+p", toggle_quick_freeze)

-- The host can reapply our override on world entry. Keep ownership until
-- the ready-world setter accepts the reset, even after a trip to the title.
local function release_freeze()
    if not frozen then return end
    local ok, reset, why = pcall(game.world.set_game_speed, nil)
    if ok and reset then
        frozen, retry_reset_at = false, nil
        refresh_status_label()
    else
        if not retry_reset_at then
            bsx.ui.toast(T("toast.freeze_blocked", { reason = tostring(why or reset) }), { level = "warn" })
        end
        retry_reset_at = os.clock() + 1
    end
end

bsx.on("world_ready", function()
    at_title = false
    stop_music()
    apply_gameplay_tweaks()
    release_freeze()
end)

bsx.on("load_request", function()
    retry_reset_at = nil
    if cfg.load_music and bsx.fs and bsx.fs.exists(AUDIO_FILE) and bsx.audio and bsx.audio.play then
        stop_music()
        local v = bsx.audio.play(AUDIO_FILE, { volume = cfg.music_vol, loop = true })
        loading_voice = v
    end
end)

bsx.on("title_screen", function()
    stop_music()
    at_title, retry_reset_at = true, nil
end)

local function draw_freeze_banner()
    bsx.draw.clear()
    local si = bsx.system and bsx.system.info and bsx.system.info() or nil
    local vw = (si and si.viewport_w and si.viewport_w > 0) and si.viewport_w or 1920
    local mem = bsx.memory and bsx.memory.info and bsx.memory.info() or nil
    local banner = mem
        and T("banner.paused_ram", { mb = string.format("%.0f", mem.working_set_mb or 0) })
        or T("banner.paused")
    local tw = #banner * 8
    if bsx.draw.measure_text then
        local ok_m, size = pcall(bsx.draw.measure_text, banner, 1.0, "bold")
        if ok_m and size and size.w > 0 then tw = size.w end
    end
    local bw = math.max(340, math.ceil(tw) + 28)
    local bx = math.floor(vw * 0.5 - bw * 0.5)
    bsx.draw.rect(bx, 18, bw, 32, "#11131AE0", true)
    bsx.draw.rect(bx, 18, bw, 32, "#F59E0BFF", false, 1.5)
    bsx.draw.text(bx + 14, 25, banner, "#FDE68AFF", 1.0, "bold", "shadow")
    had_banner = true
end

local banner_tick = 0
bsx.on("frame", function()
    if retry_reset_at and os.clock() >= retry_reset_at then release_freeze() end
    if not (bsx.draw and bsx.draw.clear) then return end
    if frozen and not at_title and cfg.freeze_banner then
        banner_tick = banner_tick + 1
        if not had_banner or banner_tick >= 30 then
            banner_tick = 0
            draw_freeze_banner()
        end
    elseif had_banner then
        banner_tick = 0
        bsx.draw.clear()
        had_banner = false
    end
end)

function on_unload()
    stop_music()
    if game.gameplay and game.gameplay.set_interact_hold then pcall(game.gameplay.set_interact_hold, nil) end
    if game.gameplay and game.gameplay.set_menu_time_scale then pcall(game.gameplay.set_menu_time_scale, nil) end
    if frozen and game.world and game.world.set_game_speed then pcall(game.world.set_game_speed, nil) end
end
