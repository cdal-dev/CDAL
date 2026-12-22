-- SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0
-- Observe normal play only. Do not select by character row or issue orders.
local api = game.companions
local previous, traceStopped, cursor = {}, false, 1
local watched, owner = {}, nil
local supportCursor, sampleSupport = 1, true
local tracks = {}
local function changed(key, message)
    if previous[key] ~= message then
        bsx.log("Companion "..message)
        previous[key] = message
    end
end

-- A client snapshot can miss server-only effects. Keep failed reads,
-- unnamed rows and a successful read with no matching name distinct.
local function timers(role, key, number)
    local records = game.buffs and game.buffs.active and game.buffs.active(key)
    local result = "unavailable"
    if records then
        local names, unnamed, count = {}, {}, 0
        for _, b in ipairs(records) do
            if b.name == "Active_MercenaryTimer" or b.name == "Active_Cooltime_Hyosi"
                or b.name == "Active_PartyWithPlayer" or b.name == "Active_AIType_Faraway" then
                count = count + 1
                if #names < 4 then names[#names+1] = b.name.."@"..tostring(b.uid) end
            elseif b.is_skill and not b.name and #unnamed < 8 then
                unnamed[#unnamed+1] = tostring(b.skill_row or "?")
            end
        end
        table.sort(names)
        table.sort(unnamed)
        result = "matched="..count.." effects=["..table.concat(names, ",").."]"
        if #unnamed > 0 then result = result.." unnamed_rows=["..table.concat(unnamed, ",").."]" end
    end
    changed("timers_"..role..number, "support timers "..role.."="..key.." hire="..number.." "..result)
end

-- Only report relative movement. A missed actor sample or a new identity
-- ends the segment. Never bridge a gap by assuming that a hire stayed put.
local function finite(n)
    return type(n) == "number" and n > -math.huge and n < math.huge
end
local function positioned(a)
    return a and finite(a.x) and finite(a.y) and finite(a.z)
end
local function moved(start, a)
    return math.sqrt((a.x-start[1])^2 + (a.y-start[2])^2 + (a.z-start[3])^2)
end
local function motion(number, player, actor, member)
    local track = tracks[number]
    if not track then
        track = {actor=actor.key, row=actor.character_row, farthest=0}
        tracks[number] = track
    end
    local displacement = "movement=unknown"
    if positioned(player) and positioned(actor) then
        track.player = track.player or {player.x,player.y,player.z}
        track.hire = track.hire or {actor.x,actor.y,actor.z}
        displacement = string.format("player_moved=%.0f hire_moved=%.0f",
            moved(track.player,player), moved(track.hire,actor))
    else
        track.player, track.hire = nil, nil
    end
    track.farthest = math.max(track.farthest, actor.distance)
    changed("motion_"..number, string.format(
        "support movement owner=%d hire=%s actor=%d range=%.0f peak=%.0f %s party=%s order=%s",
        owner,number,actor.key,actor.distance,track.farthest,displacement,
        tostring(member.accompanying),tostring(member.accompany_type)))
end
local function end_segment(number, reason)
    local track = tracks[number]
    if not track then return end
    bsx.log(string.format("Companion support sample-ended owner=%d hire=%s actor=%d peak=%.0f reason=%s",
        owner,number,track.actor,track.farthest,reason))
    tracks[number], previous["motion_"..number] = nil, nil
end

local function probes()
    if traceStopped then return end
    -- Let the native FRAME consumer log both sides in order, even during loading.
    local trace, why = api.trace(true)
    if not trace then
        changed("probe", "trace unavailable ("..tostring(why)..")")
        traceStopped = true
        return
    end
    changed("probe", "watching native requests across loads")
end

bsx.on("world_ready", function()
    tracks = {}
    previous, traceStopped, cursor = {}, false, 1
    watched, owner = {}, nil
    supportCursor, sampleSupport = 1, true
end)
bsx.every(500, function()
    local list, why = api.list()
    local actors = game.actors(128)
    if not list then
        for number in pairs(tracks) do end_segment(number, "roster-unread") end
        if actors then probes() end
        changed("read", "roster unavailable ("..tostring(why)..")")
        return
    end
    if owner ~= list.owner_key then
        tracks = {}
        previous, watched, owner, cursor = {}, {}, list.owner_key, 1
        supportCursor, sampleSupport = 1, true
    end
    previous.read = nil
    probes()
    changed("summary", string.format("owner=%d owned=%d active=%d called=%d", list.owner_key, #list, #list.active, list.called_count))
    -- Follow into Combat registers hires independently of the active party.
    -- Keep watching through unregistration even if the actor leaves camp.
    local registered, supportByActor = {}, {}
    for _, number in ipairs(list.support_hires or {}) do
        watched[number], registered[number] = true, true
    end
    changed("support", "support "..(list.support_hires and ("["..table.concat(list.support_hires, ",").."]") or "unavailable"))
    local called = {}
    for _, key in ipairs(list.called_keys or {}) do
        local matches = {}
        for _, entry in ipairs(list) do
            if entry.character_key == key then
                matches[#matches+1] = entry.mercenary_no
                watched[entry.mercenary_no] = true
            end
        end
        called[#called+1] = "definition="..key.." matching_hires=["..table.concat(matches, ",").."]"
    end
    changed("called", "called "..(list.called_keys and ("["..table.concat(called, ", ").."]") or "unavailable"))
    local active = {}
    for _, m in ipairs(list.active) do
        active[#active+1] = string.format("row=%d hire=%s actor=%d type=%d fixed=%s",
            m.character_row, tostring(m.mercenary_no), m.actor_key, m.accompany_type, tostring(m.fixed))
    end
    changed("active", "active ["..table.concat(active, ", ").."]")
    local rows, nearby, present, keys, byActor = {}, {}, {}, {}, {}
    for _, entry in ipairs(list) do
        rows[entry.character_row] = true
        present[entry.mercenary_no] = true
        local key = entry.actor_key > 0 and entry.actor_key or entry.active_actor_key
        if key and key > 0 then byActor[key] = entry end
        if registered[entry.mercenary_no] and entry.actor_key > 0 then
            supportByActor[entry.actor_key] = entry
        end
    end
    local support, controlled, player = {}, nil, nil
    for _, a in ipairs(actors or {}) do
        if a.controlled then controlled, player = a.key, a end
        if not a.controlled and a.key and a.character_row and (rows[a.character_row]
            or string.lower(a.display_name or a.character_name or "") == "lars") then
            if supportByActor[a.key] then
                support[#support+1] = a
            else
                nearby[#nearby+1] = a
            end
            keys[a.key] = true
        end
    end
    local fresh = actors and controlled == owner and finite(actors.age_ms)
        and actors.age_ms >= 0 and actors.age_ms <= 500
    for number, track in pairs(tracks) do
        local member = supportByActor[track.actor]
        if not registered[number] then
            end_segment(number, list.support_hires and "registration-changed" or "registration-unread")
        elseif not member or member.mercenary_no ~= number or member.character_row ~= track.row then
            end_segment(number, "roster-actor-changed")
        elseif not fresh then
            end_segment(number, "snapshot-unread")
        elseif not keys[track.actor] then
            end_segment(number, actors.truncated and "truncated" or "outside-sample")
        end
    end
    for key in pairs(previous) do
        if type(key) == "number" and not keys[key] then previous[key] = nil end
    end
    for number in pairs(watched) do
        if not present[number] then
            bsx.log("Companion hire="..number.." missing from owned list, state unknown")
            watched[number], previous[number] = nil, nil
        end
    end
    -- Alternate the two groups and verify at most one hire per tick.
    local actor
    if #support > 0 and (sampleSupport or #nearby == 0) then
        if supportCursor > #support then supportCursor = 1 end
        actor = support[supportCursor]
        supportCursor, sampleSupport = supportCursor + 1, false
    else
        if cursor > #nearby then cursor = 1 end
        actor = nearby[cursor]
        cursor, sampleSupport = cursor + 1, true
    end
    if actor then
        -- One scoped lookup. A refused pin must never fall back to another hire.
        local candidate, hire, err = byActor[actor.key]
        local inspect = candidate and api.inspect
        if inspect then
            hire, err = inspect(actor.key, candidate.mercenary_no, owner)
        else
            hire, err = api.get(actor.key)
        end
        local member = supportByActor[actor.key]
        local sampled = false
        local label = (actor.display_name or actor.character_name or "?").." row="..actor.character_row.." actor="..actor.key
        if hire then
            watched[hire.mercenary_no] = true
            if inspect then
                local ai, f = hire.ai or {}, hire.formation or {}
                label = label..string.format(" inspect_owner=%d member=%s order=%s formation_mask=%s target=%s matches_owner=%s activity=%s profile=%s current=%s/%s fallback=%s previous=%s/%s/%s",
                    hire.owner_key, tostring(hire.membership), tostring(hire.accompany_type),
                    tostring(f.occupied_mask or "?"), tostring(f.target_key or "?"), tostring(f.matches_owner),
                    ai.activity or "unknown", tostring(ai.profile_key or "?"), tostring(ai.package_key or "?"),
                    tostring(ai.state_key or "?"), tostring(ai.fallback), ai.previous_activity or "unknown",
                    tostring(ai.previous_package_key or "?"), tostring(ai.previous_state_key or "?"))
            end
            -- The roster, actor snapshot and verified lookup can span a despawn or a switch.
            if member and fresh and hire.owner_key == owner and hire.actor_verified
                and hire.actor_key == actor.key and hire.mercenary_no == member.mercenary_no
                and member.character_row == actor.character_row and hire.character_row == actor.character_row
                and finite(actor.distance) and actor.distance >= 0 then
                label = label..string.format(" support_distance=%.0f", actor.distance)
                sampled = true
                motion(hire.mercenary_no, player, actor, member)
                timers("recruit", actor.key, hire.mercenary_no)
                timers("owner", owner, hire.mercenary_no)
            end
            changed(actor.key, "verified hire "..hire.mercenary_no.." "..label)
        else
            changed(actor.key, label.." unavailable ("..tostring(err)..")")
        end
        if member and not sampled then end_segment(member.mercenary_no, "identity-or-range-unread") end
    end
    for _, e in ipairs(list) do
        if watched[e.mercenary_no] or e.character_key == 642 or e.accompanying or e.operation_flag
            or (actor and actor.character_row == e.character_row) then
            watched[e.mercenary_no] = true
            local node = e.operation_node_row or e.operation_node_state or "unknown"
            changed(e.mercenary_no, string.format("hire=%s row=%d definition=%s actor=%d active=%s type=%s tag=%d occupation=%d operation_flag=%s operation_node=%s",
                e.mercenary_no, e.character_row, tostring(e.character_key), e.actor_key, tostring(e.accompanying),
                tostring(e.accompany_type), e.summon_tag, e.occupation_mask, tostring(e.operation_flag), tostring(node)))
        end
    end
end)
