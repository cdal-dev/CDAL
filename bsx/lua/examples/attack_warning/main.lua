-- SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0
-- A red light over a nearby enemy while its attack plays. Without Changes approval it only writes to the log.
local RADIUS = 12

local lights = {} -- by enemy key
local spawn = game.lights.spawn
if not spawn then bsx.log("Approve Changes to see the red lights. The log lines work without.") end

local function off(key)
    if lights[key] then lights[key]:stop(0.2); lights[key] = nil end
end

local function on(attack)
    off(attack.actor_key)
    -- The duration is a safety limit: the light goes out with the attack.
    local light, why = spawn{x=attack.x, y=attack.y+2.2, z=attack.z, r=255, g=40, b=20,
                             intensity=20, range=5, duration=4, fade_in=0.05, fade_out=0.3}
    if light then lights[attack.actor_key] = light
    else bsx.log("No light: "..tostring(why)) end
end

assert(game.combat.watch_attacks(function(phase, attack)
    if phase == "enter" or phase == "restart" then
        bsx.log(string.format("Enemy %d attacks from %.1f m", attack.actor_key, attack.distance))
        if spawn then on(attack) end
    elseif phase == "recovery" or phase == "exit" then -- the dangerous part is over
        off(attack.actor_key)
    end
end, {radius=RADIUS, use_aggro=true})) -- use_aggro: also neutral characters that are after the player

-- Who is close, and who of them is after the player. Logged when a count changes.
local before
bsx.every(1000, function()
    local near = game.targeting.around{radius=RADIUS, use_aggro=true}
    if not near then return end
    local after = 0
    for _, enemy in ipairs(near) do
        if game.actors.has_aggro(enemy.key, near.source_key) then after = after+1 end
    end
    local now = string.format("Enemies within %d m: %d (%d after the player)", RADIUS, #near, after)
    if now ~= before then before = now; bsx.log(now) end
end)
