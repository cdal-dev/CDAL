local function clamp(v, lo, hi)
    if v < lo then return lo end
    if v > hi then return hi end
    return v
end

local function clamp_text(text, limit)
    local max_b = limit or 127
    local s = tostring(text or ""):gsub("%z", " ")
    if #s <= max_b then return s end
    local cut = max_b - 3
    while cut > 0 do
        local b = string.byte(s, cut + 1)
        if not b or b < 0x80 or b >= 0xC0 then break end
        cut = cut - 1
    end
    return string.sub(s, 1, cut) .. "..."
end

local function resolve_vars(T, vars)
    if not vars then return nil end
    local out = nil
    for k, v in pairs(vars) do
        if k == "label_key" or k == "profile_key" or k == "val_key" or k == "state_key" then
            if not out then
                out = {}
                for ok, ov in pairs(vars) do out[ok] = ov end
            end
            if k == "label_key" then out.label = T(v)
            elseif k == "profile_key" then out.profile = T(v)
            elseif k == "val_key" then out.val = T(v)
            elseif k == "state_key" then out.state = T(v) end
        end
    end
    return out or vars
end

local function json_escape(s)
    return tostring(s):gsub("\\", "\\\\"):gsub('"', '\\"')
end

local function json_encode_flat(tbl)
    local keys = {}
    for k in pairs(tbl) do
        keys[#keys + 1] = tostring(k)
    end
    table.sort(keys)
    local lines = { "{" }
    for i = 1, #keys do
        local k = keys[i]
        local v = tbl[k]
        local enc
        if type(v) == "boolean" then
            enc = v and "true" or "false"
        elseif type(v) == "number" then
            enc = tostring(v)
        else
            enc = '"' .. json_escape(v) .. '"'
        end
        lines[#lines + 1] = string.format('  "%s": %s%s', json_escape(k), enc, i < #keys and "," or "")
    end
    lines[#lines + 1] = "}"
    return table.concat(lines, "\n") .. "\n"
end

local function trim_json_ws(s)
    local b, e = 1, #s
    while b <= e do
        local c = s:sub(b, b)
        if c ~= " " and c ~= "\t" and c ~= "\r" then break end
        b = b + 1
    end
    while e >= b do
        local c = s:sub(e, e)
        if c ~= " " and c ~= "\t" and c ~= "\r" then break end
        e = e - 1
    end
    return s:sub(b, e)
end

local function json_decode_flat(text)
    if type(text) ~= "string" or text == "" then return nil end
    local out = {}
    local pos = 1
    local len = #text
    while pos <= len do
        local nl = text:find("\n", pos, true)
        local raw_line = nl and text:sub(pos, nl - 1) or text:sub(pos)
        pos = nl and (nl + 1) or (len + 1)
        local line = trim_json_ws(raw_line)
        if #line > 0 and line:sub(-1) == "," then
            line = trim_json_ws(line:sub(1, -2))
        end
        if line:sub(1, 1) == '"' then
            local q2 = line:find('"', 2, true)
            local colon = q2 and line:find(":", q2 + 1, true) or nil
            if q2 and colon then
                local k = line:sub(2, q2 - 1)
                local rest = trim_json_ws(line:sub(colon + 1))
                if rest == "true" then
                    out[k] = true
                elseif rest == "false" then
                    out[k] = false
                elseif #rest >= 2 and rest:sub(1, 1) == '"' and rest:sub(-1) == '"' then
                    out[k] = rest:sub(2, -2):gsub('\\"', '"'):gsub("\\\\", "\\")
                else
                    local n = tonumber(rest)
                    if n ~= nil then out[k] = n end
                end
            end
        end
    end
    return out
end

local PROFILE_PRESETS = {
    default = {
        instant_interact = false, unbreakable_gear = false, gather_mult = 1,
        damage_dealt = 1.0, damage_taken = 1.0, god_mode = false, keep_breath = false,
        skill_xp_mult = 1.0, inf_stamina = false, inf_mp = false, ammo_saving = false,
        inf_items_mode = 0, parry_scale = 1.0, flight_freedom = false, no_timewrap_cd = false,
        menu_pause = false, fov_override = false, fov_deg = 70.0,
        craft_cost_scale = 1.0, map_zoom_scale = 1.0,
        free_fly = false, fly_speed = 25.0, move_speed = 1.0, jump_scale = 1.0,
        game_speed_override = false, game_speed_val = 1.0,
        stealth_mode = false, no_wanted_mode = false, shop_price_mult = 1.0,
    },
    combat = {
        instant_interact = false, unbreakable_gear = true, gather_mult = 1,
        damage_dealt = 2.0, damage_taken = 0.5, god_mode = false, keep_breath = false,
        skill_xp_mult = 2.0, inf_stamina = true, inf_mp = true, ammo_saving = true,
        inf_items_mode = 0, parry_scale = 2.0, flight_freedom = false, no_timewrap_cd = false,
        menu_pause = false, fov_override = false, fov_deg = 70.0,
        craft_cost_scale = 0.5, map_zoom_scale = 1.0,
        free_fly = false, fly_speed = 25.0, move_speed = 1.1, jump_scale = 1.0,
        game_speed_override = false, game_speed_val = 1.0,
        stealth_mode = false, no_wanted_mode = false, shop_price_mult = 1.0,
    },
    exploration = {
        instant_interact = true, unbreakable_gear = true, gather_mult = 3,
        damage_dealt = 1.0, damage_taken = 1.0, god_mode = false, keep_breath = true,
        skill_xp_mult = 1.0, inf_stamina = true, inf_mp = false, ammo_saving = false,
        inf_items_mode = 0, parry_scale = 1.0, flight_freedom = true, no_timewrap_cd = true,
        menu_pause = false, fov_override = false, fov_deg = 70.0,
        craft_cost_scale = 0.0, map_zoom_scale = 1.5,
        free_fly = false, fly_speed = 45.0, move_speed = 1.5, jump_scale = 1.5,
        game_speed_override = false, game_speed_val = 1.0,
        stealth_mode = false, no_wanted_mode = false, shop_price_mult = 1.0,
    },
}

return {
    clamp = clamp,
    clamp_text = clamp_text,
    resolve_vars = resolve_vars,
    json_encode_flat = json_encode_flat,
    json_decode_flat = json_decode_flat,
    PROFILE_PRESETS = PROFILE_PRESETS,
}
