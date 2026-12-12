-- Weapon Enchants & VFX Studio (Changes tier, Lua API 8+)
-- Real native `.effect` weapon visuals (`game.vfx`), multi-layer Weapon Enchant
-- state machine & on-hit/on-kill procs, and 3D blade socket gizmo.
local T = bsx.i18n.load()
local P = require("presets")
local clamp, trim_text, copy_shallow = P.clamp, P.trim_text, P.copy_shallow

local ctx = {
    T = T,
    cfg = P.load_cfg(config),
    enchants = nil,
    sel_ench_idx = 1,

    hk_handles = {},
    can_spawn = game.vfx and type(game.vfx.spawn) == "function",
    enchant_runtime = {},
    live_sockets = {},
    sorted_sockets = {},
    socket_idx = 1,
    socket_view = 1,
    socket_sort = 1,
    buff_candidates = {},
    buff_search_query = "",
    diag_key = "diag.ready",
    diag_vars = nil,
    last_diag_str = T("diag.ready"),

    vfx_catalog_loaded = false,
    vfx_catalog_all = {},
    vfx_by_path = {},
    auto_vfx = {},
    vfx_browser_paths = {},
    vfx_query = "",
    vfx_filter_cat = 1,
    vfx_hide_noise = true,
    selected_vfx_path = "",

    boot_complete = false,
    gizmo_enabled = false,
    gizmo_mode = 1,
    gizmo_snap = false,
    slowmo_edit = false,
    _slowmo_applied = false,
    edit_pose_mode = 1,
    weapon_drawn_live = false,
    last_p_actor = 0,
}
function ctx.set_diag(key, vars)
    ctx.diag_key = key
    ctx.diag_vars = vars
    ctx.last_diag_str = trim_text(T(key, vars), 120)
end
function ctx.get_diag_text()
    if ctx.diag_key then
        return trim_text(T(ctx.diag_key, ctx.diag_vars), 200)
    end
    return trim_text(ctx.last_diag_str or "", 200)
end
if not ctx.can_spawn then ctx.set_diag("status.read_only") end
ctx.enchants = P.load_json("weapon_enchants.json") or P.default_enchants(ctx)
P.migrate_stores(ctx)

ctx._cfg_dirty = false
ctx._stores_dirty = false
function ctx.flush_saves(force)
    if force or ctx._cfg_dirty then
        ctx._cfg_dirty = false
        pcall(P.save_cfg, config, ctx.cfg)
    end
    if force or ctx._stores_dirty then
        ctx._stores_dirty = false
        P.save_json("weapon_enchants.json", ctx.enchants)
    end
end
function ctx.save_cfg(immediate)
    if immediate then
        ctx._cfg_dirty = false
        pcall(P.save_cfg, config, ctx.cfg)
    else
        ctx._cfg_dirty = true
    end
end
function ctx.save_stores(immediate)
    if immediate then
        ctx._stores_dirty = false
        P.save_json("weapon_enchants.json", ctx.enchants)
    else
        ctx._stores_dirty = true
    end
end
function ctx.selected_enchant()
    ctx.sel_ench_idx = math.floor(clamp(ctx.sel_ench_idx, 1, math.max(1, #ctx.enchants)))
    return ctx.enchants[ctx.sel_ench_idx]
end

local C = require("catalogs").create(ctx, P)
local Gizmo = require("gizmo").create(ctx, P)
ctx.clear_gizmo = function() Gizmo.clear() end
local ensure_vfx_catalog, resolve_vfx = C.ensure_vfx_catalog, C.resolve_vfx

local in_proc_damage = false
local weapon_is_out, in_battle_now = false, false
local last_ps_weapon_out = nil
local last_guard_t
local cached_pk, cached_pfac = 0, -1
local last_frame_t = os.clock()
local UI

local function resolve_weapon_drawn(ps)
    if ps and ps.weapon_out ~= nil then
        local ps_drawn = (ps.weapon_out == true)
        if last_ps_weapon_out == nil or ps_drawn ~= last_ps_weapon_out then
            last_ps_weapon_out = ps_drawn
            weapon_is_out = ps_drawn
        end
    end
    return weapon_is_out
end

local function trigger_jolt(deg)
    if ctx.cfg.cam_jolt ~= true or not deg or math.abs(deg) < 0.05 or not (game.camera and game.camera.set_roll) then return end
    local d = clamp(deg, -1.5, 1.5)
    pcall(game.camera.set_roll, d)
    bsx.after(45, function() pcall(game.camera.set_roll, -d * 0.45) end)
    bsx.after(95, function() pcall(game.camera.set_roll, 0.0) end)
end

-- World / Actor / Socket / Combat Helpers
local function get_player_light()
    local ppos = game.player_position and game.player_position() or nil
    local ps = game.player_state and game.player_state() or nil
    local px = ppos and ppos.x or nil
    local py = ppos and ppos.y or nil
    local pz = ppos and ppos.z or nil
    local yaw = ppos and ppos.yaw_deg or nil
    local p_actor = 0
    if game.player then
        local ok_p, pa = pcall(game.player)
        if ok_p and type(pa) == "number" and pa > 0 then p_actor = pa end
    end
    local pfac = (ps and ps.faction) or cached_pfac
    if ps and ps.faction then cached_pfac = ps.faction end
    return ps, cached_pk, pfac, px, py, pz, yaw, p_actor
end

local function get_player_info()
    local actors = game.actors and game.actors(256) or nil
    local ppos = game.player_position and game.player_position() or nil
    local ps = game.player_state and game.player_state() or nil
    local px = ppos and ppos.x or nil
    local py = ppos and ppos.y or nil
    local pz = ppos and ppos.z or nil
    local yaw = ppos and ppos.yaw_deg or nil
    local pk, pfac, p_actor = cached_pk, (ps and ps.faction or cached_pfac), 0
    if actors then
        for i = 1, #actors do
            if actors[i].controlled then
                p_actor = actors[i].actor or 0
                pk = actors[i].key or pk
                pfac = pfac or actors[i].faction or -1
                if not px and actors[i].x then px, py, pz = actors[i].x, actors[i].y, actors[i].z end
                yaw = yaw or actors[i].yaw_deg
                break
            end
        end
    end
    if p_actor == 0 and game.player then
        local ok_p, pa = pcall(game.player)
        if ok_p and type(pa) == "number" and pa > 0 then p_actor = pa end
    end
    cached_pk, cached_pfac = pk, pfac
    return actors, ps, pk, pfac, px, py, pz, yaw, p_actor
end

local function preferred_socket(hint)
    return P.preferred_socket(ctx.live_sockets, hint)
end

function ctx.rebuild_socket_list()
    if #ctx.live_sockets == 0 then return end
    local e = ctx.selected_enchant()
    local cur_pose = ctx.active_edit_pose and ctx.active_edit_pose(e) or "drawn"
    local cur_sock = (cur_pose == "sheathed" and e.sheathed_separate == true) and (e.sheathed_socket or "") or (e.socket or "")
    ctx.sorted_sockets = P.sort_sockets_for_ui(ctx.live_sockets, ctx.socket_view, ctx.socket_sort, cur_sock, ctx)
    ctx.socket_idx = 1
    for i = 1, #ctx.sorted_sockets do
        if ctx.sorted_sockets[i].raw == cur_sock then ctx.socket_idx = i; break end
    end
    if UI then
        pcall(UI.set_sockets, ctx.sorted_sockets, clamp(ctx.socket_idx, 1, math.max(1, #ctx.sorted_sockets)))
    end
end

local function refresh_live_sockets(p_actor, skip_sync)
    if not (game.vfx and game.vfx.sockets) then return end
    local ok, list = pcall(game.vfx.sockets, (p_actor and p_actor > 0) and p_actor or nil)
    if not ok or type(list) ~= "table" or #list == 0 then return end
    ctx.live_sockets = list
    P.upgrade_enchant_sockets(ctx, preferred_socket("weapon_r"), P.preferred_sheathed_socket(list))
    ctx.rebuild_socket_list()
    if UI and not skip_sync then
        pcall(UI.sync_enchant_editor_ui)
    end
end

local socket_refresh_gen = 0
local last_socket_refresh_req_t = -10.0
local function schedule_socket_refresh(rebind)
    local now = os.clock()
    if not rebind and (now - last_socket_refresh_req_t) < 0.12 then return end
    last_socket_refresh_req_t = now
    socket_refresh_gen = socket_refresh_gen + 1
    local gen = socket_refresh_gen
    local function do_scan()
        if gen ~= socket_refresh_gen then return end
        local _, _, _, _, _, _, _, pa = get_player_light()
        if pa == 0 then
            local _, _, _, _, _, _, _, _, info_pa = get_player_info()
            pa = info_pa or 0
        end
        refresh_live_sockets(pa, false)
        if rebind and ctx.stop_all_enchants then ctx.stop_all_enchants(0.05) end
    end
    if bsx.after then
        bsx.after(150, do_scan)
    else
        do_scan()
    end
end

function ctx.refresh_sockets_now()
    local _, _, _, _, _, _, _, pa = get_player_light()
    if pa == 0 then
        local _, _, _, _, _, _, _, _, info_pa = get_player_info()
        pa = info_pa or 0
    end
    refresh_live_sockets(pa, false)
end

local function is_hostile(a, pfac, pk)
    return P.is_hostile(a, pfac, pk)
end

local apply_style_opts = P.apply_style_opts
local make_style_key = P.make_style_key

local function spawn_native(path, opts, style_src)
    if type(path) ~= "string" or #path == 0 or not (game.vfx and game.vfx.spawn) then return nil end
    local params = apply_style_opts(copy_shallow(opts), style_src)
    params.scale = clamp(params.scale or 1.0, 0.05, 15.0)
    local ok, h, err = pcall(game.vfx.spawn, path, params)
    if ok and h then return h end
    if err then ctx.set_diag("diag.vfx_error", { err = tostring(err) }) end
    return nil
end

local function stop_handle_safe(h, fade)
    if h then pcall(function() h:stop(fade or 0.0) end) end
end

local function set_in_proc(v) in_proc_damage = v end

local function deal_damage(target_key, disp_dmg)
    return P.deal_damage(ctx, target_key, disp_dmg, cached_pk, set_in_proc)
end

local function heal_actor(actor_key, stat_id, disp_amt)
    return P.heal_actor(ctx, actor_key, stat_id, disp_amt, set_in_proc)
end

local function apply_combat_feel(target_key, tx, ty, tz, sx, sy, sz, kb, groggy, hitstop_ms, jolt, buff_row, buff_dur_ms, buff_self, pk)
    P.apply_combat_feel(cached_pk, trigger_jolt, target_key, tx, ty, tz, sx, sy, sz, kb, groggy, hitstop_ms, jolt, buff_row, buff_dur_ms, buff_self, pk)
end

local function aoe_splash(actors, pfac, pk, cx, cy, cz, radius, dmg, falloff, kb, groggy, buff_row, buff_dur_ms, exclude_key)
    return P.aoe_splash(ctx, cached_pk, deal_damage, trigger_jolt, actors, pfac, pk, cx, cy, cz, radius, dmg, falloff, kb, groggy, buff_row, buff_dur_ms, exclude_key)
end

-- Free Hotkey Binding Engine (supports weapon enchants + overlap notice)
function ctx.rebuild_hotkeys()
    for i = 1, #ctx.hk_handles do pcall(function() ctx.hk_handles[i]:off() end) end
    ctx.hk_handles = {}
    local used = {}
    if not ctx.can_spawn or not bsx.hotkey then return end
    for idx, en in ipairs(ctx.enchants) do
        local chord = tostring(en.hotkey or ""):gsub("^%s+", ""):gsub("%s+$", "")
        if #chord > 0 then
            local lo = chord:lower()
            if used[lo] then ctx.set_diag("diag.hotkey_overlap", { chord = chord }) end
            used[lo] = en.name
            local ok, h = pcall(bsx.hotkey, chord, function()
                local e = ctx.enchants[idx]
                if not e then return end
                e.manual_active = not e.manual_active
                if e.state_mode == 7 then e.enabled = e.manual_active end
                ctx.save_stores()
                bsx.ui.toast(trim_text(T("toast.hotkey_toggle", {
                    name = e.name,
                    state = e.manual_active and T("tag.on") or T("tag.off"),
                }), 155), { level = "info" })
            end)
            if ok and h then ctx.hk_handles[#ctx.hk_handles + 1] = h end
        end
    end
end

-- Weapon Enchant State Machine & On-Hit / On-Kill Combat Procs
local function is_enchant_state_active(e, now, ps, pk, p_actor)
    if not ctx.cfg.enabled or not e.enabled then return false end
    local drawn = resolve_weapon_drawn(ps)
    if drawn then
        if e.show_drawn == false then return false end
    else
        if e.show_sheathed ~= true then return false end
    end
    if e.only_in_combat and not ((ps and ps.in_battle == true) or in_battle_now) then
        return false
    end
    if e.only_low_hp then
        if not (p_actor and p_actor > 0 and game.stats and game.stats.read) then return false end
        local st = game.stats.read(p_actor, 0)
        if not (st and st.max and st.max > 0 and ((st.current or 0) / st.max) <= (e.low_hp_pct or 0.45)) then
            return false
        end
    end
    if e.only_guard_surge and (not last_guard_t or now - last_guard_t > (e.surge_dur or 6.0)) then
        return false
    end
    if e.require_hotkey and e.manual_active ~= true then
        return false
    end
    return true
end

function ctx.stop_enchant_vfx(id, fade)
    local rt = ctx.enchant_runtime[id]
    if not rt then return end
    if rt.handle then stop_handle_safe(rt.handle, fade or 0.15) end
    rt.handle, rt.active, rt.ready_seen = nil, false, false
end

function ctx.stop_all()
    for id in pairs(ctx.enchant_runtime) do ctx.stop_enchant_vfx(id, 0.1) end
    if game.vfx and game.vfx.stop_all then pcall(game.vfx.stop_all, 0.15) end
    Gizmo.clear()
end

function ctx.preview_vfx(path, mode, bone_override, style_src)
    if not ctx.can_spawn then
        bsx.ui.toast(trim_text(T("status.read_only"), 155), { level = "warn" })
        return false
    end
    local fx = tostring(path or "")
    if #fx == 0 then
        bsx.ui.toast(trim_text(T("toast.no_effect_selected"), 155), { level = "warn" })
        return false
    end
    local ps, pk, pfac, px, py, pz, yaw, p_actor = get_player_light()
    if not px then
        local _, _, _, _, ax, ay, az, ayaw, aa = get_player_info()
        px, py, pz, yaw, p_actor = ax, ay, az, ayaw, aa
    end
    if not px then
        bsx.ui.toast(trim_text(T("toast.enter_world_preview"), 155), { level = "warn" })
        return false
    end
    local h
    if mode == "weapon" and p_actor and p_actor > 0 then
        local e = style_src or ctx.selected_enchant()
        local pose = ctx.active_edit_pose(e)
        local pdata = P.get_pose(e, pose)
        local sock = (type(bone_override) == "string" and #bone_override > 0) and bone_override or ctx.resolve_enchant_socket(e, pose)
        h = spawn_native(fx, {
            attach_actor = p_actor,
            bone = (#sock > 0) and sock or nil,
            scale = math.max(0.25, pdata.scale or 1.0),
            duration = 4.0,
            offset_x = pdata.offset_x or 0.0, offset_y = pdata.offset_y or 0.0, offset_z = pdata.offset_z or 0.0,
            rx = pdata.rx or 0.0, ry = pdata.ry or 0.0, rz = pdata.rz or 0.0,
        }, e)
        local pose_lbl = (pose == "sheathed") and T("pose.sheathed") or T("pose.drawn")
        local msg = h and T("toast.preview_attached", { pose = pose_lbl, sock = sock, fx = fx })
            or T("toast.spawn_failed", { err = ctx.get_diag_text() })
        bsx.ui.toast(trim_text(msg, 155), { level = h and "ok" or "warn" })
    else
        local cam = game.camera and game.camera.pose and game.camera.pose() or nil
        local fvx, fvy, fvz = 0.0, 0.0, 1.0
        if cam and cam.valid then fvx, fvy, fvz = cam.fwd_x, cam.fwd_y * 0.35, cam.fwd_z
        elseif yaw then local r = math.rad(yaw); fvx, fvz = math.sin(r), math.cos(r) end
        local flen = math.max(0.001, math.sqrt(fvx * fvx + fvy * fvy + fvz * fvz))
        fvx, fvy, fvz = fvx / flen, fvy / flen, fvz / flen
        h = spawn_native(fx, {
            x = px + fvx * 3.5, y = py + 1.25 + fvy * 2.0, z = pz + fvz * 3.5,
            scale = 1.6, duration = 3.5,
        }, style_src)
        local msg = h and T("toast.preview_ahead", { fx = fx })
            or T("toast.spawn_failed", { err = ctx.get_diag_text() })
        bsx.ui.toast(trim_text(msg, 155), { level = h and "ok" or "warn" })
    end
    if h and bsx.after then
        bsx.after(250, function()
            local ok_a, alive = pcall(function() return h.alive and h:alive() end)
            if ok_a and alive == false then
                local vav = (game.vfx and game.vfx.available) and game.vfx.available() or nil
                local why = (vav and type(vav.last_error) == "string" and #vav.last_error > 0) and vav.last_error or T("diag.native_rejected")
                ctx.set_diag("diag.vfx_failed", { err = why })
                bsx.ui.toast(trim_text(T("toast.vfx_failed", { err = why }), 155), { level = "warn" })
            end
        end)
    end
    return h ~= nil
end

local last_pk_resolve_t = -10.0
local last_socket_scan_t = -10.0
local last_warmup_try_t = -10.0
local warmup_gen = 0
local warmup_scheduled = false
local diag_logged_ready = false
local diag_logged_ench = {}

local function log_spellcraft_catalog_state(tag)
    local vav = (game.vfx and game.vfx.available) and game.vfx.available() or nil
    local fa = C.auto_vfx_for("fire", "weapon", false)
    local ia = C.auto_vfx_for("frost", "weapon", false)
    bsx.log(string.format(
        "SPELLCRAFT_%s vfx_avail=%s(%s) params=%s vfx_cat=%d sockets=%d fire_aura=%s frost_aura=%s",
        tag,
        tostring(vav and vav.available), tostring(vav and vav.reason or "ok"),
        tostring(vav and vav.can_params),
        #(ctx.vfx_catalog_all or {}), #(ctx.live_sockets or {}),
        tostring(fa or ""), tostring(ia or "")))
end

-- Pose, Socket, and Blade Segment Helpers
function ctx.active_live_pose(e, drawn)
    if drawn or (e and e.sheathed_separate == false) then return "drawn" end
    return "sheathed"
end

function ctx.active_edit_pose(e)
    if e and e.sheathed_separate == false then return "drawn" end
    if ctx.edit_pose_mode == 2 then return "drawn" end
    if ctx.edit_pose_mode == 3 then return "sheathed" end
    return ctx.weapon_drawn_live and "drawn" or "sheathed"
end

function ctx.resolve_enchant_socket(e, pose)
    local p = pose or ctx.active_edit_pose(e)
    if p == "sheathed" and e and e.sheathed_separate ~= false then
        if type(e.sheathed_socket) == "string" and #e.sheathed_socket > 0 then return e.sheathed_socket end
        return P.preferred_sheathed_socket(ctx.live_sockets)
    end
    if e and type(e.socket) == "string" and #e.socket > 0 then return e.socket end
    return preferred_socket("weapon_r")
end

function ctx.make_enchant_xf_key(e, pose)
    local p = pose or ctx.active_edit_pose(e)
    local pdata = P.get_pose(e, p)
    return string.format("%s:%.3f:%.3f:%.3f:%.1f:%.1f:%.1f:%.3f",
        p, pdata.offset_x or 0.0, pdata.offset_y or 0.0, pdata.offset_z or 0.0,
        pdata.rx or 0.0, pdata.ry or 0.0, pdata.rz or 0.0, pdata.scale or 1.0)
end

function ctx.resolve_blade_segment(e, pose, p_actor)
    return P.resolve_blade_segment(ctx, e, pose, p_actor)
end

function ctx.apply_blade_preset(e, pose, frac, scale_opt)
    local _, _, _, _, _, _, _, pa = get_player_light()
    P.apply_blade_preset(ctx, e, pose, frac, scale_opt, pa, UI)
end

function ctx.mark_blade_point(e, pose, which)
    P.mark_blade_point(ctx, e, pose, which, UI)
end

function ctx.clear_blade_calibration(e, pose)
    P.clear_blade_calibration(ctx, e, pose, UI)
end

local function update_weapon_enchants(now, ps, pk, px, py, pz, p_actor)
    if p_actor and p_actor > 0 then ctx.last_p_actor = p_actor end
    local drawn = resolve_weapon_drawn(ps)
    if drawn ~= ctx.weapon_drawn_live then
        ctx.weapon_drawn_live = drawn
        if UI then pcall(UI.sync_enchant_editor_ui) end
    end
    for _, e in ipairs(ctx.enchants) do
        local rt = ctx.enchant_runtime[e.id] or {
            handle = nil, active = false, spawned_t = 0.0, ready_seen = false,
            last_proc_t = -10.0, bound_path = "", bound_sock = "", bound_pose = "", last_xf_key = "",
            bound_style_key = "", pending_style_key = "", style_changed_t = 0.0,
            fail_count = 0, next_retry_t = 0.0,
        }
        ctx.enchant_runtime[e.id] = rt
        local want = is_enchant_state_active(e, now, ps, pk, p_actor)
        if not want then
            if rt.active or rt.handle then ctx.stop_enchant_vfx(e.id, 0.18) end
        else
            local pose = ctx.active_live_pose(e, drawn)
            local pdata = P.get_pose(e, pose)
            local path = resolve_vfx(e.effect, e.element, "weapon")
            local bone = ctx.resolve_enchant_socket(e, pose)
            local path_or_sock_changed = (rt.bound_path ~= path) or (rt.bound_sock ~= bone) or (rt.bound_pose ~= pose)
            if path_or_sock_changed then
                rt.fail_count = 0
                rt.next_retry_t = 0.0
            end
            local style_key = make_style_key(e)
            local style_changed = false
            if rt.active and rt.handle and rt.bound_style_key ~= "" and rt.bound_style_key ~= style_key then
                if rt.pending_style_key ~= style_key then
                    rt.pending_style_key = style_key
                    rt.style_changed_t = now
                elseif (now - (rt.style_changed_t or 0.0)) >= 0.22 then
                    style_changed = true
                end
            else
                rt.pending_style_key = style_key
            end
            local info = (rt.handle and rt.handle.info) and rt.handle:info() or nil
            local alive = (info ~= nil and info.alive) or (rt.handle and rt.handle.alive and rt.handle:alive()) or false
            if info and not info.pending and info.prepared then
                rt.ready_seen = true
                rt.fail_count = 0
            end
            if rt.handle and not alive and not rt.ready_seen and rt.spawned_t > 0.0 and rt.active then
                rt.fail_count = (rt.fail_count or 0) + 1
                rt.next_retry_t = now + math.min(10.0, 1.0 * (2 ^ rt.fail_count))
                rt.active = false
                rt.handle = nil
                if rt.fail_count >= 3 then
                    ctx.set_diag("diag.paused_fails", { name = tostring(e.name) })
                end
            end
            local need_spawn = (not rt.active) or (not rt.handle) or path_or_sock_changed or style_changed
            if not need_spawn and not alive then
                if bone:sub(1, 5) == "part:" and rt.ready_seen and (now - (rt.spawned_t or 0.0)) >= 0.15 then
                    need_spawn = true
                elseif e.auto_replay and (now - (rt.spawned_t or 0.0)) >= 1.50 then
                    need_spawn = true
                end
            elseif not need_spawn and e.auto_replay and info and not info.pending then
                if (e.replay_interval or 0) > 0.05 then
                    if (now - rt.spawned_t) >= e.replay_interval then need_spawn = true end
                elseif rt.ready_seen and not info.cpu_active and not info.gpu_active and (now - rt.spawned_t) >= 1.50 then
                    need_spawn = true
                end
            end
            if need_spawn and not path_or_sock_changed and not style_changed then
                if (rt.fail_count or 0) >= 3 or now < (rt.next_retry_t or 0.0) then
                    need_spawn = false
                end
            end
            local xf_key = ctx.make_enchant_xf_key(e, pose)
            if need_spawn and #path > 0 then
                if rt.handle then stop_handle_safe(rt.handle, 0.05) end
                local opts = {
                    scale = pdata.scale or 1.0,
                    speed = (e.speed and math.abs(e.speed - 1.0) > 0.02) and e.speed or nil,
                    rx = pdata.rx or 0.0, ry = pdata.ry or 0.0, rz = pdata.rz or 0.0,
                    offset_x = pdata.offset_x or 0.0, offset_y = pdata.offset_y or 0.0, offset_z = pdata.offset_z or 0.0,
                }
                if p_actor and p_actor > 0 then
                    opts.attach_actor = p_actor
                    if #bone > 0 then opts.bone = bone end
                elseif px then
                    opts.x, opts.y, opts.z = px + (pdata.offset_x or 0), py + 1.1 + (pdata.offset_y or 0), pz + (pdata.offset_z or 0)
                end
                rt.handle = spawn_native(path, opts, e)
                rt.spawned_t, rt.ready_seen = now, false
                rt.active = (rt.handle ~= nil)
                if not diag_logged_ench[e.id] then
                    diag_logged_ench[e.id] = true
                    bsx.log(string.format("SPELLCRAFT_ENCHANT_SPAWN id=%s pose=%s sock=%s path=%s handle=%s",
                        tostring(e.id), tostring(pose), tostring(bone), tostring(path), tostring(rt.handle ~= nil)))
                    local probe_h = rt.handle
                    local eid_s, path_s = tostring(e.id), tostring(path)
                    if probe_h and bsx.after then
                        bsx.after(400, function()
                            local ok_i, inf = pcall(function() return probe_h.info and probe_h:info() or nil end)
                            local vav = (game.vfx and game.vfx.available) and game.vfx.available() or nil
                            bsx.log(string.format(
                                "SPELLCRAFT_ENCHANT_STATUS id=%s alive=%s pend=%s prep=%s att=%s cpu=%s gpu=%s emit=%s gpu_emit=%s err=%s path=%s",
                                eid_s,
                                tostring(ok_i and inf and inf.alive),
                                tostring(ok_i and inf and inf.pending),
                                tostring(ok_i and inf and inf.prepared),
                                tostring(ok_i and inf and inf.attached),
                                tostring(ok_i and inf and inf.cpu_active),
                                tostring(ok_i and inf and inf.gpu_active),
                                tostring(ok_i and inf and inf.emitter_count),
                                tostring(ok_i and inf and inf.gpu_emitter_count),
                                tostring(vav and vav.last_error or ""), path_s))
                        end)
                    end
                end
                if not rt.handle then
                    rt.fail_count = (rt.fail_count or 0) + 1
                    rt.next_retry_t = now + math.min(10.0, 1.0 * (2 ^ rt.fail_count))
                end
                rt.bound_path, rt.bound_sock, rt.bound_pose, rt.last_xf_key = path, bone, pose, xf_key
                rt.bound_style_key, rt.pending_style_key = style_key, style_key
            elseif rt.handle and alive then
                if rt.last_xf_key ~= xf_key then
                    pcall(function()
                        rt.handle:set_transform({
                            x = pdata.offset_x or 0.0, y = pdata.offset_y or 0.0, z = pdata.offset_z or 0.0,
                            rx = pdata.rx or 0.0, ry = pdata.ry or 0.0, rz = pdata.rz or 0.0, scale = pdata.scale or 1.0,
                        })
                    end)
                    rt.last_xf_key = xf_key
                end
                rt.active = true
            end
        end
    end
end

-- Both hits and kills honor the layer's "Only While Active" setting.
local function can_proc(e, now, ps, pk, p_actor)
    return e.enabled and (e.require_active == false or is_enchant_state_active(e, now, ps, pk, p_actor))
end

local function handle_weapon_hit_event(target_key, hit_amount)
    if not ctx.can_spawn or not ctx.cfg.enabled or in_proc_damage or not target_key or target_key <= 0 then return end
    local now = os.clock()
    local actors, ps, pk, pfac, px, py, pz, _, p_actor = get_player_info()
    if not pk or pk == 0 or target_key == pk then return end
    local tgt_actor = nil
    if actors then
        for i = 1, #actors do if actors[i].key == target_key then tgt_actor = actors[i]; break end end
    end
    if tgt_actor and tgt_actor.controlled then return end
    local hx = (tgt_actor and tgt_actor.x) or (px or 0)
    local hy = (tgt_actor and (tgt_actor.y + 1.0)) or ((py or 0) + 1.0)
    local hz = (tgt_actor and tgt_actor.z) or (pz or 0)

    for _, e in ipairs(ctx.enchants) do
        if e.proc_on_hit and can_proc(e, now, ps, pk, p_actor) then
            local rt = ctx.enchant_runtime[e.id] or { last_proc_t = -10.0 }
            ctx.enchant_runtime[e.id] = rt
            if (now - (rt.last_proc_t or -10.0)) >= (e.proc_cd or 0.5) then
                if (e.proc_chance or 100) >= 100 or math.random(1, 100) <= (e.proc_chance or 100) then
                    rt.last_proc_t = now
                    local vfx_path = resolve_vfx(e.hit_effect, e.element, "impact")
                    if e.attach_hit_enemy and tgt_actor and tgt_actor.actor and tgt_actor.actor > 0 then
                        spawn_native(vfx_path, { attach_actor = tgt_actor.actor, bone = "Spine2", scale = e.hit_scale or 1.0, duration = e.hit_dur or 1.4 })
                    elseif not e.attach_hit_enemy and p_actor and p_actor > 0 then
                        local pose = ctx.active_live_pose(e, resolve_weapon_drawn(ps))
                        local sock = ctx.resolve_enchant_socket(e, pose)
                        spawn_native(vfx_path, { attach_actor = p_actor, bone = (#sock > 0) and sock or nil, scale = e.hit_scale or 1.0, duration = e.hit_dur or 1.4 })
                    else
                        spawn_native(vfx_path, { x = hx, y = hy, z = hz, scale = e.hit_scale or 1.0, duration = e.hit_dur or 1.4 })
                    end
                    if type(e.splash_effect) == "string" and #e.splash_effect > 0 then
                        spawn_native(e.splash_effect, { x = hx, y = hy, z = hz, scale = (e.splash_radius or 3.5) * 0.35, duration = 1.6 })
                    end
                    local bonus = (e.proc_flat_dmg or 0) + (hit_amount or 0) * (e.proc_pct_dmg or 0)
                    if bonus > 0 then deal_damage(target_key, bonus) end
                    if (e.heal_self or 0) > 0 and pk ~= 0 then heal_actor(pk, 0, e.heal_self) end
                    apply_combat_feel(target_key, hx, hy, hz, px or hx, py or hy, pz or hz, e.knockback, e.groggy, e.hitstop_ms, e.jolt,
                                      e.buff_row, e.buff_dur_ms, e.buff_self, pk)
                    if (e.splash_dmg or 0) > 0 and (e.splash_radius or 0) > 0.2 then
                        aoe_splash(actors, pfac, pk, hx, hy, hz, e.splash_radius, e.splash_dmg, true, e.knockback, e.groggy, 0, 0, target_key)
                    end
                end
            end
        end
    end
end

-- Subscribe to Combat & Lifecycle Events
bsx.on("weapon_draw", function(e)
    weapon_is_out = (e and e.drawn == true)
    schedule_socket_refresh()
end)
pcall(bsx.on, "weapon_swap", function() schedule_socket_refresh(true) end)
pcall(bsx.on, "equip_applied", function(e)
    if not e or e.controlled ~= false then schedule_socket_refresh(true) end
end)
bsx.on("battle_state", function(e) in_battle_now = (e and e.in_battle == true) end)
bsx.on("just_action", function()
    last_guard_t = os.clock()
end)

-- API 8 also emits combat_damage for a server hit. Roll once, on attack_hit only.
bsx.on("attack_hit", function(e)
    if e and e.is_player_attacker and not e.is_player_target and e.target_key then
        handle_weapon_hit_event(e.target_key, e.amount or 0)
    end
end)

bsx.on("kill", function(e)
    if not ctx.can_spawn or not ctx.cfg.enabled or in_proc_damage or not e or not e.is_player_killer or e.is_player_target or not e.target_key then return end
    local now = os.clock()
    local actors, ps, pk, pfac, px, py, pz, _, p_actor = get_player_info()
    if not pk or pk == 0 or e.target_key == pk then return end
    local kx, ky, kz = px or 0, (py or 0) + 1.0, pz or 0
    if actors then
        for i = 1, #actors do
            if actors[i].key == e.target_key and actors[i].x then kx, ky, kz = actors[i].x, actors[i].y + 1.0, actors[i].z; break end
        end
    end
    for _, en in ipairs(ctx.enchants) do
        if ((en.kill_splash_dmg or 0) > 0 or #(en.kill_effect or "") > 0) and can_proc(en, now, ps, pk, p_actor) then
            local kfx = resolve_vfx(en.kill_effect, en.element, "impact")
            spawn_native(kfx, { x = kx, y = ky, z = kz, scale = (en.hit_scale or 1.0) * 1.4, duration = 2.0 })
            aoe_splash(actors, pfac, pk, kx, ky, kz, en.kill_radius or 4.5, en.kill_splash_dmg or 0, true, en.knockback, en.groggy, 0, 0)
        end
    end
end)

-- Build 2-Panel Weapon Enchants Studio UI & Initialize (never trigger blocking VFX catalog scans inside <chunk>)
UI = require("ui_studio").build(ctx, P, C)
UI.sync_enchant_editor_ui()
ctx.rebuild_hotkeys()
ctx.boot_complete = true

bsx.on("language_changed", function()
    if UI and UI.rebuild_ui then
        pcall(UI.rebuild_ui)
    end
end)

local function schedule_warmup(force_vfx, log_tag)
    warmup_gen = warmup_gen + 1
    local gen = warmup_gen
    warmup_scheduled = true
    local function finish_stage()
        if gen ~= warmup_gen then return end
        local _, _, _, _, _, _, _, pa = get_player_light()
        if pa == 0 then
            local _, _, _, _, _, _, _, _, info_pa = get_player_info()
            pa = info_pa or 0
        end
        refresh_live_sockets(pa, true)
        UI.sync_enchant_editor_ui()
        diag_logged_ready = true
        log_spellcraft_catalog_state(log_tag)
        warmup_scheduled = false
    end
    local function vfx_stage()
        if gen ~= warmup_gen then return end
        ensure_vfx_catalog(force_vfx)
        UI.refresh_vfx_browser(ctx.vfx_query, true)
        if bsx.after then
            bsx.after(0, finish_stage)
        else
            finish_stage()
        end
    end
    if bsx.after then
        bsx.after(0, vfx_stage)
    else
        vfx_stage()
    end
end

bsx.on("world_ready", function()
    last_guard_t = nil
    last_ps_weapon_out = nil
    weapon_is_out = false
    ctx.weapon_drawn_live = false
    diag_logged_ready = false
    diag_logged_ench = {}
    for id in pairs(ctx.enchant_runtime) do
        ctx.stop_enchant_vfx(id, 0.0)
        ctx.enchant_runtime[id].fail_count = 0
        ctx.enchant_runtime[id].next_retry_t = 0.0
    end
    schedule_warmup(not ctx.vfx_catalog_loaded, "WORLD_READY")
end)

bsx.on("title_screen", function()
    warmup_gen = warmup_gen + 1
    warmup_scheduled = false
    last_guard_t = nil
    last_ps_weapon_out = nil
    weapon_is_out = false
    ctx.weapon_drawn_live = false
    for id in pairs(ctx.enchant_runtime) do ctx.stop_enchant_vfx(id, 0.0) end
    Gizmo.clear()
end)

local function sync_slowmo_edit(active_now)
    local want = active_now == true
    if want then
        local m = bsx.ui and bsx.ui.mouse and bsx.ui.mouse() or nil
        want = (m and m.overlay_open == true) or false
    end
    if want == (ctx._slowmo_applied == true) then return end
    if game.world and game.world.set_time_scale then
        pcall(game.world.set_time_scale, want and 0.1 or 1.0)
        ctx._slowmo_applied = want
    end
end

-- Main Per-Frame Enchant & Gizmo Loop
bsx.on("frame", function()
    local now = os.clock()
    last_frame_t = now

    local actors, ps, pk, pfac, px, py, pz, yaw, p_actor
    if cached_pk == 0 and (now - last_pk_resolve_t) >= 1.0 then
        last_pk_resolve_t = now
        actors, ps, pk, pfac, px, py, pz, yaw, p_actor = get_player_info()
    else
        ps, pk, pfac, px, py, pz, yaw, p_actor = get_player_light()
        if not px then
            actors, ps, pk, pfac, px, py, pz, yaw, p_actor = get_player_info()
        end
    end
    if not px then
        sync_slowmo_edit(false)
        Gizmo.clear()
        return
    end
    sync_slowmo_edit(ctx.slowmo_edit == true)
    if not ctx.vfx_catalog_loaded and not warmup_scheduled and (now - last_warmup_try_t) >= 3.0 then
        last_warmup_try_t = now
        schedule_warmup(false, diag_logged_ready and "CATALOG_LATE" or "WORLD_READY")
    elseif ctx.vfx_catalog_loaded and #ctx.live_sockets == 0 and p_actor > 0 and (now - last_socket_scan_t) >= 2.0 then
        last_socket_scan_t = now
        local scan_actor = p_actor
        if bsx.after then
            bsx.after(0, function() refresh_live_sockets(scan_actor) end)
        else
            refresh_live_sockets(scan_actor)
        end
    end

    if ctx.can_spawn then update_weapon_enchants(now, ps, pk, px, py, pz, p_actor) end
    Gizmo.update(px, py, pz, p_actor, UI.sync_enchant_editor_ui)
end)

bsx.every(350, function()
    ctx.flush_saves(false)
    local _, pk, pfac = get_player_light()
    local vav = (game.vfx and game.vfx.available) and game.vfx.available() or nil
    if vav and type(vav.last_error) == "string" and #vav.last_error > 0 and (vav.failed_spawns or 0) > 0 then
        if ctx.last_vfx_err_seen ~= vav.last_error then
            ctx.last_vfx_err_seen = vav.last_error
            ctx.set_diag("diag.vfx_failed", { err = vav.last_error })
        end
    end
    local act = (game.vfx and game.vfx.active) and game.vfx.active() or {}
    local active_ench_cnt = 0
    for _, rt in pairs(ctx.enchant_runtime) do if rt.active then active_ench_cnt = active_ench_cnt + 1 end end
    UI.update_diag(active_ench_cnt, #act, pk, pfac, vav)
end)

function on_unload()
    ctx.flush_saves(false)
    sync_slowmo_edit(false)
    ctx.stop_all()
    if game and game.camera and game.camera.set_roll then
        pcall(game.camera.set_roll, 0.0)
    end
end
