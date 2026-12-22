-- SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0
-- game.object over made-up memory: cells[address] holds one value of any type.
local root = assert(arg[1])
local layouts = assert(loadfile(root .. "/game_layouts.lua"))()
local cells, ids, unlisted, asked = {}, {}, {}, 0
local function lookup(name)
    asked = asked + 1
    if unlisted[name] then return nil, "ID not listed in script.json needs_ids" end
    if ids[name] == nil then return nil, "unresolved" end
    return ids[name]
end
cdal = {value = lookup, address = lookup}
game = {}
local function read(address, offset, kind)
    if type(address) ~= "number" then return nil, "address must be an exact nonnegative integer" end
    if kind == "part" or kind == "address" then return address + offset end
    local v = cells[address + offset]
    if v == nil then return nil, "unreadable address" end
    return v
end
assert(loadfile(root .. "/game_objects.lua"))(layouts, read)

local function fails(want, value, why)
    assert(value == nil and type(why) == "string" and why:find(want, 1, true), tostring(why))
end

-- Every class loads, and every field has what the reader needs.
local kinds = {u8 = 1, i8 = 1, u16 = 1, i16 = 1, u32 = 1, i32 = 1, u64 = 1, i64 = 1, f32 = 1, vec3 = 1, ptr = 1, part = 1}
for class, layout in pairs(layouts) do
    for name, field in pairs(layout.fields) do
        assert(field.name == name and field.id and kinds[field.kind], class .. "." .. name)
        assert((field.kind == "ptr" or field.kind == "part") == (field.class ~= nil), class .. "." .. name)
        assert(field.class == nil or field.class == "Object" or layouts[field.class], class .. "." .. name)
    end
end

ids["WorldSystem::sInstance"], ids["WorldSystem::ActorManager"] = 100, 8
ids["ClientActorManager::ControlledActor"], ids["Actor::Key"], ids["Actor::Components"] = 16, 1, 2
ids["ActorComponents::Status"], ids["pa::ClientStatusActorComponent::vftable"] = 3, 7777
ids["CommonStatusActorComponent::StatContainer"], ids["CommonStatusActorComponent::DeadFlag"] = 4, 5
ids["StatusComponent::StatEntries"], ids["StatEntry::Stride"], ids["StatEntry::Current"] = 6, 50, 9

fails("WorldSystem: unreadable address", game.object("WorldSystem"))
cells[100] = 0
fails("WorldSystem doesn't exist yet", game.object("WorldSystem"))
cells[100] = 1000
local world = assert(game.object("WorldSystem"))
assert(world.address == 1000 and world.class == "WorldSystem" and tostring(world) == "WorldSystem 0x3e8")
cells[1008] = 0
fails("actor_manager is null", world:read("actor_manager.controlled_actor.key"))
cells[1008], cells[2016], cells[3001], cells[3002] = 2000, 3000, 42, 4000
assert(world:read("actor_manager.controlled_actor.key") == 42)
local actor = assert(world:read("actor_manager.controlled_actor"))
assert(actor.class == "Actor" and actor == game.object("Actor", 3000) and actor ~= world)

-- A component of another class is refused, and a flag of 0 is a value.
cells[4003], cells[5000] = 5000, 1
fails("status is an object of another class", actor:read("components.status.dead_flag"))
cells[5000], cells[5005], cells[5004] = 7777, 0, 6000
assert(actor:read("components.status.dead_flag") == 0)

-- Records one after the other: any index, no length.
local stats = assert(actor:read("components.status.stat_container"))
cells[6006], cells[7000 + 2 * 50 + 9] = 7000, -5
assert(stats:at("stat_entry", 2):read("current") == -5)
fails("no known length", stats:count("stat_entry"))
fails("use at()", stats:read("stat_entry"))
assert(not pcall(stats.each, stats, "stat_entry"))
assert(not pcall(stats.at, stats, "stat_entry", -1) and not pcall(stats.at, stats, "stat_entry", 0.5))

-- An array of pointers.
ids["InventoryHolder::Buckets"], ids["InventoryHolder::BucketCount"], ids["InventoryBucket::Tag"] = 1, 2, 3
cells[8001], cells[8002] = 8100, 3
cells[8100], cells[8108], cells[8116], cells[8203], cells[8303] = 8200, 0, 8300, 10, 12
local bag = game.object("InventoryHolder", 8000)
assert(bag:count("buckets") == 3 and bag:at("buckets", 2):read("tag") == 12)
fails("buckets[1] is null", bag:at("buckets", 1))
fails("buckets has 3 entries", bag:at("buckets", 3))
local seen = {}
for i, b in bag:each("buckets") do seen[#seen + 1] = i .. "=" .. b:read("tag") end
assert(table.concat(seen, " ") == "0=10 2=12")
cells[8001] = 0
assert(bag:count("buckets") == 0)
for _ in bag:each("buckets") do error("an empty list has no entries") end
cells[8001] = nil
fails("buckets: unreadable address", bag:count("buckets"))
for _ in bag:each("buckets") do error("a missing list has no entries") end

-- An object inside another, and the fields of a base class.
ids["CommonTransformSyncActorComponent::TransformSnapshot"], ids["ClientTransformSyncActorComponent::Owner"] = 24, 8
local sync = game.object("ClientTransformSyncActorComponent", 9000)
assert(sync:read("transform_snapshot").address == 9024)
cells[9008] = 3000
assert(sync:read("owner") == actor)

-- Reasons a script author can act on.
unlisted["Actor::ControlToken"], unlisted["ClientActorManager::ActorRegistry"] = true, true
unlisted["ClientActorRegistry::Actors"], unlisted["ClientActorRegistry::ActorCount"] = true, true
fails("needs_ids: ClientActorManager::ActorRegistry, ClientActorRegistry::Actors, ClientActorRegistry::ActorCount",
    game.object("ClientActorManager", 2000):count("registry.actors"))
fails("needs_ids: Actor::ControlToken", actor:read("control_token"))
unlisted["Actor::ControlToken"] = nil
fails("Actor::ControlToken: unresolved", actor:read("control_token"))
ids["Actor::ControlToken"], cells[3000 + 11] = 11, "18446744073709551615"
assert(actor:read("control_token") == "18446744073709551615")  -- a missing ID is asked for again
fails("Actor has no field 'kye'", actor:read("kye"))
fails("a plain value has no field 'x'", actor:read("key.x"))
fails("Actor has no field ''", actor:read(""))
assert(not pcall(actor.read, actor))
fails("no class named 'Nope'", game.object("Nope"))
fails("no class named 'nil'", game.object(nil))
fails("Actor needs an address", game.object("Actor"))
fails("no world yet", game.object("Actor", nil, "no world yet"))
fails("no address", game.object("Actor", 0))
fails("exact nonnegative integer", game.object("Actor", "3000"))

-- Known offsets are not looked up again.
local before = asked
for _ = 1, 100 do actor:read("components.status.dead_flag") end
assert(asked == before)
print("game object tests passed")
