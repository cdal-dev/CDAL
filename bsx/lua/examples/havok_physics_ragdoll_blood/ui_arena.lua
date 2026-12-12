-- Tab 5: Test Arena & Spawner panel for havok_physics_ragdoll_blood.

local M = {}

function M.build(ctx)
    local cfg = ctx.cfg
    local P = ctx.P
    local T = ctx.T
    local w = ctx.w
    local arena = ctx.arena

    local function is_near_test_area_xz(pos)
        if not pos or not pos.x or not pos.z then return false end
        return math.abs(pos.x - arena.FIELD_ARRIVAL.x) <= 450.0
           and math.abs(pos.z - arena.FIELD_ARRIVAL.z) <= 450.0
    end

    local function still_routing(gen)
        return ctx.rt_obs.world_ready and arena.route_busy and arena.route_gen == gen
    end

    local function finish_route(msg_or_spec)
        arena.route_busy = false
        ctx.set_arena_msg("route", msg_or_spec)
        ctx.refresh_status()
    end

    local function send_sky_teleport()
        if not (game.world and game.world.teleport) then
            return nil, ctx.mutator_missing_msg({ _key = "a.tp" })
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
                finish_route({ key = "a.arr" })
                return
            end
            ctx.set_arena_msg("route", { key = "a.stab" })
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
            ctx.set_arena_msg("route", { key = "a.strm", vars = { sec = string.format("%.1f", tick_idx * 0.4) } })
            ctx.refresh_status()
        end

        if tick_idx >= MAX_SETTLE_TICKS then
            if on_floor then
                finish_route({ key = "a.arr" })
            else
                finish_route({ key = "a.noflr" })
            end
            return
        end

        bsx.after(SETTLE_TICK_MS, function()
            settle_test_area(gen, tick_idx + 1, stable_streak, last_resend_tick)
        end)
    end

    -- teleport() only accepts a command for later execution. Keep the
    -- destination available for another attempt until we observe arrival.
    local function check_return(gen, target, tick)
        if not still_routing(gen) then return end
        local pos = ctx.get_player_pos_safe()
        if pos and pos.x and pos.y and pos.z then
            local x, y, z = pos.x - target.x, pos.y - target.y, pos.z - target.z
            if x*x + y*y + z*z <= 25 then
                arena.return_point = nil
                finish_route({ key = "a.rt_ok" })
                return
            end
        end
        if tick >= MAX_SETTLE_TICKS then
            finish_route({ key = "a.rt_timeout" })
            return
        end
        bsx.after(SETTLE_TICK_MS, function() check_return(gen, target, tick + 1) end)
    end

    local function start_go_test_area()
        if not (game.world and game.world.teleport) then
            finish_route(ctx.mutator_missing_spec({ _key = "a.tp" }))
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
            finish_route({ key = "a.tperr", vars = { err = tostring(err) } })
            return
        end
        ctx.set_arena_msg("route", { key = "a.tpgo" })
        ctx.refresh_status()
        bsx.after(SETTLE_TICK_MS, function()
            settle_test_area(gen, 1, 0, 0)
        end)
    end

    local function spawn_actors_with(char_key, mode, count, dist)
        if not (game.world and game.world.spawn_actor) then
            ctx.set_arena_msg("spawner", ctx.mutator_missing_spec({ _key = "a.spw" }))
            ctx.refresh_status()
            return
        end
        local cnt_n = math.floor(count + 0.5)
        local ok, err = game.world.spawn_actor(char_key, {
            mode = mode,
            count = cnt_n,
            distance = dist,
        })
        if ok then
            ctx.set_arena_msg("spawner", { key = "a.sp_ok", vars = { n = cnt_n, key = char_key, mode = mode } })
        else
            ctx.set_arena_msg("spawner", { key = "a.sp_err", vars = { err = tostring(err) } })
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
                            log_label = lbl,
                            target = (e.prefab_path and #e.prefab_path > 0) and e.prefab_path or e.gimmick_key,
                        }
                        labels[#labels + 1] = lbl
                    end
                    ctx.set_arena_msg("prop", { key = "a.lc_ok", vars = { n = #items, tot = total or #items } })
                else
                    ctx.set_arena_msg("prop", { key = "a.lc_nd" })
                end
            else
                ctx.set_arena_msg("prop", { key = "a.lc_dl" })
            end
        else
            for i = 1, #cat.items do
                local it = cat.items[i]
                local lbl = it.i18n and T(it.i18n, it.label) or it.label
                items[i] = { label = lbl, log_label = it.label, i18n = it.i18n, target = it.path }
                labels[i] = lbl
            end
        end
        prop_view_items = items
        if #labels == 0 then
            return { T("a.no_pr") }, 0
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

    local function spawn_prop_ahead(target, log_label, count, scale, dist, base_spacing, label_key)
        if not (game.world and game.world.spawn_prop) then
            ctx.set_arena_msg("prop", ctx.mutator_missing_spec({ _key = "a.pspw" }))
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
                tostring(log_label), n, ok and "ok" or tostring(err)))
        end
        if ok then
            local lbl_var = label_key and { _key = label_key, _fb = tostring(log_label) } or tostring(log_label)
            ctx.set_arena_msg("prop", {
                key = "a.pr_ok",
                vars = { n = n, label = lbl_var, sc = string.format("%.2f", sc) },
            })
        else
            ctx.set_arena_msg("prop", { key = "a.pr_err", vars = { err = tostring(err) } })
        end
        ctx.refresh_status()
        return ok == true
    end

    local function spawn_prop_batch(log_title, specs, title_key)
        if not (game.world and game.world.spawn_prop) then
            ctx.set_arena_msg("prop", ctx.mutator_missing_spec({ _key = "a.pspw" }))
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
                log_title, ok_n, #specs, tostring(last_err)))
        end
        local ttl_var = title_key and { _key = title_key, _fb = log_title } or log_title
        if ok_n > 0 then
            ctx.set_arena_msg("prop", { key = "a.bt_ok", vars = { title = ttl_var, ok = ok_n, tot = #specs } })
        else
            ctx.set_arena_msg("prop", { key = "m.act_err", vars = { label = ttl_var, err = tostring(last_err) } })
        end
        ctx.refresh_status()
    end

    local function spawn_crate_pyramid()
        if not (game.world and game.world.spawn_prop) then
            ctx.set_arena_msg("prop", ctx.mutator_missing_spec({ _key = "a.pspw" }))
            ctx.refresh_status()
            return
        end
        local ppos, fx, fz, rx, rz, yaw_deg = get_aim_basis()
        if not ppos then
            ctx.set_arena_msg("prop", { key = "m.no_pos" })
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
        spawn_prop_batch("Crate Pyramid", specs, "a.qcp")
    end

    local function spawn_explosive_barrel_cluster()
        if not (game.world and game.world.spawn_prop) then
            ctx.set_arena_msg("prop", ctx.mutator_missing_spec({ _key = "a.pspw" }))
            ctx.refresh_status()
            return
        end
        local ppos, fx, fz, rx, rz, yaw_deg = get_aim_basis()
        if not ppos then
            ctx.set_arena_msg("prop", { key = "m.no_pos" })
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
        spawn_prop_batch("Explosive Barrels", specs, "a.qeb")
    end

    local function spawn_barricade_wall()
        if not (game.world and game.world.spawn_prop) then
            ctx.set_arena_msg("prop", ctx.mutator_missing_spec({ _key = "a.pspw" }))
            ctx.refresh_status()
            return
        end
        local ppos, fx, fz, rx, rz, yaw_deg = get_aim_basis()
        if not ppos then
            ctx.set_arena_msg("prop", { key = "m.no_pos" })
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
        spawn_prop_batch("Barricade Wall", specs, "a.qbw")
    end

    local p5 = ctx.panels.p5
    if p5 then
        p5:set_title(T("p5"))
        p5:clear()
    else
        p5 = bsx.ui.panel(T("p5"), {
            title = T("p5"),
            width = 480,
        })
        ctx.panels.p5 = p5
    end

    w.s5 = p5:text(T("st.p5", {
        pos = T("st.unread"),
        ac = 0,
        pr = 0,
        pac = cfg.mod_enabled and cfg.pacify_all_enemies and T("st.on") or T("st.off"),
    }))

    p5:section(T("s.a1"))
    w.route_lbl = p5:text(ctx.clip_str(arena.route_msg, 240))
    p5:button(T("a.go"), start_go_test_area)
    p5:tooltip(T("a.go.tip"))
    p5:same_line()
    p5:button(T("a.ret"), function()
        arena.route_gen = arena.route_gen + 1
        arena.route_busy = false
        if not (game.world and game.world.teleport) then
            ctx.set_arena_msg("route", ctx.mutator_missing_spec({ _key = "a.tp" }))
            ctx.refresh_status()
            return
        end
        if not arena.return_point then
            ctx.set_arena_msg("route", { key = "a.no_rt" })
            ctx.refresh_status()
            return
        end
        local target, gen = arena.return_point, arena.route_gen
        local ok, err = game.world.teleport(target.x, target.y, target.z, nil, false)
        if ok then
            arena.route_busy = true
            ctx.set_arena_msg("route", { key = "a.ret" })
            bsx.after(SETTLE_TICK_MS, function() check_return(gen, target, 1) end)
        else
            ctx.set_arena_msg("route", { key = "a.rt_er", vars = { err = tostring(err) } })
        end
        ctx.refresh_status()
    end)
    p5:tooltip(T("a.ret.tip"))

    p5:section(T("s.a2"))
    w.spawn_lbl = p5:text(ctx.clip_str(arena.spawner_msg, 240))
    w.sp_preset = p5:combo(T("a.cpr"), T.list(P.spawn_preset_keys), cfg.spawn_preset_idx, function(idx)
        cfg.spawn_preset_idx = idx
    end)
    p5:tooltip(T("a.cpr.tip"))
    w.sp_mode = p5:combo(T("a.mod"), T.list(P.spawn_mode_keys), cfg.spawn_mode_idx, function(idx)
        cfg.spawn_mode_idx = idx
    end)
    p5:tooltip(T("a.mod.tip"))
    w.sp_count = p5:slider(T("a.cnt"), 1.0, 4.0, cfg.spawn_count, function(v)
        cfg.spawn_count = math.floor(v + 0.5)
    end)
    p5:tooltip(T("a.cnt.tip"))
    w.sp_dist = p5:slider(T("a.dst"), 2.0, 15.0, cfg.spawn_distance, function(v)
        cfg.spawn_distance = v
    end)
    p5:tooltip(T("a.dst.tip"))

    p5:button(T("a.ssa"), function()
        local preset = P.spawn_presets[cfg.spawn_preset_idx] or P.spawn_presets[1]
        local mode = (P.spawn_modes[cfg.spawn_mode_idx] or P.spawn_modes[1]).mode
        spawn_actors_with(preset.key, mode, cfg.spawn_count, cfg.spawn_distance)
    end)
    p5:tooltip(T("a.ssa.tip"))
    p5:same_line()
    p5:button(T("a.qpb"), function()
        spawn_actors_with(54104, "passive", 1, 4.0)
    end)
    p5:tooltip(T("a.qpb.tip"))

    p5:button(T("a.qhb"), function()
        spawn_actors_with(54104, "enemy", 1, 5.0)
    end)
    p5:tooltip(T("a.qhb.tip"))
    p5:same_line()
    p5:button(T("a.qfa"), function()
        spawn_actors_with(54104, "friendly", 1, 4.0)
    end)
    p5:tooltip(T("a.qfa.tip"))

    p5:button(T("a.qdm"), function()
        spawn_actors_with(1002198, "passive", 1, 3.5)
    end)
    p5:tooltip(T("a.qdm.tip"))
    p5:same_line()
    p5:button(T("a.rml"), function()
        if not (game.world and game.world.spawned_actors and game.world.despawn_actor) then
            ctx.set_arena_msg("spawner", ctx.mutator_missing_spec({ _key = "a.aspw" }))
            ctx.refresh_status()
            return
        end
        local items = game.world.spawned_actors()
        if #items == 0 then
            ctx.set_arena_msg("spawner", { key = "a.no_ra" })
            ctx.refresh_status()
            return
        end
        local last = items[#items]
        local ok, err = game.world.despawn_actor(last.summon_id ~= 0 and last.summon_id or last.actor_key)
        ctx.set_arena_msg("spawner", ok
            and { key = "a.rm_a", vars = { key = tostring(last.actor_key) } }
            or { key = "a.rm_ae", vars = { err = tostring(err) } })
        ctx.refresh_status()
    end)
    p5:tooltip(T("a.rml.tip"))
    p5:same_line()
    p5:button(T("a.cla"), function()
        if not (game.world and game.world.clear_spawned_actors) then
            ctx.set_arena_msg("spawner", ctx.mutator_missing_spec({ _key = "a.aspw" }))
            ctx.refresh_status()
            return
        end
        local n, err = game.world.clear_spawned_actors()
        ctx.set_arena_msg("spawner", n
            and { key = "a.cl_a", vars = { n = n } }
            or { key = "b.clrp_err", vars = { err = tostring(err) } })
        ctx.refresh_status()
    end)
    p5:tooltip(T("a.cla.tip"))

    w.pacify_all = p5:checkbox(T("a.pac"), cfg.mod_enabled and cfg.pacify_all_enemies, function(v)
        if not cfg.mod_enabled then
            p5:set_value(w.pacify_all, false)
            ctx.refresh_status({ key = "m.mod_off" })
            return
        end
        cfg.pacify_all_enemies = v
        ctx.apply_all()
    end)
    p5:tooltip(T("a.pac.tip"))

    p5:section(T("s.a3"))
    w.prop_lbl = p5:text(ctx.clip_str(arena.prop_msg, 240))
    w.prop_cat = p5:combo(T("a.pcat"), T.list(P.prop_category_keys), cfg.prop_cat_idx, function(idx)
        cfg.prop_cat_idx = idx
        cfg.prop_item_idx = 1
        local labels, sel = build_prop_list(idx)
        if w.prop_list then
            p5:set_items(w.prop_list, labels, sel)
        end
        ctx.refresh_status()
    end)
    p5:tooltip(T("a.pcat.tip"))

    local init_prop_labels, init_prop_sel = build_prop_list(cfg.prop_cat_idx)
    w.prop_list = p5:listbox(T("a.plst"), init_prop_labels, {
        height = 170,
        searchable = true,
        selected = init_prop_sel,
    }, function(idx)
        local item = prop_view_items[idx]
        if not item then return end
        cfg.prop_item_idx = idx
        local lbl_var = item.i18n and { _key = item.i18n, _fb = item.log_label } or item.label
        ctx.set_arena_msg("prop", { key = "a.pr_sel", vars = { label = lbl_var } })
        ctx.refresh_status()
    end)
    p5:tooltip(T("a.plst.tip"))

    w.prop_count = p5:slider(T("a.pcnt"), 1.0, 10.0, cfg.prop_count, function(v)
        cfg.prop_count = math.floor(v + 0.5)
    end)
    p5:tooltip(T("a.pcnt.tip"))
    w.prop_scale = p5:slider(T("a.pscl"), 0.5, 2.5, cfg.prop_scale, function(v)
        cfg.prop_scale = v
    end)
    p5:tooltip(T("a.pscl.tip"))
    w.prop_dist = p5:slider(T("a.pdst"), 2.5, 18.0, cfg.prop_distance, function(v)
        cfg.prop_distance = v
    end)
    p5:tooltip(T("a.pdst.tip"))

    p5:button(T("a.ssp"), function()
        local item = prop_view_items[cfg.prop_item_idx]
        if not item then
            ctx.set_arena_msg("prop", { key = "a.no_ps" })
            ctx.refresh_status()
            return
        end
        local cat = P.prop_categories[cfg.prop_cat_idx]
        spawn_prop_ahead(item.target, item.log_label or item.label, cfg.prop_count, cfg.prop_scale, cfg.prop_distance,
            cat and cat.spacing or 1.6, item.i18n)
    end)
    p5:tooltip(T("a.ssp.tip"))
    p5:same_line()
    p5:button(T("a.rmp"), function()
        if not (game.world and game.world.spawned_props and game.world.despawn_prop) then
            ctx.set_arena_msg("prop", ctx.mutator_missing_spec({ _key = "a.pspw" }))
            ctx.refresh_status()
            return
        end
        local items = game.world.spawned_props()
        if #items == 0 then
            ctx.set_arena_msg("prop", { key = "a.no_rp" })
            ctx.refresh_status()
            return
        end
        local last = items[#items]
        local key = (last.summon_id and last.summon_id ~= 0) and last.summon_id or last.actor_key
        local ok, err = game.world.despawn_prop(key)
        ctx.set_arena_msg("prop", ok
            and { key = "a.rm_p", vars = { key = tostring(key) } }
            or { key = "a.rm_pe", vars = { err = tostring(err) } })
        ctx.refresh_status()
    end)
    p5:tooltip(T("a.rmp.tip"))
    p5:same_line()
    p5:button(T("a.clp"), function()
        if not (game.world and game.world.clear_spawned_props) then
            ctx.set_arena_msg("prop", ctx.mutator_missing_spec({ _key = "a.pspw" }))
            ctx.refresh_status()
            return
        end
        local n, err = game.world.clear_spawned_props()
        ctx.set_arena_msg("prop", n
            and { key = "a.cl_p", vars = { n = n } }
            or { key = "a.cl_pe", vars = { err = tostring(err) } })
        ctx.refresh_status()
    end)
    p5:tooltip(T("a.clp.tip"))

    p5:button(T("pr.12"), function()
        spawn_prop_ahead(P.quick_props.watchtower, "Wooden Watchtower", 1, cfg.prop_scale, math.max(cfg.prop_distance, 8.0), nil, "pr.12")
    end)
    p5:tooltip(T("a.qwt.tip"))
    p5:same_line()
    p5:button(T("a.qcp"), spawn_crate_pyramid)
    p5:tooltip(T("a.qcp.tip"))
    p5:same_line()
    p5:button(T("a.qeb"), spawn_explosive_barrel_cluster)
    p5:tooltip(T("a.qeb.tip"))

    p5:button(T("pr.32"), function()
        spawn_prop_ahead(P.quick_props.catapult, "Siege Catapult", 1, cfg.prop_scale, math.max(cfg.prop_distance, 7.5), nil, "pr.32")
    end)
    p5:tooltip(T("a.qsc.tip"))
    p5:same_line()
    p5:button(T("a.qbw"), spawn_barricade_wall)
    p5:tooltip(T("a.qbw.tip"))
end

function M.sync(ctx)
    local p5 = ctx.panels.p5
    local cfg = ctx.cfg
    local w = ctx.w
    if not p5 then return end
    if w.pacify_all then p5:set_value(w.pacify_all, cfg.mod_enabled and cfg.pacify_all_enemies) end
end

return M
