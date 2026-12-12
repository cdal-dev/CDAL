-- VFX Playback Controls Cookbook (Lua API 7+, Changes tier)
-- Demonstrates R1 native `.effect` playback & time controls:
--   - vfx_handle:set_speed(rate), :pause(), :resume(), :restart(), :set_looping(enabled), :info()
--   - Short-duration looping wrap verification (duration = 0.0005 under --fast)
--   - Pure-GPU fail-closed verification on `pure_gpu_embers.system.effect` (info.gpu_active and not info.cpu_active)
--   - Optional BSX Overlay UI controls for interactive live testing
-- 100% native .effect visuals (no 2D overlay drawing).

local T = bsx.i18n.load()

local state = {
    world_ready = false,
    is_mock = false,
    step = 0,
    done = false,
    h_loop = nil,
    h_ctrl = nil,
    h_gpu = nil,
    age_paused = 0.0,
    wrap_verified = false,
    gpu_refused = false,
    ui_speed = 1.0,
    ui_looping = false,
    status_key = "status.waiting_world",
    status_vars = nil,
    probe_key = nil,
    probe_vars = nil,
}

local panel, status_lbl

local function detect_mock_world()
    if game.actors then
        local ok, _, err = pcall(game.actors, 1)
        local msg = (not ok and _) or err
        if type(msg) == "string" and msg:lower():find("mock world", 1, true) then
            return true
        end
    end
    if game.player_position then
        local ok, p, err = pcall(game.player_position)
        local msg = (not ok and p) or err
        if type(msg) == "string" and msg:lower():find("mock world", 1, true) then
            return true
        end
    end
    return false
end

local function pick_cpu_effect()
    if not (game.vfx and game.vfx.catalog) then
        return "effect/magic/fireball_loop.level.effect"
    end
    local ok, list = pcall(game.vfx.catalog, "fireball", 20)
    if ok and type(list) == "table" then
        for i = 1, #list do
            local p = list[i].path
            if type(p) == "string" and not p:lower():find("pure_gpu", 1, true) then
                return p
            end
        end
    end
    local ok2, all = pcall(game.vfx.catalog, "", 50)
    if ok2 and type(all) == "table" then
        for i = 1, #all do
            local p = all[i].path
            if type(p) == "string" and not p:lower():find("pure_gpu", 1, true) then
                return p
            end
        end
    end
    return "effect/magic/fireball_loop.level.effect"
end

local function pick_pure_gpu_effect(is_mock)
    if game.vfx and game.vfx.catalog then
        local ok, list = pcall(game.vfx.catalog, "pure_gpu", 10)
        if ok and type(list) == "table" and list[1] and list[1].path then
            return list[1].path
        end
    end
    if is_mock then
        return "effect/gpu/pure_gpu_embers.system.effect"
    end
    return nil
end

local function safe_stop(h)
    if h and h.stop then pcall(function() h:stop(0.0) end) end
end

local function format_status()
    local vars = state.status_vars
    if state.status_key == "status.live_active" and state.probe_key then
        vars = { probe = T(state.probe_key, state.probe_vars) }
    end
    return T("status.line", { status = T(state.status_key, vars) })
end

local function update_status(key, vars)
    state.status_key = key
    state.status_vars = vars
    if key ~= "status.live_active" then
        state.probe_key = nil
        state.probe_vars = nil
    end
    if panel and status_lbl then
        panel:set_text(status_lbl, format_status())
    end
end

local function get_origin(is_mock)
    if game.player_position then
        local ok, p = pcall(game.player_position)
        if ok and type(p) == "table" and p.x and p.y and p.z then
            if game.camera and game.camera.pose then
                local ok_c, cam = pcall(game.camera.pose)
                if ok_c and type(cam) == "table" and cam.valid and cam.fwd_x and cam.fwd_z then
                    local hl = math.sqrt(cam.fwd_x * cam.fwd_x + cam.fwd_z * cam.fwd_z)
                    if hl > 1e-4 then
                        return p.x + (cam.fwd_x / hl) * 2.5, p.y + 1.2, p.z + (cam.fwd_z / hl) * 2.5
                    end
                end
            end
            local rad = math.rad(p.yaw_deg or 0.0)
            return p.x + math.sin(rad) * 2.5, p.y + 1.2, p.z + math.cos(rad) * 2.5
        end
    end
    if is_mock then
        return -10500.0, 613.2, -4373.0
    end
    return nil
end

local function spawn_failed(err)
    safe_stop(state.h_loop)
    safe_stop(state.h_ctrl)
    safe_stop(state.h_gpu)
    state.h_loop, state.h_ctrl, state.h_gpu = nil, nil, nil
    state.step, state.done = 1, true
    update_status("status.spawn_failed", { err = tostring(err) })
    bsx.log("VFX_PLAYBACK_WARN spawn failed: " .. tostring(err))
end

local function start_verification()
    if not (game.vfx and game.vfx.spawn) then
        state.step, state.done = 1, true
        update_status("status.read_only")
        return
    end
    state.is_mock = detect_mock_world()
    local av = game.vfx and game.vfx.available and game.vfx.available() or nil
    if state.is_mock then
        assert(av and av.available and av.can_playback and av.can_restart and av.can_looping, "playback APIs unavailable")
    elseif not (av and av.available) then
        update_status("status.api_unavailable")
        bsx.log("VFX_PLAYBACK_SKIP: game.vfx unavailable")
        state.done = true
        state.step = 1
        return
    end

    local ox, oy, oz = get_origin(state.is_mock)
    if not ox then
        update_status("status.waiting_pos")
        return
    end

    safe_stop(state.h_loop)
    safe_stop(state.h_ctrl)
    safe_stop(state.h_gpu)
    state.h_loop = nil
    state.h_ctrl = nil
    state.h_gpu = nil

    local cpu_path = pick_cpu_effect()

    if state.is_mock then
        local gpu_path = pick_pure_gpu_effect(true)

        -- 1) Looping wrap handle (0.0005s wraps cleanly across --fast frames)
        local err
        state.h_loop, err = game.vfx.spawn({
            path = cpu_path,
            pos = { ox, oy, oz },
            duration = 0.0005,
            speed = 2.0,
            looping = true,
            paused = false,
        })
        if not state.h_loop then return spawn_failed(err) end

        -- 2) Interactive/test control handle (10s duration)
        state.h_ctrl, err = game.vfx.spawn({
            path = cpu_path,
            pos = { ox + 1.5, oy, oz },
            duration = 10.0,
            speed = 2.0,
            looping = false,
            paused = false,
        })
        if not state.h_ctrl then return spawn_failed(err) end

        -- 3) Pure-GPU fail-closed verification
        local g_bad, g_err = game.vfx.spawn(gpu_path, { pos = { ox - 1.5, oy, oz }, speed = 2.0 })
        assert(g_bad == nil and type(g_err) == "string", "expected spawn-time pure-GPU speed rejection")

        state.h_gpu, err = game.vfx.spawn(gpu_path, { pos = { ox - 1.5, oy, oz }, duration = 5.0 })
        if not state.h_gpu then return spawn_failed(err) end
        local gi = assert(state.h_gpu:info())
        if gi.gpu_active and not gi.cpu_active then
            local ok_s, err_s = state.h_gpu:set_speed(0.5)
            local ok_p, err_p = state.h_gpu:pause()
            local ok_l, err_l = state.h_gpu:set_looping(true)
            assert(ok_s == nil and type(err_s) == "string")
            assert(ok_p == nil and type(err_p) == "string")
            assert(ok_l == nil and type(err_l) == "string")
            assert(state.h_gpu:restart() == true)
            state.gpu_refused = true
        end

        state.step = 1
        state.done = false
        update_status("status.verifying")
    else
        -- Keep state.h_ctrl alive for interactive UI manipulation
        local ok_sp, h_ctrl, err_ctrl = pcall(game.vfx.spawn, {
            path = cpu_path,
            pos = { ox, oy, oz },
            duration = 30.0,
            speed = 1.0,
            looping = true,
            paused = false,
        })
        if not ok_sp or not h_ctrl then
            return spawn_failed(err_ctrl or h_ctrl)
        end
        state.h_ctrl = h_ctrl

        -- Safely probe pure-GPU catalog without crashing if absent or CPU-capable
        local gpu_note = "gpu_probe=none"
        state.probe_key, state.probe_vars = "probe.none", nil
        local gpu_path = pick_pure_gpu_effect(false)
        if gpu_path then
            local ok_g, gh = pcall(game.vfx.spawn, gpu_path, { pos = { ox - 1.5, oy, oz }, duration = 5.0 })
            if ok_g and gh then
                state.h_gpu = gh
                local ok_i, gi = pcall(function() return gh:info() end)
                if ok_i and type(gi) == "table" and gi.gpu_active and not gi.cpu_active then
                    local ok_s, res_s = pcall(function() return gh:set_speed(0.5) end)
                    state.gpu_refused = (not ok_s) or (res_s == nil)
                    gpu_note = "gpu_probe=pure_gpu_fail_closed:" .. tostring(state.gpu_refused)
                    state.probe_key, state.probe_vars = "probe.pure_gpu", { refused = tostring(state.gpu_refused) }
                else
                    gpu_note = "gpu_probe=cpu_capable"
                    state.probe_key, state.probe_vars = "probe.cpu_capable", nil
                end
            else
                gpu_note = "gpu_probe=spawn_skipped"
                state.probe_key, state.probe_vars = "probe.spawn_skipped", nil
            end
        end

        state.step = 1
        state.done = true
        update_status("status.live_active")
        bsx.log("VFX_PLAYBACK_OK live=true " .. gpu_note .. " path=" .. cpu_path)
    end
end

local function build_panel()
    if not panel then return end
    panel:set_title(T("panel.title"))
    panel:clear()
    status_lbl = panel:text(format_status())
    panel:button(T("btn.spawn"), function()
        start_verification()
    end)
    panel:same_line()
    panel:button(T("btn.pause"), function()
        if state.h_ctrl then
            local ok_i, inf = pcall(function() return state.h_ctrl:info() end)
            if ok_i and inf and not (inf.gpu_active and not inf.cpu_active) then
                pcall(function() state.h_ctrl:pause() end)
            end
        end
    end)
    panel:same_line()
    panel:button(T("btn.resume"), function()
        if state.h_ctrl then
            local ok_i, inf = pcall(function() return state.h_ctrl:info() end)
            if ok_i and inf and not (inf.gpu_active and not inf.cpu_active) then
                pcall(function() state.h_ctrl:resume() end)
            end
        end
    end)
    panel:same_line()
    panel:button(T("btn.restart"), function()
        if state.h_ctrl then pcall(function() state.h_ctrl:restart() end) end
    end)
    panel:slider(T("lbl.speed"), 0.0, 4.0, state.ui_speed, function(v)
        state.ui_speed = v
        if state.h_ctrl then
            local ok_i, inf = pcall(function() return state.h_ctrl:info() end)
            if ok_i and inf and not (inf.gpu_active and not inf.cpu_active) then
                pcall(function() state.h_ctrl:set_speed(v) end)
            end
        end
    end)
    panel:checkbox(T("chk.looping"), state.ui_looping, function(v)
        state.ui_looping = (v == true)
        if state.h_ctrl then
            local ok_i, inf = pcall(function() return state.h_ctrl:info() end)
            if ok_i and inf and not (inf.gpu_active and not inf.cpu_active) then
                pcall(function() state.h_ctrl:set_looping(state.ui_looping) end)
            end
        end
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
    if state.world_ready and state.step == 0 then
        start_verification()
        return
    end
    if state.step == 0 or state.done then return end
    state.step = state.step + 1

    if state.is_mock then
        if state.step == 6 then
            -- Verify looping short-duration handle stayed alive & wrapped in [0, 0.0005)
            assert(state.h_loop:alive() == true, "looping handle expired unexpectedly")
            local li = assert(state.h_loop:info())
            assert(li.age >= 0.0 and li.age < 0.0005, "looping age out of range")
            assert(state.h_loop:set_looping(false) == true)
            state.wrap_verified = true

            -- Pause control handle
            assert(state.h_ctrl:pause() == true)
            local ci = assert(state.h_ctrl:info())
            state.age_paused = ci.age
            assert(ci.paused == true and state.age_paused > 0.0)
        elseif state.step == 9 then
            -- Age stayed frozen while paused
            local ci = assert(state.h_ctrl:info())
            assert(math.abs(ci.age - state.age_paused) < 1e-6, "paused age drifted")
            assert(state.h_ctrl:resume() == true)
            assert(state.h_ctrl:set_speed(0.5) == true)
        elseif state.step == 12 then
            -- Age advanced after resume, speed is 0.5, restart resets age to 0
            local ci = assert(state.h_ctrl:info())
            assert(ci.paused == false and math.abs(ci.rate - 0.5) < 1e-6)
            assert(ci.age > state.age_paused, "resumed age did not advance")
            assert(state.h_ctrl:restart() == true)
            local ri = assert(state.h_ctrl:info())
            assert(ri.age == 0.0, "restart did not reset age to 0")
        elseif state.step == 20 then
            assert(state.h_loop:alive() == false, "non-looping short handle should expire")
            state.done = true
            update_status("status.ok", { wrap = tostring(state.wrap_verified), gpu_refused = tostring(state.gpu_refused) })
            bsx.log(string.format("VFX_PLAYBACK_OK wrap=%s gpu_fail_closed=%s", tostring(state.wrap_verified), tostring(state.gpu_refused)))
            safe_stop(state.h_ctrl)
            safe_stop(state.h_gpu)
        end
    end
end)

function on_unload()
    safe_stop(state.h_loop)
    safe_stop(state.h_ctrl)
    safe_stop(state.h_gpu)
end
