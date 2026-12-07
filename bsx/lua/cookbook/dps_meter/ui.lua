-- Overlay UI panels, quick element presets, sizing controls, exclusions, and color theme picker for dps_meter.
local M = {}

function M.build(ctx)
    local T = ctx.T
    local cfg = ctx.cfg
    local save_cfg = ctx.save_cfg
    local rgba_tbl = T.rgba_tbl

    -- Panel 1: Pinned Combat Meter HUD (2 widgets)
    local hud = bsx.ui.panel("Combat Meter", { hud = true, open = cfg.hud_pinned })
    hud:set_theme({ accent = "#E03131", header = "#1C1E26", child_bg = "#0E1016CC", border = "#3A3E4C" })
    local hud_l1 = hud:text("IDLE | DPS: 0 | 5s: 0 | 0.0s")
    local hud_l2 = hud:text("Dmg: 0 | Peak: 0 | Hits: 0 | Kills: 0")

    -- Panel 2: Dedicated Nameplates & Elements panel (2 tabs, safely < 128 widgets)
    local np = bsx.ui.panel("Nameplates & Elements")
    np:set_theme({ accent = "#E03131", header = "#1C1E26", child_bg = "#12141B", border = "#323644" })

    -- Panel 3: Combat Text, Exclusions & Diagnostics panel (3 tabs, safely < 128 widgets)
    local panel = bsx.ui.panel("Combat Text & Diagnostics")
    panel:set_theme({ accent = "#E03131", header = "#1C1E26", child_bg = "#12141B", border = "#323644" })
    local panel_summary = panel:text("IDLE | DPS: 0 | Peak: 0 | Kills: 0")

    -- Panel 4: Dedicated Colors & Curated Themes panel (< 40 widgets)
    local cpanel = bsx.ui.panel("Nameplate Colors & Themes")
    cpanel:set_theme({ accent = "#E03131", header = "#1C1E26", child_bg = "#12141B", border = "#323644" })

    local w = {}
    local c = {}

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
            if k ~= "label" then cfg[k] = v end
        end
        sync_np_widgets()
        ctx.force_poll()
        save_cfg()
        bsx.ui.toast("Nameplate preset: " .. p.label, { level = "ok" })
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

    -- =========================================================================
    -- Panel 2: Nameplates & Elements (Tab 1: Elements & Size, Tab 2: Layout & Text)
    -- =========================================================================
    np:begin_tab_bar("np_tabs")

    np:tab("Elements & Size")
    np:checkbox("Enemy Nameplates", cfg.np_enabled, function(v)
        cfg.np_enabled = (v == true); ctx.force_poll(); save_cfg()
    end)
    np:same_line()
    w.np_preview = np:checkbox("Live Preview Plates", cfg.np_preview, function(v)
        cfg.np_preview = (v == true)
        if w.c_preview then cpanel:set_value(w.c_preview, cfg.np_preview) end
        save_cfg()
    end)
    np:tooltip("Shows 3 sample plates on screen so element toggles and bar sizing can be tuned live.")

    np:section("Quick Presets")
    np:button("HP Bar Only (Minimal)", function() apply_layout_preset("hp_only") end)
    np:tooltip("Hides name, numbers, stance, buffs, and distance; draws only a compact 104x7 HP bar.")
    np:same_line()
    np:button("Compact (Name + HP)", function() apply_layout_preset("compact") end)
    np:tooltip("Clean enemy name above a slim 132x9 HP bar with no extra text, stance, or buffs.")
    np:button("Combat (Name + HP + Stance)", function() apply_layout_preset("combat") end)
    np:tooltip("Enemy name, HP percent, HP bar, and stance/groggy bar; hides buff strip and distance.")
    np:same_line()
    np:button("Full (All Elements)", function() apply_layout_preset("full") end)
    np:tooltip("Enables name, HP bar, HP numbers, stance/groggy bar, buffs/debuffs, distance, and chevrons.")

    np:section("Visible Elements")
    w.show_name = np:checkbox("Show Name", cfg.np_show_name, function(v)
        cfg.np_show_name = (v == true)
        if cfg.np_show_name and cfg.np_name_pos == 4 then
            cfg.np_name_pos = 1
            if w.name_pos then np:set_value(w.name_pos, 1) end
        end
        save_cfg()
    end)
    np:same_line()
    w.show_hp_bar = np:checkbox("Show HP Bar", cfg.np_show_hp_bar, function(v)
        cfg.np_show_hp_bar = (v == true); save_cfg()
    end)
    np:same_line()
    w.show_hp_text = np:checkbox("Show HP Numbers / %", cfg.np_show_hp_text, function(v)
        cfg.np_show_hp_text = (v == true)
        if cfg.np_show_hp_text and cfg.np_hp_fmt == 5 then
            cfg.np_hp_fmt = 2
            if w.hp_fmt then np:set_value(w.hp_fmt, 2) end
        end
        save_cfg()
    end)
    np:tooltip("Toggle individual nameplate pieces. Turn off Name, HP Numbers, Stance, and Buffs for HP bar only.")

    w.show_stance = np:checkbox("Show Stance / Groggy Bar", cfg.np_show_stance, function(v)
        cfg.np_show_stance = (v == true); ctx.force_poll(); save_cfg()
    end)
    np:same_line()
    w.show_debuffs = np:checkbox("Show Buffs / Debuffs", cfg.np_show_debuffs, function(v)
        cfg.np_show_debuffs = (v == true); ctx.force_poll(); save_cfg()
    end)
    np:same_line()
    w.show_dist = np:checkbox("Show Distance", cfg.np_show_dist, function(v)
        cfg.np_show_dist = (v == true); save_cfg()
    end)
    np:tooltip("Stance bar tracks enemy guard/KnockOut and groggy stagger state; Buffs show active status pills.")

    w.target_badge = np:checkbox("Target Chevrons", cfg.np_target_badge, function(v)
        cfg.np_target_badge = (v == true); save_cfg()
    end)
    np:same_line()
    np:checkbox("Hide Full-HP Out of Combat", cfg.np_hide_full_hp, function(v)
        cfg.np_hide_full_hp = (v == true); ctx.force_poll(); save_cfg()
    end)

    np:combo("Show Bars For", T.FILTER_LABELS, cfg.np_filter, function(idx)
        cfg.np_filter = idx; ctx.force_poll(); save_cfg()
    end)
    np:tooltip("Choose which actors get plates: Combat/Aggro Only, Hostile, Nearby, or Target Only.")
    w.bar_style = np:combo("Bar Style", T.BAR_STYLE_LABELS, cfg.np_bar_style, function(idx)
        cfg.np_bar_style = idx; save_cfg()
    end)

    np:section("Size, Layout & Speed")
    w.width = np:slider("Bar Width (px)", 40, 280, cfg.np_width, function(v) cfg.np_width = v; save_cfg() end)
    np:tooltip("Horizontal HP bar width.\nLower (40-110): small compact bar.\nHigher (180+): wide boss-style bar.")
    w.height = np:slider("Bar Height (px)", 2, 30, cfg.np_height, function(v) cfg.np_height = v; save_cfg() end)
    np:tooltip("Vertical HP bar thickness.\nLower (3-8): slim minimal bar.\nHigher (14+): chunky readable bar.")
    w.stance_h = np:slider("Stance Bar Height (px)", 2, 12, cfg.np_stance_height, function(v) cfg.np_stance_height = v; save_cfg() end)
    np:tooltip("Height of the Stance / Groggy strip under the HP bar.\nLower: hairline bar.\nHigher: bold bar.")
    w.border = np:slider("Border Size (0=Frameless)", 0, 4, cfg.np_border, function(v) cfg.np_border = v; save_cfg() end)
    np:tooltip("Frame thickness around bars.\nLower (0): frameless minimal.\nHigher (2-4): crisp framed edge.")
    np:slider("Bar Opacity", 0.25, 1.0, cfg.np_opacity, function(v) cfg.np_opacity = v; save_cfg() end)
    np:tooltip("Master plate opacity.\nLower: subtle translucent bars.\nHigher: solid opaque bars.")
    w.non_tgt = np:slider("Non-Target Opacity", 0.25, 1.0, cfg.np_non_target_opacity, function(v) cfg.np_non_target_opacity = v; save_cfg() end)
    np:tooltip("Opacity multiplier for non-targeted enemies.\nLower: dims background foes.\nHigher: uniform brightness.")
    np:slider("Vertical Offset (m)", 0.5, 3.8, cfg.np_head_offset, function(v) cfg.np_head_offset = v; save_cfg() end)
    np:tooltip("Height above actor feet in meters.\nLower: closer to torso/head.\nHigher: floats higher above tall foes.")
    np:slider("Max Distance (m)", 10, 90, cfg.np_max_dist, function(v) cfg.np_max_dist = v; ctx.force_poll(); save_cfg() end)
    np:tooltip("Maximum range to show nameplates.\nLower: only close melee fights.\nHigher: distant enemies visible.")
    np:slider("Max Nameplates", 1, 20, cfg.np_max_bars, function(v) cfg.np_max_bars = math.floor(v + 0.5); ctx.force_poll(); save_cfg() end)
    np:tooltip("Cap on simultaneous nameplates.\nLower: minimal clutter and faster frame time.\nHigher: large crowds.")

    np:checkbox("Distance Scale", cfg.np_dist_scale, function(v) cfg.np_dist_scale = (v == true); save_cfg() end)
    np:same_line()
    np:checkbox("Distance Fade", cfg.np_dist_fade, function(v) cfg.np_dist_fade = (v == true); save_cfg() end)
    np:same_line()
    np:checkbox("Micro-Smoothing", cfg.np_smooth, function(v) cfg.np_smooth = (v == true); save_cfg() end)
    np:tooltip("OFF (Recommended): crisp zero-lag lock at full FPS.\nON: tight micro-jitter filter only.")

    np:checkbox("Scale HP (/1000)", cfg.np_scale_hp, function(v) cfg.np_scale_hp = (v == true); save_cfg() end)
    np:same_line()
    np:checkbox("Hide on Map", cfg.np_hide_map, function(v) cfg.np_hide_map = (v == true); save_cfg() end)
    np:same_line()
    np:checkbox("Hide on Menus", cfg.np_hide_menus, function(v) cfg.np_hide_menus = (v == true); save_cfg() end)
    np:same_line()
    np:checkbox("Hide in Cutscenes", cfg.np_hide_cutscenes, function(v) cfg.np_hide_cutscenes = (v == true); save_cfg() end)

    np:slider("Preview X (%)", 10, 90, cfg.np_prev_x, function(v) cfg.np_prev_x = v; save_cfg() end)
    np:slider("Preview Y (%)", 10, 85, cfg.np_prev_y, function(v) cfg.np_prev_y = v; save_cfg() end)
    np:end_tab()

    np:tab("Layout & Text")
    w.outline = np:combo("Text Outline / Shadow", T.OUTLINE_LABELS, cfg.np_outline, function(idx) cfg.np_outline = idx; save_cfg() end)
    w.name_pos = np:combo("Name Position", T.NAME_POS_LABELS, cfg.np_name_pos, function(idx)
        cfg.np_name_pos = idx
        cfg.np_show_name = (idx ~= 4)
        if w.show_name then np:set_value(w.show_name, cfg.np_show_name) end
        save_cfg()
    end)
    np:combo("Name Alignment", T.ALIGN_LABELS, cfg.np_name_align, function(idx) cfg.np_name_align = idx; save_cfg() end)
    np:combo("Name Font", T.FONT_LABELS, cfg.np_name_font, function(idx) cfg.np_name_font = idx; save_cfg() end)
    w.name_scale = np:slider("Name Size", 0.55, 2.5, cfg.np_name_scale, function(v) cfg.np_name_scale = v; save_cfg() end)
    np:tooltip("Text scale for actor names.\nLower: compact subtle label.\nHigher: bold distant label.")
    np:slider("Name Gap (px)", 1, 24, cfg.np_name_gap, function(v) cfg.np_name_gap = v; save_cfg() end)
    w.name_bg = np:checkbox("Name / Glass Backdrop", cfg.np_name_bg, function(v) cfg.np_name_bg = (v == true); save_cfg() end)
    np:separator()
    w.hp_fmt = np:combo("HP Text Format", T.HP_FMT_LABELS, cfg.np_hp_fmt, function(idx)
        cfg.np_hp_fmt = idx
        cfg.np_show_hp_text = (idx ~= 5)
        if w.show_hp_text then np:set_value(w.show_hp_text, cfg.np_show_hp_text) end
        save_cfg()
    end)
    w.hp_pos = np:combo("HP Text Position", T.HP_POS_LABELS, cfg.np_hp_pos, function(idx) cfg.np_hp_pos = idx; save_cfg() end)
    np:combo("HP Font", T.FONT_LABELS, cfg.np_hp_font, function(idx) cfg.np_hp_font = idx; save_cfg() end)
    np:slider("HP Size", 0.55, 2.2, cfg.np_hp_scale, function(v) cfg.np_hp_scale = v; save_cfg() end)
    np:tooltip("Text scale for HP numbers and percentages.\nLower: small subtle value.\nHigher: large readout.")
    np:separator()
    np:combo("Debuff Position", T.DEBUFF_POS_LABELS, cfg.np_debuff_pos, function(idx) cfg.np_debuff_pos = idx; save_cfg() end)
    np:combo("Debuff Style", T.DEBUFF_STYLE_LABELS, cfg.np_debuff_style, function(idx) cfg.np_debuff_style = idx; save_cfg() end)
    np:combo("Debuff Font", T.FONT_LABELS, cfg.np_debuff_font, function(idx) cfg.np_debuff_font = idx; save_cfg() end)
    np:slider("Debuff Size", 0.55, 1.8, cfg.np_debuff_scale, function(v) cfg.np_debuff_scale = v; save_cfg() end)
    np:tooltip("Scale of active buff and debuff tags.\nLower: compact pills.\nHigher: larger readable tags.")
    np:slider("Debuff Gap (px)", 2, 24, cfg.np_debuff_gap, function(v) cfg.np_debuff_gap = v; save_cfg() end)
    np:slider("Max Debuffs", 1, 6, cfg.np_debuff_max, function(v) cfg.np_debuff_max = math.floor(v + 0.5); ctx.force_poll(); save_cfg() end)
    np:end_tab()

    np:end_tab_bar()

    -- =========================================================================
    -- Panel 3: Combat Text, Exclusions & Diagnostics
    -- =========================================================================
    panel:begin_tab_bar("dps_tabs")

    panel:tab("Combat & FCT")
    panel:checkbox("Floating Combat Text", cfg.fct_enabled, function(v) cfg.fct_enabled = (v == true); save_cfg() end)
    panel:same_line()
    panel:checkbox("HUD Meter", cfg.hud_pinned, function(v)
        cfg.hud_pinned = (v == true)
        if hud.set_hud then hud:set_hud(cfg.hud_pinned) end
        save_cfg()
    end)
    panel:same_line()
    panel:checkbox("Hide FCT on Map/Menus", cfg.fct_hide_map, function(v) cfg.fct_hide_map = (v == true); save_cfg() end)
    panel:button("Test Hit", function()
        ctx.spawn_floater("out", 1420, false, ctx.diag.tgt_key)
        bsx.ui.toast("Spawned test hit floater", { level = "info" })
    end)
    panel:same_line()
    panel:button("Test Crit", function()
        ctx.spawn_floater("out", 6840, true, ctx.diag.tgt_key)
        bsx.ui.toast("Spawned test crit floater", { level = "ok" })
    end)
    panel:same_line()
    panel:button("Reset Stats", ctx.reset_combat)
    panel:separator()
    panel:combo("FCT Style", T.FCT_STYLES, cfg.fct_style, function(idx) cfg.fct_style = idx; save_cfg() end)
    panel:combo("FCT Font", T.FONT_LABELS, cfg.fct_font, function(idx) cfg.fct_font = idx; save_cfg() end)
    panel:combo("FCT Outline", T.OUTLINE_LABELS, cfg.fct_outline, function(idx) cfg.fct_outline = idx; save_cfg() end)
    panel:slider("FCT Scale", 0.7, 3.0, cfg.fct_scale, function(v) cfg.fct_scale = v; save_cfg() end)
    panel:tooltip("Size of floating combat damage numbers.\nLower: compact numbers.\nHigher: dramatic arcade hits.")
    panel:slider("FCT Duration (s)", 0.5, 4.0, cfg.fct_dur, function(v) cfg.fct_dur = v; save_cfg() end)
    panel:tooltip("How long floating numbers stay visible.\nLower: clears fast.\nHigher: lingers longer.")
    panel:slider("Crit Ratio", 1.5, 8.0, cfg.crit_ratio, function(v) cfg.crit_ratio = v; save_cfg() end)
    panel:tooltip("Damage multiple above average hit treated as a crit highlight.\nLower: more crits.\nHigher: only huge spikes.")
    panel:checkbox("Outgoing", cfg.show_out, function(v) cfg.show_out = (v == true); save_cfg() end)
    panel:same_line()
    panel:checkbox("Incoming", cfg.show_in, function(v) cfg.show_in = (v == true); save_cfg() end)
    panel:same_line()
    panel:checkbox("Heals", cfg.show_heal, function(v) cfg.show_heal = (v == true); save_cfg() end)
    panel:checkbox("Nearby Skirmishes", cfg.include_nearby, function(v) cfg.include_nearby = (v == true); save_cfg() end)
    panel:same_line()
    panel:checkbox("Merge Rapid Hits (0.18s)", cfg.merge_rapid, function(v) cfg.merge_rapid = (v == true); save_cfg() end)
    panel:end_tab()

    panel:tab("Exclusions")
    panel:text("Hide matching nameplates (case-insensitive substring, saved to settings.ini).")
    w.excl_in = panel:input_text("Exclude Name", "", function(v) ctx.set_excl_draft(v or "") end, { live = true })
    panel:button("Add Name", function() ctx.on_excl_add_draft() end)
    panel:same_line()
    panel:button("Exclude Current Target", function() ctx.on_excl_target() end)
    w.excl_list = panel:listbox("Excluded Names", ctx.initial_excl_items(), { height = 104, searchable = false }, function(idx)
        ctx.set_excl_sel(idx)
    end)
    panel:button("Remove Selected", function() ctx.on_excl_remove() end)
    panel:same_line()
    panel:button("Clear All", function() ctx.on_excl_clear() end)
    panel:separator()
    w.near_list = panel:listbox("Nearby Actors", { "(enter world / Refresh Nearby)" }, { height = 104, searchable = true }, function(idx)
        ctx.set_near_sel(idx)
    end)
    panel:button("Refresh Nearby", ctx.refresh_near_ui)
    panel:same_line()
    panel:button("Exclude Selected Nearby", function() ctx.on_excl_selected_near() end)
    panel:end_tab()

    panel:tab("Diagnostics")
    local diag_l1 = panel:text("Diag: waiting for world...")
    local diag_l2 = panel:text("Stats: ok=0 fail=0 | err=none")
    local diag_l3 = panel:text("UI: map=N menu=N cut=N scale=1.00 suppressed=N")
    local diag_l4 = panel:text("Near: --")
    panel:button("Save Settings Now", function() save_cfg(true); bsx.ui.toast("Saved Combat Meter settings", { level = "ok" }) end)
    panel:same_line()
    panel:button("Reset Clean Modern Default", function()
        apply_color_preset(1, true)
        apply_layout_preset("full")
    end)
    panel:end_tab()

    panel:end_tab_bar()

    -- =========================================================================
    -- Panel 4: Dedicated Colors & Curated Themes
    -- =========================================================================
    cpanel:combo("Color Theme Preset", T.PRESET_LABELS, cfg.preset, function(idx)
        apply_color_preset(idx, false)
    end)
    cpanel:button("Apply Full Theme (Colors + Layout)", function()
        apply_color_preset(cfg.preset, true)
        bsx.ui.toast("Applied full theme: " .. (T.PRESET_LABELS[cfg.preset] or ""), { level = "ok" })
    end)
    cpanel:same_line()
    w.c_preview = cpanel:checkbox("Live Preview", cfg.np_preview, function(v)
        cfg.np_preview = (v == true)
        if w.np_preview then np:set_value(w.np_preview, cfg.np_preview) end
        save_cfg()
    end)
    cpanel:separator()
    cpanel:checkbox("Dynamic HP Color Gradient (Full -> Low)", cfg.np_dyn_hp_grad, function(v) cfg.np_dyn_hp_grad = (v == true); save_cfg() end)
    cpanel:slider("Low-HP Threshold", 0.10, 0.60, cfg.np_low_hp_thresh, function(v) cfg.np_low_hp_thresh = v; save_cfg() end)
    cpanel:tooltip("HP fraction where the warning color takes over.\nLower: warns near death.\nHigher: warns early.")
    c.nphp = cpanel:color("Hostile HP Fill", rgba_tbl(cfg.col_nphp), function(_, h) cfg.col_nphp = h; save_cfg() end)
    c.npneu = cpanel:color("Neutral HP Fill", rgba_tbl(cfg.col_npneu), function(_, h) cfg.col_npneu = h; save_cfg() end)
    c.npag = cpanel:color("Aggro / Combat Fill", rgba_tbl(cfg.col_npag), function(_, h) cfg.col_npag = h; save_cfg() end)
    c.nplow = cpanel:color("Low-HP Warning Fill", rgba_tbl(cfg.col_nplow), function(_, h) cfg.col_nplow = h; save_cfg() end)
    c.npstance = cpanel:color("Stance / Groggy Fill", rgba_tbl(cfg.col_npstance), function(_, h) cfg.col_npstance = h; save_cfg() end)
    c.nptgt = cpanel:color("Target Highlight / Border", rgba_tbl(cfg.col_nptgt), function(_, h) cfg.col_nptgt = h; save_cfg() end)
    c.npbrd = cpanel:color("Normal Border", rgba_tbl(cfg.col_npbrd), function(_, h) cfg.col_npbrd = h; save_cfg() end)
    c.nptrail = cpanel:color("Damage Drain Trail", rgba_tbl(cfg.col_nptrail), function(_, h) cfg.col_nptrail = h; save_cfg() end)
    c.npbg = cpanel:color("Bar Track Background", rgba_tbl(cfg.col_npbg), function(_, h) cfg.col_npbg = h; save_cfg() end)
    c.npbackdrop = cpanel:color("Name / Glass Backdrop", rgba_tbl(cfg.col_npbackdrop), function(_, h) cfg.col_npbackdrop = h; save_cfg() end)
    c.npname = cpanel:color("Enemy Name Text", rgba_tbl(cfg.col_npname), function(_, h) cfg.col_npname = h; save_cfg() end)
    c.nptext = cpanel:color("HP Text Color", rgba_tbl(cfg.col_nptext), function(_, h) cfg.col_nptext = h; save_cfg() end)
    cpanel:separator()
    c.out = cpanel:color("FCT Outgoing Hit", rgba_tbl(cfg.col_out), function(_, h) cfg.col_out = h; save_cfg() end)
    c.crit = cpanel:color("FCT Critical Hit", rgba_tbl(cfg.col_crit), function(_, h) cfg.col_crit = h; save_cfg() end)
    c.inc = cpanel:color("FCT Incoming Hit", rgba_tbl(cfg.col_in), function(_, h) cfg.col_in = h; save_cfg() end)
    c.heal = cpanel:color("FCT Heal", rgba_tbl(cfg.col_heal), function(_, h) cfg.col_heal = h; save_cfg() end)
    cpanel:button("Save Colors", function() save_cfg(true); bsx.ui.toast("Saved color theme", { level = "ok" }) end)

    return {
        hud = hud,
        hud_l1 = hud_l1,
        hud_l2 = hud_l2,
        np_panel = np,
        panel = panel,
        panel_summary = panel_summary,
        cpanel = cpanel,
        diag_l1 = diag_l1,
        diag_l2 = diag_l2,
        diag_l3 = diag_l3,
        diag_l4 = diag_l4,
        w = w,
    }
end

return M
