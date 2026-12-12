-- Report availability and timing only. Never log borrowed actor tokens or gameplay values.
local frame, generation, busy, next_run = 0, 0, false, 0
local function log(message) bsx.log("where_am_i: " .. message) end
local function player_read(fn)
    local player, reason = game.player()
    if not player then return nil, reason end
    return fn(player) -- borrowed token is never saved across callbacks or logged
end
local steps = {
    {"position", function() return player_read(game.position) end},
    {"nearest_five", function()
        -- The bound is a candidate limit, not proof that registry order is distance
        -- order. Report only whether the snapshot was available.
        return game.actors(256)
    end},
    {"hp", function()
        -- Row zero is only a lead. Never identify it as HP without its cached name.
        local name, reason = game.stat_name(0)
        if name ~= "Hp" then return nil, reason or "stat row 0 is not confirmed as Hp" end
        return player_read(function(player) return game.stats.read(player, 0) end)
    end},
    {"in_cutscene", game.in_cutscene}
}
local function step(index, token)
    bsx.after(0, function()
        if token ~= generation then return end
        local before = os.clock()
        local ok, value, reason = pcall(steps[index][2])
        local elapsed = (os.clock() - before) * 1000
        local status = not ok and ("error: " .. tostring(value)) or
            value == nil and ("unavailable: " .. tostring(reason)) or
            "available"
        log(string.format("%s elapsed_ms=%.3f frame=%d %s", steps[index][1], elapsed, frame, status))
        if index < #steps then step(index + 1, token) else busy = false end
    end)
end
bsx.on("frame", function(e) frame = e.frame end)
local function cancel()
    generation = generation + 1
    busy = false
end
bsx.on("save_load", cancel)
bsx.on("title_screen", cancel)
bsx.hotkey("ctrl+f9", function()
    if busy or os.clock() < next_run then return end
    next_run = os.clock() + 2 -- four result lines per run, below the log quota
    generation, busy = generation + 1, true
    step(1, generation)
end)
log("ready ctrl+f9; scope diagnostics only, no gameplay values enabled")
