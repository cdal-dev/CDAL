-- Report changes approval without submitting a stat request, even with ServerCommands enabled.
local function log(text) bsx.log("heal_hotkey: " .. text) end
local ok, why = pcall(bsx.on, "key", function(e)
    -- KEY callbacks run from the Lua FRAME queue. Observe Ctrl+F8; do not consume it.
    if e.reset or not e.down or e["repeat"] or e.virtual_key ~= 0x77 or e.modifiers ~= 1 then return end
    if not game.stats.add then
        log("read-only; changes approval required")
        return
    end
    log("changes approved; no request sent")
end)
if not ok then log("KEY unavailable: " .. tostring(why))
else log("Ctrl+F8 approval probe ready; this example does not heal") end
