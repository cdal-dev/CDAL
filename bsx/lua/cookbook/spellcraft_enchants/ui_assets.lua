-- Panel 2 (VFX Browser, Extra Triggers, Diagnostics) for Weapon Enchants & VFX Studio.
local M = {}

function M.populate(p_assets, ctx, P, C, U)
    local trim_text = P.trim_text
    local function T(k, v, fb) return P.tr(ctx, k, v, fb) end
    local filter_cats = P.tr_list(ctx, P.FILTER_CATEGORY_KEYS, P.FILTER_CATEGORIES)
    local e_cur = ctx.selected_enchant()

    p_assets:begin_tab_bar("asset_tabs")

    p_assets:tab(T("tab.vfx_browser", "VFX Browser"))
    local init_vfx_txt = (#(ctx.selected_vfx_path or "") > 0)
        and trim_text(T("lbl.vfx_selected", { path = ctx.selected_vfx_path }, "VFX: {path}"), 240)
        or T("lbl.vfx_loading", "VFX: (loading...)")
    local vfx_sel_lbl = p_assets:text(init_vfx_txt)
    p_assets:input_text(T("lbl.filter_effect", "Filter .effect"), ctx.vfx_query or "", function(q) U.refresh_vfx_browser(q) end, { live = true })
    p_assets:combo(T("lbl.category", "Category"), filter_cats, ctx.vfx_filter_cat or 1, function(i) ctx.vfx_filter_cat = i; U.refresh_vfx_browser(ctx.vfx_query) end)
    p_assets:same_line()
    p_assets:checkbox(T("chk.hide_noise", "Hide Smoke/Dust"), ctx.vfx_hide_noise ~= false, function(v) ctx.vfx_hide_noise = (v == true); U.refresh_vfx_browser(ctx.vfx_query) end)
    local vfx_listbox = p_assets:listbox(T("lbl.game_catalog", "Game .effect Catalog"), {}, { height = 200, searchable = false }, function(idx)
        local path = ctx.vfx_browser_paths[idx]
        if path then
            ctx.selected_vfx_path = path
            p_assets:set_text(vfx_sel_lbl, trim_text(T("lbl.vfx_selected", { path = path }, "VFX: {path}"), 240))
        end
    end)
    p_assets:button(T("btn.preview_ahead", "Preview Ahead (3.5s)"), function() ctx.preview_vfx(ctx.selected_vfx_path, "front") end)
    p_assets:same_line()
    p_assets:button(T("btn.attach_socket", "Attach Socket (4s)"), function() ctx.preview_vfx(ctx.selected_vfx_path, "weapon", nil, ctx.selected_enchant()) end)
    p_assets:button(T("btn.to_aura", "-> Weapon Aura"), function() ctx.selected_enchant().effect = ctx.selected_vfx_path; ctx.save_stores(); U.sync_enchant_editor_ui() end)
    p_assets:same_line()
    p_assets:button(T("btn.to_hit", "-> Weapon Hit"), function() ctx.selected_enchant().hit_effect = ctx.selected_vfx_path; ctx.save_stores(); U.sync_enchant_editor_ui() end)
    p_assets:same_line()
    p_assets:button(T("btn.to_kill", "-> Weapon Kill"), function() ctx.selected_enchant().kill_effect = ctx.selected_vfx_path; ctx.save_stores(); U.sync_enchant_editor_ui() end)
    p_assets:end_tab()

    p_assets:tab(T("tab.extra_triggers", "Extra Triggers"))
    local only_low_hp = p_assets:checkbox(T("chk.only_low_hp", "Only Below Low-HP"), e_cur.only_low_hp == true, function(v) ctx.selected_enchant().only_low_hp = (v == true); ctx.save_stores() end)
    local low_hp = p_assets:slider(T("lbl.low_hp_pct", "Low-HP Threshold"), 0.10, 0.90, e_cur.low_hp_pct or 0.45, function(v) ctx.selected_enchant().low_hp_pct = v; ctx.save_stores() end)
    local only_surge = p_assets:checkbox(T("chk.only_guard_surge", "Only After Guard/Evade"), e_cur.only_guard_surge == true, function(v) ctx.selected_enchant().only_guard_surge = (v == true); ctx.save_stores() end)
    local surge = p_assets:slider(T("lbl.surge_dur", "Guard/Evade Surge (s)"), 1.0, 20.0, e_cur.surge_dur or 6.0, function(v) ctx.selected_enchant().surge_dur = v; ctx.save_stores() end)
    local req_hk = p_assets:checkbox(T("chk.require_hotkey", "Require Hotkey Toggle"), e_cur.require_hotkey == true, function(v) ctx.selected_enchant().require_hotkey = (v == true); ctx.save_stores() end)
    local hk_in
    local weap_hk_cap = p_assets:hotkey(T("lbl.toggle_hotkey", "Toggle Hotkey"), e_cur.hotkey or "", function(ch)
        ctx.selected_enchant().hotkey = ch or ""; p_assets:set_value(hk_in, ch or "")
        ctx.save_stores(); ctx.rebuild_hotkeys()
    end)
    hk_in = p_assets:input_text(T("lbl.hotkey_text", "Hotkey Text"), e_cur.hotkey or "", function(t)
        ctx.selected_enchant().hotkey = t; p_assets:set_value(weap_hk_cap, t); ctx.save_stores(); ctx.rebuild_hotkeys()
    end)
    p_assets:button(T("btn.toggle_active_now", "Toggle Active Now"), function()
        local e = ctx.selected_enchant()
        e.manual_active = not e.manual_active
        ctx.save_stores(); U.sync_enchant_editor_ui()
    end)
    local replay = p_assets:checkbox(T("chk.auto_replay", "Auto-Replay Loop"), e_cur.auto_replay ~= false, function(v) ctx.selected_enchant().auto_replay = (v == true); ctx.save_stores() end)
    p_assets:end_tab()

    p_assets:tab(T("tab.diagnostics", "Diagnostics"))
    local cap_lbl = p_assets:text(T("lbl.vfx_api_waiting", "VFX API: waiting..."))
    local socks_lbl = p_assets:text(T("lbl.sockets_waiting", "Sockets: waiting..."))
    local active_lbl = p_assets:text(T("lbl.active_vfx_init", "Active VFX: 0"))
    local diag_msg = ctx.get_diag_text and ctx.get_diag_text() or (ctx.last_diag_str or "")
    local diag_lbl = p_assets:text(trim_text(T("lbl.diag_line", { msg = diag_msg }, "Diag: {msg}"), 240))
    p_assets:button(T("btn.stop_all_vfx", "Stop All VFX"), function() ctx.stop_all() end)
    p_assets:button(T("btn.reset_enchants", "Reset Weapon Enchants"), function()
        for id in pairs(ctx.enchant_runtime) do ctx.stop_enchant_vfx(id, 0.05) end
        ctx.enchants = P.default_enchants(ctx)
        ctx.sel_ench_idx = 1
        ctx.save_stores(); U.sync_enchant_editor_ui(); ctx.rebuild_hotkeys()
        bsx.ui.toast(trim_text(T("toast.reset_defaults", "Reset Weapon Enchants to defaults"), 155), { level = "ok" })
    end)
    p_assets:end_tab()
    p_assets:end_tab_bar()

    return {
        p_assets = p_assets,
        vfx_sel_lbl = vfx_sel_lbl,
        vfx_listbox = vfx_listbox,
        cap_lbl = cap_lbl,
        socks_lbl = socks_lbl,
        active_lbl = active_lbl,
        diag_lbl = diag_lbl,
        only_low_hp = only_low_hp,
        low_hp = low_hp,
        only_surge = only_surge,
        surge = surge,
        req_hk = req_hk,
        weap_hk_cap = weap_hk_cap,
        hk_in = hk_in,
        replay = replay,
    }
end

function M.build(ctx, P, C, U, theme_dark)
    local p_assets = bsx.ui.panel(P.tr(ctx, "panel.assets_title", "Weapon VFX: Assets & Diag"))
    p_assets:set_theme(theme_dark)
    return M.populate(p_assets, ctx, P, C, U)
end

return M
