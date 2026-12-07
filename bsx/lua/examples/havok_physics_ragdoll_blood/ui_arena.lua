-- Tab 5: Test Arena & Spawner panel for havok_physics_ragdoll_blood.

local M = {}

function M.build(ctx)
    local cfg = ctx.cfg
    local P = ctx.P
    local w = ctx.w
    local arena = ctx.arena

    local function is_near_test_area_xz(pos)
        if not pos or not pos.x or not pos.z then return false end
        return math.abs(pos.x - arena.FIELD_ARRIVAL.x) <= 450.0
           and math.abs(pos.z - arena.FIELD_ARRIVAL.z) <= 450.0
    end

    local function still_routing(gen)
        return arena.route_busy and arena.route_gen == gen
    end

    local function finish_route(msg)
        arena.route_busy = false
        arena.route_msg = msg
        ctx.refresh_status()
    end

    local function send_sky_teleport()
        if not (game.world and game.world.teleport) then
            return nil, ctx.mutator_missing_msg("Teleport")
        end
        return game.world.teleport(
            arena.FIELD_ARRIVAL.x,
            arena.FIELD_ARRIVAL.y,
            arena.FIELD_ARRIVAL.z,
            nil,
            false
        )
    end

    local MAX_SETTLE_TICKS = 30
    local SETTLE_TICK_MS = 400

    local function settle_test_area(gen, tick_idx, stable_streak, last_resend_tick)
        if not still_routing(gen) then return end
        local pos = ctx.get_player_pos_safe()
        local near_xz = false
        local on_floor = false
        if pos and pos.x and pos.y and pos.z then
            local dx = pos.x - arena.FIELD_ARRIVAL.x
            local dz = pos.z - arena.FIELD_ARRIVAL.z
            near_xz = (dx * dx + dz * dz) <= (50.0 * 50.0)
            on_floor = near_xz and (pos.y >= arena.FIELD_FLOOR_MIN_Y)
        end

        if on_floor then
            stable_streak = stable_streak + 1
            if stable_streak >= 4 then
                finish_route("Arrived at Test Area. Click Return From Test Area to go back.")
                return
            end
            arena.route_msg = "Arrived at Test Area; stabilizing..."
            ctx.refresh_status()
        else
            stable_streak = 0
            local dropped = (pos and pos.y and near_xz and pos.y < arena.FIELD_FLOOR_MIN_Y)
            local should_resend = dropped or ((tick_idx - last_resend_tick) >= 2)
            if should_resend then
                local ok = send_sky_teleport()
                if ok then
                    last_resend_tick = tick_idx
                end
            end
            arena.route_msg = string.format("Teleporting to Test Area (streaming %.1fs)...", tick_idx * 0.4)
            ctx.refresh_status()
        end

        if tick_idx >= MAX_SETTLE_TICKS then
            if on_floor then
                finish_route("Arrived at Test Area. Click Return From Test Area to go back.")
            else
                finish_route("Test Area floor absent at Y=1300 (enable Crimson Live Edit test field in DMM and remount).")
            end
            return
        end

        bsx.after(SETTLE_TICK_MS, function()
            settle_test_area(gen, tick_idx + 1, stable_streak, last_resend_tick)
        end)
    end

    local function start_go_test_area()
        if not (game.world and game.world.teleport) then
            finish_route(ctx.mutator_missing_msg("Teleport"))
            return
        end
        local pos = ctx.get_player_pos_safe()
        local near_xz = is_near_test_area_xz(pos)
        local on_sky = near_xz and pos and pos.y and pos.y >= 1200.0
        if pos and pos.x and not on_sky and not arena.route_busy
           and (not arena.return_point or not near_xz) then
            arena.return_point = { x = pos.x, y = pos.y, z = pos.z }
        end
        arena.route_gen = arena.route_gen + 1
        local gen = arena.route_gen
        arena.route_busy = true
        local ok, err = send_sky_teleport()
        if not ok then
            finish_route("Teleport to Test Area failed: " .. tostring(err))
            return
        end
        arena.route_msg = "Teleporting directly to Test Area..."
        ctx.refresh_status()
        bsx.after(SETTLE_TICK_MS, function()
            settle_test_area(gen, 1, 0, 0)
        end)
    end

    local function spawn_actors_with(char_key, mode, count, dist)
        if not (game.world and game.world.spawn_actor) then
            arena.spawner_msg = ctx.mutator_missing_msg("Spawner")
            ctx.refresh_status()
            return
        end
        local ok, err = game.world.spawn_actor(char_key, {
            mode = mode,
            count = math.floor(count + 0.5),
            distance = dist,
        })
        if ok then
            arena.spawner_msg = string.format("Spawned %dx key %d (%s).", math.floor(count + 0.5), char_key, mode)
        else
            arena.spawner_msg = "Spawn error: " .. tostring(err)
        end
        ctx.refresh_status()
    end

    local prop_view_items = {}

    local function short_prefab_label(path, gimmick_key)
        local base = string.match(tostring(path or ""), "([^/\\]+)%.prefab$")
            or string.match(tostring(path or ""), "([^/\\]+)$")
            or tostring(gimmick_key or "prop")
        base = string.gsub(base, "^gimmick_breakable_", "")
        base = string.gsub(base, "^gimmick_", "")
        base = string.gsub(base, "_", " ")
        if gimmick_key then
            return ctx.clip_str(string.format("%s [#%d]", base, gimmick_key), 96)
        end
        return ctx.clip_str(base, 96)
    end

    local function build_prop_list(cat_idx)
        local cat = P.prop_categories[cat_idx] or P.prop_categories[1]
        local items = {}
        local labels = {}
        if cat.live then
            if game.world.list_destructible_props then
                local ok_call, entries, total = pcall(game.world.list_destructible_props, "", 200)
                if ok_call and type(entries) == "table" and #entries > 0 then
                    for i = 1, #entries do
                        local e = entries[i]
                        local lbl = short_prefab_label(e.prefab_path, e.gimmick_key)
                        items[#items + 1] = {
                            label = lbl,
                            target = (e.prefab_path and #e.prefab_path > 0) and e.prefab_path or e.gimmick_key,
                        }
                        labels[#labels + 1] = lbl
                    end
                    arena.prop_msg = string.format("Live Catalog: showing %d of %d destructibles.", #items, total or #items)
                else
                    arena.prop_msg = "Live Catalog: load into world to browse live gimmicks."
                end
            else
                arena.prop_msg = "Live Catalog requires updated BSX.Lua.dll."
            end
        else
            for i = 1, #cat.items do
                local it = cat.items[i]
                items[i] = { label = it.label, target = it.path }
                labels[i] = it.label
            end
        end
        prop_view_items = items
        if #labels == 0 then
            return { "(No props loaded)" }, 0
        end
        local sel = cfg.prop_item_idx
        if sel < 1 or sel > #labels then
            sel = 1
            cfg.prop_item_idx = 1
        end
        return labels, sel
    end

    local function get_aim_basis()
        local ppos = ctx.get_player_pos_safe()
        if not ppos or not ppos.x then return nil end
        local fx, fz = 0.0, 1.0
        if game.camera_position then
            local ok_cam, cpos = pcall(game.camera_position)
            if ok_cam and cpos and cpos.x and cpos.z then
                local dx = ppos.x - cpos.x
                local dz = ppos.z - cpos.z
                local len = math.sqrt(dx * dx + dz * dz)
                if len > 0.05 then
                    fx = dx / len
                    fz = dz / len
                end
            end
        end
        local rx, rz = -fz, fx
        local yaw_deg = math.deg(math.atan2(fx, fz))
        return ppos, fx, fz, rx, rz, yaw_deg
    end

    local function spawn_prop_ahead(target, label, count, scale, dist, base_spacing)
        if not (game.world and game.world.spawn_prop) then
            arena.prop_msg = ctx.mutator_missing_msg("Prop Spawner")
            ctx.refresh_status()
            return false
        end
        local n = math.max(1, math.min(16, math.floor((count or 1) + 0.5)))
        local sc = scale or 1.0
        local spacing = math.max(0.5, math.min(10.0, (base_spacing or 1.6) * sc))
        local opts = {
            count = n,
            scale = sc,
            distance = dist or 6.0,
            spacing = spacing,
        }
        local ppos, _, _, _, _, yaw_deg = get_aim_basis()
        if ppos and yaw_deg then
            opts.yaw_deg = yaw_deg
        end
        local ok, err = game.world.spawn_prop(target, opts)
        if bsx.log then
            bsx.log(string.format("havok_physics_ragdoll_blood: Spawn Prop '%s' x%d -> %s",
                tostring(label), n, ok and "ok" or tostring(err)))
        end
        if ok then
            arena.prop_msg = string.format("Spawned %dx %s (scale %.2fx).", n, tostring(label), sc)
        else
            arena.prop_msg = "Prop spawn err: " .. tostring(err)
        end
        ctx.refresh_status()
        return ok == true
    end

    local function spawn_prop_batch(title, specs)
        if not (game.world and game.world.spawn_prop) then
            arena.prop_msg = ctx.mutator_missing_msg("Prop Spawner")
            ctx.refresh_status()
            return
        end
        local ok_n = 0
        local last_err = nil
        for i = 1, #specs do
            local sp = specs[i]
            local ok, err = game.world.spawn_prop(sp.target, sp.opts)
            if ok then
                ok_n = ok_n + 1
            else
                last_err = err
            end
        end
        if bsx.log then
            bsx.log(string.format("havok_physics_ragdoll_blood: Spawn %s -> %d/%d ok (err=%s)",
                title, ok_n, #specs, tostring(last_err)))
        end
        if ok_n > 0 then
            arena.prop_msg = string.format("Spawned %s (%d/%d pieces).", title, ok_n, #specs)
        else
            arena.prop_msg = title .. " err: " .. tostring(last_err)
        end
        ctx.refresh_status()
    end

    local function spawn_crate_pyramid()
        if not (game.world and game.world.spawn_prop) then
            arena.prop_msg = ctx.mutator_missing_msg("Prop Spawner")
            ctx.refresh_status()
            return
        end
        local ppos, fx, fz, rx, rz, yaw_deg = get_aim_basis()
        if not ppos then
            arena.prop_msg = "Player position unavailable."
            ctx.refresh_status()
            return
        end
        local sc = cfg.prop_scale
        local dist = math.max(cfg.prop_distance, 5.5)
        local cx = ppos.x + fx * dist
        local cy = ppos.y
        local cz = ppos.z + fz * dist
        local step = 1.15 * sc
        local dy = 1.05 * sc
        local specs = {}
        local rows = { 4, 3, 2, 1 }
        for r = 1, #rows do
            local cols = rows[r]
            local y = cy + (r - 1) * dy
            for c = 1, cols do
                local off = (c - (cols + 1) * 0.5) * step
                specs[#specs + 1] = {
                    target = P.quick_props.crate,
                    opts = {
                        x = cx + rx * off,
                        y = y,
                        z = cz + rz * off,
                        yaw_deg = yaw_deg,
                        scale = sc,
                        count = 1,
                    },
                }
            end
        end
        spawn_prop_batch("Crate Pyramid", specs)
    end

    local function spawn_explosive_barrel_cluster()
        if not (game.world and game.world.spawn_prop) then
            arena.prop_msg = ctx.mutator_missing_msg("Prop Spawner")
            ctx.refresh_status()
            return
        end
        local ppos, fx, fz, rx, rz, yaw_deg = get_aim_basis()
        if not ppos then
            arena.prop_msg = "Player position unavailable."
            ctx.refresh_status()
            return
        end
        local sc = cfg.prop_scale
        local dist = math.max(cfg.prop_distance, 5.5)
        local cx = ppos.x + fx * dist
        local cy = ppos.y
        local cz = ppos.z + fz * dist
        local step = 1.1 * sc
        local coords = {
            { -step, 0.0 }, { 0.0, 0.0 }, { step, 0.0 },
            { -0.5 * step, step }, { 0.5 * step, step },
        }
        local specs = {}
        for i = 1, #coords do
            local lat, fwd = coords[i][1], coords[i][2]
            specs[i] = {
                target = P.quick_props.fire_barrel,
                opts = {
                    x = cx + rx * lat + fx * fwd,
                    y = cy,
                    z = cz + rz * lat + fz * fwd,
                    yaw_deg = yaw_deg,
                    scale = sc,
                    count = 1,
                },
            }
        end
        spawn_prop_batch("Explosive Barrels", specs)
    end

    local function spawn_barricade_wall()
        if not (game.world and game.world.spawn_prop) then
            arena.prop_msg = ctx.mutator_missing_msg("Prop Spawner")
            ctx.refresh_status()
            return
        end
        local ppos, fx, fz, rx, rz, yaw_deg = get_aim_basis()
        if not ppos then
            arena.prop_msg = "Player position unavailable."
            ctx.refresh_status()
            return
        end
        local sc = cfg.prop_scale
        local dist = math.max(cfg.prop_distance, 6.0)
        local cx = ppos.x + fx * dist
        local cy = ppos.y
        local cz = ppos.z + fz * dist
        local wall_step = 2.2 * sc
        local specs = {}
        for i = -1, 1 do
            specs[#specs + 1] = {
                target = P.quick_props.mantlet,
                opts = {
                    x = cx + rx * (i * wall_step),
                    y = cy,
                    z = cz + rz * (i * wall_step),
                    yaw_deg = yaw_deg,
                    scale = sc,
                    count = 1,
                },
            }
        end
        local back = 1.3 * sc
        for _, side in ipairs({ -1.1 * sc, 1.1 * sc }) do
            specs[#specs + 1] = {
                target = P.quick_props.fire_barrel,
                opts = {
                    x = cx + rx * side + fx * back,
                    y = cy,
                    z = cz + rz * side + fz * back,
                    yaw_deg = yaw_deg,
                    scale = sc,
                    count = 1,
                },
            }
        end
        spawn_prop_batch("Barricade Wall", specs)
    end

    local p5 = bsx.ui.panel("Test Arena & Spawner", {
        title = "Test Arena & Spawner",
        width = 480,
    })
    ctx.panels.p5 = p5

    w.s5 = p5:text("Pos: unread | Actors:0 Props:0 | Pacify:OFF")

    p5:section("Test Area")
    w.route_lbl = p5:text(arena.route_msg)
    p5:button("Go to Test Area", start_go_test_area)
    p5:tooltip("Teleports to sky Test Area (Y=1300; requires Crimson Live Edit test field mounted in DMM).")
    p5:same_line()
    p5:button("Return From Test Area", function()
        arena.route_gen = arena.route_gen + 1
        arena.route_busy = false
        if not (game.world and game.world.teleport) then
            arena.route_msg = ctx.mutator_missing_msg("Teleport")
            ctx.refresh_status()
            return
        end
        if not arena.return_point then
            arena.route_msg = "No saved return point yet. Click Go to Test Area first."
            ctx.refresh_status()
            return
        end
        local ok, err = game.world.teleport(arena.return_point.x, arena.return_point.y, arena.return_point.z, nil, false)
        if ok then
            arena.return_point = nil
            arena.route_msg = "Returned to where you started."
        else
            arena.route_msg = "Return failed: " .. tostring(err)
        end
        ctx.refresh_status()
    end)
    p5:tooltip("Teleports back to where you were before clicking Go to Test Area.")

    p5:section("Actor Spawner (Physics & Ragdoll Targets)")
    w.spawn_lbl = p5:text(arena.spawner_msg)
    w.sp_preset = p5:combo("Character Preset", P.spawn_preset_labels, cfg.spawn_preset_idx, function(idx)
        cfg.spawn_preset_idx = idx
    end)
    p5:tooltip("Which NPC, bandit, warrior, training dummy, or animal key to spawn.")
    w.sp_mode = p5:combo("AI / Faction Behavior", P.spawn_mode_labels, cfg.spawn_mode_idx, function(idx)
        cfg.spawn_mode_idx = idx
    end)
    p5:tooltip("Passive = attackable enemy that will not hit back.\nEnemy = hostile AI.\nFriendly = allied NPC.")
    w.sp_count = p5:slider("Spawn Count", 1.0, 4.0, cfg.spawn_count, function(v)
        cfg.spawn_count = math.floor(v + 0.5)
    end)
    p5:tooltip("How many targets to spawn side by side.\nLower: 1 target.\nHigher: up to 4 targets. Default: 1")
    w.sp_dist = p5:slider("Spawn Distance (m)", 2.0, 15.0, cfg.spawn_distance, function(v)
        cfg.spawn_distance = v
    end)
    p5:tooltip("Distance ahead of Kliff along camera view.\nLower: close melee range.\nHigher: far away. Default: 4.5m")

    p5:button("Spawn Selected Ahead", function()
        local preset = P.spawn_presets[cfg.spawn_preset_idx] or P.spawn_presets[1]
        local mode = (P.spawn_modes[cfg.spawn_mode_idx] or P.spawn_modes[1]).mode
        spawn_actors_with(preset.key, mode, cfg.spawn_count, cfg.spawn_distance)
    end)
    p5:tooltip("Spawns the chosen Character Preset with the chosen AI/Faction Mode ahead of Kliff.")
    p5:same_line()
    p5:button("Quick: Punching Bag", function()
        spawn_actors_with(54104, "passive", 1, 4.0)
    end)
    p5:tooltip("One-click spawns a non-aggressive Bleed Bandit you can hit, flinch, trip, and kill.")

    p5:button("Quick: Hostile Bandit", function()
        spawn_actors_with(54104, "enemy", 1, 5.0)
    end)
    p5:tooltip("One-click spawns a normal hostile Bleed Bandit that fights back.")
    p5:same_line()
    p5:button("Quick: Friendly Ally", function()
        spawn_actors_with(54104, "friendly", 1, 4.0)
    end)
    p5:tooltip("One-click spawns a friendly Bleed Bandit allied to Kliff.")

    p5:button("Quick: Dummy", function()
        spawn_actors_with(1002198, "passive", 1, 3.5)
    end)
    p5:tooltip("One-click spawns a neutral Training Dummy 3.5m ahead.")
    p5:same_line()
    p5:button("Remove Last", function()
        if not (game.world and game.world.spawned_actors and game.world.despawn_actor) then
            arena.spawner_msg = ctx.mutator_missing_msg("Actor Spawner")
            ctx.refresh_status()
            return
        end
        local items = game.world.spawned_actors()
        if #items == 0 then
            arena.spawner_msg = "No tracked spawned actors to remove."
            ctx.refresh_status()
            return
        end
        local last = items[#items]
        local ok, err = game.world.despawn_actor(last.summon_id ~= 0 and last.summon_id or last.actor_key)
        arena.spawner_msg = ok and ("Removed actor " .. tostring(last.actor_key)) or ("Remove err: " .. tostring(err))
        ctx.refresh_status()
    end)
    p5:tooltip("Despawns the most recently spawned test actor.")
    p5:same_line()
    p5:button("Clear All", function()
        if not (game.world and game.world.clear_spawned_actors) then
            arena.spawner_msg = ctx.mutator_missing_msg("Actor Spawner")
            ctx.refresh_status()
            return
        end
        local n, err = game.world.clear_spawned_actors()
        arena.spawner_msg = n and string.format("Cleared %d spawned actor(s).", n) or ("Clear err: " .. tostring(err))
        ctx.refresh_status()
    end)
    p5:tooltip("Logs out and despawns every tracked target spawned by this panel.")

    w.pacify_all = p5:checkbox("Pacify All Nearby Enemies (Global Non-Aggression)", cfg.pacify_all_enemies, function(v)
        cfg.pacify_all_enemies = v
        ctx.apply_all()
    end)
    p5:tooltip("Stops ALL enemies from noticing or attacking Kliff so you can test hits safely anywhere.\nVanilla: OFF")

    p5:section("Destructible Prop & Structure Spawner")
    w.prop_lbl = p5:text(arena.prop_msg)
    w.prop_cat = p5:combo("Prop Category", P.prop_category_labels, cfg.prop_cat_idx, function(idx)
        cfg.prop_cat_idx = idx
        cfg.prop_item_idx = 1
        local labels, sel = build_prop_list(idx)
        if w.prop_list then
            p5:set_items(w.prop_list, labels, sel)
        end
        ctx.refresh_status()
    end)
    p5:tooltip("Choose a curated destructible category or Live Game Catalog to browse live GimmickInfo prefabs.")

    local init_prop_labels, init_prop_sel = build_prop_list(cfg.prop_cat_idx)
    w.prop_list = p5:listbox("Prop", init_prop_labels, {
        height = 170,
        searchable = true,
        selected = init_prop_sel,
    }, function(idx)
        local item = prop_view_items[idx]
        if not item then return end
        cfg.prop_item_idx = idx
        arena.prop_msg = "Selected prop: " .. item.label
        ctx.refresh_status()
    end)
    p5:tooltip("Searchable list of destructible props and structures in the selected category.")

    w.prop_count = p5:slider("Prop Count", 1.0, 10.0, cfg.prop_count, function(v)
        cfg.prop_count = math.floor(v + 0.5)
    end)
    p5:tooltip("Number of props spawned in a row ahead of Kliff (1-10). Default: 1")
    w.prop_scale = p5:slider("Prop Scale", 0.5, 2.5, cfg.prop_scale, function(v)
        cfg.prop_scale = v
    end)
    p5:tooltip("Uniform size multiplier on spawned props and quick structures (0.5x to 2.5x). Default: 1.0")
    w.prop_dist = p5:slider("Prop Distance (m)", 2.5, 18.0, cfg.prop_distance, function(v)
        cfg.prop_distance = v
    end)
    p5:tooltip("Distance ahead of Kliff along camera view (meters). Default: 6.0m")

    p5:button("Spawn Selected Prop", function()
        local item = prop_view_items[cfg.prop_item_idx]
        if not item then
            arena.prop_msg = "No prop selected."
            ctx.refresh_status()
            return
        end
        local cat = P.prop_categories[cfg.prop_cat_idx]
        spawn_prop_ahead(item.target, item.label, cfg.prop_count, cfg.prop_scale, cfg.prop_distance,
            cat and cat.spacing or 1.6)
    end)
    p5:tooltip("Spawns the selected destructible prop ahead of Kliff with Count, Scale, and Distance above.")
    p5:same_line()
    p5:button("Remove Last Prop", function()
        if not (game.world and game.world.spawned_props and game.world.despawn_prop) then
            arena.prop_msg = ctx.mutator_missing_msg("Prop Spawner")
            ctx.refresh_status()
            return
        end
        local items = game.world.spawned_props()
        if #items == 0 then
            arena.prop_msg = "No tracked spawned props to remove."
            ctx.refresh_status()
            return
        end
        local last = items[#items]
        local key = (last.summon_id and last.summon_id ~= 0) and last.summon_id or last.actor_key
        local ok, err = game.world.despawn_prop(key)
        arena.prop_msg = ok and ("Removed prop " .. tostring(key)) or ("Remove prop err: " .. tostring(err))
        ctx.refresh_status()
    end)
    p5:tooltip("Despawns the most recently spawned destructible prop.")
    p5:same_line()
    p5:button("Clear All Props", function()
        if not (game.world and game.world.clear_spawned_props) then
            arena.prop_msg = ctx.mutator_missing_msg("Prop Spawner")
            ctx.refresh_status()
            return
        end
        local n, err = game.world.clear_spawned_props()
        arena.prop_msg = n and string.format("Cleared %d spawned prop(s).", n) or ("Clear props err: " .. tostring(err))
        ctx.refresh_status()
    end)
    p5:tooltip("Despawns every tracked destructible prop spawned by this panel.")

    p5:button("Wooden Watchtower", function()
        spawn_prop_ahead(P.quick_props.watchtower, "Wooden Watchtower", 1, cfg.prop_scale, math.max(cfg.prop_distance, 8.0))
    end)
    p5:tooltip("One-click spawns a full destructible wooden watchtower ahead of Kliff.")
    p5:same_line()
    p5:button("Crate Pyramid", spawn_crate_pyramid)
    p5:tooltip("One-click builds a stacked 10-crate (4-3-2-1) wooden pyramid ahead of Kliff.")
    p5:same_line()
    p5:button("Explosive Barrels", spawn_explosive_barrel_cluster)
    p5:tooltip("One-click spawns a tight 5-barrel explosive fire cluster for chain-reaction blasts.")

    p5:button("Siege Catapult", function()
        spawn_prop_ahead(P.quick_props.catapult, "Siege Catapult", 1, cfg.prop_scale, math.max(cfg.prop_distance, 7.5))
    end)
    p5:tooltip("One-click spawns a destructible wooden siege catapult ahead of Kliff.")
    p5:same_line()
    p5:button("Barricade Wall", spawn_barricade_wall)
    p5:tooltip("One-click builds a 3-mantlet siege barricade wall backed by 2 explosive fire barrels.")
end

function M.sync(ctx)
    local p5 = ctx.panels.p5
    local cfg = ctx.cfg
    local w = ctx.w
    if not p5 then return end
    if w.pacify_all then p5:set_value(w.pacify_all, cfg.pacify_all_enemies) end
end

return M
