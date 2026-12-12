-- SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0
-- Master Looter's stop-body-looting switch. Native approval is required.
-- It affects every caller of the matching condition, not just one pet.
-- It only searches already-cached InteractionInfo rows.
-- Coalesce messages while the ten-second log window is closed. A terminal
-- error remains queued until the FRAME callback can report it.
local next_message, pending_message = 0, nil
local function log(message)
    local now = os.time()
    if now < next_message then pending_message = message; return end
    pending_message = nil
    bsx.log("pet body loot: " .. message)
    next_message = now + 11 -- os.time has one-second resolution
end
local function flush_log(now)
    if pending_message and now >= next_message then log(pending_message) end
end
local SITE = "ConditionData_HasInteraction::Evaluate"
local ROOT = "InteractionInfoManager::sInstance"
local TYPE = "pa::InteractionInfoManager::vftable"
local CAPACITY = "DefinitionTable::Capacity"
local CACHE = "DefinitionTable::CachedRows"
local NAME = "DefinitionRow::InternalName"
local ffi = require("ffi")
-- cdal.value does not expose an offset's resolution status. Ask CDAL's own
-- build API to reject unmatched builds and scanned-only values, including 0.
local supported, problem = pcall(function()
    ffi.cdef[[
        int cdal_build_matched(void);
        unsigned int cdal_id_by_name(const char *name);
        int cdal_build_supports(unsigned int id, int require_checked);
    ]]
    local lib = ffi.load("cdal.dll")
    if lib.cdal_build_matched() == 0 then error("no exact game build match") end
    for _, name in ipairs({SITE, ROOT, TYPE, CAPACITY, CACHE, NAME}) do
        local id = lib.cdal_id_by_name(name)
        if id == 0 or lib.cdal_build_supports(id, 0) == 0 then
            -- Manifest alternatives are valid for host readers only. This scan
            -- needs a flat pointer array and the name stored directly in each row.
            if name == CACHE or name == NAME then
                error("no stored build value for " .. name .. " (requires flat cached rows with inline names)")
            end
            error("no stored build value for " .. name)
        end
    end
end)
if not supported then return log("off: CDAL build requirements: " .. tostring(problem)) end
local function checked(id, status, why)
    if status ~= "resolved" and status ~= "verified" then
        log("off: " .. id .. ": " .. tostring(why or status))
        return false
    end
    return true
end
local status, status_why = cdal.status(SITE)
if not checked(SITE, status, status_why) then return end
status, status_why = cdal.status(ROOT)
if not checked(ROOT, status, status_why) then return end
status, status_why = cdal.status(TYPE)
if not checked(TYPE, status, status_why) then return end
local capacity_offset, why = cdal.value(CAPACITY)
if capacity_offset == nil then return log("off: " .. CAPACITY .. ": " .. tostring(why)) end
local cache_offset
cache_offset, why = cdal.value(CACHE)
if cache_offset == nil then return log("off: " .. CACHE .. ": " .. tostring(why)) end
local name_offset
name_offset, why = cdal.value(NAME)
if name_offset == nil then return log("off: " .. NAME .. ": " .. tostring(why)) end
if capacity_offset ~= 8 or cache_offset ~= 0x58 or (name_offset ~= 0 and name_offset ~= 8) then
    return log("off: interaction table layout differs from the checked layout")
end
local expect = name_offset == 8 and
    "48 89 5C 24 08 48 89 74 24 18 57 48 81 EC D0 05 00 00" or
    "48 89 5C 24 08 57 48 81 EC C0 06 00 00 48 8B F9"
local slot
slot, why = cdal.address(ROOT)
if not slot then return log("off: " .. ROOT .. ": " .. tostring(why)) end
local type_address
type_address, why = cdal.address(TYPE)
if not type_address then return log("off: " .. TYPE .. ": " .. tostring(why)) end
local type_number = tonumber(ffi.cast("uintptr_t", type_address))
if not type_number or type_number < 1 or type_number > 9007199254740991 then
    return log("off: manager vtable address is not an exact number")
end
local chunk = config.int("PetBodyLoot", "RowsPerFrame", 16)
local chord = config.string("PetBodyLoot", "Hotkey", "ctrl+alt+f8")
if chunk < 1 or chunk > 64 then return log("off: RowsPerFrame must be 1 to 64") end

-- A condition receiver contains a u16 interaction ordinal at +0x18.
-- 0xFFFF is not a row ordinal; the paused rule cannot match it accidentally.
local rule
rule, why = cdal.rule(SITE, {
    expect = expect, enabled = false,
    when = {{"[rcx+0x18].u16", "==", 0xffff}},
    ret = {"eax", 1},
})
if not rule then return log("off: " .. SITE .. ": " .. tostring(why)) end
local live, requested, active = true, false, false
local cursor, snapshot, selected = 0, nil, nil
local function fail(reason)
    if not live then return end
    live, requested, active = false, false, false
    local removed, problem = rule:remove()
    local message = "off: " .. tostring(reason)
    if not removed then message = message .. "; could not remove the rule: " .. tostring(problem) end
    log(message)
end
local function pause()
    if not active then return true end
    local ok, problem = rule:enable(false)
    if not ok then fail("cannot pause the rule: " .. tostring(problem)); return false end
    active = false
    return true
end

-- No game function is called: read only the manager and cached rows. Nil is
-- a read error; zero means the game has not supplied that pointer yet.
local function table_state()
    local manager, err = mem.read_ptr(slot)
    if manager == nil then return nil, "manager pointer: " .. tostring(err) end
    if manager == 0 then return false end
    local vt
    vt, err = mem.read_ptr(manager)
    if vt == nil then return nil, "manager vtable: " .. tostring(err) end
    if vt ~= type_number then return false end
    local count
    count, err = mem.read_u32(manager + capacity_offset)
    if count == nil then return nil, "manager capacity: " .. tostring(err) end
    if count > 65535 then return nil, "manager capacity exceeds 65535" end
    local rows
    rows, err = mem.read_ptr(manager + cache_offset)
    if rows == nil then return nil, "row cache: " .. tostring(err) end
    if rows == 0 or count == 0 then return false end
    return {manager = manager, count = count, rows = rows}
end
local function same_table(a, b)
    return a and b and a.manager == b.manager and a.count == b.count and a.rows == b.rows
end
local target = "Dead_Loot_Pet"
local function row_name_is_target(rows, ordinal)
    local row, err = mem.read_ptr(rows + ordinal * 8)
    if row == nil then return nil, "row pointer: " .. tostring(err) end
    if row == 0 then return false end -- an unloaded cache entry is not a row
    local holder
    holder, err = mem.read_ptr(row + name_offset)
    if holder == nil then return nil, "row name holder: " .. tostring(err) end
    if holder == 0 then return false end
    local text
    text, err = mem.read_ptr(holder)
    if text == nil then return nil, "row name: " .. tostring(err) end
    if text == 0 then return false end
    -- Compare the complete name, including its terminating NUL, not a prefix.
    for i = 1, #target + 1 do
        local byte
        byte, err = mem.read_u8(text + i - 1)
        if byte == nil then return nil, "row name byte: " .. tostring(err) end
        if byte ~= (i <= #target and string.byte(target, i) or 0) then return false end
    end
    return row
end
local function toggle()
    if not live then return end
    requested = not requested
    if not requested then
        if not pause() then return end
        cursor, snapshot, selected = 0, nil, nil
        return log("off")
    end
    log("waiting for the cached Dead_Loot_Pet row")
end
local ok
ok, why = pcall(bsx.hotkey, chord, toggle)
if not ok then fail("hotkey unavailable: " .. tostring(why)); return end
local next_log = os.time() + 10
ok, why = pcall(bsx.on, "frame", function()
    local now = os.time()
    flush_log(now)
    if not live then return end
    if now >= next_log then
        next_log = now + 10
        local hits, err = rule:hits()
        if hits == nil then return fail("hit count unavailable: " .. tostring(err)) end
        if active then log("rule hits: " .. hits) end
    end
    if not requested then return end
    local state, err = table_state()
    if state == nil then return fail(err) end
    if not state then
        if active then
            if not pause() then return end
            log("waiting: interaction table is unavailable")
        end
        cursor, snapshot, selected = 0, nil, nil
        return
    end
    if active then
        if same_table(state, snapshot) then
            local row
            row, err = row_name_is_target(state.rows, selected.ordinal)
            if row == nil then return fail(err) end
            if row == selected.row then return end
        end
        if not pause() then return end
        log("waiting: interaction table or named row changed")
        cursor, snapshot, selected = 0, nil, nil
    end
    if not same_table(state, snapshot) then cursor, snapshot = 0, state end
    local stop = math.min(state.count, cursor + chunk)
    while cursor < stop do
        local ordinal = cursor
        cursor = cursor + 1
        if ordinal < 65535 then
            local row
            row, err = row_name_is_target(state.rows, ordinal)
            if row == nil then return fail(err) end
            if row then
                -- Recheck root, row and complete name before publishing an ordinal.
                local again
                again, err = table_state()
                if again == nil then return fail(err) end
                if same_table(state, again) then
                    local confirmed
                    confirmed, err = row_name_is_target(again.rows, ordinal)
                    if confirmed == nil then return fail(err) end
                    if confirmed == row then
                        local changed
                        changed, err = rule:when(1, ordinal)
                        if not changed then return fail("cannot set the condition: " .. tostring(err)) end
                        changed, err = rule:enable(true)
                        if not changed then return fail("cannot enable the rule: " .. tostring(err)) end
                        active, snapshot, selected = true, again, {ordinal = ordinal, row = row}
                        log("on: the named body condition returns 1 globally")
                        return
                    end
                end
                cursor, snapshot = 0, nil
                return
            end
        end
    end
    if cursor >= state.count then cursor = 0 end -- an unloaded row may appear later
end)
if not ok then fail("FRAME unavailable: " .. tostring(why)); return end
log("off; " .. chord .. " enables the body-loot switch")
