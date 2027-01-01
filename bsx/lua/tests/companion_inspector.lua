-- SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0
-- Run the real inspector with independent roster, actor and identity samples.
local tick, ready, queried, logs
local number = "9007199254740993"
local entry = {mercenary_no=number, actor_key=88, character_row=6926, character_key=661,
               accompanying=false, summon_tag=65535, occupation_mask=34}
local list = {entry, owner_key=77, active={}, called_count=0, called_keys={}, support_hires={number}}
local hire = {owner_key=77, mercenary_no=number, actor_key=88, actor_verified=true, character_row=6926}
local player = {key=77, controlled=true}
local actor = {key=88, character_row=6926, display_name="Luke", distance=12.4}
local actors = {player, actor, age_ms=30}
local verified = {[88]=hire}
local reads = {}
local effects = {
    [88]={{is_skill=true,name="Active_MercenaryTimer",uid=99}, {is_skill=true,skill_row=8}},
    [77]={{is_skill=true,name="Active_Cooltime_Hyosi",uid=120}},
}
bsx = {
    on=function(event, f) assert(event=="world_ready") ready=f end,
    every=function(ms, f) assert(ms==500) tick=f end,
    log=function(line) logs[#logs+1]=line end,
}
game = {
    actors=function(n) assert(n==128) return actors end,
    buffs={active=function(key)
        reads[#reads+1]=key
        return effects[key]
    end},
    companions={
        list=function() return list end,
        get=function(key)
            assert(not queried, "second actor lookup in the same tick")
            queried=key
            return verified[key], "unavailable"
        end,
        trace=function(enabled) assert(enabled) return true end,
    },
}
dofile("main.lua")
local function sample(expected)
    queried, logs, reads = nil, {}, {}
    tick()
    local lines = table.concat(logs, "\n")
    local value = lines:match("support_distance=([^%s]+)")
    assert(value == expected, "expected "..tostring(expected)..", got "..lines)
    return lines
end
ready()
local first = sample("12")
assert(first:find("verified hire "..number.." Luke", 1, true))
assert(reads[1]==88 and reads[2]==77 and #reads==2)
assert(first:find("recruit=88 hire="..number) and first:find("Active_MercenaryTimer@99"))
assert(first:find("unnamed_rows=%[8%]") and first:find("Active_Cooltime_Hyosi@120"))
assert(sample()=="")
-- New hosts select owner + full hire number + actor in the same call.
game.companions.inspect=function(key, n, owner)
    assert(not queried and key == 88 and n == number and owner == 77)
    queried=key
    return hire
end
hire.formation = {occupied_mask=4,target_key=77,matches_owner=true}
hire.ai = {profile_key=2709163838,package_key=2058580695,state_key=3475539656,
           activity="dialogue",fallback=false,previous_activity="path_move"}
local line = sample("12")
assert(line:find("target=77 matches_owner=true activity=dialogue", 1, true))
assert(line:find("previous=path_move", 1, true))
assert(sample()=="")
hire.ai = {profile_key=0xa17a7901,package_key=101,state_key=102,fallback=true,
           previous_package_key=201,previous_state_key=202}
line = sample("12")
assert(line:find("activity=unknown profile=2709158145 current=101/102 fallback=true previous=unknown/201/202", 1, true))
assert(sample()=="")
game.companions.inspect=function() queried=88 return nil,"pin refused" end
assert(sample():find("pin refused", 1, true) and #reads==0)
game.companions.inspect=nil
hire.ai, hire.formation = nil, nil
sample("12")
effects[88]={}
assert(sample():find("matched=0"))
effects[88]=nil
assert(sample():find("unavailable"))
assert(sample()=="")
actor.distance=12.7
sample("13")
-- A disappearing actor, stale snapshot or changed identity cannot supply a range.
local function invalid(t, key, value)
    local old=t[key]
    t[key]=value
    sample()
    assert(#reads==0)
    t[key]=old
    sample("13")
end
invalid(actors, "age_ms", 501)
invalid(actors, "age_ms", nil)
invalid(actor, "distance", nil)
invalid(actor, "distance", 0/0)
invalid(actor, "distance", math.huge)
invalid(actor, "distance", -1)
invalid(entry, "actor_key", 0)
invalid(entry, "character_row", 6927)
invalid(hire, "actor_verified", false)
invalid(hire, "actor_key", 89)
invalid(hire, "mercenary_no", "9007199254740992")
invalid(hire, "owner_key", 78)
invalid(player, "key", 78)
invalid(list, "support_hires", nil)
invalid(list, "support_hires", {})
invalid(verified, 88, nil)
-- The same range can mean that both moved. An actor outside the bounded list
-- is not proof of dismissal. A returning hire starts at zero displacement.
ready()
player.x, player.y, player.z = 20, 1, 0
actor.x, actor.y, actor.z = 33, 1, 0
assert(sample("13"):find("player_moved=0 hire_moved=0 party=false"))
player.x, actor.x = 29, 42
assert(sample():find("player_moved=9 hire_moved=9"))
player.x, actor.distance = -18, 60
assert(sample("60"):find("range=60 peak=60 player_moved=38 hire_moved=9"))
actors[2], actors.truncated = nil, true
assert(sample():find("peak=60 reason=truncated"))
assert(sample()=="")
actors[2], actors.truncated = actor, false
actor.distance, player.x = 13, 29
assert(sample("13"):find("range=13 peak=13 player_moved=0 hire_moved=0"))
actors[2]=nil
assert(sample():find("reason=outside%-sample"))
actors[2]=actor
sample("13")
entry.actor_key=0
assert(sample():find("reason=roster%-actor%-changed"))
entry.actor_key=88
effects[88]={{name="Active_PartyWithPlayer",uid=51},{name="Active_AIType_Faraway",uid=52}}
local seen=sample("13")
assert(seen:find("Active_PartyWithPlayer@51") and seen:find("Active_AIType_Faraway@52"))
actor.x=0/0
assert(sample():find("movement=unknown"))
actor.x=42
assert(sample():find("player_moved=0 hire_moved=0"))
-- A second registration and an unrelated actor with the same row share the lookup budget.
local other = {mercenary_no="771", actor_key=89, character_row=6926, character_key=661,
               accompanying=false, summon_tag=65535, occupation_mask=34}
list[2], list.support_hires[2] = other, other.mercenary_no
actors[3]={key=89, character_row=6926, distance=0}
actors[4]={key=90, character_row=6926, distance=123}
verified[89]={owner_key=77, mercenary_no="771", actor_key=89, actor_verified=true, character_row=6926}
ready()
sample("13")
sample()
assert(queried==90)
sample("0")
sample()
assert(queried==90)
actor.distance=17
sample("17")
list.owner_key, player.key, hire.owner_key=78,78,78
sample("17")
print("Companion Inspector distance and timer checks passed")
