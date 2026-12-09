local T = bsx.i18n.load()

local panel = bsx.ui.panel(T("ui.title"))
local status_id

local auto_update = true
local poll_seconds = 2.0
local world_ready = false
local logged_panel = false
local last_status_mode = "waiting"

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

local function read_player_line(for_log)
    local actors, why_a = game.actors(32)
    if not actors then
        if for_log then return "Snapshot unavailable: " .. tostring(why_a) end
        return clamp_text(T("status.snapshot_unavail", { why = tostring(why_a) }))
    end
    for i = 1, #actors do
        if actors[i].controlled then
            local st, why_s = game.stats.read(actors[i].actor, 0)
            if st then
                if for_log then
                    return string.format("HP: %d / %d (actors=%d)", st.current, st.max, actors.total or #actors)
                end
                return clamp_text(T("status.hp", {
                    cur = st.current,
                    max = st.max,
                    actors = actors.total or #actors,
                }))
            end
            if for_log then return "HP unavailable: " .. tostring(why_s) end
            return clamp_text(T("status.hp_unavail", { why = tostring(why_s) }))
        end
    end
    if for_log then return "No controlled actor in snapshot" end
    return clamp_text(T("status.no_controlled"))
end

local function current_status_text()
    if last_status_mode == "world_ready" then
        return clamp_text(T("status.world_ready", { line = read_player_line(false) }))
    elseif last_status_mode == "live" then
        return read_player_line(false)
    end
    return clamp_text(T("status.waiting"))
end

local function build_panel()
    panel:clear()
    status_id = panel:text(current_status_text())
    panel:separator()

    panel:button(T("btn.refresh"), function()
        last_status_mode = "live"
        local ui_line = read_player_line(false)
        local log_line = read_player_line(true)
        panel:set_text(status_id, ui_line)
        bsx.bus.emit("api4_panel.refreshed", { text = log_line, dev = bsx.dev_mode })
        bsx.log("api4_panel: " .. log_line)
    end)

    panel:checkbox(T("opt.auto_refresh"), auto_update, function(checked)
        auto_update = checked
        bsx.log("api4_panel: auto_update=" .. tostring(checked))
    end)

    panel:slider(T("opt.poll_seconds"), 1.0, 10.0, poll_seconds, function(value)
        poll_seconds = value
    end)
end

build_panel()

bsx.on("language_changed", function()
    if panel:active() then
        panel:set_title(T("ui.title"))
        build_panel()
    end
end)

bsx.bus.provide("api4_panel.state", function()
    return { active = panel:active(), auto = auto_update, poll = poll_seconds, world_ready = world_ready }
end)

local function on_world_entered()
    if world_ready then return end
    world_ready = true
    last_status_mode = "world_ready"
    panel:set_text(status_id, current_status_text())
end

local function sync_world_ready()
    if world_ready then return end
    local st = game.player_state()
    if (st and st.world_ready) or game.player_position() then
        on_world_entered()
    end
end

bsx.on("world_ready", on_world_entered)
bsx.on("save_load", function()
    world_ready = false
    last_status_mode = "waiting"
end)
pcall(bsx.on, "title_screen", function()
    world_ready = false
    last_status_mode = "waiting"
end)

local last_poll = 0
bsx.on("frame", function()
    if not logged_panel then
        logged_panel = true
        bsx.log("api4_panel: panel ready dev=" .. tostring(bsx.dev_mode))
    end
    sync_world_ready()
    if not auto_update or not world_ready then return end
    local now = os.clock()
    if now - last_poll >= poll_seconds then
        last_poll = now
        last_status_mode = "live"
        panel:set_text(status_id, read_player_line(false))
    end
end)
