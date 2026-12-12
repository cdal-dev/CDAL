-- VFX Socket Layers Cookbook (Lua API 7+, Changes tier)
-- Demonstrates R1 multi-layer native `.effect` socket attachments:
--   - Enumerates `game.vfx.sockets(actor)`
--   - Attaches 3 simultaneous `.effect` layers with `offset`, Euler `rot`, quaternion `quat`, and non-uniform `scale`
--   - Continuously updates transforms via `:set_transform(...)` and verifies `game.vfx.active() >= 3`
-- 100% native .effect visuals (no 2D overlay drawing).

local T = bsx.i18n.load()

local state = {
    world_ready = false,
    is_mock = false,
    started = false,
    done = false,
    frames = 0,
    layers = {},
    status_key = "status.waiting_world",
    status_vars = nil,
}

local panel, status_lbl

local function format_status()
    return T("status.line", { status = T(state.status_key, state.status_vars) })
end

local function set_status(key, vars)
    state.status_key = key
    state.status_vars = vars
    if panel and status_lbl then
        panel:set_text(status_lbl, format_status())
    end
end

local function detect_mock_world()
    if game.actors then
        local ok, _, err = pcall(game.actors, 1)
        local msg = (not ok and _) or err
        if type(msg) == "string" and msg:lower():find("mock world", 1, true) then
            return true
        end
    end
    return false
end

local function pick_effect(query, fallback)
    if game.vfx and game.vfx.catalog then
        local ok, res = pcall(game.vfx.catalog, query, 20)
        if ok and type(res) == "table" then
            for i = 1, #res do
                local p = res[i].path
                if type(p) == "string" and not p:lower():find("pure_gpu", 1, true) then
                    return p
                end
            end
        end
    end
    return fallback
end

local function pick_distinct_sockets(socks)
    local chosen, used = {}, {}
    local prefs_list = {
        { "hand_r", "weapon_r", "r_hand" },
        { "hand_l", "weapon_l", "l_hand" },
        { "spine", "head", "chest" },
    }
    for _, prefs in ipairs(prefs_list) do
        local pick = nil
        for _, p in ipairs(prefs) do
            for i = 1, #socks do
                if not used[socks[i]] and socks[i]:lower():find(p, 1, true) then
                    pick = socks[i]
                    break
                end
            end
            if pick then break end
        end
        if not pick then
            for i = 1, #socks do
                if not used[socks[i]] then pick = socks[i]; break end
            end
        end
        pick = pick or socks[1] or "Bip01_R_Hand"
        used[pick] = true
        chosen[#chosen + 1] = pick
    end
    return chosen
end

local function resolve_player_actor()
    if game.player then
        local ok, pa = pcall(game.player)
        if ok and type(pa) == "number" and pa > 0 then return pa end
    end
    if game.actors then
        local ok, list, err = pcall(game.actors, 64)
        if ok and type(list) == "table" then
            for i = 1, #list do
                if list[i].controlled and list[i].actor then return list[i].actor end
            end
        elseif type(err) == "string" and err:lower():find("mock world", 1, true) then
            return 0x1001
        end
    end
    return 0
end

local function stop_layers()
    for i = 1, #state.layers do
        if state.layers[i].stop then pcall(function() state.layers[i]:stop(0.05) end) end
    end
    state.layers = {}
    state.done = true
end

local function spawn_layers()
    if not (game.vfx and game.vfx.spawn) then
        state.started, state.done = true, true
        set_status("status.read_only")
        return false
    end
    state.is_mock = detect_mock_world()
    local p_actor = resolve_player_actor()
    if p_actor == 0 then
        set_status("status.waiting_player")
        return false
    end
    local ok_s, socks = pcall(game.vfx.sockets, p_actor)
    if state.is_mock then
        assert(ok_s and type(socks) == "table" and #socks >= 1, "no sockets enumerated")
    elseif not ok_s or type(socks) ~= "table" or #socks == 0 then
        socks = { "Bip01_R_Hand", "Bip01_L_Hand", "Bip01_Spine1" }
    end

    local chosen = pick_distinct_sockets(socks)
    local fx1 = pick_effect("fire_blade", "effect/weapon/fire_blade_aura.level.effect")
    local fx2 = pick_effect("holy_shield", "effect/magic/holy_shield_aura.level.effect")
    local fx3 = pick_effect("shadow_vortex", "effect/magic/shadow_vortex.level.effect")

    stop_layers()
    state.frames = 0
    state.done = false

    local specs = {
        {
            path = fx1,
            attach_actor = p_actor,
            socket = chosen[1],
            offset = { x = 0.05, y = 0.10, z = 0.00 },
            rot = { rx = 0.0, ry = 45.0, rz = 0.0 },
            scale = { x = 0.85, y = 1.15, z = 0.85 },
            duration = 6.0,
        },
        {
            path = fx2,
            attach_actor = p_actor,
            socket = chosen[2],
            offset = { -0.05, 0.10, 0.00 },
            quat = { qx = 0.0, qy = 0.38268, qz = 0.0, qw = 0.92388 },
            scale = { 0.90, 0.90, 1.10 },
            duration = 6.0,
        },
        {
            path = fx3,
            attach_actor = p_actor,
            socket = chosen[3],
            offset = { x = 0.0, y = 0.25, z = -0.10 },
            rot = { 15.0, 0.0, 15.0 },
            scale = 1.20,
            duration = 6.0,
        },
    }

    for i = 1, 3 do
        local ok_sp, h, err = pcall(game.vfx.spawn, specs[i])
        if not ok_sp or not h then
            stop_layers()
            state.started, state.done = true, true
            set_status("status.spawn_failed", { err = tostring(err or h) })
            bsx.log("VFX_SOCKET_LAYERS_WARN layer " .. i .. ": " .. tostring(err or h))
            return false
        end
        state.layers[#state.layers + 1] = h
    end

    state.started = true
    set_status("status.attached", { count = #state.layers, s1 = chosen[1], s2 = chosen[2], s3 = chosen[3] })
    return #state.layers > 0
end

local function build_panel()
    if not panel then return end
    panel:set_title(T("panel.title"))
    panel:clear()
    status_lbl = panel:text(format_status())
    panel:button(T("btn.attach"), function() spawn_layers() end)
    panel:same_line()
    panel:button(T("btn.clear"), function() stop_layers() end)
end

if bsx.ui and bsx.ui.panel then
    panel = bsx.ui.panel(T("panel.title"))
    if panel then build_panel() end
end

bsx.on("language_changed", function()
    build_panel()
end)

bsx.on("world_ready", function()
    state.world_ready = true
end)

bsx.on("frame", function()
    if state.world_ready and not state.started then
        spawn_layers()
        return
    end
    if not state.started then return end
    state.frames = state.frames + 1

    local angle = state.frames * 4.0
    if state.layers[1] and state.layers[1]:alive() then
        local ok_t, res_t = pcall(function()
            return state.layers[1]:set_transform({
                offset = { x = 0.05, y = 0.10 + 0.03 * math.sin(state.frames * 0.2), z = 0.0 },
                rot = { rx = 0.0, ry = angle, rz = 0.0 },
                scale = { x = 0.9, y = 1.1, z = 0.9 },
            })
        end)
        if state.is_mock then
            assert(ok_t and res_t == true, "set_transform failed")
        end
    end

    if not state.done and state.frames >= 5 then
        local ok_a, act = pcall(game.vfx.active)
        local active_count = (ok_a and type(act) == "table") and #act or #state.layers
        if state.is_mock then
            assert(ok_a and type(act) == "table" and #act >= 3, "expected >= 3 active socket layers")
            for i = 1, 3 do
                local inf = assert(state.layers[i]:info())
                assert(inf.attached == true, "expected attached=true on layer " .. i)
            end
        end
        state.done = true
        bsx.log(string.format("VFX_SOCKET_LAYERS_OK active=%d", active_count))
    end
end)

function on_unload()
    stop_layers()
end
