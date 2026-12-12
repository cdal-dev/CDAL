-- Combat Meter, Floating Combat Text (FCT) & High-Hz Custom 3D Enemy Nameplates (Safe tier, Lua API 8+)
local L = bsx.i18n.load()
local T = require("themes")
local UI = require("ui")

local clamp, fmt_num, trim_text, tidy_name = T.clamp, T.fmt_num, T.trim_text, T.tidy_name
local scale_alpha, lerp_rgba = T.scale_alpha, T.lerp_rgba
local is_non_combat_prop, is_passive_wildlife, is_internal_buff = T.is_non_combat_prop, T.is_passive_wildlife, T.is_internal_buff

local FONT_NAMES, OUTLINE_NAMES = T.FONT_NAMES, T.OUTLINE_NAMES

local cfg = T.load_cfg(config)
local cfg_dirty = false
local function flush_cfg(force)
    if not force and not cfg_dirty then return end
    cfg_dirty = false
    pcall(T.save_cfg, config, cfg)
end
local function save_cfg(immediate)
    if immediate then
        flush_cfg(true)
    else
        cfg_dirty = true
    end
end
if bsx.every then bsx.every(350, function() flush_cfg(false) end) end
function on_unload()
    flush_cfg(false)
end

-- Runtime Combat, Groggy & Nameplate State
local dmg_out, fight_dmg_out, dmg_in, hits_out, heavy_out, kills, peak_hit = 0, 0, 0, 0, 0, 0, 0
local in_fight, fight_start, last_activity = false, 0.0, 0.0
local dps_ring, floaters, recent_hits, groggy_state = {}, {}, {}, {}
local char_name_cache, buff_name_cache, aggro_cache, fac_ag_cache, plate_state = {}, {}, {}, {}, {}
local active_cands, active_key_set = {}, {}
local last_actor_names, latest_near_names, near_names = {}, {}, {}
local excl_entries, excl_lower = T.parse_exclusions(cfg.np_exclude_names)
local excl_draft, excl_sel, near_sel = "", 1, 1
local last_poll_t, last_meta_t, last_ui_t, last_frame_t = -10.0, -10.0, -10.0, os.clock()
local last_tgt_key = 0
local cached_pk, cached_pfac = 0, nil
local cached_ps = nil
local cached_vw, cached_vh = 1920, 1080
local in_world = false
local combo_total, combo_ts = 0, 0.0

-- Stance / posture stat probe (resolved lazily once after world_ready)
local stance_stat_probed = false
local stance_stat_id = nil
local STANCE_STAT_NAMES = { "KnockOut", "GuardGauge", "Guard", "Stance", "Groggy", "Poise", "Balance" }

-- Bounded text-metrics cache to avoid redundant native measure_text calls per frame
local text_metrics_cache = {}
local text_metrics_count = 0
local function measure_cached(text, scale, font)
    local q = math.floor(scale * 100 + 0.5)
    local k = font .. ":" .. tostring(q) .. ":" .. text
    local m = text_metrics_cache[k]
    if m then return m end
    m = bsx.draw.measure_text(text, scale, font)
    if text_metrics_count >= 512 then
        text_metrics_cache = {}
        text_metrics_count = 0
    end
    text_metrics_cache[k] = m
    text_metrics_count = text_metrics_count + 1
    return m
end

local diag = {
    world = false, total_actors = 0, near = 0, cands = 0, shown = 0,
    stats_ok = 0, stats_fail = 0, last_err = "none", near_dbg = "--", cam = "--", tgt_key = 0, pfac = -1,
    map_open = false, menu_open = false, cutscene = false, suppressed = false, menu_scale = 1.0,
    frame_ms = 0.0,
}

local ui_refs = nil

local function rolling_5s_dps(now)
    local cutoff = now - 5.0
    local sum, keep = 0, {}
    for i = 1, #dps_ring do
        local e = dps_ring[i]
        if e.t >= cutoff then
            sum = sum + e.a
            keep[#keep + 1] = e
        end
    end
    dps_ring = keep
    return sum / 5.0
end

local function reset_fight()
    in_fight, fight_start, last_activity = false, 0.0, 0.0
    fight_dmg_out, dps_ring, combo_total, combo_ts = 0, {}, 0, 0.0
end

local function record_activity(now)
    if not in_fight then
        reset_fight()
        in_fight, fight_start = true, now
    end
    last_activity = now
end

local function reset_combat()
    reset_fight()
    dmg_out, dmg_in, hits_out, heavy_out, kills, peak_hit = 0, 0, 0, 0, 0, 0
    floaters = {}
    if ui_refs then
        ui_refs.hud:set_text(ui_refs.hud_l1, trim_text(L("hud.line1", {
            state = L("hud.state_idle"), dps = "0", dps5 = "0", sec = "0.0",
        }), 125))
        ui_refs.hud:set_text(ui_refs.hud_l2, trim_text(L("hud.line2", {
            dmg = "0", peak = "0", hits = 0, kills = 0,
        }), 125))
        ui_refs.panel:set_text(ui_refs.panel_summary, trim_text(L("hud.summary_idle", {
            state = L("hud.state_idle"), dps = "0", peak = "0", kills = 0,
        }), 125))
    end
end

local function avg_out_hit()
    if hits_out <= 0 then return 100 end
    return math.max(10, dmg_out / hits_out)
end

local function spawn_floater(kind, amt, is_crit, target_key, label_override)
    if not cfg.fct_enabled or cfg.fct_style == 6 or diag.suppressed then return end
    local now = os.clock()
    if cfg.merge_rapid and not label_override then
        for i = #floaters, math.max(1, #floaters - 8), -1 do
            local f = floaters[i]
            if f.kind == kind and f.target_key == target_key and (now - f.t0) <= 0.18 then
                f.amt = f.amt + amt
                f.crit = f.crit or is_crit
                f.text = (kind == "heal" and "+" or (kind == "in" and "-" or "")) .. fmt_num(f.amt) .. (f.crit and "!" or "")
                f.t0 = now
                return
            end
        end
    end
    local wx, wy, wz = nil, nil, nil
    if target_key and target_key > 0 then
        local st = plate_state[target_key]
        if st and st.wx then wx, wy, wz = st.wx, st.wy + cfg.np_head_offset * 0.85, st.wz end
    end
    local idx = (#floaters % 7) - 3
    floaters[#floaters + 1] = {
        kind = kind, amt = amt, crit = is_crit, target_key = target_key or 0,
        text = label_override or ((kind == "heal" and "+" or (kind == "in" and "-" or "")) .. fmt_num(amt) .. (is_crit and "!" or "")),
        t0 = now, jx = idx * 14, ang = (idx * 0.48) - 1.57, wx = wx, wy = wy, wz = wz
    }
    if #floaters > 48 then table.remove(floaters, 1) end
end

local function sync_excl_ui()
    excl_entries, excl_lower = T.parse_exclusions(cfg.np_exclude_names)
    if #excl_entries == 0 then
        excl_sel = 1
        if ui_refs and ui_refs.w.excl_list then
            ui_refs.panel:set_items(ui_refs.w.excl_list, { L("list.no_excluded") }, 1)
        end
    else
        excl_sel = math.max(1, math.min(excl_sel, #excl_entries))
        if ui_refs and ui_refs.w.excl_list then
            ui_refs.panel:set_items(ui_refs.w.excl_list, excl_entries, excl_sel)
        end
    end
end

local function refresh_near_ui()
    local items = {}
    for i = 1, #latest_near_names do
        if not T.matches_exclusion(excl_lower, latest_near_names[i], nil) then
            items[#items + 1] = latest_near_names[i]
        end
    end
    near_names = items
    near_sel = 1
    if ui_refs and ui_refs.w.near_list then
        ui_refs.panel:set_items(ui_refs.w.near_list, (#near_names > 0) and near_names or { L("list.none_nearby") }, 1)
    end
end

local function apply_excl_add(raw_name)
    local next_raw, added = T.add_exclusion(cfg.np_exclude_names, raw_name)
    if not added then
        bsx.ui.toast(L("toast.excl_empty"), { level = "warn" })
        return false
    end
    cfg.np_exclude_names = next_raw
    sync_excl_ui()
    refresh_near_ui()
    last_poll_t = -10.0
    save_cfg(true)
    bsx.ui.toast(L("toast.excl_added", { name = tostring(excl_entries[#excl_entries] or raw_name) }), { level = "ok" })
    return true
end

ui_refs = UI.build({
    T = T,
    L = L,
    cfg = cfg,
    diag = diag,
    save_cfg = save_cfg,
    force_poll = function() last_poll_t = -10.0; last_meta_t = -10.0 end,
    spawn_floater = spawn_floater,
    reset_combat = reset_combat,
    refresh_near_ui = refresh_near_ui,
    initial_excl_items = function()
        return (#excl_entries > 0) and excl_entries or { L("list.no_excluded") }
    end,
    current_near_items = function()
        if #near_names > 0 then return near_names end
        return diag.world and { L("list.none_nearby") } or { L("list.near_initial") }
    end,
    get_excl_draft = function() return excl_draft end,
    set_excl_draft = function(v) excl_draft = v end,
    set_excl_sel = function(idx) excl_sel = idx end,
    set_near_sel = function(idx) near_sel = idx end,
    on_excl_add_draft = function()
        if apply_excl_add(excl_draft) then
            excl_draft = ""
            if ui_refs and ui_refs.w.excl_in then ui_refs.panel:set_value(ui_refs.w.excl_in, "") end
        end
    end,
    on_excl_target = function()
        local tgt = game.world and game.world.target and game.world.target() or nil
        local k = (tgt and tgt.actor_key and tgt.actor_key > 0) and tgt.actor_key or diag.tgt_key
        local name = (k and k > 0) and ((plate_state[k] and plate_state[k].name) or last_actor_names[k]) or nil
        if not name or #name == 0 then
            bsx.ui.toast(L("toast.excl_no_target"), { level = "warn" })
            return
        end
        apply_excl_add(name)
    end,
    on_excl_remove = function()
        if #excl_entries == 0 then return end
        local next_raw, removed = T.remove_exclusion(cfg.np_exclude_names, excl_sel)
        if removed then
            cfg.np_exclude_names = next_raw
            sync_excl_ui()
            refresh_near_ui()
            last_poll_t = -10.0
            save_cfg(true)
            bsx.ui.toast(L("toast.excl_removed", { name = removed }), { level = "info" })
        end
    end,
    on_excl_clear = function()
        if #excl_entries == 0 then return end
        cfg.np_exclude_names = ""
        sync_excl_ui()
        refresh_near_ui()
        last_poll_t = -10.0
        save_cfg(true)
        bsx.ui.toast(L("toast.excl_cleared"), { level = "info" })
    end,
    on_excl_selected_near = function()
        local pick = near_names[near_sel]
        if not pick then
            bsx.ui.toast(L("toast.excl_pick_near"), { level = "warn" })
            return
        end
        apply_excl_add(pick)
    end,
})

-- Event Listeners
bsx.on("battle_state", function(e)
    if not in_world then return end
    local now = os.clock()
    if e and e.in_battle then
        record_activity(now)
    else
        in_fight = false
    end
end)

bsx.on("kill", function(e)
    if e and e.is_player_killer and not e.is_player_target then
        kills = kills + 1
    end
    if e and e.target_key and e.target_key > 0 then
        local st = plate_state[e.target_key]
        if st then st.dead = true; st.hp_cur = 0; st.hp_frac = 0.0 end
        groggy_state[e.target_key] = nil
    end
end)

local function reset_world_state(reset_stance)
    reset_fight()
    plate_state, active_cands, active_key_set, recent_hits, groggy_state = {}, {}, {}, {}, {}
    aggro_cache, fac_ag_cache, floaters = {}, {}, {}
    last_actor_names, latest_near_names = {}, {}
    cached_pk, cached_pfac, last_tgt_key = 0, nil, 0
    cached_ps = nil
    last_poll_t, last_meta_t, last_ui_t = -10.0, -10.0, -10.0
    diag.world, diag.cands, diag.shown = false, 0, 0
    if reset_stance then
        stance_stat_probed, stance_stat_id = false, nil
    end
    if bsx.draw and bsx.draw.clear then
        bsx.draw.clear()
    end
end

bsx.on("world_ready", function()
    in_world = true
    reset_world_state(true)
end)

bsx.on("load_request", function()
    in_world = false
    reset_world_state(false)
end)

bsx.on("save_load", function()
    in_world = false
    reset_world_state(false)
end)

bsx.on("title_screen", function()
    in_world = false
    reset_world_state(false)
end)

pcall(bsx.on, "groggy_changed", function(e)
    if not e or not e.actor_key or e.actor_key <= 0 then return end
    local k = e.actor_key
    local now = os.clock()
    local cur = groggy_state[k] or { stacks = 0, max_stacks = 1, groggy = false, ts = now }
    local sc = tonumber(e.stack_count) or 0
    if sc < 0 then sc = 0 end
    cur.stacks = sc
    if sc > cur.max_stacks then cur.max_stacks = sc end
    cur.groggy = (e.groggy == true) or (sc > 0)
    cur.ts = now
    groggy_state[k] = cur
    local st = plate_state[k]
    if st then
        st.groggy = cur.groggy
        st.groggy_stacks = cur.stacks
        st.groggy_max_stacks = cur.max_stacks
    end
end)

bsx.on("combat_damage", function(e)
    if not in_world or not e or not e.amount or e.amount <= 0 then return end
    local now = os.clock()
    if e.is_heal then
        if cfg.show_heal and (e.is_player_target or cfg.include_nearby) then
            spawn_floater("heal", e.amount, false, e.target_key)
        end
        return
    end
    if e.is_player_attacker and not e.is_player_target and e.target_key and e.target_key > 0 then
        recent_hits[e.target_key] = now
        if not active_key_set[e.target_key] then last_poll_t = -10.0 end
    end
    if e.is_player_target and e.attacker_key and e.attacker_key > 0 then
        recent_hits[e.attacker_key] = now
        if not active_key_set[e.attacker_key] then last_poll_t = -10.0 end
    end
    if e.is_player_attacker then
        record_activity(now)
        dmg_out = dmg_out + e.amount
        fight_dmg_out = fight_dmg_out + e.amount
        hits_out = hits_out + 1
        if e.amount > peak_hit then peak_hit = e.amount end
        dps_ring[#dps_ring + 1] = { t = now, a = e.amount }
        local is_crit = e.amount >= (avg_out_hit() * cfg.crit_ratio)
        if is_crit then heavy_out = heavy_out + 1 end
        combo_total = ((now - combo_ts) <= 2.4) and (combo_total + e.amount) or e.amount
        combo_ts = now
        if cfg.show_out then spawn_floater("out", e.amount, is_crit, e.target_key) end
    elseif e.is_player_target then
        record_activity(now)
        dmg_in = dmg_in + e.amount
        if cfg.show_in then spawn_floater("in", e.amount, false, e.target_key) end
    elseif cfg.include_nearby and cfg.show_out then
        spawn_floater("out", e.amount, false, e.target_key)
    end
end)

-- Name, Buff & Stance Helpers
local function probe_stance_stat_once()
    if stance_stat_probed then return end
    stance_stat_probed = true
    if not (game.stats and game.stats.find_by_name) then return end
    for i = 1, #STANCE_STAT_NAMES do
        local ok, res = pcall(game.stats.find_by_name, STANCE_STAT_NAMES[i])
        if ok and res then
            local id = (type(res) == "number") and res or (type(res) == "table" and (res.stat_id or res.id or res.ordinal))
            if type(id) == "number" and id > 0 and id <= 65534 then
                stance_stat_id = math.floor(id)
                return
            end
        end
    end
end

local function refresh_actor_hp_and_stance(st, now)
    if not (st.actor and game.stats and game.stats.read) then return false, nil end
    local sr, serr = game.stats.read(st.actor, 0)
    if sr and sr.max and sr.max > 0 then
        local cur = sr.current or 0
        local frac = clamp(cur / sr.max, 0.0, 1.0)
        if not st.hp_frac or frac > st.hp_frac then
            st.trail_frac = frac
        elseif frac < st.hp_frac then
            st.last_dmg_t = now
        end
        st.hp_cur, st.hp_max, st.hp_frac, st.stat_ok = cur, sr.max, frac, true
        if cur <= 0 then st.dead = true end
    else
        st.stat_ok = (st.hp_max ~= nil and st.hp_max > 0)
        return false, serr
    end

    if cfg.np_show_stance then
        if stance_stat_id then
            local ss = game.stats.read(st.actor, stance_stat_id)
            if ss and ss.max and ss.max > 0 then
                st.stance_cur = ss.current or 0
                st.stance_max = ss.max
                st.stance_frac = clamp(st.stance_cur / ss.max, 0.0, 1.0)
                st.stance_ok = true
            else
                st.stance_ok = false
            end
        end
        local gs = groggy_state[st.key]
        if gs then
            st.groggy = gs.groggy
            st.groggy_stacks = gs.stacks
            st.groggy_max_stacks = gs.max_stacks
        end
    end
    return true, nil
end

local function actor_display_name(a)
    if a.display_name and #a.display_name > 0 then return a.display_name end
    if a.character_row and game.characters and game.characters.info then
        local c = char_name_cache[a.character_row]
        if c == nil then
            local ok, info = pcall(game.characters.info, a.character_row)
            c = (ok and info and ((info.display_name and #info.display_name > 0 and info.display_name) or tidy_name(info.name))) or false
            char_name_cache[a.character_row] = c
        end
        if type(c) == "string" and #c > 0 then return c end
    end
    if a.character_name and #a.character_name > 0 then
        local t = tidy_name(a.character_name)
        if #t > 0 then return t end
    end
    return L("actor.fallback", { key = tostring(a.key) })
end

local function format_buff_tag(b)
    local raw = (b.name and #b.name > 0) and b.name or nil
    if raw and is_internal_buff(raw) then return nil, nil end
    local lbl = raw and tidy_name(raw) or nil
    if not lbl then
        if b.buff_row and game.buffs and game.buffs.info then
            local c = buff_name_cache["b" .. b.buff_row]
            if c == nil then
                local ok, info = pcall(game.buffs.info, b.buff_row)
                local rn = (ok and info and info.name) or ""
                if #rn > 0 and not is_internal_buff(rn) then
                    local t = tidy_name(rn)
                    c = (#t > 0 and not is_internal_buff(t)) and t or false
                else
                    c = false
                end
                buff_name_cache["b" .. b.buff_row] = c
            end
            if c == false then return nil, nil end
            if type(c) == "string" and #c > 0 then lbl = c end
        elseif b.skill_row and game.skills and game.skills.info then
            local c = buff_name_cache["s" .. b.skill_row]
            if c == nil then
                local ok, info = pcall(game.skills.info, b.skill_row)
                local rn = (ok and info and info.name) or ""
                if #rn > 0 and not is_internal_buff(rn) then
                    local t = tidy_name(rn)
                    c = (#t > 0 and not is_internal_buff(t)) and t or false
                else
                    c = false
                end
                buff_name_cache["s" .. b.skill_row] = c
            end
            if c == false then return nil, nil end
            if type(c) == "string" and #c > 0 then lbl = c end
        end
    end
    if lbl and is_internal_buff(lbl) then return nil, nil end
    lbl = trim_text(lbl or ("Fx#" .. tostring(b.buff_row or b.skill_row or b.sub_index or 0)), 14)
    if b.level and b.level > 1 then lbl = lbl .. " " .. tostring(b.level) end
    return lbl, T.buff_accent(lbl:lower())
end

local function cached_faction_ag(pfac, afac)
    if pfac == nil or afac == nil then return nil end
    if pfac == afac then return 3 end
    local k = tostring(pfac) .. ":" .. tostring(afac)
    local cached = fac_ag_cache[k]
    if cached ~= nil then return (cached ~= false) and cached or nil end
    if game.factions and game.factions.agreement then
        local ok_f, res = pcall(game.factions.agreement, pfac, afac)
        if ok_f and res ~= nil then
            fac_ag_cache[k] = res
            return res
        end
    end
    fac_ag_cache[k] = false
    return nil
end

-- Single-pose camera projection (1 native read per frame for all nameplates + 3D floaters)
local function make_cam_proj(vw, vh)
    if not (game.camera and game.camera.pose) then return nil, nil end
    local pose, err = game.camera.pose()
    if not pose or not pose.valid then return nil, err end
    local tan_x, tan_y
    if pose.proj_x and pose.proj_y and pose.proj_x > 0.05 and pose.proj_y > 0.05 then
        tan_y = 1.0 / pose.proj_y
        tan_x = 1.0 / pose.proj_x
    else
        local fov = (pose.fov and pose.fov >= 10.0 and pose.fov <= 165.0) and pose.fov or 65.0
        tan_y = math.tan((fov * 3.14159265358979323846 / 180.0) * 0.5)
        tan_x = tan_y * (vw / vh)
    end
    if tan_x <= 1e-6 or tan_y <= 1e-6 then return nil, "invalid proj" end
    return {
        x = pose.x, y = pose.y, z = pose.z,
        fx = pose.fwd_x, fy = pose.fwd_y, fz = pose.fwd_z,
        rx = pose.right_x, ry = pose.right_y, rz = pose.right_z,
        ux = pose.up_x, uy = pose.up_y, uz = pose.up_z,
        inv_tx = 0.5 * vw / tan_x,
        inv_ty = 0.5 * vh / tan_y,
        hw = 0.5 * vw,
        hh = 0.5 * vh,
        vw = vw,
        vh = vh,
    }, nil
end

local function project_point(cam, wx, wy, wz)
    if cam then
        local dx = wx - cam.x
        local dy = wy - cam.y
        local dz = wz - cam.z
        local zc = dx * cam.fx + dy * cam.fy + dz * cam.fz
        if zc <= 0.01 then return nil, nil, zc, false end
        local xc = dx * cam.rx + dy * cam.ry + dz * cam.rz
        local yc = dx * cam.ux + dy * cam.uy + dz * cam.uz
        local inv_z = 1.0 / zc
        local sx = cam.hw + (xc * inv_z) * cam.inv_tx
        local sy = cam.hh - (yc * inv_z) * cam.inv_ty
        local on = (sx >= -120.0 and sx <= cam.vw + 120.0 and sy >= -120.0 and sy <= cam.vh + 120.0)
        return sx, sy, zc, on
    end
    if game.camera and game.camera.world_to_screen then
        local scr, err = game.camera.world_to_screen(wx, wy, wz)
        if scr then return scr.x, scr.y, scr.depth or 1.0, scr.on_screen == true end
        return nil, nil, 0.0, false, err
    end
    return nil, nil, 0.0, false, "no camera api"
end

local function poll_candidates(now, actors, pk, pfac, px, py, pz, tgt_key)
    probe_stance_stat_once()
    diag.world = true
    diag.total_actors = actors.total or #actors
    diag.pfac = pfac or -1
    diag.tgt_key = tgt_key

    local pool, near_seen, near_rows = {}, {}, {}
    for i = 1, #actors do
        local a = actors[i]
        if a and not a.controlled and not a.dead and a.key and a.key ~= 0 then
            local is_tgt = (a.key == tgt_key and tgt_key ~= 0)
            if cfg.np_filter ~= 5 or is_tgt then
                local d = a.distance
                if d == nil and px and a.x then
                    local dx, dy, dz = a.x - px, a.y - py, a.z - pz
                    d = math.sqrt(dx * dx + dy * dy + dz * dz)
                end
                d = d or 999
                local max_allowed = is_tgt and (cfg.np_max_dist * 1.5) or cfg.np_max_dist
                if d <= max_allowed then
                    local is_hit = (recent_hits[a.key] ~= nil) and ((now - recent_hits[a.key]) <= 15.0)
                    local ag = cached_faction_ag(pfac, a.faction)
                    local same_fac = (pfac ~= nil and a.faction ~= nil and a.faction == pfac) or (ag == 3)
                    local hostile_fac = (not same_fac) and (ag ~= nil and ag <= 1)
                    local disp_name = actor_display_name(a)
                    last_actor_names[a.key] = disp_name
                    local is_prop = is_non_combat_prop(a, disp_name) and not is_tgt and not is_hit
                    local is_excl = T.matches_exclusion(excl_lower, disp_name, a.character_name)
                    local is_passive = is_passive_wildlife(a, disp_name)
                    if (not is_prop) and (not same_fac) and (#disp_name > 0) and (not near_seen[disp_name]) and (#near_rows < 24) then
                        near_seen[disp_name] = true
                        near_rows[#near_rows + 1] = { name = disp_name, d = d }
                    end
                    if (not is_excl or cfg.np_filter == 4) and (not is_prop or cfg.np_filter == 4) then
                        pool[#pool + 1] = {
                            a = a, d = d, is_tgt = is_tgt, is_hit = is_hit, ag = ag,
                            same_fac = same_fac, hostile_fac = hostile_fac,
                            disp_name = disp_name, is_prop = is_prop, is_passive = is_passive,
                        }
                    end
                end
            end
        end
    end
    table.sort(near_rows, function(u, v) return u.d < v.d end)
    local next_near = {}
    for i = 1, #near_rows do next_near[i] = near_rows[i].name end
    latest_near_names = next_near
    if #near_names == 0 and #latest_near_names > 0 then refresh_near_ui() end
    diag.near = #pool
    table.sort(pool, function(u, v)
        if u.is_tgt ~= v.is_tgt then return u.is_tgt end
        if u.is_hit ~= v.is_hit then return u.is_hit end
        local u_prio = (not u.same_fac and u.a.kind ~= "child" and not u.is_passive)
        local v_prio = (not v.same_fac and v.a.kind ~= "child" and not v.is_passive)
        if u_prio ~= v_prio then return u_prio end
        return u.d < v.d
    end)

    local aggro_budget = 0
    if pk ~= 0 and game.actors and game.actors.has_aggro then
        for i = 1, #pool do
            if aggro_budget >= 16 then break end
            local p = pool[i]
            local a = p.a
            if not p.is_prop and not p.same_fac and a.kind ~= "child" then
                local ok_ag, is_ag = pcall(game.actors.has_aggro, a.key, pk)
                if ok_ag and is_ag ~= nil then aggro_cache[a.key] = (is_ag == true) end
                aggro_budget = aggro_budget + 1
            end
        end
    end

    local next_cands, next_keys = {}, {}
    local dbg_parts = {}
    local ok_cnt, fail_cnt, err_sample = 0, 0, nil
    for i = 1, #pool do
        local p = pool[i]
        local a, d = p.a, p.d
        local is_tgt, is_hit, ag = p.is_tgt, p.is_hit, p.ag
        local same_fac, hostile_fac = p.same_fac, p.hostile_fac
        local disp_name, is_prop, is_passive = p.disp_name, p.is_prop, p.is_passive
        local is_ag = aggro_cache[a.key] == true
        if is_ag then is_prop = false end

        local can_consider = (cfg.np_filter == 4 and (not is_prop or is_ag or is_hit))
            or (cfg.np_filter == 5 and is_tgt)
            or ((not is_prop) and (is_ag or is_hit or is_tgt or ((a.kind ~= "child") and (not same_fac))))

        if can_consider then
            local st = plate_state[a.key] or { key = a.key, trail_frac = 1.0, last_dmg_t = 0.0 }
            st.actor, st.dist, st.dead = a.actor, d, false
            st.name = disp_name
            st.aggro, st.targeted, st.hit, st.hostile = is_ag, is_tgt, is_hit, hostile_fac
            st.kind, st.fac, st.ag_code = a.kind or "?", a.faction or -1, ag or -1
            if a.x then st.wx, st.wy, st.wz = a.x, a.y, a.z end

            local sr_ok, serr = refresh_actor_hp_and_stance(st, now)
            if sr_ok then
                ok_cnt = ok_cnt + 1
            else
                fail_cnt = fail_cnt + 1
                err_sample = err_sample or tostring(serr or "no max hp")
            end

            local damaged = st.stat_ok and ((st.hp_frac or 1.0) < 0.999)
            local pass = false
            if cfg.np_filter == 1 then
                local passive_blocked = is_passive and not (is_ag or is_hit or damaged or is_tgt)
                pass = (not is_prop) and (not passive_blocked) and (((st.stat_ok and not same_fac and a.kind ~= "child") or is_ag or is_hit or is_tgt))
            elseif cfg.np_filter == 2 then
                local passive_blocked = is_passive and not (is_ag or is_hit or damaged or is_tgt)
                pass = (not is_prop) and (not passive_blocked) and (
                    is_ag or is_hit or (
                        st.stat_ok and not same_fac and a.kind ~= "child"
                        and (hostile_fac or damaged or is_tgt)
                    )
                )
            elseif cfg.np_filter == 3 then
                local passive_blocked = is_passive and not (is_ag or is_hit or damaged or is_tgt)
                pass = (not is_prop) and (not passive_blocked) and (is_ag or is_hit or (st.stat_ok and not same_fac and a.kind ~= "child" and damaged))
            elseif cfg.np_filter == 5 then
                pass = is_tgt and (not is_prop)
            else
                pass = (not is_prop) or st.stat_ok
            end

            if #dbg_parts < 2 then
                dbg_parts[#dbg_parts + 1] = string.format("%s(ag=%s,a=%s,h=%s,p=%s)",
                    trim_text(disp_name, 12), tostring(ag or "?"), is_ag and "1" or "0",
                    damaged and "D" or "F", pass and "Y" or "N")
            end

            local full_skip = cfg.np_hide_full_hp and st.stat_ok and (st.hp_frac or 1.0) >= 0.999 and not is_tgt and not is_ag and not is_hit
            local show_fallback = (not is_prop) and (is_ag or is_hit or (cfg.np_filter == 4) or (cfg.np_filter == 5))
            if pass and not full_skip and not st.dead and (st.stat_ok or show_fallback) then
                st.damaged = damaged
                plate_state[a.key] = st
                next_cands[#next_cands + 1] = st
            end
        end
    end
    diag.near_dbg = (#dbg_parts > 0) and table.concat(dbg_parts, " | ") or "none"

    table.sort(next_cands, function(u, v)
        if u.targeted ~= v.targeted then return u.targeted end
        if (u.hit == true) ~= (v.hit == true) then return u.hit == true end
        if (u.damaged == true) ~= (v.damaged == true) then return u.damaged == true end
        if (u.aggro == true) ~= (v.aggro == true) then return u.aggro == true end
        return (u.dist or 999) < (v.dist or 999)
    end)
    while #next_cands > cfg.np_max_bars do table.remove(next_cands) end

    local prev_set = active_key_set
    local has_new_cand = false
    for i = 1, #next_cands do
        local k = next_cands[i].key
        next_keys[k] = true
        if not prev_set[k] then has_new_cand = true end
    end
    if has_new_cand then last_meta_t = -10.0 end

    active_cands = next_cands
    active_key_set = next_keys
    diag.cands, diag.stats_ok, diag.stats_fail = #active_cands, ok_cnt, fail_cnt
    if err_sample then diag.last_err = trim_text(err_sample, 28) elseif ok_cnt > 0 then diag.last_err = "ok" end
end

local function refresh_secondary_meta()
    for i = 1, #active_cands do
        local st = active_cands[i]
        if cfg.np_show_stance and game.actors and game.actors.is_groggy then
            local ok_g, is_g = pcall(game.actors.is_groggy, st.key)
            if ok_g and is_g ~= nil then
                st.groggy = (is_g == true)
                if not st.groggy and groggy_state[st.key] then
                    groggy_state[st.key].groggy = false
                end
            end
        end
        if cfg.np_show_debuffs and game.buffs and game.buffs.active then
            local ok_b, blist = pcall(game.buffs.active, st.key)
            if ok_b and type(blist) == "table" then
                local tags = {}
                for bi = 1, #blist do
                    if #tags >= cfg.np_debuff_max then break end
                    local ttxt, tcol = format_buff_tag(blist[bi])
                    if ttxt then
                        tags[#tags + 1] = { text = ttxt, col = tcol }
                    end
                end
                st.buffs = tags
            else
                st.buffs = nil
            end
        else
            st.buffs = nil
        end
    end
end

local function draw_nameplate(cx, bar_y, bw, bh, scale_mul, st, opacity_mul, now)
    local show_bar = cfg.np_show_hp_bar
    local show_name = cfg.np_show_name and (cfg.np_name_pos ~= 4)
    local show_hp_txt = cfg.np_show_hp_text and (cfg.np_hp_fmt ~= 5)
    local show_debuffs = cfg.np_show_debuffs and st.buffs and (#st.buffs > 0)
    local has_stance = cfg.np_show_stance and (
        (st.stance_ok and st.stance_max and st.stance_max > 0)
        or (st.groggy == true)
        or ((st.groggy_stacks or 0) > 0)
    )
    if not (show_bar or show_name or show_hp_txt or has_stance or show_debuffs) then
        return
    end

    local outline = OUTLINE_NAMES[cfg.np_outline] or "shadow"
    local nfont = FONT_NAMES[cfg.np_name_font] or "sans"
    local hfont = FONT_NAMES[cfg.np_hp_font] or "sans"
    local dfont = FONT_NAMES[cfg.np_debuff_font] or "bold"
    local nscale = clamp(cfg.np_name_scale * scale_mul, 0.50, 2.8)
    local hscale = clamp(cfg.np_hp_scale * scale_mul, 0.50, 2.4)
    local dscale = clamp(cfg.np_debuff_scale * scale_mul, 0.50, 2.2)
    local brd = show_bar and clamp(cfg.np_border * scale_mul, 0.0, 5.0) or 0.0
    local a_mul = clamp(cfg.np_opacity * (opacity_mul or 1.0), 0.12, 1.0)
    local bx = cx - bw * 0.5
    local eff_bh = show_bar and bh or 0.0
    local style = cfg.np_bar_style
    local is_tgt, is_ag = st.targeted, st.aggro

    local label = ""
    if show_name then
        label = tostring(st.name or L("actor.enemy"))
        if cfg.np_show_dist and st.dist and st.dist < 900 then
            label = L("np.dist_fmt", { name = label, dist = math.floor(st.dist + 0.5) })
        end
        if is_tgt and cfg.np_target_badge then
            label = "» " .. label .. " «"
        end
    end
    local has_name = (show_name and #label > 0)
    local nm = has_name and measure_cached(label, nscale, nfont) or nil

    local st_h = has_stance and clamp(cfg.np_stance_height * scale_mul, 2.0, 14.0) or 0.0
    local st_gap = (has_stance and show_bar) and 2.0 or 0.0
    local bars_total_h = eff_bh + st_gap + st_h

    -- Tactical Glass card backdrop
    if style == 2 and cfg.np_name_bg and (show_bar or has_name) then
        local pad_x = 8 * scale_mul
        local top_ext = (has_name and cfg.np_name_pos == 1) and (nm.h + cfg.np_name_gap + 4) or 4
        local bot_ext = (has_name and cfg.np_name_pos == 2) and (nm.h + cfg.np_name_gap + 4) or 4
        local card_w = math.max(bw + pad_x * 2, (has_name and nm.w or 0) + pad_x * 2)
        bsx.draw.rect(cx - card_w * 0.5, bar_y - top_ext, card_w, bars_total_h + top_ext + bot_ext, scale_alpha(cfg.col_npbackdrop, a_mul), true)
        if is_tgt then
            bsx.draw.rect(cx - card_w * 0.5, bar_y - top_ext, card_w, 1.5, scale_alpha(cfg.col_nptgt, a_mul), true)
        end
    end

    -- HP Bar
    if show_bar then
        bsx.draw.rect(bx, bar_y, bw, bh, scale_alpha(cfg.col_npbg, a_mul), true)
        local inset = (brd >= 0.5) and 1.0 or 0.0
        local inner_w = math.max(1.0, bw - inset * 2.0)
        local inner_h = math.max(1.0, bh - inset * 2.0)

        local frac = clamp(st.hp_frac or 1.0, 0.0, 1.0)
        local tf = clamp(st.trail_frac or frac, frac, 1.0)
        if tf > frac + 0.004 then
            bsx.draw.rect(bx + inset, bar_y + inset, inner_w * tf, inner_h, scale_alpha(cfg.col_nptrail, a_mul), true)
        end

        local fill_rgba = T.resolve_hp_fill_rgba(cfg, st, a_mul)
        local fill_w = inner_w * frac
        if fill_w >= 1.0 then
            bsx.draw.rect(bx + inset, bar_y + inset, fill_w, inner_h, fill_rgba, true)
            if (style == 1 or style == 3 or style == 4 or style == 6) and inner_h >= 6 then
                local sheen_h = (style == 1 or style == 3) and 1.5 or math.max(1, math.floor(inner_h * 0.34))
                local sheen_a = (style == 4) and "#FFFFFF30" or "#FFFFFF20"
                bsx.draw.rect(bx + inset, bar_y + inset, fill_w, sheen_h, scale_alpha(sheen_a, a_mul), true)
            end
            if style == 3 and inner_h >= 8 then
                bsx.draw.rect(bx + inset, bar_y + bh - inset - 2, fill_w, 2, scale_alpha("#00000038", a_mul), true)
            end
        end

        if style == 5 then
            local tick_c = scale_alpha("#000000A8", a_mul)
            for q = 1, 3 do
                local tx = bx + bw * (q * 0.25)
                bsx.draw.line(tx, bar_y + inset, tx, bar_y + bh - inset, tick_c, 1.2)
            end
        elseif style == 6 then
            local cap_h = bh + 6
            local cap_col = scale_alpha(is_tgt and cfg.col_nptgt or cfg.col_npbrd, a_mul)
            bsx.draw.rect(bx - 3, bar_y - 3, 3, cap_h, cap_col, true)
            bsx.draw.rect(bx + bw, bar_y - 3, 3, cap_h, cap_col, true)
        end

        local frame_col = is_tgt and cfg.col_nptgt or (is_ag and cfg.col_npag or cfg.col_npbrd)
        local thick = is_tgt and math.max(1.5, brd + 0.8) or brd
        if thick >= 0.4 then
            bsx.draw.rect(bx, bar_y, bw, bh, scale_alpha(frame_col, a_mul), false, thick)
        elseif is_tgt then
            bsx.draw.rect(bx, bar_y, bw, bh, scale_alpha(cfg.col_nptgt, a_mul * 0.9), false, 1.2)
        end
    end

    -- Stance / Groggy Bar
    local bot_bottom_y = bar_y + eff_bh + brd
    if has_stance then
        local sy = bot_bottom_y + (show_bar and 2.0 or 0.0)
        bsx.draw.rect(bx, sy, bw, st_h, scale_alpha(cfg.col_npbg, a_mul * 0.92), true)
        local sfrac
        if st.groggy then
            sfrac = 1.0
        elseif st.stance_ok and st.stance_max and st.stance_max > 0 then
            sfrac = clamp(st.stance_frac or 0.0, 0.0, 1.0)
        else
            sfrac = clamp((st.groggy_stacks or 0) / math.max(1, st.groggy_max_stacks or 1), 0.0, 1.0)
        end
        local scol = st.groggy
            and lerp_rgba(cfg.col_npstance, "#FFFFFFFF", 0.35 + 0.25 * math.sin((now or 0) * 10.0), a_mul)
            or scale_alpha(cfg.col_npstance, a_mul)
        local sw = bw * sfrac
        if sw >= 1.0 then
            bsx.draw.rect(bx, sy, sw, st_h, scol, true)
        end
        if brd >= 0.5 then
            bsx.draw.rect(bx, sy, bw, st_h, scale_alpha(cfg.col_npbrd, a_mul * 0.85), false, math.min(1.0, brd))
        end
        bot_bottom_y = sy + st_h
    end

    local hptxt = show_hp_txt and T.format_hp_text(cfg, st.hp_cur, st.hp_max, st.stat_ok) or ""
    local hm = (#hptxt > 0) and measure_cached(hptxt, hscale, hfont) or nil

    -- Nameplate Title
    local name_top_y = bar_y - brd
    if has_name then
        local nx
        if cfg.np_name_align == 2 or cfg.np_name_pos == 3 then
            nx = bx + 4
        elseif cfg.np_name_align == 3 then
            nx = bx + bw - nm.w - 4
        else
            nx = cx - nm.w * 0.5
        end
        local ny
        if cfg.np_name_pos == 1 or not show_bar then
            ny = bar_y - brd - cfg.np_name_gap - nm.h
            if hm and cfg.np_hp_pos == 3 then
                local hp_left = bx + bw - hm.w
                if (nx + nm.w + 8) > hp_left then
                    if cfg.np_name_align == 1 and (nm.w + 8 + hm.w) <= bw then
                        nx = bx
                    else
                        ny = (bar_y - brd - hm.h - 2) - nm.h - 3
                    end
                end
            end
            name_top_y = ny - (cfg.np_name_bg and 3 or 0)
        elseif cfg.np_name_pos == 2 then
            ny = bot_bottom_y + cfg.np_name_gap
            bot_bottom_y = ny + nm.h + (cfg.np_name_bg and 3 or 0)
        else
            ny = bar_y + (eff_bh - nm.h) * 0.5
        end
        if cfg.np_name_bg and style ~= 2 and (cfg.np_name_pos ~= 3 or not show_bar) then
            bsx.draw.rect(nx - 6, ny - 2, nm.w + 12, nm.h + 4, scale_alpha(cfg.col_npbackdrop, a_mul), true)
        end
        bsx.draw.text(nx, ny, label, scale_alpha(cfg.col_npname, a_mul), nscale, nfont, outline)
    end

    -- HP Text
    if hm then
        local hx, hy
        if cfg.np_hp_pos == 1 and show_bar then
            hx = cx - hm.w * 0.5
            hy = bar_y + (eff_bh - hm.h) * 0.5
        elseif cfg.np_hp_pos == 2 and show_bar then
            hx = bx + bw - hm.w - 5
            hy = bar_y + (eff_bh - hm.h) * 0.5
        elseif cfg.np_hp_pos == 3 then
            hx = bx + bw - hm.w
            hy = bar_y - brd - hm.h - 2
            name_top_y = math.min(name_top_y, hy)
        elseif cfg.np_hp_pos == 4 and show_bar then
            hx = bx + bw + 8
            hy = bar_y + (eff_bh - hm.h) * 0.5
        else
            hx = cx - hm.w * 0.5
            hy = bot_bottom_y + 3
            bot_bottom_y = hy + hm.h
        end
        bsx.draw.text(hx, hy, hptxt, scale_alpha(cfg.col_nptext, a_mul), hscale, hfont, outline)
    end

    if show_debuffs then
        T.draw_debuff_strip(cfg, st.buffs, bw, bx, bar_y, math.max(14, eff_bh), name_top_y, bot_bottom_y, outline, dfont, dscale, cfg.np_debuff_gap, a_mul, measure_cached)
    end
end

local function refresh_viewport_and_state(now)
    last_ui_t = now
    local vw_n, vh_n = 0, 0
    if bsx.ui and bsx.ui.mouse then
        local ok_m, ms = pcall(bsx.ui.mouse)
        if ok_m and type(ms) == "table" and ms.viewport_w and ms.viewport_w > 0 and ms.viewport_h and ms.viewport_h > 0 then
            vw_n, vh_n = ms.viewport_w, ms.viewport_h
        end
    end
    if vw_n <= 0 or vh_n <= 0 then
        local sys = bsx.system and bsx.system.info and bsx.system.info() or nil
        if sys and sys.viewport_w and sys.viewport_w > 0 and sys.viewport_h and sys.viewport_h > 0 then
            vw_n, vh_n = sys.viewport_w, sys.viewport_h
        end
    end
    if vw_n > 0 and vh_n > 0 then
        cached_vw, cached_vh = vw_n, vh_n
    end
    cached_ps = game.player_state and game.player_state() or nil
    if cached_ps and cached_ps.world_ready == true then
        in_world = true
    elseif game.player_state then
        in_world = false
    end
end

-- High-Hz Per-Frame Draw Loop
bsx.on("frame", function()
    local t_start = os.clock()
    local now = t_start
    local dt = clamp(now - last_frame_t, 0.001, 0.1)
    last_frame_t = now
    bsx.draw.clear()

    local ui_poll_sec = (cached_ps and cached_ps.world_ready) and 0.05 or 0.25
    if (now - last_ui_t) >= ui_poll_sec then
        refresh_viewport_and_state(now)
    end
    local vw, vh = cached_vw, cached_vh
    local cx, cy = vw * 0.5, vh * 0.5
    local ps = cached_ps
    -- game.ui.state() reads 6 lock-free atomics (~2ns); check every frame for instant map/menu hide
    local ui_st = nil
    if game.ui and game.ui.state then
        local ok_u, ures = pcall(game.ui.state)
        if ok_u and type(ures) == "table" then ui_st = ures end
    end

    local map_open = ((ui_st and ui_st.world_map_open) or (ps and ps.world_map_open)) == true
    local menu_open = ((ui_st and (ui_st.menu_open or ui_st.main_menu_open)) or (ps and (ps.menu_open or ps.main_menu_open))) == true
    local in_cutscene = (ps and (ps.in_movie or ps.in_cutscene)) == true
    local world_ready = in_world and (ps ~= nil and ps.world_ready == true)
    local hide_for_ui = (cfg.np_hide_map and map_open) or (cfg.np_hide_menus and menu_open) or (cfg.np_hide_cutscenes and in_cutscene)
    local suppress_plates = (not world_ready) or hide_for_ui
    local suppress_fct = (not world_ready) or (cfg.fct_hide_map and hide_for_ui)

    diag.map_open, diag.menu_open, diag.cutscene = map_open, menu_open, in_cutscene
    diag.suppressed = suppress_plates
    diag.menu_scale = (ui_st and ui_st.menu_time_scale) or (ps and ps.menu_time_scale) or 1.0

    -- Read single-frame camera pose once for all nameplates + 3D floaters
    local allow_plates = cfg.np_enabled and not hide_for_ui and world_ready
    local need_cam = allow_plates or (cfg.fct_enabled and cfg.fct_style == 1 and not suppress_fct and #floaters > 0)
    local cam, cam_err = nil, nil
    if need_cam then
        cam, cam_err = make_cam_proj(vw, vh)
    end

    -- 1) Live World Actors & Full-Hz Nameplates
    if allow_plates then
        local tgt = game.world and game.world.target and game.world.target() or nil
        local tgt_key = (tgt and tgt.actor_key) or 0
        if tgt_key ~= last_tgt_key then
            last_tgt_key = tgt_key
            if (now - last_poll_t) >= 0.04 then last_poll_t = -10.0 end
        end
        diag.tgt_key = tgt_key

        local need_poll = ((now - last_poll_t) >= 0.15)
        if need_poll then
            local actors = game.actors and game.actors(256) or nil
            if actors then
                if not world_ready then
                    world_ready = true
                    suppress_plates = hide_for_ui
                    suppress_fct = cfg.fct_hide_map and hide_for_ui
                    diag.suppressed = suppress_plates
                end
                local ppos = game.player_position and game.player_position() or nil
                local px, py, pz = ppos and ppos.x or nil, ppos and ppos.y or nil, ppos and ppos.z or nil
                local pk = cached_pk
                local pfac = (ps and ps.faction) or cached_pfac
                for i = 1, #actors do
                    if actors[i].controlled then
                        pk = actors[i].key or 0
                        pfac = pfac or actors[i].faction
                        if not px and actors[i].x then px, py, pz = actors[i].x, actors[i].y, actors[i].z end
                        break
                    end
                end
                cached_pk, cached_pfac = pk, pfac
                last_poll_t = now
                poll_candidates(now, actors, pk, pfac, px, py, pz, tgt_key)
            else
                active_cands, active_key_set = {}, {}
                diag.cands, diag.shown = 0, 0
                last_poll_t = now
            end
        elseif #active_cands > 0 then
            -- Full-Hz fast path: game.actors(128) is already nearest-first from Kliff (slot 0 = Kliff)
            local live_list = game.actors and game.actors(128) or nil
            if not live_list then
                active_cands, active_key_set = {}, {}
                diag.cands = 0
                last_poll_t = -10.0
            else
                local by_key = {}
                for i = 1, #live_list do
                    local a = live_list[i]
                    if a and a.key then by_key[a.key] = a end
                end
                local missing_any = false
                for i = 1, #active_cands do
                    if not by_key[active_cands[i].key] then
                        missing_any = true
                        break
                    end
                end
                if missing_any and game.actors then
                    local full_list = game.actors(256)
                    if full_list then
                        for i = 1, #full_list do
                            local a = full_list[i]
                            if a and a.key then by_key[a.key] = a end
                        end
                    end
                end
                for i = 1, #active_cands do
                    local st = active_cands[i]
                    local live = by_key[st.key]
                    if live then
                        st.missing = false
                        if live.dead then
                            st.dead = true
                        else
                            if live.x then st.wx, st.wy, st.wz = live.x, live.y, live.z end
                            if live.distance then st.dist = live.distance end
                        end
                    else
                        st.missing = true
                        last_poll_t = -10.0
                    end
                    st.targeted = (st.key == tgt_key and tgt_key ~= 0)
                    if not st.dead and not st.missing then
                        refresh_actor_hp_and_stance(st, now)
                    end
                end
                -- Stagger secondary metadata (buffs + is_groggy) onto non-poll frames at ~4 Hz
                if (now - last_meta_t) >= 0.25 then
                    last_meta_t = now
                    refresh_secondary_meta()
                end
            end
        end

        local shown_cnt, cam_status = 0, cam and "ok" or (cam_err and trim_text(cam_err, 22) or "ok")
        local smooth_k = cfg.np_smooth and (1.0 - math.exp(-48.0 * dt)) or 1.0
        for i = 1, #active_cands do
            local st = active_cands[i]
            if not st.dead and not st.missing and st.wx then
                if not cfg.np_smooth or not st.swx then
                    st.swx, st.swy, st.swz = st.wx, st.wy, st.wz
                else
                    local jx, jy, jz = st.wx - st.swx, st.wy - st.swy, st.wz - st.swz
                    if (jx * jx + jy * jy + jz * jz) > 0.1225 then
                        st.swx, st.swy, st.swz = st.wx, st.wy, st.wz
                    else
                        st.swx = st.swx + jx * smooth_k
                        st.swy = st.swy + jy * smooth_k
                        st.swz = st.swz + jz * smooth_k
                    end
                end
                local head_y = st.swy + cfg.np_head_offset
                local sx, sy, _, on_screen, perr = project_point(cam, st.swx, head_y, st.swz)
                if sx and on_screen then
                    local sc = cfg.np_dist_scale and clamp(14.0 / math.max(8.0, st.dist or 14.0), 0.72, 1.25) or 1.0
                    if st.trail_frac > (st.hp_frac or 1.0) and (now - st.last_dmg_t) > 0.35 then
                        st.trail_frac = math.max(st.hp_frac or 1.0, st.trail_frac - dt * 0.45)
                    end
                    local op_mul = st.targeted and 1.0 or cfg.np_non_target_opacity
                    if cfg.np_dist_fade and st.dist and st.dist > cfg.np_max_dist * 0.70 then
                        local ft = (st.dist - cfg.np_max_dist * 0.70) / math.max(1.0, cfg.np_max_dist * 0.30)
                        op_mul = op_mul * clamp(1.0 - ft * 0.65, 0.28, 1.0)
                    end
                    local orig_name = st.name
                    if cfg.np_filter == 4 then
                        st.name = string.format("%s [%s f=%s a=%s]", orig_name, st.kind, tostring(st.fac), tostring(st.ag_code))
                    end
                    draw_nameplate(sx, sy, cfg.np_width * sc, cfg.np_height * sc, sc, st, op_mul, now)
                    st.name = orig_name
                    shown_cnt = shown_cnt + 1
                elseif perr then
                    cam_status = trim_text(perr, 22)
                end
            end
        end
        diag.shown = shown_cnt
        diag.cam = string.format("%s %dx%d", cam_status, vw, vh)
    else
        if not world_ready then
            active_cands, active_key_set = {}, {}
            diag.cands = 0
        end
        diag.world = world_ready
        diag.shown = 0
        diag.cam = (not world_ready) and "loading" or (hide_for_ui and "suppressed(map/menu)" or "plates off")
    end

    -- 2) Multi-State Live Preview Plates (normal + targeted groggy with debuffs + low-HP)
    if cfg.np_preview then
        local px_s = vw * (cfg.np_prev_x / 100.0)
        local py_s = vh * (cfg.np_prev_y / 100.0)
        local wave = 0.55 + 0.12 * math.sin(now * 1.4)
        local gap = math.max(62, cfg.np_height + cfg.np_stance_height + 48)
        local p_buffs = cfg.np_show_debuffs and {
            { text = L("preview.burn"), col = "#E84A1EFF" },
            { text = L("preview.stun"), col = "#E8A618FF" },
        } or nil
        draw_nameplate(px_s, py_s - gap, cfg.np_width, cfg.np_height, 1.0, {
            name = L("preview.scout"), dist = 18, hp_cur = 15400, hp_max = 18000, hp_frac = 0.85,
            trail_frac = 0.85, stat_ok = true, hostile = true, aggro = false, targeted = false,
            stance_ok = true, stance_max = 100, stance_frac = 0.68,
        }, cfg.np_non_target_opacity, now)
        draw_nameplate(px_s, py_s, cfg.np_width, cfg.np_height, 1.0, {
            name = L("preview.sentinel"), dist = 9, hp_cur = math.floor(18500000 * wave), hp_max = 18500000,
            hp_frac = wave, trail_frac = math.min(1.0, wave + 0.11), stat_ok = true,
            hostile = true, aggro = true, targeted = true, buffs = p_buffs,
            stance_ok = true, stance_max = 100, stance_frac = 1.0, groggy = true,
        }, 1.0, now)
        draw_nameplate(px_s, py_s + gap, cfg.np_width, cfg.np_height, 1.0, {
            name = L("preview.warden"), dist = 14, hp_cur = 4120, hp_max = 20000,
            hp_frac = 0.21, trail_frac = 0.34, stat_ok = true,
            hostile = true, aggro = true, targeted = false,
            stance_ok = true, stance_max = 100, stance_frac = 0.28,
        }, cfg.np_non_target_opacity, now)
    end

    -- 3) Floating Combat Text
    if cfg.fct_enabled and cfg.fct_style ~= 6 and not suppress_fct then
        local font_name = FONT_NAMES[cfg.fct_font] or "impact"
        local text_style = OUTLINE_NAMES[cfg.fct_outline] or "shadow"
        local alive = {}
        for i = 1, #floaters do
            local f = floaters[i]
            local age = now - f.t0
            if age < cfg.fct_dur then
                alive[#alive + 1] = f
                local p = clamp(age / cfg.fct_dur, 0.0, 1.0)
                local alpha = (p > 0.68) and (1.0 - (p - 0.68) / 0.32) or 1.0
                local base_col = (f.kind == "heal") and cfg.col_heal or ((f.kind == "in") and cfg.col_in or (f.crit and cfg.col_crit or cfg.col_out))
                local pop = (f.crit and age < 0.18) and (1.35 - age * 1.6) or 1.0
                local fscale = clamp(cfg.fct_scale * (f.crit and 1.32 or 1.0) * pop, 0.65, 3.8)
                local sx, sy = cx + f.jx, cy - p * 165

                if cfg.fct_style == 1 and f.wx then
                    local psx, psy, _, pon = project_point(cam, f.wx, f.wy + p * 1.4, f.wz)
                    if psx and pon then sx, sy = psx + f.jx * 0.6, psy end
                elseif cfg.fct_style == 3 then
                    sx = (f.kind == "in") and (cx - 210) or ((f.kind == "heal") and (cx - 110) or (cx + 185))
                    sy = cy + 60 - p * 210
                elseif cfg.fct_style == 4 then
                    local rad = 40 + p * 170
                    sx, sy = cx + math.cos(f.ang) * rad, cy + math.sin(f.ang) * rad
                elseif cfg.fct_style == 5 then
                    sx, sy = cx + f.jx * 0.7, cy - 35 - p * 155
                else
                    local arc = math.sin(p * math.pi)
                    if f.kind == "in" then sx, sy = cx - 175 - arc * 58 + f.jx * 0.4, cy - 20 + p * 145
                    elseif f.kind == "heal" then sx, sy = cx - 80 - f.jx * 0.4, cy + 35 - p * 140
                    else sx, sy = cx + 150 + arc * 78 + f.jx * 0.5, cy + 45 - p * 195 end
                end

                local fm = measure_cached(f.text, fscale, font_name)
                bsx.draw.text(sx - fm.w * 0.5, sy, f.text, scale_alpha(base_col, alpha), fscale, font_name, text_style)
            end
        end
        floaters = alive

        if cfg.fct_style == 5 and combo_total > 0 and (now - combo_ts) <= 2.8 then
            local c_age = now - combo_ts
            local ca = (c_age > 2.0) and (1.0 - (c_age - 2.0) / 0.8) or 1.0
            local cscale = clamp(cfg.fct_scale * (c_age < 0.14 and 1.45 or 1.25), 0.8, 3.5)
            bsx.draw.text(cx + 155, cy - 34, L("fct.combo", { total = fmt_num(combo_total) }), scale_alpha(cfg.col_crit, ca), cscale, font_name, text_style)
        end
    end

    diag.frame_ms = (os.clock() - t_start) * 1000.0
end)

local function update_hud_and_diag()
    local now = os.clock()
    local end_t = in_fight and now or ((last_activity > fight_start) and last_activity or fight_start)
    local elapsed = (fight_start > 0 and end_t > fight_start) and math.max(0.1, end_t - fight_start) or 0.0
    local dps = elapsed > 0 and (fight_dmg_out / elapsed) or 0.0
    local dps5 = in_fight and rolling_5s_dps(now) or 0.0
    local l1 = L("hud.line1", {
        state = in_fight and L("hud.state_combat") or L("hud.state_idle"),
        dps = fmt_num(dps),
        dps5 = fmt_num(dps5),
        sec = string.format("%.1f", elapsed),
    })
    local l2 = L("hud.line2", {
        dmg = fmt_num(dmg_out),
        peak = fmt_num(peak_hit),
        hits = hits_out,
        kills = kills,
    })
    ui_refs.hud:set_text(ui_refs.hud_l1, trim_text(l1, 125))
    ui_refs.hud:set_text(ui_refs.hud_l2, trim_text(l2, 125))
    ui_refs.panel:set_text(ui_refs.panel_summary, trim_text(L("hud.summary_live", {
        line1 = l1,
        heavy = heavy_out,
        taken = fmt_num(dmg_in),
    }), 125))

    local dl1 = L("diag.line1", {
        world = diag.world and "Y" or "N",
        actors = diag.total_actors,
        near = diag.near,
        cands = diag.cands,
        shown = diag.shown,
        ms = string.format("%.2f", diag.frame_ms),
        cam = diag.cam,
    })
    local dl2 = L("diag.line2", {
        ok = diag.stats_ok,
        fail = diag.stats_fail,
        stance = tostring(stance_stat_id or "groggy"),
        pfac = diag.pfac,
        tgt = diag.tgt_key,
        err = diag.last_err,
    })
    local dl3 = L("diag.line3", {
        map = diag.map_open and "OPEN" or "N",
        menu = diag.menu_open and "OPEN" or "N",
        cut = diag.cutscene and "Y" or "N",
        scale = string.format("%.2f", diag.menu_scale),
        sup = diag.suppressed and "YES" or "N",
    })
    ui_refs.panel:set_text(ui_refs.diag_l1, trim_text(dl1, 125))
    ui_refs.panel:set_text(ui_refs.diag_l2, trim_text(dl2, 125))
    ui_refs.panel:set_text(ui_refs.diag_l3, trim_text(dl3, 125))
    ui_refs.panel:set_text(ui_refs.diag_l4, trim_text(L("diag.line4", { near = tostring(diag.near_dbg or "--") }), 125))
end

bsx.every(250, update_hud_and_diag)

bsx.on("language_changed", function()
    text_metrics_cache = {}
    text_metrics_count = 0
    if ui_refs and ui_refs.rebuild then
        ui_refs.rebuild()
        sync_excl_ui()
        refresh_near_ui()
        update_hud_and_diag()
    end
end)
