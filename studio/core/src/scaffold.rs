//! New projects that already follow AGENTS.md's rules: a C++ ASI mod, a BSX plugin (C) or a BSX Lua script.

use std::path::{Path, PathBuf};

use serde::{Deserialize, Serialize};

use crate::enroll::slug;
use crate::i18n::tr;
use crate::{Error, Result};

#[derive(Debug, Clone, Copy, PartialEq, Eq, Serialize, Deserialize)]
#[serde(rename_all = "lowercase")]
pub enum Flavor {
    Cpp,
    Bsx,
    Lua,
}

impl std::str::FromStr for Flavor {
    type Err = Error;
    fn from_str(s: &str) -> Result<Self> {
        match s.to_lowercase().as_str() {
            "cpp" | "c++" | "asi" => Ok(Flavor::Cpp),
            "bsx" | "c" | "plugin" => Ok(Flavor::Bsx),
            "lua" | "script" => Ok(Flavor::Lua),
            _ => Err(Error::new(format!("unknown project type {s:?}: use cpp, bsx or lua"))),
        }
    }
}

/// (path in the project, template text)
fn files(flavor: Flavor, template: Option<&str>) -> Result<&'static [(&'static str, &'static str)]> {
    let tpl = template.map(str::trim).unwrap_or("");
    match flavor {
        Flavor::Cpp => {
            if !tpl.is_empty() && !tpl.eq_ignore_ascii_case("basic") {
                return Err(Error::new(format!("unknown template {tpl:?} for cpp (use basic)")));
            }
            Ok(&[
                ("CMakeLists.txt", include_str!("../templates/cpp/CMakeLists.txt")),
                ("src/main.cpp", include_str!("../templates/cpp/src/main.cpp")),
                ("README.md", include_str!("../templates/cpp/README.md")),
                ("AGENTS.md", include_str!("../templates/cpp/AGENTS.md")),
                (".gitignore", include_str!("../templates/cpp/gitignore")),
            ])
        }
        Flavor::Bsx => match tpl.to_lowercase().as_str() {
            "" | "basic" => Ok(&[
                ("CMakeLists.txt", include_str!("../templates/bsx/CMakeLists.txt")),
                ("src/plugin.c", include_str!("../templates/bsx/src/plugin.c")),
                ("README.md", include_str!("../templates/bsx/README.md")),
                ("AGENTS.md", include_str!("../templates/bsx/AGENTS.md")),
                (".gitignore", include_str!("../templates/bsx/gitignore")),
            ]),
            "hud" => Ok(&[
                ("CMakeLists.txt", include_str!("../templates/bsx_hud/CMakeLists.txt")),
                ("src/plugin.cpp", include_str!("../templates/bsx_hud/src/plugin.cpp")),
                ("README.md", include_str!("../templates/bsx_hud/README.md")),
                ("AGENTS.md", include_str!("../templates/bsx_hud/AGENTS.md")),
                (".gitignore", include_str!("../templates/bsx_hud/gitignore")),
            ]),
            other => Err(Error::new(format!(
                "unknown BSX plugin template {other:?}: use basic or hud"
            ))),
        },
        Flavor::Lua => match tpl.to_lowercase().as_str() {
            "" | "basic" | "hello" => Ok(&[
                ("script.json", include_str!("../templates/lua/script.json")),
                ("main.lua", include_str!("../templates/lua/main.lua")),
                ("settings.ini", include_str!("../templates/lua/settings.ini")),
                ("README.md", include_str!("../templates/lua/README.md")),
            ]),
            "panel" => Ok(&[
                ("script.json", include_str!("../templates/lua_panel/script.json")),
                ("main.lua", include_str!("../templates/lua_panel/main.lua")),
                ("settings.ini", include_str!("../templates/lua_panel/settings.ini")),
                ("README.md", include_str!("../templates/lua_panel/README.md")),
            ]),
            "gameplay" => Ok(&[
                ("script.json", include_str!("../templates/lua_gameplay/script.json")),
                ("main.lua", include_str!("../templates/lua_gameplay/main.lua")),
                ("settings.ini", include_str!("../templates/lua_gameplay/settings.ini")),
                ("README.md", include_str!("../templates/lua_gameplay/README.md")),
            ]),
            "tweak_pack" | "tweak-pack" | "data_only" => Ok(&[
                ("script.json", include_str!("../templates/lua_tweak_pack/script.json")),
                ("tweaks.json", include_str!("../templates/lua_tweak_pack/tweaks.json")),
                ("README.md", include_str!("../templates/lua_tweak_pack/README.md")),
            ]),
            "visual_flow" | "visual-flow" | "flow" => Ok(&[
                ("script.json", include_str!("../templates/lua_visual_flow/script.json")),
                ("flow.json", include_str!("../templates/lua_visual_flow/flow.json")),
                ("main.lua", include_str!("../templates/lua_visual_flow/main.lua")),
                ("README.md", include_str!("../templates/lua_visual_flow/README.md")),
            ]),
            "custom_ui" | "custom-ui" | "ui" => Ok(&[
                ("script.json", include_str!("../templates/lua_custom_ui/script.json")),
                ("ui.json", include_str!("../templates/lua_custom_ui/ui.json")),
                ("main.lua", include_str!("../templates/lua_custom_ui/main.lua")),
                ("README.md", include_str!("../templates/lua_custom_ui/README.md")),
            ]),
            other => Err(Error::new(format!(
                "unknown Lua template {other:?}: use basic, panel, gameplay, tweak_pack, visual_flow or custom_ui"
            ))),
        },
    }
}

#[derive(Debug, Clone, Deserialize)]
pub struct Options {
    pub flavor: Flavor,
    /// The mod's name as players see it.
    pub name: String,
    #[serde(default)]
    pub author: String,
    /// The parent folder; the project goes into `<parent>/<key>`.
    pub parent: PathBuf,
    /// The unzipped CDAL SDK, written into the build files.
    #[serde(default)]
    pub sdk: Option<PathBuf>,
    /// Optional project template name (for Lua: `"basic"`, `"panel"`, `"gameplay"`, `"tweak_pack"`, `"visual_flow"` or `"custom_ui"`; for BSX: `"basic"` or `"hud"`).
    #[serde(default)]
    pub template: Option<String>,
    /// Optional composable Lua features (`"panel"`, `"hud"`, `"hotkey"`, `"cosave"`,
    /// `"gameplay"`, `"world_target"`, `"camera_fov"`, `"flight"`, `"free_fly"`,
    /// `"game_speed"`, `"stealth_crime"`, `"combat_assist"`, `"infinite_resources"`,
    /// `"photo_camera"`, `"appearance"`, `"quick_ui"`, `"free_craft"`).
    #[serde(default)]
    pub features: Option<Vec<String>>,
}

#[derive(Debug, Clone, Serialize)]
pub struct Created {
    pub folder: String,
    pub files: Vec<String>,
    pub next_steps: Vec<String>,
}

fn target_name(name: &str) -> String {
    let t: String = name
        .chars()
        .filter(|c| c.is_ascii_alphanumeric() || *c == '_' || *c == '-')
        .collect();
    if t.is_empty() {
        "MyMod".into()
    } else if is_reserved_name(&t) {
        format!("{t}Mod")
    } else {
        t
    }
}

/// The project's folder and key: a-z, 0-9 and - (_ for a Lua script). A name with none of those letters gets a
/// stand-in, and Windows keeps names such as CON and NUL for itself, so those get "-mod" added.
fn project_key(flavor: Flavor, name: &str) -> String {
    let key = match slug(name) {
        k if k.is_empty() => "my-mod".into(),
        k if is_reserved_name(&k) => format!("{k}-mod"),
        k => k,
    };
    match flavor {
        Flavor::Lua => key.replace('-', "_"),
        _ => key,
    }
}

/// A file name Windows refuses, with any extension: CON, PRN, AUX, NUL, COM0-9 and LPT0-9.
pub(crate) fn is_reserved_name(name: &str) -> bool {
    let n = name.to_ascii_lowercase();
    matches!(n.as_str(), "con" | "prn" | "aux" | "nul")
        || (n.len() == 4 && (n.starts_with("com") || n.starts_with("lpt")) && n.as_bytes()[3].is_ascii_digit())
}

/// Text a string literal in C, JSON and CMake can hold: no quotes, backslashes or control characters.
fn literal_safe(s: &str) -> String {
    s.chars()
        .filter(|c| !matches!(c, '"' | '\\' | '\n' | '\r' | '\t' | '`' | '$' | '{' | '}'))
        .collect::<String>()
        .trim()
        .to_string()
}

pub fn fill(t: &str, name: &str, author: &str, key: &str, target: &str, sdk: &str) -> String {
    t.replace("{{NAME}}", name)
        .replace("{{AUTHOR}}", author)
        .replace("{{KEY}}", key)
        .replace("{{TARGET}}", target)
        .replace("{{SDK}}", sdk)
}

pub const LUA_HELPER_KIT: &str = r#"-- lib/kit.lua: Lightweight helper kit bundled by CDAL Studio.
-- Safe to require() from any Lua API 4-8 script. No external dependencies.
local M = {}

function M.clamp(v, lo, hi)
  if type(v) ~= "number" or v ~= v then return lo end
  if v < lo then return lo end
  if v > hi then return hi end
  return v
end

-- Typed settings loader + debounced saver (auto-flushes every 350 ms and via kit.cleanup()).
-- schema: { key = { section = "Main", key = "Speed", kind = "float", default = 1.0, min = 0.1, max = 5.0 }, ... }
function M.settings(schema)
  local store = { _dirty = false, _schema = schema or {}, values = {} }
  for k, spec in pairs(store._schema) do
    local sec = spec.section or "Main"
    local ikey = spec.key or k
    local kind = spec.kind or (type(spec.default) == "boolean" and "bool" or (type(spec.default) == "number" and "float" or "string"))
    local val
    if kind == "bool" then
      val = config.bool(sec, ikey, spec.default == true)
    elseif kind == "int" then
      val = math.floor(M.clamp(config.int(sec, ikey, math.floor(spec.default or 0)), spec.min or -1e9, spec.max or 1e9) + 0.5)
    elseif kind == "float" then
      val = M.clamp(config.float(sec, ikey, spec.default or 0.0), spec.min or -1e9, spec.max or 1e9)
    else
      val = config.string(sec, ikey, tostring(spec.default or ""))
    end
    store.values[k] = val
  end

  function store:flush(force)
    if not force and not self._dirty then return end
    self._dirty = false
    for k, spec in pairs(self._schema) do
      pcall(config.set, spec.section or "Main", spec.key or k, self.values[k])
    end
    pcall(config.save)
  end

  function store:save(immediate)
    if immediate then self:flush(true) else self._dirty = true end
  end

  if bsx and bsx.every then
    bsx.every(350, function() store:flush(false) end)
  end
  M.track(function() store:flush(false) end)
  return store
end

function M.bind_checkbox(panel, label, store, key, on_change)
  return panel:checkbox(label, store.values[key] == true, function(v)
    local b = (v == true)
    store.values[key] = b
    store:save(false)
    if on_change then on_change(b) end
  end)
end

function M.bind_slider(panel, label, min_v, max_v, store, key, on_change)
  return panel:slider(label, min_v, max_v, tonumber(store.values[key]) or min_v, function(v)
    local n = M.clamp(tonumber(v) or min_v, min_v, max_v)
    store.values[key] = n
    store:save(false)
    if on_change then on_change(n) end
  end)
end

local _cleanups = {}
function M.track(fn)
  if type(fn) == "function" then _cleanups[#_cleanups + 1] = fn end
end

function M.cleanup()
  for i = #_cleanups, 1, -1 do
    pcall(_cleanups[i])
  end
end

function M.hidden_in_menus(opts)
  opts = opts or {}
  local ps = game and game.player_state and game.player_state() or nil
  local ui = nil
  if game and game.ui and game.ui.state then
    local ok, res = pcall(game.ui.state)
    if ok and type(res) == "table" then ui = res end
  end
  if opts.world_only ~= false and ps and ps.world_ready == false then return true end
  if opts.map ~= false and (((ui and ui.world_map_open) or (ps and ps.world_map_open)) == true) then return true end
  if opts.menus ~= false and (((ui and (ui.menu_open or ui.main_menu_open)) or (ps and (ps.menu_open or ps.main_menu_open))) == true) then return true end
  if opts.cutscene ~= false and (ps and (ps.in_movie or ps.in_cutscene)) == true then return true end
  return false
end

function M.hud_draw(opts, draw_fn)
  opts = opts or {}
  return bsx.on("frame", function()
    if bsx.draw and bsx.draw.clear then bsx.draw.clear() end
    if M.hidden_in_menus(opts) then return end
    local sys = bsx.system and bsx.system.info and bsx.system.info() or nil
    local vw = (sys and sys.viewport_w and sys.viewport_w > 0) and sys.viewport_w or 1920
    local vh = (sys and sys.viewport_h and sys.viewport_h > 0) and sys.viewport_h or 1080
    draw_fn(vw, vh)
  end)
end

local PROP_WORDS = {
  chest = true, treasure = true, crate = true, barrel = true, shrine = true, altar = true,
  campfire = true, bonfire = true, waypoint = true, gimmick = true, interact = true,
  gather = true, harvest = true, herb = true, anvil = true, forge = true, lever = true, switch = true,
}
local WILD_WORDS = {
  turtle = true, crab = true, rabbit = true, hare = true, seagull = true, bird = true, gull = true,
  crow = true, deer = true, fish = true, frog = true, chicken = true, sheep = true, cow = true, horse = true,
}
local function has_word(lo, set)
  for w in lo:gmatch("%a+") do
    if set[w] then return true end
  end
  return false
end

-- Returns sorted combat enemy candidates with hp_cur/hp_max/aggro/dist and caches faction lookups.
local _fac_cache = {}
function M.enemies(opts)
  opts = opts or {}
  local max_dist = tonumber(opts.max_dist) or 45.0
  local max_count = math.max(1, math.floor(tonumber(opts.max_count) or 12))
  local exclude = {}
  for _, s in ipairs(opts.exclude or {}) do
    local t = tostring(s or ""):lower():gsub("^%s+", ""):gsub("%s+$", "")
    if #t > 0 then exclude[#exclude + 1] = t end
  end

  local actors = game and game.actors and game.actors(256) or nil
  if not actors then return {} end
  local ps = game.player_state and game.player_state() or nil
  local pfac = ps and ps.faction or nil
  local pk = 0
  for i = 1, #actors do
    if actors[i].controlled then
      pk = actors[i].key or 0
      pfac = pfac or actors[i].faction
      break
    end
  end

  local out = {}
  local aggro_budget = 0
  for i = 1, #actors do
    local a = actors[i]
    if a and not a.controlled and not a.dead and a.key and a.key ~= 0 and (a.distance or 999) <= max_dist and a.kind ~= "child" then
      local k = tostring(pfac or -1) .. ":" .. tostring(a.faction or -1)
      local ag = _fac_cache[k]
      if ag == nil and pfac ~= nil and a.faction ~= nil then
        if pfac == a.faction then
          ag = 3
        elseif game.factions and game.factions.agreement then
          local ok_f, res = pcall(game.factions.agreement, pfac, a.faction)
          ag = ok_f and res or false
        else
          ag = false
        end
        _fac_cache[k] = ag
      end
      local same_fac = (pfac ~= nil and a.faction == pfac) or (ag == 3)
      if not same_fac then
        local nm = tostring(a.display_name or a.character_name or ("Actor #" .. tostring(a.key)))
        local lo = (nm .. " " .. tostring(a.character_name or "")):lower()
        local skip = has_word(lo, PROP_WORDS) or has_word(lo, WILD_WORDS)
        if not skip then
          for ei = 1, #exclude do
            if lo:find(exclude[ei], 1, true) then skip = true break end
          end
        end
        if not skip then
          local is_ag = false
          if opts.check_aggro ~= false and pk ~= 0 and aggro_budget < 16 and game.actors.has_aggro then
            local ok_ag, res_ag = pcall(game.actors.has_aggro, a.key, pk)
            is_ag = ok_ag and (res_ag == true)
            aggro_budget = aggro_budget + 1
          end
          local hostile = (type(ag) == "number" and ag <= 1) or is_ag
          if not opts.hostile_only or hostile then
            local hp = game.stats and game.stats.read and game.stats.read(a.actor, 0) or nil
            out[#out + 1] = {
              key = a.key, actor = a.actor, name = nm, dist = a.distance or 999,
              x = a.x, y = a.y, z = a.z, aggro = is_ag, hostile = hostile,
              hp_cur = hp and hp.current or nil, hp_max = hp and hp.max or nil,
            }
          end
        end
      end
    end
  end
  table.sort(out, function(u, v)
    if u.aggro ~= v.aggro then return u.aggro end
    return u.dist < v.dist
  end)
  while #out > max_count do table.remove(out) end
  return out
end

return M
"#;

fn push_unique_use(uses: &mut Vec<&'static str>, cap: &'static str) {
    if !uses.contains(&cap) {
        uses.push(cap);
    }
}

fn lua_from_packs(name: &str, author: &str, key: &str, packs: &[&str]) -> Vec<(String, String)> {
    let has = |p: &str| packs.contains(&p);
    let mut uses: Vec<&'static str> = vec!["ui", "snapshots"];
    let mut needs_changes = false;

    if has("pack_weather") {
        push_unique_use(&mut uses, "world");
        push_unique_use(&mut uses, "server_commands");
        needs_changes = true;
    }
    if has("pack_sandbox") {
        push_unique_use(&mut uses, "player");
        push_unique_use(&mut uses, "server_commands");
        needs_changes = true;
    }
    if has("pack_waypoints") {
        push_unique_use(&mut uses, "player");
        push_unique_use(&mut uses, "positions");
        push_unique_use(&mut uses, "world");
        push_unique_use(&mut uses, "server_commands");
        needs_changes = true;
    }
    if has("pack_autoeat") {
        push_unique_use(&mut uses, "player");
        push_unique_use(&mut uses, "inventory");
        push_unique_use(&mut uses, "definitions");
        push_unique_use(&mut uses, "server_commands");
        needs_changes = true;
    }
    if has("pack_combat") {
        push_unique_use(&mut uses, "player");
        push_unique_use(&mut uses, "combat");
        push_unique_use(&mut uses, "server_commands");
        needs_changes = true;
    }

    let uses_json = uses.iter().map(|u| format!("\"{u}\"")).collect::<Vec<_>>().join(", ");
    let author_line = if author.is_empty() {
        String::new()
    } else {
        format!("\n  \"author\": \"{author}\",")
    };
    let manifest = format!(
        "{{\n  \"name\": \"{name}\",{author_line}\n  \"version\": \"1.0.0\",\n  \"lua_api\": 8,\n  \"native\": false,\n  \"changes\": {changes},\n  \"uses\": [{uses_json}],\n  \"needs_plugins\": [],\n  \"packs\": []\n}}\n",
        changes = if needs_changes { "true" } else { "false" }
    );

    let mut out: Vec<(String, String)> = vec![
        ("script.json".into(), manifest),
        ("lib/kit.lua".into(), LUA_HELPER_KIT.into()),
    ];

    let mut ini = String::from("[Main]\nEnabled=1\n");
    let mut requires = String::new();
    let mut tab_calls = String::new();
    let mut ready_calls = String::new();

    if has("pack_weather") {
        ini.push_str("\n[Weather]\nCloud=0.92\nFog=0.52\nSun=0.36\n");
        requires.push_str("local mod_weather = require(\"modules.weather\")\n");
        tab_calls.push_str("  panel:tab(\"Weather\")\n  mod_weather.ui(panel)\n  panel:end_tab()\n");
        ready_calls.push_str("  if mod_weather.on_world_ready then mod_weather.on_world_ready() end\n");
        out.push(("modules/weather.lua".into(), r#"local M = {}
local WEATHER_PRESETS = {
  Clear = { rain = 0.0, snow = 0.0, precipitation = 0.0, humidity = 0.20, cloudiness = 0.05, fog = 0.0, cloud_density = 0.0, cloud_alpha = 0.0, sun_brightness = 1.0, wetness = 0.0 },
  Overcast = { rain = 0.0, snow = 0.0, precipitation = 0.0, humidity = 0.65, cloudiness = 0.90, fog = 0.25, cloud_density = 0.85, cloud_alpha = 0.95, sun_brightness = 0.55, wetness = 0.0 },
  Storm = { rain = 1.0, snow = 0.0, precipitation = 1.0, humidity = 0.95, cloudiness = 1.0, wind_speed = 24, fog = 0.52, cloud_density = 0.92, cloud_alpha = 1.0, sun_brightness = 0.36, wetness = 1.0 },
  Blizzard = { snow = 1.0, rain = 0.0, precipitation = 1.0, humidity = 0.92, cloudiness = 0.96, wind_speed = 20, fog = 0.60, cloud_density = 0.90, cloud_alpha = 0.96, sun_brightness = 0.42 },
}

function M.ui(panel)
  local st = panel:text("Weather: Native")
  for label, opts in pairs(WEATHER_PRESETS) do
    panel:button(label, function()
      local ok, why = game.world.set_weather(opts)
      panel:set_text(st, ok and ("Applied " .. label) or tostring(why))
    end)
    panel:same_line()
  end
  panel:button("Native", function()
    local ok, why = game.world.reset_weather()
    panel:set_text(st, ok and "Weather: Native" or tostring(why))
  end)
  panel:slider("Hour of Day", 0, 23, 12, function(h)
    game.world.set_time(math.floor(h), 0, 0, true)
  end)
end

return M
"#.into()));
    }

    if has("pack_sandbox") {
        ini.push_str("\n[Sandbox]\nGodMode=0\nInfStamina=1\nFreeFly=0\nFlySpeed=30.0\n");
        requires.push_str("local kit = require(\"lib.kit\")\nlocal mod_sandbox = require(\"modules.sandbox\")\n");
        tab_calls.push_str("  panel:tab(\"Sandbox\")\n  mod_sandbox.ui(panel, kit)\n  panel:end_tab()\n");
        ready_calls.push_str("  mod_sandbox.apply()\n");
        out.push(("modules/sandbox.lua".into(), r#"local M = {}
local cfg = nil

function M.apply()
  if not cfg then return end
  local v = cfg.values
  if game.gameplay and game.gameplay.set_damage_taken then
    game.gameplay.set_damage_taken(v.god and 0.0 or 1.0)
    game.gameplay.set_stamina_cost_scale(v.stam and 0.0 or 1.0)
    game.gameplay.set_no_fall_damage(v.god == true)
  end
  if game.movement and game.movement.set_fly_speed then
    game.movement.set_fly_speed(v.fly_spd)
    game.movement.set_free_fly(v.fly == true)
  end
end

function M.ui(panel, kit)
  cfg = kit.settings({
    god = { section = "Sandbox", key = "GodMode", kind = "bool", default = false },
    stam = { section = "Sandbox", key = "InfStamina", kind = "bool", default = true },
    fly = { section = "Sandbox", key = "FreeFly", kind = "bool", default = false },
    fly_spd = { section = "Sandbox", key = "FlySpeed", kind = "float", default = 30.0, min = 5, max = 150 },
  })
  kit.bind_checkbox(panel, "God Mode", cfg, "god", function(on)
    game.gameplay.set_damage_taken(on and 0.0 or 1.0)
    game.gameplay.set_no_fall_damage(on)
  end)
  kit.bind_checkbox(panel, "Infinite Stamina", cfg, "stam", function(on)
    game.gameplay.set_stamina_cost_scale(on and 0.0 or 1.0)
  end)
  kit.bind_checkbox(panel, "Free Fly", cfg, "fly", function(on)
    game.movement.set_free_fly(on)
  end)
  kit.bind_slider(panel, "Fly Speed", 5, 150, cfg, "fly_spd", function(v)
    game.movement.set_fly_speed(v)
  end)
  kit.track(function()
    if game.gameplay then
      pcall(game.gameplay.set_damage_taken, 1.0)
      pcall(game.gameplay.set_stamina_cost_scale, 1.0)
      pcall(game.gameplay.set_no_fall_damage, false)
    end
    if game.movement then pcall(game.movement.set_free_fly, false) end
  end)
end

return M
"#.into()));
    }

    if has("pack_waypoints") {
        requires.push_str("local mod_waypoints = require(\"modules.waypoints\")\n");
        tab_calls.push_str("  panel:tab(\"Waypoints\")\n  mod_waypoints.ui(panel)\n  panel:end_tab()\n");
        out.push(("modules/waypoints.lua".into(), r#"local M = {}
local FILE = "waypoints.json"
local list, sel, new_name = {}, 1, "Spot"
if bsx.fs.exists(FILE) then
  local ok, parsed = pcall(bsx.json.decode, bsx.fs.read(FILE))
  if ok and type(parsed) == "table" then list = parsed end
end

local function labels()
  local t = {}
  for i, w in ipairs(list) do t[i] = string.format("%s (%.0f, %.0f, %.0f)", w.name, w.x, w.y, w.z) end
  return (#t > 0) and t or { "(no waypoints saved)" }
end

function M.ui(panel)
  local lb
  panel:input_text("Label", new_name, function(v) new_name = (v ~= "" and v or "Spot") end, { live = true })
  panel:same_line()
  panel:button("Save Here", function()
    local pos, err = game.player_position()
    if not pos then bsx.ui.toast(tostring(err), { level = "warn" }) return end
    list[#list + 1] = { name = new_name, x = pos.x, y = pos.y, z = pos.z, yaw = pos.yaw_deg or 0 }
    bsx.fs.write(FILE, bsx.json.encode(list))
    if lb then panel:set_items(lb, labels(), #list) end
    bsx.ui.toast("Saved waypoint: " .. new_name, { level = "ok" })
  end)
  lb = panel:listbox("Saved Waypoints", labels(), { height = 140 }, function(idx) sel = idx end)
  panel:button("Teleport Selected", function()
    local w = list[sel]
    if not w then return end
    local ok, err = game.world.teleport(w.x, w.y, w.z, w.yaw, true)
    bsx.ui.toast(ok and ("Warped to " .. w.name) or tostring(err), { level = ok and "ok" or "warn" })
  end)
  panel:same_line()
  panel:button("TP to Crosshair", function()
    local hit, err = game.world.raycast(400.0)
    if not hit or not hit.hit then bsx.ui.toast(tostring(err or "No hit"), { level = "warn" }) return end
    game.world.teleport(hit.x, hit.y, hit.z, nil, true)
  end)
end

return M
"#.into()));
    }

    if has("pack_autoeat") {
        ini.push_str("\n[AutoEat]\nEnabled=1\nThresholdPct=40\nItemRow=-1\n");
        if !has("pack_sandbox") {
            requires.push_str("local kit = require(\"lib.kit\")\n");
        }
        requires.push_str("local mod_autoeat = require(\"modules.autoeat\")\n");
        tab_calls.push_str("  panel:tab(\"Auto-Eat\")\n  mod_autoeat.ui(panel, kit)\n  panel:end_tab()\n");
        ready_calls.push_str("  mod_autoeat.start()\n");
        out.push(("modules/autoeat.lua".into(), r#"local M = {}
local cfg = nil
local last_use = 0.0

function M.ui(panel, kit)
  cfg = kit.settings({
    enabled = { section = "AutoEat", key = "Enabled", kind = "bool", default = true },
    pct = { section = "AutoEat", key = "ThresholdPct", kind = "float", default = 40.0, min = 10, max = 90 },
    row = { section = "AutoEat", key = "ItemRow", kind = "int", default = -1, min = -1, max = 65535 },
  })
  kit.bind_checkbox(panel, "Auto-Eat Below HP %", cfg, "enabled")
  kit.bind_slider(panel, "HP Threshold (%)", 10, 90, cfg, "pct")
  local st = panel:text("Bag item row (-1 disables auto-eat)")
  panel:input_text("Food Item Row", tostring(cfg.values.row), function(v)
    local n = math.floor(tonumber(v) or -1)
    cfg.values.row = n
    cfg:save(false)
    panel:set_text(st, n >= 0 and ("Configured row #" .. n) or "Disabled (-1)")
  end)
end

local started = false
function M.start()
  if started or not bsx.every then return end
  started = true
  bsx.every(500, function()
    if not cfg or not cfg.values.enabled or cfg.values.row < 0 then return end
    local now = os.clock()
    if (now - last_use) < 3.0 then return end
    local p = game.player and game.player()
    local hp = p and game.stats and game.stats.read(p, 0)
    if hp and hp.max > 0 and (hp.current * 100.0 / hp.max) <= cfg.values.pct then
      local bag = game.inventory and game.inventory.list and game.inventory.list(256)
      if bag and game.request and game.request.use_item then
        for i = 1, #bag do
          local it = bag[i]
          if it and it.row == cfg.values.row and (it.count or 1) > 0 then
            local ok = game.request.use_item(it.bucket, it.index)
            if ok then last_use = now end
            break
          end
        end
      end
    end
  end)
end

return M
"#.into()));
    }

    if has("pack_combat") {
        ini.push_str("\n[Combat]\nAttackSpeed=1.15\nDamageDealt=1.25\nHitstopMs=60\n");
        if !has("pack_sandbox") && !has("pack_autoeat") {
            requires.push_str("local kit = require(\"lib.kit\")\n");
        }
        requires.push_str("local mod_combat = require(\"modules.combat\")\n");
        tab_calls.push_str("  panel:tab(\"Combat\")\n  mod_combat.ui(panel, kit)\n  panel:end_tab()\n");
        ready_calls.push_str("  mod_combat.apply()\n");
        out.push(("modules/combat.lua".into(), r#"local M = {}
local cfg = nil

function M.apply()
  if not cfg then return end
  if game.combat and game.combat.set_attack_speed_scale then game.combat.set_attack_speed_scale(cfg.values.atk) end
  if game.gameplay and game.gameplay.set_damage_dealt then game.gameplay.set_damage_dealt(cfg.values.dmg) end
end

function M.ui(panel, kit)
  cfg = kit.settings({
    atk = { section = "Combat", key = "AttackSpeed", kind = "float", default = 1.15, min = 0.5, max = 2.5 },
    dmg = { section = "Combat", key = "DamageDealt", kind = "float", default = 1.25, min = 0.25, max = 10.0 },
    hitstop = { section = "Combat", key = "HitstopMs", kind = "bool", default = true },
  })
  kit.bind_slider(panel, "Attack Speed", 0.5, 2.5, cfg, "atk", function(v) game.combat.set_attack_speed_scale(v) end)
  kit.bind_slider(panel, "Damage Dealt", 0.25, 10.0, cfg, "dmg", function(v) game.gameplay.set_damage_dealt(v) end)
  kit.bind_checkbox(panel, "Hitstop on Critical Hits", cfg, "hitstop")
  bsx.on("attack_hit", function(e)
    if cfg and cfg.values.hitstop and e and e.amount and e.amount > 5000 then
      pcall(game.combat.hitstop, 60, 0.08)
    end
  end)
  kit.track(function()
    if game.combat then pcall(game.combat.set_attack_speed_scale, 1.0) end
    if game.gameplay then pcall(game.gameplay.set_damage_dealt, 1.0) end
  end)
end

return M
"#.into()));
    }

    if has("pack_hud") {
        if !has("pack_sandbox") && !has("pack_autoeat") && !has("pack_combat") {
            requires.push_str("local kit = require(\"lib.kit\")\n");
        }
        requires.push_str("local mod_hud = require(\"modules.hud\")\n");
        tab_calls.push_str("  panel:tab(\"HUD\")\n  mod_hud.ui(panel, kit)\n  panel:end_tab()\n");
        ready_calls.push_str("  mod_hud.start(kit)\n");
        out.push(("modules/hud.lua".into(), r##"local M = {}
local show_hud = true

function M.ui(panel, _kit)
  panel:checkbox("Show 2D Status HUD", show_hud, function(on) show_hud = (on == true) end)
end

local started = false
function M.start(kit)
  if started then return end
  started = true
  kit.hud_draw({ map = true, menus = true, cutscene = true }, function(vw, _vh)
    if not show_hud then return end
    local sys = bsx.system and bsx.system.info and bsx.system.info() or {}
    local p = game.player and game.player()
    local hp = p and game.stats and game.stats.read(p, 0) or nil
    local enemies = kit.enemies({ max_dist = 35, max_count = 6, hostile_only = true })
    local txt = string.format("FPS %.0f | HP %s | Nearby Enemies %d",
      sys.fps or 0, hp and string.format("%d/%d", hp.current or 0, hp.max or 0) or "--", #enemies)
    bsx.draw.rect(vw * 0.02, 18, 360, 26, "#0B0E16CC", true)
    bsx.draw.text(vw * 0.02 + 10, 23, txt, "#F8FAFCFF", 1.0, "sans", "shadow")
  end)
end

return M
"##.into()));
    }

    let kit_cleanup = if requires.contains("lib.kit") {
        "  kit.cleanup()\n"
    } else {
        ""
    };
    let main_lua = format!(
        "-- {name} ({key}): Modular feature-pack bundle generated by CDAL Studio.\n\n{requires}\nlocal panel = bsx.ui.panel(\"{name}\")\nif panel then\n  panel:begin_tab_bar(\"packs\")\n{tab_calls}  panel:end_tab_bar()\nend\n\nbsx.on(\"world_ready\", function()\n{ready_calls}end)\n\nfunction on_unload()\n{kit_cleanup}end\n"
    );
    let readme = format!(
        "# {name}\n\nModular BSX Lua pack (`{}`) generated by CDAL Studio (`lib/kit.lua` + `modules/*.lua`).\n",
        packs.join(", ")
    );
    out.push(("main.lua".into(), main_lua));
    out.push(("settings.ini".into(), ini));
    out.push(("README.md".into(), readme));
    out
}

/// Composes a custom Lua script bundle from selected Studio feature-picker flags.
fn lua_from_features(name: &str, author: &str, key: &str, raw_features: &[String]) -> Result<Vec<(String, String)>> {
    let mut selected_packs: Vec<&'static str> = Vec::new();
    let mut has_panel = false;
    let mut has_hud = false;
    let mut has_hotkey = false;
    let mut has_cosave = false;
    let mut has_gameplay = false;
    let mut has_target = false;
    let mut has_fov = false;
    let mut has_flight = false;
    let mut has_combat_assist = false;
    let mut has_inf_resources = false;
    let mut has_free_fly = false;
    let mut has_game_speed = false;
    let mut has_stealth_crime = false;
    let mut has_photo_camera = false;
    let mut has_appearance = false;
    let mut has_quick_ui = false;
    let mut has_free_craft = false;
    for raw in raw_features {
        match raw.trim().to_ascii_lowercase().as_str() {
            "pack_weather" => if !selected_packs.contains(&"pack_weather") { selected_packs.push("pack_weather"); },
            "pack_sandbox" => if !selected_packs.contains(&"pack_sandbox") { selected_packs.push("pack_sandbox"); },
            "pack_waypoints" => if !selected_packs.contains(&"pack_waypoints") { selected_packs.push("pack_waypoints"); },
            "pack_hud" => if !selected_packs.contains(&"pack_hud") { selected_packs.push("pack_hud"); },
            "pack_autoeat" => if !selected_packs.contains(&"pack_autoeat") { selected_packs.push("pack_autoeat"); },
            "pack_combat" => if !selected_packs.contains(&"pack_combat") { selected_packs.push("pack_combat"); },
            "panel" => has_panel = true,
            "hud" => has_hud = true,
            "hotkey" => has_hotkey = true,
            "cosave" => has_cosave = true,
            "gameplay" => has_gameplay = true,
            "world_target" => has_target = true,
            "camera_fov" => has_fov = true,
            "flight" => has_flight = true,
            "free_fly" => has_free_fly = true,
            "game_speed" => has_game_speed = true,
            "stealth_crime" => has_stealth_crime = true,
            "combat_assist" => has_combat_assist = true,
            "infinite_resources" => has_inf_resources = true,
            "photo_camera" => has_photo_camera = true,
            "appearance" => has_appearance = true,
            "quick_ui" => has_quick_ui = true,
            "free_craft" => has_free_craft = true,
            "" => {}
            other => {
                return Err(Error::new(format!(
                    "unknown Lua feature {other:?}: use pack_weather, pack_sandbox, pack_waypoints, pack_hud, pack_autoeat, pack_combat, panel, hud, hotkey, cosave, gameplay, world_target, camera_fov, flight, free_fly, game_speed, stealth_crime, combat_assist, infinite_resources, photo_camera, appearance, quick_ui or free_craft"
                )));
            }
        }
    }
    if !selected_packs.is_empty() {
        return Ok(lua_from_packs(name, author, key, &selected_packs));
    }
    let needs_changes = has_gameplay || has_fov || has_flight || has_free_fly || has_game_speed || has_stealth_crime || has_combat_assist || has_inf_resources || has_photo_camera || has_appearance || has_quick_ui || has_free_craft;
    let mut uses: Vec<&str> = Vec::new();
    if has_panel || has_hud {
        uses.push("ui");
    }
    if needs_changes || has_target || has_hud {
        uses.push("snapshots");
    }
    if has_target {
        uses.push("world");
    }
    if needs_changes {
        uses.push("server_commands");
    }
    let uses_json = uses.iter().map(|u| format!("\"{u}\"")).collect::<Vec<_>>().join(", ");
    let author_line = if author.is_empty() {
        String::new()
    } else {
        format!("\n  \"author\": \"{author}\",")
    };
    let manifest = format!(
        "{{\n  \"name\": \"{name}\",{author_line}\n  \"version\": \"1.0.0\",\n  \"lua_api\": 8,\n  \"native\": false,\n  \"changes\": {changes},\n  \"uses\": [{uses_json}],\n  \"needs_plugins\": [],\n  \"packs\": []\n}}\n",
        changes = if needs_changes { "true" } else { "false" }
    );

    let mut lua = format!("-- {name} ({key}): generated by CDAL Studio Feature Picker.\n\nlocal world_ready = false\n");
    if has_gameplay {
        lua.push_str("local dmg_dealt = math.max(0.1, math.min(20.0, config.float(\"Gameplay\", \"DamageDealt\", 1.5)))\n");
        lua.push_str("local god_mode = config.bool(\"Gameplay\", \"GodMode\", false)\n");
    }
    if has_fov {
        lua.push_str("local custom_fov = math.max(50.0, math.min(120.0, config.float(\"Camera\", \"FovDeg\", 85.0)))\n");
        lua.push_str("local fov_enabled = config.bool(\"Camera\", \"Enabled\", false)\n");
    }
    if has_flight {
        lua.push_str("local flight_free = config.bool(\"Flight\", \"Freedom\", true)\n");
    }
    if has_free_fly {
        lua.push_str("local free_fly_on = config.bool(\"Movement\", \"FreeFly\", false)\n");
        lua.push_str("local fly_speed = math.max(5.0, math.min(200.0, config.float(\"Movement\", \"FlySpeed\", 25.0)))\n");
        lua.push_str("local move_speed = math.max(0.1, math.min(10.0, config.float(\"Movement\", \"MoveSpeed\", 1.0)))\n");
    }
    if has_game_speed {
        lua.push_str("local game_speed = math.max(0.05, math.min(5.0, config.float(\"World\", \"GameSpeed\", 1.0)))\n");
    }
    if has_stealth_crime {
        lua.push_str("local stealth_on = config.bool(\"Stealth\", \"Stealth\", false)\n");
        lua.push_str("local no_wanted_on = config.bool(\"Stealth\", \"NoWanted\", false)\n");
    }
    if has_combat_assist {
        lua.push_str("local parry_scale = math.max(0.5, math.min(5.0, config.float(\"Combat\", \"ParryWindow\", 2.0)))\n");
        lua.push_str("local xp_mult = math.max(0.5, math.min(20.0, config.float(\"Combat\", \"SkillXpMult\", 2.0)))\n");
    }
    if has_inf_resources {
        lua.push_str("local inf_stam = config.bool(\"Resources\", \"InfiniteStamina\", true)\n");
        lua.push_str("local ammo_save = config.bool(\"Resources\", \"AmmoSaving\", false)\n");
    }
    if has_photo_camera {
        lua.push_str("local free_cam_on = config.bool(\"PhotoCam\", \"FreeCam\", false)\n");
        lua.push_str("local cam_roll = math.max(-180.0, math.min(180.0, config.float(\"PhotoCam\", \"RollDeg\", 0.0)))\n");
        lua.push_str("local dof_on = config.bool(\"PhotoCam\", \"DofOn\", false)\n");
    }
    if has_free_craft {
        lua.push_str("local craft_cost = math.max(0.0, math.min(1.0, config.float(\"World\", \"CraftCostScale\", 1.0)))\n");
        lua.push_str("local map_zoom_scale = math.max(0.2, math.min(4.0, config.float(\"World\", \"MapZoomScale\", 1.0)))\n");
    }
    if has_cosave {
        lua.push_str("local saves_seen = 0\n");
    }
    if has_panel {
        lua.push_str(&format!("\nlocal panel = bsx.ui.panel(\"{name}\")\nlocal status_id = panel:text(\"Ready\")\n"));
        if has_gameplay {
            lua.push_str("panel:slider(\"Damage Dealt\", 0.5, 10.0, dmg_dealt, function(v)\n  dmg_dealt = v\n  local ok, why = game.gameplay.set_damage_dealt(v)\n  panel:set_text(status_id, ok and string.format(\"Damage %.1fx\", v) or tostring(why))\nend)\n");
            lua.push_str("panel:checkbox(\"God Mode\", god_mode, function(on)\n  god_mode = on\n  local ok, why = game.gameplay.set_damage_taken(on and 0.0 or 1.0)\n  panel:set_text(status_id, ok and (on and \"God Mode: ON\" or \"God Mode: OFF\") or tostring(why))\nend)\n");
        }
        if has_fov {
            lua.push_str("panel:slider(\"Camera FOV\", 50.0, 120.0, custom_fov, function(v)\n  custom_fov = v\n  fov_enabled = true\n  local ok, why = game.camera.set_fov(v)\n  panel:set_text(status_id, ok and string.format(\"FOV %.0f deg\", v) or tostring(why))\nend)\n");
            lua.push_str("panel:button(\"Reset FOV\", function()\n  fov_enabled = false\n  local ok, why = game.camera.set_fov(nil)\n  panel:set_text(status_id, ok and \"FOV: native\" or tostring(why))\nend)\n");
        }
        if has_flight {
            lua.push_str("panel:checkbox(\"Flight Freedom\", flight_free, function(on)\n  flight_free = on\n  local ok, why = game.gameplay.set_flight_freedom(on)\n  panel:set_text(status_id, ok and (on and \"Flight Freedom: ON\" or \"Flight Freedom: OFF\") or tostring(why))\nend)\n");
        }
        if has_free_fly {
            lua.push_str("panel:checkbox(\"Free Fly\", free_fly_on, function(on)\n  free_fly_on = on\n  local ok, why = game.movement.set_free_fly(on)\n  panel:set_text(status_id, ok and (on and \"Free Fly: ON\" or \"Free Fly: OFF\") or tostring(why))\nend)\n");
            lua.push_str("panel:slider(\"Fly Speed\", 5.0, 150.0, fly_speed, function(v)\n  fly_speed = v\n  local ok, why = game.movement.set_fly_speed(v)\n  panel:set_text(status_id, ok and string.format(\"Fly %.0f\", v) or tostring(why))\nend)\n");
            lua.push_str("panel:slider(\"Move Speed\", 0.5, 4.0, move_speed, function(v)\n  move_speed = v\n  local ok, why = game.movement.set_speed(v)\n  panel:set_text(status_id, ok and string.format(\"Move %.1fx\", v) or tostring(why))\nend)\n");
        }
        if has_game_speed {
            lua.push_str("panel:slider(\"Game Speed\", 0.1, 3.0, game_speed, function(v)\n  game_speed = v\n  local ok, why = game.world.set_game_speed(math.abs(v - 1.0) > 0.02 and v or nil)\n  panel:set_text(status_id, ok and string.format(\"Speed %.2fx\", v) or tostring(why))\nend)\n");
        }
        if has_stealth_crime {
            lua.push_str("panel:checkbox(\"Stealth\", stealth_on, function(on)\n  stealth_on = on\n  local ok, why = game.gameplay.set_stealth(on)\n  panel:set_text(status_id, ok and (on and \"Stealth: ON\" or \"Stealth: OFF\") or tostring(why))\nend)\n");
            lua.push_str("panel:checkbox(\"No Bounty\", no_wanted_on, function(on)\n  no_wanted_on = on\n  local ok, why = game.gameplay.set_no_wanted(on)\n  panel:set_text(status_id, ok and (on and \"No Bounty: ON\" or \"No Bounty: OFF\") or tostring(why))\nend)\n");
        }
        if has_combat_assist {
            lua.push_str("panel:slider(\"Parry Window\", 0.5, 5.0, parry_scale, function(v)\n  parry_scale = v\n  local ok, why = game.gameplay.set_parry_window_scale(v)\n  panel:set_text(status_id, ok and string.format(\"Parry %.1fx\", v) or tostring(why))\nend)\n");
            lua.push_str("panel:slider(\"Skill XP\", 0.5, 20.0, xp_mult, function(v)\n  xp_mult = v\n  local ok, why = game.gameplay.set_skill_xp_multiplier(v)\n  panel:set_text(status_id, ok and string.format(\"XP %.1fx\", v) or tostring(why))\nend)\n");
        }
        if has_inf_resources {
            lua.push_str("panel:checkbox(\"Infinite Stamina\", inf_stam, function(on)\n  inf_stam = on\n  local ok, why = game.gameplay.set_stamina_cost_scale(on and 0.0 or 1.0)\n  panel:set_text(status_id, ok and (on and \"Infinite Stamina: ON\" or \"Stamina: normal\") or tostring(why))\nend)\n");
            lua.push_str("panel:checkbox(\"Ammo Saving\", ammo_save, function(on)\n  ammo_save = on\n  local ok, why = game.gameplay.set_ammo_saving(on)\n  panel:set_text(status_id, ok and (on and \"Ammo Saving: ON\" or \"Ammo Saving: OFF\") or tostring(why))\nend)\n");
        }
        if has_photo_camera {
            lua.push_str("panel:checkbox(\"Free Cam\", free_cam_on, function(on)\n  free_cam_on = on\n  local ok, why = game.camera.set_free_cam(on)\n  panel:set_text(status_id, ok and (on and \"Free Cam: ON\" or \"Free Cam: OFF\") or tostring(why))\nend)\n");
            lua.push_str("panel:slider(\"Cam Roll\", -180.0, 180.0, cam_roll, function(v)\n  cam_roll = v\n  local ok, why = game.camera.set_roll(v)\n  panel:set_text(status_id, ok and string.format(\"Roll %.0f deg\", v) or tostring(why))\nend)\n");
            lua.push_str("panel:checkbox(\"DOF Override\", dof_on, function(on)\n  dof_on = on\n  local ok, why = game.camera.set_dof(on and { enabled = true, aperture = 2.0, focus_distance = 6.0 } or nil)\n  panel:set_text(status_id, ok and (on and \"DOF: ON\" or \"DOF: native\") or tostring(why))\nend)\n");
            lua.push_str("panel:button(\"TP to Crosshair\", function()\n  local hit, r_why = game.world.raycast(400.0)\n  if not hit or not hit.hit then panel:set_text(status_id, tostring(r_why or \"No raycast hit\")) return end\n  local ok, tp_why = game.world.teleport(hit.x, hit.y, hit.z, nil, true)\n  panel:set_text(status_id, ok and string.format(\"TP %.0fm\", hit.distance or 0) or tostring(tp_why))\nend)\n");
        }
        if has_appearance {
            lua.push_str("panel:button(\"Inspect Parts\", function()\n  local list, why = game.appearance.parts()\n  panel:set_text(status_id, list and string.format(\"Parts: %d observed\", #list) or tostring(why))\nend)\n");
            lua.push_str("panel:button(\"Hide 1st Part\", function()\n  local list, why = game.appearance.parts()\n  if not list or #list == 0 then panel:set_text(status_id, tostring(why or \"No parts yet\")) return end\n  local next_ov = (list[1].override_mode == 0) and 1 or 0\n  local ok, p_why = game.appearance.set_part_visibility(list[1].key, next_ov)\n  panel:set_text(status_id, ok and string.format(\"Part #%u -> %d\", list[1].key, next_ov) or tostring(p_why))\nend)\n");
            lua.push_str("panel:button(\"Reset Parts\", function()\n  local ok, why = game.appearance.clear_part_overrides()\n  panel:set_text(status_id, ok and \"Parts reset to native\" or tostring(why))\nend)\n");
        }
        if has_quick_ui {
            lua.push_str("panel:button(\"Open Inventory\", function()\n  local ok, why = game.ui.open_panel(\"InventoryEquipmentPanel\")\n  panel:set_text(status_id, ok and \"Opened Inventory\" or tostring(why))\nend)\n");
            lua.push_str("panel:button(\"Open World Map\", function()\n  local ok, why = game.ui.open_panel(\"WorldMapView\")\n  panel:set_text(status_id, ok and \"Opened World Map\" or tostring(why))\nend)\n");
        }
        if has_free_craft {
            lua.push_str("panel:slider(\"Craft Cost\", 0.0, 1.0, craft_cost, function(v)\n  craft_cost = v\n  local ok, why = game.gameplay.set_craft_cost_scale(v)\n  panel:set_text(status_id, ok and string.format(\"Craft Cost %.0f%%\", v * 100) or tostring(why))\nend)\n");
            lua.push_str("panel:slider(\"Map Zoom\", 0.2, 4.0, map_zoom_scale, function(v)\n  map_zoom_scale = v\n  local ok, why = game.world.set_map_zoom_scale(v)\n  panel:set_text(status_id, ok and string.format(\"Map Zoom %.2fx\", v) or tostring(why))\nend)\n");
        }
        if has_cosave {
            lua.push_str("panel:button(\"Save State\", function()\n  local ok, why = bsx.save.set(\"state\", { saves = saves_seen })\n  panel:set_text(status_id, ok and \"Saved to CoSave\" or tostring(why))\nend)\n");
        }
    }
    if has_hud {
        lua.push_str(&format!("\nlocal hud = bsx.ui.hud(\"{name} HUD\", {{ alpha = 0.65, x = 24, y = 24 }})\nlocal hud_line = hud:text(\"{name}: waiting\")\n"));
    }
    if has_hotkey {
        lua.push_str("\nlocal chord = config.string(\"Hotkey\", \"Chord\", \"ctrl+numpad9\")\nlocal hk_ok, hk_err = pcall(bsx.hotkey, chord, function()\n  bsx.log(\"" );
        lua.push_str(key);
        lua.push_str(": hotkey \" .. chord)\nend)\nif not hk_ok then bsx.log(\"Hotkey unavailable: \" .. tostring(hk_err)) end\n");
    }
    lua.push_str("\nbsx.on(\"world_ready\", function()\n  world_ready = true\n");
    if has_gameplay {
        lua.push_str("  if game.gameplay and game.gameplay.set_damage_dealt then game.gameplay.set_damage_dealt(dmg_dealt) end\n");
        lua.push_str("  if god_mode and game.gameplay and game.gameplay.set_damage_taken then game.gameplay.set_damage_taken(0.0) end\n");
    }
    if has_fov {
        lua.push_str("  if fov_enabled and game.camera and game.camera.set_fov then game.camera.set_fov(custom_fov) end\n");
    }
    if has_flight {
        lua.push_str("  if flight_free and game.gameplay and game.gameplay.set_flight_freedom then game.gameplay.set_flight_freedom(true) end\n");
    }
    if has_free_fly {
        lua.push_str("  if game.movement and game.movement.set_fly_speed then game.movement.set_fly_speed(fly_speed) end\n");
        lua.push_str("  if free_fly_on and game.movement and game.movement.set_free_fly then game.movement.set_free_fly(true) end\n");
        lua.push_str("  if move_speed ~= 1.0 and game.movement and game.movement.set_speed then game.movement.set_speed(move_speed) end\n");
    }
    if has_game_speed {
        lua.push_str("  if math.abs(game_speed - 1.0) > 0.02 and game.world and game.world.set_game_speed then game.world.set_game_speed(game_speed) end\n");
    }
    if has_stealth_crime {
        lua.push_str("  if stealth_on and game.gameplay and game.gameplay.set_stealth then game.gameplay.set_stealth(true) end\n");
        lua.push_str("  if no_wanted_on and game.gameplay and game.gameplay.set_no_wanted then game.gameplay.set_no_wanted(true) end\n");
    }
    if has_combat_assist {
        lua.push_str("  if game.gameplay and game.gameplay.set_parry_window_scale then game.gameplay.set_parry_window_scale(parry_scale) end\n");
        lua.push_str("  if game.gameplay and game.gameplay.set_skill_xp_multiplier then game.gameplay.set_skill_xp_multiplier(xp_mult) end\n");
    }
    if has_inf_resources {
        lua.push_str("  if inf_stam and game.gameplay and game.gameplay.set_stamina_cost_scale then game.gameplay.set_stamina_cost_scale(0.0) end\n");
        lua.push_str("  if ammo_save and game.gameplay and game.gameplay.set_ammo_saving then game.gameplay.set_ammo_saving(true) end\n");
    }
    if has_photo_camera {
        lua.push_str("  if cam_roll ~= 0.0 and game.camera and game.camera.set_roll then game.camera.set_roll(cam_roll) end\n");
        lua.push_str("  if dof_on and game.camera and game.camera.set_dof then game.camera.set_dof({ enabled = true, aperture = 2.0, focus_distance = 6.0 }) end\n");
        lua.push_str("  if free_cam_on and game.camera and game.camera.set_free_cam then game.camera.set_free_cam(true) end\n");
    }
    if has_free_craft {
        lua.push_str("  if craft_cost ~= 1.0 and game.gameplay and game.gameplay.set_craft_cost_scale then game.gameplay.set_craft_cost_scale(craft_cost) end\n");
        lua.push_str("  if map_zoom_scale ~= 1.0 and game.world and game.world.set_map_zoom_scale then game.world.set_map_zoom_scale(map_zoom_scale) end\n");
    }
    lua.push_str("end)\n");
    if has_cosave {
        lua.push_str("\nbsx.on(\"save_loaded\", function()\n  local prev = bsx.save.get(\"state\")\n  saves_seen = ((type(prev) == \"table\" and tonumber(prev.saves)) or 0) + 1\n  bsx.save.set(\"state\", { saves = saves_seen })\nend)\n");
    }
    if has_target || has_hud {
        lua.push_str("\nlocal last_poll = 0\nbsx.on(\"frame\", function()\n  local now = os.clock()\n  if now - last_poll < 0.5 then return end\n  last_poll = now\n");
        if has_target {
            lua.push_str("  local tgt = world_ready and game.world and game.world.target and game.world.target() or nil\n  local label = (tgt and tgt.actor_key and tgt.actor_key ~= 0) and (tgt.actor and (tgt.actor.display_name or tgt.actor.character_name) or tostring(tgt.actor_key)) or \"none\"\n");
            if has_hud {
                lua.push_str("  hud:set_text(hud_line, \"Target: \" .. tostring(label))\n");
            }
            if has_panel {
                lua.push_str("  panel:set_text(status_id, \"Target: \" .. tostring(label))\n");
            }
        } else if has_hud {
            lua.push_str("  local ps = world_ready and game.player_state() or nil\n  local pname = (ps and (ps.display_name or ps.character_name)) or (world_ready and \"In World\" or \"Waiting\")\n  hud:set_text(hud_line, tostring(pname))\n");
        }
        lua.push_str("end)\n");
    }

    let mut ini = String::from("[Main]\nEnabled=1\n");
    if has_hotkey {
        ini.push_str("\n[Hotkey]\nChord=ctrl+numpad9\n");
    }
    if has_gameplay {
        ini.push_str("\n[Gameplay]\nDamageDealt=1.5\nGodMode=0\n");
    }
    if has_fov {
        ini.push_str("\n[Camera]\nEnabled=0\nFovDeg=85.0\n");
    }
    if has_flight {
        ini.push_str("\n[Flight]\nFreedom=1\n");
    }
    if has_free_fly {
        ini.push_str("\n[Movement]\nFreeFly=0\nFlySpeed=25.0\nMoveSpeed=1.0\n");
    }
    if has_game_speed {
        ini.push_str("\n[World]\nGameSpeed=1.0\n");
    }
    if has_stealth_crime {
        ini.push_str("\n[Stealth]\nStealth=0\nNoWanted=0\n");
    }
    if has_combat_assist {
        ini.push_str("\n[Combat]\nParryWindow=2.0\nSkillXpMult=2.0\n");
    }
    if has_inf_resources {
        ini.push_str("\n[Resources]\nInfiniteStamina=1\nAmmoSaving=0\n");
    }
    if has_photo_camera {
        ini.push_str("\n[PhotoCam]\nFreeCam=0\nRollDeg=0.0\nDofOn=0\n");
    }
    if has_free_craft {
        if has_game_speed {
            ini.push_str("CraftCostScale=1.0\nMapZoomScale=1.0\n");
        } else {
            ini.push_str("\n[World]\nCraftCostScale=1.0\nMapZoomScale=1.0\n");
        }
    }
    let readme = format!("# {name}\n\nGenerated by CDAL Studio Feature Picker.\n");
    Ok(vec![
        ("script.json".into(), manifest),
        ("main.lua".into(), lua),
        ("settings.ini".into(), ini),
        ("README.md".into(), readme),
    ])
}

/// The files the project would get, without writing anything.
pub fn preview(o: &Options) -> Result<Vec<(String, String)>> {
    let name = literal_safe(&o.name);
    if name.is_empty() {
        return Err(Error::new("give the mod a name"));
    }
    let key = project_key(o.flavor, &name);
    let author = literal_safe(&o.author);
    let target = target_name(&name);
    let sdk = o
        .sdk
        .as_ref()
        .map(|p| p.display().to_string().replace('\\', "/"))
        .unwrap_or_else(|| "C:/CDAL-SDK".into());
    let sdk = literal_safe(&sdk);
    if o.flavor == Flavor::Lua {
        if let Some(feats) = o.features.as_ref().filter(|v| !v.is_empty()) {
            return lua_from_features(&name, &author, &key, feats);
        }
    }
    let tpl = files(o.flavor, o.template.as_deref())?;
    Ok(tpl
        .iter()
        .map(|(p, t)| {
            let mut rendered = fill(t, &name, &author, &key, &target, &sdk);
            if o.flavor == Flavor::Lua && *p == "script.json" && author.is_empty() {
                rendered = rendered
                    .replace("  \"author\": \"\",\r\n", "")
                    .replace("  \"author\": \"\",\n", "");
            }
            (p.to_string(), rendered)
        })
        .collect())
}

/// Writes the project into `<parent>/<key>`; refuses to touch an existing non-empty folder.
pub fn create(o: &Options) -> Result<Created> {
    let files = preview(o)?;
    let name = literal_safe(&o.name);
    let key = project_key(o.flavor, &name);
    let folder = o.parent.join(&key);
    if folder.exists() && std::fs::read_dir(&folder).map(|mut d| d.next().is_some()).unwrap_or(true) {
        return Err(Error::new(format!(
            "{} already exists and isn't empty; choose another name or folder",
            folder.display()
        )));
    }
    for (rel, text) in &files {
        let p = folder.join(rel);
        if let Some(d) = p.parent() {
            std::fs::create_dir_all(d)?;
        }
        std::fs::write(&p, text)?;
    }
    let mut next_steps = match o.flavor {
        Flavor::Cpp | Flavor::Bsx => vec![
            tr(
                "Open {folder} in Visual Studio 2022 (File, Open, Folder), or run the cmake lines in its README.",
                &[("folder", folder.display().to_string())],
            ),
            tr("Pick the IDs your feature needs in the ID browser and replace the World example.", &[]),
            tr("Run Check on the folder before you publish.", &[]),
        ],
        Flavor::Lua => vec![
            tr(
                "Open {folder} in CDAL Studio's Lua Scripter (or deploy it to bin64\\BSX\\scripts\\{key}).",
                &[("folder", folder.display().to_string()), ("key", key.to_string())],
            ),
            tr("Add every CDAL ID the script reads to needs_ids in script.json.", &[]),
            tr("Run Check or Offline Test in Lua Scripter, then launch the game and read BSX\\bsx.log.", &[]),
        ],
    };
    if slug(&name).is_empty() {
        next_steps.insert(
            0,
            tr(
                "The folder is called {key}, because the name has no letter a-z or digit. The mod keeps its own name; rename the folder if you like.",
                &[("key", key.clone())],
            ),
        );
    }
    Ok(Created {
        folder: folder.display().to_string(),
        files: files.into_iter().map(|(p, _)| p).collect(),
        next_steps,
    })
}

pub fn exists(p: &Path) -> bool {
    p.exists()
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn names_windows_refuses_or_without_latin_letters_get_a_folder() {
        assert_eq!(project_key(Flavor::Cpp, "CON"), "con-mod");
        assert_eq!(project_key(Flavor::Lua, "Com1"), "com1_mod");
        assert_eq!(project_key(Flavor::Lua, "日本語"), "my_mod");
        assert_eq!(project_key(Flavor::Cpp, "Console"), "console");
        assert_eq!(target_name("NUL"), "NULMod");
        let base = std::env::temp_dir().join(format!("studio-new-names-{}", std::process::id()));
        let o = Options {
            flavor: Flavor::Lua,
            name: "日本語".into(),
            author: "me".into(),
            parent: base.clone(),
            sdk: None,
            template: None,
            features: None,
        };
        let c = create(&o).unwrap();
        assert!(c.next_steps[0].contains("my_mod"), "{:?}", c.next_steps);
        std::fs::remove_dir_all(&base).unwrap();
    }

    #[test]
    fn creates_each_flavor() {
        let base = std::env::temp_dir().join(format!("studio-new-{}", std::process::id()));
        for f in [Flavor::Cpp, Flavor::Bsx, Flavor::Lua] {
            let o = Options {
                flavor: f,
                name: "Fast \"Travel\"".into(),
                author: "me".into(),
                parent: base.clone(),
                sdk: None,
                template: None,
                features: None,
            };
            let c = create(&o).unwrap();
            assert!(!c.files.is_empty());
            for file in &c.files {
                let t = std::fs::read_to_string(Path::new(&c.folder).join(file)).unwrap();
                assert!(!t.contains("{{"), "{file} has an unfilled placeholder");
            }
            assert!(create(&o).is_err(), "must not overwrite");
            std::fs::remove_dir_all(&c.folder).unwrap();
        }
        let lua = preview(&Options {
            flavor: Flavor::Lua,
            name: "My Mod".into(),
            author: "".into(),
            parent: base.clone(),
            sdk: None,
            template: None,
            features: None,
        })
        .unwrap();
        let sj = &lua.iter().find(|(p, _)| p == "script.json").unwrap().1;
        let v: serde_json::Value = serde_json::from_str(sj).unwrap();
        assert_eq!(v["name"], "My Mod");
        assert!(v.get("author").is_none(), "blank author omitted from template script.json");

        let fp_blank = preview(&Options {
            flavor: Flavor::Lua,
            name: "Hud \"Only\"".into(),
            author: "".into(),
            parent: base.clone(),
            sdk: None,
            template: None,
            features: Some(vec!["hud".into()]),
        })
        .unwrap();
        let fp_blank_sj = &fp_blank.iter().find(|(p, _)| p == "script.json").unwrap().1;
        let fp_blank_v: serde_json::Value = serde_json::from_str(fp_blank_sj).unwrap();
        assert!(fp_blank_v.get("author").is_none(), "blank author omitted from Feature Picker");
        assert_eq!(fp_blank_v["lua_api"], 8);
        assert_eq!(fp_blank_v["uses"], serde_json::json!(["ui", "snapshots"]));

        let tp = preview(&Options {
            flavor: Flavor::Lua,
            name: "Tweak Sample".into(),
            author: "".into(),
            parent: base.clone(),
            sdk: None,
            template: Some("tweak_pack".into()),
            features: None,
        })
        .unwrap();
        let tp_sj: serde_json::Value = serde_json::from_str(&tp.iter().find(|(p, _)| p == "script.json").unwrap().1).unwrap();
        let tp_tw: serde_json::Value = serde_json::from_str(&tp.iter().find(|(p, _)| p == "tweaks.json").unwrap().1).unwrap();
        assert_eq!(tp_sj["lua_api"], 8);
        assert!(tp_sj.get("author").is_none());
        assert_eq!(tp_tw["schema_version"], 5);

        let panel = create(&Options {
            flavor: Flavor::Lua,
            name: "World HUD".into(),
            author: "me".into(),
            parent: base.clone(),
            sdk: None,
            template: Some("panel".into()),
            features: None,
        })
        .unwrap();
        let panel_sj = std::fs::read_to_string(Path::new(&panel.folder).join("script.json")).unwrap();
        let pv: serde_json::Value = serde_json::from_str(&panel_sj).unwrap();
        assert_eq!(pv["lua_api"], 4);
        assert_eq!(pv["uses"], serde_json::json!(["ui", "snapshots", "positions"]));
        let panel_lua = std::fs::read_to_string(Path::new(&panel.folder).join("main.lua")).unwrap();
        assert!(panel_lua.contains("bsx.ui.panel") && !panel_lua.contains("{{"));
        let gp = create(&Options {
            flavor: Flavor::Lua,
            name: "Gameplay Starter".into(),
            author: "me".into(),
            parent: base.clone(),
            sdk: None,
            template: Some("gameplay".into()),
            features: None,
        })
        .unwrap();
        let gp_lua = std::fs::read_to_string(Path::new(&gp.folder).join("main.lua")).unwrap();
        assert!(gp_lua.contains("game.gameplay.set_interact_hold") && !gp_lua.contains("{{"));

        let hud = create(&Options {
            flavor: Flavor::Bsx,
            name: "Mini HUD".into(),
            author: "me".into(),
            parent: base.clone(),
            sdk: None,
            template: Some("hud".into()),
            features: None,
        })
        .unwrap();
        let hud_cpp = std::fs::read_to_string(Path::new(&hud.folder).join("src/plugin.cpp")).unwrap();
        assert!(hud_cpp.contains("BSX_OVERLAY_UI_SERVICE_V1") && !hud_cpp.contains("{{"));

        let fp = create(&Options {
            flavor: Flavor::Lua,
            name: "Picked Script".into(),
            author: "me".into(),
            parent: base.clone(),
            sdk: None,
            template: None,
            features: Some(vec![
                "panel".into(), "hud".into(), "hotkey".into(), "cosave".into(),
                "gameplay".into(), "world_target".into(), "camera_fov".into(),
                "flight".into(), "free_fly".into(), "game_speed".into(),
                "stealth_crime".into(), "combat_assist".into(), "infinite_resources".into(),
                "photo_camera".into(), "appearance".into(), "quick_ui".into(), "free_craft".into(),
            ]),
        })
        .unwrap();
        let fp_lua = std::fs::read_to_string(Path::new(&fp.folder).join("main.lua")).unwrap();
        assert!(
            fp_lua.contains("bsx.ui.hud")
                && fp_lua.contains("game.world.target")
                && fp_lua.contains("game.gameplay.set_damage_dealt")
                && fp_lua.contains("game.camera.set_fov")
                && fp_lua.contains("game.gameplay.set_flight_freedom")
                && fp_lua.contains("game.movement.set_free_fly")
                && fp_lua.contains("game.world.set_game_speed")
                && fp_lua.contains("game.gameplay.set_stealth")
                && fp_lua.contains("game.gameplay.set_parry_window_scale")
                && fp_lua.contains("game.gameplay.set_stamina_cost_scale")
                && fp_lua.contains("game.camera.set_free_cam")
                && fp_lua.contains("game.appearance.set_part_visibility")
                && fp_lua.contains("game.ui.open_panel")
                && fp_lua.contains("game.gameplay.set_craft_cost_scale")
        );
        let fp_cat = crate::catalog::Catalog::embedded().unwrap();
        let fp_chk = crate::check::run(&fp_cat, Path::new(&fp.folder)).unwrap();
        assert_eq!(fp_chk.verdict, "fully", "{:?}", fp_chk.left);

        let vf = create(&Options {
            flavor: Flavor::Lua,
            name: "Visual Flow Sample".into(),
            author: "me".into(),
            parent: base.clone(),
            sdk: None,
            template: Some("visual_flow".into()),
            features: None,
        })
        .unwrap();
        let vf_flow = std::fs::read_to_string(Path::new(&vf.folder).join("flow.json")).unwrap();
        let vf_lua = std::fs::read_to_string(Path::new(&vf.folder).join("main.lua")).unwrap();
        let vf_script = std::fs::read_to_string(Path::new(&vf.folder).join("script.json")).unwrap();
        let vf_readme = std::fs::read_to_string(Path::new(&vf.folder).join("README.md")).unwrap();
        assert!(vf_flow.contains("on_move_speed"));
        assert!(vf_lua.contains("if game.hooks and game.hooks.add then"));
        assert!(vf_lua.contains("game.hooks.add(channel, opts)"));
        assert!(vf_lua.contains("_managed_hook_1 = add_hook('on_move_speed'"));
        assert!(!vf_lua.contains("game.hooks.add('on_move_speed'"));
        assert!(
            !vf_flow.contains("{{")
                && !vf_lua.contains("{{")
                && !vf_script.contains("{{")
                && !vf_readme.contains("{{"),
            "visual_flow template left unsubstituted placeholders"
        );
        assert!(vf_script.contains("Visual Flow Sample") && vf_readme.contains("Visual Flow Sample"));
        let vf_chk = crate::check::run(&fp_cat, Path::new(&vf.folder)).unwrap();
        assert_eq!(vf_chk.verdict, "fully", "{:?}", vf_chk.left);

        let cui = create(&Options {
            flavor: Flavor::Lua,
            name: "Custom UI Sample".into(),
            author: "me".into(),
            parent: base.clone(),
            sdk: None,
            template: Some("custom_ui".into()),
            features: None,
        })
        .unwrap();
        let cui_json = std::fs::read_to_string(Path::new(&cui.folder).join("ui.json")).unwrap();
        let cui_lua = std::fs::read_to_string(Path::new(&cui.folder).join("main.lua")).unwrap();
        let cui_script = std::fs::read_to_string(Path::new(&cui.folder).join("script.json")).unwrap();
        let cui_readme = std::fs::read_to_string(Path::new(&cui.folder).join("README.md")).unwrap();
        let cui_doc: serde_json::Value = serde_json::from_str(&cui_json).unwrap();
        assert_eq!(cui_doc["schema"], "bsx.ui/1");
        assert_eq!(cui_doc["id"], "custom_ui_sample");
        assert!(cui_lua.contains("bsx.custom_ui.mount_file"));
        assert_eq!(cui_doc["surfaces"][0]["id"], "main_drawer");
        assert_eq!(cui_doc["surfaces"][0]["hotkey"], "f8");
        let controls = cui_doc["surfaces"][0]["children"].as_array().unwrap();
        let reset = controls.iter().find(|n| n["action"] == "reset").unwrap();
        assert_eq!(reset["set_state"], cui_doc["state"]);
        assert!(cui_lua.contains("update.bind"));
        assert!(!cui_lua.contains("world_ready"));
        assert!(
            !cui_json.contains("{{")
                && !cui_lua.contains("{{")
                && !cui_script.contains("{{")
                && !cui_readme.contains("{{"),
            "custom_ui template left unsubstituted placeholders"
        );
        let cui_chk = crate::check::run(&fp_cat, Path::new(&cui.folder)).unwrap();
        assert_eq!(cui_chk.verdict, "fully", "{:?}", cui_chk.left);

        let packs = create(&Options {
            flavor: Flavor::Lua,
            name: "All In One Pack".into(),
            author: "me".into(),
            parent: base.clone(),
            sdk: None,
            template: None,
            features: Some(vec![
                "pack_weather".into(),
                "pack_sandbox".into(),
                "pack_waypoints".into(),
                "pack_hud".into(),
                "pack_autoeat".into(),
                "pack_combat".into(),
            ]),
        })
        .unwrap();
        let pack_dir = Path::new(&packs.folder);
        assert!(pack_dir.join("lib/kit.lua").is_file());
        assert!(pack_dir.join("modules/weather.lua").is_file());
        assert!(pack_dir.join("modules/sandbox.lua").is_file());
        assert!(pack_dir.join("modules/waypoints.lua").is_file());
        assert!(pack_dir.join("modules/hud.lua").is_file());
        assert!(pack_dir.join("modules/autoeat.lua").is_file());
        assert!(pack_dir.join("modules/combat.lua").is_file());
        let pk_chk = crate::check::run(&fp_cat, pack_dir).unwrap();
        assert_eq!(pk_chk.verdict, "fully", "{:?}", pk_chk.left);

        assert!(preview(&Options {
            flavor: Flavor::Lua,
            name: "Bad".into(),
            author: "".into(),
            parent: base.clone(),
            sdk: None,
            template: Some("nope".into()),
            features: None,
        })
        .is_err());
        std::fs::remove_dir_all(&base).ok();
    }
}
