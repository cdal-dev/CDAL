-- Overlay UI panels, quick element presets, sizing controls, exclusions, and color theme picker for dps_meter.
local M = {}

function M.build(ctx)
    local T = ctx.T
    local L = ctx.L
    local cfg = ctx.cfg
    local save_cfg = ctx.save_cfg
    local rgba_tbl = T.rgba_tbl

    -- Panel 1: Pinned Combat Meter HUD (2 widgets)
    local hud = bsx.ui.panel(L("panel.hud"), { hud = true, open = cfg.hud_pinned })
    hud:set_theme({ accent = "#E03131", header = "#1C1E26", child_bg = "#0E1016CC", border = "#3A3E4C" })

    -- Panel 2: Dedicated Nameplates & Elements panel (2 tabs, safely < 128 widgets)
    local np = bsx.ui.panel(L("panel.nameplates"))
    np:set_theme({ accent = "#E03131", header = "#1C1E26", child_bg = "#12141B", border = "#323644" })

    -- Panel 3: Combat Text, Exclusions & Diagnostics panel (3 tabs, safely < 128 widgets)
    local panel = bsx.ui.panel(L("panel.combat_diag"))
    panel:set_theme({ accent = "#E03131", header = "#1C1E26", child_bg = "#12141B", border = "#323644" })

    -- Panel 4: Dedicated Colors & Curated Themes panel (< 40 widgets)
    local cpanel = bsx.ui.panel(L("panel.colors"))
    cpanel:set_theme({ accent = "#E03131", header = "#1C1E26", child_bg = "#12141B", border = "#323644" })

    local w = {}
    local c = {}
    local refs = {
        hud = hud,
        np_panel = np,
        panel = panel,
        cpanel = cpanel,
        w = w,
    }

    local function sync_np_widgets()
        if w.np_preview then np:set_value(w.np_preview, cfg.np_preview) end
        if w.c_preview then cpanel:set_value(w.c_preview, cfg.np_preview) end
        if w.show_name then np:set_value(w.show_name, cfg.np_show_name) end
        if w.show_hp_bar then np:set_value(w.show_hp_bar, cfg.np_show_hp_bar) end
        if w.show_hp_text then np:set_value(w.show_hp_text, cfg.np_show_hp_text) end
        if w.show_stance then np:set_value(w.show_stance, cfg.np_show_stance) end
        if w.show_debuffs then np:set_value(w.show_debuffs, cfg.np_show_debuffs) end
        if w.show_dist then np:set_value(w.show_dist, cfg.np_show_dist) end
        if w.target_badge then np:set_value(w.target_badge, cfg.np_target_badge) end
        if w.bar_style then np:set_value(w.bar_style, cfg.np_bar_style) end
        if w.width then np:set_value(w.width, cfg.np_width) end
        if w.height then np:set_value(w.height, cfg.np_height) end
        if w.stance_h then np:set_value(w.stance_h, cfg.np_stance_height) end
        if w.border then np:set_value(w.border, cfg.np_border) end
        if w.non_tgt then np:set_value(w.non_tgt, cfg.np_non_target_opacity) end
        if w.outline then np:set_value(w.outline, cfg.np_outline) end
        if w.name_pos then np:set_value(w.name_pos, cfg.np_name_pos) end
        if w.name_scale then np:set_value(w.name_scale, cfg.np_name_scale) end
        if w.name_bg then np:set_value(w.name_bg, cfg.np_name_bg) end
        if w.hp_fmt then np:set_value(w.hp_fmt, cfg.np_hp_fmt) end
        if w.hp_pos then np:set_value(w.hp_pos, cfg.np_hp_pos) end
    end

    local function apply_layout_preset(preset_key)
        local p = T.LAYOUT_PRESETS[preset_key]
        if not p then return end
        for k, v in pairs(p) do
            if k ~= "label" and k ~= "label_key" then cfg[k] = v end
        end
        sync_np_widgets()
        ctx.force_poll()
        save_cfg()
        bsx.ui.toast(L("toast.preset_layout", { name = L(p.label_key) }), { level = "ok" })
    end

    local function apply_color_preset(idx, include_layout)
        local p = T.PRESETS[idx]
        if not p then return end
        cfg.preset = idx
        cfg.col_out, cfg.col_crit, cfg.col_in, cfg.col_heal = p.out, p.crit, p.inc, p.heal
        cfg.col_nphp, cfg.col_npneu, cfg.col_npag, cfg.col_nplow = p.hp, p.neutral, p.ag, p.low
        cfg.col_nptgt, cfg.col_npbrd, cfg.col_nptrail, cfg.col_npbg = p.tgt, p.brd, p.trail, p.bg
        cfg.col_npbackdrop, cfg.col_npname, cfg.col_nptext = p.backdrop, p.name, p.hptxt
        cfg.col_npstance = p.stance or "#F4C430FF"

        cpanel:set_value(c.out, rgba_tbl(cfg.col_out))
        cpanel:set_value(c.crit, rgba_tbl(cfg.col_crit))
        cpanel:set_value(c.inc, rgba_tbl(cfg.col_in))
        cpanel:set_value(c.heal, rgba_tbl(cfg.col_heal))
        cpanel:set_value(c.nphp, rgba_tbl(cfg.col_nphp))
        cpanel:set_value(c.npneu, rgba_tbl(cfg.col_npneu))
        cpanel:set_value(c.npag, rgba_tbl(cfg.col_npag))
        cpanel:set_value(c.nplow, rgba_tbl(cfg.col_nplow))
        cpanel:set_value(c.nptgt, rgba_tbl(cfg.col_nptgt))
        cpanel:set_value(c.npbrd, rgba_tbl(cfg.col_npbrd))
        cpanel:set_value(c.nptrail, rgba_tbl(cfg.col_nptrail))
        cpanel:set_value(c.npbg, rgba_tbl(cfg.col_npbg))
        cpanel:set_value(c.npbackdrop, rgba_tbl(cfg.col_npbackdrop))
        cpanel:set_value(c.npname, rgba_tbl(cfg.col_npname))
        cpanel:set_value(c.nptext, rgba_tbl(cfg.col_nptext))
        cpanel:set_value(c.npstance, rgba_tbl(cfg.col_npstance))

        if include_layout then
            cfg.np_bar_style = p.bar_style
            cfg.np_border = p.border
            cfg.np_height = p.height
            cfg.np_width = p.width
            cfg.np_outline = p.outline
            cfg.np_name_bg = p.name_bg
            cfg.np_non_target_opacity = p.non_tgt
            sync_np_widgets()
        end
        save_cfg()
    end

    local function build_all()
        for k in pairs(w) do w[k] = nil end
        for k in pairs(c) do c[k] = nil end

        local font_labels = L.list(T.FONT_LABEL_KEYS)
        local outline_labels = L.list(T.OUTLINE_LABEL_KEYS)

        -- Panel 1: HUD
        refs.hud_l1 = hud:text(L("hud.line1", { state = L("hud.state_idle"), dps = "0", dps5 = "0", sec = "0.0" }))
        refs.hud_l2 = hud:text(L("hud.line2", { dmg = "0", peak = "0", hits = 0, kills = 0 }))

        -- =====================================================================
        -- Panel 2: Nameplates & Elements (Tab 1: Elements & Size, Tab 2: Layout & Text)
        -- =====================================================================
        np:begin_tab_bar("np_tabs")

        np:tab(L("tab.elements_size"))
        np:checkbox(L("check.enemy_np"), cfg.np_enabled, function(v)
            cfg.np_enabled = (v == true); ctx.force_poll(); save_cfg()
        end)
        np:same_line()
        w.np_preview = np:checkbox(L("check.live_preview_plates"), cfg.np_preview, function(v)
            cfg.np_preview = (v == true)
            if w.c_preview then cpanel:set_value(w.c_preview, cfg.np_preview) end
            save_cfg()
        end)
        np:tooltip(L("tooltip.live_preview"))

        np:section(L("sec.quick_presets"))
        np:button(L("layout.hp_only"), function() apply_layout_preset("hp_only") end)
        np:tooltip(L("tooltip.layout_hp_only"))
        np:same_line()
        np:button(L("layout.compact"), function() apply_layout_preset("compact") end)
        np:tooltip(L("tooltip.layout_compact"))
        np:button(L("layout.combat"), function() apply_layout_preset("combat") end)
        np:tooltip(L("tooltip.layout_combat"))
        np:same_line()
        np:button(L("layout.full"), function() apply_layout_preset("full") end)
        np:tooltip(L("tooltip.layout_full"))

        np:section(L("sec.visible_elements"))
        w.show_name = np:checkbox(L("check.show_name"), cfg.np_show_name, function(v)
            cfg.np_show_name = (v == true)
            if cfg.np_show_name and cfg.np_name_pos == 4 then
                cfg.np_name_pos = 1
                if w.name_pos then np:set_value(w.name_pos, 1) end
            end
            save_cfg()
        end)
        np:same_line()
        w.show_hp_bar = np:checkbox(L("check.show_hp_bar"), cfg.np_show_hp_bar, function(v)
            cfg.np_show_hp_bar = (v == true); save_cfg()
        end)
        np:same_line()
        w.show_hp_text = np:checkbox(L("check.show_hp_text"), cfg.np_show_hp_text, function(v)
            cfg.np_show_hp_text = (v == true)
            if cfg.np_show_hp_text and cfg.np_hp_fmt == 5 then
                cfg.np_hp_fmt = 2
                if w.hp_fmt then np:set_value(w.hp_fmt, 2) end
            end
            save_cfg()
        end)
        np:tooltip(L("tooltip.visible_pieces"))

        w.show_stance = np:checkbox(L("check.show_stance"), cfg.np_show_stance, function(v)
            cfg.np_show_stance = (v == true); ctx.force_poll(); save_cfg()
        end)
        np:same_line()
        w.show_debuffs = np:checkbox(L("check.show_debuffs"), cfg.np_show_debuffs, function(v)
            cfg.np_show_debuffs = (v == true); ctx.force_poll(); save_cfg()
        end)
        np:same_line()
        w.show_dist = np:checkbox(L("check.show_dist"), cfg.np_show_dist, function(v)
            cfg.np_show_dist = (v == true); save_cfg()
        end)
        np:tooltip(L("tooltip.stance_buffs"))

        w.target_badge = np:checkbox(L("check.target_chevrons"), cfg.np_target_badge, function(v)
            cfg.np_target_badge = (v == true); save_cfg()
        end)
        np:same_line()
        np:checkbox(L("check.hide_full_hp"), cfg.np_hide_full_hp, function(v)
            cfg.np_hide_full_hp = (v == true); ctx.force_poll(); save_cfg()
        end)

        np:combo(L("combo.show_bars_for"), L.list(T.FILTER_LABEL_KEYS), cfg.np_filter, function(idx)
            cfg.np_filter = idx; ctx.force_poll(); save_cfg()
        end)
        np:tooltip(L("tooltip.show_bars_for"))
        w.bar_style = np:combo(L("combo.bar_style"), L.list(T.BAR_STYLE_KEYS), cfg.np_bar_style, function(idx)
            cfg.np_bar_style = idx; save_cfg()
        end)

        np:section(L("sec.size_layout"))
        w.width = np:slider(L("slider.bar_width"), 40, 280, cfg.np_width, function(v) cfg.np_width = v; save_cfg() end)
        np:tooltip(L("tooltip.bar_width"))
        w.height = np:slider(L("slider.bar_height"), 2, 30, cfg.np_height, function(v) cfg.np_height = v; save_cfg() end)
        np:tooltip(L("tooltip.bar_height"))
        w.stance_h = np:slider(L("slider.stance_height"), 2, 12, cfg.np_stance_height, function(v) cfg.np_stance_height = v; save_cfg() end)
        np:tooltip(L("tooltip.stance_height"))
        w.border = np:slider(L("slider.border_size"), 0, 4, cfg.np_border, function(v) cfg.np_border = v; save_cfg() end)
        np:tooltip(L("tooltip.border_size"))
        np:slider(L("slider.bar_opacity"), 0.25, 1.0, cfg.np_opacity, function(v) cfg.np_opacity = v; save_cfg() end)
        np:tooltip(L("tooltip.bar_opacity"))
        w.non_tgt = np:slider(L("slider.non_tgt_opacity"), 0.25, 1.0, cfg.np_non_target_opacity, function(v) cfg.np_non_target_opacity = v; save_cfg() end)
        np:tooltip(L("tooltip.non_tgt_opacity"))
        np:slider(L("slider.vert_offset"), 0.5, 3.8, cfg.np_head_offset, function(v) cfg.np_head_offset = v; save_cfg() end)
        np:tooltip(L("tooltip.vert_offset"))
        np:slider(L("slider.max_dist"), 10, 90, cfg.np_max_dist, function(v) cfg.np_max_dist = v; ctx.force_poll(); save_cfg() end)
        np:tooltip(L("tooltip.max_dist"))
        np:slider(L("slider.max_plates"), 1, 20, cfg.np_max_bars, function(v) cfg.np_max_bars = math.floor(v + 0.5); ctx.force_poll(); save_cfg() end)
        np:tooltip(L("tooltip.max_plates"))

        np:checkbox(L("check.dist_scale"), cfg.np_dist_scale, function(v) cfg.np_dist_scale = (v == true); save_cfg() end)
        np:same_line()
        np:checkbox(L("check.dist_fade"), cfg.np_dist_fade, function(v) cfg.np_dist_fade = (v == true); save_cfg() end)
        np:same_line()
        np:checkbox(L("check.micro_smooth"), cfg.np_smooth, function(v) cfg.np_smooth = (v == true); save_cfg() end)
        np:tooltip(L("tooltip.micro_smooth"))

        np:checkbox(L("check.scale_hp"), cfg.np_scale_hp, function(v) cfg.np_scale_hp = (v == true); save_cfg() end)
        np:same_line()
        np:checkbox(L("check.hide_map"), cfg.np_hide_map, function(v) cfg.np_hide_map = (v == true); save_cfg() end)
        np:same_line()
        np:checkbox(L("check.hide_menus"), cfg.np_hide_menus, function(v) cfg.np_hide_menus = (v == true); save_cfg() end)
        np:same_line()
        np:checkbox(L("check.hide_cutscenes"), cfg.np_hide_cutscenes, function(v) cfg.np_hide_cutscenes = (v == true); save_cfg() end)

        np:slider(L("slider.prev_x"), 10, 90, cfg.np_prev_x, function(v) cfg.np_prev_x = v; save_cfg() end)
        np:slider(L("slider.prev_y"), 10, 85, cfg.np_prev_y, function(v) cfg.np_prev_y = v; save_cfg() end)
        np:end_tab()

        np:tab(L("tab.layout_text"))
        w.outline = np:combo(L("combo.text_outline"), outline_labels, cfg.np_outline, function(idx) cfg.np_outline = idx; save_cfg() end)
        w.name_pos = np:combo(L("combo.name_pos"), L.list(T.NAME_POS_KEYS), cfg.np_name_pos, function(idx)
            cfg.np_name_pos = idx
            cfg.np_show_name = (idx ~= 4)
            if w.show_name then np:set_value(w.show_name, cfg.np_show_name) end
            save_cfg()
        end)
        np:combo(L("combo.name_align"), L.list(T.ALIGN_KEYS), cfg.np_name_align, function(idx) cfg.np_name_align = idx; save_cfg() end)
        np:combo(L("combo.name_font"), font_labels, cfg.np_name_font, function(idx) cfg.np_name_font = idx; save_cfg() end)
        w.name_scale = np:slider(L("slider.name_size"), 0.55, 2.5, cfg.np_name_scale, function(v) cfg.np_name_scale = v; save_cfg() end)
        np:tooltip(L("tooltip.name_size"))
        np:slider(L("slider.name_gap"), 1, 24, cfg.np_name_gap, function(v) cfg.np_name_gap = v; save_cfg() end)
        w.name_bg = np:checkbox(L("check.name_backdrop"), cfg.np_name_bg, function(v) cfg.np_name_bg = (v == true); save_cfg() end)
        np:separator()
        w.hp_fmt = np:combo(L("combo.hp_fmt"), L.list(T.HP_FMT_KEYS), cfg.np_hp_fmt, function(idx)
            cfg.np_hp_fmt = idx
            cfg.np_show_hp_text = (idx ~= 5)
            if w.show_hp_text then np:set_value(w.show_hp_text, cfg.np_show_hp_text) end
            save_cfg()
        end)
        w.hp_pos = np:combo(L("combo.hp_pos"), L.list(T.HP_POS_KEYS), cfg.np_hp_pos, function(idx) cfg.np_hp_pos = idx; save_cfg() end)
        np:combo(L("combo.hp_font"), font_labels, cfg.np_hp_font, function(idx) cfg.np_hp_font = idx; save_cfg() end)
        np:slider(L("slider.hp_size"), 0.55, 2.2, cfg.np_hp_scale, function(v) cfg.np_hp_scale = v; save_cfg() end)
        np:tooltip(L("tooltip.hp_size"))
        np:separator()
        np:combo(L("combo.debuff_pos"), L.list(T.DEBUFF_POS_KEYS), cfg.np_debuff_pos, function(idx) cfg.np_debuff_pos = idx; save_cfg() end)
        np:combo(L("combo.debuff_style"), L.list(T.DEBUFF_STYLE_KEYS), cfg.np_debuff_style, function(idx) cfg.np_debuff_style = idx; save_cfg() end)
        np:combo(L("combo.debuff_font"), font_labels, cfg.np_debuff_font, function(idx) cfg.np_debuff_font = idx; save_cfg() end)
        np:slider(L("slider.debuff_size"), 0.55, 1.8, cfg.np_debuff_scale, function(v) cfg.np_debuff_scale = v; save_cfg() end)
        np:tooltip(L("tooltip.debuff_size"))
        np:slider(L("slider.debuff_gap"), 2, 24, cfg.np_debuff_gap, function(v) cfg.np_debuff_gap = v; save_cfg() end)
        np:slider(L("slider.max_debuffs"), 1, 6, cfg.np_debuff_max, function(v) cfg.np_debuff_max = math.floor(v + 0.5); ctx.force_poll(); save_cfg() end)
        np:end_tab()

        np:end_tab_bar()

        -- =====================================================================
        -- Panel 3: Combat Text, Exclusions & Diagnostics
        -- =====================================================================
        refs.panel_summary = panel:text(L("hud.summary_idle", { state = L("hud.state_idle"), dps = "0", peak = "0", kills = 0 }))
        panel:begin_tab_bar("dps_tabs")

        panel:tab(L("tab.combat_fct"))
        panel:checkbox(L("check.fct"), cfg.fct_enabled, function(v) cfg.fct_enabled = (v == true); save_cfg() end)
        panel:same_line()
        panel:checkbox(L("check.hud_meter"), cfg.hud_pinned, function(v)
            cfg.hud_pinned = (v == true)
            if hud.set_hud then hud:set_hud(cfg.hud_pinned) end
            save_cfg()
        end)
        panel:same_line()
        panel:checkbox(L("check.hide_fct_map"), cfg.fct_hide_map, function(v) cfg.fct_hide_map = (v == true); save_cfg() end)
        panel:button(L("btn.test_hit"), function()
            ctx.spawn_floater("out", 1420, false, ctx.diag.tgt_key)
            bsx.ui.toast(L("toast.test_hit"), { level = "info" })
        end)
        panel:same_line()
        panel:button(L("btn.test_crit"), function()
            ctx.spawn_floater("out", 6840, true, ctx.diag.tgt_key)
            bsx.ui.toast(L("toast.test_crit"), { level = "ok" })
        end)
        panel:same_line()
        panel:button(L("btn.reset_stats"), ctx.reset_combat)
        panel:separator()
        panel:combo(L("combo.fct_style"), L.list(T.FCT_STYLE_KEYS), cfg.fct_style, function(idx) cfg.fct_style = idx; save_cfg() end)
        panel:combo(L("combo.fct_font"), font_labels, cfg.fct_font, function(idx) cfg.fct_font = idx; save_cfg() end)
        panel:combo(L("combo.fct_outline"), outline_labels, cfg.fct_outline, function(idx) cfg.fct_outline = idx; save_cfg() end)
        panel:slider(L("slider.fct_scale"), 0.7, 3.0, cfg.fct_scale, function(v) cfg.fct_scale = v; save_cfg() end)
        panel:tooltip(L("tooltip.fct_scale"))
        panel:slider(L("slider.fct_dur"), 0.5, 4.0, cfg.fct_dur, function(v) cfg.fct_dur = v; save_cfg() end)
        panel:tooltip(L("tooltip.fct_dur"))
        panel:slider(L("slider.crit_ratio"), 1.5, 8.0, cfg.crit_ratio, function(v) cfg.crit_ratio = v; save_cfg() end)
        panel:tooltip(L("tooltip.crit_ratio"))
        panel:checkbox(L("check.outgoing"), cfg.show_out, function(v) cfg.show_out = (v == true); save_cfg() end)
        panel:same_line()
        panel:checkbox(L("check.incoming"), cfg.show_in, function(v) cfg.show_in = (v == true); save_cfg() end)
        panel:same_line()
        panel:checkbox(L("check.heals"), cfg.show_heal, function(v) cfg.show_heal = (v == true); save_cfg() end)
        panel:checkbox(L("check.nearby_skirmishes"), cfg.include_nearby, function(v) cfg.include_nearby = (v == true); save_cfg() end)
        panel:same_line()
        panel:checkbox(L("check.merge_rapid"), cfg.merge_rapid, function(v) cfg.merge_rapid = (v == true); save_cfg() end)
        panel:end_tab()

        panel:tab(L("tab.exclusions"))
        panel:text(L("text.excl_help"))
        w.excl_in = panel:input_text(L("input.exclude_name"), ctx.get_excl_draft(), function(v) ctx.set_excl_draft(v or "") end, { live = true })
        panel:button(L("btn.add_name"), function() ctx.on_excl_add_draft() end)
        panel:same_line()
        panel:button(L("btn.exclude_target"), function() ctx.on_excl_target() end)
        w.excl_list = panel:listbox(L("list.excluded_names"), ctx.initial_excl_items(), { height = 104, searchable = false }, function(idx)
            ctx.set_excl_sel(idx)
        end)
        panel:button(L("btn.remove_selected"), function() ctx.on_excl_remove() end)
        panel:same_line()
        panel:button(L("btn.clear_all"), function() ctx.on_excl_clear() end)
        panel:separator()
        w.near_list = panel:listbox(L("list.nearby_actors"), ctx.current_near_items(), { height = 104, searchable = true }, function(idx)
            ctx.set_near_sel(idx)
        end)
        panel:button(L("btn.refresh_nearby"), ctx.refresh_near_ui)
        panel:same_line()
        panel:button(L("btn.exclude_nearby"), function() ctx.on_excl_selected_near() end)
        panel:end_tab()

        panel:tab(L("tab.diagnostics"))
        refs.diag_l1 = panel:text(L("diag.waiting"))
        refs.diag_l2 = panel:text(L("diag.stats_init"))
        refs.diag_l3 = panel:text(L("diag.ui_init"))
        refs.diag_l4 = panel:text(L("diag.near_init"))
        panel:button(L("btn.save_settings"), function() save_cfg(true); bsx.ui.toast(L("toast.saved_settings"), { level = "ok" }) end)
        panel:same_line()
        panel:button(L("btn.reset_default"), function()
            apply_color_preset(1, true)
            apply_layout_preset("full")
        end)
        panel:end_tab()

        panel:end_tab_bar()

        -- =====================================================================
        -- Panel 4: Dedicated Colors & Curated Themes
        -- =====================================================================
        local preset_labels = L.list(T.PRESET_LABEL_KEYS)
        cpanel:combo(L("combo.color_preset"), preset_labels, cfg.preset, function(idx)
            apply_color_preset(idx, false)
        end)
        cpanel:button(L("btn.apply_full_theme"), function()
            apply_color_preset(cfg.preset, true)
            local name = L(T.PRESET_LABEL_KEYS[cfg.preset] or "preset.clean_modern")
            bsx.ui.toast(L("toast.applied_theme", { name = name }), { level = "ok" })
        end)
        cpanel:same_line()
        w.c_preview = cpanel:checkbox(L("check.live_preview"), cfg.np_preview, function(v)
            cfg.np_preview = (v == true)
            if w.np_preview then np:set_value(w.np_preview, cfg.np_preview) end
            save_cfg()
        end)
        cpanel:separator()
        cpanel:checkbox(L("check.dyn_hp_grad"), cfg.np_dyn_hp_grad, function(v) cfg.np_dyn_hp_grad = (v == true); save_cfg() end)
        cpanel:slider(L("slider.low_hp_thresh"), 0.10, 0.60, cfg.np_low_hp_thresh, function(v) cfg.np_low_hp_thresh = v; save_cfg() end)
        cpanel:tooltip(L("tooltip.low_hp_thresh"))
        c.nphp = cpanel:color(L("col.hostile_hp"), rgba_tbl(cfg.col_nphp), function(_, h) cfg.col_nphp = h; save_cfg() end)
        c.npneu = cpanel:color(L("col.neutral_hp"), rgba_tbl(cfg.col_npneu), function(_, h) cfg.col_npneu = h; save_cfg() end)
        c.npag = cpanel:color(L("col.aggro_hp"), rgba_tbl(cfg.col_npag), function(_, h) cfg.col_npag = h; save_cfg() end)
        c.nplow = cpanel:color(L("col.low_hp"), rgba_tbl(cfg.col_nplow), function(_, h) cfg.col_nplow = h; save_cfg() end)
        c.npstance = cpanel:color(L("col.stance"), rgba_tbl(cfg.col_npstance), function(_, h) cfg.col_npstance = h; save_cfg() end)
        c.nptgt = cpanel:color(L("col.target_border"), rgba_tbl(cfg.col_nptgt), function(_, h) cfg.col_nptgt = h; save_cfg() end)
        c.npbrd = cpanel:color(L("col.normal_border"), rgba_tbl(cfg.col_npbrd), function(_, h) cfg.col_npbrd = h; save_cfg() end)
        c.nptrail = cpanel:color(L("col.drain_trail"), rgba_tbl(cfg.col_nptrail), function(_, h) cfg.col_nptrail = h; save_cfg() end)
        c.npbg = cpanel:color(L("col.bar_bg"), rgba_tbl(cfg.col_npbg), function(_, h) cfg.col_npbg = h; save_cfg() end)
        c.npbackdrop = cpanel:color(L("col.name_backdrop"), rgba_tbl(cfg.col_npbackdrop), function(_, h) cfg.col_npbackdrop = h; save_cfg() end)
        c.npname = cpanel:color(L("col.enemy_name"), rgba_tbl(cfg.col_npname), function(_, h) cfg.col_npname = h; save_cfg() end)
        c.nptext = cpanel:color(L("col.hp_text"), rgba_tbl(cfg.col_nptext), function(_, h) cfg.col_nptext = h; save_cfg() end)
        cpanel:separator()
        c.out = cpanel:color(L("col.fct_out"), rgba_tbl(cfg.col_out), function(_, h) cfg.col_out = h; save_cfg() end)
        c.crit = cpanel:color(L("col.fct_crit"), rgba_tbl(cfg.col_crit), function(_, h) cfg.col_crit = h; save_cfg() end)
        c.inc = cpanel:color(L("col.fct_in"), rgba_tbl(cfg.col_in), function(_, h) cfg.col_in = h; save_cfg() end)
        c.heal = cpanel:color(L("col.fct_heal"), rgba_tbl(cfg.col_heal), function(_, h) cfg.col_heal = h; save_cfg() end)
        cpanel:button(L("btn.save_colors"), function() save_cfg(true); bsx.ui.toast(L("toast.saved_colors"), { level = "ok" }) end)
    end

    build_all()

    function refs.rebuild()
        hud:set_title(L("panel.hud"))
        hud:clear()
        np:set_title(L("panel.nameplates"))
        np:clear()
        panel:set_title(L("panel.combat_diag"))
        panel:clear()
        cpanel:set_title(L("panel.colors"))
        cpanel:clear()
        build_all()
    end

    return refs
end

return M
