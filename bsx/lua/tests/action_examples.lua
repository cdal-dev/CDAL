-- SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0
-- LuaJIT action_examples.lua <bsx/lua>. Exercise the shipped callbacks offline.
local root = assert(arg[1])
local function noop() end
local function default(_, _, value) return value end
local function item(slot, count, id)
    return { row = 42, bucket = 3, index = slot, count = tostring(count), instance_id = id }
end
local id = "9007199254740992"
local next_id = "9007199254740993" -- indistinguishable as Lua numbers
local function bag(...)
    return { actor_key = 55, generation = "12", ... }
end

local function example(folder)
    local dir = root .. "/" .. folder .. "/"
    local f = { events = {}, controls = {}, logs = {}, timers = {}, writes = {}, values = {},
                hp = 57000, reads = 0, inv = bag(item(7, 2, id), item(8, 43, next_id)) }
    local function record(...)
        f.writes[#f.writes + 1] = { ... }
        return true
    end
    local panel = setmetatable({
        set_value = function(_, label, value) f.values[label] = value end,
        set_text = function(_, label, text) f.values[label] = text end,
        listbox = function(_, label, items, opts, callback)
            local selected = opts.selected or 0
            assert(selected >= 0 and selected <= #items, "listbox selected index out of range")
            f.controls[label] = callback
            return label
        end,
    }, { __index = function()
        return function(_, label, ...)
            local args = { ... }
            if type(args[#args]) == "function" then f.controls[label] = args[#args] end
            return label
        end
    end })
    local game = {
        inventory = {
            list = function() f.reads = f.reads + 1; return f.inv, "unavailable" end,
            remove = record, add = record,
        },
        equipment = { equip = record }, request = { use_item = record },
        player = function() return 100 end,
        player_state = function() return { world_ready = true } end,
        item_name = function() return "bread" end, item_info = noop, item_display_name = noop,
        stat_name = function() return "Breath" end,
        stats = setmetatable({
            read = function() return { current = f.hp, max = 100000 } end, add = record,
        }, { __call = function() return 1000 end }),
    }
    f.game = game
    local translate = setmetatable({ list = function(keys) return keys end }, {
        __call = function(_, key) return key end,
    })
    local env = setmetatable({
        game = game,
        bsx = {
            i18n = { load = function() return translate end },
            log = function(msg) f.logs[#f.logs + 1] = msg end,
            on = function(name, callback) f.events[name] = callback end,
            after = function(delay, callback) f.timers[delay] = callback end,
            every = function(delay, callback) f.events[delay] = callback end,
            ui = { panel = function() return panel end, toast = noop },
            bus = { provide = noop, emit = noop }, save = { get = noop }, draw = { clear = noop },
        },
        config = { int = default, bool = default, string = default, float = default,
            set = function(section, _, value) if section == "FoodHeals" then f.learned = value end end },
        cdal = { value = function() return 8 end },
        mem = { read_ptr = function() return 1800 end, read_u8 = function() return 0 end,
                read_u64 = function() return tostring(f.hp) end },
        require = function(name) return assert(loadfile(dir .. name:gsub("%.", "/") .. ".lua"))() end,
    }, { __index = _G })
    setfenv(assert(loadfile(dir .. "main.lua")), env)()
    return f
end

for _, approved in ipairs({true, false}) do
    local f = example("examples/heal_hotkey")
    if not approved then f.game.stats.add = nil end
    f.events.key { down = true, virtual_key = 0x77, modifiers = 1 }
    assert(#f.writes == 0 and f.logs[#f.logs]:find(approved and "no request sent" or "approval required"))
end

do
    local f = example("examples/heal_on_load")
    f.events.world_ready { generation = "1", follows_save = false }
    assert(#f.writes == 0)
    for _ = 1, 2 do f.events.world_ready { generation = "2", follows_save = true } end
    assert(#f.writes == 1 and f.writes[1][1] == 0 and f.writes[1][2] == 5000)
    assert(f.logs[#f.logs]:find("unconfirmed"))
end

for _, name in ipairs({"gameplay_tweaks", "player_toolkit"}) do
    local f = example("examples/" .. name)
    local c = f.controls
    local function choose()
        f.inv = bag(item(7, 2, id), item(8, 43, next_id))
        assert(c["btn.load_bag"] or c["btn.my_bag"])()
        assert(c["list.bag_items"] or c["list.item_catalog"])(1)
    end
    for _, action in ipairs({"btn.remove_stack", "btn.remove_1", "btn.equip_selected"}) do
        if c[action] then
            for _, change in ipairs({"gone", "replaced", "actor", "generation", "row", "missing_id", "failed"}) do
                choose()
                if change == "gone" then f.inv = bag(item(8, 43, next_id))
                elseif change == "replaced" then f.inv[1].instance_id = next_id
                elseif change == "row" then f.inv[1].row = 400
                elseif change == "missing_id" then f.inv[1].instance_id = nil
                elseif change == "actor" then f.inv.actor_key = 56
                elseif change == "generation" then f.inv.generation = "13"
                else f.inv = nil end
                c[action]()
                assert(#f.writes == 0, name .. " " .. action .. " " .. change)
            end
        end
    end
    choose()
    f.inv[1].count = "3"
    local before = f.reads
    c["btn.remove_stack"]()
    assert(f.reads == before + 1 and #f.writes == 1)
    assert(f.writes[1][1] == 3 and f.writes[1][2] == 7 and f.writes[1][3] == 3)
    f.game.stats.add, f.game.inventory.add = nil, nil
    if name == "player_toolkit" then
        c["input.item_row"]("65535")
        c["btn.remove_stack"]()
        f.game.inventory.add = function() error("grant on invalid input") end
        c["btn.grant_item"]()
        f.game.inventory.add = nil
        c["input.item_row"]("42")
        c["btn.remove_1"]() -- ambiguous
        c["btn.grant_item"]()
        c["btn.add_1000"]()
        assert(#f.writes == 1)
    else
        c["opt.keep_breath"](true)
        assert(f.values["opt.keep_breath"] == false)
    end
end

do
    local f = example("examples/player_toolkit")
    f.game.items = { search = function() return {}, nil end }
    for _, action in ipairs({ "btn.catalog", "btn.refresh_catalog", "input.item_row" }) do
        f.controls["btn.my_bag"]()
        f.controls["list.item_catalog"](2)
        f.controls[action]("42")
        f.controls["btn.remove_stack"]()
        assert(#f.writes == 0, "hidden bag selection survived " .. action)
    end
    f.inv = bag(item(7, 2, id))
    f.controls["btn.remove_1"]()
    assert(#f.writes == 1 and f.writes[1][2] == 7, "an unambiguous row is still usable")
end

do
    local f = example("examples/player_toolkit")
    f.controls["btn.my_bag"]()
    f.controls["list.item_catalog"](2)
    f.events.save_load()
    f.events.language_changed() -- an empty list cannot start with selected = 1
    f.controls["btn.remove_stack"]()
    assert(#f.writes == 0)
    f.controls["btn.my_bag"]()
    f.controls["list.item_catalog"](2)
    f.inv = bag()
    f.controls["btn.my_bag"]()
    f.events.language_changed()
    f.inv = bag(item(8, 43, next_id))
    f.controls["btn.remove_stack"]()
    assert(#f.writes == 0, "an empty bag must clear the prior selection")
end

do
    local f = example("cookbook/auto_potion_lifesaver")
    f.events.world_ready()
    local eat, original = f.controls["btn.eat_now"], f.game.inventory.list
    for _, change in ipairs({"failed", "gone", "generation"}) do
        local first = true
        f.game.inventory.list = function()
            if first then first = false; return f.inv end
            if change == "gone" then return bag() end
            if change == "generation" then
                local replacement = bag(item(7, 2, id))
                replacement.generation = "13"
                return replacement
            end
        end
        eat()
        assert(#f.writes == 0)
    end
    f.game.inventory.list = original
    eat()
    assert(#f.writes == 1 and f.values["status.waiting_world"] == "status.requested")
    f.hp = f.hp + 5000
    f.timers[1500]()
    assert(f.learned == nil) -- unrelated regeneration
    eat()
    f.hp, f.inv[1].count = f.hp + 6000, "1"
    f.timers[1500]()
    assert(f.learned == 6)
    eat()
    f.events.save_load()
    f.hp = f.hp + 9000
    f.timers[1500]()
    assert(f.learned == 6)
end
do -- A full bag must not cost a text search for every item and every food term.
    local f = example("cookbook/auto_potion_lifesaver")
    f.game.item_display_name = function(row) return "Leather Boots of the North " .. row end
    f.game.item_name = function(row) return "Item_Boots_Leather_" .. row end
    f.inv = bag()
    for i = 1, 512 do f.inv[i] = item(i, 1, tostring(i)); f.inv[i].row = i end
    local searches, original = 0, {}
    for _, name in ipairs({"find", "match", "gmatch", "gsub"}) do
        original[name] = string[name]
        string[name] = function(...) searches = searches + 1; return original[name](...) end
    end
    local ok, err = pcall(f.events.world_ready)
    for name, call in pairs(original) do string[name] = call end
    assert(ok, err)
    assert(searches <= 512 * 8, "auto_potion_lifesaver: " .. searches .. " text searches for 512 items")
end
print("action example checks passed")
