-- Constants, JSON/INI config helpers, and default Weapon Enchants for spellcraft_enchants.
local P = {}

local function clamp(v, lo, hi)
    if type(v) ~= "number" or v ~= v then return lo end
    if v < lo then return lo end
    if v > hi then return hi end
    return v
end
P.clamp = clamp

function P.trim_text(s, max_len)
    s = tostring(s or ""):gsub("[%z\1-\31]", " ")
    if #s <= max_len then return s end
    local keep = math.max(0, max_len - 2)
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

function P.tr(ctx, key, vars_or_fb, fb)
    if ctx and ctx.T then
        return ctx.T(key, vars_or_fb, fb)
    end
    local tmpl = (type(vars_or_fb) == "string") and vars_or_fb or (fb or key)
    if type(vars_or_fb) == "table" then
        return (tmpl:gsub("{([A-Za-z0-9_.-]+)}", function(k)
            local v = vars_or_fb[k]
            return v ~= nil and tostring(v) or ("{" .. k .. "}")
        end))
    end
    return tmpl
end

function P.tr_list(ctx, keys, defaults)
    if ctx and ctx.T and ctx.T.list then
        return ctx.T.list(keys)
    end
    return defaults
end

function P.copy_shallow(t)
    local out = {}
    if type(t) == "table" then
        for k, v in pairs(t) do out[k] = v end
    end
    return out
end

function P.index_of(arr, val)
    for i = 1, #arr do if arr[i] == val then return i end end
    return 1
end

function P.load_json(path)
    if not (bsx.fs and bsx.json and bsx.fs.exists and bsx.fs.exists(path)) then return nil end
    local ok_r, raw = pcall(bsx.fs.read, path)
    if not ok_r or type(raw) ~= "string" or #raw == 0 then return nil end
    local ok_d, val = pcall(bsx.json.decode, raw)
    if ok_d and type(val) == "table" then return val end
    return nil
end

function P.save_json(path, tbl)
    if not (bsx.fs and bsx.json and bsx.fs.write) then return false end
    local ok_e, raw = pcall(bsx.json.encode, tbl)
    if not ok_e or type(raw) ~= "string" then return false end
    return pcall(bsx.fs.write, path, raw)
end

P.ELEMENTS = { "custom", "fire", "frost", "storm", "wind", "shadow", "holy", "arcane", "physical", "none" }
P.ELEMENT_KEYS = {
    "el.custom", "el.fire", "el.frost", "el.storm", "el.wind",
    "el.shadow", "el.holy", "el.arcane", "el.physical", "el.none"
}
P.GIZMO_MODES = { "Move", "Rotate", "Scale" }
P.GIZMO_MODE_KEYS = { "gizmo.mode_move", "gizmo.mode_rotate", "gizmo.mode_scale" }
P.EDIT_POSES = { "Auto (Live Pose)", "Drawn Slot", "Sheathed Slot" }
P.EDIT_POSE_KEYS = { "pose.auto", "pose.drawn_slot", "pose.sheathed_slot" }
P.BLADE_AXES = { "auto", "-z", "+z", "+x", "-x", "+y", "-y" }
P.BLADE_AXIS_LABELS = { "Auto (Trail / -Z Sword)", "-Z (Sword Default)", "+Z", "+X", "-X", "+Y", "-Y" }
function P.blade_axis_labels(ctx)
    return {
        P.tr(ctx, "blade.axis_auto", "Auto (Trail / -Z Sword)"),
        P.tr(ctx, "blade.axis_neg_z", "-Z (Sword Default)"),
        "+Z", "+X", "-X", "+Y", "-Y"
    }
end
P.SOCKET_VIEWS = {
    "Recommended (Weapons & Key)",
    "Weapon Meshes Only",
    "All Meshes & Sub-Sockets",
    "All Sockets (Full)"
}
P.SOCKET_VIEW_KEYS = {
    "sock.view_recommended",
    "sock.view_weapons",
    "sock.view_meshes",
    "sock.view_all"
}
P.SOCKET_SORTS = { "Smart Priority", "Name (A-Z)", "Name (Z-A)" }
P.SOCKET_SORT_KEYS = { "sock.sort_smart", "sock.sort_az", "sock.sort_za" }
P.WEAPON_STATES = {
    "Always Active", "Weapon Drawn", "In Combat", "Drawn + Combat",
    "Low HP Surge", "Perfect Guard / Evade", "Manual Hotkey"
}
P.FILTER_CATEGORIES = {
    "All", "Persistent (.level)", "Combat (.action)",
    "Fire", "Frost", "Storm", "Shadow", "Holy", "Wind", "Magic", "Other"
}
P.FILTER_CATEGORY_KEYS = {
    "filter.all", "filter.level", "filter.action",
    "vfx_el.fire", "vfx_el.frost", "vfx_el.storm", "vfx_el.shadow",
    "vfx_el.holy", "vfx_el.wind", "vfx_el.magic", "vfx_el.other"
}
P.FILTER_CATEGORY_ELEMENTS = {
    nil, nil, nil,
    "Fire", "Frost", "Storm", "Shadow", "Holy", "Wind", "Magic", "Other"
}
P.NOISE_TERMS = {
    "smoke", "dust", "debris", "footprint", "dummy", "test_", "blank", "empty", "camera_", "ui_", "debug",
    "candle", "lamp", "lantern", "campfire", "hearth", "chimney", "fireplace", "stove",
    "cinder", "mote", "steam", "fog", "mist", "ripple", "rain", "snow_fall",
    "leaf", "petal", "insect", "water_drop", "blood_drop",
    "decal", "projection", "volume", "ground", "floor", "terrain",
    "water", "ocean", "cliff", "rock", "grass", "tree", "foliage", "bush",
    "screen", "post_", "postprocess", "vignette", "radial", "blur", "distortion", "shake",
    "cine", "cutscene", "seq_", "sequencer", "scorch", "burn_mark", "puddle",
    "cloud", "weather", "area_mark", "indicator", "telegraph",
    "material", "shader", "overlay", "dissolve", "hitflash", "flinch", "lava"
}
P.NOISE_TOKENS = {
    ash = true, rim = true, bug = true, fly = true, sea = true, sky = true, pool = true, zone = true
}

function P.load_cfg(cfg_api)
    return {
        enabled = cfg_api.bool("Global", "Enabled", true),
        deal_damage = cfg_api.bool("Global", "DealDamage", true),
        cam_jolt = cfg_api.bool("Global", "CameraJolt", false),
    }
end

function P.save_cfg(cfg_api, cfg)
    cfg_api.set("Global", "Enabled", cfg.enabled)
    cfg_api.set("Global", "DealDamage", cfg.deal_damage)
    cfg_api.set("Global", "CameraJolt", cfg.cam_jolt)
    cfg_api.save()
end

local function make_blank_enchant(id, name)
    return {
        id = id or ("ench_" .. tostring(math.floor(os.clock() * 1000))),
        name = name or "Custom Weapon Layer",
        enabled = true,
        element = "custom",
        effect = "",
        socket = "",
        scale = 0.75,
        speed = 1.0,
        offset_x = 0.0,
        offset_y = 0.0,
        offset_z = 0.0,
        rx = 0.0,
        ry = 0.0,
        rz = 0.0,
        blade_axis = "auto",
        blade_len = 0.90,
        blade_calibrated = false,
        blade_base_x = 0.0,
        blade_base_y = 0.0,
        blade_base_z = 0.0,
        blade_tip_x = 0.0,
        blade_tip_y = 0.0,
        blade_tip_z = -0.90,

        sheathed_separate = false,
        sheathed_socket = "",
        sheathed_scale = 0.75,
        sheathed_offset_x = 0.0,
        sheathed_offset_y = 0.0,
        sheathed_offset_z = 0.0,
        sheathed_rx = 0.0,
        sheathed_ry = 0.0,
        sheathed_rz = 0.0,
        sheathed_blade_axis = "auto",
        sheathed_blade_len = 0.90,
        sheathed_blade_calibrated = false,
        sheathed_blade_base_x = 0.0,
        sheathed_blade_base_y = 0.0,
        sheathed_blade_base_z = 0.0,
        sheathed_blade_tip_x = 0.0,
        sheathed_blade_tip_y = 0.0,
        sheathed_blade_tip_z = -0.90,

        state_mode = 2, -- Legacy fallback; direct boolean flags below take precedence
        show_drawn = true,
        show_sheathed = false,
        only_in_combat = false,
        only_low_hp = false,
        only_guard_surge = false,
        require_hotkey = false,
        low_hp_pct = 0.45,
        surge_dur = 6.0,
        hotkey = "",
        manual_active = true,
        auto_replay = true,
        replay_interval = 0.0,

        use_color_override = false,
        color = "#FF6B1AFF",
        emissive_color = "#FF8833FF",
        glow_intensity = 1.5,
        opacity = 1.0,
        particle_scale = 1.0,
        spawn_count = 0,

        proc_on_hit = true,
        require_active = true,
        attach_hit_enemy = true,
        proc_chance = 100,
        proc_cd = 0.65,
        proc_flat_dmg = 15,
        proc_pct_dmg = 0.15,
        splash_dmg = 10,
        splash_radius = 3.8,
        knockback = 2.5,
        groggy = 45,
        heal_self = 0,
        hitstop_ms = 0,
        jolt = 0.0,
        buff_row = 0,
        buff_dur_ms = 5000,
        buff_self = false,
        hit_effect = "",
        hit_scale = 1.0,
        hit_dur = 1.4,
        splash_effect = "",
        kill_effect = "",
        kill_splash_dmg = 25,
        kill_radius = 4.5,
    }
end
P.make_blank_enchant = make_blank_enchant

function P.default_enchants(ctx)
    local e1 = make_blank_enchant("lightning", P.tr(ctx, "preset.lightning", "Lightning"))
    e1.element, e1.state_mode, e1.enabled = "storm", 2, false
    e1.show_drawn, e1.show_sheathed, e1.only_in_combat = true, false, false
    e1.color, e1.emissive_color = "#B589FFFF", "#D5B5FFFF"
    e1.proc_flat_dmg, e1.splash_dmg, e1.hitstop_ms, e1.knockback = 18, 12, 0, 3.0
    return { e1 }
end

function P.migrate_stores(ctx)
    if type(ctx.enchants) ~= "table" or #ctx.enchants == 0 then ctx.enchants = P.default_enchants(ctx) end
    for _, en in ipairs(ctx.enchants) do
        if en.socket == "Gimmick_Hand_R_00_Socket" then en.socket = "" end
        if not ctx.cfg.cam_jolt then en.jolt = 0.0 end
        if en.show_drawn == nil then
            local m = en.state_mode or 2
            en.show_drawn = true
            en.show_sheathed = (m == 1 or m == 3 or m == 7)
            en.only_in_combat = (m == 3 or m == 4)
            en.only_low_hp = (m == 5)
            en.only_guard_surge = (m == 6)
            en.require_hotkey = (m == 7)
        end
        if en.use_color_override == nil then en.use_color_override = false end
        if type(en.color) ~= "string" or #en.color == 0 then en.color = "#FF6B1AFF" end
        if type(en.emissive_color) ~= "string" or #en.emissive_color == 0 then en.emissive_color = "#FF8833FF" end
        if en.glow_intensity == nil then en.glow_intensity = 1.5 end
        if en.opacity == nil then en.opacity = 1.0 end
        if en.particle_scale == nil then en.particle_scale = 1.0 end
        if en.spawn_count == nil then en.spawn_count = 0 end
        en.rx = en.rx or 0.0
        en.ry = en.ry or 0.0
        en.rz = en.rz or 0.0
        if type(en.blade_axis) ~= "string" or #en.blade_axis == 0 then en.blade_axis = "auto" end
        if type(en.blade_len) ~= "number" or en.blade_len < 0.15 then en.blade_len = 0.90 end
        en.blade_calibrated = (en.blade_calibrated == true)
        en.blade_base_x = en.blade_base_x or 0.0
        en.blade_base_y = en.blade_base_y or 0.0
        en.blade_base_z = en.blade_base_z or 0.0
        en.blade_tip_x = en.blade_tip_x or 0.0
        en.blade_tip_y = en.blade_tip_y or 0.0
        if en.blade_tip_z == nil then en.blade_tip_z = -(en.blade_len or 0.90) end

        if en.sheathed_separate == nil then en.sheathed_separate = false end
        if type(en.sheathed_socket) ~= "string" then en.sheathed_socket = "" end
        if en.sheathed_scale == nil then en.sheathed_scale = en.scale or 0.75 end
        en.sheathed_offset_x = en.sheathed_offset_x or 0.0
        en.sheathed_offset_y = en.sheathed_offset_y or 0.0
        en.sheathed_offset_z = en.sheathed_offset_z or 0.0
        en.sheathed_rx = en.sheathed_rx or 0.0
        en.sheathed_ry = en.sheathed_ry or 0.0
        en.sheathed_rz = en.sheathed_rz or 0.0
        if type(en.sheathed_blade_axis) ~= "string" or #en.sheathed_blade_axis == 0 then en.sheathed_blade_axis = "auto" end
        if type(en.sheathed_blade_len) ~= "number" or en.sheathed_blade_len < 0.15 then en.sheathed_blade_len = en.blade_len or 0.90 end
        en.sheathed_blade_calibrated = (en.sheathed_blade_calibrated == true)
        en.sheathed_blade_base_x = en.sheathed_blade_base_x or 0.0
        en.sheathed_blade_base_y = en.sheathed_blade_base_y or 0.0
        en.sheathed_blade_base_z = en.sheathed_blade_base_z or 0.0
        en.sheathed_blade_tip_x = en.sheathed_blade_tip_x or 0.0
        en.sheathed_blade_tip_y = en.sheathed_blade_tip_y or 0.0
        if en.sheathed_blade_tip_z == nil then en.sheathed_blade_tip_z = -(en.sheathed_blade_len or 0.90) end
    end
end

function P.apply_style_opts(opts, src)
    if not (src and src.use_color_override) then return opts end
    if type(src.color) == "string" and src.color:sub(1, 1) == "#" then
        opts.color = src.color
    end
    local em = (type(src.emissive_color) == "string" and src.emissive_color:sub(1, 1) == "#") and src.emissive_color or opts.color
    if em then opts.emissive = em end
    opts.glow = clamp(src.glow_intensity or 1.5, 0.0, 25.0)
    opts.opacity = clamp(src.opacity or 1.0, 0.0, 5.0)
    if src.particle_scale and math.abs(src.particle_scale - 1.0) > 0.01 then
        opts.particle_scale = clamp(src.particle_scale, 0.05, 10.0)
    end
    if src.spawn_count and src.spawn_count >= 1 then
        opts.spawn_count = math.floor(clamp(src.spawn_count, 1, 1000))
    end
    return opts
end

function P.make_style_key(e)
    return string.format("%s|%s|%s|%.2f|%.2f|%.2f|%d|%.2f",
        tostring(e.use_color_override == true),
        tostring(e.color or ""),
        tostring(e.emissive_color or ""),
        e.glow_intensity or 1.5,
        e.opacity or 1.0,
        e.particle_scale or 1.0,
        e.spawn_count or 0,
        e.speed or 1.0)
end

function P.get_pose(e, pose)
    if not e then
        return {
            pose = "drawn", socket = "", scale = 0.75,
            offset_x = 0.0, offset_y = 0.0, offset_z = 0.0,
            rx = 0.0, ry = 0.0, rz = 0.0,
            blade_axis = "auto", blade_len = 0.90, blade_calibrated = false,
            blade_base_x = 0.0, blade_base_y = 0.0, blade_base_z = 0.0,
            blade_tip_x = 0.0, blade_tip_y = 0.0, blade_tip_z = -0.90,
        }
    end
    if pose == "sheathed" and e.sheathed_separate ~= false then
        return {
            pose = "sheathed",
            socket = e.sheathed_socket or "",
            scale = e.sheathed_scale or e.scale or 0.75,
            offset_x = e.sheathed_offset_x or 0.0,
            offset_y = e.sheathed_offset_y or 0.0,
            offset_z = e.sheathed_offset_z or 0.0,
            rx = e.sheathed_rx or 0.0,
            ry = e.sheathed_ry or 0.0,
            rz = e.sheathed_rz or 0.0,
            blade_axis = e.sheathed_blade_axis or "auto",
            blade_len = e.sheathed_blade_len or 0.90,
            blade_calibrated = (e.sheathed_blade_calibrated == true),
            blade_base_x = e.sheathed_blade_base_x or 0.0,
            blade_base_y = e.sheathed_blade_base_y or 0.0,
            blade_base_z = e.sheathed_blade_base_z or 0.0,
            blade_tip_x = e.sheathed_blade_tip_x or 0.0,
            blade_tip_y = e.sheathed_blade_tip_y or 0.0,
            blade_tip_z = e.sheathed_blade_tip_z or -(e.sheathed_blade_len or 0.90),
        }
    end
    return {
        pose = "drawn",
        socket = e.socket or "",
        scale = e.scale or 0.75,
        offset_x = e.offset_x or 0.0,
        offset_y = e.offset_y or 0.0,
        offset_z = e.offset_z or 0.0,
        rx = e.rx or 0.0,
        ry = e.ry or 0.0,
        rz = e.rz or 0.0,
        blade_axis = e.blade_axis or "auto",
        blade_len = e.blade_len or 0.90,
        blade_calibrated = (e.blade_calibrated == true),
        blade_base_x = e.blade_base_x or 0.0,
        blade_base_y = e.blade_base_y or 0.0,
        blade_base_z = e.blade_base_z or 0.0,
        blade_tip_x = e.blade_tip_x or 0.0,
        blade_tip_y = e.blade_tip_y or 0.0,
        blade_tip_z = e.blade_tip_z or -(e.blade_len or 0.90),
    }
end

function P.set_pose_field(e, pose, field, value)
    if not e or type(field) ~= "string" then return end
    if pose == "sheathed" and e.sheathed_separate ~= false then
        e["sheathed_" .. field] = value
    else
        e[field] = value
    end
end

function P.copy_drawn_to_sheathed(e)
    if not e then return end
    e.sheathed_socket = e.socket or ""
    e.sheathed_scale = e.scale or 0.75
    e.sheathed_offset_x = e.offset_x or 0.0
    e.sheathed_offset_y = e.offset_y or 0.0
    e.sheathed_offset_z = e.offset_z or 0.0
    e.sheathed_rx = e.rx or 0.0
    e.sheathed_ry = e.ry or 0.0
    e.sheathed_rz = e.rz or 0.0
    e.sheathed_blade_axis = e.blade_axis or "auto"
    e.sheathed_blade_len = e.blade_len or 0.90
    e.sheathed_blade_calibrated = (e.blade_calibrated == true)
    e.sheathed_blade_base_x = e.blade_base_x or 0.0
    e.sheathed_blade_base_y = e.blade_base_y or 0.0
    e.sheathed_blade_base_z = e.blade_base_z or 0.0
    e.sheathed_blade_tip_x = e.blade_tip_x or 0.0
    e.sheathed_blade_tip_y = e.blade_tip_y or 0.0
    e.sheathed_blade_tip_z = e.blade_tip_z or -(e.blade_len or 0.90)
end

function P.copy_sheathed_to_drawn(e)
    if not e then return end
    if type(e.sheathed_socket) == "string" and #e.sheathed_socket > 0 then
        e.socket = e.sheathed_socket
    end
    e.scale = e.sheathed_scale or e.scale or 0.75
    e.offset_x = e.sheathed_offset_x or 0.0
    e.offset_y = e.sheathed_offset_y or 0.0
    e.offset_z = e.sheathed_offset_z or 0.0
    e.rx = e.sheathed_rx or 0.0
    e.ry = e.sheathed_ry or 0.0
    e.rz = e.sheathed_rz or 0.0
    e.blade_axis = e.sheathed_blade_axis or "auto"
    e.blade_len = e.sheathed_blade_len or 0.90
    e.blade_calibrated = (e.sheathed_blade_calibrated == true)
    e.blade_base_x = e.sheathed_blade_base_x or 0.0
    e.blade_base_y = e.sheathed_blade_base_y or 0.0
    e.blade_base_z = e.sheathed_blade_base_z or 0.0
    e.blade_tip_x = e.sheathed_blade_tip_x or 0.0
    e.blade_tip_y = e.sheathed_blade_tip_y or 0.0
    e.blade_tip_z = e.sheathed_blade_tip_z or -(e.blade_len or 0.90)
end

local function is_legacy_socket(cur, to_part, calibrated)
    if type(cur) ~= "string" or #cur == 0 or cur == "Gimmick_Hand_R_00_Socket" then return true end
    if not to_part or calibrated then return false end
    return cur == "Bip_Weapon_R" or cur == "Bip_Weapon_L" or
           cur == "MainWeapon_Sword_R_Socket" or cur == "UpperWeapon_00_Socket"
end

function P.upgrade_enchant_sockets(ctx, def_sock, def_sheath)
    if not ctx or not ctx.enchants then return end
    local is_part_def = type(def_sock) == "string" and def_sock:sub(1, 5) == "part:"
    local is_part_sheath = type(def_sheath) == "string" and def_sheath:sub(1, 5) == "part:"
    local changed = false
    for _, en in ipairs(ctx.enchants) do
        if is_legacy_socket(en.sheathed_socket, is_part_sheath, en.sheathed_blade_calibrated == true) and
           type(def_sheath) == "string" and #def_sheath > 0 and en.sheathed_socket ~= def_sheath then
            en.sheathed_socket = def_sheath
            changed = true
        end
        if is_legacy_socket(en.socket, is_part_def, en.blade_calibrated == true) and
           type(def_sock) == "string" and #def_sock > 0 then
            if is_part_def and en.sheathed_blade_calibrated == true and en.sheathed_socket == def_sock then
                P.copy_sheathed_to_drawn(en)
            else
                if en.socket ~= def_sock then en.socket = def_sock end
                if math.abs(en.offset_x or 0.0) < 0.01 and math.abs(en.offset_z or 0.0) < 0.01 and
                   (math.abs((en.offset_y or 0.0) - 0.70) < 0.05 or math.abs((en.offset_y or 0.0) - 0.35) < 0.05) then
                    en.offset_y = 0.0
                end
            end
            changed = true
        end
    end
    if changed and ctx.save_stores then ctx.save_stores() end
end

function P.blade_axis_vec(axis_name, _socket_name)
    if axis_name == "+z" then return 0.0, 0.0, 1.0 end
    if axis_name == "+x" then return 1.0, 0.0, 0.0 end
    if axis_name == "-x" then return -1.0, 0.0, 0.0 end
    if axis_name == "+y" then return 0.0, 1.0, 0.0 end
    if axis_name == "-y" then return 0.0, -1.0, 0.0 end
    return 0.0, 0.0, -1.0 -- "auto" and "-z" (Crimson Desert MainWeapon_Sword_R_Socket blade direction)
end

local function has_any_term(lo, terms)
    for _, t in ipairs(terms) do
        if lo:find(t, 1, true) then return true end
    end
    return false
end

local WEAPON_MESH_TERMS = { "weapon", "sword", "blade", "bow", "crossbow", "spear", "pike", "axe", "dagger", "mace", "hammer", "halberd", "katana", "rapier", "shield" }
local SHEATH_TERMS = { "sheath", "scabbard", "holster", "onback", "weapon_case", "weapon_back", "back_weapon", "waist_weapon", "case" }

function P.classify_socket(name, ctx)
    local lo = tostring(name or ""):lower()
    if lo:sub(1, 5) == "part:" then
        local slash = lo:find("/", 1, true)
        if not slash then
            if lo:sub(1, 6) == "part:@" then return P.trim_text(P.tr(ctx, "cat.sock_live", "1. Live Weapons"), 63), 0 end
            if has_any_term(lo, SHEATH_TERMS) then return P.trim_text(P.tr(ctx, "cat.sock_sheaths", "4. Sheaths & Cases"), 63), 3 end
            if has_any_term(lo, WEAPON_MESH_TERMS) then return P.trim_text(P.tr(ctx, "cat.sock_weapon_meshes", "2. Weapon Meshes"), 63), 1 end
            return P.trim_text(P.tr(ctx, "cat.sock_mesh_other", "7. Mesh Parts (Other)"), 63), 6
        end
        local prefix = lo:sub(1, slash - 1)
        if has_any_term(prefix, SHEATH_TERMS) then return P.trim_text(P.tr(ctx, "cat.sock_sheaths", "4. Sheaths & Cases"), 63), 3 end
        if prefix:sub(1, 6) == "part:@" or has_any_term(prefix, WEAPON_MESH_TERMS) then
            return P.trim_text(P.tr(ctx, "cat.sock_weapon_subs", "3. Weapon Sub-Sockets"), 63), 2
        end
        return P.trim_text(P.tr(ctx, "cat.sock_mesh_other", "7. Mesh Parts (Other)"), 63), 6
    end
    if has_any_term(lo, SHEATH_TERMS) then return P.trim_text(P.tr(ctx, "cat.sock_sheaths", "4. Sheaths & Cases"), 63), 3 end
    if has_any_term(lo, { "fx_trail", "trail", "blade", "mainweapon", "subweapon", "bip_weapon", "weapon", "sword", "wp_" }) then
        return P.trim_text(P.tr(ctx, "cat.sock_skel_weapon", "5. Skeleton: Weapon"), 63), 4
    end
    if has_any_term(lo, { "hand", "wrist" }) then return P.trim_text(P.tr(ctx, "cat.sock_skel_hand", "6. Skeleton: Hand"), 63), 5 end
    if has_any_term(lo, { "spine", "chest", "pelvis", "hip", "back" }) then return P.trim_text(P.tr(ctx, "cat.sock_skel_body", "8. Skeleton: Body"), 63), 7 end
    return P.trim_text(P.tr(ctx, "cat.sock_skel_other", "9. Skeleton: Other"), 63), 8
end

function P.sort_sockets_for_ui(live_sockets, view_mode, sort_mode, ensure_raw, ctx)
    local out = {}
    if not live_sockets then return out end
    local vm = view_mode or 1
    local sm = sort_mode or 1
    for i = 1, #live_sockets do
        local s = live_sockets[i]
        local lo = tostring(s):lower()
        local cat, prio = P.classify_socket(s, ctx)
        local keep = (ensure_raw and #ensure_raw > 0 and s == ensure_raw)
        if not keep then
            if vm == 2 then
                keep = (prio <= 1)
            elseif vm == 3 then
                keep = (lo:sub(1, 5) == "part:")
            elseif vm == 4 then
                keep = true
            else
                if prio <= 1 then
                    keep = true
                elseif prio == 2 then
                    local slash = lo:find("/", 1, true)
                    local sub = slash and lo:sub(slash + 1) or lo
                    keep = (not has_any_term(lo, { "childsocket", "gimmick" })) and
                           has_any_term(sub, { "trail", "weapon", "blade", "tip", "base" })
                elseif prio == 3 then
                    keep = not has_any_term(lo, { "childsocket", "gimmick" })
                elseif prio == 4 or prio == 5 then
                    keep = not has_any_term(lo, { "gimmick", "childsocket" })
                end
            end
        end
        if keep then
            out[#out + 1] = { label = P.trim_text(s, 110), category = cat, raw = s, _prio = prio, _lo = lo }
        end
    end
    table.sort(out, function(a, b)
        if sm == 2 then return a._lo < b._lo end
        if sm == 3 then return a._lo > b._lo end
        if a._prio ~= b._prio then return a._prio < b._prio end
        return a._lo < b._lo
    end)
    return out
end

function P.preferred_socket(live_sockets, hint)
    if not live_sockets or #live_sockets == 0 then return hint or "" end
    local lo_hint = tostring(hint or ""):lower()
    local is_weapon_r = (lo_hint == "weapon_r" or lo_hint == "")
    local function is_sheath_or_gimmick(lo)
        return has_any_term(lo, { "gimmick", "sheath", "scabbard", "holster", "case", "onback", "back_weapon", "weapon_back" })
    end
    if is_weapon_r then
        for i = 1, #live_sockets do
            if live_sockets[i]:lower() == "part:@mainweapon" then
                return live_sockets[i]
            end
        end
        for i = 1, #live_sockets do
            local lo = live_sockets[i]:lower()
            if lo:sub(1, 5) == "part:" and not lo:find("/", 1, true) and
                has_any_term(lo, { "mainweapon", "sword", "dagger", "axe", "spear", "mace", "hammer", "blade", "weapon" }) and
                not is_sheath_or_gimmick(lo) then
                return live_sockets[i]
            end
        end
    elseif #lo_hint > 0 then
        for i = 1, #live_sockets do
            local s = live_sockets[i]:lower()
            if s:find(lo_hint, 1, true) and not s:find("gimmick", 1, true) then
                return live_sockets[i]
            end
        end
    end
    local prefs = {
        "mainweapon_sword_r_socket", "fx_trail_00_socket", "sword_r", "bip_weapon_r", "weapon_r", "wp_r", "r_weapon", "sword", "blade",
        "r_hand", "hand_r", "righthand", "weapon_l", "l_hand", "hand_l", "spine", "root"
    }
    for _, p in ipairs(prefs) do
        for i = 1, #live_sockets do
            local s = live_sockets[i]:lower()
            if s:find(p, 1, true) and not is_sheath_or_gimmick(s) then
                return live_sockets[i]
            end
        end
    end
    for i = 1, #live_sockets do
        if not live_sockets[i]:lower():find("gimmick", 1, true) then
            return live_sockets[i]
        end
    end
    return live_sockets[1] or ""
end

function P.preferred_sheathed_socket(live_sockets)
    if not live_sockets or #live_sockets == 0 then return "" end
    local function is_hand_or_gimmick(lo)
        return has_any_term(lo, { "bip_weapon_r", "bip_weapon_l", "hand", "wrist", "finger", "gimmick" })
    end
    for i = 1, #live_sockets do
        if live_sockets[i]:lower() == "part:@mainweapon" then
            return live_sockets[i]
        end
    end
    for i = 1, #live_sockets do
        local lo = live_sockets[i]:lower()
        if lo:sub(1, 5) == "part:" and not lo:find("/", 1, true) and
            has_any_term(lo, { "mainweapon", "sword", "dagger", "axe", "spear", "mace", "hammer", "blade", "weapon" }) and
            not is_hand_or_gimmick(lo) and not has_any_term(lo, { "case", "sheath", "scabbard", "holster" }) then
            return live_sockets[i]
        end
    end
    for i = 1, #live_sockets do
        local lo = live_sockets[i]:lower()
        if lo:sub(1, 5) == "part:" and has_any_term(lo, { "case", "sheath", "scabbard", "holster" }) and not is_hand_or_gimmick(lo) then
            return live_sockets[i]
        end
    end
    local prefs = {
        "sheath", "scabbard", "holster", "onback", "weapon_case", "weapon_back", "back_weapon",
        "sword_back", "back_sword", "waist_weapon", "weapon_waist", "hip_weapon",
        "spine2", "spine1", "spine", "chest", "pelvis", "back"
    }
    for _, p in ipairs(prefs) do
        for i = 1, #live_sockets do
            local lo = live_sockets[i]:lower()
            if lo:find(p, 1, true) and not is_hand_or_gimmick(lo) then
                return live_sockets[i]
            end
        end
    end
    for i = 1, #live_sockets do
        if not is_hand_or_gimmick(live_sockets[i]:lower()) then
            return live_sockets[i]
        end
    end
    return live_sockets[1] or ""
end

function P.find_blade_socket_pair(live_sockets, active_sock)
    if not live_sockets or #live_sockets < 2 then return nil end
    local act_lo = tostring(active_sock or ""):lower()
    local part_prefix = nil
    if act_lo:sub(1, 5) == "part:" then
        part_prefix = (act_lo:match("^(part:[^/]+)") or act_lo) .. "/"
    elseif #act_lo > 0 and has_any_term(act_lo, { "_l", "left", "subweapon", "sheath", "spine", "pelvis", "chest", "back" }) then
        return nil
    end
    local by_low = {}
    for i = 1, #live_sockets do
        local lo = live_sockets[i]:lower()
        if not part_prefix or lo:sub(1, #part_prefix) == part_prefix then
            by_low[lo] = live_sockets[i]
        end
    end
    local pfx = part_prefix or ""
    if by_low[pfx .. "fx_trail_00_socket"] and by_low[pfx .. "fx_trail_01_socket"] then
        return by_low[pfx .. "fx_trail_00_socket"], by_low[pfx .. "fx_trail_01_socket"]
    end
    local pair_suffixes = {
        { "_00", "_01" }, { "_00_socket", "_01_socket" },
        { "_start", "_end" }, { "_base", "_tip" }, { "_bottom", "_top" }
    }
    for lo, orig_a in pairs(by_low) do
        local sub_lo = part_prefix and lo:sub(#part_prefix + 1) or lo
        if has_any_term(sub_lo, { "trail", "blade", "sword", "weapon" }) then
            for _, suf in ipairs(pair_suffixes) do
                local s1, s2 = suf[1], suf[2]
                if #sub_lo > #s1 and lo:sub(-#s1) == s1 then
                    local lo_b = lo:sub(1, #lo - #s1) .. s2
                    if by_low[lo_b] then
                        return orig_a, by_low[lo_b]
                    end
                end
            end
        end
    end
    return nil
end

function P.compute_aim_point(cfg, actors, px, py, pz, yaw, pk, max_dist)
    local dist_cap = max_dist or 45.0
    local cam = game.camera and game.camera.pose and game.camera.pose() or nil
    if cfg.auto_aim_target and game.world and game.world.target and actors then
        local tgt = game.world.target()
        if tgt and tgt.actor_key and tgt.actor_key ~= 0 and tgt.actor_key ~= pk then
            for i = 1, #actors do
                local a = actors[i]
                if a.key == tgt.actor_key and not a.dead and a.x then
                    return a.x, a.y + 1.05, a.z, a
                end
            end
        end
    end
    if game.world and game.world.raycast then
        local hit = game.world.raycast(dist_cap)
        if hit and hit.hit and hit.x then
            local ref_x = px or (cam and cam.x) or hit.x
            local ref_y = (py and (py + 1.0)) or (cam and cam.y) or hit.y
            local ref_z = pz or (cam and cam.z) or hit.z
            local d2 = (hit.x - ref_x)^2 + (hit.y - ref_y)^2 + (hit.z - ref_z)^2
            if d2 >= 4.0 then return hit.x, hit.y, hit.z, nil end
        end
    end
    if cam and cam.valid then
        return cam.x + cam.fwd_x * math.min(24.0, dist_cap), cam.y + cam.fwd_y * math.min(24.0, dist_cap), cam.z + cam.fwd_z * math.min(24.0, dist_cap), nil
    end
    if px then
        local rad = math.rad(yaw or 0)
        return px + math.sin(rad) * 18.0, py + 1.0, pz + math.cos(rad) * 18.0, nil
    end
    return nil
end

function P.world_to_local_in_socket(st, wx, wy, wz)
    local qx, qy, qz, qw = st.qx or 0.0, st.qy or 0.0, st.qz or 0.0, st.qw or 1.0
    local n2 = qx * qx + qy * qy + qz * qz + qw * qw
    if n2 > 1e-12 then
        local inv = 1.0 / math.sqrt(n2)
        qx, qy, qz, qw = -qx * inv, -qy * inv, -qz * inv, qw * inv
    else
        qx, qy, qz, qw = 0.0, 0.0, 0.0, 1.0
    end
    local dx, dy, dz = wx - st.x, wy - st.y, wz - st.z
    local tx = 2.0 * (qy * dz - qz * dy)
    local ty = 2.0 * (qz * dx - qx * dz)
    local tz = 2.0 * (qx * dy - qy * dx)
    local rx = dx + qw * tx + (qy * tz - qz * ty)
    local ry = dy + qw * ty + (qz * tx - qx * tz)
    local rz = dz + qw * tz + (qx * ty - qy * tx)
    local sx = (math.abs(st.sx or 1.0) > 0.01) and st.sx or 1.0
    local sy = (math.abs(st.sy or 1.0) > 0.01) and st.sy or 1.0
    local sz = (math.abs(st.sz or 1.0) > 0.01) and st.sz or 1.0
    return rx / sx, ry / sy, rz / sz
end

function P.enchant_summary_tag(e, ctx)
    local parts = {}
    parts[#parts + 1] = e.enabled and P.tr(ctx, "tag.on", "ON") or P.tr(ctx, "tag.off", "OFF")
    local el_raw = tostring(e.element or "custom")
    parts[#parts + 1] = P.tr(ctx, "el." .. el_raw, el_raw)
    if e.show_drawn and e.show_sheathed then parts[#parts + 1] = P.tr(ctx, "tag.always", "Always")
    elseif e.show_drawn then parts[#parts + 1] = P.tr(ctx, "tag.drawn", "Drawn")
    elseif e.show_sheathed then parts[#parts + 1] = P.tr(ctx, "tag.sheathed", "Sheathed")
    else parts[#parts + 1] = P.tr(ctx, "tag.muted", "Muted") end
    if e.only_in_combat then parts[#parts + 1] = P.tr(ctx, "tag.combat", "Combat") end
    if e.proc_on_hit then parts[#parts + 1] = P.tr(ctx, "tag.hit", "Hit") end
    return P.trim_text(table.concat(parts, " | "), 63)
end

function P.format_pose_tip(ctx, e, pose)
    local pdata = P.get_pose(e, pose)
    local live_tag = ctx.weapon_drawn_live and P.tr(ctx, "pose.drawn", "Drawn") or P.tr(ctx, "pose.sheathed", "Sheathed")
    local edit_tag = (e.sheathed_separate == false) and P.tr(ctx, "pose.shared", "Shared (Drawn+Sheathed)")
        or ((pose == "sheathed") and P.tr(ctx, "pose.sheathed_slot", "Sheathed Slot") or P.tr(ctx, "pose.drawn_slot", "Drawn Slot"))
    local blade_tag
    if pdata.blade_calibrated then
        local dist = math.sqrt((pdata.blade_tip_x - pdata.blade_base_x)^2 + (pdata.blade_tip_y - pdata.blade_base_y)^2 + (pdata.blade_tip_z - pdata.blade_base_z)^2)
        blade_tag = string.format("%s (%.2fm)", P.tr(ctx, "blade.src_calibrated", "Calibrated"), dist)
    elseif ctx.resolve_blade_segment and ctx.boot_complete then
        local seg = ctx.resolve_blade_segment(e, pose, ctx.last_p_actor or 0)
        blade_tag = string.format("%s (%.2fm)", seg.source, seg.length)
    else
        local ax_raw = pdata.blade_axis or "auto"
        local ax_lbl = (ax_raw == "auto") and P.tr(ctx, "blade.src_auto", "Auto (-Z Sword)") or P.tr(ctx, "blade.src_axis", { axis = ax_raw }, "Axis {axis}")
        blade_tag = string.format("%s (%.2fm)", ax_lbl, pdata.blade_len or 0.90)
    end
    return P.trim_text(P.tr(ctx, "text.pose_tip", {
        edit = edit_tag,
        live = live_tag,
        blade = blade_tag,
    }, "Editing: {edit} (Live: {live}) | Blade: {blade} | Drag 3D Gizmo (Shift=fine)"), 240)
end

function P.resolve_blade_segment(ctx, e, pose, p_actor)
    local p = pose or ctx.active_edit_pose(e)
    local pdata = P.get_pose(e, p)
    local active_sock = ctx.resolve_enchant_socket(e, p)
    if pdata.blade_calibrated then
        local bx, by, bz = pdata.blade_base_x or 0.0, pdata.blade_base_y or 0.0, pdata.blade_base_z or 0.0
        local tx, ty, tz = pdata.blade_tip_x or 0.0, pdata.blade_tip_y or 0.0, pdata.blade_tip_z or -(pdata.blade_len or 0.90)
        local dist = math.sqrt((tx - bx)^2 + (ty - by)^2 + (tz - bz)^2)
        return { bx = bx, by = by, bz = bz, tx = tx, ty = ty, tz = tz, length = dist, source = P.tr(ctx, "blade.src_calibrated", "Calibrated") }
    end
    if pdata.blade_axis == "auto" and game.vfx and game.vfx.socket_transform then
        local bsock, tsock = P.find_blade_socket_pair(ctx.live_sockets, active_sock)
        if bsock and tsock then
            local ok_b, sb = pcall(game.vfx.socket_transform, bsock, p_actor or 0)
            local ok_t, st = pcall(game.vfx.socket_transform, tsock, p_actor or 0)
            local sa = (active_sock == bsock) and sb or ((active_sock == tsock) and st or nil)
            if not sa and #active_sock > 0 then
                local ok_a, res_a = pcall(game.vfx.socket_transform, active_sock, p_actor or 0)
                if ok_a then sa = res_a end
            end
            if ok_b and ok_t and sb and sb.valid and sb.matched and st and st.valid and st.matched and sa and sa.valid and sa.matched then
                local bx, by, bz = P.world_to_local_in_socket(sa, sb.x, sb.y, sb.z)
                local tx, ty, tz = P.world_to_local_in_socket(sa, st.x, st.y, st.z)
                local dist = math.sqrt((tx - bx)^2 + (ty - by)^2 + (tz - bz)^2)
                local base_off = math.sqrt(bx * bx + by * by + bz * bz)
                if dist >= 0.25 and dist <= 3.0 and base_off <= 0.50 then
                    return { bx = bx, by = by, bz = bz, tx = tx, ty = ty, tz = tz, length = dist, source = P.tr(ctx, "blade.src_trail", "Trail Sockets") }
                end
            end
        end
    end
    local ax, ay, az = P.blade_axis_vec(pdata.blade_axis, active_sock)
    local len = clamp(pdata.blade_len or 0.90, 0.15, 3.0)
    local src = (pdata.blade_axis == "auto")
        and P.tr(ctx, "blade.src_auto", "Auto (-Z Sword)")
        or P.tr(ctx, "blade.src_axis", { axis = tostring(pdata.blade_axis) }, "Axis {axis}")
    return { bx = 0.0, by = 0.0, bz = 0.0, tx = ax * len, ty = ay * len, tz = az * len, length = len, source = src }
end

function P.apply_blade_preset(ctx, e, pose, frac, scale_opt, p_actor, UI)
    if not e then return end
    local p = pose or ctx.active_edit_pose(e)
    local seg = P.resolve_blade_segment(ctx, e, p, p_actor)
    P.set_pose_field(e, p, "offset_x", clamp(seg.bx + (seg.tx - seg.bx) * frac, -2.0, 2.0))
    P.set_pose_field(e, p, "offset_y", clamp(seg.by + (seg.ty - seg.by) * frac, -2.0, 2.0))
    P.set_pose_field(e, p, "offset_z", clamp(seg.bz + (seg.tz - seg.bz) * frac, -2.0, 2.0))
    if scale_opt then P.set_pose_field(e, p, "scale", scale_opt) end
    ctx.save_stores()
    if UI then UI.sync_enchant_editor_ui() end
end

function P.mark_blade_point(ctx, e, pose, which, UI)
    if not e then return end
    local p = pose or ctx.active_edit_pose(e)
    local pdata = P.get_pose(e, p)
    local ox, oy, oz = pdata.offset_x or 0.0, pdata.offset_y or 0.0, pdata.offset_z or 0.0
    if which == "base" then
        P.set_pose_field(e, p, "blade_base_x", ox)
        P.set_pose_field(e, p, "blade_base_y", oy)
        P.set_pose_field(e, p, "blade_base_z", oz)
        if not pdata.blade_calibrated then
            local ax, ay, az = P.blade_axis_vec(pdata.blade_axis, ctx.resolve_enchant_socket(e, p))
            local len = clamp(pdata.blade_len or 0.90, 0.15, 2.5)
            P.set_pose_field(e, p, "blade_tip_x", ox + ax * len)
            P.set_pose_field(e, p, "blade_tip_y", oy + ay * len)
            P.set_pose_field(e, p, "blade_tip_z", oz + az * len)
        end
    else
        if not pdata.blade_calibrated then
            P.set_pose_field(e, p, "blade_base_x", 0.0)
            P.set_pose_field(e, p, "blade_base_y", 0.0)
            P.set_pose_field(e, p, "blade_base_z", 0.0)
        end
        P.set_pose_field(e, p, "blade_tip_x", ox)
        P.set_pose_field(e, p, "blade_tip_y", oy)
        P.set_pose_field(e, p, "blade_tip_z", oz)
    end
    P.set_pose_field(e, p, "blade_calibrated", true)
    local updated = P.get_pose(e, p)
    local dist = math.sqrt((updated.blade_tip_x - updated.blade_base_x)^2 + (updated.blade_tip_y - updated.blade_base_y)^2 + (updated.blade_tip_z - updated.blade_base_z)^2)
    if dist >= 0.05 then
        P.set_pose_field(e, p, "blade_len", clamp(dist, 0.15, 2.50))
    end
    ctx.save_stores()
    if UI then UI.sync_enchant_editor_ui() end
    local pose_lbl = (p == "sheathed") and P.tr(ctx, "pose.sheathed", "Sheathed") or P.tr(ctx, "pose.drawn", "Drawn")
    local pt_lbl = (which == "base") and P.tr(ctx, "blade.point_base", "base") or P.tr(ctx, "blade.point_tip", "tip")
    bsx.ui.toast(P.trim_text(P.tr(ctx, "toast.marked_blade", {
        pose = pose_lbl,
        point = pt_lbl,
        dist = string.format("%.2f", dist),
    }, "Marked {pose} {point} ({dist}m)"), 155), { level = "ok" })
end

function P.clear_blade_calibration(ctx, e, pose, UI)
    if not e then return end
    local p = pose or ctx.active_edit_pose(e)
    P.set_pose_field(e, p, "blade_calibrated", false)
    ctx.save_stores()
    if UI then UI.sync_enchant_editor_ui() end
    local pose_lbl = (p == "sheathed") and P.tr(ctx, "pose.sheathed", "Sheathed") or P.tr(ctx, "pose.drawn", "Drawn")
    bsx.ui.toast(P.trim_text(P.tr(ctx, "toast.cleared_blade", {
        pose = pose_lbl,
    }, "Cleared blade calibration ({pose})"), 155), { level = "info" })
end

function P.is_hostile(a, pfac, pk)
    if not a or a.controlled or a.dead or a.dying or not a.key or a.key == 0 or a.key == pk then return false end
    if a.kind == "child" then
        if pk ~= 0 and game.actors and game.actors.has_aggro then
            local ok_ag, ag = pcall(game.actors.has_aggro, a.key, pk)
            return ok_ag and ag == true
        end
        return false
    end
    if pfac and pfac >= 0 and a.faction and game.factions and game.factions.agreement then
        local ok_f, res = pcall(game.factions.agreement, pfac, a.faction)
        if ok_f and res ~= nil then return res <= 2 end
    end
    if pfac and pfac >= 0 and a.faction == pfac then return false end
    return true
end

function P.deal_damage(ctx, target_key, disp_dmg, cached_pk, set_proc_fn)
    if not ctx.cfg.deal_damage or not target_key or target_key <= 0 or (tonumber(disp_dmg) or 0) <= 0 then return false end
    if not cached_pk or cached_pk == 0 or target_key == cached_pk then return false end
    if not (game.stats and game.stats.add_actor) then return false end
    local d = math.floor(clamp(disp_dmg, 1, 90000) * 1000)
    set_proc_fn(true)
    local ok, why = pcall(game.stats.add_actor, target_key, 0, -d)
    set_proc_fn(false)
    if not ok then
        if ctx.set_diag then ctx.set_diag("diag.add_actor", { err = tostring(why) })
        else ctx.last_diag_str = P.trim_text("add_actor: " .. tostring(why), 95) end
    end
    return ok == true
end

function P.heal_actor(ctx, actor_key, stat_id, disp_amt, set_proc_fn)
    if not actor_key or actor_key <= 0 or (tonumber(disp_amt) or 0) <= 0 then return false end
    if not (game.stats and game.stats.add_actor) then return false end
    local d = math.floor(clamp(disp_amt, 1, 50000) * 1000)
    set_proc_fn(true)
    local ok, why = pcall(game.stats.add_actor, actor_key, stat_id, d)
    set_proc_fn(false)
    if not ok then
        if ctx.set_diag then ctx.set_diag("diag.heal", { err = tostring(why) })
        else ctx.last_diag_str = P.trim_text("heal: " .. tostring(why), 95) end
    end
    return ok == true
end

function P.apply_combat_feel(cached_pk, trigger_jolt_fn, target_key, tx, ty, tz, sx, sy, sz, kb, groggy, hitstop_ms, jolt, buff_row, buff_dur_ms, buff_self, pk)
    if hitstop_ms and hitstop_ms > 0 and game.combat and game.combat.hitstop then
        pcall(game.combat.hitstop, math.floor(clamp(hitstop_ms, 10, 500)), 0.08)
    end
    if jolt and math.abs(jolt) > 0.05 and trigger_jolt_fn then trigger_jolt_fn(jolt) end
    local safe_pk = (pk and pk > 0) and pk or cached_pk
    local is_enemy = (target_key and target_key > 0 and safe_pk and safe_pk > 0 and target_key ~= safe_pk)
    if is_enemy then
        if groggy and groggy > 0 and game.actors and game.actors.add_groggy then
            pcall(game.actors.add_groggy, target_key, math.floor(groggy))
        end
        if kb and math.abs(kb) > 0.05 and game.actors and game.actors.apply_impulse and tx and sx then
            local dx, dy, dz = tx - sx, (ty - sy) + 0.35, tz - sz
            local len = math.sqrt(dx * dx + dy * dy + dz * dz)
            if len > 0.05 then
                pcall(game.actors.apply_impulse, target_key, dx / len, math.max(0.15, dy / len), dz / len, kb)
            end
        end
    end
    if buff_row and buff_row > 0 and game.buffs and game.buffs.apply then
        local dst = buff_self and safe_pk or (is_enemy and target_key or 0)
        if dst and dst > 0 then
            pcall(game.buffs.apply, buff_row, math.floor(clamp(buff_dur_ms or 5000, 100, 120000)), dst)
        end
    end
end

function P.aoe_splash(ctx, cached_pk, deal_damage_fn, trigger_jolt_fn, actors, pfac, pk, cx, cy, cz, radius, dmg, falloff, kb, groggy, buff_row, buff_dur_ms, exclude_key)
    if not actors or not pk or pk == 0 or (radius or 0) <= 0.1 then return 0 end
    local r2 = radius * radius
    local hits = 0
    for i = 1, #actors do
        local a = actors[i]
        if P.is_hostile(a, pfac, pk) and a.x and a.key ~= exclude_key then
            local dx, dy, dz = a.x - cx, (a.y + 0.8) - cy, a.z - cz
            local d2 = dx * dx + dy * dy + dz * dz
            if d2 <= r2 then
                local frac = falloff and clamp(1.0 - 0.55 * (math.sqrt(d2) / radius), 0.35, 1.0) or 1.0
                if (dmg or 0) > 0 and ctx.cfg.deal_damage then
                    if deal_damage_fn(a.key, dmg * frac) then hits = hits + 1 end
                else
                    hits = hits + 1
                end
                P.apply_combat_feel(cached_pk, trigger_jolt_fn, a.key, a.x, a.y + 0.8, a.z, cx, cy, cz, kb, groggy, 0, 0, buff_row, buff_dur_ms, false, pk)
            end
        end
    end
    return hits
end

return P
