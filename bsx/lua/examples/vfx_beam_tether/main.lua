-- VFX Beam Tether Cookbook (Lua API 7+, Changes tier)
-- Demonstrates R1 spawn-time point-to-point native `.effect` tether linking:
--   - Passes `attach_actor`, `socket`, `target_actor`, and `target_bone` to `game.vfx.spawn(...)`
--   - Verifies `:info()` reports `target_actor` / `target_bone` and `h.set_target == nil` (cleanly omitted)
--   - Resolves target actor from `game.actors.nearby()` / `game.actors()` (with MockWorld actor fallback)
-- 100% native .effect visuals (no 2D overlay drawing).

local T = bsx.i18n.load()

local state = {
    world_ready = false,
    started = false,
    done = false,
    beam = nil,
    t = 0.0,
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

local function pick_beam_effect()
    if game.vfx and game.vfx.catalog then
        local ok, res = pcall(game.vfx.catalog, "lightning", 20)
        if ok and type(res) == "table" then
            for i = 1, #res do
                local p = res[i].path
                if type(p) == "string" and not p:lower():find("pure_gpu", 1, true) then
                    return p
                end
            end
        end
    end
    return "effect/magic/lightning_arc.action.effect"
end

local function pick_socket(actor_ptr, prefs, fallback)
    if not (game.vfx and game.vfx.sockets) then return fallback end
    local ok, list = pcall(game.vfx.sockets, actor_ptr)
    if not ok or type(list) ~= "table" or #list == 0 then return fallback end
    for _, p in ipairs(prefs) do
        for i = 1, #list do
            if list[i]:lower():find(p, 1, true) then
                return list[i]
            end
        end
    end
    return list[1]
end

local function resolve_actors()
    local p_actor = 0
    local t_actor = 0
    if game.player then
        local ok_p, pa = pcall(game.player)
        if ok_p and type(pa) == "number" and pa > 0 then p_actor = pa end
    end
    if game.actors and game.actors.nearby then
        local ok_n, near = pcall(game.actors.nearby, 50.0, 8)
        if ok_n and type(near) == "table" then
            for i = 1, #near do
                local a = near[i]
                if a and a.actor and not a.dead and not a.controlled and a.actor ~= p_actor then
                    t_actor = a.actor
                    break
                end
            end
        end
    end
    if t_actor == 0 and game.actors then
        local ok_a, list, a_err = pcall(game.actors, 64)
        if ok_a and type(list) == "table" then
            for i = 1, #list do
                if list[i].controlled and p_actor == 0 then p_actor = list[i].actor or 0 end
                if not list[i].controlled and not list[i].dead and t_actor == 0 then
                    t_actor = list[i].actor or 0
                end
            end
        elseif type(a_err) == "string" and a_err:lower():find("mock world", 1, true) then
            p_actor = 0x1001
            t_actor = 0x1002
        end
    end
    if t_actor == 0 then t_actor = p_actor end
    return p_actor, t_actor
end

local function spawn_tether()
    if not (game.vfx and game.vfx.spawn) then
        state.started = true
        set_status("status.read_only")
        return false
    end
    local is_mock = detect_mock_world()
    local av = game.vfx and game.vfx.available and game.vfx.available() or nil
    if is_mock then
        assert(av ~= nil)
        assert(av.can_tether == true, "tether capability unavailable")
        assert(av.can_set_target == false, "unexpected can_set_target=true")
    elseif not (av and av.available and av.can_tether) then
        state.started = true
        set_status("status.unavailable")
        bsx.log("VFX_TETHER_SKIP: tether unavailable")
        return false
    end

    local p_actor, t_actor = resolve_actors()
    if p_actor == 0 then
        set_status("status.waiting_player")
        return false
    end

    local p_sock = pick_socket(p_actor, { "hand_r", "weapon_r", "hand" }, "Bip01_R_Hand")
    local t_sock = pick_socket(t_actor, { "spine", "head", "chest" }, "Bip01_Spine1")
    local path = pick_beam_effect()

    local ok_sp, h, err = pcall(game.vfx.spawn, {
        path = path,
        attach_actor = p_actor,
        socket = p_sock,
        target_actor = t_actor,
        target_bone = t_sock,
        scale = 1.15,
        duration = 6.0,
    })
    if not ok_sp then
        err = h
        h = nil
    end
    if not h then
        state.started = true
        set_status("status.spawn_failed", { err = tostring(err) })
        bsx.log("VFX_TETHER_WARN spawn failed: " .. tostring(err))
        return false
    end
    if is_mock then
        assert(h.set_target == nil, "set_target should be cleanly omitted")
        local inf = assert(h:info())
        assert(inf.attached == true, "expected attached=true")
        assert(inf.target_actor == t_actor, "target_actor mismatch")
        assert(inf.target_bone == t_sock, "target_bone mismatch")
    end

    state.beam = h
    state.started = true
    set_status("status.active", { src = p_sock, target = string.format("0x%X", t_actor), bone = t_sock })
    bsx.log(string.format("VFX_TETHER_OK src=%s target=0x%X target_bone=%s", p_sock, t_actor, t_sock))
    return true
end

local function build_panel()
    if not panel then return end
    panel:set_title(T("panel.title"))
    panel:clear()
    status_lbl = panel:text(format_status())
    panel:button(T("btn.respawn"), function()
        if state.beam then pcall(function() state.beam:stop(0.05) end); state.beam = nil end
        spawn_tether()
    end)
    panel:same_line()
    panel:button(T("btn.stop"), function()
        if state.beam then pcall(function() state.beam:stop(0.1) end); state.beam = nil end
    end)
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
        spawn_tether()
        return
    end
    if state.beam and state.beam:alive() then
        state.t = state.t + 1.0 / 60.0
        local pulse = 1.0 + 0.15 * math.sin(state.t * 8.0)
        pcall(function() state.beam:set_transform({ scale = { pulse, 1.0, pulse } }) end)
    end
end)

function on_unload()
    if state.beam then pcall(function() state.beam:stop(0.0) end) end
end
