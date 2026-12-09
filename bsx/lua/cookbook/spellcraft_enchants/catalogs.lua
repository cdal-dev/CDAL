-- Native .effect Catalog helpers for spellcraft_enchants.
local M = {}

function M.create(ctx, P)
    local C = {}
    local trim_text = P.trim_text
    local NOISE_TERMS = P.NOISE_TERMS
    local NOISE_TOKENS = P.NOISE_TOKENS

    function C.infer_vfx_kind(path, api_kind)
        if type(api_kind) == "string" and #api_kind > 0 then return api_kind end
        local lo = tostring(path or ""):lower()
        if lo:sub(-13) == ".level.effect" then return "level" end
        if lo:sub(-14) == ".action.effect" then return "action" end
        if lo:sub(-15) == ".gimmick.effect" then return "gimmick" end
        if lo:sub(-14) == ".system.effect" then return "system" end
        return "other"
    end

    function C.categorize_vfx_element(path, is_lower)
        local lo = is_lower and path or tostring(path or ""):lower()
        if lo:find("fire", 1, true) or lo:find("flame", 1, true) or lo:find("burn", 1, true) or lo:find("lava", 1, true) or lo:find("explo", 1, true) or lo:find("blaze", 1, true) or lo:find("inferno", 1, true) then return "Fire" end
        if lo:find("ice", 1, true) or lo:find("frost", 1, true) or lo:find("cold", 1, true) or lo:find("snow", 1, true) or lo:find("freez", 1, true) then return "Frost" end
        if lo:find("lightn", 1, true) or lo:find("thun", 1, true) or lo:find("shock", 1, true) or lo:find("elec", 1, true) or lo:find("spark", 1, true) or lo:find("storm", 1, true) then return "Storm" end
        if lo:find("dark", 1, true) or lo:find("shadow", 1, true) or lo:find("void", 1, true) or lo:find("blood", 1, true) or lo:find("curse", 1, true) then return "Shadow" end
        if lo:find("holy", 1, true) or lo:find("heal", 1, true) or lo:find("light_", 1, true) or lo:find("shield", 1, true) or lo:find("buff", 1, true) or lo:find("radiant", 1, true) then return "Holy" end
        if lo:find("wind", 1, true) or lo:find("tornad", 1, true) or lo:find("air", 1, true) or lo:find("gust", 1, true) or lo:find("whirl", 1, true) then return "Wind" end
        if lo:find("magic", 1, true) or lo:find("arcane", 1, true) or lo:find("spell", 1, true) or lo:find("aura", 1, true) or lo:find("mana", 1, true) then return "Magic" end
        return "Other"
    end

    function C.is_noise_path(lo)
        for i = 1, #NOISE_TERMS do
            if lo:find(NOISE_TERMS[i], 1, true) then return true end
        end
        if NOISE_TOKENS then
            for tok in lo:gmatch("%w+") do
                if NOISE_TOKENS[tok] then return true end
            end
        end
        return false
    end

    function C.pick_best_vfx(terms, prefer_level, is_weapon)
        local function search(term_list)
            local best_score, best_path = -10000, nil
            for i = 1, #ctx.vfx_catalog_all do
                local e = ctx.vfx_catalog_all[i]
                local lo = e.low
                local score, term_hit = 0, false
                for ti, term in ipairs(term_list) do
                    if lo:find(term, 1, true) then
                        term_hit = true
                        score = score + (#term_list - ti + 1) * 25
                        break
                    end
                end
                if term_hit then
                    if e.is_noise then score = score - 500 end
                    if lo:find("env_", 1, true) or lo:find("prop_", 1, true) or lo:find("bg_", 1, true) or lo:find("amb_", 1, true) then
                        score = score - 300
                    end
                    if is_weapon then
                        if lo:find("boom", 1, true) or lo:find("explosion", 1, true) or lo:find("blast", 1, true)
                            or lo:find("nova", 1, true) or lo:find("pillar", 1, true) or lo:find("meteor", 1, true)
                            or lo:find("quake", 1, true) or lo:find("area", 1, true) or lo:find("field", 1, true)
                            or lo:find("splash", 1, true) or lo:find("aoe", 1, true) then
                            score = score - 450
                        end
                        if lo:find("weapon", 1, true) or lo:find("blade", 1, true) or lo:find("sword", 1, true)
                            or lo:find("enchant", 1, true) or lo:find("torch", 1, true) or lo:find("ember", 1, true)
                            or lo:find("spark", 1, true) or lo:find("trail", 1, true) or lo:find("glow", 1, true)
                            or lo:find("ribbon", 1, true) then
                            score = score + 75
                        end
                    end
                    if lo:find("pure_gpu", 1, true) then score = score - 120 end
                    if lo:find("skill", 1, true) or lo:find("magic", 1, true) or lo:find("weapon", 1, true)
                        or lo:find("spell", 1, true) or lo:find("attack", 1, true) or lo:find("blast", 1, true)
                        or lo:find("nova", 1, true) or lo:find("burst", 1, true) or lo:find("slash", 1, true)
                        or lo:find("blade", 1, true) or lo:find("enchant", 1, true) then
                        score = score + 40
                    end
                    if prefer_level then
                        if e.kind == "level" then score = score + 35 end
                        if lo:find("loop", 1, true) or lo:find("aura", 1, true) then score = score + 25 end
                        if lo:find("hit", 1, true) or lo:find("end", 1, true) then score = score - 50 end
                    else
                        if e.kind == "action" then score = score + 25 end
                        if lo:find("cast", 1, true) or lo:find("shot", 1, true) or lo:find("hit", 1, true) or lo:find("impact", 1, true) then score = score + 18 end
                    end
                    if score > best_score then best_score, best_path = score, e.path end
                end
            end
            return best_path
        end

        local picked = search(terms)
        if picked then return picked end
        local generic = search({ "magic", "spell", "spark", "slash", "hit", "aura", "glow" })
        if generic then return generic end
        for i = 1, #ctx.vfx_catalog_all do
            if not ctx.vfx_catalog_all[i].is_noise then
                return ctx.vfx_catalog_all[i].path
            end
        end
        return (ctx.vfx_catalog_all[1] and ctx.vfx_catalog_all[1].path) or ""
    end

    local AUTO_VFX_RULES = {
        fire_proj       = { { "fireball", "flame_shot", "flame", "fire_loop", "fire", "magic" }, true, false },
        fire_impact     = { { "fireball_hit", "explosion", "fire_boom", "fire_hit", "fire" }, false, false },
        fire_aura       = { { "fire_blade", "weapon_fire", "flame_loop", "fire_loop", "ember", "flame", "fire" }, true, true },
        frost_proj      = { { "frost", "ice", "cold", "freeze" }, true, false },
        frost_impact    = { { "frost_nova", "frost_hit", "ice_hit", "frost", "ice" }, false, false },
        frost_aura      = { { "frost_blade", "ice_blade", "frost", "ice", "cold" }, true, true },
        storm_proj      = { { "lightning", "thunder", "shock", "spark", "storm" }, true, false },
        storm_impact    = { { "lightning_hit", "thunder", "lightning", "shock", "spark", "storm" }, false, false },
        storm_aura      = { { "lightning", "spark", "shock", "thunder", "storm" }, true, true },
        wind_proj       = { { "wind", "tornado", "gust", "whirl", "nova" }, true, false },
        wind_impact     = { { "wind_hit", "gust", "wind", "tornado", "whirl" }, false, false },
        wind_aura       = { { "wind", "gust", "whirl", "aura" }, true, true },
        shadow_proj     = { { "shadow", "dark", "void", "blood", "curse" }, true, false },
        shadow_impact   = { { "shadow_hit", "dark_hit", "blood", "shadow", "dark", "void" }, false, false },
        shadow_aura     = { { "shadow", "dark", "void", "blood", "curse" }, true, true },
        holy_impact     = { { "holy_hit", "holy", "heal", "radiant", "shield" }, false, false },
        holy_aura       = { { "holy_shield", "shield", "holy", "heal", "aura" }, true, true },
        arcane_proj     = { { "arcane", "magic", "aura", "mana", "spell" }, true, false },
        arcane_impact   = { { "arcane_hit", "magic_hit", "arcane", "magic", "spell" }, false, false },
        arcane_aura     = { { "arcane", "magic", "aura", "mana", "enchant" }, true, true },
        physical_proj   = { { "slash", "sword", "blade", "weapon", "hit" }, true, false },
        physical_impact = { { "slash", "sword_hit", "hit", "impact", "spark", "blood" }, false, false },
        physical_aura   = { { "weapon", "blade", "sword", "slash", "trail", "spark" }, true, true },
    }

    local function auto_rule_key(element, stage)
        local el = tostring(element or "fire")
        if stage == "weapon" then
            if el == "frost" then return "frost_aura"
            elseif el == "storm" then return "storm_aura"
            elseif el == "wind" then return "wind_aura"
            elseif el == "shadow" then return "shadow_aura"
            elseif el == "holy" then return "holy_aura"
            elseif el == "arcane" or el == "custom" then return "arcane_aura"
            elseif el == "physical" or el == "none" then return "physical_aura"
            else return "fire_aura" end
        elseif stage == "proj" or stage == "linger" then
            if el == "frost" then return "frost_proj"
            elseif el == "storm" then return "storm_proj"
            elseif el == "wind" then return "wind_proj"
            elseif el == "shadow" then return "shadow_proj"
            elseif el == "holy" then return "holy_aura"
            elseif el == "arcane" or el == "custom" or el == "none" then return "arcane_proj"
            elseif el == "physical" then return "physical_proj"
            else return "fire_proj" end
        else
            if el == "frost" then return "frost_impact"
            elseif el == "storm" then return "storm_impact"
            elseif el == "wind" then return "wind_impact"
            elseif el == "shadow" then return "shadow_impact"
            elseif el == "holy" then return "holy_impact"
            elseif el == "arcane" or el == "custom" or el == "none" then return "arcane_impact"
            elseif el == "physical" then return "physical_impact"
            else return "fire_impact" end
        end
    end

    function C.ensure_vfx_catalog(force)
        local now = os.clock()
        if ctx.vfx_catalog_loaded and not force then return end
        if not force and ctx.vfx_last_scan_t and (now - ctx.vfx_last_scan_t) < 3.0 then return end
        ctx.vfx_last_scan_t = now
        if not (game.vfx and game.vfx.catalog) then return end
        local seen, list, by_p = {}, {}, {}
        local function merge_query(q, lim)
            local ok, res = pcall(game.vfx.catalog, q, lim)
            if not ok or type(res) ~= "table" then return 0, nil end
            for i = 1, #res do
                local p = res[i] and res[i].path
                if type(p) == "string" and #p > 0 then
                    local lo = p:lower()
                    if not seen[lo] then
                        seen[lo] = true
                        local item = {
                            path = p, low = lo,
                            disp = trim_text(p, 120),
                            kind = C.infer_vfx_kind(p, res[i].kind),
                            element = C.categorize_vfx_element(lo, true),
                            is_noise = C.is_noise_path(lo),
                        }
                        list[#list + 1] = item
                        by_p[lo] = item
                    end
                end
            end
            return #res, type(res.total) == "number" and res.total or nil
        end
        local got_n, total_n = merge_query("", 2000)
        if not total_n or total_n > got_n then
            local kw = { "weapon", "fire", "ice", "lightning" }
            for i = 1, #kw do merge_query(kw[i], 300) end
        end
        if #list > 0 then
            table.sort(list, function(a, b) return a.low < b.low end)
            ctx.vfx_catalog_all, ctx.vfx_by_path, ctx.vfx_catalog_loaded = list, by_p, true
            ctx.auto_vfx = {}
            if ctx.selected_vfx_path == "" then
                ctx.selected_vfx_path = list[1].path
            end
        end
    end

    function C.auto_vfx_for(element, stage, no_scan)
        local key = auto_rule_key(element, stage)
        local cached = ctx.auto_vfx and ctx.auto_vfx[key]
        if type(cached) == "string" and #cached > 0 then return cached end
        if not ctx.vfx_catalog_loaded then
            if no_scan or not ctx.boot_complete then return "" end
            C.ensure_vfx_catalog(false)
            if not ctx.vfx_catalog_loaded then return "" end
        end
        local rule = AUTO_VFX_RULES[key]
        if not rule then return "" end
        local picked = C.pick_best_vfx(rule[1], rule[2], rule[3])
        ctx.auto_vfx[key] = picked or ""
        return ctx.auto_vfx[key]
    end

    function C.resolve_vfx(path, element, stage, no_scan)
        if type(path) == "string" and #path > 0 then return path end
        return C.auto_vfx_for(element, stage, no_scan) or ""
    end

    function C.describe_resolved_vfx(path, element, stage, no_scan)
        if type(path) == "string" and #path > 0 then return path, false end
        local got = C.auto_vfx_for(element, stage, no_scan)
        return (got ~= "" and got or P.tr(ctx, "common.none_paren", "(none)")), true
    end

    return C
end

return M
