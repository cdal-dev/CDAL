-- SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0
-- Embedded in the host, executed once inside each API 10 script's sandbox. `layouts` is the table in
-- game_layouts.lua, generated from db/layouts.json. `read` is the host's guarded read: (address, offset, kind).
local layouts, read = ...
local id_value, id_address = cdal.value, cdal.address
local error, format, rawequal, select, setmetatable, tostring, type = error, string.format, rawequal, select,
    setmetatable, tostring, type
local concat, gmatch, sub = table.concat, string.gmatch, string.sub
local UNLISTED = "ID not listed in script.json needs_ids"

local methods = {}
local meta = {__index = methods, __metatable = false}
function meta.__tostring(o) return format("%s 0x%x", o.class, o.address) end
function meta.__eq(a, b) return rawequal(a, b) or a.address == b.address end

local function wrap(class, address)
    return setmetatable({class = class, address = address}, meta)
end

-- What an ID holds on this build doesn't change while a script runs. A missing one is asked for again.
local known = {}
local function lookup(name, get)
    local found, why = known[name], nil
    if found == nil then
        found, why = get(name)
        if found == nil then return nil, name .. ": " .. tostring(why) end
        if get == id_address then
            found, why = read(found, 0, "address")
            if not found then return nil, name .. ": " .. why end
        end
        known[name] = found
    end
    return found
end

local function each_id(field, fn)
    fn(field.id, id_value)
    if field.count then fn(field.count, id_value) end
    if field.stride then fn(field.stride, id_value) end
    if field.vtable then fn(field.vtable, id_address) end
end

-- The fields a path names, from the class alone. All IDs the script forgot to list come back in one message.
local paths = {}
local function resolve(class, path)
    if type(path) ~= "string" then error("expected a field name", 3) end
    local key = class .. "." .. path
    if paths[key] then return paths[key] end
    local steps, missing, seen, at = {}, {}, {}, class
    for name in gmatch(path .. ".", "([^.]*)%.") do
        local layout = layouts[at]
        local field = layout and layout.fields[name]
        if not field then return nil, format("%s has no field '%s'", at or "a plain value", sub(name, 1, 64)) end
        local last = steps[#steps]
        if last and (last.count or last.stride) then return nil, last.name .. " is a list: use at() or each()" end
        steps[#steps + 1] = field
        each_id(field, function(id, get)
            if known[id] ~= nil or seen[id] then return end
            seen[id] = true
            local _, why = get(id)
            if why == UNLISTED then missing[#missing + 1] = id end
        end)
        at = field.class
    end
    if #missing > 0 then return nil, "not listed in script.json needs_ids: " .. concat(missing, ", ") end
    paths[key] = steps
    return steps
end

local function checked(field, address)
    if field.vtable then
        local want, why = lookup(field.vtable, id_address)
        if not want then return nil, why end
        local have
        have, why = read(address, 0, "ptr")
        if not have then return nil, field.name .. ": " .. why end
        if have ~= want then return nil, field.name .. " is an object of another class" end
    end
    return wrap(field.class, address)
end

-- One field of the object at `address`: a value, or the object it holds or points to.
local function follow(address, field)
    local offset, why = lookup(field.id, id_value)
    if not offset then return nil, why end
    local value
    value, why = read(address, offset, field.kind)
    if value == nil then return nil, field.name .. ": " .. why end
    if not field.class then return value end
    if value == 0 then return nil, field.name .. " is null" end
    return checked(field, value)
end

local function walk(o, path)
    local steps, why = resolve(o.class, path)
    if not steps then return nil, why end
    local address = o.address
    for i = 1, #steps - 1 do
        o, why = follow(address, steps[i])
        if not o then return nil, why end
        address = o.address
    end
    return address, steps[#steps]
end

function methods:read(path)
    local address, field = walk(self, path)
    if not address then return nil, field end
    if field.count or field.stride then return nil, field.name .. " is a list: use at() or each()" end
    return follow(address, field)
end

-- The start of a list and, for a list of pointers, its length.
local function list(o, path)
    local address, field = walk(o, path)
    if not address then return nil, field end
    if not field.count and not field.stride then return nil, field.name .. " is not a list" end
    local offset, why = lookup(field.id, id_value)
    if not offset then return nil, why end
    local first
    first, why = read(address, offset, "ptr")
    if not first then return nil, field.name .. ": " .. why end
    if not field.count then
        if first == 0 then return nil, field.name .. " is null" end
        return first, field
    end
    offset, why = lookup(field.count, id_value)
    if not offset then return nil, why end
    local count
    count, why = read(address, offset, field.count_kind)
    if not count then return nil, field.name .. ": " .. why end
    return first, field, first == 0 and 0 or count
end

function methods:count(path)
    local first, field, count = list(self, path)
    if not first then return nil, field end
    if not count then return nil, field.name .. " has no known length" end
    return count
end

function methods:at(path, index)
    if type(index) ~= "number" or index < 0 or index % 1 ~= 0 then error("expected an index from 0", 2) end
    local first, field, count = list(self, path)
    if not first then return nil, field end
    if count then
        if index >= count then return nil, format("%s has %d entries", field.name, count) end
        local value, why = read(first, index * 8, "ptr")
        if not value then return nil, field.name .. ": " .. why end
        if value == 0 then return nil, format("%s[%d] is null", field.name, index) end
        return checked(field, value)
    end
    local size, why = lookup(field.stride, id_value)
    if not size then return nil, why end
    local value
    value, why = read(first, index * size, "address")
    if not value then return nil, field.name .. ": " .. why end
    return wrap(field.class, value)
end

-- `for index, entry in o:each("name") do`. Skips null entries. Nothing to go through when the list is missing.
function methods:each(path)
    local first, field, count = list(self, path)
    if first and not count then error(field.name .. " has no known length: use at()", 2) end
    local index = -1
    return function()
        if not first then return nil end
        while index + 1 < count do
            index = index + 1
            local value = read(first, index * 8, "ptr")
            if not value then return nil end
            local entry = value ~= 0 and checked(field, value)
            if entry then return index, entry end
        end
    end
end

-- game.object(class): the game's one object of a class. game.object(class, address): any object. A second result
-- from the call that gave the address is passed on as the reason: game.object("Actor", game.player()).
function game.object(class, ...)
    local layout = layouts[class]
    if not layout then return nil, format("no class named '%s'", sub(tostring(class), 1, 64)) end
    local address, why = ...
    if select("#", ...) == 0 then
        if not layout.instance then return nil, class .. " needs an address" end
        address, why = lookup(layout.instance, id_address)
        if not address then return nil, why end
        address, why = read(address, 0, "ptr")
        if not address then return nil, class .. ": " .. why end
        if address == 0 then return nil, class .. " doesn't exist yet" end
        return wrap(class, address)
    end
    if address == nil then return nil, why or "no address" end
    address, why = read(address, 0, "address")
    if not address then return nil, why end
    if address == 0 then return nil, "no address" end
    return wrap(class, address)
end
