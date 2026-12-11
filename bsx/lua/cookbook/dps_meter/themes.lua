-- Helper math, cached packed colors, nameplate themes/presets & INI persistence for dps_meter.
local M = {}

local function clamp(v, lo, hi)
    if type(v) ~= "number" or v ~= v then return lo end
    if v < lo then return lo end
    if v > hi then return hi end
    return v
end
M.clamp = clamp

function M.fmt_num(n)
    local v = math.floor(math.abs(tonumber(n) or 0) + 0.5)
    local s = tostring(v)
    local out = s:reverse():gsub("(%d%d%d)", "%1,"):reverse()
    if out:sub(1, 1) == "," then out = out:sub(2) end
    return (tonumber(n) or 0) < 0 and ("-" .. out) or out
end

function M.trim_text(s, max_len)
    s = tostring(s or ""):gsub("[%z\1-\31]", " ")
    if #s <= max_len then return s end
    local cut = math.max(1, max_len - 2)
    local i = cut
    while i > 0 do
        local b = string.byte(s, i)
        if b < 0x80 or b >= 0xC0 then
            local seq = (b >= 0xF0 and 4) or (b >= 0xE0 and 3) or (b >= 0xC0 and 2) or 1
            cut = (i + seq - 1 <= cut) and (i + seq - 1) or (i - 1)
            break
        end
        i = i - 1
    end
    if cut < 0 then cut = 0 end
    return s:sub(1, cut) .. ".."
end

function M.tidy_name(s)
    s = tostring(s or ""):gsub("^Buff_", ""):gsub("^Debuff_", ""):gsub("^Char_", ""):gsub("_", " "):gsub("^%s+", ""):gsub("%s+$", "")
    return s
end

-- Actor / Buff Filter & Manual Exclusion Helpers
local PROP_KINDS = {
    gimmick = true, object = true, prop = true, interact = true, trigger = true, npc_prop = true,
}
local PROP_WORD_SET = {
    chest = true, treasure = true, crate = true, barrel = true, shrine = true, altar = true,
    campfire = true, bonfire = true, waypoint = true, gimmick = true, interact = true, gather = true,
    harvest = true, herb = true, anvil = true, forge = true, lever = true, switch = true,
    portal = true, wagon = true, loot = true, teleport = true, teleporter = true, warp = true,
    nexus = true, brazier = true, beacon = true, dummy = true, trigger = true, prop = true,
}
local PASSIVE_WILDLIFE_SET = {
    turtle = true, crab = true, rabbit = true, hare = true, seagull = true, bird = true, gull = true,
    pigeon = true, crow = true, sparrow = true, fish = true, deer = true, fawn = true, stag = true,
    frog = true, toad = true, lizard = true, squirrel = true, chicken = true, rooster = true,
    sheep = true, lamb = true, cow = true, calf = true, pig = true, goat = true, horse = true,
    donkey = true, cat = true, dog = true, butterfly = true, fox = true,
}
local INTERNAL_BUFF_TERMS = {
    "passive", "softlevel", "soft level", "bufflevel", "buff_level", "buff level",
    "difficulty", "average", "aitype", "ai type", "active ai", "active_ai",
    "levelscale", "level_scale", "level scale", "sepa", "default_", "system_",
    "hidden_", "internal_", "ai_", "behavior", "gimmick", "region_", "world_",
    "spawn_", "monster_", "npc_", "stat_", "grade", "balance", "adjust",
}

local function has_word_match(text, word_set)
    local split = tostring(text or ""):gsub("(%l)(%u)", "%1 %2"):gsub("(%u+)(%u%l)", "%1 %2"):lower()
    for w in split:gmatch("%a+") do
        if word_set[w] then return true end
    end
    return false
end

function M.is_non_combat_prop(a, disp_name)
    local k = type(a.kind) == "string" and a.kind:lower() or ""
    if PROP_KINDS[k] then return true end
    local raw_cname = tostring(a.character_name or ""):lower()
    if raw_cname:find("object_gimmick", 1, true)
        or raw_cname:find("gimmick_", 1, true)
        or raw_cname:find("_gimmick", 1, true)
        or raw_cname:find("gmk_", 1, true)
        or raw_cname:find("_gmk", 1, true)
        or raw_cname:find("obj_", 1, true)
        or raw_cname:find("fast_travel", 1, true)
        or raw_cname:find("fasttravel", 1, true) then
        return true
    end
    local combined = tostring(disp_name or "") .. " " .. tostring(a.character_name or "")
    return #combined > 1 and has_word_match(combined, PROP_WORD_SET)
end

function M.is_passive_wildlife(a, disp_name)
    local combined = tostring(disp_name or "") .. " " .. tostring(a.character_name or "")
    if #combined <= 1 then return false end
    return has_word_match(combined, PASSIVE_WILDLIFE_SET)
end

function M.is_internal_buff(raw_name)
    local lo = tostring(raw_name or ""):lower()
    if #lo == 0 then return false end
    for i = 1, #INTERNAL_BUFF_TERMS do
        if lo:find(INTERNAL_BUFF_TERMS[i], 1, true) then return true end
    end
    return false
end

local function trim_ws(s)
    return tostring(s or ""):gsub("^%s+", ""):gsub("%s+$", "")
end

function M.parse_exclusions(raw)
    local entries, lowered, seen = {}, {}, {}
    for part in tostring(raw or ""):gmatch("[^,;\r\n]+") do
        local name = trim_ws(part)
        if #name > 0 then
            local lo = name:lower()
            if not seen[lo] then
                seen[lo] = true
                entries[#entries + 1] = name
                lowered[#lowered + 1] = lo
            end
        end
    end
    return entries, lowered
end

function M.format_exclusions(entries)
    return table.concat(entries or {}, ", ")
end

function M.add_exclusion(raw, name)
    local entries = M.parse_exclusions(raw)
    local clean = trim_ws(tostring(name or ""):gsub("[,;\r\n]+", " "))
    if #clean == 0 then return M.format_exclusions(entries), false end
    local lo = clean:lower()
    for i = 1, #entries do
        if entries[i]:lower() == lo then
            return M.format_exclusions(entries), false
        end
    end
    entries[#entries + 1] = clean
    return M.format_exclusions(entries), true
end

function M.remove_exclusion(raw, idx)
    local entries = M.parse_exclusions(raw)
    local i = math.floor(tonumber(idx) or 0)
    if i < 1 or i > #entries then return M.format_exclusions(entries), nil end
    local removed = table.remove(entries, i)
    return M.format_exclusions(entries), removed
end

function M.matches_exclusion(lower_entries, disp_name, raw_cname)
    if not lower_entries or #lower_entries == 0 then return false end
    local lo_d = tostring(disp_name or ""):lower()
    local lo_r = tostring(raw_cname or ""):lower()
    for i = 1, #lower_entries do
        local term = lower_entries[i]
        if #term > 0 and ((#lo_d > 0 and lo_d:find(term, 1, true)) or (#lo_r > 0 and lo_r:find(term, 1, true))) then
            return true
        end
    end
    return false
end

function M.buff_accent(lo)
    if lo:find("burn") or lo:find("fire") or lo:find("flame") or lo:find("ignite") then return "#E84A1EFF"
    elseif lo:find("frost") or lo:find("ice") or lo:find("chill") or lo:find("freez") then return "#18B4E8FF"
    elseif lo:find("stun") or lo:find("shock") or lo:find("light") or lo:find("thun") then return "#E8A618FF"
    elseif lo:find("bleed") or lo:find("blood") or lo:find("rupt") then return "#D9265AFF"
    elseif lo:find("poison") or lo:find("venom") or lo:find("acid") then return "#2EB85CFF"
    elseif lo:find("curse") or lo:find("dark") or lo:find("hex") then return "#A03CF0FF" end
    return "#3898ECFF"
end

function M.format_hp_text(cfg, hp_cur, hp_max, stat_ok)
    if not cfg.np_show_hp_text or cfg.np_hp_fmt == 5 then return "" end
    if not stat_ok or not hp_max or hp_max <= 0 then return "--" end
    local cur_v = tonumber(hp_cur) or 0
    local div = (cfg.np_scale_hp and hp_max >= 1000) and 1000 or 1
    local d_cur = (cur_v > 0) and math.max(1, math.floor(cur_v / div + 0.5)) or 0
    local d_max = math.max(1, math.floor(hp_max / div + 0.5))
    local pct = math.floor(clamp(cur_v / hp_max, 0, 1) * 100 + 0.5)
    if cfg.np_hp_fmt == 1 then return M.fmt_num(d_cur) .. " / " .. M.fmt_num(d_max)
    elseif cfg.np_hp_fmt == 2 then return string.format("%s (%d%%)", M.fmt_num(d_cur), pct)
    elseif cfg.np_hp_fmt == 3 then return tostring(pct) .. "%"
    else return M.fmt_num(d_cur) end
end

-- Cached #RRGGBBAA parsing -> fast zero-allocation packed 0xRRGGBBAA integers for bsx.draw
local hex_cache = {}
local hex_cache_n = 0

local function parse_hex_bytes(hex, fb)
    local key = hex or fb or "#FFFFFFFF"
    local c = hex_cache[key]
    if c then return c[1], c[2], c[3], c[4] end
    local s = tostring(key):gsub("^#", "")
    if #s == 6 then s = s .. "FF" end
    local r, g, b, a = 255, 255, 255, 255
    if #s == 8 then
        r = tonumber(s:sub(1, 2), 16) or 255
        g = tonumber(s:sub(3, 4), 16) or 255
        b = tonumber(s:sub(5, 6), 16) or 255
        a = tonumber(s:sub(7, 8), 16) or 255
    end
    if hex_cache_n >= 256 then
        hex_cache = {}
        hex_cache_n = 0
    end
    hex_cache[key] = { r, g, b, a }
    hex_cache_n = hex_cache_n + 1
    return r, g, b, a
end

local function parse_hex(hex, fb)
    local r, g, b, a = parse_hex_bytes(hex, fb)
    return r / 255, g / 255, b / 255, a / 255
end
M.parse_hex = parse_hex

local function to_hex(r, g, b, a)
    local function ch(v) return math.max(0, math.min(255, math.floor(clamp(v, 0.0, 1.0) * 255 + 0.5))) end
    return string.format("#%02X%02X%02X%02X", ch(r), ch(g), ch(b), ch(a))
end
M.to_hex = to_hex

local function pack_rgba(r, g, b, a)
    return r * 16777216 + g * 65536 + b * 256 + a
end
M.pack_rgba = pack_rgba

-- Returns a packed uint32 0xRRGGBBAA accepted directly by bsx.draw (zero string allocs per frame).
function M.scale_alpha(hex, a_mul)
    local r, g, b, a = parse_hex_bytes(hex, "#FFFFFFFF")
    local na = math.floor(a * clamp(a_mul or 1.0, 0.0, 1.0) + 0.5)
    if na < 0 then na = 0 elseif na > 255 then na = 255 end
    return r * 16777216 + g * 65536 + b * 256 + na
end

function M.lerp_rgba(hex_a, hex_b, t, a_mul)
    local u = clamp(t, 0.0, 1.0)
    local r1, g1, b1, a1 = parse_hex_bytes(hex_a, "#FFFFFFFF")
    local r2, g2, b2, a2 = parse_hex_bytes(hex_b, "#FFFFFFFF")
    local r = math.floor(r1 + (r2 - r1) * u + 0.5)
    local g = math.floor(g1 + (g2 - g1) * u + 0.5)
    local b = math.floor(b1 + (b2 - b1) * u + 0.5)
    local a = math.floor((a1 + (a2 - a1) * u) * clamp(a_mul or 1.0, 0.0, 1.0) + 0.5)
    if a < 0 then a = 0 elseif a > 255 then a = 255 end
    return r * 16777216 + g * 65536 + b * 256 + a
end

function M.lerp_hex(hex_a, hex_b, t)
    local u = clamp(t, 0.0, 1.0)
    local r1, g1, b1, a1 = parse_hex(hex_a, "#FFFFFFFF")
    local r2, g2, b2, a2 = parse_hex(hex_b, "#FFFFFFFF")
    return to_hex(r1 + (r2 - r1) * u, g1 + (g2 - g1) * u, b1 + (b2 - b1) * u, a1 + (a2 - a1) * u)
end

function M.rgba_tbl(hex)
    local r, g, b, a = parse_hex(hex, "#FFFFFFFF")
    return { r = r, g = g, b = b, a = a }
end

function M.resolve_hp_fill_rgba(cfg, st, a_mul)
    if not st.stat_ok then return M.scale_alpha("#565E73FF", a_mul) end
    local base_col
    if st.aggro then
        base_col = cfg.col_npag
    elseif st.hostile or st.hit or st.targeted then
        base_col = cfg.col_nphp
    else
        base_col = cfg.col_npneu
    end
    local frac = clamp(st.hp_frac or 1.0, 0.0, 1.0)
    local thr = cfg.np_low_hp_thresh
    if cfg.np_dyn_hp_grad then
        if frac <= thr then
            return M.scale_alpha(cfg.col_nplow, a_mul)
        elseif frac < 0.72 then
            local t = (0.72 - frac) / math.max(0.05, 0.72 - thr)
            return M.lerp_rgba(base_col, cfg.col_nplow, t * 0.85, a_mul)
        end
    elseif frac <= thr then
        return M.scale_alpha(cfg.col_nplow, a_mul)
    end
    return M.scale_alpha(base_col, a_mul)
end

function M.draw_debuff_strip(cfg, st_buffs, bw, bar_x, bar_y, bh, name_top_y, bot_bottom_y, outline, dfont, dscale, dgap, a_mul, measure_fn)
    if not cfg.np_show_debuffs or not st_buffs or #st_buffs == 0 then return end
    local count = math.min(#st_buffs, cfg.np_debuff_max)
    local pills, total_w, max_h = {}, 0, 14
    local mfn = measure_fn or bsx.draw.measure_text
    for i = 1, count do
        local b = st_buffs[i]
        local m = mfn(b.text, dscale, dfont)
        local pw = math.floor(m.w + 10)
        local ph = math.floor(math.max(14, m.h + 4))
        if ph > max_h then max_h = ph end
        pills[i] = { text = b.text, col = b.col, w = pw, h = ph, tw = m.w, th = m.h }
        total_w = total_w + pw + (i > 1 and 4 or 0)
    end

    local dark_bg = M.scale_alpha("#0B0E16E6", a_mul)
    local white_brd = M.scale_alpha("#FFFFFFDC", a_mul)
    local light_txt = M.scale_alpha("#F8FAFCFF", a_mul)

    local function draw_pill(px, py, p)
        if cfg.np_debuff_style ~= 3 then
            local bg = (cfg.np_debuff_style == 2) and M.scale_alpha(p.col, a_mul * 0.88) or dark_bg
            local brd = (cfg.np_debuff_style == 2) and white_brd or M.scale_alpha(p.col, a_mul * 0.95)
            bsx.draw.rect(px, py, p.w, p.h, bg, true)
            bsx.draw.rect(px, py, p.w, p.h, brd, false, 1.0)
        end
        local tc = (cfg.np_debuff_style == 3) and M.scale_alpha(p.col, a_mul) or light_txt
        bsx.draw.text(px + (p.w - p.tw) * 0.5, py + (p.h - p.th) * 0.5, p.text, tc, dscale, dfont, outline)
    end

    local pos = cfg.np_debuff_pos
    if pos == 1 or pos == 2 then
        local px = bar_x + (bw - total_w) * 0.5
        local py = (pos == 1) and (name_top_y - dgap - max_h) or (bot_bottom_y + dgap)
        for i = 1, count do
            draw_pill(px, py, pills[i])
            px = px + pills[i].w + 4
        end
    else
        local cur_x = (pos == 3) and (bar_x - 6) or (bar_x + bw + 6)
        local py = bar_y + (bh - max_h) * 0.5
        for i = 1, count do
            local rx = (pos == 3) and (cur_x - pills[i].w) or cur_x
            draw_pill(rx, py, pills[i])
            cur_x = (pos == 3) and (rx - 4) or (rx + pills[i].w + 4)
        end
    end
end

M.FCT_STYLES = { "3D Above Enemy", "WoW Arc", "Side Scroll", "Radial Burst", "Combo Stacker", "HUD Only" }
M.FCT_STYLE_KEYS = {
    "fct_style.3d", "fct_style.arc", "fct_style.side",
    "fct_style.radial", "fct_style.combo", "fct_style.hud_only",
}
M.FONT_LABELS = {
    "Impact", "Bold UI", "Serif", "Sans", "Mono",
    "Condensed", "Black", "Fantasy", "Cinematic",
    "Gothic", "Tactical", "Display", "Medieval",
    "Wide", "Semibold", "Custom TTF"
}
M.FONT_LABEL_KEYS = {
    "font.impact", "font.bold", "font.serif", "font.sans", "font.mono",
    "font.condensed", "font.black", "font.fantasy", "font.cinematic",
    "font.gothic", "font.tactical", "font.display", "font.medieval",
    "font.wide", "font.semibold", "font.custom_ttf",
}
M.FONT_NAMES = {
    "impact", "bold", "serif", "sans", "mono",
    "condensed", "black", "fantasy", "cinematic",
    "gothic", "tactical", "display", "medieval",
    "wide", "clean", "custom"
}
M.OUTLINE_LABELS = { "Heavy Outline", "Bold Outline", "Drop Shadow", "Clean (None)" }
M.OUTLINE_LABEL_KEYS = { "outline.heavy", "outline.bold", "outline.shadow", "outline.none" }
M.OUTLINE_NAMES = { "heavy", "outline", "shadow", "none" }
M.FILTER_LABELS = {
    "Nearby Non-Allied",
    "Hostile / Aggro / Target",
    "Combat / Aggro Only",
    "All Living (Debug)",
    "Target Only",
}
M.FILTER_LABEL_KEYS = {
    "filter.nearby_non_allied",
    "filter.hostile_aggro_target",
    "filter.combat_aggro",
    "filter.all_living",
    "filter.target_only",
}
M.BAR_STYLE_LABELS = { "Clean Minimal", "Tactical Glass", "Soft Modern", "Framed Gloss", "Segmented (25%)", "Boss Bar" }
M.BAR_STYLE_KEYS = {
    "bar_style.clean", "bar_style.glass", "bar_style.soft",
    "bar_style.gloss", "bar_style.segmented", "bar_style.boss",
}
M.NAME_POS_LABELS = { "Above Bar", "Below Bar", "Inside Left", "Hidden" }
M.NAME_POS_KEYS = { "name_pos.above", "name_pos.below", "name_pos.inside_left", "name_pos.hidden" }
M.ALIGN_LABELS = { "Center", "Left", "Right" }
M.ALIGN_KEYS = { "align.center", "align.left", "align.right" }
M.HP_FMT_LABELS = { "Current / Max", "Current (Pct%)", "Percent Only", "Current Only", "Hidden" }
M.HP_FMT_KEYS = { "hp_fmt.cur_max", "hp_fmt.cur_pct", "hp_fmt.pct_only", "hp_fmt.cur_only", "hp_fmt.hidden" }
M.HP_POS_LABELS = { "Inside Center", "Inside Right", "Above Right", "Right of Bar", "Below Bar" }
M.HP_POS_KEYS = { "hp_pos.inside_center", "hp_pos.inside_right", "hp_pos.above_right", "hp_pos.right_of_bar", "hp_pos.below_bar" }
M.DEBUFF_POS_LABELS = { "Above Name", "Below Bar", "Left of Bar", "Right of Bar" }
M.DEBUFF_POS_KEYS = { "debuff_pos.above_name", "debuff_pos.below_bar", "debuff_pos.left_of_bar", "debuff_pos.right_of_bar" }
M.DEBUFF_STYLE_LABELS = { "Dark Glass + Accent", "Vibrant Solid Pill", "Compact Tag" }
M.DEBUFF_STYLE_KEYS = { "debuff_style.dark_glass", "debuff_style.solid_pill", "debuff_style.compact_tag" }
M.PRESET_LABELS = { "Clean Modern", "Minimal Sleek", "Crimson Tactical", "RPG Classic", "Arcane Frost", "High Contrast" }
M.PRESET_LABEL_KEYS = {
    "preset.clean_modern", "preset.minimal_sleek", "preset.crimson_tactical",
    "preset.rpg_classic", "preset.arcane_frost", "preset.high_contrast",
}

-- 1-click Element Visibility & Compact Layout Presets
M.LAYOUT_PRESETS = {
    hp_only = {
        label = "HP Bar Only (Minimal)",
        label_key = "layout.hp_only",
        np_show_name = false,
        np_show_hp_bar = true,
        np_show_hp_text = false,
        np_show_stance = false,
        np_show_debuffs = false,
        np_show_dist = false,
        np_target_badge = false,
        np_name_bg = false,
        np_bar_style = 1,
        np_width = 104,
        np_height = 7,
        np_border = 1,
    },
    compact = {
        label = "Compact (Name + HP)",
        label_key = "layout.compact",
        np_show_name = true,
        np_show_hp_bar = true,
        np_show_hp_text = false,
        np_show_stance = false,
        np_show_debuffs = false,
        np_show_dist = false,
        np_target_badge = false,
        np_name_bg = false,
        np_name_pos = 1,
        np_name_scale = 0.92,
        np_bar_style = 1,
        np_width = 132,
        np_height = 9,
        np_border = 1,
    },
    combat = {
        label = "Combat (Name + HP + Stance)",
        label_key = "layout.combat",
        np_show_name = true,
        np_show_hp_bar = true,
        np_show_hp_text = true,
        np_hp_fmt = 3,
        np_hp_pos = 3,
        np_show_stance = true,
        np_stance_height = 4,
        np_show_debuffs = false,
        np_show_dist = false,
        np_target_badge = true,
        np_name_bg = true,
        np_name_pos = 1,
        np_name_scale = 1.00,
        np_bar_style = 1,
        np_width = 156,
        np_height = 11,
        np_border = 1,
    },
    full = {
        label = "Full (All Elements)",
        label_key = "layout.full",
        np_show_name = true,
        np_show_hp_bar = true,
        np_show_hp_text = true,
        np_hp_fmt = 2,
        np_hp_pos = 3,
        np_show_stance = true,
        np_stance_height = 4,
        np_show_debuffs = true,
        np_show_dist = true,
        np_target_badge = true,
        np_name_bg = true,
        np_name_pos = 1,
        np_name_scale = 1.08,
        np_bar_style = 1,
        np_width = 164,
        np_height = 12,
        np_border = 1,
    },
}

M.PRESETS = {
    { -- 1: Clean Modern
        bar_style = 1, border = 1, height = 12, width = 164, outline = 3, name_bg = true, non_tgt = 0.78,
        out = "#FFF5D6FF", crit = "#FFD100FF", inc = "#FF4757FF", heal = "#3BE87AFF",
        hp = "#D83848FF", neutral = "#788496FF", ag = "#F2A438FF", low = "#FF2E4CFF",
        tgt = "#FFF3B0FF", brd = "#2B3242E0", trail = "#FFE8B3C8", bg = "#0D1018CC",
        backdrop = "#0A0D14B8", name = "#F8FAFCFF", hptxt = "#F1F5F9FF", stance = "#F4C430FF",
    },
    { -- 2: Minimal Sleek
        bar_style = 1, border = 0, height = 8, width = 152, outline = 3, name_bg = false, non_tgt = 0.72,
        out = "#F8FAFCFF", crit = "#FBBF24FF", inc = "#FB7185FF", heal = "#34D399FF",
        hp = "#C93B4BFF", neutral = "#64748BFF", ag = "#F59E0BFF", low = "#F43F5EFF",
        tgt = "#FDE68AFF", brd = "#1E293B00", trail = "#FCA5A5AA", bg = "#090C12B8",
        backdrop = "#090C1280", name = "#F8FAFCFF", hptxt = "#E2E8F0FF", stance = "#FBBF24FF",
    },
    { -- 3: Crimson Tactical
        bar_style = 2, border = 1, height = 13, width = 172, outline = 2, name_bg = true, non_tgt = 0.80,
        out = "#FFF5D6FF", crit = "#FFD100FF", inc = "#FF3B4EFF", heal = "#3BE87AFF",
        hp = "#C92434FF", neutral = "#7A8294FF", ag = "#FFB020FF", low = "#FF1736FF",
        tgt = "#FFFFFFFF", brd = "#38242CE6", trail = "#FFE2A8CC", bg = "#0B0C12DC",
        backdrop = "#090A10D4", name = "#F8FAFCFF", hptxt = "#F8FAFCFF", stance = "#FFB703FF",
    },
    { -- 4: RPG Classic
        bar_style = 5, border = 2, height = 16, width = 166, outline = 1, name_bg = true, non_tgt = 0.88,
        out = "#FFE64DFF", crit = "#FF7F11FF", inc = "#FF2222FF", heal = "#2EFF66FF",
        hp = "#C82020FF", neutral = "#94A3B8FF", ag = "#FFCC00FF", low = "#FF2222FF",
        tgt = "#FFD166FF", brd = "#1B1E28F2", trail = "#FFF2C2CC", bg = "#090B10DC",
        backdrop = "#090B11A8", name = "#FFF3D1FF", hptxt = "#FFFFFFFF", stance = "#E9C46AFF",
    },
    { -- 5: Arcane Frost
        bar_style = 3, border = 1, height = 12, width = 164, outline = 3, name_bg = true, non_tgt = 0.78,
        out = "#66E5FFFF", crit = "#FF4DFFFF", inc = "#FF3366FF", heal = "#4DFFB8FF",
        hp = "#38BDF8FF", neutral = "#94A3B8FF", ag = "#A78BFAFF", low = "#F43F5EFF",
        tgt = "#E0F2FEFF", brd = "#334155E6", trail = "#BAE6FDC8", bg = "#0B1120D8",
        backdrop = "#090E1AC8", name = "#F0F9FFFF", hptxt = "#E0F2FEFF", stance = "#38E8D8FF",
    },
    { -- 6: High Contrast
        bar_style = 4, border = 2, height = 16, width = 176, outline = 1, name_bg = true, non_tgt = 0.92,
        out = "#FFFFFFFF", crit = "#FFFF00FF", inc = "#FF0033FF", heal = "#00FF66FF",
        hp = "#FF1E2DFF", neutral = "#CBD5E1FF", ag = "#FFE600FF", low = "#FF0055FF",
        tgt = "#00FFFFFF", brd = "#FFFFFFFF", trail = "#FFFFFFE0", bg = "#000000F2",
        backdrop = "#000000E8", name = "#FFFFFFFF", hptxt = "#FFFFFFFF", stance = "#FFEE00FF",
    },
}

function M.load_cfg(cfg_api)
    local name_pos = math.floor(clamp(cfg_api.int("Nameplates", "NamePos", 1), 1, #M.NAME_POS_LABELS))
    local hp_fmt = math.floor(clamp(cfg_api.int("Nameplates", "HPFormat", 2), 1, #M.HP_FMT_LABELS))
    return {
        -- FCT & HUD
        fct_enabled = cfg_api.bool("FCT", "Enabled", true),
        fct_hide_map = cfg_api.bool("FCT", "HideOnMap", true),
        hud_pinned = cfg_api.bool("HUD", "Pinned", true),
        fct_style = math.floor(clamp(cfg_api.int("FCT", "Style", 2), 1, #M.FCT_STYLES)),
        fct_font = math.floor(clamp(cfg_api.int("FCT", "Font", 1), 1, #M.FONT_LABELS)),
        fct_outline = math.floor(clamp(cfg_api.int("FCT", "OutlineStyle", 3), 1, #M.OUTLINE_LABELS)),
        fct_scale = clamp(cfg_api.float("FCT", "Scale", 1.60), 0.7, 3.0),
        fct_dur = clamp(cfg_api.float("FCT", "Duration", 1.75), 0.5, 4.0),
        crit_ratio = clamp(cfg_api.float("FCT", "CritRatio", 3.0), 1.5, 8.0),
        show_out = cfg_api.bool("FCT", "ShowOutgoing", true),
        show_in = cfg_api.bool("FCT", "ShowIncoming", true),
        show_heal = cfg_api.bool("FCT", "ShowHeal", true),
        include_nearby = cfg_api.bool("FCT", "IncludeNearby", false),
        merge_rapid = cfg_api.bool("FCT", "MergeRapid", true),

        -- Nameplates & Element Visibility
        np_enabled = cfg_api.bool("Nameplates", "Enabled", true),
        np_preview = cfg_api.bool("Nameplates", "LivePreview", false),
        np_show_name = cfg_api.bool("Nameplates", "ShowName", name_pos ~= 4),
        np_show_hp_bar = cfg_api.bool("Nameplates", "ShowHPBar", true),
        np_show_hp_text = cfg_api.bool("Nameplates", "ShowHPText", hp_fmt ~= 5),
        np_show_stance = cfg_api.bool("Nameplates", "ShowStanceBar", true),
        np_show_debuffs = cfg_api.bool("Nameplates", "ShowDebuffs", true),
        np_show_dist = cfg_api.bool("Nameplates", "ShowDistance", true),
        np_hide_map = cfg_api.bool("Nameplates", "HideOnWorldMap", true),
        np_hide_menus = cfg_api.bool("Nameplates", "HideOnMenus", true),
        np_hide_cutscenes = cfg_api.bool("Nameplates", "HideInCutscenes", true),
        np_hide_full_hp = cfg_api.bool("Nameplates", "HideFullHP", false),
        np_target_badge = cfg_api.bool("Nameplates", "ShowTargetBadge", true),
        np_dist_fade = cfg_api.bool("Nameplates", "DistanceFade", true),
        np_filter = math.floor(clamp(cfg_api.int("Nameplates", "FilterMode", 3), 1, #M.FILTER_LABELS)),
        np_exclude_names = cfg_api.string("Nameplates", "ExcludeNames", "Shadow Harpy"),
        np_bar_style = math.floor(clamp(cfg_api.int("Nameplates", "BarStyle", 1), 1, #M.BAR_STYLE_LABELS)),
        np_width = clamp(cfg_api.float("Nameplates", "BarWidth", 164), 40, 280),
        np_height = clamp(cfg_api.float("Nameplates", "BarHeight", 12), 2, 30),
        np_stance_height = clamp(cfg_api.float("Nameplates", "StanceHeight", 4), 2, 12),
        np_opacity = clamp(cfg_api.float("Nameplates", "Opacity", 0.95), 0.25, 1.0),
        np_non_target_opacity = clamp(cfg_api.float("Nameplates", "NonTargetOpacity", 0.78), 0.25, 1.0),
        np_border = clamp(cfg_api.float("Nameplates", "BorderSize", 1), 0, 4),
        np_head_offset = clamp(cfg_api.float("Nameplates", "HeadOffset", 2.20), 0.5, 3.8),
        np_max_dist = clamp(cfg_api.float("Nameplates", "MaxDistance", 50), 10, 90),
        np_max_bars = math.floor(clamp(cfg_api.int("Nameplates", "MaxBars", 12), 1, 20)),
        np_dist_scale = cfg_api.bool("Nameplates", "DistanceScale", true),
        np_smooth = cfg_api.bool("Nameplates", "SmoothMotion", false),
        np_scale_hp = cfg_api.bool("Nameplates", "ScaleHP1000", true),
        np_dyn_hp_grad = cfg_api.bool("Nameplates", "DynamicHPGradient", true),
        np_low_hp_thresh = clamp(cfg_api.float("Nameplates", "LowHPThreshold", 0.30), 0.10, 0.60),
        np_prev_x = clamp(cfg_api.float("Nameplates", "PreviewX", 50), 10, 90),
        np_prev_y = clamp(cfg_api.float("Nameplates", "PreviewY", 32), 10, 85),

        -- Fonts, Text & Debuffs
        np_outline = math.floor(clamp(cfg_api.int("Nameplates", "OutlineStyle", 3), 1, #M.OUTLINE_LABELS)),
        np_name_pos = name_pos,
        np_name_align = math.floor(clamp(cfg_api.int("Nameplates", "NameAlign", 1), 1, #M.ALIGN_LABELS)),
        np_name_font = math.floor(clamp(cfg_api.int("Nameplates", "NameFont", 4), 1, #M.FONT_LABELS)),
        np_name_scale = clamp(cfg_api.float("Nameplates", "NameScale", 1.08), 0.55, 2.5),
        np_name_gap = clamp(cfg_api.float("Nameplates", "NameGap", 5), 1, 24),
        np_name_bg = cfg_api.bool("Nameplates", "NameBackdrop", true),
        np_hp_fmt = hp_fmt,
        np_hp_pos = math.floor(clamp(cfg_api.int("Nameplates", "HPPos", 3), 1, #M.HP_POS_LABELS)),
        np_hp_font = math.floor(clamp(cfg_api.int("Nameplates", "HPFont", 4), 1, #M.FONT_LABELS)),
        np_hp_scale = clamp(cfg_api.float("Nameplates", "HPScale", 0.88), 0.55, 2.2),
        np_debuff_pos = math.floor(clamp(cfg_api.int("Debuffs", "Position", 1), 1, #M.DEBUFF_POS_LABELS)),
        np_debuff_style = math.floor(clamp(cfg_api.int("Debuffs", "Style", 2), 1, #M.DEBUFF_STYLE_LABELS)),
        np_debuff_font = math.floor(clamp(cfg_api.int("Debuffs", "Font", 2), 1, #M.FONT_LABELS)),
        np_debuff_scale = clamp(cfg_api.float("Debuffs", "Scale", 0.88), 0.55, 1.8),
        np_debuff_gap = clamp(cfg_api.float("Debuffs", "Gap", 6), 2, 24),
        np_debuff_max = math.floor(clamp(cfg_api.int("Debuffs", "MaxPills", 4), 1, 6)),

        -- Colors
        preset = math.floor(clamp(cfg_api.int("Colors", "Preset", 1), 1, #M.PRESET_LABELS)),
        col_out = cfg_api.string("Colors", "Outgoing", "#FFF5D6FF"),
        col_crit = cfg_api.string("Colors", "Crit", "#FFD100FF"),
        col_in = cfg_api.string("Colors", "Incoming", "#FF4757FF"),
        col_heal = cfg_api.string("Colors", "Heal", "#3BE87AFF"),
        col_nphp = cfg_api.string("Colors", "NameplateHP", "#D83848FF"),
        col_npneu = cfg_api.string("Colors", "NameplateNeutral", "#788496FF"),
        col_npag = cfg_api.string("Colors", "NameplateAggro", "#F2A438FF"),
        col_nplow = cfg_api.string("Colors", "NameplateLowHP", "#FF2E4CFF"),
        col_nptgt = cfg_api.string("Colors", "NameplateTarget", "#FFF3B0FF"),
        col_npbrd = cfg_api.string("Colors", "NameplateBorder", "#2B3242E0"),
        col_nptrail = cfg_api.string("Colors", "NameplateTrail", "#FFE8B3C8"),
        col_npbg = cfg_api.string("Colors", "NameplateBG", "#0D1018CC"),
        col_npbackdrop = cfg_api.string("Colors", "NameplateBackdrop", "#0A0D14B8"),
        col_npname = cfg_api.string("Colors", "NameplateName", "#F8FAFCFF"),
        col_nptext = cfg_api.string("Colors", "NameplateText", "#F1F5F9FF"),
        col_npstance = cfg_api.string("Colors", "NameplateStance", "#F4C430FF"),
    }
end

function M.save_cfg(cfg_api, cfg)
    cfg_api.set("FCT", "Enabled", cfg.fct_enabled)
    cfg_api.set("FCT", "HideOnMap", cfg.fct_hide_map)
    cfg_api.set("HUD", "Pinned", cfg.hud_pinned)
    cfg_api.set("FCT", "Style", cfg.fct_style)
    cfg_api.set("FCT", "Font", cfg.fct_font)
    cfg_api.set("FCT", "OutlineStyle", cfg.fct_outline)
    cfg_api.set("FCT", "Scale", cfg.fct_scale)
    cfg_api.set("FCT", "Duration", cfg.fct_dur)
    cfg_api.set("FCT", "CritRatio", cfg.crit_ratio)
    cfg_api.set("FCT", "ShowOutgoing", cfg.show_out)
    cfg_api.set("FCT", "ShowIncoming", cfg.show_in)
    cfg_api.set("FCT", "ShowHeal", cfg.show_heal)
    cfg_api.set("FCT", "IncludeNearby", cfg.include_nearby)
    cfg_api.set("FCT", "MergeRapid", cfg.merge_rapid)

    cfg_api.set("Nameplates", "Enabled", cfg.np_enabled)
    cfg_api.set("Nameplates", "LivePreview", cfg.np_preview)
    cfg_api.set("Nameplates", "ShowName", cfg.np_show_name)
    cfg_api.set("Nameplates", "ShowHPBar", cfg.np_show_hp_bar)
    cfg_api.set("Nameplates", "ShowHPText", cfg.np_show_hp_text)
    cfg_api.set("Nameplates", "ShowStanceBar", cfg.np_show_stance)
    cfg_api.set("Nameplates", "ShowDebuffs", cfg.np_show_debuffs)
    cfg_api.set("Nameplates", "ShowDistance", cfg.np_show_dist)
    cfg_api.set("Nameplates", "HideOnWorldMap", cfg.np_hide_map)
    cfg_api.set("Nameplates", "HideOnMenus", cfg.np_hide_menus)
    cfg_api.set("Nameplates", "HideInCutscenes", cfg.np_hide_cutscenes)
    cfg_api.set("Nameplates", "HideFullHP", cfg.np_hide_full_hp)
    cfg_api.set("Nameplates", "ShowTargetBadge", cfg.np_target_badge)
    cfg_api.set("Nameplates", "DistanceFade", cfg.np_dist_fade)
    cfg_api.set("Nameplates", "FilterMode", cfg.np_filter)
    cfg_api.set("Nameplates", "ExcludeNames", cfg.np_exclude_names or "")
    cfg_api.set("Nameplates", "BarStyle", cfg.np_bar_style)
    cfg_api.set("Nameplates", "BarWidth", cfg.np_width)
    cfg_api.set("Nameplates", "BarHeight", cfg.np_height)
    cfg_api.set("Nameplates", "StanceHeight", cfg.np_stance_height)
    cfg_api.set("Nameplates", "Opacity", cfg.np_opacity)
    cfg_api.set("Nameplates", "NonTargetOpacity", cfg.np_non_target_opacity)
    cfg_api.set("Nameplates", "BorderSize", cfg.np_border)
    cfg_api.set("Nameplates", "HeadOffset", cfg.np_head_offset)
    cfg_api.set("Nameplates", "MaxDistance", cfg.np_max_dist)
    cfg_api.set("Nameplates", "MaxBars", cfg.np_max_bars)
    cfg_api.set("Nameplates", "DistanceScale", cfg.np_dist_scale)
    cfg_api.set("Nameplates", "SmoothMotion", cfg.np_smooth)
    cfg_api.set("Nameplates", "ScaleHP1000", cfg.np_scale_hp)
    cfg_api.set("Nameplates", "DynamicHPGradient", cfg.np_dyn_hp_grad)
    cfg_api.set("Nameplates", "LowHPThreshold", cfg.np_low_hp_thresh)
    cfg_api.set("Nameplates", "PreviewX", cfg.np_prev_x)
    cfg_api.set("Nameplates", "PreviewY", cfg.np_prev_y)

    cfg_api.set("Nameplates", "OutlineStyle", cfg.np_outline)
    cfg_api.set("Nameplates", "NamePos", cfg.np_name_pos)
    cfg_api.set("Nameplates", "NameAlign", cfg.np_name_align)
    cfg_api.set("Nameplates", "NameFont", cfg.np_name_font)
    cfg_api.set("Nameplates", "NameScale", cfg.np_name_scale)
    cfg_api.set("Nameplates", "NameGap", cfg.np_name_gap)
    cfg_api.set("Nameplates", "NameBackdrop", cfg.np_name_bg)
    cfg_api.set("Nameplates", "HPFormat", cfg.np_hp_fmt)
    cfg_api.set("Nameplates", "HPPos", cfg.np_hp_pos)
    cfg_api.set("Nameplates", "HPFont", cfg.np_hp_font)
    cfg_api.set("Nameplates", "HPScale", cfg.np_hp_scale)
    cfg_api.set("Debuffs", "Position", cfg.np_debuff_pos)
    cfg_api.set("Debuffs", "Style", cfg.np_debuff_style)
    cfg_api.set("Debuffs", "Font", cfg.np_debuff_font)
    cfg_api.set("Debuffs", "Scale", cfg.np_debuff_scale)
    cfg_api.set("Debuffs", "Gap", cfg.np_debuff_gap)
    cfg_api.set("Debuffs", "MaxPills", cfg.np_debuff_max)

    cfg_api.set("Colors", "Preset", cfg.preset)
    cfg_api.set("Colors", "Outgoing", cfg.col_out)
    cfg_api.set("Colors", "Crit", cfg.col_crit)
    cfg_api.set("Colors", "Incoming", cfg.col_in)
    cfg_api.set("Colors", "Heal", cfg.col_heal)
    cfg_api.set("Colors", "NameplateHP", cfg.col_nphp)
    cfg_api.set("Colors", "NameplateNeutral", cfg.col_npneu)
    cfg_api.set("Colors", "NameplateAggro", cfg.col_npag)
    cfg_api.set("Colors", "NameplateLowHP", cfg.col_nplow)
    cfg_api.set("Colors", "NameplateTarget", cfg.col_nptgt)
    cfg_api.set("Colors", "NameplateBorder", cfg.col_npbrd)
    cfg_api.set("Colors", "NameplateTrail", cfg.col_nptrail)
    cfg_api.set("Colors", "NameplateBG", cfg.col_npbg)
    cfg_api.set("Colors", "NameplateBackdrop", cfg.col_npbackdrop)
    cfg_api.set("Colors", "NameplateName", cfg.col_npname)
    cfg_api.set("Colors", "NameplateText", cfg.col_nptext)
    cfg_api.set("Colors", "NameplateStance", cfg.col_npstance)
    cfg_api.save()
end

return M
