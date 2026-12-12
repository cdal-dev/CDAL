-- SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0
-- Native-tier preview. This edits cached definitions, as the ASI mods do.
-- Pausing does not restore definitions already edited.
local ffi = require("ffi")
local function log(message) bsx.log("stack_limits: " .. message) end
local names = {
    "ItemInfoManager::sInstance", "pa::ItemInfoManager::vftable", "ItemInfoManager::sEmptyRow",
    "DefinitionTable::Capacity", "DefinitionTable::CachedRows", "DefinitionRow::Key",
    "ItemInfo::MaxStackCount",
}

-- Off unless CDAL has a stored address for these on this game build.
for _, name in ipairs({names[1], names[2], names[3]}) do
    local status = cdal.status(name)
    if status ~= "verified" and status ~= "resolved" then
        return log("off: " .. name .. ": " .. tostring(status))
    end
end

local function address(name)
    local p, why = cdal.address(name)
    assert(p, name .. ": " .. tostring(why))
    return tonumber(ffi.cast("uintptr_t", p))
end
local function value(name)
    local n, why = cdal.value(name)
    assert(n ~= nil, name .. ": " .. tostring(why)) -- zero is a valid offset
    return n
end
-- The scan below indexes a flat array of row pointers. Only the host's built-in
-- readers understand RowEntries, even if manifest checks accepted that layout.
local cache_off, cache_error = cdal.value(names[5])
if cache_off == nil then
    return log("off: requires flat DefinitionTable::CachedRows: " .. tostring(cache_error))
end
local slot, vtable, empty_slot, capacity_off, key_off, max_off
local ok, gate_error = pcall(function()
    slot = address(names[1]); vtable = address(names[2]); empty_slot = address(names[3])
    capacity_off = value(names[4])
    key_off = value(names[6]); max_off = value(names[7])
end)
if not ok then return log("off: " .. tostring(gate_error)) end

local mode = config.string("StackLimits", "Mode", "unlimited")
local factor = config.int("StackLimits", "Factor", 5)
local enabled = config.bool("StackLimits", "Enabled", true)
local chord = config.string("StackLimits", "Hotkey", "ctrl+f1")
if mode ~= "unlimited" and mode ~= "multiply" then return log("off: Mode must be unlimited or multiply") end
if factor < 1 or factor > 1000 then return log("off: Factor must be 1 through 1000") end

-- Lua reloads lose the original values. A process-local marker refuses a
-- second multiplier instance until the game restarts, avoiding double scaling.
if mode == "multiply" then
    local loaded, win = pcall(function()
        ffi.cdef[[
            unsigned long GetEnvironmentVariableA(const char* name, char* buffer, unsigned long size);
            int SetEnvironmentVariableA(const char* name, const char* value);
        ]]
        return ffi.load("kernel32.dll")
    end)
    if not loaded then return log("off: cannot mark this game session: " .. tostring(win)) end
    local marker = "BSX_LUA_STACK_LIMITS_MULTIPLIED"
    if win.GetEnvironmentVariableA(marker, nil, 0) ~= 0 then
        return log("off: multiplier already started in this game; restart before using it again")
    end
    if win.SetEnvironmentVariableA(marker, "1") == 0 then return log("off: cannot mark this game session") end
end

-- Stack Master 1.0.3's three excluded serialized keys, not cache indexes.
local excluded = { [0xf4c3d]=true, [0xf50e9]=true, [0xf50e8]=true }
local records, cursor, writes = {}, 0, 0
local failed, waiting, conflict = false, false, false
local next_log = os.time() + 10
local function ptr(at)
    local n, why = mem.read_ptr(at)
    assert(n ~= nil, tostring(why))
    return n
end
local function number(read, at)
    local n, why = read(at)
    assert(n ~= nil, tostring(why))
    return n
end

local function scan()
    local manager = ptr(slot)
    if manager == 0 then
        if not waiting then log("waiting for item definitions"); waiting = true end
        return
    end
    waiting = false
    assert(ptr(manager) == vtable, "item manager vtable changed")
    local count = number(mem.read_u32, manager + capacity_off)
    assert(count <= 65535, "item definition count exceeds 65535")
    local cache = ptr(manager + cache_off)
    if count == 0 or cache == 0 then return end
    local empty = ptr(empty_slot)

    -- Work in small FRAME slices and keep copied keys/values, never row pointers.
    for _ = 1, 16 do
        if cursor >= count then cursor = 0 end
        local index = cursor
        cursor = cursor + 1
        local row = ptr(cache + index * 8)
        if row ~= 0 and row ~= empty then
            local key = number(mem.read_u32, row + key_off)
            local current_text = number(mem.read_u64, row + max_off)
            local current = tonumber(current_text) -- large values are only compared
            if current and current > 1 and current < 999999 and
               (mode ~= "multiply" or not excluded[key]) then
                local entry = records[index]
                if not entry or entry.key ~= key then
                    entry = {key=key, base=current, last=current}
                    records[index] = entry
                end
                if current ~= entry.base and current ~= entry.last then
                    if not conflict then log("foreign stack value seen; affected rows are skipped"); conflict = true end
                else
                    local target = mode == "unlimited" and 999999 or math.min(entry.base * factor, 999999)
                    if current == entry.base and target > current then
                        -- Recheck immediately before writing. This is not a native lock.
                        assert(ptr(slot) == manager and ptr(manager) == vtable and
                            number(mem.read_u32, manager + capacity_off) == count and
                            ptr(manager + cache_off) == cache and ptr(cache + index * 8) == row and
                            number(mem.read_u32, row + key_off) == key and
                            number(mem.read_u64, row + max_off) == current_text,
                            "item definition changed during inspection")
                        local written, why = mem.write_u64(row + max_off, target)
                        assert(written, "definition write failed: " .. tostring(why))
                        entry.last = target
                        writes = writes + 1
                    end
                end
            end
        end
    end
end

ok, gate_error = pcall(bsx.on, "frame", function()
    if not enabled or failed then return end
    local ran, why = pcall(scan)
    if not ran then failed = true; log("off: " .. tostring(why)); return end
    if os.time() >= next_log then
        log("mode=" .. mode .. " definitions written=" .. writes)
        next_log = os.time() + 10
    end
end)
if not ok then return log("off: FRAME unavailable: " .. tostring(gate_error)) end
ok, gate_error = pcall(bsx.hotkey, chord, function()
    if failed then return log("off after a read/write failure; restart to retry") end
    enabled = not enabled
    log(enabled and "scanning on" or "scanning paused; existing edits remain")
end)
if not ok then log("hotkey unavailable: " .. tostring(gate_error)) end
log("mode=" .. mode .. "; edits apply globally; pausing does not restore them")
