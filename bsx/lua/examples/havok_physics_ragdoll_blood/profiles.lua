-- Profile persistence, validation, seeding, and import/export for havok_physics_ragdoll_blood.
-- Stores profile JSON files inside this script's sandboxed data/ folder:
--   data/profiles/<id>.json
--   data/profiles_index.json
--   data/exports/<slug>.json
--   data/imports/  (user drop-in folder for .json imports)

local M = {}

local tr = nil

function M.set_translator(t)
    tr = t
end

local function loc(key, vars, fallback)
    if tr then
        return tr(key, vars, fallback)
    end
    return fallback
end

local function utf8_trim_bytes(s, max_bytes)
    if #s <= max_bytes then return s end
    local i = max_bytes
    while i > 0 do
        local b = string.byte(s, i)
        if b < 0x80 then
            break
        elseif b >= 0xC0 then
            local seq_len = (b >= 0xF0 and 4) or (b >= 0xE0 and 3) or 2
            if i + seq_len - 1 <= max_bytes then
                i = i + seq_len - 1
            else
                i = i - 1
            end
            break
        end
        i = i - 1
    end
    if i < 0 then i = 0 end
    return string.sub(s, 1, i)
end

M.SCHEMA = "havok_physics_ragdoll_blood.profile.v1"
M.BUILTIN_REVISION = 6
local LEGACY_SCHEMA = "blood_physics_lab.profile.v1"

local function is_supported_schema(s)
    return s == M.SCHEMA or s == LEGACY_SCHEMA
end

local INDEX_PATH = "profiles_index.json"
local PROFILES_DIR = "profiles"
local EXPORTS_DIR = "exports"
local IMPORTS_DIR = "imports"
local IMPORTS_README_PATH = "imports/README.txt"

local IMPORTS_README_TEXT = table.concat({
    "Havok Physics, Ragdoll & Blood Control: Profile Imports Folder",
    "",
    "Drop shared .json profile files here, then open the Profiles tab",
    "in the BSX Overlay and click 'Import Folder'.",
    "",
    "Filename rules (required by BSX Lua sandbox):",
    "- Use ASCII letters, digits, underscore, hyphen, dot, or space only.",
    "- Avoid reserved Windows names (CON, PRN, AUX, NUL, COM0-9, LPT0-9).",
    "- Keep filenames ending in .json (for example: realistic_combat.json).",
    "",
    "Or copy a profile JSON to the Windows clipboard and click 'Import Clipboard'.",
    "",
}, "\n")

local VALID_FLINCH_PRESETS = {
    [2] = true,
    [3] = true,
    [7] = true,
    [8] = true,
    [9] = true,
    [10] = true,
}

-- Complete whitelist schema for every persisted setting across Tabs 1-4.
-- kind: "bool" | "int" | "float" | "opt_float" | "flinch_enum"
local FIELD_SCHEMA = {
    -- Tab 1: Body, Ground & Weapon Blood + Runtime Blood Visuals (37)
    decal_lifetime = { kind = "float", min = 0.1, max = 20.0 },
    decal_fade = { kind = "float", min = 0.1, max = 5.0 },
    max_body_decals = { kind = "int", min = 6, max = 32 },
    multi_hit_blood_count = { kind = "int", min = 1, max = 5 },
    wetness_duration = { kind = "float", min = 0.1, max = 20.0 },
    player_attacker_spatter = { kind = "bool" },
    player_spatter_intensity = { kind = "float", min = 0.2, max = 3.0 },
    player_blood_duration_sec = { kind = "float", min = 15.0, max = 300.0 },
    unlimited_blood_pools = { kind = "bool" },
    spawn_hit_blood_pools = { kind = "bool" },
    spawned_blood_scale = { kind = "float", min = 0.15, max = 2.5 },
    corpse_bleed_pools = { kind = "bool" },
    arterial_spray_bursts = { kind = "bool" },
    bloody_footprints = { kind = "bool" },
    max_spawned_blood_pools = { kind = "int", min = 32, max = 256 },
    weapon_blood_lifetime_scale = { kind = "float", min = 0.5, max = 10.0 },
    weapon_blood_opacity_scale = { kind = "float", min = 0.5, max = 3.0 },
    pool_scale = { kind = "float", min = 0.25, max = 4.0 },
    pool_lifetime = { kind = "float", min = 0.1, max = 30.0 },
    splatter_scale = { kind = "float", min = 0.25, max = 3.0 },
    splatter_lifetime = { kind = "float", min = 0.1, max = 5.0 },
    droplet_count = { kind = "float", min = 0.25, max = 6.0 },
    spray_velocity = { kind = "float", min = 0.1, max = 5.0 },
    blood_gravity = { kind = "float", min = -2.0, max = 4.0 },
    blood_sim_speed = { kind = "float", min = 0.2, max = 4.0 },
    blood_opacity = { kind = "float", min = 0.1, max = 3.0 },
    decal_all_surfaces = { kind = "bool" },
    player_only = { kind = "bool" },
    npc_only = { kind = "bool" },
    crisp_blood_decals = { kind = "bool" },
    body_blood_scale = { kind = "float", min = 0.25, max = 3.0 },
    body_wet_gloss = { kind = "opt_float", min = 0.0, max = 1.0 },
    body_stain_opacity = { kind = "opt_float", min = 0.2, max = 2.5 },
    body_slope_sharpness = { kind = "opt_float", min = 0.0, max = 1.0 },
    blood_tint_r = { kind = "opt_float", min = 0.05, max = 2.0 },
    blood_tint_g = { kind = "opt_float", min = 0.05, max = 2.0 },
    blood_tint_b = { kind = "opt_float", min = 0.05, max = 2.0 },

    -- Tab 2: Destruction & World Havok (26)
    persistent_destruction = { kind = "bool" },
    full_physics_debris = { kind = "bool" },
    one_hit_destroy = { kind = "bool" },
    unlock_disabled_destructibles = { kind = "int", min = 0, max = 2 },
    destruction_damage_scale = { kind = "float", min = 0.1, max = 25.0 },
    destruction_lifetime = { kind = "float", min = 0.25, max = 50.0 },
    debris_fade = { kind = "float", min = 0.25, max = 10.0 },
    destruction_distance = { kind = "float", min = 0.25, max = 10.0 },
    destruction_max_pieces = { kind = "int", min = 100, max = 500000 },
    destruction_fragility = { kind = "int", min = 0, max = 10 },
    easy_shatter = { kind = "bool" },
    chain_reaction_scale = { kind = "float", min = 0.1, max = 10.0 },
    contact_break_scale = { kind = "float", min = 0.05, max = 20.0 },
    debris_no_cull = { kind = "bool" },
    debris_scatter_scale = { kind = "float", min = 0.0, max = 10.0 },
    debris_gravity = { kind = "float", min = -2.0, max = 6.0 },
    debris_lin_damp = { kind = "opt_float", min = 0.0, max = 10.0 },
    debris_ang_damp = { kind = "opt_float", min = 0.0, max = 10.0 },
    debris_mass = { kind = "opt_float", min = 0.5, max = 250.0 },
    debris_density = { kind = "opt_float", min = 0.01, max = 100.0 },
    debris_restitution = { kind = "opt_float", min = 0.0, max = 0.98 },
    debris_friction = { kind = "opt_float", min = 0.0, max = 4.0 },
    debris_max_linear_speed = { kind = "opt_float", min = 1.0, max = 500.0 },
    debris_max_angular_speed = { kind = "opt_float", min = 1.0, max = 500.0 },
    world_gravity = { kind = "float", min = 0.0, max = 3.0 },
    npc_collision = { kind = "bool" },

    -- Tab 3: Ragdoll Physics, Motors & Collisions (27)
    ragdoll_impulse = { kind = "float", min = 0.0, max = 5.0 },
    ragdoll_horizontal = { kind = "float", min = 0.0, max = 5.0 },
    ragdoll_lift = { kind = "float", min = -10.0, max = 15.0 },
    ragdoll_velocity = { kind = "float", min = 0.0, max = 4.0 },
    ragdoll_transition = { kind = "float", min = 0.1, max = 4.0 },
    instant_free_fall = { kind = "bool" },
    motor_stiffness = { kind = "float", min = 0.0, max = 1.0 },
    motor_tau_scale = { kind = "float", min = 0.0, max = 5.0 },
    motor_damping_scale = { kind = "float", min = 0.0, max = 5.0 },
    motor_max_force_scale = { kind = "float", min = 0.0, max = 5.0 },
    hierarchy_gain_scale = { kind = "float", min = 0.0, max = 5.0 },
    impulse_mode = { kind = "int", min = 0, max = 2 },
    directional_falloff = { kind = "opt_float", min = 0.0, max = 1.0 },
    point_falloff = { kind = "opt_float", min = 0.0, max = 1.0 },
    never_freeze = { kind = "bool" },
    unclamp_speed = { kind = "bool" },
    death_launch = { kind = "float", min = 0.0, max = 10.0 },
    ragdoll_gravity = { kind = "float", min = -2.0, max = 4.0 },
    ragdoll_lin_damp = { kind = "opt_float", min = 0.0, max = 10.0 },
    ragdoll_ang_damp = { kind = "opt_float", min = 0.0, max = 10.0 },
    corpse_lifetime = { kind = "float", min = 10.0, max = 600.0 },
    max_dead_bodies = { kind = "int", min = 10, max = 200 },
    corpse_piling = { kind = "bool" },
    debris_hits_ragdolls = { kind = "bool" },
    debris_hits_npcs = { kind = "bool" },
    corpses_hit_npcs = { kind = "bool" },
    bowling_trip_threshold = { kind = "float", min = 0.0, max = 30.0 },

    -- Tab 4: Combat, Deaths & Anim Control (34)
    frame0_death_ragdoll = { kind = "bool" },
    no_kill_animations = { kind = "bool" },
    bypass_fatal_bleedout = { kind = "bool" },
    suppress_kill_slowmo = { kind = "int", min = 0, max = 2 },
    suppress_finisher_camera = { kind = "int", min = 0, max = 2 },
    reduce_hit_reactions = { kind = "int", min = 0, max = 3 },
    hit_reaction_duration_scale = { kind = "float", min = 0.0, max = 1.0 },
    hit_pushback_scale = { kind = "float", min = 0.0, max = 2.0 },
    disable_finisher_grabs = { kind = "int", min = 0, max = 2 },
    finisher_hp_threshold = { kind = "float", min = 0.0, max = 0.5 },
    player_hitstop_scale = { kind = "float", min = 0.0, max = 2.0 },
    npc_hitstop_scale = { kind = "float", min = 0.0, max = 2.0 },
    player_attack_anim_speed = { kind = "float", min = 0.5, max = 3.0 },
    player_recovery_speed = { kind = "float", min = 1.0, max = 3.0 },
    npc_hit_reaction_speed = { kind = "float", min = 1.0, max = 4.0 },
    attack_cancel_window_scale = { kind = "float", min = 0.0, max = 1.0 },
    suppress_combat_camera_lock = { kind = "bool" },
    suppress_forced_attack_rotation = { kind = "bool" },
    hit_flinch_enabled = { kind = "bool" },
    hit_flinch_preset = { kind = "flinch_enum" },
    hit_flinch_duration = { kind = "float", min = 0.05, max = 1.5 },
    hit_flinch_stiffness = { kind = "float", min = 0.0, max = 1.0 },
    hit_flinch_impulse = { kind = "float", min = 0.0, max = 15.0 },
    hit_flinch_cooldown = { kind = "float", min = 0.05, max = 5.0 },
    heavy_hit_trips = { kind = "bool" },
    heavy_hit_min_damage = { kind = "float", min = 10.0, max = 1000.0 },
    heavy_hit_chance = { kind = "float", min = 0.0, max = 1.0 },
    heavy_hit_cooldown = { kind = "float", min = 0.2, max = 15.0 },
    heavy_hit_impulse = { kind = "float", min = 0.0, max = 20.0 },
    sprint_bump_trips = { kind = "bool" },
    sprint_bump_target = { kind = "int", min = 0, max = 1 },
    sprint_bump_min_speed = { kind = "float", min = 1.0, max = 15.0 },
    sprint_bump_cooldown = { kind = "float", min = 0.2, max = 15.0 },
    sprint_bump_impulse = { kind = "float", min = 0.0, max = 20.0 },
}

local RESERVED_WIN_NAMES = {
    con = true, prn = true, aux = true, nul = true,
}

local state = {
    initialized = false,
    vanilla_defaults = {},
    builtin_defs = {},
    order = {},
    by_id = {},
    startup_id = nil,
    active_id = nil,
    seeded = false,
    builtin_rev = M.BUILTIN_REVISION,
    fs_ok = true,
    last_error = nil,
}

local function log_msg(msg)
    if bsx and bsx.log then
        pcall(bsx.log, "havok_physics_ragdoll_blood [profiles]: " .. tostring(msg))
    end
end

local function is_finite(v)
    return type(v) == "number" and v == v and v ~= math.huge and v ~= -math.huge
end

local function clamp(v, lo, hi)
    if v < lo then return lo end
    if v > hi then return hi end
    return v
end

local function sanitize_text(s, max_len)
    if type(s) ~= "string" then return "" end
    local out = string.gsub(s, "[%z\1-\31\127]", " ")
    out = string.gsub(out, "%s+", " ")
    out = string.gsub(out, "^%s+", "")
    out = string.gsub(out, "%s+$", "")
    if #out > max_len then
        out = utf8_trim_bytes(out, max_len)
        out = string.gsub(out, "%s+$", "")
    end
    return out
end

local function is_reserved_name(slug)
    local lower = string.lower(slug)
    if RESERVED_WIN_NAMES[lower] then return true end
    if #lower == 4 then
        local pfx = string.sub(lower, 1, 3)
        local d = string.byte(lower, 4)
        if (pfx == "com" or pfx == "lpt") and d and d >= 48 and d <= 57 then
            return true
        end
    end
    return false
end

function M.make_slug(raw)
    local s = type(raw) == "string" and string.lower(raw) or ""
    s = string.gsub(s, "[^a-z0-9_%-]+", "_")
    s = string.gsub(s, "_+", "_")
    s = string.gsub(s, "^[_%-]+", "")
    s = string.gsub(s, "[_%-]+$", "")
    if #s > 40 then
        s = string.sub(s, 1, 40)
        s = string.gsub(s, "[_%-]+$", "")
    end
    if s == "" then
        s = "profile"
    end
    if is_reserved_name(s) then
        s = "p_" .. s
    end
    return s
end

local function unique_id(base_slug)
    local base = M.make_slug(base_slug)
    if not state.by_id[base] then
        return base
    end
    local stem = #base > 34 and string.sub(base, 1, 34) or base
    stem = string.gsub(stem, "[_%-]+$", "")
    if stem == "" then stem = "profile" end
    for n = 2, 9999 do
        local cand = M.make_slug(stem .. "_" .. tostring(n))
        if not state.by_id[cand] then
            return cand
        end
    end
    return M.make_slug(stem .. "_" .. tostring(math.random(10000, 99999)))
end

local function unique_display_name(raw_name, ignore_id)
    local base = sanitize_text(raw_name, 48)
    if base == "" then base = loc("pe.imp_def", nil, "Imported Profile") end
    local function taken(cand)
        local low = string.lower(cand)
        for id, p in pairs(state.by_id) do
            if id ~= ignore_id and string.lower(p.name) == low then
                return true
            end
        end
        return false
    end
    if not taken(base) then
        return base
    end
    local stem = #base > 40 and utf8_trim_bytes(base, 40) or base
    stem = string.gsub(stem, "%s+$", "")
    for n = 2, 999 do
        local cand = string.format("%s (%d)", stem, n)
        if not taken(cand) then
            return cand
        end
    end
    return sanitize_text(loc("pe.copy_p", { name = stem }, stem .. " (Copy)"), 48)
end

local function validate_field(spec, v, fallback)
    if spec.kind == "bool" then
        if type(v) == "boolean" then return v end
        return fallback
    elseif spec.kind == "int" then
        if is_finite(v) then
            return math.floor(clamp(v, spec.min, spec.max) + 0.5)
        end
        return fallback
    elseif spec.kind == "float" then
        if is_finite(v) then
            return clamp(v, spec.min, spec.max)
        end
        return fallback
    elseif spec.kind == "opt_float" then
        if is_finite(v) then
            if v < spec.min then return -1.0 end
            return clamp(v, spec.min, spec.max)
        end
        return fallback
    elseif spec.kind == "flinch_enum" then
        if is_finite(v) then
            local iv = math.floor(v + 0.5)
            if VALID_FLINCH_PRESETS[iv] then return iv end
        end
        return fallback
    end
    return fallback
end

-- BSX creates one material per world. A legacy profile can override just
-- one property. Show the other property's actual Havok constructor value.
function M.normalize_material(t)
    if t.debris_restitution >= 0 and t.debris_friction < 0 then
        t.debris_friction = 0.5
    elseif t.debris_friction >= 0 and t.debris_restitution < 0 then
        t.debris_restitution = 0
    end
end

function M.validate_settings(raw, base_defaults)
    local base = base_defaults or state.vanilla_defaults
    local src = type(raw) == "table" and raw or {}
    local out = {}
    local matched = 0
    for k, spec in pairs(FIELD_SCHEMA) do
        local fb = base[k]
        local raw_v = src[k]
        if raw_v ~= nil then
            matched = matched + 1
        end
        out[k] = validate_field(spec, raw_v, fb)
    end
    if out.player_only and out.npc_only then
        out.npc_only = false
    end
    if out.debris_restitution and out.debris_friction then M.normalize_material(out) end
    return out, matched
end

local function clone_settings(src)
    local out = {}
    for k in pairs(FIELD_SCHEMA) do
        out[k] = src[k]
    end
    return out
end

-- Safe bsx.fs wrappers (pcall-guarded against sandbox or disk errors).
local function fs_available()
    return bsx ~= nil and bsx.fs ~= nil and bsx.json ~= nil
end

local function fs_mkdir(path)
    if not fs_available() or not bsx.fs.mkdir then return false, "fs unavailable" end
    local ok, res = pcall(bsx.fs.mkdir, path)
    if not ok then return false, tostring(res) end
    return true, nil
end

local function fs_exists(path)
    if not fs_available() or not bsx.fs.exists then return false end
    local ok, res = pcall(bsx.fs.exists, path)
    return ok and res == true
end

local function fs_read(path)
    if not fs_available() or not bsx.fs.read then return nil, "fs unavailable" end
    local ok, res = pcall(bsx.fs.read, path)
    if not ok then return nil, tostring(res) end
    return res, nil
end

local function fs_write(path, text)
    if not fs_available() or not bsx.fs.write then return false, "fs unavailable" end
    local ok, res = pcall(bsx.fs.write, path, text)
    if not ok then return false, tostring(res) end
    return true, nil
end

local function fs_delete(path)
    if not fs_available() or not bsx.fs.delete then return false, "fs unavailable" end
    local ok, res = pcall(bsx.fs.delete, path)
    if not ok then return false, tostring(res) end
    return res == true, nil
end

local function fs_list(path)
    if not fs_available() or not bsx.fs.list then return nil, "fs unavailable" end
    local ok, res = pcall(bsx.fs.list, path)
    if not ok then return nil, tostring(res) end
    if type(res) ~= "table" then return {}, nil end
    return res, nil
end

local function profile_path(id)
    return PROFILES_DIR .. "/" .. id .. ".json"
end

local function serialize_profile(p)
    local payload = {
        schema = M.SCHEMA,
        id = p.id,
        name = p.name,
        notes = p.notes or "",
        settings = p.settings,
    }
    if p.builtin_id then
        payload.builtin_id = p.builtin_id
    end
    if p.user_modified then
        payload.user_modified = true
    end
    local ok, text_or_err, enc_err = pcall(bsx.json.encode, payload, { pretty = true })
    if not ok then
        return nil, tostring(text_or_err)
    end
    if not text_or_err then
        return nil, tostring(enc_err or "json encode failed")
    end
    return text_or_err, nil
end

local function write_profile_disk(p)
    if not fs_available() then return true, nil end
    local text, err = serialize_profile(p)
    if not text then return false, err end
    fs_mkdir(PROFILES_DIR)
    local ok, werr = fs_write(profile_path(p.id), text)
    if not ok then
        state.last_error = werr
        log_msg("write failed for " .. p.id .. ": " .. tostring(werr))
        return false, werr
    end
    return true, nil
end

local function write_index_disk()
    if not fs_available() then return true, nil end
    local idx = {
        version = 1,
        seeded = true,
        builtin_rev = state.builtin_rev,
        order = state.order,
    }
    if state.startup_id and state.by_id[state.startup_id] then
        idx.startup_id = state.startup_id
    end
    local ok_enc, text, enc_err = pcall(bsx.json.encode, idx, { pretty = true })
    if not ok_enc or not text then
        local msg = ok_enc and tostring(enc_err or "encode failed") or tostring(text)
        state.last_error = msg
        return false, msg
    end
    local ok, werr = fs_write(INDEX_PATH, text)
    if not ok then
        state.last_error = werr
        log_msg("index write failed: " .. tostring(werr))
        return false, werr
    end
    return true, nil
end

local function load_profile_file(id)
    local raw, rerr = fs_read(profile_path(id))
    if not raw then return nil, rerr end
    local ok_dec, doc, derr = pcall(bsx.json.decode, raw)
    if not ok_dec or type(doc) ~= "table" then
        return nil, ok_dec and tostring(derr or "invalid json") or tostring(doc)
    end
    local src_settings = type(doc.settings) == "table" and doc.settings or doc
    local settings, matched = M.validate_settings(src_settings, state.vanilla_defaults)
    if not is_supported_schema(doc.schema) and matched == 0 then
        return nil, "no recognized settings"
    end
    local name = sanitize_text(doc.name, 48)
    if name == "" then name = id end
    local notes = sanitize_text(doc.notes, 110)
    local builtin_id = type(doc.builtin_id) == "string" and sanitize_text(doc.builtin_id, 48) or nil
    if builtin_id == "" then builtin_id = nil end
    local user_modified = (doc.user_modified == true)
    return {
        id = id,
        name = name,
        notes = notes,
        builtin_id = builtin_id,
        user_modified = user_modified,
        settings = settings,
    }, nil
end

local function ensure_folders()
    if not fs_available() then
        state.fs_ok = false
        return
    end
    fs_mkdir(PROFILES_DIR)
    fs_mkdir(EXPORTS_DIR)
    fs_mkdir(IMPORTS_DIR)
    if not fs_exists(IMPORTS_README_PATH) then
        fs_write(IMPORTS_README_PATH, IMPORTS_README_TEXT)
    end
end

local function find_builtin_def(builtin_id)
    if type(builtin_id) ~= "string" or builtin_id == "" then return nil end
    for i = 1, #state.builtin_defs do
        local def = state.builtin_defs[i]
        if M.make_slug(def.id or def.name) == builtin_id then
            return def
        end
    end
    return nil
end

-- Edit a copy so a rejected write leaves Revert Active pointing at the
-- last successfully saved settings. Settings are replaced as a whole.
local function profile_copy(id)
    if not state.by_id[id] then return nil end
    local copy = {}
    for k, v in pairs(state.by_id[id]) do copy[k] = v end
    return copy
end

local function apply_builtin_def_to_profile(saved, def)
    local p = profile_copy(saved.id)
    p.name = unique_display_name(def.name, p.id)
    p.notes = sanitize_text(def.notes or "", 110)
    p.settings = M.validate_settings(def.fields, state.vanilla_defaults)
    p.user_modified = false
    local ok, err = write_profile_disk(p)
    if not ok then return false, err end
    state.by_id[p.id] = p
    return true
end

local function insert_profile(p)
    local path = profile_path(p.id)
    local existed = fs_exists(path)
    local ok, err = write_profile_disk(p)
    if not ok then return false, err end
    state.order[#state.order + 1] = p.id
    ok, err = write_index_disk()
    if not ok then
        state.order[#state.order] = nil
        if not existed then fs_delete(path) end
        return false, err
    end
    state.by_id[p.id] = p
    return true
end

local function seed_builtins_into_state(only_missing, restoring)
    local added = 0
    for i = 1, #state.builtin_defs do
        local def = state.builtin_defs[i]
        local id = M.make_slug(def.id or def.name)
        if not only_missing or not state.by_id[id] then
            local settings = M.validate_settings(def.fields, state.vanilla_defaults)
            local p = {
                id = id,
                name = unique_display_name(def.name, id),
                notes = sanitize_text(def.notes or "", 110),
                builtin_id = id,
                user_modified = false,
                settings = settings,
            }
            if restoring then
                local ok, err = insert_profile(p)
                if not ok then return added, err end
            else
                -- On startup, keep built-ins available even without writable storage.
                state.by_id[id] = p
                state.order[#state.order + 1] = id
                write_profile_disk(p)
            end
            added = added + 1
        end
    end
    return added
end

function M.init(vanilla_defaults, builtin_defs, builtin_rev)
    state.vanilla_defaults = M.validate_settings(vanilla_defaults or {}, vanilla_defaults or {})
    state.builtin_defs = type(builtin_defs) == "table" and builtin_defs or {}
    state.builtin_rev = (type(builtin_rev) == "number" and builtin_rev >= 1)
        and math.floor(builtin_rev) or M.BUILTIN_REVISION
    state.order = {}
    state.by_id = {}
    state.startup_id = nil
    state.active_id = nil
    state.seeded = false
    state.last_error = nil

    ensure_folders()

    if fs_available() and fs_exists(INDEX_PATH) then
        local raw, rerr = fs_read(INDEX_PATH)
        local ok_dec, idx = false, nil
        if raw then
            ok_dec, idx = pcall(bsx.json.decode, raw)
        end
        if ok_dec and type(idx) == "table" then
            state.seeded = (idx.seeded ~= false)
            local stored_rev = (type(idx.builtin_rev) == "number") and math.floor(idx.builtin_rev) or 1
            local seen = {}
            if type(idx.order) == "table" then
                for i = 1, #idx.order do
                    local id = idx.order[i]
                    if type(id) == "string" and id ~= "" and not seen[id] then
                        local safe_id = M.make_slug(id)
                        if safe_id == id and fs_exists(profile_path(id)) then
                            local p, perr = load_profile_file(id)
                            if p then
                                seen[id] = true
                                state.by_id[id] = p
                                state.order[#state.order + 1] = id
                            else
                                log_msg("skipped invalid profile " .. id .. ": " .. tostring(perr))
                            end
                        end
                    end
                end
            end
            if type(idx.startup_id) == "string" and state.by_id[idx.startup_id] then
                state.startup_id = idx.startup_id
            end
            if stored_rev < state.builtin_rev then
                local refreshed = 0
                for i = 1, #state.order do
                    local p = state.by_id[state.order[i]]
                    if p and p.builtin_id and not p.user_modified then
                        local def = find_builtin_def(p.builtin_id)
                        if def then
                            if apply_builtin_def_to_profile(p, def) then
                                refreshed = refreshed + 1
                            end
                        end
                    end
                end
                write_index_disk()
                if refreshed > 0 then
                    log_msg(string.format("auto-refreshed %d unmodified built-in profile(s) to rev %d",
                        refreshed, state.builtin_rev))
                end
            end
            state.initialized = true
            return true
        else
            log_msg("corrupt profiles_index.json (" .. tostring(rerr) .. "); rebuilding from existing files")
            local files = fs_list(PROFILES_DIR)
            local found_any = false
            if type(files) == "table" then
                for i = 1, #files do
                    local fn = files[i]
                    if type(fn) == "string" and string.sub(fn, -1) ~= "/" then
                        local stem = string.match(fn, "^(.+)%.[Jj][Ss][Oo][Nn]$")
                        if stem and M.make_slug(stem) == stem and not state.by_id[stem] then
                            local p = load_profile_file(stem)
                            if p then
                                state.by_id[stem] = p
                                state.order[#state.order + 1] = stem
                                found_any = true
                            end
                        end
                    end
                end
            end
            if not found_any then
                seed_builtins_into_state(true)
            end
            state.seeded = true
            write_index_disk()
            state.initialized = true
            return true
        end
    end

    -- First run: seed the built-in default profiles once and persist seeded=true.
    seed_builtins_into_state(false)
    state.seeded = true
    write_index_disk()
    state.initialized = true
    return true
end

function M.list()
    local out = {}
    for i = 1, #state.order do
        local p = state.by_id[state.order[i]]
        if p then out[#out + 1] = p end
    end
    return out
end

function M.count()
    return #state.order
end

function M.get(id)
    if type(id) ~= "string" then return nil end
    return state.by_id[id]
end

function M.get_active_id()
    return state.active_id
end

function M.set_active_id(id)
    if id == nil then
        state.active_id = nil
        return
    end
    if state.by_id[id] then
        state.active_id = id
    end
end

function M.get_startup_id()
    return state.startup_id
end

function M.apply_to_cfg(profile, target_cfg)
    if not profile or type(target_cfg) ~= "table" then return false end
    for k in pairs(FIELD_SCHEMA) do
        local v = profile.settings[k]
        if v ~= nil then
            target_cfg[k] = v
        end
    end
    return true
end

function M.is_modified(live_cfg)
    if not state.active_id then return false end
    local p = state.by_id[state.active_id]
    if not p or type(live_cfg) ~= "table" then return false end
    for k, spec in pairs(FIELD_SCHEMA) do
        local a = live_cfg[k]
        local b = p.settings[k]
        if spec.kind == "bool" then
            if (a == true) ~= (b == true) then return true end
        elseif spec.kind == "int" or spec.kind == "flinch_enum" then
            local ia = is_finite(a) and math.floor(a + 0.5) or nil
            local ib = is_finite(b) and math.floor(b + 0.5) or nil
            if ia ~= ib then return true end
        else
            local fa = is_finite(a) and a or nil
            local fb = is_finite(b) and b or nil
            if fa == nil or fb == nil then
                if fa ~= fb then return true end
            elseif math.abs(fa - fb) > 1e-4 then
                return true
            end
        end
    end
    return false
end

function M.load_profile(id, target_cfg)
    local p = state.by_id[id]
    if not p then return nil, loc("pe.not_found", nil, "profile not found") end
    if target_cfg then
        M.apply_to_cfg(p, target_cfg)
    end
    state.active_id = p.id
    return p, nil
end

function M.create_profile(raw_name, live_cfg, raw_notes)
    local cleaned = sanitize_text(raw_name, 48)
    if cleaned == "" then
        return nil, loc("pe.need_name", nil, "enter a profile name first")
    end
    local name = unique_display_name(cleaned, nil)
    local id = unique_id(name)
    local notes = sanitize_text(raw_notes or "", 110)
    local settings = M.validate_settings(live_cfg, state.vanilla_defaults)
    local p = {
        id = id,
        name = name,
        notes = notes,
        settings = settings,
    }
    local ok, werr = insert_profile(p)
    if not ok then
        return nil, loc("pe.save_err", { err = tostring(werr) }, "save failed: " .. tostring(werr))
    end
    state.active_id = id
    return p, nil
end

function M.save_profile(id, live_cfg, notes_opt)
    local p = profile_copy(id)
    if not p then return nil, loc("pe.not_found", nil, "profile not found") end
    p.settings = M.validate_settings(live_cfg, state.vanilla_defaults)
    if notes_opt ~= nil then
        p.notes = sanitize_text(notes_opt, 110)
    end
    p.user_modified = true
    local ok, werr = write_profile_disk(p)
    if not ok then
        return nil, loc("pe.save_err", { err = tostring(werr) }, "save failed: " .. tostring(werr))
    end
    state.by_id[id] = p
    state.active_id = p.id
    return p, nil
end

function M.rename_profile(id, raw_name, notes_opt)
    local p = profile_copy(id)
    if not p then return nil, loc("pe.not_found", nil, "profile not found") end
    local cleaned = sanitize_text(raw_name, 48)
    if cleaned == "" then
        return nil, loc("pe.need_rename", nil, "enter a new profile name")
    end
    p.name = unique_display_name(cleaned, id)
    if notes_opt ~= nil then
        p.notes = sanitize_text(notes_opt, 110)
    end
    p.user_modified = true
    local ok, werr = write_profile_disk(p)
    if not ok then
        return nil, loc("pe.ren_err", { err = tostring(werr) }, "rename failed: " .. tostring(werr))
    end
    state.by_id[id] = p
    return p, nil
end

function M.duplicate_profile(id)
    local src = state.by_id[id]
    if not src then return nil, loc("pe.not_found", nil, "profile not found") end
    local copy_name = unique_display_name(loc("pe.copy", { name = src.name }, src.name .. " Copy"), nil)
    local new_id = unique_id(src.id .. "_copy")
    local p = {
        id = new_id,
        name = copy_name,
        notes = src.notes or "",
        settings = clone_settings(src.settings),
    }
    local ok, werr = insert_profile(p)
    if not ok then
        return nil, loc("pe.dup_err", { err = tostring(werr) }, "duplicate failed: " .. tostring(werr))
    end
    return p, nil
end

function M.delete_profile(id)
    local p = state.by_id[id]
    if not p then return false, loc("pe.not_found", nil, "profile not found") end
    local old_order, old_startup = state.order, state.startup_id
    local new_order = {}
    for i = 1, #state.order do
        if state.order[i] ~= id then
            new_order[#new_order + 1] = state.order[i]
        end
    end
    state.order = new_order
    if state.startup_id == id then
        state.startup_id = nil
    end
    -- Keep the file intact until the new index has been accepted.
    local ok, err = write_index_disk()
    if not ok then
        state.order, state.startup_id = old_order, old_startup
        return false, err
    end
    if fs_available() then
        local _, delete_err = fs_delete(profile_path(id))
        if delete_err then
            state.order, state.startup_id = old_order, old_startup
            write_index_disk()
            return false, delete_err
        end
    end
    state.by_id[id] = nil
    if state.active_id == id then
        state.active_id = nil
    end
    state.seeded = true
    return true, p.name
end

function M.set_startup(id_or_nil)
    if id_or_nil ~= nil and not state.by_id[id_or_nil] then
        return false, loc("pe.not_found", nil, "profile not found")
    end
    local old = state.startup_id
    state.startup_id = id_or_nil
    local ok, err = write_index_disk()
    if not ok then
        state.startup_id = old
        return false, err
    end
    return true, id_or_nil and state.by_id[id_or_nil].name
end

function M.export_to_json(id)
    local p = state.by_id[id]
    if not p then return nil, loc("pe.not_found", nil, "profile not found") end
    return serialize_profile(p)
end

function M.export_to_file(id)
    local p = state.by_id[id]
    if not p then return nil, nil, loc("pe.not_found", nil, "profile not found") end
    local text, err = serialize_profile(p)
    if not text then return nil, nil, err end
    fs_mkdir(EXPORTS_DIR)
    local slug = M.make_slug(p.name)
    local rel = EXPORTS_DIR .. "/" .. slug .. ".json"
    local ok, werr = fs_write(rel, text)
    if not ok then
        return nil, text, loc("pe.exp_err", { err = tostring(werr) }, "export write failed: " .. tostring(werr))
    end
    return "data/" .. rel, text, nil
end

function M.import_from_json(raw_json, fallback_name)
    if type(raw_json) ~= "string" or sanitize_text(raw_json, 8) == "" then
        return nil, loc("pe.imp_empty", nil, "empty JSON input")
    end
    if not bsx or not bsx.json or not bsx.json.decode then
        return nil, loc("pe.no_json", nil, "bsx.json unavailable")
    end
    local ok_dec, doc, derr = pcall(bsx.json.decode, raw_json)
    if not ok_dec or type(doc) ~= "table" then
        local derr_s = tostring(ok_dec and derr or doc)
        return nil, loc("pe.bad_json", { err = derr_s }, "invalid JSON: " .. derr_s)
    end
    local src_settings = type(doc.settings) == "table" and doc.settings or doc
    local settings, matched = M.validate_settings(src_settings, state.vanilla_defaults)
    if not is_supported_schema(doc.schema) and matched == 0 then
        return nil, loc("pe.no_cfg", nil, "JSON has no Havok Physics, Ragdoll & Blood Control settings")
    end
    local raw_name = (type(doc.name) == "string" and sanitize_text(doc.name, 48) ~= "")
        and doc.name
        or (fallback_name or loc("pe.imp_def", nil, "Imported Profile"))
    local name = unique_display_name(raw_name, nil)
    local id = unique_id(name)
    local notes = sanitize_text(doc.notes or "", 110)
    local p = {
        id = id,
        name = name,
        notes = notes,
        settings = settings,
    }
    local ok, werr = insert_profile(p)
    if not ok then
        return nil, loc("pe.imp_werr", { err = tostring(werr) }, "import write failed: " .. tostring(werr))
    end
    return p, nil
end

function M.import_from_folder()
    ensure_folders()
    local files, lerr = fs_list(IMPORTS_DIR)
    if not files then
        return {}, 0, loc("pe.dir_err", { err = tostring(lerr) }, "cannot read data/imports/: " .. tostring(lerr))
    end
    local imported = {}
    local skipped = 0
    local found_json = 0
    for i = 1, #files do
        local fn = files[i]
        if type(fn) == "string" and string.sub(fn, -1) ~= "/" then
            local stem = string.match(fn, "^(.+)%.[Jj][Ss][Oo][Nn]$")
            if stem then
                found_json = found_json + 1
                local raw, rerr = fs_read(IMPORTS_DIR .. "/" .. fn)
                if raw then
                    local nice_name = string.gsub(stem, "[_%-]+", " ")
                    local p, ierr = M.import_from_json(raw, nice_name)
                    if p then
                        imported[#imported + 1] = p
                    else
                        skipped = skipped + 1
                        log_msg("import skipped " .. fn .. ": " .. tostring(ierr))
                    end
                else
                    skipped = skipped + 1
                    log_msg("import read failed " .. fn .. ": " .. tostring(rerr))
                end
            end
        end
    end
    if found_json == 0 then
        return {}, 0, loc("pe.no_files", nil, "no .json files in data/imports/")
    end
    return imported, skipped, nil
end

function M.restore_defaults()
    return seed_builtins_into_state(true, true)
end

function M.refresh_builtins()
    local updated = 0
    for i = 1, #state.order do
        local p = state.by_id[state.order[i]]
        if p and p.builtin_id then
            local def = find_builtin_def(p.builtin_id)
            if def then
                local ok, err = apply_builtin_def_to_profile(p, def)
                if not ok then return updated, err end
                updated = updated + 1
            end
        end
    end
    if updated > 0 then
        state.seeded = true
        local ok, err = write_index_disk()
        if not ok then return updated, err end
    end
    return updated
end

return M
