-- 2-Panel BSX UI Studio for spellcraft_enchants (Weapon Enchants + Assets & Diag).
local M = {}

function M.build(ctx, P, C)
    local U = {}
    local clamp, trim_text, copy_shallow, index_of = P.clamp, P.trim_text, P.copy_shallow, P.index_of
    local ELEMENTS, FILTER_CATEGORY_ELEMENTS = P.ELEMENTS, P.FILTER_CATEGORY_ELEMENTS
    local assets_mod = require("ui_assets")
    local function T(k, v, fb) return P.tr(ctx, k, v, fb) end

    local THEME_DARK = { accent = "#3B82F6", header = "#1E2532", child_bg = "#12151C", border = "#334155" }

    local p_weap, p_assets
    local weap_hdr_lbl, weap_prof_combo, weap_hk_cap, weap_widgets = nil, nil, nil, {}
    local vfx_sel_lbl, vfx_listbox = nil, nil
    local weapon_paths = {}
    local cap_lbl, socks_lbl, active_lbl, diag_lbl
    local last_diag_args = nil

    local enchant_summary_tag = P.enchant_summary_tag

    local function sync_buff_listbox()
        if not weap_widgets.buff_combo then return end
        if ctx.buff_candidates and #ctx.buff_candidates > 0 then
            local bitems = { { label = T("common.none_title_paren", "(None)"), category = "" } }
            local cur_row = ctx.selected_enchant().buff_row or 0
            local sel = 1
            for i, b in ipairs(ctx.buff_candidates) do
                bitems[i + 1] = {
                    label = trim_text(b.name or "?", 110),
                    category = trim_text(T("cat.buff_row", { row = tostring(b.row) }, "row={row}"), 63),
                }
                if cur_row > 0 and b.row == cur_row then sel = i + 1 end
            end
            p_weap:set_items(weap_widgets.buff_combo, bitems, sel)
        end
    end

    function U.sync_enchant_editor_ui()
        local e = ctx.selected_enchant()
        local no_scan = not ctx.boot_complete
        local pose = (ctx.active_edit_pose and ctx.active_edit_pose(e)) or "drawn"
        local pdata = P.get_pose(e, pose)
        local items = {}
        for i, item in ipairs(ctx.enchants) do
            items[i] = { label = trim_text(item.name, 100), category = enchant_summary_tag(item, ctx) }
        end
        if weap_prof_combo then p_weap:set_items(weap_prof_combo, items, ctx.sel_ench_idx) end
        if weap_hdr_lbl then
            local rt = ctx.enchant_runtime[e.id]
            local wfx = C.resolve_vfx(e.effect, e.element, "weapon", no_scan)
            local short_w = (#wfx > 0) and (wfx:match("([^/]+)$") or wfx) or T("common.none_paren", "(none)")
            local auto_txt = T("common.auto_paren", "(auto)")
            local sock_s
            if e.show_sheathed and e.sheathed_separate ~= false then
                local ds = (type(e.socket) == "string" and #e.socket > 0) and e.socket or auto_txt
                local ss = (type(e.sheathed_socket) == "string" and #e.sheathed_socket > 0) and e.sheathed_socket or auto_txt
                sock_s = T("lbl.sock_split", { drawn = ds, sheath = ss }, "Drawn={drawn} | Sheath={sheath}")
            else
                local s_val = (type(pdata.socket) == "string" and #pdata.socket > 0) and pdata.socket or auto_txt
                sock_s = T("lbl.sock_single", { sock = s_val }, "Sock={sock}")
            end
            local st_txt = not e.enabled and T("state.off", "OFF")
                or ((rt and rt.active) and T("state.active", "ACTIVE") or T("state.standby", "STANDBY"))
            p_weap:set_text(weap_hdr_lbl, trim_text(T("text.hdr_status", {
                name = e.name,
                state = st_txt,
                sock = sock_s,
                vfx = short_w,
            }, "{name} [{state}] | {sock} | VFX={vfx}"), 240))
        end
        local w = weap_widgets
        if w.enabled then p_weap:set_value(w.enabled, e.enabled == true) end
        if w.show_drawn then p_weap:set_value(w.show_drawn, e.show_drawn ~= false) end
        if w.show_sheathed then p_weap:set_value(w.show_sheathed, e.show_sheathed == true) end
        if w.only_combat then p_weap:set_value(w.only_combat, e.only_in_combat == true) end
        if w.proc_on then p_weap:set_value(w.proc_on, e.proc_on_hit == true) end

        if w.name then p_weap:set_value(w.name, e.name or "") end
        if w.effect then p_weap:set_value(w.effect, trim_text(e.effect, 127)) end
        if w.el then p_weap:set_value(w.el, index_of(ELEMENTS, e.element)) end
        if w.use_col then p_weap:set_value(w.use_col, e.use_color_override == true) end
        if w.color then p_weap:set_value(w.color, e.color or "#FF6B1AFF") end
        if w.emissive then p_weap:set_value(w.emissive, e.emissive_color or "#FF8833FF") end
        if w.glow then p_weap:set_value(w.glow, e.glow_intensity or 1.5) end
        if w.opacity then p_weap:set_value(w.opacity, e.opacity or 1.0) end
        if w.p_scale then p_weap:set_value(w.p_scale, e.particle_scale or 1.0) end
        if w.spawn_cnt then p_weap:set_value(w.spawn_cnt, e.spawn_count or 0) end
        if w.speed then p_weap:set_value(w.speed, e.speed or 1.0) end

        if w.gizmo_on then p_weap:set_value(w.gizmo_on, ctx.gizmo_enabled == true) end
        if w.gizmo_mode then p_weap:set_value(w.gizmo_mode, ctx.gizmo_mode or 1) end
        if w.gizmo_snap then p_weap:set_value(w.gizmo_snap, ctx.gizmo_snap == true) end
        if w.slowmo_edit then p_weap:set_value(w.slowmo_edit, ctx.slowmo_edit == true) end
        if w.sheathed_sep then p_weap:set_value(w.sheathed_sep, e.sheathed_separate == true) end
        if w.sock_view then p_weap:set_value(w.sock_view, ctx.socket_view or 1) end
        if w.sock_sort then p_weap:set_value(w.sock_sort, ctx.socket_sort or 1) end
        if w.edit_pose then p_weap:set_value(w.edit_pose, ctx.edit_pose_mode or 1) end
        if w.sock_in then p_weap:set_value(w.sock_in, pdata.socket or "") end
        if w.scale then p_weap:set_value(w.scale, pdata.scale or 0.75) end
        if w.ox then p_weap:set_value(w.ox, pdata.offset_x or 0.0) end
        if w.oy then p_weap:set_value(w.oy, pdata.offset_y or 0.0) end
        if w.oz then p_weap:set_value(w.oz, pdata.offset_z or 0.0) end
        if w.rx then p_weap:set_value(w.rx, pdata.rx or 0.0) end
        if w.ry then p_weap:set_value(w.ry, pdata.ry or 0.0) end
        if w.rz then p_weap:set_value(w.rz, pdata.rz or 0.0) end
        if w.blade_axis then p_weap:set_value(w.blade_axis, index_of(P.BLADE_AXES, pdata.blade_axis or "auto")) end
        if w.blade_len then p_weap:set_value(w.blade_len, pdata.blade_len or 0.90) end
        if w.pose_tip_lbl then
            p_weap:set_text(w.pose_tip_lbl, P.format_pose_tip(ctx, e, pose))
        end
        if w.sock_combo and ctx.live_sockets and #ctx.live_sockets > 0 then
            if ctx.rebuild_socket_list then
                ctx.rebuild_socket_list()
            elseif ctx.sorted_sockets and #ctx.sorted_sockets > 0 then
                local sel = 1
                for i = 1, #ctx.sorted_sockets do
                    if ctx.sorted_sockets[i].raw == pdata.socket then sel = i; break end
                end
                ctx.socket_idx = sel
                U.set_sockets(ctx.sorted_sockets, sel)
            end
        end

        if p_assets then
            if w.only_low_hp then p_assets:set_value(w.only_low_hp, e.only_low_hp == true) end
            if w.low_hp then p_assets:set_value(w.low_hp, e.low_hp_pct or 0.45) end
            if w.only_surge then p_assets:set_value(w.only_surge, e.only_guard_surge == true) end
            if w.surge then p_assets:set_value(w.surge, e.surge_dur or 6.0) end
            if w.req_hk then p_assets:set_value(w.req_hk, e.require_hotkey == true) end
            if w.hk_in then p_assets:set_value(w.hk_in, e.hotkey or "") end
            if weap_hk_cap then p_assets:set_value(weap_hk_cap, e.hotkey or "") end
            if w.replay then p_assets:set_value(w.replay, e.auto_replay ~= false) end
        end

        if w.req_act then p_weap:set_value(w.req_act, e.require_active ~= false) end
        if w.chance then p_weap:set_value(w.chance, e.proc_chance or 100) end
        if w.cd then p_weap:set_value(w.cd, e.proc_cd or 0.65) end
        if w.flat then p_weap:set_value(w.flat, e.proc_flat_dmg or 0) end
        if w.pct then p_weap:set_value(w.pct, e.proc_pct_dmg or 0.0) end
        if w.spl_dmg then p_weap:set_value(w.spl_dmg, e.splash_dmg or 0) end
        if w.spl_rad then p_weap:set_value(w.spl_rad, e.splash_radius or 3.5) end
        if w.kb then p_weap:set_value(w.kb, e.knockback or 0.0) end
        if w.groggy then p_weap:set_value(w.groggy, e.groggy or 0) end
        if w.heal then p_weap:set_value(w.heal, e.heal_self or 0) end
        if w.hitstop then p_weap:set_value(w.hitstop, e.hitstop_ms or 0) end
        if w.hit_fx then p_weap:set_value(w.hit_fx, trim_text(e.hit_effect, 127)) end
        if w.kill_fx then p_weap:set_value(w.kill_fx, trim_text(e.kill_effect, 127)) end
        if w.kill_dmg then p_weap:set_value(w.kill_dmg, e.kill_splash_dmg or 0) end
    end

    function U.refresh_vfx_browser(q, update_weapon_picker)
        ctx.vfx_query = tostring(q or "")
        C.ensure_vfx_catalog(false)
        local qlo = ctx.vfx_query:lower()
        local want_weap = (update_weapon_picker == true) or (not ctx._weap_picker_populated)
        local out, weap_out, paths = {}, {}, {}
        if want_weap then weapon_paths = {} end
        local e = want_weap and ctx.selected_enchant() or nil
        local cur_fx = e and e.effect or ""
        local weap_sel = 0
        local want_el = FILTER_CATEGORY_ELEMENTS[ctx.vfx_filter_cat]
        for i = 1, #ctx.vfx_catalog_all do
            local entry = ctx.vfx_catalog_all[i]
            local disp = entry.disp or trim_text(entry.path, 120)
            local el_lbl = T("vfx_el." .. entry.element:lower(), entry.element)
            local kind_lbl = T("vfx_kind." .. entry.kind, entry.kind)
            if want_weap and not entry.is_noise and #weap_out < 800 then
                weap_out[#weap_out + 1] = { label = disp, category = trim_text(el_lbl .. " | " .. kind_lbl, 63) }
                weapon_paths[#weap_out] = entry.path
                if cur_fx == entry.path then weap_sel = #weap_out end
            end
            local ok = true
            if ctx.vfx_hide_noise and entry.is_noise then ok = false end
            if ok and #qlo > 0 and not entry.low:find(qlo, 1, true) then ok = false end
            if ok and ctx.vfx_filter_cat == 2 and entry.kind ~= "level" then ok = false end
            if ok and ctx.vfx_filter_cat == 3 and entry.kind ~= "action" then ok = false end
            if ok and want_el and entry.element ~= want_el then ok = false end
            if ok and #out < 800 then
                out[#out + 1] = { label = disp, category = trim_text(kind_lbl .. " | " .. el_lbl, 63) }
                paths[#out] = entry.path
            end
        end
        -- List labels are shortened for the overlay. Keep the catalog paths by filtered index.
        ctx.vfx_browser_paths = paths
        local sel = 0
        for i = 1, #paths do if paths[i] == ctx.selected_vfx_path then sel = i; break end end
        if vfx_listbox then p_assets:set_items(vfx_listbox, out, (#out > 0) and sel or 0) end
        if vfx_sel_lbl then
            p_assets:set_text(vfx_sel_lbl, trim_text(T("lbl.vfx_count", {
                count = #out,
                path = ctx.selected_vfx_path,
            }, "VFX ({count}): {path}"), 240))
        end
        if want_weap and weap_widgets.fx_picker then
            p_weap:set_items(weap_widgets.fx_picker, weap_out, (#weap_out > 0) and (weap_sel > 0 and weap_sel or 1) or 0)
            if #weap_out > 0 then ctx._weap_picker_populated = true end
        end
    end

    function U.set_sockets(items, sel)
        if not weap_widgets.sock_combo then return end
        local list = {}
        local def_cat = trim_text(T("cat.sock_default", "socket"), 63)
        for i = 1, #items do
            local v = items[i]
            if type(v) == "table" then list[i] = { label = trim_text(v.label or "", 110), category = trim_text(tostring(v.category or def_cat), 63) }
            else list[i] = { label = trim_text(v, 110), category = def_cat } end
        end
        p_weap:set_items(weap_widgets.sock_combo, list, sel)
    end

    function U.update_diag(active_ench_cnt, act_count, pk, pfac, vav)
        last_diag_args = { active_ench_cnt, act_count, pk, pfac, vav }
        if cap_lbl and vav then
            local ys = T("common.yes_short", "Y")
            local ns = T("common.no_short", "N")
            p_assets:set_text(cap_lbl, trim_text(T("text.cap_diag", {
                spawn = vav.can_spawn and ys or ns,
                params = vav.can_params and ys or ns,
                socks = vav.can_sockets and ys or ns,
                cat = #ctx.vfx_catalog_all,
                fails = vav.failed_spawns or 0,
                pk = pk,
                fac = pfac or -1,
            }, "VFX: spawn={spawn} params={params} socks={socks} cat={cat} fails={fails} | PK={pk} Fac={fac}"), 240))
        end
        if socks_lbl then
            p_assets:set_text(socks_lbl, trim_text(T("lbl.sockets_count", {
                count = #ctx.live_sockets,
                first = ctx.live_sockets[1] or T("common.none", "none"),
            }, "Sockets: {count} ({first})"), 240))
        end
        if active_lbl then
            p_assets:set_text(active_lbl, trim_text(T("lbl.active_diag", {
                enchants = active_ench_cnt,
                vfx = act_count,
            }, "Active Enchants={enchants} | Native VFX={vfx}"), 240))
        end
        if diag_lbl then
            local dmsg = ctx.get_diag_text and ctx.get_diag_text() or (ctx.last_diag_str or "")
            p_assets:set_text(diag_lbl, trim_text(T("lbl.diag_line", { msg = dmsg }, "Diag: {msg}"), 240))
        end
    end

    local function populate_weap_panel()
        weap_widgets = {}
        local elem_labels = P.tr_list(ctx, P.ELEMENT_KEYS, P.ELEMENTS)
        local gizmo_modes = P.tr_list(ctx, P.GIZMO_MODE_KEYS, P.GIZMO_MODES)
        local edit_poses = P.tr_list(ctx, P.EDIT_POSE_KEYS, P.EDIT_POSES)
        local sock_views = P.tr_list(ctx, P.SOCKET_VIEW_KEYS, P.SOCKET_VIEWS)
        local sock_sorts = P.tr_list(ctx, P.SOCKET_SORT_KEYS, P.SOCKET_SORTS)
        local blade_labels = P.blade_axis_labels(ctx)

        if not ctx.can_spawn then p_weap:text(T("status.read_only")) end
        weap_hdr_lbl = p_weap:text(T("lbl.weapon_layer", "Weapon Layer"))
        p_weap:checkbox(T("chk.enabled", "Enabled"), ctx.cfg.enabled, function(v) ctx.cfg.enabled = (v == true); ctx.save_cfg() end)
        p_weap:same_line()
        p_weap:checkbox(T("chk.deal_dmg", "Deal Dmg"), ctx.cfg.deal_damage, function(v) ctx.cfg.deal_damage = (v == true); ctx.save_cfg() end)
        p_weap:same_line()
        p_weap:checkbox(T("chk.jolt", "Jolt"), ctx.cfg.cam_jolt, function(v) ctx.cfg.cam_jolt = (v == true); ctx.save_cfg() end)
        p_weap:same_line()
        p_weap:button(T("btn.save_profiles", "Save Profiles"), function()
            ctx.save_cfg(true); ctx.save_stores(true)
            bsx.ui.toast(trim_text(T("toast.saved", "Saved Weapon Enchants"), 155), { level = "ok" })
        end)
        weap_prof_combo = p_weap:listbox(T("lbl.weapon_layers", "Weapon Layers"), { { label = T("common.loading_paren", "(loading)"), category = "" } }, { height = 96, searchable = false }, function(i)
            if i then ctx.sel_ench_idx = i; U.sync_enchant_editor_ui() end
        end)
        weap_widgets.enabled = p_weap:checkbox(T("chk.layer_enabled", "Layer Enabled"), false, function(v)
            local e = ctx.selected_enchant()
            e.enabled = (v == true)
            ctx.save_stores(); U.sync_enchant_editor_ui()
        end)
        p_weap:same_line()
        p_weap:button(T("btn.new_custom", "+ New Custom"), function()
            local nw = P.make_blank_enchant(nil, T("layer.custom_name", { n = #ctx.enchants + 1 }, "Custom Layer {n}"))
            nw.element = "custom"
            nw.enabled = true
            nw.show_drawn = true
            nw.show_sheathed = true
            ctx.enchants[#ctx.enchants + 1] = nw
            ctx.sel_ench_idx = #ctx.enchants; ctx.save_stores(); U.sync_enchant_editor_ui(); ctx.rebuild_hotkeys()
        end)
        p_weap:same_line()
        p_weap:button(T("btn.clone", "Clone"), function()
            local cp = copy_shallow(ctx.selected_enchant())
            cp.id = "ench_" .. tostring(math.floor(os.clock() * 1000)) .. "_" .. tostring(#ctx.enchants + 1)
            cp.name = T("layer.copy_name", { name = cp.name }, "{name} Copy"); cp.hotkey = ""
            ctx.enchants[#ctx.enchants + 1] = cp; ctx.sel_ench_idx = #ctx.enchants
            ctx.save_stores(); U.sync_enchant_editor_ui(); ctx.rebuild_hotkeys()
        end)
        p_weap:same_line()
        p_weap:button(T("btn.delete", "Delete"), function()
            if #ctx.enchants <= 1 then return end
            ctx.stop_enchant_vfx(ctx.selected_enchant().id, 0.1)
            table.remove(ctx.enchants, ctx.sel_ench_idx)
            ctx.sel_ench_idx = math.floor(clamp(ctx.sel_ench_idx, 1, #ctx.enchants))
            ctx.save_stores(); U.sync_enchant_editor_ui(); ctx.rebuild_hotkeys()
        end)
        p_weap:same_line()
        p_weap:button(T("btn.preview_4s", "Preview (4s)"), function()
            local e = ctx.selected_enchant()
            ctx.preview_vfx(C.resolve_vfx(e.effect, e.element, "weapon"), "weapon", nil, e)
        end)

        weap_widgets.show_drawn = p_weap:checkbox(T("chk.when_drawn", "When Drawn"), true, function(v)
            ctx.selected_enchant().show_drawn = (v == true); ctx.save_stores(); U.sync_enchant_editor_ui()
        end)
        p_weap:same_line()
        weap_widgets.show_sheathed = p_weap:checkbox(T("chk.when_sheathed", "When Sheathed"), false, function(v)
            ctx.selected_enchant().show_sheathed = (v == true); ctx.save_stores(); U.sync_enchant_editor_ui()
        end)
        p_weap:same_line()
        weap_widgets.only_combat = p_weap:checkbox(T("chk.only_combat", "Only In Combat"), false, function(v)
            ctx.selected_enchant().only_in_combat = (v == true); ctx.save_stores(); U.sync_enchant_editor_ui()
        end)
        p_weap:same_line()
        weap_widgets.proc_on = p_weap:checkbox(T("chk.proc_on_hit", "Trigger On Hit"), true, function(v)
            ctx.selected_enchant().proc_on_hit = (v == true); ctx.save_stores(); U.sync_enchant_editor_ui()
        end)

        p_weap:begin_tab_bar("weap_tabs")

        p_weap:tab(T("tab.effect_look", "Effect & Look"))
        weap_widgets.name = p_weap:input_text(T("lbl.layer_name", "Layer Name"), "", function(t) if #t > 0 then ctx.selected_enchant().name = t; ctx.save_stores(); U.sync_enchant_editor_ui() end end)
        weap_widgets.fx_picker = p_weap:listbox(T("lbl.pick_effect", "Pick Any .effect"), { { label = T("common.enter_world_load", "(enter world to load)"), category = "" } }, { height = 132, searchable = true }, function(idx)
            local path = weapon_paths[idx]
            if path then
                local e = ctx.selected_enchant()
                e.effect = path
                ctx.selected_vfx_path = path
                ctx.save_stores(); U.sync_enchant_editor_ui()
            end
        end)
        weap_widgets.effect = p_weap:input_text(T("lbl.custom_effect", "Custom .effect Path"), "", function(t) ctx.selected_enchant().effect = t; ctx.save_stores(); U.sync_enchant_editor_ui() end)
        p_weap:same_line()
        p_weap:button(T("btn.use_auto", "Use Auto"), function() ctx.selected_enchant().effect = ""; ctx.save_stores(); U.sync_enchant_editor_ui() end)
        weap_widgets.el = p_weap:combo(T("lbl.element_tag", "Element Tag"), elem_labels, 1, function(i) ctx.selected_enchant().element = ELEMENTS[i]; ctx.save_stores(); U.sync_enchant_editor_ui() end)
        weap_widgets.use_col = p_weap:checkbox(T("chk.custom_color", "Custom Color / Glow"), false, function(v)
            ctx.selected_enchant().use_color_override = (v == true); ctx.save_stores(); U.sync_enchant_editor_ui()
        end)
        p_weap:same_line()
        weap_widgets.color = p_weap:color(T("lbl.tint_color", "Tint Color"), "#FF6B1AFF", function(_, hex)
            local e = ctx.selected_enchant(); e.color = hex; e.use_color_override = true
            if weap_widgets.use_col then p_weap:set_value(weap_widgets.use_col, true) end
            ctx.save_stores()
        end)
        p_weap:same_line()
        weap_widgets.emissive = p_weap:color(T("lbl.glow_color", "Glow Color"), "#FF8833FF", function(_, hex)
            local e = ctx.selected_enchant(); e.emissive_color = hex; e.use_color_override = true
            if weap_widgets.use_col then p_weap:set_value(weap_widgets.use_col, true) end
            ctx.save_stores()
        end)
        weap_widgets.glow = p_weap:slider(T("lbl.glow_intensity", "Glow Intensity"), 0.0, 12.0, 1.5, function(v)
            local e = ctx.selected_enchant(); e.glow_intensity = v; e.use_color_override = true
            if weap_widgets.use_col then p_weap:set_value(weap_widgets.use_col, true) end
            ctx.save_stores()
        end)
        weap_widgets.opacity = p_weap:slider(T("lbl.opacity", "Opacity"), 0.05, 3.0, 1.0, function(v)
            local e = ctx.selected_enchant(); e.opacity = v; e.use_color_override = true
            if weap_widgets.use_col then p_weap:set_value(weap_widgets.use_col, true) end
            ctx.save_stores()
        end)
        weap_widgets.p_scale = p_weap:slider(T("lbl.particle_size", "Particle Size"), 0.1, 4.0, 1.0, function(v)
            local e = ctx.selected_enchant(); e.particle_scale = v; e.use_color_override = true
            if weap_widgets.use_col then p_weap:set_value(weap_widgets.use_col, true) end
            ctx.save_stores()
        end)
        weap_widgets.spawn_cnt = p_weap:slider(T("lbl.spawn_count", "Burst / Density (0=Auto)"), 0, 100, 0, function(v)
            local e = ctx.selected_enchant(); e.spawn_count = math.floor(v + 0.5); e.use_color_override = true
            if weap_widgets.use_col then p_weap:set_value(weap_widgets.use_col, true) end
            ctx.save_stores()
        end)
        weap_widgets.speed = p_weap:slider(T("lbl.playback_speed", "Playback Speed"), 0.1, 4.0, 1.0, function(v) ctx.selected_enchant().speed = v; ctx.save_stores() end)
        p_weap:button(T("btn.reset_look", "Reset Look"), function()
            local e = ctx.selected_enchant()
            e.use_color_override, e.glow_intensity, e.opacity, e.particle_scale, e.spawn_count, e.speed = false, 1.5, 1.0, 1.0, 0, 1.0
            ctx.save_stores(); U.sync_enchant_editor_ui()
        end)
        p_weap:end_tab()

        p_weap:tab(T("tab.pos_gizmo", "Position & 3D Gizmo"))
        weap_widgets.gizmo_on = p_weap:checkbox(T("chk.gizmo_3d", "3D Gizmo"), ctx.gizmo_enabled == true, function(v)
            ctx.gizmo_enabled = (v == true)
            if not ctx.gizmo_enabled and ctx.clear_gizmo then ctx.clear_gizmo() end
        end)
        p_weap:same_line()
        weap_widgets.gizmo_snap = p_weap:checkbox(T("chk.snap", "Snap"), ctx.gizmo_snap == true, function(v) ctx.gizmo_snap = (v == true) end)
        p_weap:same_line()
        weap_widgets.sheathed_sep = p_weap:checkbox(T("chk.separate_sheathed", "Separate Sheathed Slot"), false, function(v)
            local e = ctx.selected_enchant()
            local on = (v == true)
            if not on and e.sheathed_separate ~= false and ctx.active_edit_pose(e) == "sheathed" then
                P.copy_sheathed_to_drawn(e)
            elseif on and (type(e.sheathed_socket) ~= "string" or #e.sheathed_socket == 0) then
                P.copy_drawn_to_sheathed(e)
            end
            e.sheathed_separate = on
            ctx.save_stores(); U.sync_enchant_editor_ui()
        end)
        weap_widgets.slowmo_edit = p_weap:checkbox(T("chk.slowmo_edit", "Slow-Mo Edit (0.1x while open)"), ctx.slowmo_edit == true, function(v)
            ctx.slowmo_edit = (v == true)
        end)
        weap_widgets.gizmo_mode = p_weap:combo(T("lbl.gizmo_mode", "Gizmo Mode"), gizmo_modes, ctx.gizmo_mode or 1, function(i) ctx.gizmo_mode = i or 1 end)
        weap_widgets.edit_pose = p_weap:combo(T("lbl.edit_pose", "Editing Pose"), edit_poses, ctx.edit_pose_mode or 1, function(i)
            ctx.edit_pose_mode = i or 1
            U.sync_enchant_editor_ui()
        end)
        weap_widgets.pose_tip_lbl = p_weap:text(P.format_pose_tip(ctx, ctx.selected_enchant(), ctx.active_edit_pose(ctx.selected_enchant())))
        local function pick_quick_sock(raw)
            local e = ctx.selected_enchant()
            P.set_pose_field(e, ctx.active_edit_pose(e), "socket", raw)
            p_weap:set_value(weap_widgets.sock_in, raw)
            ctx.save_stores(); U.sync_enchant_editor_ui()
        end
        p_weap:button("@MainWeapon", function() pick_quick_sock("part:@MainWeapon") end)
        p_weap:same_line()
        p_weap:button("@SubWeapon", function() pick_quick_sock("part:@SubWeapon") end)
        p_weap:same_line()
        p_weap:button("@Ranged", function() pick_quick_sock("part:@RangedWeapon") end)
        p_weap:same_line()
        p_weap:button(T("btn.refresh", "Refresh"), function()
            if ctx.refresh_sockets_now then ctx.refresh_sockets_now() end
        end)
        weap_widgets.sock_view = p_weap:combo(T("lbl.socket_view", "Socket View"), sock_views, ctx.socket_view or 1, function(i)
            ctx.socket_view = i or 1
            if ctx.rebuild_socket_list then ctx.rebuild_socket_list() end
        end)
        weap_widgets.sock_sort = p_weap:combo(T("lbl.socket_sort", "Socket Sort"), sock_sorts, ctx.socket_sort or 1, function(i)
            ctx.socket_sort = i or 1
            if ctx.rebuild_socket_list then ctx.rebuild_socket_list() end
        end)
        weap_widgets.sock_combo = p_weap:listbox(T("lbl.sockets_list", "Skeleton & Weapon Sockets"), { { label = T("common.enter_world", "(enter world)"), category = "" } }, { height = 260, searchable = true }, function(i, lbl)
            if not i or #ctx.live_sockets == 0 then return end
            ctx.socket_idx = i
            local s_entry = ctx.sorted_sockets and ctx.sorted_sockets[i] or nil
            local pick = (s_entry and s_entry.raw) or ctx.live_sockets[i] or (type(lbl) == "string" and lbl or nil)
            if pick and #pick > 0 then
                local e = ctx.selected_enchant()
                local pose = ctx.active_edit_pose(e)
                P.set_pose_field(e, pose, "socket", pick)
                p_weap:set_value(weap_widgets.sock_in, pick)
                ctx.save_stores(); U.sync_enchant_editor_ui()
            end
        end)
        weap_widgets.sock_in = p_weap:input_text(T("lbl.socket_override", "Socket Override"), "", function(t)
            local e = ctx.selected_enchant()
            P.set_pose_field(e, ctx.active_edit_pose(e), "socket", t)
            ctx.save_stores(); U.sync_enchant_editor_ui()
        end)
        weap_widgets.scale = p_weap:slider(T("lbl.overall_scale", "Overall Scale"), 0.05, 5.0, 0.75, function(v)
            local e = ctx.selected_enchant(); P.set_pose_field(e, ctx.active_edit_pose(e), "scale", v); ctx.save_stores()
        end)
        weap_widgets.ox = p_weap:slider(T("lbl.offset_x", "Offset X (m)"), -2.0, 2.0, 0.0, function(v)
            local e = ctx.selected_enchant(); P.set_pose_field(e, ctx.active_edit_pose(e), "offset_x", v); ctx.save_stores()
        end)
        weap_widgets.oy = p_weap:slider(T("lbl.offset_y", "Offset Y (m)"), -2.0, 2.0, 0.0, function(v)
            local e = ctx.selected_enchant(); P.set_pose_field(e, ctx.active_edit_pose(e), "offset_y", v); ctx.save_stores()
        end)
        weap_widgets.oz = p_weap:slider(T("lbl.offset_z", "Offset Z (m)"), -2.0, 2.0, 0.0, function(v)
            local e = ctx.selected_enchant(); P.set_pose_field(e, ctx.active_edit_pose(e), "offset_z", v); ctx.save_stores()
        end)
        weap_widgets.rx = p_weap:slider(T("lbl.rot_x", "Rotate Pitch X (deg)"), -180.0, 180.0, 0.0, function(v)
            local e = ctx.selected_enchant(); P.set_pose_field(e, ctx.active_edit_pose(e), "rx", v); ctx.save_stores()
        end)
        weap_widgets.ry = p_weap:slider(T("lbl.rot_y", "Rotate Yaw Y (deg)"), -180.0, 180.0, 0.0, function(v)
            local e = ctx.selected_enchant(); P.set_pose_field(e, ctx.active_edit_pose(e), "ry", v); ctx.save_stores()
        end)
        weap_widgets.rz = p_weap:slider(T("lbl.rot_z", "Rotate Roll Z (deg)"), -180.0, 180.0, 0.0, function(v)
            local e = ctx.selected_enchant(); P.set_pose_field(e, ctx.active_edit_pose(e), "rz", v); ctx.save_stores()
        end)
        weap_widgets.blade_axis = p_weap:combo(T("lbl.blade_axis", "Blade Axis"), blade_labels, 1, function(i)
            local e = ctx.selected_enchant()
            P.set_pose_field(e, ctx.active_edit_pose(e), "blade_axis", P.BLADE_AXES[i or 1] or "auto")
            ctx.save_stores(); U.sync_enchant_editor_ui()
        end)
        weap_widgets.blade_len = p_weap:slider(T("lbl.blade_len", "Blade Length (m)"), 0.20, 2.50, 0.90, function(v)
            local e = ctx.selected_enchant()
            P.set_pose_field(e, ctx.active_edit_pose(e), "blade_len", v)
            ctx.save_stores()
        end)
        p_weap:button(T("btn.blade_base", "Blade Base"), function()
            local e = ctx.selected_enchant()
            ctx.apply_blade_preset(e, ctx.active_edit_pose(e), 0.0, 0.75)
        end)
        p_weap:same_line()
        p_weap:button(T("btn.mid_blade", "Mid Blade"), function()
            local e = ctx.selected_enchant()
            ctx.apply_blade_preset(e, ctx.active_edit_pose(e), 0.5, 0.70)
        end)
        p_weap:same_line()
        p_weap:button(T("btn.tip", "Tip"), function()
            local e = ctx.selected_enchant()
            ctx.apply_blade_preset(e, ctx.active_edit_pose(e), 1.0, 0.65)
        end)
        p_weap:same_line()
        p_weap:button(T("btn.zero_xform", "Zero Xform"), function()
            local e = ctx.selected_enchant()
            local pose = ctx.active_edit_pose(e)
            P.set_pose_field(e, pose, "offset_x", 0.0)
            P.set_pose_field(e, pose, "offset_y", 0.0)
            P.set_pose_field(e, pose, "offset_z", 0.0)
            P.set_pose_field(e, pose, "rx", 0.0)
            P.set_pose_field(e, pose, "ry", 0.0)
            P.set_pose_field(e, pose, "rz", 0.0)
            P.set_pose_field(e, pose, "scale", 1.0)
            ctx.save_stores(); U.sync_enchant_editor_ui()
        end)
        p_weap:button(T("btn.mark_base", "Mark Base"), function()
            local e = ctx.selected_enchant()
            ctx.mark_blade_point(e, ctx.active_edit_pose(e), "base")
        end)
        p_weap:same_line()
        p_weap:button(T("btn.mark_tip", "Mark Tip"), function()
            local e = ctx.selected_enchant()
            ctx.mark_blade_point(e, ctx.active_edit_pose(e), "tip")
        end)
        p_weap:same_line()
        p_weap:button(T("btn.clear_cal", "Clear Cal"), function()
            local e = ctx.selected_enchant()
            ctx.clear_blade_calibration(e, ctx.active_edit_pose(e))
        end)
        p_weap:same_line()
        p_weap:button(T("btn.drawn_to_sheath", "Drawn->Sheath"), function()
            local e = ctx.selected_enchant()
            P.copy_drawn_to_sheathed(e)
            ctx.save_stores(); U.sync_enchant_editor_ui()
            bsx.ui.toast(trim_text(T("toast.copied_drawn_to_sheath", "Copied Drawn slot to Sheathed slot"), 155), { level = "ok" })
        end)
        p_weap:same_line()
        p_weap:button(T("btn.sheath_to_drawn", "Sheath->Drawn"), function()
            local e = ctx.selected_enchant()
            P.copy_sheathed_to_drawn(e)
            ctx.save_stores(); U.sync_enchant_editor_ui()
            bsx.ui.toast(trim_text(T("toast.copied_sheath_to_drawn", "Copied Sheathed slot to Drawn slot"), 155), { level = "ok" })
        end)
        p_weap:end_tab()

        p_weap:tab(T("tab.on_hit_kill", "On-Hit & Kill"))
        weap_widgets.req_act = p_weap:checkbox(T("chk.only_while_active", "Only While Active"), true, function(v) ctx.selected_enchant().require_active = (v == true); ctx.save_stores() end)
        weap_widgets.chance = p_weap:slider(T("lbl.proc_chance", "Proc Chance (%)"), 5, 100, 100, function(v) ctx.selected_enchant().proc_chance = math.floor(v + 0.5); ctx.save_stores() end)
        weap_widgets.cd = p_weap:slider(T("lbl.proc_cd", "Internal Cooldown (s)"), 0.05, 10.0, 0.65, function(v) ctx.selected_enchant().proc_cd = v; ctx.save_stores() end)
        weap_widgets.flat = p_weap:slider(T("lbl.flat_dmg", "Flat Bonus Damage"), 0, 20000, 15, function(v) ctx.selected_enchant().proc_flat_dmg = math.floor(v + 0.5); ctx.save_stores() end)
        weap_widgets.pct = p_weap:slider(T("lbl.pct_dmg", "Hit Damage Scaling"), 0.0, 2.0, 0.15, function(v) ctx.selected_enchant().proc_pct_dmg = v; ctx.save_stores() end)
        weap_widgets.spl_dmg = p_weap:slider(T("lbl.splash_dmg", "On-Hit Splash Dmg"), 0, 20000, 10, function(v) ctx.selected_enchant().splash_dmg = math.floor(v + 0.5); ctx.save_stores() end)
        weap_widgets.spl_rad = p_weap:slider(T("lbl.splash_rad", "Splash Radius (m)"), 0.0, 15.0, 3.8, function(v) ctx.selected_enchant().splash_radius = v; ctx.save_stores() end)
        weap_widgets.kb = p_weap:slider(T("lbl.knockback", "On-Hit Knockback"), -10.0, 16.0, 2.5, function(v) ctx.selected_enchant().knockback = v; ctx.save_stores() end)
        weap_widgets.groggy = p_weap:slider(T("lbl.groggy", "On-Hit Groggy"), 0, 400, 45, function(v) ctx.selected_enchant().groggy = math.floor(v + 0.5); ctx.save_stores() end)
        weap_widgets.heal = p_weap:slider(T("lbl.self_heal", "On-Hit Self Heal"), 0, 8000, 0, function(v) ctx.selected_enchant().heal_self = math.floor(v + 0.5); ctx.save_stores() end)
        weap_widgets.hitstop = p_weap:slider(T("lbl.hitstop", "On-Hit Hitstop (ms)"), 0, 200, 0, function(v) ctx.selected_enchant().hitstop_ms = math.floor(v + 0.5); ctx.save_stores() end)
        p_weap:input_text(T("lbl.search_buff", "Search BuffInfo"), ctx.buff_search_query or "", function(q)
            ctx.buff_search_query = tostring(q or "")
            if game.buffs and game.buffs.find and #q >= 2 then
                local ok, res = pcall(game.buffs.find, q, 25)
                if ok and type(res) == "table" and #res > 0 then
                    ctx.buff_candidates = res
                    sync_buff_listbox()
                end
            end
        end)
        weap_widgets.buff_combo = p_weap:listbox(T("lbl.on_hit_buff", "On-Hit Buff Row"), { { label = T("common.search_buff_hint", "(Search BuffInfo above)"), category = "" } }, { height = 84, searchable = false }, function(i)
            ctx.selected_enchant().buff_row = (i and i > 1 and ctx.buff_candidates[i - 1]) and ctx.buff_candidates[i - 1].row or 0; ctx.save_stores()
        end)
        weap_widgets.hit_fx = p_weap:input_text(T("lbl.on_hit_fx", "On-Hit .effect"), "", function(t) ctx.selected_enchant().hit_effect = t; ctx.save_stores() end)
        p_weap:same_line()
        p_weap:button(T("btn.use_selected", "Use Selected") .. "##wh", function() ctx.selected_enchant().hit_effect = ctx.selected_vfx_path; ctx.save_stores(); U.sync_enchant_editor_ui() end)
        weap_widgets.kill_fx = p_weap:input_text(T("lbl.on_kill_fx", "On-Kill .effect"), "", function(t) ctx.selected_enchant().kill_effect = t; ctx.save_stores() end)
        p_weap:same_line()
        p_weap:button(T("btn.use_selected", "Use Selected") .. "##wk", function() ctx.selected_enchant().kill_effect = ctx.selected_vfx_path; ctx.save_stores(); U.sync_enchant_editor_ui() end)
        weap_widgets.kill_dmg = p_weap:slider(T("lbl.on_kill_dmg", "On-Kill Splash Dmg"), 0, 25000, 25, function(v) ctx.selected_enchant().kill_splash_dmg = math.floor(v + 0.5); ctx.save_stores() end)
        p_weap:end_tab()
        p_weap:end_tab_bar()
    end

    local function bind_assets_ui(assets_ui)
        p_assets = assets_ui.p_assets
        vfx_sel_lbl = assets_ui.vfx_sel_lbl
        vfx_listbox = assets_ui.vfx_listbox
        cap_lbl = assets_ui.cap_lbl
        socks_lbl = assets_ui.socks_lbl
        active_lbl = assets_ui.active_lbl
        diag_lbl = assets_ui.diag_lbl
        weap_widgets.only_low_hp = assets_ui.only_low_hp
        weap_widgets.low_hp = assets_ui.low_hp
        weap_widgets.only_surge = assets_ui.only_surge
        weap_widgets.surge = assets_ui.surge
        weap_widgets.req_hk = assets_ui.req_hk
        weap_hk_cap = assets_ui.weap_hk_cap
        weap_widgets.hk_in = assets_ui.hk_in
        weap_widgets.replay = assets_ui.replay
    end

    -- PANEL 1: Weapon Enchants (checkbox triggers, any .effect picker, color/glow/intensity, 3D gizmo)
    p_weap = bsx.ui.panel(T("panel.weapons_title", "Weapon Enchants"))
    p_weap:set_theme(THEME_DARK)
    populate_weap_panel()

    -- PANEL 2: Weapon VFX: Assets & Diag (modularized in ui_assets.lua)
    bind_assets_ui(assets_mod.build(ctx, P, C, U, THEME_DARK))

    function U.rebuild_ui()
        if p_weap then
            p_weap:set_title(T("panel.weapons_title", "Weapon Enchants"))
            p_weap:clear()
            populate_weap_panel()
        end
        if p_assets then
            p_assets:set_title(T("panel.assets_title", "Weapon VFX: Assets & Diag"))
            p_assets:clear()
            bind_assets_ui(assets_mod.populate(p_assets, ctx, P, C, U))
        end
        U.sync_enchant_editor_ui()
        sync_buff_listbox()
        if ctx.vfx_catalog_loaded then
            U.refresh_vfx_browser(ctx.vfx_query, true)
        end
        if last_diag_args then
            U.update_diag(last_diag_args[1], last_diag_args[2], last_diag_args[3], last_diag_args[4], last_diag_args[5])
        end
    end

    return U
end

return M
