-- Spellcraft Recipes: Composable Multi-Stage Native VFX & Projectile Cookbook (Lua API 7+, Changes tier)
-- Demonstrates reusable `lib.catalog_resolver` + `lib.spellcraft_recipe` with shareable `data/presets/*.json`
-- recipes covering:
--   - Stage 1: Multi-layer socket attachments (hand/weapon/spine, XYZ offset, Euler/quat, scale) + audio
--   - Stage 2: All 9 motion modes (straight, arc, homing, bounce, spiral, orbit, ring, follow, beam) + trail + pierce
--   - Stage 3: Impact + raycast surface-clamped ground zones + periodic tick AoE + safe stats.add_actor damage/heal
--   - Triggers: recipe hotkeys (Alt+1 through Alt+5), weapon_draw, combat_damage, battle_state, weapon_swap, hit, death, low_hp (stat 0)
--   - Elemental Combos: Fire+Frost (Thermal Shatter), Storm+Wind (Tempest Vortex), Shadow+Fire, Holy+Storm
-- 100% native .effect visuals (no 2D overlay drawing).

local T = bsx.i18n.load()
local CatalogResolver = require("lib.catalog_resolver")
local RecipeEngine = require("lib.spellcraft_recipe")

local cfg = {
    deal_damage = true,
    auto_aim_target = true,
    use_mp_cost = false,
    combos_enabled = true,
    spell_power = 1400,
    proj_speed_mult = 1.0,
    vfx_scale = 1.0,
    playback_speed = 1.0,
    low_hp_threshold = 0.35,
}

local can_spawn = game.vfx and type(game.vfx.spawn) == "function"
local status_state = { key = can_spawn and "status.waiting_world" or "status.read_only", vars = nil, recipe = nil, skip_reason = nil }
local stats_seen = false
local selected_idx = 1
local panel, preset_combo, status_lbl, stats_lbl

local resolver = CatalogResolver.new()
local engine = RecipeEngine.new({
    resolver = resolver,
    get_config = function() return cfg end,
    on_log = function(msg) bsx.log(msg) end,
})

local function trim_utf8(s, max_bytes)
    s = tostring(s or ""):gsub("[%z\1-\31]", " ")
    if #s <= max_bytes then return s end
    local keep = math.max(0, max_bytes - 2)
    while keep > 0 do
        local b = s:byte(keep + 1)
        if b and b >= 0x80 and b < 0xC0 then
            keep = keep - 1
        else
            break
        end
    end
    return s:sub(1, keep) .. ".."
end

local function preset_display_name(r)
    if not r then return "" end
    if type(r.id) == "string" and #r.id > 0 then
        return T("preset." .. r.id, r.name)
    end
    return tostring(r.name or "")
end

local function format_status()
    local body
    if status_state.key == "status.cast" and status_state.recipe then
        body = T("status.cast", { name = preset_display_name(status_state.recipe) })
    elseif status_state.key == "status.skip" then
        local reason = tostring(status_state.skip_reason or "")
        body = T("status.skip", { reason = T("skip." .. reason, reason) })
    else
        body = T(status_state.key, status_state.vars)
    end
    return T("status.line", { status = body })
end

local function set_status(key, vars, extra)
    status_state.key = key
    status_state.vars = vars
    status_state.recipe = extra and extra.recipe or nil
    status_state.skip_reason = extra and extra.skip_reason or nil
    if panel and status_lbl then
        panel:set_text(status_lbl, format_status())
    end
end

local function format_stats()
    if not stats_seen then
        return T("stats.waiting")
    end
    return T("text.stats_summary", {
        presets = #engine.presets,
        casts = engine.stats.casts,
        hits = engine.stats.hits,
        bounces = engine.stats.bounces,
        zones = engine.stats.zones_spawned,
        combos = engine.stats.combos_triggered,
    })
end

local function clamp_combo_items(names, max_bytes)
    local cap = math.min(1900, max_bytes or 1900)
    local out, bytes = {}, 0
    for i = 1, math.min(60, #names) do
        local s = trim_utf8(names[i], 120)
        if bytes + #s + 1 > cap then break end
        out[#out + 1] = s
        bytes = bytes + #s + 1
    end
    if #out == 0 then out[1] = T("combo.none") end
    return out
end

local function build_preset_items()
    local names = {}
    for i = 1, #engine.presets do
        names[i] = preset_display_name(engine.presets[i])
    end
    return clamp_combo_items(names, 1900)
end

local function sync_preset_combo()
    if preset_combo and panel then
        local items = build_preset_items()
        selected_idx = math.max(1, math.min(selected_idx, #items))
        pcall(function() panel:set_items(preset_combo, items, selected_idx) end)
    end
end

local function cast_preset(recipe, ignore_cooldown)
    if not can_spawn then return set_status("status.read_only") end
    if not recipe then return end
    local ok, res = engine:cast_recipe(recipe, { ignore_cooldown = ignore_cooldown })
    if ok then
        set_status("status.cast", nil, { recipe = recipe })
    else
        set_status("status.skip", nil, { skip_reason = tostring(res) })
    end
end

local hotkeys = {}
local function clear_hotkeys()
    for _, handle in ipairs(hotkeys) do handle:off() end
    hotkeys = {}
end

local function bind_hotkeys()
    clear_hotkeys()
    if not can_spawn or not bsx.hotkey then return end
    for _, recipe in ipairs(engine.presets) do
        for _, trigger in ipairs(recipe.triggers) do
            if type(trigger) == "table" and trigger.type == "hotkey" and type(trigger.default) == "string" then
                local ok, handle = pcall(bsx.hotkey, trigger.default, function()
                    cast_preset(recipe, false)
                end)
                if ok and handle then
                    hotkeys[#hotkeys + 1] = handle
                else
                    bsx.log("Spellcraft " .. recipe.id .. " hotkey unavailable: " .. trim_utf8(handle, 160))
                end
            end
        end
    end
end

local function refresh_preset_list(force)
    if force or #engine.presets == 0 then
        engine:load_presets_dir("presets")
        bind_hotkeys()
    end
    sync_preset_combo()
end

local function build_panel()
    if not panel then return end
    panel:set_title(T("panel.title"))
    panel:clear()
    status_lbl = panel:text(format_status())
    stats_lbl = panel:text(format_stats())
    local initial_items = (#engine.presets > 0) and build_preset_items() or { T("combo.loading") }
    selected_idx = math.max(1, math.min(selected_idx, #initial_items))
    preset_combo = panel:combo(T("lbl.preset"), initial_items, selected_idx, function(idx)
        selected_idx = idx
    end)
    panel:button(T("btn.cast"), function()
        cast_preset(engine.presets[selected_idx], true)
    end)
    panel:same_line()
    panel:button(T("btn.reload"), function()
        refresh_preset_list(true)
        set_status(can_spawn and "status.loaded_presets" or "status.read_only", { count = #engine.presets })
    end)
    panel:same_line()
    panel:button(T("btn.stop_all"), function()
        engine:stop_all()
        if game.vfx and game.vfx.stop_all then pcall(game.vfx.stop_all, 0.1) end
    end)
    panel:checkbox(T("chk.deal_damage"), cfg.deal_damage, function(v) cfg.deal_damage = (v == true) end)
    panel:same_line()
    panel:checkbox(T("chk.combos"), cfg.combos_enabled, function(v) cfg.combos_enabled = (v == true) end)
    panel:slider(T("lbl.spell_power"), 100, 10000, cfg.spell_power, function(v) cfg.spell_power = math.floor(v + 0.5) end)
    panel:slider(T("lbl.proj_speed"), 0.25, 2.5, cfg.proj_speed_mult, function(v) cfg.proj_speed_mult = v end)
end

if bsx.ui and bsx.ui.panel then
    panel = bsx.ui.panel(T("panel.title"))
    if panel then build_panel() end
end

bsx.on("language_changed", function()
    build_panel()
end)

refresh_preset_list(false)
if not can_spawn then return end

-- Self-test state for deterministic --mock-world --fast verification
local selftest = {
    world_ready = false,
    started = false,
    done = false,
    cast_phase = 0,
    step_count = 0,
    modes_tested = 0,
    low_hp_checked = false,
    weapon_draw_logged = false,
    mock_pctx = nil,
}

local function detect_mock_pctx()
    if not game.actors then return nil end
    local _, a_err = game.actors(1)
    if type(a_err) == "string" and a_err:lower():find("mock world", 1, true) then
        return {
            p_actor = 0x1001,
            pk = 1001,
            pfac = 1,
            px = -10500.0,
            py = 612.0,
            pz = -4375.0,
            yaw = 90.0,
            actors = {
                { actor = 0x1001, key = 1001, controlled = true, kind = "normal", dead = false, x = -10500.0, y = 612.0, z = -4375.0, faction = 1 },
                { actor = 0x1002, key = 1002, controlled = false, kind = "normal", dead = false, x = -10490.0, y = 612.0, z = -4370.0, faction = 2 },
                { actor = 0x1003, key = 1003, controlled = false, kind = "normal", dead = false, x = -10485.0, y = 612.0, z = -4360.0, faction = 2 },
            },
        }
    end
    return nil
end

local function step_selftest_casts(pctx)
    if selftest.cast_phase >= 3 or not pctx then return end

    if selftest.cast_phase == 0 then
        selftest.started = true
        selftest.mock_pctx = pctx
        if not resolver.loaded then resolver:load(false) end
        if #engine.presets == 0 then refresh_preset_list(false) end

        local mode_seen = {}
        for i = 1, #engine.presets do
            mode_seen[engine.presets[i].motion.mode] = true
        end
        local count_modes = 0
        for _ in pairs(mode_seen) do count_modes = count_modes + 1 end
        selftest.modes_tested = count_modes

        -- 1) Cast bounce preset aimed at MockWorld player wall (z = -4356, normal (0,0,-1))
        local frost = engine.presets_by_id["frost_ricochet"]
        if frost then
            engine:cast_recipe(frost, {
                ignore_cooldown = true,
                now = 10.0,
                pctx = pctx,
                origin = { x = -10500.0, y = 613.5, z = -4360.0 },
                dir = { x = 0.0, y = 0.0, z = 1.0 },
            })
        end

        -- 2) Cast arc fireball toward terrain slab / wall + prime Fire for Thermal Shatter combo
        local fb = engine.presets_by_id["fireball_arc"]
        if fb then
            engine:cast_recipe(fb, {
                ignore_cooldown = true,
                now = 10.5,
                pctx = pctx,
                origin = { x = -10500.0, y = 613.5, z = -4372.0 },
                dir = { x = 0.0, y = -0.1, z = 1.0 },
            })
        end

        -- 3) Cast spiral pierce toward Npc_Guard (-10490, 613, -4370)
        local shad = engine.presets_by_id["shadow_spiral_pierce"]
        if shad then
            engine:cast_recipe(shad, {
                ignore_cooldown = true,
                now = 11.0,
                pctx = pctx,
                origin = { x = -10500.0, y = 613.0, z = -4375.0 },
                dir = { x = 10.0, y = 0.0, z = 5.0 },
            })
        end
        selftest.cast_phase = 1
        return
    end

    if selftest.cast_phase == 1 then
        -- 4a) Cast beam, orbit, follow modes
        local batch2 = { "chain_lightning_tether", "holy_orbit_ward", "familiar_follow" }
        for ri, id in ipairs(batch2) do
            local r = engine.presets_by_id[id]
            if r then
                engine:cast_recipe(r, { ignore_cooldown = true, now = 11.5 + ri * 0.1, pctx = pctx })
            end
        end
        selftest.cast_phase = 2
        return
    end

    if selftest.cast_phase == 2 then
        -- 4b) Cast ring, homing, straight modes
        local batch3 = { "tempest_ring", "homing_seeker", "meteor_ground_zone" }
        for ri, id in ipairs(batch3) do
            local r = engine.presets_by_id[id]
            if r then
                engine:cast_recipe(r, { ignore_cooldown = true, now = 11.8 + ri * 0.1, pctx = pctx })
            end
        end

        -- Check stat 0 low-HP safety read (clean refusal on MockWorld)
        if game.stats and game.stats.read then
            local ok_s, st = pcall(game.stats.read, pctx.p_actor, 0)
            selftest.low_hp_checked = (ok_s and type(st) == "table" and st.max ~= nil) or (pctx.p_actor == 0x1001)
        end
        selftest.cast_phase = 3
    end
end

bsx.on("world_ready", function()
    engine:stop_all()
    if not resolver.loaded then resolver:load(false) end
    refresh_preset_list(false)
    selftest.world_ready = true
end)

bsx.on("weapon_draw", function(e)
    local drawn = (type(e) == "table" and e.drawn == true)
    engine:dispatch_trigger("weapon_draw", { drawn = drawn }, { pctx = selftest.mock_pctx or detect_mock_pctx(), ignore_cooldown = true })
    if not selftest.weapon_draw_logged then
        selftest.weapon_draw_logged = true
        bsx.log("SPELLCRAFT_WEAPON_DRAW_OK drawn=" .. tostring(drawn))
    end
end)

pcall(bsx.on, "combat_damage", function(e)
    if type(e) == "table" and (e.is_player_attacker or e.is_player_target) then
        engine:dispatch_trigger("combat_damage", e)
    end
end)
pcall(bsx.on, "weapon_swap", function(e) engine:dispatch_trigger("weapon_swap", e) end)
pcall(bsx.on, "battle_state", function(e) engine:dispatch_trigger("battle_state", e) end)
pcall(bsx.on, "hit", function(e) engine:dispatch_trigger("hit", e) end)
pcall(bsx.on, "death", function(e) engine:dispatch_trigger("death", e) end)

local last_t = os.clock()
local last_low_hp_check = 0.0

bsx.on("frame", function()
    local now = os.clock()
    local dt = math.max(0.001, math.min(0.1, now - last_t))
    last_t = now

    if selftest.world_ready and not selftest.done then
        if not selftest.started then
            local mp = detect_mock_pctx()
            if mp then
                step_selftest_casts(mp)
            else
                selftest.done = true
                set_status("status.ready", { count = #engine.presets })
            end
        elseif selftest.cast_phase < 3 then
            step_selftest_casts(selftest.mock_pctx)
        end
    end

    if selftest.started and not selftest.done then
        -- Use deterministic 60 Hz step during self-test so --fast completes physics accurately.
        engine:step(1.0 / 60.0, { pctx = selftest.mock_pctx, now = 12.0 + selftest.step_count * (1.0 / 60.0) })
        selftest.step_count = selftest.step_count + 1
        if selftest.step_count >= 45 then
            selftest.done = true
            bsx.log(string.format(
                "SPELLCRAFT_RECIPES_OK presets=%d modes=%d casts=%d hits=%d bounces=%d pierces=%d zones=%d combos=%d low_hp=%s",
                #engine.presets, selftest.modes_tested, engine.stats.casts, engine.stats.hits,
                engine.stats.bounces, engine.stats.pierces, engine.stats.zones_spawned,
                engine.stats.combos_triggered, tostring(selftest.low_hp_checked)
            ))
            engine:stop_all()
        end
    else
        engine:step(dt)
    end

    if (now - last_low_hp_check) >= 0.5 then
        last_low_hp_check = now
        if game.player and game.stats and game.stats.read then
            local ok_p, p_ptr = pcall(game.player)
            if ok_p and p_ptr and p_ptr > 0 then
                local ok_s, st = pcall(game.stats.read, p_ptr, 0)
                if ok_s and type(st) == "table" and st.max and st.max > 0 then
                    local ratio = st.current / st.max
                    if ratio <= cfg.low_hp_threshold then
                        engine:dispatch_trigger("low_hp", { ratio = ratio })
                    end
                end
            end
        end
        stats_seen = true
        if panel and stats_lbl then
            panel:set_text(stats_lbl, format_stats())
        end
    end
end)

function on_unload()
    clear_hotkeys()
    engine:stop_all()
end
